#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#include "AudioEngine.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
void atomicMax(std::atomic<float>& a, float v) {
    float cur = a.load(std::memory_order_relaxed);
    while (v > cur && !a.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {
    }
}
constexpr ma_uint32 kRingFrames = kSampleRate * 10;  // 10 s de folga
}  // namespace

bool AudioEngine::init(std::string& err) {
    if (ma_context_init(nullptr, 0, nullptr, &ctx_) != MA_SUCCESS) {
        err = "Falha ao inicializar o sistema de áudio.";
        return false;
    }
    ctxOk_ = true;
    if (ma_pcm_rb_init(ma_format_f32, kChannels, kRingFrames, nullptr, nullptr, &rb_) != MA_SUCCESS) {
        err = "Falha ao criar buffer de captura.";
        return false;
    }
    rbOk_ = true;
    refreshDevices();
    return true;
}

void AudioEngine::shutdown() {
    closeInput();
    closeOutput();
    if (rbOk_) ma_pcm_rb_uninit(&rb_);
    if (ctxOk_) ma_context_uninit(&ctx_);
    rbOk_ = ctxOk_ = false;
}

const char* AudioEngine::backendName() const {
    return ctxOk_ ? ma_get_backend_name(ctx_.backend) : "-";
}

void AudioEngine::refreshDevices() {
    ma_device_info *pb = nullptr, *cp = nullptr;
    ma_uint32 pbc = 0, cpc = 0;
    if (!ctxOk_ || ma_context_get_devices(&ctx_, &pb, &pbc, &cp, &cpc) != MA_SUCCESS) return;
    inputs_.clear();
    outputs_.clear();
    for (ma_uint32 i = 0; i < cpc; ++i) inputs_.push_back({cp[i].name, cp[i].id, cp[i].isDefault != 0});
    for (ma_uint32 i = 0; i < pbc; ++i) outputs_.push_back({pb[i].name, pb[i].id, pb[i].isDefault != 0});
}

bool AudioEngine::openInput(int index, std::string& err) {
    closeInput();
    if (index < 0 || index >= (int)inputs_.size()) return false;
    ma_device_config c = ma_device_config_init(ma_device_type_capture);
    c.capture.pDeviceID = &inputs_[index].id;
    c.capture.format = ma_format_f32;
    c.capture.channels = kChannels;  // entradas mono são duplicadas pelo miniaudio
    c.sampleRate = kSampleRate;
    c.periodSizeInMilliseconds = 10;
    c.dataCallback = &AudioEngine::captureCallback;
    c.pUserData = this;
    if (ma_device_init(&ctx_, &c, &cap_) != MA_SUCCESS) {
        err = "Não foi possível abrir a entrada: " + inputs_[index].name;
        return false;
    }
    if (ma_device_start(&cap_) != MA_SUCCESS) {
        ma_device_uninit(&cap_);
        err = "Não foi possível iniciar a entrada: " + inputs_[index].name;
        return false;
    }
    capOpen_ = true;
    return true;
}

bool AudioEngine::openOutput(int index, std::string& err) {
    closeOutput();
    if (index < 0 || index >= (int)outputs_.size()) return false;
    ma_device_config c = ma_device_config_init(ma_device_type_playback);
    c.playback.pDeviceID = &outputs_[index].id;
    c.playback.format = ma_format_f32;
    c.playback.channels = kChannels;
    c.sampleRate = kSampleRate;
    c.periodSizeInMilliseconds = 10;
    c.dataCallback = &AudioEngine::playbackCallback;
    c.pUserData = this;
    if (ma_device_init(&ctx_, &c, &play_) != MA_SUCCESS) {
        err = "Não foi possível abrir a saída: " + outputs_[index].name;
        return false;
    }
    if (ma_device_start(&play_) != MA_SUCCESS) {
        ma_device_uninit(&play_);
        err = "Não foi possível iniciar a saída: " + outputs_[index].name;
        return false;
    }
    playOpen_ = true;
    return true;
}

void AudioEngine::closeInput() {
    if (capOpen_) ma_device_uninit(&cap_);
    capOpen_ = false;
}

void AudioEngine::closeOutput() {
    if (playOpen_) ma_device_uninit(&play_);
    playOpen_ = false;
    playing_ = false;
}

void AudioEngine::play(int64_t fromFrame) {
    pos_.store(fromFrame);
    playing_.store(true);
}

void AudioEngine::stop() { playing_.store(false); }

size_t AudioEngine::readCapture(float* dst, size_t maxFrames) {
    size_t total = 0;
    while (total < maxFrames) {
        ma_uint32 avail = (ma_uint32)(maxFrames - total);
        void* p = nullptr;
        if (ma_pcm_rb_acquire_read(&rb_, &avail, &p) != MA_SUCCESS || avail == 0) break;
        std::memcpy(dst + total * kChannels, p, avail * kChannels * sizeof(float));
        ma_pcm_rb_commit_read(&rb_, avail);
        total += avail;
    }
    return total;
}

void AudioEngine::discardCapture() {
    float tmp[1024 * kChannels];
    while (readCapture(tmp, 1024) > 0) {
    }
    dropped_ = 0;
}

void AudioEngine::takeInputPeaks(float& l, float& r) {
    l = inPk_[0].exchange(0.f);
    r = inPk_[1].exchange(0.f);
}

void AudioEngine::takeOutputPeaks(float& l, float& r) {
    l = outPk_[0].exchange(0.f);
    r = outPk_[1].exchange(0.f);
}

void AudioEngine::captureCallback(ma_device* d, void*, const void* in, ma_uint32 frames) {
    auto* self = static_cast<AudioEngine*>(d->pUserData);
    const float* src = static_cast<const float*>(in);
    if (!src) return;
    const int mode = self->inputMode_.load(std::memory_order_relaxed);
    float tmp[512 * kChannels];
    float pl = 0.f, pr = 0.f;
    ma_uint32 done = 0;
    while (done < frames) {
        ma_uint32 chunk = std::min<ma_uint32>(frames - done, 512);
        for (ma_uint32 i = 0; i < chunk; ++i) {
            float l = src[(done + i) * 2], r = src[(done + i) * 2 + 1];
            if (mode == kInputLeft) r = l;
            else if (mode == kInputRight) l = r;
            tmp[i * 2] = l;
            tmp[i * 2 + 1] = r;
            pl = std::max(pl, std::fabs(l));
            pr = std::max(pr, std::fabs(r));
        }
        ma_uint32 written = 0;
        while (written < chunk) {
            ma_uint32 avail = chunk - written;
            void* p = nullptr;
            if (ma_pcm_rb_acquire_write(&self->rb_, &avail, &p) != MA_SUCCESS || avail == 0) break;
            std::memcpy(p, tmp + written * kChannels, avail * kChannels * sizeof(float));
            ma_pcm_rb_commit_write(&self->rb_, avail);
            written += avail;
        }
        if (written < chunk) self->dropped_ += chunk - written;
        done += chunk;
    }
    atomicMax(self->inPk_[0], pl);
    atomicMax(self->inPk_[1], pr);
}

void AudioEngine::playbackCallback(ma_device* d, void* out, const void*, ma_uint32 frames) {
    auto* self = static_cast<AudioEngine*>(d->pUserData);
    float* o = static_cast<float*>(out);
    std::memset(o, 0, frames * kChannels * sizeof(float));
    if (!self->playing_.load() || !self->track_) return;

    std::unique_lock<std::mutex> lk(self->mtx_, std::try_to_lock);
    if (!lk.owns_lock()) return;  // a interface está editando a faixa: devolve silêncio neste bloco

    const Track& t = *self->track_;
    const float g = self->gain_.load(std::memory_order_relaxed);
    const int64_t p0 = self->pos_.load();
    const int64_t start = t.offset, end = t.end();
    float pl = 0.f, pr = 0.f;
    for (ma_uint32 i = 0; i < frames; ++i) {
        int64_t f = p0 + i;
        if (f < start || f >= end) continue;
        const float* s = t.data.data() + (f - start) * kChannels;
        float l = s[0] * g, r = s[1] * g;
        pl = std::max(pl, std::fabs(l));
        pr = std::max(pr, std::fabs(r));
        o[i * 2] = std::clamp(l, -1.f, 1.f);
        o[i * 2 + 1] = std::clamp(r, -1.f, 1.f);
    }
    atomicMax(self->outPk_[0], pl);
    atomicMax(self->outPk_[1], pr);

    int64_t np = p0 + frames;
    if (np >= end) {
        np = std::max(end, p0);
        self->playing_.store(false);
    }
    // só avança se ninguém mexeu na posição durante este bloco (ex.: clique na régua)
    int64_t expected = p0;
    self->pos_.compare_exchange_strong(expected, np);
}
