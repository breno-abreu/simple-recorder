// App.h - estado da aplicação e interface (Dear ImGui).
#pragma once
#include <windows.h>

#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "AudioEngine.h"
#include "FileIO.h"
#include "Track.h"
#include "imgui.h"

struct MeterState {
    float level = -120.f;    // nível exibido (dB), com queda suave
    float hold = -120.f;     // marcador de pico
    float holdTime = 0.f;
    float maxDb = -120.f;    // maior pico desde o último reset
    bool clip = false;       // trava até clicar no LED
    void update(float peakLinear, float dt, float clipThreshold);
    void reset() {
        maxDb = -120.f;
        clip = false;
        hold = level;
    }
};

class App {
public:
    bool init(HWND hwnd, float dpiScale);
    void shutdown();
    void tick();   // serviço de áudio; chamado sempre, mesmo minimizado
    void frame();  // desenha a interface
    bool requestClose();
    bool shouldClose() const { return closeNow_; }
    std::wstring windowTitle() const;
    ImVec4 clearColor() const;

private:
    // ações
    void togglePlay();
    void toggleRecord();
    void stopRecording();
    void drainCapture();
    void watchInput();
    void seek(int64_t frame);
    void deleteSelection(bool ripple);
    void nudgeTrack(int64_t delta);
    void undo();
    void redo();
    void newProject();
    void openProject();
    bool saveProject(bool saveAs);
    void exportAudio();
    void startExport();
    void exportRange(int64_t& from, int64_t& to) const;
    enum class PendingAction { None, New, Open, Close };
    void requestAction(PendingAction a);
    void runAction(PendingAction a);
    void doNewProject();
    void doOpenProject();
    void refreshDevices();
    void selectInput(int index);
    void selectOutput(int index);
    void setGainDb(float db);
    void zoomAt(float x, double factor);
    void zoomFit();
    void toast(const std::string& msg, bool error = false);

    struct Snapshot {
        std::vector<float> data;
        int64_t offset = 0;
        bool hasData = false;
    };
    Snapshot makeSnapshot(bool withData) const;
    void pushUndo(Snapshot&& s);
    void applySnapshot(Snapshot&& s);

    // interface
    bool loadFonts();
    void setupStyle();
    void applyColors();
    void loadSettings();
    void saveSettings();
    void updateMeters(float dt);
    void handleShortcuts();
    void drawToolbar(ImVec2 a, ImVec2 b);
    void drawHeader(ImVec2 a, ImVec2 b);
    void drawMixer(ImVec2 a, ImVec2 b);
    void drawLane(ImVec2 a, ImVec2 b);
    void drawStatusBar(ImVec2 a, ImVec2 b);
    void drawOverlays();
    void drawExportDialog();
    void drawConfirmDialog();
    void drawNameDialog();
    bool beginModal(const char* id, float width);
    void endModal();
    void modalTitle(const char* icon, ImU32 iconColor, const char* title);
    bool modalButton(const char* label, float width, int style);
    void modalText(const char* s, ImU32 color);
    bool choiceCard(const char* id, const char* title, const char* line1, const char* line2, bool selected, ImVec2 size);
    bool iconButton(const char* id, const char* icon, ImVec2 pos, ImVec2 size, const char* tip, int style,
                    bool enabled = true, bool active = false);
    void drawMeter(ImVec2 p, ImVec2 size, const MeterState& m);
    bool clipLed(const char* id, ImVec2 p, ImVec2 size, const MeterState& a, const MeterState& b);
    void drawFader(ImVec2 p, ImVec2 size);
    bool deviceCombo(const char* id, const char* icon, const std::vector<AudioDevice>& devs, int current, float width,
                     int& chosen);

    double frameToX(double f) const { return laneL_ + (f - viewStart_) / fpp_; }
    int64_t xToFrame(double x) const;
    float gainLinear() const;

    HWND hwnd_ = nullptr;
    float S = 1.f;  // escala de DPI
    float trackH_ = 150.f;  // altura da faixa (px sem DPI), salva nas preferências

    AudioEngine eng_;
    Track track_;
    PeakCache peaks_;
    std::vector<float> capBuf_;

    float gainDb_ = 0.f;
    int inputMode_ = 0;
    int inIdx_ = -1, outIdx_ = -1;
    std::string inputErr_, outputErr_;
    std::string lostInput_;       // nome da entrada que parou sozinha e está sendo reconectada
    uint64_t inputRetryAt_ = 0;   // próxima tentativa de reconexão (GetTickCount64)

    bool recording_ = false;
    int64_t recPos_ = 0;
    int64_t playhead_ = 0;

    bool hasSel_ = false;
    int64_t selA_ = 0, selB_ = 0;

    double viewStart_ = 0.0;   // frame no canto esquerdo
    double fpp_ = 480.0;       // frames por pixel
    float laneL_ = 0.f, laneW_ = 1000.f;

    enum class Drag { None, Select, Move, Scrub, Scroll, Resize };
    Drag drag_ = Drag::None;
    int64_t moveOrig_ = 0;
    bool moveStarted_ = false;
    float dragX0_ = 0.f, dragY0_ = 0.f, resizeOrig_ = 0.f;
    double scrollOrig_ = 0.0;
    bool faderJumped_ = false;

    std::vector<Snapshot> undo_, redo_;
    bool dirty_ = false;
    std::wstring path_;

    MeterState inL_, inR_, outL_, outR_;

    std::string toastMsg_;
    float toastT_ = 0.f;
    bool toastErr_ = false;
    float time_ = 0.f;

    ImFont *fUI_ = nullptr, *fBold_ = nullptr, *fSmall_ = nullptr, *fBig_ = nullptr, *fIcon_ = nullptr,
           *fIconLg_ = nullptr;

    std::thread exportThread_;
    std::atomic<bool> exporting_{false}, exportDone_{false};
    std::atomic<float> exportProgress_{0.f};
    bool exportOk_ = false;
    std::string exportErr_;
    std::wstring exportPath_;
    ExportSettings exp_;
    bool exportDialogOpen_ = false;
    PendingAction pending_ = PendingAction::None;
    std::string projectName_ = "Sem título";  // nome mostrado enquanto o projeto não tem arquivo
    char nameBuf_[128] = {};
    std::string nameErr_;
    bool nameOpen_ = false, nameRefocus_ = false;
    bool projectNamed_ = false;  // false até o projeto ganhar nome (Novo, Abrir ou Salvar)
    bool confirmOpen_ = false, closeNow_ = false, closeAfterExport_ = false;
};
