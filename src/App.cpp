#include "App.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include <dwmapi.h>

#include <fstream>

#include "IconsFontAwesome6.h"
#include "imgui_internal.h"  // ShadeVertsLinearColorGradientKeepAlpha (degradê)
#include "resource.h"
#include "version.h"

namespace fs = std::filesystem;

// ============================================================================
// Paleta e utilitários
// ============================================================================
namespace {

namespace C {
// Paleta de cores; preenchida por applyTheme().
inline ImU32 bg, panel, panel2, panel3, hover, border, text, dim, faint, accent, accentHi, wave, waveRec, rec, green,
    yellow, orange, well, knobTop, knobBot, knobBorder, knobGroove, knobCenter, knobShadow, recIdleHover, recIdleHeld,
    ledOff, ledOffText, grid, selFill, playhead, errText, accentDeep;
constexpr ImU32 white = IM_COL32(255, 255, 255, 255);
constexpr ImU32 black = IM_COL32(0, 0, 0, 255);

// Tema claro (único tema do app).
void applyTheme() {
    // neutros: cinza-ardósia levemente frio; cores de destaque dessaturadas
    bg = IM_COL32(234, 236, 240, 255);     panel = IM_COL32(250, 250, 252, 255);
    panel2 = IM_COL32(243, 244, 247, 255); panel3 = IM_COL32(232, 234, 239, 255);
    hover = IM_COL32(220, 223, 230, 255);  border = IM_COL32(221, 224, 230, 255);
    text = IM_COL32(43, 47, 58, 255);      dim = IM_COL32(110, 116, 131, 255);
    faint = IM_COL32(162, 167, 179, 255);  accent = IM_COL32(78, 104, 200, 255);
    accentHi = IM_COL32(98, 124, 216, 255); accentDeep = IM_COL32(64, 88, 178, 255); wave = IM_COL32(86, 116, 208, 255);
    waveRec = IM_COL32(206, 112, 112, 255); rec = IM_COL32(203, 88, 90, 255);
    green = IM_COL32(104, 164, 128, 255);  yellow = IM_COL32(214, 178, 92, 255);
    orange = IM_COL32(212, 136, 92, 255);  well = IM_COL32(236, 238, 242, 255);
    knobTop = IM_COL32(255, 255, 255, 255); knobBot = IM_COL32(225, 228, 234, 255);
    knobBorder = IM_COL32(172, 177, 189, 255); knobGroove = IM_COL32(150, 156, 170, 150);
    knobCenter = IM_COL32(60, 66, 80, 220); knobShadow = IM_COL32(30, 36, 56, 50);
    recIdleHover = IM_COL32(246, 230, 230, 255); recIdleHeld = IM_COL32(239, 214, 215, 255);
    ledOff = IM_COL32(242, 230, 231, 255); ledOffText = IM_COL32(196, 156, 158, 255);
    grid = IM_COL32(40, 50, 80, 13);  selFill = IM_COL32(78, 104, 200, 34);
    playhead = IM_COL32(43, 47, 58, 225); errText = IM_COL32(180, 70, 72, 255);
}
}  // namespace C

ImU32 withAlpha(ImU32 c, float a) {
    return (c & 0x00FFFFFF) | ((ImU32)(std::clamp(a, 0.f, 1.f) * 255.f) << IM_COL32_A_SHIFT);
}

// Sombra suave sob um retângulo arredondado: camadas que se espalham e desbotam.
// size = quanto a sombra se espalha, alpha = intensidade no centro, dy = deslocamento para baixo.
void softShadow(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, float size, float alpha, float dy) {
    const int n = 10;
    const ImU32 col = IM_COL32(24, 30, 52, 255);
    for (int i = n; i >= 1; --i) {
        float e = size * i / n;
        dl->AddRectFilled(ImVec2(a.x - e, a.y - e + dy), ImVec2(b.x + e, b.y + e + dy), withAlpha(col, alpha / n), rounding + e);
    }
}

// Sombra em degradê numa faixa horizontal (de cima para baixo: forte -> transparente, ou o inverso).
void edgeShadow(ImDrawList* dl, float x0, float x1, float y, float h, float alpha, bool down) {
    const ImU32 c0 = IM_COL32(24, 30, 52, (int)(alpha * 255)), c1 = IM_COL32(24, 30, 52, 0);
    if (down) dl->AddRectFilledMultiColor(ImVec2(x0, y), ImVec2(x1, y + h), c0, c0, c1, c1);
    else dl->AddRectFilledMultiColor(ImVec2(x0, y - h), ImVec2(x1, y), c1, c1, c0, c0);
}

constexpr float kTrackMinH = 90.f;       // altura mínima da faixa (px, sem escala de DPI)
constexpr float kTrackDefaultH = 150.f;
constexpr float kGainMinDb = -90.f;  // abaixo disso = -inf (mudo)
constexpr float kGainMaxDb = 24.f;

float dbToLin(float db) { return db <= kGainMinDb + 0.05f ? 0.f : std::pow(10.f, db / 20.f); }
float linToDb(float l) { return l > 1e-6f ? 20.f * std::log10(l) : -120.f; }

// Curva do fader: posição (0..1) <-> dB, em segmentos lineares (mais curso perto de 0 dB).
const float kFP[] = {0.f, 0.05f, 0.30f, 0.50f, 0.70f, 0.85f, 1.f};
const float kFD[] = {kGainMinDb, -60.f, -24.f, -12.f, 0.f, 12.f, 24.f};
float faderPosToDb(float p) {
    p = std::clamp(p, 0.f, 1.f);
    for (int i = 1; i < 7; ++i)
        if (p <= kFP[i]) return kFD[i - 1] + (p - kFP[i - 1]) / (kFP[i] - kFP[i - 1]) * (kFD[i] - kFD[i - 1]);
    return kGainMaxDb;
}
float faderDbToPos(float db) {
    db = std::clamp(db, kGainMinDb, kGainMaxDb);
    for (int i = 1; i < 7; ++i)
        if (db <= kFD[i]) return kFP[i - 1] + (db - kFD[i - 1]) / (kFD[i] - kFD[i - 1]) * (kFP[i] - kFP[i - 1]);
    return 1.f;
}

std::string fmtTime(int64_t frames, bool withMs = true) {
    if (frames < 0) frames = 0;
    int64_t ms = frames * 1000 / kSampleRate;
    int h = (int)(ms / 3600000), m = (int)(ms / 60000 % 60), s = (int)(ms / 1000 % 60), r = (int)(ms % 1000);
    char buf[48];
    if (h > 0)
        withMs ? snprintf(buf, sizeof buf, "%d:%02d:%02d.%03d", h, m, s, r) : snprintf(buf, sizeof buf, "%d:%02d:%02d", h, m, s);
    else
        withMs ? snprintf(buf, sizeof buf, "%02d:%02d.%03d", m, s, r) : snprintf(buf, sizeof buf, "%d:%02d", m, s);
    return buf;
}

std::string fmtDb(float db) {
    if (db <= -119.f) return "-\xE2\x88\x9E";  // -∞
    char b[16];
    snprintf(b, sizeof b, "%+.1f", db);
    return b;
}

ImVec2 textSize(ImFont* f, const char* s) { return f->CalcTextSizeA(f->FontSize, FLT_MAX, 0.f, s); }

void text(ImDrawList* dl, ImFont* f, ImVec2 p, ImU32 c, const char* s) { dl->AddText(f, f->FontSize, p, c, s); }

void textCentered(ImDrawList* dl, ImFont* f, ImVec2 a, ImVec2 b, ImU32 c, const char* s) {
    ImVec2 ts = textSize(f, s);
    dl->AddText(f, f->FontSize, ImVec2(std::floor((a.x + b.x - ts.x) * 0.5f), std::floor((a.y + b.y - ts.y) * 0.5f)), c, s);
}

// Texto com dígitos de largura fixa (o cronômetro não "treme").
float monoWidth(ImFont* f, const char* s) {
    float dw = textSize(f, "0").x, w = 0.f;
    for (const char* p = s; *p; ++p) {
        char t[2] = {*p, 0};
        w += std::isdigit((unsigned char)*p) ? dw : textSize(f, t).x;
    }
    return w;
}
void monoText(ImDrawList* dl, ImFont* f, ImVec2 pos, ImU32 c, const char* s) {
    float dw = textSize(f, "0").x;
    for (const char* p = s; *p; ++p) {
        char t[2] = {*p, 0};
        float w = textSize(f, t).x;
        if (std::isdigit((unsigned char)*p)) {
            dl->AddText(f, f->FontSize, ImVec2(pos.x + (dw - w) * 0.5f, pos.y), c, t);
            pos.x += dw;
        } else {
            dl->AddText(f, f->FontSize, pos, c, t);
            pos.x += w;
        }
    }
}

std::string lower(std::string s) {
    for (auto& ch : s) ch = (char)std::tolower((unsigned char)ch);
    return s;
}

std::wstring exeDir() {
    wchar_t buf[MAX_PATH * 2];
    GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
    return fs::path(buf).parent_path().wstring();
}


}  // namespace

// ============================================================================
// Medidores
// ============================================================================
void MeterState::update(float peak, float dt, float clipThreshold) {
    float db = linToDb(peak);
    level = db > level ? db : std::max(db, level - 26.f * dt);  // queda de 26 dB/s
    if (db >= hold) {
        hold = db;
        holdTime = 1.5f;
    } else if ((holdTime -= dt) <= 0.f) {
        hold = std::max(level, hold - 30.f * dt);
    }
    maxDb = std::max(maxDb, db);
    if (peak >= clipThreshold) clip = true;
}

// ============================================================================
// Inicialização
// ============================================================================
bool App::init(HWND hwnd, float dpiScale) {
    hwnd_ = hwnd;
    S = dpiScale;
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    loadSettings();
    if (!loadFonts()) toast("Não foi possível carregar as fontes embutidas \xE2\x80\x94 usando fonte padrão.", true);
    setupStyle();
    applyColors();

    capBuf_.resize(4096 * kChannels);
    eng_.setTrack(&track_);
    std::string err;
    if (!eng_.init(err)) {
        inputErr_ = err;
        return true;
    }
    // Entrada padrão: Roland TRI-CAPTURE, se estiver conectada; senão a padrão do Windows.
    const auto& ins = eng_.inputs();
    int pick = -1;
    for (int i = 0; i < (int)ins.size() && pick < 0; ++i) {
        std::string n = lower(ins[i].name);
        if (n.find("tri-capture") != std::string::npos || n.find("tri capture") != std::string::npos) pick = i;
    }
    for (int i = 0; i < (int)ins.size() && pick < 0; ++i)
        if (ins[i].isDefault) pick = i;
    if (pick < 0 && !ins.empty()) pick = 0;
    selectInput(pick);

    const auto& outs = eng_.outputs();
    int opick = -1;
    for (int i = 0; i < (int)outs.size() && opick < 0; ++i)
        if (outs[i].isDefault) opick = i;
    if (opick < 0 && !outs.empty()) opick = 0;
    selectOutput(opick);
    setGainDb(0.f);
    return true;
}

void App::shutdown() {
    if (exportThread_.joinable()) exportThread_.join();
    eng_.shutdown();
}

// As fontes ficam embutidas no .exe (recursos RCDATA), então o executável é um arquivo só.
static bool fontResource(int id, void*& data, int& size) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10) /*RT_RCDATA*/);
    if (!r) return false;
    HGLOBAL g = LoadResource(nullptr, r);
    data = g ? LockResource(g) : nullptr;
    size = (int)SizeofResource(nullptr, r);
    return data && size > 0;
}

bool App::loadFonts() {
    ImGuiIO& io = ImGui::GetIO();
    void *regular, *bold, *icons;
    int regularN, boldN, iconsN;
    if (!fontResource(IDR_FONT_REGULAR, regular, regularN) || !fontResource(IDR_FONT_BOLD, bold, boldN) ||
        !fontResource(IDR_FONT_ICONS, icons, iconsN)) {
        fUI_ = fBold_ = fSmall_ = fBig_ = fIcon_ = fIconLg_ = io.Fonts->AddFontDefault();
        return false;
    }
    static const ImWchar iconRanges[] = {ICON_MIN_FA, ICON_MAX_16_FA, 0};
    static const ImWchar textRanges[] = {0x0020, 0x00FF, 0x2013, 0x2014, 0x2022, 0x2022, 0x2026, 0x2026,
                                         0x2190, 0x2193, 0x221E, 0x221E, 0};
    auto add = [&](void* data, int n, float size, float iconSize) {
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.FontDataOwnedByAtlas = false;  // a memória é do recurso do .exe
        ImFont* f = io.Fonts->AddFontFromMemoryTTF(data, n, size * S, &cfg, textRanges);
        if (iconSize > 0.f) {
            ImFontConfig ic;
            ic.MergeMode = true;
            ic.PixelSnapH = true;
            ic.FontDataOwnedByAtlas = false;
            ic.GlyphMinAdvanceX = iconSize * S;
            ic.GlyphOffset = ImVec2(0, 0.5f * S);
            io.Fonts->AddFontFromMemoryTTF(icons, iconsN, iconSize * S, &ic, iconRanges);
        }
        return f;
    };
    auto addIcons = [&](float size) {
        ImFontConfig ic;
        ic.PixelSnapH = true;
        ic.FontDataOwnedByAtlas = false;
        ic.GlyphMinAdvanceX = size * S;
        return io.Fonts->AddFontFromMemoryTTF(icons, iconsN, size * S, &ic, iconRanges);
    };
    fUI_ = add(regular, regularN, 15.f, 13.f);
    fBold_ = add(bold, boldN, 15.f, 13.f);
    fSmall_ = add(bold, boldN, 11.5f, 10.f);
    fBig_ = add(bold, boldN, 27.f, 0.f);
    fIcon_ = addIcons(15.f);
    fIconLg_ = addIcons(19.f);
    io.FontDefault = fUI_;
    return true;
}

void App::setupStyle() {
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 0.f;
    st.FrameRounding = 6.f;
    st.PopupRounding = 8.f;
    st.GrabRounding = 6.f;
    st.ScrollbarRounding = 6.f;
    st.FramePadding = ImVec2(10, 7);
    st.ItemSpacing = ImVec2(8, 6);
    st.WindowPadding = ImVec2(10, 10);
    st.PopupBorderSize = 1.f;
    st.FrameBorderSize = 0.f;
    st.WindowBorderSize = 0.f;
    st.SelectableTextAlign = ImVec2(0, 0.5f);
    st.ScaleAllSizes(S);
}

void App::applyColors() {
    C::applyTheme();
    ImGuiStyle& st = ImGui::GetStyle();
    st.FrameBorderSize = 1.f;  // no fundo claro os campos precisam de contorno
    ImVec4* c = st.Colors;
    auto v = [](ImU32 u) { return ImGui::ColorConvertU32ToFloat4(u); };
    c[ImGuiCol_Text] = v(C::text);
    c[ImGuiCol_TextDisabled] = v(C::dim);
    c[ImGuiCol_WindowBg] = v(C::bg);
    c[ImGuiCol_ChildBg] = v(C::panel);
    c[ImGuiCol_PopupBg] = v(C::panel2);
    c[ImGuiCol_Border] = v(C::border);
    c[ImGuiCol_FrameBg] = v(C::panel2);
    c[ImGuiCol_FrameBgHovered] = v(C::panel3);
    c[ImGuiCol_FrameBgActive] = v(C::hover);
    c[ImGuiCol_Button] = v(C::panel3);
    c[ImGuiCol_ButtonHovered] = v(C::hover);
    c[ImGuiCol_ButtonActive] = v(C::accent);
    c[ImGuiCol_Header] = v(withAlpha(C::accent, 0.30f));
    c[ImGuiCol_HeaderHovered] = v(withAlpha(C::accent, 0.45f));
    c[ImGuiCol_HeaderActive] = v(withAlpha(C::accent, 0.60f));
    c[ImGuiCol_CheckMark] = v(C::accent);
    c[ImGuiCol_ScrollbarBg] = v(C::panel);
    c[ImGuiCol_ScrollbarGrab] = v(C::panel3);
    c[ImGuiCol_ScrollbarGrabHovered] = v(C::hover);
    c[ImGuiCol_ScrollbarGrabActive] = v(C::accent);
    c[ImGuiCol_Separator] = v(C::border);
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.08f, 0.11f, 0.18f, 0.35f);
}

ImVec4 App::clearColor() const { return ImGui::ColorConvertU32ToFloat4(C::bg); }

// Preferências do usuário em %APPDATA%\SimpleRecorder\settings.ini
static fs::path settingsPath() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
    fs::path dir = (n > 0 && n < MAX_PATH) ? fs::path(buf) / L"SimpleRecorder" : fs::path(exeDir());
    return dir / L"settings.ini";
}

void App::loadSettings() {
    std::ifstream f(settingsPath());
    std::string line;
    while (std::getline(f, line)) {
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        const char* v = line.c_str() + eq + 1;
        int iv = std::atoi(v);
        if (k == "trackHeight") trackH_ = std::clamp(std::strtof(v, nullptr), kTrackMinH, 2000.f);
        else if (k == "exportFormat") exp_.format = std::clamp(iv, 0, 1);
    }
}

void App::saveSettings() {
    std::error_code ec;
    fs::path p = settingsPath();
    fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p);
    f << "trackHeight=" << trackH_ << "\n"
      << "exportFormat=" << exp_.format << "\n";
}

// ============================================================================
// Áudio / transporte
// ============================================================================
void App::tick() {
    if (eng_.isPlaying()) playhead_ = eng_.position();
    drainCapture();
    watchInput();
    if (exporting_ && exportDone_) {
        exportThread_.join();
        exporting_ = false;
        if (exportOk_)
            toast("Exportado: " + FileIO::toUtf8(fs::path(exportPath_).filename().wstring()));
        else
            toast("Falha ao exportar: " + exportErr_, true);
        if (closeAfterExport_) {
            closeAfterExport_ = false;
            requestAction(PendingAction::Close);
        }
    }
}

void App::drainCapture() {
    size_t n;
    while ((n = eng_.readCapture(capBuf_.data(), capBuf_.size() / kChannels)) > 0) {
        if (!recording_) continue;  // fora da gravação a entrada só alimenta os medidores
        bool structural;
        {
            std::lock_guard<std::mutex> lk(eng_.trackMutex());
            structural = TrackOps::write(track_, recPos_, capBuf_.data(), (int64_t)n);
        }
        if (structural)
            peaks_.rebuild(track_);
        else
            peaks_.update(track_, recPos_ - track_.offset, recPos_ - track_.offset + (int64_t)n);
        recPos_ += (int64_t)n;
        playhead_ = recPos_;
    }
}

// O Windows pode desligar a entrada no meio do uso (interface USB que oscila, troca de formato no
// painel de som, suspensão, driver que trava por alguns segundos). Antes, o app continuava achando
// que a entrada estava aberta e a gravação ficava parada para sempre. Aqui a entrada é reaberta
// sozinha, tentando de novo a cada segundo até a interface voltar.
void App::watchInput() {
    if (lostInput_.empty()) {
        if (!eng_.inputStalled()) return;
        lostInput_ = inIdx_ >= 0 && inIdx_ < (int)eng_.inputs().size() ? eng_.inputs()[inIdx_].name : "";
        if (lostInput_.empty()) return;
        inputRetryAt_ = 0;
        toast("A entrada de áudio parou de responder. Tentando reconectar...", true);
    }
    const uint64_t now = GetTickCount64();
    if (now < inputRetryAt_) return;
    inputRetryAt_ = now + 1000;

    const std::string outName = outIdx_ >= 0 && outIdx_ < (int)eng_.outputs().size() ? eng_.outputs()[outIdx_].name : "";
    eng_.refreshDevices();  // os IDs podem mudar quando a interface reaparece
    int ni = -1, no = -1;
    for (int i = 0; i < (int)eng_.inputs().size(); ++i)
        if (eng_.inputs()[i].name == lostInput_) ni = i;
    for (int i = 0; i < (int)eng_.outputs().size(); ++i)
        if (eng_.outputs()[i].name == outName) no = i;
    outIdx_ = no;  // a saída continua aberta; só acompanha a nova ordem da lista

    std::string err;
    if (ni >= 0 && eng_.openInput(ni, err)) {
        inIdx_ = ni;
        eng_.setInputMode(inputMode_);
        inL_ = inR_ = MeterState{};
        inputErr_.clear();
        lostInput_.clear();
        toast(recording_ ? "Entrada de áudio reconectada. A gravação continua." : "Entrada de áudio reconectada.");
    } else {
        inIdx_ = ni;
        inputErr_ = "Entrada desconectada: " + lostInput_ + ". Tentando reconectar...";
    }
}

void App::seek(int64_t frame) {
    playhead_ = std::max<int64_t>(0, frame);
    eng_.seek(playhead_);
}

void App::togglePlay() {
    if (recording_) {
        stopRecording();
        return;
    }
    if (eng_.isPlaying()) {
        eng_.stop();
        playhead_ = eng_.position();
        return;
    }
    if (track_.empty()) {
        toast("Nada gravado ainda \xE2\x80\x94 pressione R para gravar.");
        return;
    }
    if (!eng_.outputOpen()) {
        toast("Nenhuma saída de áudio aberta.", true);
        return;
    }
    if (playhead_ >= track_.end()) playhead_ = 0;
    eng_.play(playhead_);
}

void App::toggleRecord() {
    if (recording_) {
        stopRecording();
        return;
    }
    if (exporting_) return;
    if (!eng_.inputOpen()) {
        toast("Nenhuma entrada de áudio aberta. Escolha uma entrada no painel da faixa.", true);
        return;
    }
    if (eng_.isPlaying()) {
        eng_.stop();
        playhead_ = eng_.position();
    }
    pushUndo(makeSnapshot(true));
    hasSel_ = false;
    eng_.discardCapture();
    recPos_ = playhead_;
    recording_ = true;
}

void App::stopRecording() {
    drainCapture();
    recording_ = false;
    dirty_ = true;
    if (eng_.droppedFrames() > 0) toast("Atenção: parte do áudio foi perdida durante a gravação (sistema ocupado).", true);
}

// ============================================================================
// Edição
// ============================================================================
App::Snapshot App::makeSnapshot(bool withData) const {
    Snapshot s;
    s.offset = track_.offset;
    s.hasData = withData;
    if (withData) s.data = track_.data;
    return s;
}

void App::pushUndo(Snapshot&& s) {
    undo_.push_back(std::move(s));
    redo_.clear();
    // limita a memória usada pelo histórico (~1.5 GB) e o número de passos
    auto bytes = [&] {
        size_t b = 0;
        for (auto& u : undo_) b += u.data.size() * sizeof(float);
        return b;
    };
    while (undo_.size() > 1 && (undo_.size() > 60 || bytes() > (size_t)1536 << 20)) undo_.erase(undo_.begin());
}

void App::applySnapshot(Snapshot&& s) {
    if (eng_.isPlaying()) eng_.stop();
    {
        std::lock_guard<std::mutex> lk(eng_.trackMutex());
        if (s.hasData) track_.data = std::move(s.data);
        track_.offset = s.offset;
    }
    if (s.hasData) peaks_.rebuild(track_);
    hasSel_ = false;
    dirty_ = true;
}

void App::undo() {
    if (recording_ || undo_.empty()) return;
    Snapshot s = std::move(undo_.back());
    undo_.pop_back();
    redo_.push_back(makeSnapshot(s.hasData));
    applySnapshot(std::move(s));
}

void App::redo() {
    if (recording_ || redo_.empty()) return;
    Snapshot s = std::move(redo_.back());
    redo_.pop_back();
    undo_.push_back(makeSnapshot(s.hasData));
    applySnapshot(std::move(s));
}

void App::deleteSelection(bool ripple) {
    if (!hasSel_ || recording_) return;
    int64_t a = std::min(selA_, selB_), b = std::max(selA_, selB_);
    if (b <= a) return;
    Snapshot before = makeSnapshot(true);
    bool changed;
    {
        std::lock_guard<std::mutex> lk(eng_.trackMutex());
        changed = TrackOps::erase(track_, a, b, ripple);
    }
    if (!changed) return;
    pushUndo(std::move(before));
    peaks_.rebuild(track_);
    hasSel_ = false;
    dirty_ = true;
    seek(a);
}

void App::nudgeTrack(int64_t delta) {
    if (recording_ || track_.empty()) return;
    int64_t n = std::max<int64_t>(0, track_.offset + delta);
    if (n == track_.offset) return;
    pushUndo(makeSnapshot(false));
    std::lock_guard<std::mutex> lk(eng_.trackMutex());
    track_.offset = n;
    dirty_ = true;
}

// ============================================================================
// Projeto / arquivos
// ============================================================================
static const wchar_t* kProjectFilter = L"Projeto Simple Recorder (*.srproj)\0*.srproj\0";

// Ações que podem precisar de confirmação ("salvar alterações?") antes de acontecer.
// Se o projeto tem alterações, abre o modal do app e a ação fica pendente até a resposta.
void App::requestAction(PendingAction a) {
    if (recording_) stopRecording();
    eng_.stop();
    if (dirty_) {
        pending_ = a;
        confirmOpen_ = true;
        return;
    }
    runAction(a);
}

void App::runAction(PendingAction a) {
    switch (a) {
        case PendingAction::New:  // primeiro pergunta o nome; o projeto só é criado ao confirmar
            nameBuf_[0] = 0;
            nameErr_.clear();
            nameOpen_ = true;
            break;
        case PendingAction::Open: doOpenProject(); break;
        case PendingAction::Close: closeNow_ = true; break;
        default: break;
    }
}

void App::newProject() { requestAction(PendingAction::New); }
void App::openProject() { requestAction(PendingAction::Open); }

void App::doNewProject() {
    {
        std::lock_guard<std::mutex> lk(eng_.trackMutex());
        track_ = Track{};
    }
    peaks_.rebuild(track_);
    undo_.clear();
    redo_.clear();
    path_.clear();
    dirty_ = false;
    hasSel_ = false;
    viewStart_ = 0;
    fpp_ = 480;
    setGainDb(0.f);
    seek(0);
}

void App::doOpenProject() {
    std::wstring p = FileIO::openDialog(hwnd_, kProjectFilter, L"srproj");
    ImGui::GetIO().ClearInputKeys();
    if (p.empty()) return;
    ProjectData pd;
    std::string err;
    if (!FileIO::loadProject(p, pd, err)) {
        toast(err, true);
        return;
    }
    {
        std::lock_guard<std::mutex> lk(eng_.trackMutex());
        track_ = std::move(pd.track);
    }
    peaks_.rebuild(track_);
    undo_.clear();
    redo_.clear();
    path_ = p;
    projectName_ = FileIO::toUtf8(fs::path(p).stem().wstring());
    projectNamed_ = true;
    hasSel_ = false;
    viewStart_ = std::max(0.0, pd.viewStart);
    fpp_ = std::clamp(pd.framesPerPixel, 0.05, 1e6);
    setGainDb(pd.gainDb);
    inputMode_ = 0;  // a entrada é sempre estéreo
    eng_.setInputMode(inputMode_);
    // reabre a mesma entrada/saída, se existirem
    const auto& ins = eng_.inputs();
    for (int i = 0; i < (int)ins.size(); ++i)
        if (ins[i].name == pd.inputName && i != inIdx_) selectInput(i);
    const auto& outs = eng_.outputs();
    for (int i = 0; i < (int)outs.size(); ++i)
        if (outs[i].name == pd.outputName && i != outIdx_) selectOutput(i);
    seek(pd.playhead);
    dirty_ = false;
    toast("Projeto aberto: " + FileIO::toUtf8(fs::path(p).filename().wstring()));
}

bool App::saveProject(bool saveAs) {
    if (recording_) stopRecording();
    std::wstring p = path_;
    if (saveAs || p.empty()) {
        int idx = 1;
        // projeto ainda sem nome: o nome é dado aqui, na janela de salvar
        std::wstring initial = !path_.empty()        ? path_
                               : projectNamed_       ? FileIO::fromUtf8(projectName_) + L".srproj"
                                                     : std::wstring();
        p = FileIO::saveDialog(hwnd_, kProjectFilter, L"srproj", initial, idx);
        ImGui::GetIO().ClearInputKeys();
        if (p.empty()) return false;
    }
    ProjectData pd;
    pd.track = track_;  // cópia: o salvamento não segura a thread de áudio
    pd.gainDb = gainDb_;
    pd.inputMode = inputMode_;
    if (inIdx_ >= 0 && inIdx_ < (int)eng_.inputs().size()) pd.inputName = eng_.inputs()[inIdx_].name;
    if (outIdx_ >= 0 && outIdx_ < (int)eng_.outputs().size()) pd.outputName = eng_.outputs()[outIdx_].name;
    pd.playhead = playhead_;
    pd.viewStart = viewStart_;
    pd.framesPerPixel = fpp_;
    std::string err;
    if (!FileIO::saveProject(p, pd, err)) {
        toast(err, true);
        return false;
    }
    path_ = p;
    projectName_ = FileIO::toUtf8(fs::path(p).stem().wstring());
    projectNamed_ = true;
    dirty_ = false;
    toast("Projeto salvo.");
    return true;
}

void App::exportAudio() {
    if (recording_) stopRecording();
    if (exporting_) return;
    if (track_.empty()) {
        toast("Não há áudio para exportar.", true);
        return;
    }
    exportDialogOpen_ = true;  // abre o menu de exportação no próximo quadro
}

// A exportação vai sempre de 0:00 até o fim da faixa (respeita a posição da faixa no tempo).
void App::exportRange(int64_t& from, int64_t& to) const {
    from = 0;
    to = track_.end();
}

void App::startExport() {
    const bool mp3 = exp_.format == 1;
    int idx = 1;
    std::wstring base = path_.empty() ? FileIO::fromUtf8(projectName_) : fs::path(path_).stem().wstring();
    std::wstring p = FileIO::saveDialog(hwnd_, mp3 ? L"MP3 (*.mp3)\0*.mp3\0" : L"WAV (*.wav)\0*.wav\0", mp3 ? L"mp3" : L"wav",
                                        base, idx);
    ImGui::GetIO().ClearInputKeys();
    if (p.empty()) return;
    fs::path fp(p);
    const std::wstring want = mp3 ? L".mp3" : L".wav";
    std::string ext = lower(FileIO::toUtf8(fp.extension().wstring()));
    if (ext == ".wav" || ext == ".mp3") fp.replace_extension(want);
    else if (FileIO::fromUtf8(ext) != want) fp += want;

    int64_t from, to;
    exportRange(from, to);
    exportPath_ = fp.wstring();
    exportProgress_ = 0.f;
    exportDone_ = false;
    exporting_ = true;
    auto copy = std::make_shared<Track>(track_);
    const float g = gainLinear();
    const ExportSettings es = exp_;
    exportThread_ = std::thread([this, copy, g, es, from, to] {
        std::string err;
        exportOk_ = FileIO::exportAudio(exportPath_, *copy, g, es, from, to, &exportProgress_, err);
        exportErr_ = err;
        exportDone_ = true;
    });
}

// ----- Modais no visual do app -----
bool App::beginModal(const char* id, float width) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(width * S, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(26 * S, 22 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16 * S);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8 * S, 8 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.f);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0, 0, 0, 0));  // fundo próprio, com sombra
    bool open = ImGui::BeginPopupModal(id, nullptr,
                                       ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                           ImGuiWindowFlags_NoSavedSettings);
    if (!open) {
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(4);
        return false;
    }
    ImGui::PopStyleColor();  // listas/dicas dentro do modal voltam a ter fundo normal
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 wa = ImGui::GetWindowPos(), wb(wa.x + ImGui::GetWindowWidth(), wa.y + ImGui::GetWindowHeight());
    dl->PushClipRectFullScreen();
    softShadow(dl, wa, wb, 16 * S, 24 * S, 0.11f, 6 * S);
    dl->AddRectFilled(wa, wb, C::panel, 16 * S);
    dl->PopClipRect();
    return true;
}

void App::endModal() {
    ImGui::EndPopup();
    ImGui::PopStyleVar(4);
}

void App::modalTitle(const char* icon, ImU32 iconColor, const char* title) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    if (!icon) {
        text(dl, fBold_, p, C::text, title);
        ImGui::Dummy(ImVec2(0, fBold_->FontSize + 4 * S));
        return;
    }
    const float sz = 34 * S;
    (void)iconColor;  // ícones sem fundo colorido: sempre pretos
    textCentered(dl, fIcon_, p, ImVec2(p.x + sz, p.y + sz), C::black, icon);
    text(dl, fBold_, ImVec2(p.x + sz + 12 * S, p.y + (sz - fBold_->FontSize) * 0.5f), C::text, title);
    ImGui::Dummy(ImVec2(sz, sz));
    ImGui::Dummy(ImVec2(0, 2 * S));
}

bool App::modalButton(const char* label, float width, int style) {
    // style: 0 = neutro, 1 = principal (azul), 2 = perigo (vermelho), 3 = perigo discreto (contorno vermelho)
    const float h = 36 * S;
    ImVec2 p = ImGui::GetCursorScreenPos();
    if (style == 1 || style == 2)
        softShadow(ImGui::GetWindowDrawList(), p, ImVec2(p.x + width, p.y + h), 8 * S, 5 * S, 0.07f, 2 * S);
    ImU32 bg, hov, act, fg, brd;
    switch (style) {
        case 1: bg = C::accent; hov = C::accentHi; act = C::accentDeep; fg = C::white; brd = 0; break;
        case 2: bg = C::rec; hov = withAlpha(C::rec, 0.88f); act = C::rec; fg = C::white; brd = 0; break;
        case 3: bg = C::panel; hov = C::recIdleHover; act = C::recIdleHeld; fg = C::rec; brd = withAlpha(C::rec, 0.55f); break;
        default: bg = C::panel3; hov = C::hover; act = C::hover; fg = C::text; brd = C::border; break;
    }
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(bg));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::ColorConvertU32ToFloat4(hov));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::ColorConvertU32ToFloat4(act));
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(fg));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(brd));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, brd ? 1.f * S : 0.f);
    bool r = ImGui::Button(label, ImVec2(width, h));
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(5);
    return r;
}

void App::modalText(const char* s, ImU32 color) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(color));
    ImGui::TextWrapped("%s", s);
    ImGui::PopStyleColor();
}

// Cartão grande de escolha (formato de exportação).
bool App::choiceCard(const char* id, const char* title, const char* line1, const char* line2, bool selected,
                     ImVec2 size) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos(), e(p.x + size.x, p.y + size.y);
    bool clicked = ImGui::InvisibleButton(id, size);
    bool hov = ImGui::IsItemHovered();
    const float r = 12 * S;
    if (selected || hov) softShadow(dl, p, e, r, selected ? 8 * S : 6 * S, selected ? 0.09f : 0.06f, 2 * S);
    if (selected) {
        // degradê suave na diagonal: um pouco mais claro no alto à esquerda, um pouco mais fundo embaixo à direita
        const int v0 = dl->VtxBuffer.Size;
        dl->AddRectFilled(p, e, C::accent, r);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, p, e, C::accentHi, C::accentDeep);
    } else {
        dl->AddRectFilled(p, e, C::panel, r);
        dl->AddRect(p, e, hov ? C::faint : C::border, r, 0, 1.f * S);
    }
    const ImU32 fg = selected ? C::white : C::text, fgDim = selected ? withAlpha(C::white, 0.82f) : C::dim;
    if (selected) {  // marca de selecionado: círculo branco com "✓" desenhado (fica sempre centralizado)
        const ImVec2 c(e.x - 22 * S, p.y + 22 * S);
        const float cr = 9 * S;
        dl->AddCircleFilled(c, cr, C::white, 24);
        const ImVec2 pts[3] = {ImVec2(c.x - 4.0f * S, c.y + 0.2f * S), ImVec2(c.x - 1.2f * S, c.y + 3.0f * S),
                               ImVec2(c.x + 4.2f * S, c.y - 2.8f * S)};
        dl->AddPolyline(pts, 3, C::accent, ImDrawFlags_None, 1.8f * S);
    }
    const float x = p.x + 20 * S;
    float y = p.y + 20 * S;
    text(dl, fBold_, ImVec2(x, y), fg, title);
    y += fBold_->FontSize + 10 * S;
    text(dl, fSmall_, ImVec2(x, y), fgDim, line1);
    y += fSmall_->FontSize + 5 * S;
    text(dl, fSmall_, ImVec2(x, y), fgDim, line2);
    return clicked;
}

void App::drawExportDialog() {
    static const char* kId = "##exportar";
    if (exportDialogOpen_) {
        ImGui::OpenPopup(kId);
        exportDialogOpen_ = false;
    }
    if (!beginModal(kId, 480.f)) return;
    const float w = ImGui::GetContentRegionAvail().x;
    modalTitle(nullptr, C::accent, "Exportar áudio");
    modalText("Escolha o formato do arquivo:", C::dim);
    ImGui::Dummy(ImVec2(0, 2 * S));

    const ImVec2 card((w - 12 * S) * 0.5f, 104 * S);
    bool go = false;
    if (choiceCard("##wav", "WAV", "Sem perdas \xE2\x80\xA2 24-bit \xE2\x80\xA2 48 kHz",
                   "Para guardar e editar", exp_.format == 0, card))
        exp_.format = 0;
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) go = true;
    ImGui::SameLine(0, 12 * S);
    if (choiceCard("##mp3", "MP3", "320 kbps \xE2\x80\xA2 48 kHz", "Para ouvir e compartilhar",
                   exp_.format == 1, card))
        exp_.format = 1;
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) go = true;

    // resumo
    int64_t from, to;
    exportRange(from, to);
    const double secs = std::max<int64_t>(0, to - from) / (double)kSampleRate;
    const double bytes = exp_.format == 0 ? secs * kSampleRate * 2 * 3 : secs * 320000.0 / 8.0;
    char sz[32];
    if (bytes >= 1024.0 * 1024.0) snprintf(sz, sizeof sz, "%.1f MB", bytes / (1024.0 * 1024.0));
    else snprintf(sz, sizeof sz, "%.0f KB", bytes / 1024.0);
    std::string info = "Duração " + fmtTime(to - from) + "  \xE2\x80\xA2  tamanho aproximado " + sz + "  \xE2\x80\xA2  estéreo";
    ImGui::Dummy(ImVec2(0, 4 * S));
    ImGui::PushFont(fSmall_);
    modalText(info.c_str(), C::dim);
    if (outL_.clip || outR_.clip)
        modalText(ICON_FA_TRIANGLE_EXCLAMATION "  O volume atual está fazendo o áudio clipar: o arquivo sairá distorcido.", C::orange);
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 8 * S));

    const float bw = 130 * S;
    const bool keys = ImGui::IsWindowFocused();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + w - bw * 2 - 8 * S);
    bool cancel = modalButton("Cancelar", bw, 0) || (keys && ImGui::IsKeyPressed(ImGuiKey_Escape, false));
    ImGui::SameLine(0, 8 * S);
    go = modalButton(ICON_FA_FILE_EXPORT "  Exportar...", bw, 1) || go ||
         (keys && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)));
    if (cancel || go) {
        saveSettings();
        ImGui::CloseCurrentPopup();
    }
    if (go && !cancel) startExport();
    endModal();
}

// Nome de projeto válido como nome de arquivo do Windows (sem < > : " / \ | ? * e sem espaço/ponto no fim).
static std::string cleanProjectName(const char* in) {
    std::string r;
    for (const char* c = in; *c; ++c)
        if (!std::strchr("<>:\"/\\|?*", *c) && (unsigned char)*c >= 32) r += *c;
    size_t a = r.find_first_not_of(' ');
    if (a == std::string::npos) return "";
    r = r.substr(a);
    while (!r.empty() && (r.back() == ' ' || r.back() == '.')) r.pop_back();
    return r;
}

void App::drawNameDialog() {
    static const char* kId = "##novoprojeto";
    bool appearing = false;
    if (nameOpen_) {
        ImGui::OpenPopup(kId);
        nameOpen_ = false;
        appearing = true;
    }
    if (!beginModal(kId, 400.f)) return;
    const float w = ImGui::GetContentRegionAvail().x;
    modalTitle(nullptr, C::accent, "Novo projeto");
    modalText("Qual é o nome do projeto?", C::dim);
    ImGui::Dummy(ImVec2(0, 2 * S));

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12 * S, 9 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8 * S);
    ImGui::SetNextItemWidth(w);
    if (appearing || nameRefocus_) ImGui::SetKeyboardFocusHere();  // cursor no campo de nome
    nameRefocus_ = false;
    bool enter = ImGui::InputText("##nome", nameBuf_, sizeof nameBuf_, ImGuiInputTextFlags_EnterReturnsTrue);
    if (ImGui::IsItemEdited()) nameErr_.clear();
    ImGui::PopStyleVar(2);
    if (!nameErr_.empty()) {
        ImGui::PushFont(fSmall_);
        modalText(nameErr_.c_str(), C::errText);
        ImGui::PopFont();
    }
    ImGui::Dummy(ImVec2(0, 8 * S));

    const float bw = 130 * S;
    const bool keys = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
    // botões juntos à direita
    ImGui::SetCursorPosX(ImGui::GetStyle().WindowPadding.x + w - 2 * bw - 8 * S);
    bool cancel = modalButton("Cancelar", bw, 0) || (keys && ImGui::IsKeyPressed(ImGuiKey_Escape, false));
    ImGui::SameLine(0, 8 * S);
    bool create = modalButton(ICON_FA_FILE_CIRCLE_PLUS "  Criar", bw, 1) || enter;
    if (cancel) {
        ImGui::CloseCurrentPopup();
    } else if (create) {
        std::string name = cleanProjectName(nameBuf_);
        if (name.empty()) {
            nameErr_ = "Digite um nome para o projeto.";
            nameRefocus_ = true;
        } else {
            ImGui::CloseCurrentPopup();
            doNewProject();
            projectName_ = name;
            projectNamed_ = true;
            toast("Projeto criado: " + name);
        }
    }
    endModal();
}

void App::drawConfirmDialog() {
    static const char* kId = "##confirmar";
    if (confirmOpen_) {
        ImGui::OpenPopup(kId);
        confirmOpen_ = false;
    }
    if (!beginModal(kId, 460.f)) return;
    const float w = ImGui::GetContentRegionAvail().x;
    modalTitle(nullptr, C::accent, "Salvar alterações?");
    std::string name = path_.empty() ? projectName_ : FileIO::toUtf8(fs::path(path_).filename().wstring());
    std::string msg = "O projeto \"" + name + "\" tem alterações que não foram salvas. " +
                      (pending_ == PendingAction::Close ? "Deseja salvá-las antes de sair?" : "Deseja salvá-las antes de continuar?");
    modalText(msg.c_str(), C::dim);
    ImGui::Dummy(ImVec2(0, 10 * S));

    const float bw = 124 * S;
    const bool keys = ImGui::IsWindowFocused();
    bool discard = modalButton(ICON_FA_TRASH_CAN "  Não salvar", bw, 3);
    ImGui::SameLine(0, 0);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + w - bw * 3 - 8 * S);
    bool cancel = modalButton("Cancelar", bw, 0) || (keys && ImGui::IsKeyPressed(ImGuiKey_Escape, false));
    ImGui::SameLine(0, 8 * S);
    bool save = modalButton(ICON_FA_FLOPPY_DISK "  Salvar", bw, 1) ||
                (keys && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)));
    if (discard || cancel || save) {
        ImGui::CloseCurrentPopup();
        PendingAction a = pending_;
        pending_ = PendingAction::None;
        if (save) {
            if (saveProject(false)) runAction(a);  // se cancelar o "salvar como", a ação não acontece
        } else if (discard) {
            dirty_ = false;
            runAction(a);
        }
    }
    endModal();
}

bool App::requestClose() {
    if (closeNow_) return true;
    if (recording_) stopRecording();
    eng_.stop();
    if (exporting_) {  // termina a exportação antes de fechar
        closeAfterExport_ = true;
        toast("O app vai fechar assim que a exportação terminar.");
        return false;
    }
    requestAction(PendingAction::Close);
    return closeNow_;
}

std::wstring App::windowTitle() const {
    std::wstring name = path_.empty() ? FileIO::fromUtf8(projectName_) : fs::path(path_).filename().wstring();
    return name + (dirty_ ? L" •" : L"") + L" — Simple Recorder";
}

// ============================================================================
// Dispositivos / ganho / visão
// ============================================================================
void App::refreshDevices() {
    std::string inName = inIdx_ >= 0 && inIdx_ < (int)eng_.inputs().size() ? eng_.inputs()[inIdx_].name : "";
    std::string outName = outIdx_ >= 0 && outIdx_ < (int)eng_.outputs().size() ? eng_.outputs()[outIdx_].name : "";
    if (recording_) return;
    eng_.refreshDevices();
    int ni = -1, no = -1;
    for (int i = 0; i < (int)eng_.inputs().size(); ++i)
        if (eng_.inputs()[i].name == inName) ni = i;
    for (int i = 0; i < (int)eng_.outputs().size(); ++i)
        if (eng_.outputs()[i].name == outName) no = i;
    // reabre para garantir que os IDs continuam válidos
    selectInput(ni >= 0 ? ni : (eng_.inputs().empty() ? -1 : 0));
    selectOutput(no >= 0 ? no : (eng_.outputs().empty() ? -1 : 0));
    toast("Lista de dispositivos atualizada.");
}

void App::selectInput(int index) {
    if (recording_) return;
    inputErr_.clear();
    lostInput_.clear();  // escolha manual cancela a reconexão automática
    inIdx_ = index;
    if (index < 0) {
        eng_.closeInput();
        inputErr_ = "Nenhuma entrada disponível.";
        return;
    }
    std::string err;
    if (!eng_.openInput(index, err)) inputErr_ = err;
    eng_.setInputMode(inputMode_);
    inL_ = inR_ = MeterState{};
}

void App::selectOutput(int index) {
    outputErr_.clear();
    outIdx_ = index;
    if (index < 0) {
        eng_.closeOutput();
        outputErr_ = "Nenhuma saída disponível.";
        return;
    }
    std::string err;
    if (!eng_.openOutput(index, err)) outputErr_ = err;
}

void App::setGainDb(float db) {
    db = std::clamp(db, kGainMinDb, kGainMaxDb);
    if (db != gainDb_) dirty_ = true;
    gainDb_ = db;
    eng_.setGain(gainLinear());
}

float App::gainLinear() const { return dbToLin(gainDb_); }

int64_t App::xToFrame(double x) const {
    return std::max<int64_t>(0, (int64_t)std::llround(viewStart_ + (x - laneL_) * fpp_));
}

void App::zoomAt(float x, double factor) {
    double f = viewStart_ + (x - laneL_) * fpp_;
    fpp_ = std::clamp(fpp_ * factor, 0.05, (double)kSampleRate * 3600.0 * 4.0 / std::max(laneW_, 100.f));
    viewStart_ = std::max(0.0, f - (x - laneL_) * fpp_);
}

void App::zoomFit() {
    int64_t end = std::max<int64_t>(track_.end(), kSampleRate * 5);
    fpp_ = std::max(0.05, end * 1.04 / std::max(laneW_, 100.f));
    viewStart_ = 0;
}

void App::toast(const std::string& msg, bool error) {
    toastMsg_ = msg;
    toastErr_ = error;
    toastT_ = error ? 5.f : 2.8f;
}

// ============================================================================
// Quadro principal
// ============================================================================
void App::updateMeters(float dt) {
    float il, ir, ol, orr;
    eng_.takeInputPeaks(il, ir);
    eng_.takeOutputPeaks(ol, orr);
    if (!eng_.isPlaying()) {
        // parado/gravando: o medidor OUT mostra a entrada com o ganho do fader aplicado
        float g = gainLinear();
        ol = il * g;
        orr = ir * g;
    }
    inL_.update(il, dt, 0.999f);
    inR_.update(ir, dt, 0.999f);
    outL_.update(ol, dt, 0.9999f);
    outR_.update(orr, dt, 0.9999f);
}

void App::handleShortcuts() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) return;
    auto pressed = [](ImGuiKey k, bool repeat = false) { return ImGui::IsKeyPressed(k, repeat); };

    if (io.KeyCtrl) {
        if (pressed(ImGuiKey_Z)) io.KeyShift ? redo() : undo();
        if (pressed(ImGuiKey_Y)) redo();
        if (pressed(ImGuiKey_S)) saveProject(io.KeyShift);
        if (pressed(ImGuiKey_O)) openProject();
        if (pressed(ImGuiKey_N)) newProject();
        if (pressed(ImGuiKey_E)) exportAudio();
        if (pressed(ImGuiKey_A) && !track_.empty() && !recording_) {
            hasSel_ = true;
            selA_ = track_.offset;
            selB_ = track_.end();
        }
        if (pressed(ImGuiKey_Equal) || pressed(ImGuiKey_KeypadAdd)) zoomAt(laneL_ + laneW_ * 0.5f, 0.5);
        if (pressed(ImGuiKey_Minus) || pressed(ImGuiKey_KeypadSubtract)) zoomAt(laneL_ + laneW_ * 0.5f, 2.0);
        if (pressed(ImGuiKey_0)) zoomFit();
        return;
    }
    if (pressed(ImGuiKey_Space)) togglePlay();
    if (pressed(ImGuiKey_R)) toggleRecord();
    if (pressed(ImGuiKey_Delete) || pressed(ImGuiKey_Backspace)) deleteSelection(io.KeyShift);
    if (pressed(ImGuiKey_Escape)) hasSel_ = false;
    if (pressed(ImGuiKey_Home)) seek(0);
    if (pressed(ImGuiKey_End)) seek(track_.end());
    int64_t step = io.KeyShift ? kSampleRate / 10 : kSampleRate / 100;  // 100 ms / 10 ms
    if (pressed(ImGuiKey_LeftArrow, true)) nudgeTrack(-step);
    if (pressed(ImGuiKey_RightArrow, true)) nudgeTrack(step);
}

void App::frame() {
    ImGuiIO& io = ImGui::GetIO();
    const float dt = std::min(io.DeltaTime, 0.1f);
    time_ += dt;
    if (toastT_ > 0.f) toastT_ -= dt;
    updateMeters(dt);
    handleShortcuts();

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##root", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNavInputs);
    ImGui::PopStyleVar();

    const ImVec2 p0 = vp->WorkPos, sz = vp->WorkSize;
    const float tbH = 64 * S, sbH = 30 * S, hdrW = 292 * S;
    drawToolbar(p0, ImVec2(p0.x + sz.x, p0.y + tbH));
    drawHeader(ImVec2(p0.x, p0.y + tbH), ImVec2(p0.x + hdrW, p0.y + sz.y - sbH));
    drawLane(ImVec2(p0.x + hdrW, p0.y + tbH), ImVec2(p0.x + sz.x, p0.y + sz.y - sbH));
    drawStatusBar(ImVec2(p0.x, p0.y + sz.y - sbH), ImVec2(p0.x + sz.x, p0.y + sz.y));
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        // sombra do painel lateral sobre a faixa (à direita dele)
        const ImU32 s0 = IM_COL32(24, 30, 52, 20), s1 = IM_COL32(24, 30, 52, 0);
        dl->AddRectFilledMultiColor(ImVec2(p0.x + hdrW, p0.y + tbH), ImVec2(p0.x + hdrW + 10 * S, p0.y + sz.y - sbH), s0, s1, s1, s0);
        edgeShadow(dl, p0.x, p0.x + sz.x, p0.y + tbH, 10 * S, 0.10f, true);          // sob a barra superior
        edgeShadow(dl, p0.x, p0.x + sz.x, p0.y + sz.y - sbH, 6 * S, 0.05f, false);   // sobre a barra de status
    }
    drawExportDialog();
    drawConfirmDialog();
    drawNameDialog();
    drawOverlays();

    ImGui::SetCursorScreenPos(p0);
    ImGui::Dummy(ImVec2(1, 1));
    ImGui::End();
}

// ============================================================================
// Widgets
// ============================================================================
// style: 0 = neutro, 1 = transporte (circular), 2 = gravação
bool App::iconButton(const char* id, const char* icon, ImVec2 pos, ImVec2 size, const char* tip, int style,
                     bool enabled, bool active) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::SetCursorScreenPos(pos);
    ImGui::PushID(id);
    bool clicked = ImGui::InvisibleButton("##b", size) && enabled;
    bool hov = ImGui::IsItemHovered() && enabled, held = ImGui::IsItemActive() && enabled;
    ImGui::PopID();
    ImVec2 b(pos.x + size.x, pos.y + size.y);
    float round = style == 0 ? 7.f * S : size.y * 0.5f;
    ImU32 bgc, fg = enabled ? C::text : C::faint;
    if (style == 2) {
        bgc = active ? (held ? C::rec : withAlpha(C::rec, 0.85f + 0.15f * std::sin(time_ * 6.f)))
                     : (held ? C::recIdleHeld : hov ? C::recIdleHover : C::panel3);
        fg = active ? C::white : C::rec;
    } else if (style == 1) {
        bgc = active ? C::accent : held ? C::accent : hov ? C::hover : C::panel3;
        if (active && hov) bgc = C::accentHi;
        fg = active || held ? C::white : fg;
    } else {
        bgc = held ? C::hover : hov ? C::panel3 : 0;
        if (active) bgc = withAlpha(C::accent, 0.25f);
    }
    if (bgc) dl->AddRectFilled(pos, b, bgc, round);
    ImFont* f = style == 0 ? fIcon_ : fIconLg_;
    textCentered(dl, f, pos, b, fg, icon);
    if (tip && ImGui::IsItemHovered()) ImGui::SetItemTooltip("%s", tip);
    return clicked;
}

// Caixa de seleção de dispositivo no visual do app: ícone, nome e seta discreta; lista com ✓ no item atual.
bool App::deviceCombo(const char* id, const char* icon, const std::vector<AudioDevice>& devs, int current, float width,
                      int& chosen) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool disabled = (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;  // dentro de BeginDisabled(true)
    const float h = 40 * S, r = 10 * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), e(p.x + width, p.y + h);
    ImGui::PushID(id);
    const bool clicked = ImGui::InvisibleButton("##field", ImVec2(width, h));
    const bool hov = ImGui::IsItemHovered() && !disabled;
    const bool open = ImGui::IsPopupOpen("##list");
    if (clicked && !disabled) ImGui::OpenPopup("##list");
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    // campo
    const float a = disabled ? 0.5f : 1.f;
    dl->AddRectFilled(p, e, open ? C::panel : hov ? C::panel3 : C::panel2, r);
    dl->AddRect(p, e, open ? C::accent : hov ? C::faint : C::border, r, 0, open ? 1.5f * S : 1.f * S);
    const float isz = 26 * S;
    const ImVec2 ia(p.x + 7 * S, p.y + (h - isz) * 0.5f), ib(ia.x + isz, ia.y + isz);
    textCentered(dl, fIcon_, ia, ib, withAlpha(C::black, a), icon);
    const char* name = current >= 0 && current < (int)devs.size() ? devs[current].name.c_str() : "Nenhum dispositivo";
    const float tx = ib.x + 10 * S, chevX = e.x - 26 * S;
    dl->PushClipRect(ImVec2(tx, p.y), ImVec2(chevX - 6 * S, e.y), true);
    text(dl, fUI_, ImVec2(tx, p.y + (h - fUI_->FontSize) * 0.5f), withAlpha(C::text, a), name);
    dl->PopClipRect();
    textCentered(dl, fSmall_, ImVec2(chevX, p.y), ImVec2(e.x - 8 * S, e.y), withAlpha(open ? C::accent : C::dim, a),
                 open ? ICON_FA_CHEVRON_UP : ICON_FA_CHEVRON_DOWN);
    if (hov && textSize(fUI_, name).x > chevX - 6 * S - tx) ImGui::SetItemTooltip("%s", name);

    // lista
    bool changed = false;
    ImGui::SetNextWindowPos(ImVec2(p.x, e.y + 6 * S));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0), ImVec2(std::max(width, 380 * S), 420 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6 * S, 6 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 12 * S);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 2 * S));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0, 0, 0, 0));  // fundo e sombra desenhados à mão
    if (ImGui::BeginPopup("##list", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImDrawList* pl = ImGui::GetWindowDrawList();
        const ImVec2 wa = ImGui::GetWindowPos(), wb(wa.x + ImGui::GetWindowWidth(), wa.y + ImGui::GetWindowHeight());
        pl->PushClipRectFullScreen();
        softShadow(pl, wa, wb, 12 * S, 14 * S, 0.12f, 5 * S);
        pl->AddRectFilled(wa, wb, C::panel, 12 * S);
        pl->AddRect(wa, wb, C::border, 12 * S);
        pl->PopClipRect();
        // todas as linhas com a mesma largura: a do campo ou a do nome mais longo (com limite)
        const float rowH = 34 * S;
        float rowW = std::max(width - 12 * S, 0.f);
        for (const auto& d : devs)
            rowW = std::max(rowW, std::min(40 * S + textSize(fUI_, d.name.c_str()).x + (d.isDefault ? 70 * S : 0.f) + 16 * S,
                                           368 * S));
        for (int i = 0; i < (int)devs.size(); ++i) {
            ImGui::PushID(i);
            const ImVec2 ra = ImGui::GetCursorScreenPos();
            const float w = rowW;
            if (ImGui::InvisibleButton("##row", ImVec2(w, rowH))) {
                chosen = i;
                changed = i != current;
                ImGui::CloseCurrentPopup();
            }
            const bool rh = ImGui::IsItemHovered(), sel = i == current;
            const ImVec2 rb(ra.x + w, ra.y + rowH);
            if (sel) pl->AddRectFilled(ra, rb, withAlpha(C::accent, 0.10f), 8 * S);
            else if (rh) pl->AddRectFilled(ra, rb, C::panel3, 8 * S);
            if (sel)
                textCentered(pl, fSmall_, ImVec2(ra.x + 4 * S, ra.y), ImVec2(ra.x + 30 * S, rb.y), C::accent, ICON_FA_CHECK);
            const float nx = ra.x + 32 * S, ny = ra.y + (rowH - fUI_->FontSize) * 0.5f;
            pl->PushClipRect(ImVec2(nx, ra.y), ImVec2(rb.x - 8 * S, rb.y), true);
            text(pl, fUI_, ImVec2(nx, ny), sel ? C::accent : C::text, devs[i].name.c_str());
            if (devs[i].isDefault) {
                const float tw = textSize(fUI_, devs[i].name.c_str()).x;
                const char* tag = "PADRÃO";
                const ImVec2 ts = textSize(fSmall_, tag);
                const ImVec2 ta(nx + tw + 10 * S, ra.y + (rowH - ts.y) * 0.5f - 2 * S);
                pl->AddRectFilled(ta, ImVec2(ta.x + ts.x + 12 * S, ta.y + ts.y + 4 * S), C::panel3, 5 * S);
                text(pl, fSmall_, ImVec2(ta.x + 6 * S, ta.y + 2 * S), C::dim, tag);
            }
            pl->PopClipRect();
            ImGui::PopID();
        }
        if (devs.empty()) {
            ImGui::Dummy(ImVec2(rowW, 4 * S));
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 10 * S);
            ImGui::TextDisabled("Nenhum dispositivo encontrado");
            ImGui::Dummy(ImVec2(rowW, 4 * S));
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(4);
    ImGui::PopID();
    return changed;
}

void App::drawMeter(ImVec2 p, ImVec2 size, const MeterState& m) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 b(p.x + size.x, p.y + size.y);
    dl->AddRectFilled(p, b, C::well, 3.f * S);
    auto yOf = [&](float db) { return b.y - std::clamp((db + 60.f) / 60.f, 0.f, 1.f) * size.y; };
    float ly = yOf(m.level);
    // zonas: verde < -12 dB, amarelo -12..-3, vermelho > -3
    struct Zone {
        float lo, hi;
        ImU32 c;
    } zones[] = {{-60.f, -12.f, C::green}, {-12.f, -3.f, C::yellow}, {-3.f, 0.f, C::rec}};
    for (auto& z : zones) {
        float y0 = yOf(z.hi), y1 = yOf(z.lo);
        dl->AddRectFilled(ImVec2(p.x, y0), ImVec2(b.x, y1), withAlpha(z.c, 0.10f));
        float top = std::max(ly, y0);
        if (top < y1) dl->AddRectFilled(ImVec2(p.x, top), ImVec2(b.x, y1), z.c);
    }
    // segmentação estilo LED
    for (float y = b.y - 3.f * S; y > p.y; y -= 3.f * S)
        dl->AddLine(ImVec2(p.x, y), ImVec2(b.x, y), withAlpha(C::well, 0.63f), 1.f);
    if (m.hold > -59.f) {
        float hy = yOf(m.hold);
        ImU32 hc = m.hold > -3.f ? C::rec : m.hold > -12.f ? C::yellow : C::green;
        dl->AddRectFilled(ImVec2(p.x, hy - 1.f * S), ImVec2(b.x, hy + 1.f * S), hc);
    }
}

bool App::clipLed(const char* id, ImVec2 p, ImVec2 size, const MeterState& a, const MeterState& b) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::SetCursorScreenPos(p);
    bool clicked = ImGui::InvisibleButton(id, size);
    ImVec2 e(p.x + size.x, p.y + size.y);
    bool clip = a.clip || b.clip;
    bool nearClip = !clip && (a.hold > -3.f || b.hold > -3.f);
    ImU32 c = clip ? C::rec : nearClip ? C::orange : C::ledOff;
    if (clip || nearClip) dl->AddRectFilled(ImVec2(p.x - 2 * S, p.y - 2 * S), ImVec2(e.x + 2 * S, e.y + 2 * S), withAlpha(c, 0.25f), 5.f * S);
    dl->AddRectFilled(p, e, c, 3.f * S);
    textCentered(dl, fSmall_, p, e, clip || nearClip ? C::white : C::ledOffText, "CLIP");
    if (ImGui::IsItemHovered())
        ImGui::SetItemTooltip(clip ? "Clipou! O sinal passou de 0 dBFS. Clique para limpar."
                                   : nearClip ? "Perto de clipar (acima de -3 dBFS)." : "Indicador de clipagem. Clique para limpar.");
    return clicked;
}

void App::drawFader(ImVec2 p, ImVec2 size) {
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float knobH = 30 * S, knobW = size.x;
    const float top = p.y + knobH * 0.5f, bot = p.y + size.y - knobH * 0.5f, travel = bot - top;
    const float cx = p.x + size.x * 0.5f;

    ImGui::SetCursorScreenPos(p);
    ImGui::InvisibleButton("##fader", size);
    bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    float pos = faderDbToPos(gainDb_);
    float ky = bot - pos * travel;

    if (ImGui::IsItemActivated() && std::fabs(io.MousePos.y - ky) > knobH * 0.5f) {
        setGainDb(faderPosToDb((bot - io.MousePos.y) / travel));  // clique no trilho: salta para lá
        faderJumped_ = true;
    } else if (act && io.MouseDelta.y != 0.f) {
        float k = (io.KeyCtrl || io.KeyShift) ? 0.15f : 1.f;  // Ctrl/Shift = ajuste fino
        setGainDb(faderPosToDb(pos - io.MouseDelta.y / travel * k));
    }
    if (hov && ImGui::IsMouseDoubleClicked(0)) setGainDb(0.f);
    if (hov && io.MouseWheel != 0.f) {
        float base = gainDb_ <= kGainMinDb + 0.1f ? -60.5f : gainDb_;
        setGainDb(std::round((base + io.MouseWheel * (io.KeyShift ? 0.1f : 0.5f)) * 10.f) / 10.f);
    }
    if (hov || act) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    if (hov && !act) ImGui::SetItemTooltip("Arraste para ajustar o volume da faixa\nCtrl+arrastar: ajuste fino\nRoda do mouse: ±0,5 dB\nDuplo clique: 0 dB");

    pos = faderDbToPos(gainDb_);
    ky = bot - pos * travel;
    // trilho
    dl->AddRectFilled(ImVec2(cx - 3 * S, top), ImVec2(cx + 3 * S, bot), C::well, 3 * S);
    ImU32 fillC = gainDb_ > 0.05f ? C::orange : C::accent;
    dl->AddRectFilled(ImVec2(cx - 3 * S, ky), ImVec2(cx + 3 * S, bot), withAlpha(fillC, 0.75f), 3 * S);
    // marcas
    const float ticks[] = {24, 12, 6, 0, -6, -12, -24, -40, kGainMinDb};
    for (float t : ticks) {
        float y = bot - faderDbToPos(t) * travel;
        float w = t == 0.f ? 12 * S : 7 * S;
        dl->AddLine(ImVec2(cx - 6 * S - w, y), ImVec2(cx - 6 * S, y), t == 0.f ? C::dim : C::faint, 1.f);
        dl->AddLine(ImVec2(cx + 6 * S, y), ImVec2(cx + 6 * S + w, y), t == 0.f ? C::dim : C::faint, 1.f);
        char lbl[8];
        if (t <= kGainMinDb) snprintf(lbl, sizeof lbl, "-\xE2\x88\x9E");
        else snprintf(lbl, sizeof lbl, t > 0 ? "+%d" : "%d", (int)t);
        ImVec2 ts = textSize(fSmall_, lbl);
        text(dl, fSmall_, ImVec2(p.x - ts.x - 6 * S, y - ts.y * 0.5f), t == 0.f ? C::text : C::dim, lbl);
    }
    // botão do fader
    ImVec2 ka(p.x, ky - knobH * 0.5f), kb(p.x + knobW, ky + knobH * 0.5f);
    dl->AddRectFilled(ImVec2(ka.x, ka.y + 3 * S), ImVec2(kb.x, kb.y + 3 * S), C::knobShadow, 6 * S);
    dl->AddRectFilledMultiColor(ka, kb, C::knobTop, C::knobTop, C::knobBot, C::knobBot);
    dl->AddRect(ka, kb, act || hov ? C::accentHi : C::knobBorder, 4 * S, 0, 1.2f * S);
    for (int i = -1; i <= 1; ++i) {
        float y = ky + i * 5 * S;
        dl->AddLine(ImVec2(ka.x + 7 * S, y), ImVec2(kb.x - 7 * S, y),
                    i == 0 ? C::knobCenter : C::knobGroove, i == 0 ? 2.f * S : 1.f * S);
    }
}

// ============================================================================
// Barra superior
// ============================================================================
void App::drawToolbar(ImVec2 a, ImVec2 b) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, C::panel);
    const float cy = (a.y + b.y) * 0.5f;
    const ImVec2 bs(34 * S, 34 * S);
    float x = a.x + 18 * S;

    bool idle = !recording_ && !exporting_;
    if (iconButton("new", ICON_FA_FILE_CIRCLE_PLUS, ImVec2(x, cy - bs.y / 2), bs, "Novo projeto (Ctrl+N)", 0, idle)) newProject();
    x += bs.x + 4 * S;
    if (iconButton("open", ICON_FA_FOLDER_OPEN, ImVec2(x, cy - bs.y / 2), bs, "Abrir projeto (Ctrl+O)", 0, idle)) openProject();
    x += bs.x + 4 * S;
    if (iconButton("save", ICON_FA_FLOPPY_DISK, ImVec2(x, cy - bs.y / 2), bs, "Salvar projeto (Ctrl+S)\nCtrl+Shift+S: salvar como", 0, idle))
        saveProject(ImGui::GetIO().KeyShift);
    x += bs.x + 4 * S;
    if (iconButton("export", ICON_FA_FILE_EXPORT, ImVec2(x, cy - bs.y / 2), bs, "Exportar WAV / MP3 (Ctrl+E)", 0,
                   idle && !track_.empty()))
        exportAudio();
    x += bs.x + 14 * S;
    dl->AddLine(ImVec2(x, cy - 14 * S), ImVec2(x, cy + 14 * S), C::border);
    x += 14 * S;
    if (iconButton("undo", ICON_FA_ROTATE_LEFT, ImVec2(x, cy - bs.y / 2), bs, "Desfazer (Ctrl+Z)", 0, !undo_.empty() && !recording_)) undo();
    x += bs.x + 4 * S;
    if (iconButton("redo", ICON_FA_ROTATE_RIGHT, ImVec2(x, cy - bs.y / 2), bs, "Refazer (Ctrl+Y)", 0, !redo_.empty() && !recording_)) redo();
    x += bs.x + 14 * S;
    dl->AddLine(ImVec2(x, cy - 14 * S), ImVec2(x, cy + 14 * S), C::border);
    x += 14 * S;
    if (iconButton("refresh", ICON_FA_ARROWS_ROTATE, ImVec2(x, cy - bs.y / 2), bs,
                   "Atualizar dispositivos de áudio\n(use depois de conectar ou religar a interface)", 0, !recording_))
        refreshDevices();
    x += bs.x;

    // transporte + cronômetro, centralizados
    const float tw = 40 * S, bigW = 46 * S;
    char tbuf[32];
    snprintf(tbuf, sizeof tbuf, "%s", fmtTime(playhead_).c_str());
    const float timeW = std::max(monoWidth(fBig_, tbuf), monoWidth(fBig_, "00:00.000")) + 36 * S;
    const float groupW = tw + 8 * S + bigW + 8 * S + bigW + 16 * S + timeW;
    float gx = std::max(x + 60 * S, (a.x + b.x) * 0.5f - groupW * 0.5f);
    if (iconButton("home", ICON_FA_BACKWARD_STEP, ImVec2(gx, cy - tw / 2), ImVec2(tw, tw), "Voltar ao início (Home)", 1, !recording_))
        seek(0);
    gx += tw + 8 * S;
    bool playing = eng_.isPlaying();
    if (iconButton("play", playing ? ICON_FA_PAUSE : ICON_FA_PLAY, ImVec2(gx, cy - bigW / 2), ImVec2(bigW, bigW),
                   playing ? "Pausar (Espaço)" : "Tocar (Espaço)", 1, true, playing))
        togglePlay();
    gx += bigW + 8 * S;
    if (iconButton("rec", recording_ ? ICON_FA_STOP : ICON_FA_CIRCLE, ImVec2(gx, cy - bigW / 2), ImVec2(bigW, bigW),
                   recording_ ? "Parar gravação (R)" : "Gravar (R)", 2, !exporting_, recording_))
        toggleRecord();
    gx += bigW + 16 * S;

    // cronômetro
    ImVec2 ta(gx, cy - 22 * S), tb(gx + timeW, cy + 22 * S);
    dl->AddRectFilled(ta, tb, C::well, 10 * S);
    dl->PushClipRect(ta, tb, true);
    edgeShadow(dl, ta.x, tb.x, ta.y, 5 * S, 0.06f, true);  // sombra interna no topo
    dl->PopClipRect();
    dl->AddRect(ta, tb, recording_ ? withAlpha(C::rec, 0.6f) : C::border, 10 * S);
    float tx = ta.x + 18 * S;
    monoText(dl, fBig_, ImVec2(tx, cy - fBig_->FontSize * 0.5f), recording_ ? C::rec : C::text, tbuf);
    if (recording_) {
        float alpha = 0.5f + 0.5f * std::sin(time_ * 6.f);
        dl->AddCircleFilled(ImVec2(tb.x - 9 * S, ta.y + 9 * S), 3.5f * S, withAlpha(C::rec, alpha));
    }

    // zoom à direita
    float rx = b.x - 18 * S - bs.x;
    if (iconButton("fit", ICON_FA_EXPAND, ImVec2(rx, cy - bs.y / 2), bs, "Ajustar à tela (Ctrl+0)", 0)) zoomFit();
    rx -= bs.x + 4 * S;
    if (iconButton("zin", ICON_FA_MAGNIFYING_GLASS_PLUS, ImVec2(rx, cy - bs.y / 2), bs, "Aproximar (Ctrl/Alt + roda, Ctrl+=)", 0))
        zoomAt(laneL_ + laneW_ * 0.5f, 0.5);
    rx -= bs.x + 4 * S;
    if (iconButton("zout", ICON_FA_MAGNIFYING_GLASS_MINUS, ImVec2(rx, cy - bs.y / 2), bs, "Afastar (Ctrl/Alt + roda, Ctrl+-)", 0))
        zoomAt(laneL_ + laneW_ * 0.5f, 2.0);
}

// ============================================================================
// Painel da faixa (esquerda)
// ============================================================================
void App::drawHeader(ImVec2 a, ImVec2 b) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, C::panel);
    const ImVec2 ca = a, cb = b;
    const float pad = 18 * S, w = (b.x - a.x) - pad * 2;
    float x = a.x + pad, y = a.y + 18 * S;

    auto label = [&](const char* s) {
        text(dl, fSmall_, ImVec2(x + 2 * S, y), C::dim, s);
        y += 20 * S;
    };

    // entrada
    label("ENTRADA DE ÁUDIO");
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    ImGui::BeginDisabled(recording_);
    int chosen = -1;
    const float comboH = 40 * S;
    if (deviceCombo("##input", ICON_FA_MICROPHONE, eng_.inputs(), inIdx_, w, chosen)) selectInput(chosen);
    y += comboH + 14 * S;

    ImGui::EndDisabled();

    // saída
    label("SAÍDA (MONITOR)");
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    chosen = -1;
    if (deviceCombo("##output", ICON_FA_HEADPHONES, eng_.outputs(), outIdx_, w, chosen)) selectOutput(chosen);
    y += comboH + 6 * S;

    std::string err = !inputErr_.empty() ? inputErr_ : outputErr_;
    if (!err.empty()) {
        std::string t = std::string(ICON_FA_TRIANGLE_EXCLAMATION) + " " + err;
        dl->PushClipRect(ImVec2(x, y), ImVec2(x + w, y + 18 * S), true);
        text(dl, fSmall_, ImVec2(x, y + 2 * S), C::orange, t.c_str());
        dl->PopClipRect();
        if (ImGui::IsMouseHoveringRect(ImVec2(x, y), ImVec2(x + w, y + 18 * S))) ImGui::SetTooltip("%s", err.c_str());
    }
    y += 22 * S;
    dl->AddLine(ImVec2(x, y), ImVec2(x + w, y), C::border);
    y += 14 * S;

    drawMixer(ImVec2(ca.x, y), ImVec2(cb.x, cb.y - 16 * S));
}

void App::drawMixer(ImVec2 a, ImVec2 b) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float scaleW = 30 * S, faderW = 40 * S, gap1 = 26 * S, barW = 11 * S, barGap = 3 * S, pairW = barW * 2 + barGap,
                gap2 = 18 * S, scale2W = 26 * S;
    const float total = scaleW + faderW + gap1 + pairW + gap2 + pairW + scale2W;
    float x0 = std::floor(a.x + ((b.x - a.x) - total) * 0.5f);
    const float fx = x0 + scaleW, inX = fx + faderW + gap1, outX = inX + pairW + gap2, sx = outX + pairW + 9 * S;

    // cabeçalhos
    float y = a.y;
    textCentered(dl, fSmall_, ImVec2(fx - 10 * S, y), ImVec2(fx + faderW + 10 * S, y + 14 * S), C::dim, "VOLUME");
    textCentered(dl, fSmall_, ImVec2(inX - 6 * S, y), ImVec2(inX + pairW + 6 * S, y + 14 * S), C::dim, "IN");
    textCentered(dl, fSmall_, ImVec2(outX - 6 * S, y), ImVec2(outX + pairW + 6 * S, y + 14 * S), C::dim, "OUT");
    y += 20 * S;

    // LEDs de clip
    const float ledH = 16 * S;
    if (clipLed("##clipin", ImVec2(inX - 3 * S, y), ImVec2(pairW + 6 * S, ledH), inL_, inR_)) {
        inL_.reset();
        inR_.reset();
    }
    if (clipLed("##clipout", ImVec2(outX - 3 * S, y), ImVec2(pairW + 6 * S, ledH), outL_, outR_)) {
        outL_.reset();
        outR_.reset();
    }
    // valor do ganho
    {
        std::string g = fmtDb(gainDb_ <= kGainMinDb + 0.05f ? -120.f : gainDb_) + " dB";
        ImVec2 ga(fx - 10 * S, y - 1 * S), gb(fx + faderW + 10 * S, y + ledH + 1 * S);
        dl->AddRectFilled(ga, gb, gainDb_ > 0.05f ? withAlpha(C::orange, 0.18f) : C::panel3, 5 * S);
        textCentered(dl, fSmall_, ga, gb, gainDb_ > 0.05f ? C::orange : C::text, g.c_str());
    }
    y += ledH + 12 * S;

    const float bottomH = 40 * S;
    const float h = std::max(80 * S, b.y - y - bottomH);
    drawFader(ImVec2(fx, y), ImVec2(faderW, h));

    const float mTop = y + 15 * S, mH = h - 30 * S;  // alinha a área útil dos medidores com o curso do fader
    drawMeter(ImVec2(inX, mTop), ImVec2(barW, mH), inL_);
    drawMeter(ImVec2(inX + barW + barGap, mTop), ImVec2(barW, mH), inR_);
    drawMeter(ImVec2(outX, mTop), ImVec2(barW, mH), outL_);
    drawMeter(ImVec2(outX + barW + barGap, mTop), ImVec2(barW, mH), outR_);
    // escala dos medidores
    for (float t : {0.f, -3.f, -6.f, -12.f, -18.f, -24.f, -36.f, -48.f, -60.f}) {
        float yy = mTop + mH - (t + 60.f) / 60.f * mH;
        char lbl[8];
        snprintf(lbl, sizeof lbl, "%d", (int)t);
        text(dl, fSmall_, ImVec2(sx, yy - fSmall_->FontSize * 0.5f), t == 0.f ? C::text : C::faint, lbl);
    }

    // leitura dos picos máximos (clique para zerar)
    y += h + 10 * S;
    auto readout = [&](const char* id, float x, const MeterState& l, const MeterState& r, bool isOut) {
        float mx = std::max(l.maxDb, r.maxDb);
        bool over = isOut ? mx >= -0.001f : mx >= -0.01f;
        ImVec2 ra(x - 8 * S, y), rb(x + pairW + 8 * S, y + 20 * S);
        ImGui::SetCursorScreenPos(ra);
        bool clicked = ImGui::InvisibleButton(id, ImVec2(rb.x - ra.x, rb.y - ra.y));
        dl->AddRectFilled(ra, rb, over ? withAlpha(C::rec, 0.22f) : mx > -3.f ? withAlpha(C::orange, 0.18f) : C::panel3, 5 * S);
        textCentered(dl, fSmall_, ra, rb, over ? C::rec : mx > -3.f ? C::orange : C::text, fmtDb(mx).c_str());
        if (ImGui::IsItemHovered()) ImGui::SetItemTooltip("Pico máximo (dBFS). Clique para zerar.");
        return clicked;
    };
    if (readout("##rin", inX, inL_, inR_, false)) {
        inL_.reset();
        inR_.reset();
    }
    if (readout("##rout", outX, outL_, outR_, true)) {
        outL_.reset();
        outR_.reset();
    }
}

// ============================================================================
// Linha do tempo / forma de onda (centro)
// ============================================================================
void App::drawLane(ImVec2 a, ImVec2 b) {
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rulerH = 30 * S, scrollH = 16 * S;
    laneL_ = a.x;
    laneW_ = b.x - a.x;
    const ImVec2 ra = a, rb(b.x, a.y + rulerH);              // régua
    const ImVec2 ta(a.x, rb.y), tb(b.x, b.y - scrollH);      // área da faixa
    const ImVec2 sa(a.x, tb.y), sb = b;                      // barra de rolagem
    const bool playing = eng_.isPlaying();
    // altura da faixa: ajustável pela borda de baixo, com mínimo; o resto da área fica livre
    const float minH = kTrackMinH * S, maxH = std::max(minH, (tb.y - ta.y) - 6 * S);
    const float stripH = std::clamp(trackH_ * S, minH, maxH);
    const float sy1 = ta.y + stripH;  // borda inferior da faixa

    // acompanha o cursor durante a reprodução/gravação
    if ((playing || recording_) && drag_ == Drag::None) {
        double px = frameToX((double)playhead_);
        if (px > b.x - 30 * S || px < a.x) viewStart_ = std::max(0.0, playhead_ - laneW_ * 0.1 * fpp_);
    }

    // roda do mouse: rolar / Ctrl ou Alt = zoom
    if (ImGui::IsMouseHoveringRect(a, b) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
        if (io.MouseWheel != 0.f && (io.KeyCtrl || io.KeyAlt)) zoomAt(io.MousePos.x, std::pow(0.8, io.MouseWheel));
        else if (io.MouseWheel != 0.f || io.MouseWheelH != 0.f) {
            float d = io.MouseWheelH != 0.f ? -io.MouseWheelH : -io.MouseWheel;
            viewStart_ = std::max(0.0, viewStart_ + d * 90 * S * fpp_);
        }
    }

    dl->AddRectFilled(a, b, C::bg);
    edgeShadow(dl, ta.x, tb.x, sy1, 12 * S, 0.09f, true);  // a faixa "flutua" sobre o fundo
    dl->AddRectFilled(ta, ImVec2(tb.x, sy1), C::panel);

    // ---------------- régua ----------------
    dl->AddRectFilled(ra, rb, C::panel2);
    dl->AddLine(ImVec2(ra.x, rb.y - 1), ImVec2(rb.x, rb.y - 1), C::border);
    const double pxPerSec = kSampleRate / fpp_;
    // intervalo entre marcas principais (s) e quantas subdivisões
    static const struct {
        double step;
        int div;
    } steps[] = {{0.001, 5}, {0.002, 4}, {0.005, 5}, {0.01, 5}, {0.02, 4}, {0.05, 5}, {0.1, 5}, {0.2, 4},
                 {0.5, 5},   {1, 4},     {2, 4},     {5, 5},    {10, 5},   {15, 3},    {30, 3},   {60, 4},
                 {120, 4},   {300, 5},   {600, 5},   {1200, 4}, {1800, 3}, {3600, 4}};
    double step = 3600;
    int div = 4;
    for (auto& s : steps)
        if (s.step * pxPerSec >= 90 * S) {
            step = s.step;
            div = s.div;
            break;
        }
    const double minor = step / div;
    const double t0 = viewStart_ / kSampleRate;
    int64_t i0 = (int64_t)std::floor(t0 / minor);
    dl->PushClipRect(a, b, true);
    for (int64_t i = i0;; ++i) {
        double t = i * minor;
        float x = (float)frameToX(t * kSampleRate);
        if (x > b.x) break;
        bool major = (i % div) == 0;
        dl->AddLine(ImVec2(x, rb.y - (major ? 10 : 5) * S), ImVec2(x, rb.y - 1), major ? C::dim : C::faint);
        if (major) {
            dl->AddLine(ImVec2(x, ta.y), ImVec2(x, sy1), C::grid);
            int64_t ms = (int64_t)std::llround(t * 1000.0);
            char lbl[32];
            if (step < 1.0) snprintf(lbl, sizeof lbl, "%d:%02d.%03d", (int)(ms / 60000), (int)(ms / 1000 % 60), (int)(ms % 1000));
            else snprintf(lbl, sizeof lbl, "%d:%02d", (int)(ms / 60000), (int)(ms / 1000 % 60));
            text(dl, fSmall_, ImVec2(x + 4 * S, ra.y + 6 * S), C::dim, lbl);
        }
    }

    // ---------------- faixa ----------------
    const float clipTop = ta.y + 8 * S, clipBot = sy1 - 8 * S, hdrH = 22 * S;
    const bool hasAudio = !track_.empty();
    const float cx0 = (float)frameToX((double)track_.offset), cx1 = (float)frameToX((double)track_.end());

    if (hasAudio) {
        const ImU32 base = recording_ ? C::rec : C::accent;
        ImVec2 ca(std::max(cx0, a.x - 10 * S), clipTop), cb(std::min(cx1, b.x + 10 * S), clipBot);
        dl->AddRectFilled(ca, cb, withAlpha(base, 0.10f), 8 * S);
        dl->AddRectFilled(ca, ImVec2(cb.x, clipTop + hdrH), withAlpha(base, 0.32f), 8 * S, ImDrawFlags_RoundCornersTop);
        dl->AddRect(ca, cb, withAlpha(base, 0.55f), 8 * S, 0, 1.f * S);
        // título do clipe (alça para mover)
        std::string title = std::string(ICON_FA_GRIP_LINES_VERTICAL) + "  " + (recording_ ? "Gravando..." : "Gravação") + "   " +
                            fmtTime(track_.frames(), true);
        dl->PushClipRect(ImVec2(std::max(ca.x, a.x), clipTop), ImVec2(std::min(cb.x, b.x), clipTop + hdrH), true);
        text(dl, fSmall_, ImVec2(std::max(ca.x, a.x) + 10 * S, clipTop + (hdrH - fSmall_->FontSize) * 0.5f), C::text, title.c_str());
        dl->PopClipRect();

        // forma de onda (já com o ganho do fader aplicado; acima de 0 dBFS fica vermelha)
        const float wTop = clipTop + hdrH + 6 * S, wBot = clipBot - 6 * S, mid = (wTop + wBot) * 0.5f, half = (wBot - wTop) * 0.5f;
        const float g = gainLinear();
        dl->AddLine(ImVec2(std::max(cx0, a.x), mid), ImVec2(std::min(cx1, b.x), mid), withAlpha(C::wave, 0.25f));
        const ImU32 waveC = recording_ ? C::waveRec : C::wave;
        int px0 = (int)std::max(std::floor(cx0), a.x), px1 = (int)std::min(std::ceil(cx1), b.x);
        if (fpp_ >= 1.0) {
            for (int px = px0; px < px1; ++px) {
                double f0 = viewStart_ + (px - laneL_) * fpp_ - track_.offset;
                int64_t la = (int64_t)std::floor(f0), lb = (int64_t)std::floor(f0 + fpp_);
                if (lb <= la) lb = la + 1;
                float lo, hi;
                peaks_.range(track_, la, lb, lo, hi);
                lo *= g;
                hi *= g;
                bool over = hi > 1.f || lo < -1.f;
                float y0 = mid - std::min(hi, 1.f) * half, y1 = mid - std::max(lo, -1.f) * half;
                if (y1 - y0 < 1.f) y1 = y0 + 1.f;
                dl->AddRectFilled(ImVec2((float)px, y0), ImVec2((float)px + 1.f, y1), over ? C::rec : waveC);
            }
        } else {
            // zoom muito próximo: desenha as amostras individualmente
            ImVec2 prev;
            bool hasPrev = false;
            int64_t f0 = std::max<int64_t>(0, (int64_t)std::floor(viewStart_ - track_.offset) - 1);
            int64_t f1 = std::min<int64_t>(track_.frames(), (int64_t)std::ceil(viewStart_ + laneW_ * fpp_ - track_.offset) + 2);
            for (int64_t f = f0; f < f1; ++f) {
                const float* s = track_.data.data() + f * kChannels;
                float v = std::clamp((s[0] + s[1]) * 0.5f * g, -1.f, 1.f);
                ImVec2 pt((float)frameToX((double)(f + track_.offset)), mid - v * half);
                if (hasPrev) dl->AddLine(prev, pt, waveC, 1.5f * S);
                if (fpp_ < 0.12) dl->AddCircleFilled(pt, 2.5f * S, waveC);
                prev = pt;
                hasPrev = true;
            }
        }
    } else if (!recording_) {
        // estado vazio: mensagem abaixo da faixa (ou dentro dela, se não houver espaço)
        const char* l1 = "Pressione  R  para começar a gravar";
        if (tb.y - sy1 < 170 * S) {
            textCentered(dl, fBold_, ImVec2(a.x, ta.y), ImVec2(b.x, sy1), C::dim, l1);
        } else {
        ImVec2 c((a.x + b.x) * 0.5f, (sy1 + tb.y) * 0.5f - 40 * S);
        textCentered(dl, fIconLg_, ImVec2(c.x - 30, c.y - 30), ImVec2(c.x + 30, c.y + 30), C::black, ICON_FA_MICROPHONE);
        ImVec2 s1 = textSize(fBold_, l1);
        text(dl, fBold_, ImVec2(c.x - s1.x * 0.5f, c.y + 48 * S), C::text, l1);
        std::string l2 = inIdx_ >= 0 && inIdx_ < (int)eng_.inputs().size() ? "Entrada: " + eng_.inputs()[inIdx_].name
                                                                            : std::string("Escolha uma entrada de áudio no painel à esquerda");
        ImVec2 s2 = textSize(fUI_, l2.c_str());
        text(dl, fUI_, ImVec2(c.x - s2.x * 0.5f, c.y + 72 * S), C::dim, l2.c_str());
        }
    }

    // seleção
    if (hasSel_) {
        float x0 = (float)frameToX((double)std::min(selA_, selB_)), x1 = (float)frameToX((double)std::max(selA_, selB_));
        dl->AddRectFilled(ImVec2(x0, ta.y), ImVec2(x1, sy1), C::selFill);
        dl->AddRectFilled(ImVec2(x0, ra.y), ImVec2(x1, rb.y), withAlpha(C::accent, 0.35f));
        dl->AddLine(ImVec2(x0, ta.y), ImVec2(x0, sy1), withAlpha(C::accentHi, 0.9f), 1.f);
        dl->AddLine(ImVec2(x1, ta.y), ImVec2(x1, sy1), withAlpha(C::accentHi, 0.9f), 1.f);
    }

    // cursor de reprodução
    {
        float px = std::floor((float)frameToX((double)playhead_)) + 0.5f;
        ImU32 pc = recording_ ? C::rec : C::playhead;
        dl->AddLine(ImVec2(px, ra.y + 4 * S), ImVec2(px, sy1), pc, 1.5f * S);
        dl->AddTriangleFilled(ImVec2(px - 6 * S, rb.y - 12 * S), ImVec2(px + 6 * S, rb.y - 12 * S), ImVec2(px, rb.y - 3 * S), pc);
    }
    // borda inferior da faixa (arrastável)
    const ImVec2 m = io.MousePos;
    const bool overHandle = !recording_ && ImGui::IsMouseHoveringRect(ta, tb) && std::fabs(m.y - sy1) <= 5 * S;
    const bool handleHot = overHandle || drag_ == Drag::Resize;
    dl->AddLine(ImVec2(a.x, sy1), ImVec2(b.x, sy1), handleHot ? C::accent : C::border, handleHot ? 2.f * S : 1.f);
    {
        float hx = (a.x + b.x) * 0.5f;
        dl->AddRectFilled(ImVec2(hx - 18 * S, sy1 - 2 * S), ImVec2(hx + 18 * S, sy1 + 2 * S), handleHot ? C::accent : C::faint, 2 * S);
    }
    dl->PopClipRect();

    // ---------------- interação: régua ----------------
    ImGui::SetCursorScreenPos(ra);
    ImGui::InvisibleButton("##ruler", ImVec2(rb.x - ra.x, rb.y - ra.y));
    if (ImGui::IsItemActive() && !recording_) seek(xToFrame(io.MousePos.x));
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    // ---------------- interação: faixa ----------------
    ImGui::SetCursorScreenPos(ta);
    ImGui::InvisibleButton("##track", ImVec2(tb.x - ta.x, tb.y - ta.y));
    const bool overClip = hasAudio && m.x >= cx0 && m.x <= cx1 && m.y >= clipTop && m.y <= clipBot;
    const bool overHeader = overClip && m.y <= clipTop + hdrH;
    if (ImGui::IsItemHovered() && overHandle) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        if (drag_ == Drag::None) ImGui::SetItemTooltip("Arraste para mudar a altura da faixa (duplo clique: padrão)");
        if (ImGui::IsMouseDoubleClicked(0)) {
            trackH_ = kTrackDefaultH;
            saveSettings();
        }
    } else if (ImGui::IsItemHovered() && !recording_ && (overHeader || (io.KeyAlt && overClip))) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    } else if (ImGui::IsItemHovered() && !recording_ && hasSel_ && m.y < sy1 &&
               m.x >= frameToX((double)std::min(selA_, selB_)) && m.x <= frameToX((double)std::max(selA_, selB_))) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);  // sobre a área selecionada
        if (drag_ == Drag::None) ImGui::SetItemTooltip("Área selecionada \xE2\x80\x94 Delete apaga, Ctrl+E exporta");
    }
    if (ImGui::IsItemHovered() && overHeader && drag_ == Drag::None && !recording_)
        ImGui::SetItemTooltip("Clique para selecionar a faixa inteira; arraste para movê-la no tempo");

    if (ImGui::IsItemActivated() && !recording_) {
        dragX0_ = m.x;
        if (overHandle) {
            drag_ = Drag::Resize;
            dragY0_ = m.y;
            resizeOrig_ = stripH / S;
        } else if (overHeader || (io.KeyAlt && overClip)) {
            drag_ = Drag::Move;
            moveOrig_ = track_.offset;
            moveStarted_ = false;
        } else {
            drag_ = Drag::Select;
            int64_t f = xToFrame(m.x);
            if (io.KeyShift && hasSel_) selB_ = f;
            else {
                selA_ = selB_ = f;
                hasSel_ = false;
            }
        }
    }
    if (ImGui::IsItemActive()) {
        if (drag_ == Drag::Resize) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
            trackH_ = std::clamp(resizeOrig_ + (m.y - dragY0_) / S, kTrackMinH, maxH / S);
        } else if (drag_ == Drag::Move) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            if (std::fabs(m.x - dragX0_) > 3 * S) moveStarted_ = true;  // abaixo disso é um clique
            int64_t n = moveStarted_ ? std::max<int64_t>(0, moveOrig_ + (int64_t)std::llround((m.x - dragX0_) * fpp_)) : moveOrig_;
            if (n != track_.offset) {
                std::lock_guard<std::mutex> lk(eng_.trackMutex());
                track_.offset = n;
            }
        } else if (drag_ == Drag::Select) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
            // rolagem automática nas bordas
            if (m.x > b.x - 20 * S) viewStart_ += (m.x - (b.x - 20 * S)) * fpp_ * 0.5;
            if (m.x < a.x + 20 * S) viewStart_ = std::max(0.0, viewStart_ - ((a.x + 20 * S) - m.x) * fpp_ * 0.5);
            selB_ = xToFrame(m.x);
            if (std::fabs(m.x - dragX0_) > 3 * S) hasSel_ = true;
        }
    }
    if (ImGui::IsItemDeactivated()) {
        if (drag_ == Drag::Resize) {
            saveSettings();  // vale para este e para os próximos projetos
        } else if (drag_ == Drag::Move && track_.offset != moveOrig_) {
            Snapshot s;
            s.offset = moveOrig_;
            pushUndo(std::move(s));
            dirty_ = true;
        } else if (drag_ == Drag::Move && !moveStarted_) {
            // clique (sem arrastar) na barra do clipe: seleciona a faixa inteira (Delete apaga tudo)
            hasSel_ = true;
            selA_ = track_.offset;
            selB_ = track_.end();
        } else if (drag_ == Drag::Select) {
            if (!hasSel_ || selA_ == selB_) {
                hasSel_ = false;
                seek(selA_);
            } else {
                if (selA_ > selB_) std::swap(selA_, selB_);
                seek(selA_);
            }
        }
        drag_ = Drag::None;
    }

    // ---------------- barra de rolagem ----------------
    dl->AddRectFilled(sa, sb, C::bg);
    const double viewFrames = laneW_ * fpp_;
    const double content = std::max({(double)track_.end(), (double)playhead_, viewStart_ + viewFrames}) + viewFrames * 0.25;
    const float trackW = sb.x - sa.x - 8 * S;
    const float thumbW = std::max(30.f * S, (float)(viewFrames / content) * trackW);
    const float thumbX = sa.x + 4 * S + (float)(viewStart_ / std::max(1.0, content - viewFrames)) * (trackW - thumbW);
    ImGui::SetCursorScreenPos(sa);
    ImGui::InvisibleButton("##scroll", ImVec2(sb.x - sa.x, sb.y - sa.y));
    if (ImGui::IsItemActivated()) {
        dragX0_ = m.x;
        scrollOrig_ = viewStart_;
        if (m.x < thumbX || m.x > thumbX + thumbW)  // clique fora do polegar: pula para lá
            scrollOrig_ = viewStart_ = std::max(0.0, (m.x - sa.x - thumbW * 0.5) / (trackW - thumbW) * (content - viewFrames));
    }
    if (ImGui::IsItemActive())
        viewStart_ = std::max(0.0, scrollOrig_ + (m.x - dragX0_) / std::max(1.f, trackW - thumbW) * (content - viewFrames));
    bool sh = ImGui::IsItemHovered() || ImGui::IsItemActive();
    dl->AddRectFilled(ImVec2(thumbX, sa.y + 4 * S), ImVec2(thumbX + thumbW, sb.y - 4 * S), sh ? C::hover : C::panel3, 4 * S);
}

// ============================================================================
// Barra de status e sobreposições
// ============================================================================
void App::drawStatusBar(ImVec2 a, ImVec2 b) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, C::panel);
    const float cy = (a.y + b.y) * 0.5f - fSmall_->FontSize * 0.5f;
    char left[160];
    snprintf(left, sizeof left, "v%s  \xE2\x80\xA2  %d kHz  \xE2\x80\xA2  32-bit float  \xE2\x80\xA2  %s  \xE2\x80\xA2  %s", APP_VERSION,
             kSampleRate / 1000, inputMode_ == 0 ? "Estéreo" : "Mono", eng_.backendName());
    text(dl, fSmall_, ImVec2(a.x + 18 * S, cy), C::dim, left);

    const char* hints = ICON_FA_KEYBOARD "   Espaço tocar/pausar   R gravar   Arrastar selecionar   Delete apagar   "
                                         "Shift+Delete apagar e juntar   ← → mover faixa   Ctrl+Z desfazer";
    ImVec2 hs = textSize(fSmall_, hints);
    float hx = (a.x + b.x) * 0.5f - hs.x * 0.5f;
    if (hx > a.x + 18 * S + textSize(fSmall_, left).x + 20 * S) text(dl, fSmall_, ImVec2(hx, cy), C::faint, hints);

    std::string right;
    if (hasSel_) right = "Seleção: " + fmtTime(std::abs(selB_ - selA_));
    else if (!track_.empty()) right = "Início: " + fmtTime(track_.offset) + "   Fim: " + fmtTime(track_.end());
    ImVec2 rs = textSize(fSmall_, right.c_str());
    text(dl, fSmall_, ImVec2(b.x - rs.x - 18 * S, cy), C::dim, right.c_str());
}

void App::drawOverlays() {
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 br(vp->WorkPos.x + vp->WorkSize.x, vp->WorkPos.y + vp->WorkSize.y);

    if (toastT_ > 0.f && !toastMsg_.empty()) {
        float alpha = std::min(1.f, toastT_ / 0.3f);
        std::string t = std::string(toastErr_ ? ICON_FA_CIRCLE_XMARK : ICON_FA_CIRCLE_CHECK) + "   " + toastMsg_;
        ImVec2 ts = textSize(fUI_, t.c_str());
        ImVec2 tb(br.x - 24 * S, br.y - 50 * S), ta(tb.x - ts.x - 32 * S, tb.y - ts.y - 20 * S);
        softShadow(dl, ta, tb, 12 * S, 12 * S, 0.16f * alpha, 4 * S);
        dl->AddRectFilled(ta, tb, withAlpha(C::panel, alpha), 12 * S);
        dl->AddRect(ta, tb, withAlpha(toastErr_ ? C::rec : C::accent, 0.7f * alpha), 10 * S, 0, 1.f * S);
        text(dl, fUI_, ImVec2(ta.x + 16 * S, ta.y + 10 * S), withAlpha(toastErr_ ? C::errText : C::text, alpha), t.c_str());
    }

    if (exporting_) {
        ImVec2 c(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f);
        ImVec2 a(c.x - 170 * S, c.y - 44 * S), b(c.x + 170 * S, c.y + 44 * S);
        dl->AddRectFilled(vp->WorkPos, br, IM_COL32(24, 30, 52, 70));
        softShadow(dl, a, b, 14 * S, 22 * S, 0.22f, 8 * S);
        dl->AddRectFilled(a, b, C::panel, 14 * S);
        dl->AddRect(a, b, C::border, 12 * S);
        char t[64];
        snprintf(t, sizeof t, "%s   Exportando... %d%%", ICON_FA_FILE_EXPORT, (int)(exportProgress_.load() * 100.f));
        text(dl, fBold_, ImVec2(a.x + 22 * S, a.y + 18 * S), C::text, t);
        ImVec2 pa(a.x + 22 * S, b.y - 28 * S), pb(b.x - 22 * S, b.y - 20 * S);
        dl->AddRectFilled(pa, pb, C::well, 4 * S);
        dl->AddRectFilled(pa, ImVec2(pa.x + (pb.x - pa.x) * exportProgress_.load(), pb.y), C::accent, 4 * S);
    }
}
