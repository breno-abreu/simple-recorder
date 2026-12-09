// FileIO.h - projeto (.srproj), exportação WAV/MP3 e diálogos de arquivo do Windows.
#pragma once
#include <windows.h>

#include <atomic>
#include <string>

#include "Track.h"

// Configurações do menu de exportação (salvas nas preferências).
struct ExportSettings {
    int format = 0;      // 0 = WAV, 1 = MP3
    int wavBits = 1;     // 0 = 16-bit, 1 = 24-bit, 2 = 32-bit float
    int mp3Preset = 0;   // índice em kMp3Presets
    int sampleRate = 1;  // 0 = 44,1 kHz, 1 = 48 kHz
    int channels = 0;    // 0 = estéreo, 1 = mono
    int range = 0;       // 0 = projeto inteiro (desde 0:00), 1 = só o áudio, 2 = seleção

    struct Mp3Preset {
        const char* label;
        int kbps;        // taxa (CBR) ou média aproximada (VBR), para estimar o tamanho
        int vbrQuality;  // -1 = CBR; senão qualidade VBR do LAME (0 = melhor)
    };
    static constexpr int kMp3PresetCount = 6;
    static constexpr Mp3Preset kMp3Presets[kMp3PresetCount] = {
        {"320 kbps (CBR) \xE2\x80\x94 máxima", 320, -1}, {"256 kbps (CBR)", 256, -1}, {"192 kbps (CBR)", 192, -1},
        {"128 kbps (CBR) \xE2\x80\x94 arquivo pequeno", 128, -1}, {"VBR V0 \xE2\x80\x94 qualidade máxima variável", 245, 0},
        {"VBR V2 \xE2\x80\x94 alta qualidade variável", 190, 2}};
    int sampleRateHz() const { return sampleRate == 0 ? 44100 : 48000; }
};

struct ProjectData {
    Track track;
    float gainDb = 0.f;
    int inputMode = 0;
    std::string inputName, outputName;
    int64_t playhead = 0;
    double viewStart = 0.0, framesPerPixel = 480.0;
};

namespace FileIO {

bool saveProject(const std::wstring& path, const ProjectData& p, std::string& err);
bool loadProject(const std::wstring& path, ProjectData& p, std::string& err);

// Renderiza o trecho [from, to) da linha do tempo (com o ganho aplicado) e grava no formato pedido.
bool exportAudio(const std::wstring& path, const Track& t, float gain, const ExportSettings& es, int64_t from, int64_t to,
                 std::atomic<float>* progress, std::string& err);

// Diálogos nativos. 'filter' usa o formato do Win32 ("Nome\0*.ext\0...\0").
// Retornam caminho vazio se o usuário cancelar.
std::wstring openDialog(HWND owner, const wchar_t* filter, const wchar_t* defExt);
std::wstring saveDialog(HWND owner, const wchar_t* filter, const wchar_t* defExt, const std::wstring& initialName,
                        int& filterIndex);

std::string toUtf8(const std::wstring& w);
std::wstring fromUtf8(const std::string& s);

}  // namespace FileIO
