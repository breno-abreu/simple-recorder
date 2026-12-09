#include "FileIO.h"

#include <commdlg.h>
#include <lame/lame.h>

#include "miniaudio.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <vector>

namespace fs = std::filesystem;

namespace {

// ----- Formato de projeto .srproj (binário, little-endian) -----
// "SRPROJ\0\0" | u32 versão | u32 sampleRate | u32 canais | f32 ganhoDb | i32 modoEntrada
// | i64 offset | i64 playhead | f64 viewStart | f64 framesPorPixel
// | u32 len + nomeEntrada | u32 len + nomeSaída | u64 frames | f32 amostras[frames*canais]
constexpr char kMagic[8] = {'S', 'R', 'P', 'R', 'O', 'J', 0, 0};
constexpr uint32_t kVersion = 1;

template <typename T>
void put(std::ofstream& f, const T& v) {
    f.write(reinterpret_cast<const char*>(&v), sizeof(T));
}
template <typename T>
bool get(std::ifstream& f, T& v) {
    return (bool)f.read(reinterpret_cast<char*>(&v), sizeof(T));
}
void putStr(std::ofstream& f, const std::string& s) {
    put<uint32_t>(f, (uint32_t)s.size());
    f.write(s.data(), (std::streamsize)s.size());
}
bool getStr(std::ifstream& f, std::string& s) {
    uint32_t n = 0;
    if (!get(f, n) || n > 4096) return false;
    s.resize(n);
    return n == 0 || (bool)f.read(s.data(), n);
}

// Lê um bloco da linha do tempo (48 kHz estéreo) com o ganho aplicado.
void render(const Track& t, float gain, int64_t from, int64_t n, float* out) {
    for (int64_t i = 0; i < n; ++i) {
        int64_t f = from + i;
        float l = 0.f, r = 0.f;
        if (f >= t.offset && f < t.end()) {
            const float* s = t.data.data() + (f - t.offset) * kChannels;
            l = s[0] * gain;
            r = s[1] * gain;
        }
        out[i * 2] = l;
        out[i * 2 + 1] = r;
    }
}

using Sink = std::function<bool(const float* interleaved, int64_t frames)>;

// Cadeia de exportação: renderiza [from, to) -> mono (opcional) -> conversão de taxa (opcional)
// -> limita a [-1, 1] -> entrega blocos ao 'sink'.
bool runPipeline(const Track& t, float gain, int64_t from, int64_t to, int outRate, int outCh,
                 std::atomic<float>* progress, const Sink& sink, std::string& err) {
    const int64_t total = std::max<int64_t>(0, to - from);
    const bool resample = outRate != kSampleRate;
    ma_resampler rs{};
    if (resample) {
        ma_resampler_config cfg = ma_resampler_config_init(ma_format_f32, (ma_uint32)outCh, kSampleRate, (ma_uint32)outRate,
                                                           ma_resample_algorithm_linear);
        cfg.linear.lpfOrder = 8;  // filtro anti-aliasing mais forte
        if (ma_resampler_init(&cfg, nullptr, &rs) != MA_SUCCESS) {
            err = "Falha ao preparar a conversão de taxa de amostragem.";
            return false;
        }
    }
    const int64_t expectedOut = resample ? (total * outRate + kSampleRate - 1) / kSampleRate : total;
    int64_t skip = resample ? (int64_t)ma_resampler_get_output_latency(&rs) : 0;  // descarta o atraso do filtro
    const int64_t tail = resample ? (int64_t)ma_resampler_get_input_latency(&rs) + 64 : 0;
    int64_t written = 0;

    constexpr int64_t kChunk = 8192;
    std::vector<float> st(kChunk * 2), in(kChunk * 2), out((kChunk * 2 + 256) * 2);
    bool ok = true;
    for (int64_t pos = 0; pos < total + tail && written < expectedOut && ok; pos += kChunk) {
        int64_t n = std::min(kChunk, total + tail - pos);
        int64_t real = std::clamp<int64_t>(total - pos, 0, n);
        render(t, gain, from + pos, real, st.data());
        std::fill(st.begin() + real * 2, st.begin() + n * 2, 0.f);  // silêncio para esvaziar o filtro
        const float* src = st.data();
        if (outCh == 1) {
            for (int64_t i = 0; i < n; ++i) in[(size_t)i] = 0.5f * (st[(size_t)i * 2] + st[(size_t)i * 2 + 1]);
            src = in.data();
        }
        const float* res = src;
        int64_t got = n;
        if (resample) {
            ma_uint64 fin = (ma_uint64)n, fout = (ma_uint64)(out.size() / outCh);
            ma_resampler_process_pcm_frames(&rs, src, &fin, out.data(), &fout);
            res = out.data();
            got = (int64_t)fout;
        }
        int64_t drop = std::min(skip, got);
        skip -= drop;
        res += drop * outCh;
        got = std::min(got - drop, expectedOut - written);
        if (got > 0) {
            std::vector<float> clamped(res, res + got * outCh);
            for (auto& v : clamped) v = std::clamp(v, -1.f, 1.f);
            ok = sink(clamped.data(), got);
            written += got;
        }
        if (progress) progress->store((float)std::min(pos + n, total) / (float)std::max<int64_t>(total, 1));
    }
    if (resample) ma_resampler_uninit(&rs, nullptr);
    if (!ok && err.empty()) err = "Erro ao escrever o arquivo (disco cheio?).";
    return ok;
}

bool exportWav(const std::wstring& path, const Track& t, float gain, const ExportSettings& es, int64_t from, int64_t to,
               std::atomic<float>* progress, std::string& err) {
    const int bits = es.wavBits == 0 ? 16 : es.wavBits == 1 ? 24 : 32;
    const uint16_t tag = es.wavBits == 2 ? 3 : 1;  // 3 = IEEE float
    const int ch = es.channels == 1 ? 1 : 2, rate = es.sampleRateHz();
    const uint32_t blockAlign = ch * bits / 8;
    if ((uint64_t)(to - from) * rate / kSampleRate * blockAlign > 0xFFFFFFF0ull - 44) {
        err = "Áudio longo demais para WAV (limite de 4 GB).";
        return false;
    }
    std::ofstream f(fs::path(path), std::ios::binary);
    if (!f) {
        err = "Não foi possível criar o arquivo.";
        return false;
    }
    f.write("RIFF", 4);
    put<uint32_t>(f, 0);  // corrigido no fim
    f.write("WAVEfmt ", 8);
    put<uint32_t>(f, 16);
    put<uint16_t>(f, tag);
    put<uint16_t>(f, (uint16_t)ch);
    put<uint32_t>(f, (uint32_t)rate);
    put<uint32_t>(f, (uint32_t)rate * blockAlign);
    put<uint16_t>(f, (uint16_t)blockAlign);
    put<uint16_t>(f, (uint16_t)bits);
    f.write("data", 4);
    put<uint32_t>(f, 0);  // corrigido no fim

    uint64_t dataBytes = 0;
    uint32_t rng = 0x12345678u;
    auto rnd = [&rng]() {  // LCG simples para dither TPDF no 16-bit
        rng = rng * 1664525u + 1013904223u;
        return (float)(rng >> 8) / 16777216.f;
    };
    std::vector<char> bytes;
    auto sink = [&](const float* x, int64_t frames) {
        bytes.resize((size_t)(frames * blockAlign));
        char* w = bytes.data();
        for (int64_t i = 0; i < frames * ch; ++i) {
            float v = x[i];
            if (bits == 16) {
                float d = (rnd() - rnd()) / 32768.f;
                int q = (int)std::lrintf(std::clamp(v + d, -1.f, 1.f) * 32767.f);
                int16_t s16 = (int16_t)std::clamp(q, -32768, 32767);
                std::memcpy(w, &s16, 2);
                w += 2;
            } else if (bits == 24) {
                int q = std::clamp((int)std::lrintf(v * 8388607.f), -8388608, 8388607);
                w[0] = (char)(q & 0xFF);
                w[1] = (char)((q >> 8) & 0xFF);
                w[2] = (char)((q >> 16) & 0xFF);
                w += 3;
            } else {
                std::memcpy(w, &v, 4);
                w += 4;
            }
        }
        f.write(bytes.data(), (std::streamsize)bytes.size());
        dataBytes += bytes.size();
        return (bool)f;
    };
    if (!runPipeline(t, gain, from, to, rate, ch, progress, sink, err)) return false;
    f.seekp(4);
    put<uint32_t>(f, (uint32_t)(36 + dataBytes));
    f.seekp(40);
    put<uint32_t>(f, (uint32_t)dataBytes);
    if (!f) {
        err = "Erro ao escrever o arquivo (disco cheio?).";
        return false;
    }
    return true;
}

bool exportMp3(const std::wstring& path, const Track& t, float gain, const ExportSettings& es, int64_t from, int64_t to,
               std::atomic<float>* progress, std::string& err) {
    const int ch = es.channels == 1 ? 1 : 2, rate = es.sampleRateHz();
    lame_global_flags* gf = lame_init();
    if (!gf) {
        err = "Falha ao inicializar o codificador MP3.";
        return false;
    }
    lame_set_in_samplerate(gf, rate);
    lame_set_out_samplerate(gf, rate);
    lame_set_num_channels(gf, ch);
    lame_set_mode(gf, ch == 1 ? MONO : JOINT_STEREO);
    lame_set_quality(gf, 2);
    const ExportSettings::Mp3Preset& pr = ExportSettings::kMp3Presets[std::clamp(es.mp3Preset, 0, ExportSettings::kMp3PresetCount - 1)];
    if (pr.vbrQuality < 0) {
        lame_set_VBR(gf, vbr_off);
        lame_set_brate(gf, pr.kbps);
    } else {
        lame_set_VBR(gf, vbr_default);
        lame_set_VBR_quality(gf, (float)pr.vbrQuality);
    }
    lame_set_bWriteVbrTag(gf, 1);
    if (lame_init_params(gf) < 0) {
        lame_close(gf);
        err = "Parâmetros MP3 inválidos.";
        return false;
    }
    std::ofstream f(fs::path(path), std::ios::binary);
    if (!f) {
        lame_close(gf);
        err = "Não foi possível criar o arquivo.";
        return false;
    }
    std::vector<unsigned char> mp3;
    auto sink = [&](const float* x, int64_t frames) {
        mp3.resize((size_t)(frames * 1.25 + 7200));
        int bytes = ch == 2 ? lame_encode_buffer_interleaved_ieee_float(gf, x, (int)frames, mp3.data(), (int)mp3.size())
                            : lame_encode_buffer_ieee_float(gf, x, x, (int)frames, mp3.data(), (int)mp3.size());
        if (bytes < 0) {
            err = "Erro no codificador MP3.";
            return false;
        }
        f.write((const char*)mp3.data(), bytes);
        return (bool)f;
    };
    bool ok = runPipeline(t, gain, from, to, rate, ch, progress, sink, err);
    if (ok) {
        mp3.resize(16384);
        int bytes = lame_encode_flush(gf, mp3.data(), (int)mp3.size());
        if (bytes > 0) f.write((const char*)mp3.data(), bytes);
        // cabeçalho Xing/LAME no início (duração correta nos players)
        size_t tagSize = lame_get_lametag_frame(gf, mp3.data(), mp3.size());
        if (tagSize > 0 && tagSize <= mp3.size()) {
            f.seekp(0);
            f.write((const char*)mp3.data(), (std::streamsize)tagSize);
        }
        if (!f) {
            err = "Erro ao escrever o arquivo.";
            ok = false;
        }
    }
    lame_close(gf);
    return ok;
}

}  // namespace

namespace FileIO {

std::string toUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring fromUtf8(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), n);
    return w;
}

bool saveProject(const std::wstring& path, const ProjectData& p, std::string& err) {
    // grava num arquivo temporário e troca no fim, para nunca corromper o projeto anterior
    fs::path final(path), tmp(path + L".tmp");
    {
        std::ofstream f(tmp, std::ios::binary);
        if (!f) {
            err = "Não foi possível criar o arquivo do projeto.";
            return false;
        }
        f.write(kMagic, 8);
        put<uint32_t>(f, kVersion);
        put<uint32_t>(f, kSampleRate);
        put<uint32_t>(f, kChannels);
        put<float>(f, p.gainDb);
        put<int32_t>(f, p.inputMode);
        put<int64_t>(f, p.track.offset);
        put<int64_t>(f, p.playhead);
        put<double>(f, p.viewStart);
        put<double>(f, p.framesPerPixel);
        putStr(f, p.inputName);
        putStr(f, p.outputName);
        put<uint64_t>(f, (uint64_t)p.track.frames());
        f.write(reinterpret_cast<const char*>(p.track.data.data()), (std::streamsize)(p.track.data.size() * sizeof(float)));
        if (!f) {
            err = "Erro ao escrever o projeto (disco cheio?).";
            return false;
        }
    }
    std::error_code ec;
    fs::rename(tmp, final, ec);
    if (ec) {
        fs::remove(tmp, ec);
        err = "Não foi possível substituir o arquivo do projeto.";
        return false;
    }
    return true;
}

bool loadProject(const std::wstring& path, ProjectData& p, std::string& err) {
    std::ifstream f(fs::path(path), std::ios::binary);
    if (!f) {
        err = "Não foi possível abrir o arquivo.";
        return false;
    }
    char magic[8];
    uint32_t ver = 0, sr = 0, ch = 0;
    int32_t mode = 0;
    uint64_t frames = 0;
    if (!f.read(magic, 8) || std::memcmp(magic, kMagic, 8) != 0) {
        err = "Este arquivo não é um projeto do Simple Recorder.";
        return false;
    }
    bool ok = get(f, ver) && get(f, sr) && get(f, ch);
    if (!ok || ver != kVersion || sr != (uint32_t)kSampleRate || ch != (uint32_t)kChannels) {
        err = "Versão de projeto não suportada.";
        return false;
    }
    ok = get(f, p.gainDb) && get(f, mode) && get(f, p.track.offset) && get(f, p.playhead) && get(f, p.viewStart) &&
         get(f, p.framesPerPixel) && getStr(f, p.inputName) && getStr(f, p.outputName) && get(f, frames);
    if (!ok || frames > (uint64_t)kSampleRate * 60 * 60 * 12) {
        err = "Projeto corrompido.";
        return false;
    }
    p.inputMode = mode;
    p.track.data.resize((size_t)frames * kChannels);
    if (frames && !f.read(reinterpret_cast<char*>(p.track.data.data()), (std::streamsize)(p.track.data.size() * sizeof(float)))) {
        err = "Projeto incompleto ou corrompido.";
        return false;
    }
    if (p.track.empty()) p.track.offset = 0;
    return true;
}

bool exportAudio(const std::wstring& path, const Track& t, float gain, const ExportSettings& es, int64_t from, int64_t to,
                 std::atomic<float>* progress, std::string& err) {
    if (to <= from) {
        err = "O trecho a exportar está vazio.";
        return false;
    }
    if (es.format == 1) return exportMp3(path, t, gain, es, from, to, progress, err);
    return exportWav(path, t, gain, es, from, to, progress, err);
}

std::wstring openDialog(HWND owner, const wchar_t* filter, const wchar_t* defExt) {
    wchar_t buf[MAX_PATH * 4] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = (DWORD)std::size(buf);
    ofn.lpstrDefExt = defExt;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&ofn) ? std::wstring(buf) : std::wstring();
}

std::wstring saveDialog(HWND owner, const wchar_t* filter, const wchar_t* defExt, const std::wstring& initialName,
                        int& filterIndex) {
    wchar_t buf[MAX_PATH * 4] = L"";
    wcsncpy_s(buf, initialName.c_str(), _TRUNCATE);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter;
    ofn.nFilterIndex = (DWORD)std::max(1, filterIndex);
    ofn.lpstrFile = buf;
    ofn.nMaxFile = (DWORD)std::size(buf);
    ofn.lpstrDefExt = defExt;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&ofn)) return {};
    filterIndex = (int)ofn.nFilterIndex;
    return buf;
}

}  // namespace FileIO
