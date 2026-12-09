// AudioEngine.h - entrada/saída de áudio com miniaudio (WASAPI no Windows).
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "Track.h"
#include "miniaudio.h"

struct AudioDevice {
    std::string name;
    ma_device_id id{};
    bool isDefault = false;
};

enum InputMode { kInputStereo = 0, kInputLeft = 1, kInputRight = 2 };

class AudioEngine {
public:
    bool init(std::string& err);
    void shutdown();

    void refreshDevices();
    const std::vector<AudioDevice>& inputs() const { return inputs_; }
    const std::vector<AudioDevice>& outputs() const { return outputs_; }

    bool openInput(int index, std::string& err);
    bool openOutput(int index, std::string& err);
    void closeInput();
    void closeOutput();
    bool inputOpen() const { return capOpen_; }
    // A entrada foi aberta mas parou sozinha (o WASAPI desliga o dispositivo em caso de erro
    // ou se ficar 5 s sem receber dados, e não religa por conta própria).
    bool inputStalled() const { return capOpen_ && !ma_device_is_started(&cap_); }
    bool outputOpen() const { return playOpen_; }
    const char* backendName() const;

    // A faixa é lida pela thread de áudio. Toda ESCRITA na faixa deve segurar trackMutex().
    void setTrack(Track* t) { track_ = t; }
    std::mutex& trackMutex() { return mtx_; }

    void setInputMode(int m) { inputMode_.store(m); }
    void setGain(float linear) { gain_.store(linear); }

    // Transporte
    void play(int64_t fromFrame);
    void stop();
    void seek(int64_t frame) { pos_.store(frame); }
    bool isPlaying() const { return playing_.load(); }
    int64_t position() const { return pos_.load(); }

    // Captura (consumida pela thread da interface)
    size_t readCapture(float* dst, size_t maxFrames);
    void discardCapture();
    uint64_t droppedFrames() const { return dropped_.load(); }

    // Medidores: devolvem o pico desde a última leitura e zeram.
    void takeInputPeaks(float& l, float& r);
    void takeOutputPeaks(float& l, float& r);

private:
    static void captureCallback(ma_device* d, void* out, const void* in, ma_uint32 frames);
    static void playbackCallback(ma_device* d, void* out, const void* in, ma_uint32 frames);

    ma_context ctx_{};
    bool ctxOk_ = false;
    ma_device cap_{}, play_{};
    bool capOpen_ = false, playOpen_ = false;
    ma_pcm_rb rb_{};
    bool rbOk_ = false;

    std::vector<AudioDevice> inputs_, outputs_;

    std::mutex mtx_;
    Track* track_ = nullptr;

    std::atomic<int> inputMode_{kInputStereo};
    std::atomic<float> gain_{1.f};
    std::atomic<bool> playing_{false};
    std::atomic<int64_t> pos_{0};
    std::atomic<uint64_t> dropped_{0};
    std::atomic<float> inPk_[2]{}, outPk_[2]{};
};
