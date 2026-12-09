# Simple Recorder

A minimalist single-track audio recorder for Windows, written in C++.

## Building

Requirements: Visual Studio 2022 or newer with the "Desktop development with C++" workload (it already includes CMake, Ninja and vcpkg).

```
build.bat
```

Every build updates the **release version** at `release\SimpleRecorder.exe`. It is a single file with the fonts and icons embedded and no DLLs, so you can copy it anywhere. The version is shown in the status bar and in Properties → Details, and it is set in `CMakeLists.txt`.

## Usage

The app opens straight into an empty, untitled project. You give it a name when you save it for the first time, or when you start a new one with Ctrl+N.

| Action | How |
|---|---|
| Record / stop | **R** (records from the playhead, overwriting whatever is there) |
| Play / pause | **Space** |
| Go to start / end | **Home** / **End** |
| Select | Click and drag on the track (Shift+click extends). A single click on the clip bar selects the whole track |
| Delete selection | **Delete** (leaves silence) · **Shift+Delete** (deletes and closes the gap) |
| Move the track in time | Drag the clip bar (or Alt+drag), or **← →** (10 ms; 100 ms with Shift) |
| Track volume | Fader from −∞ to +24 dB. Double-click resets to 0 dB; Ctrl+drag for fine control; the mouse wheel changes 0.5 dB |
| Zoom | Ctrl or Alt + mouse wheel, Ctrl+= / Ctrl+- and Ctrl+0 (fit to screen) |
| Track height | Drag the bottom edge of the track (double-click resets it). The height is saved and applies to future projects |
| Undo / redo | Ctrl+Z / Ctrl+Y |
| New / open / save / export | Ctrl+N (asks for the project name) / Ctrl+O / Ctrl+S (Ctrl+Shift+S = save as) / Ctrl+E |
| Refresh audio devices | The ⟳ button in the toolbar (use it after connecting or turning on your interface) |

**Meters:** IN shows the raw input; OUT shows the signal after the fader (during playback, what is playing). The **CLIP** LED turns orange above −3 dBFS and red (latched) when the signal goes over 0 dBFS. Click it to clear. With the volume above 0 dB, the waveform turns red where it would clip.

**Input:** if a Roland TRI-CAPTURE is connected, it is selected automatically. Recording is always stereo (inputs 1 + 2).

**Project (`.srproj`):** a binary file with the audio in lossless 32-bit float, plus the volume, the track position, the selected devices and the view.

**Export (Ctrl+E):** opens a menu where you only choose **WAV** (24-bit, 48 kHz, stereo, lossless) or **MP3** (320 kbps, 48 kHz, stereo). The export goes from 0:00 to the end of the track, with the fader volume applied. The chosen format is remembered for next time.

## Libraries and licenses (all free for personal use)

| Component | License |
|---|---|
| [miniaudio](https://miniaud.io) (audio, WASAPI) | Public domain / MIT-0 |
| [Dear ImGui](https://github.com/ocornut/imgui) (user interface) | MIT |
| [LAME](https://lame.sourceforge.io) (MP3, via vcpkg) | LGPL. The MP3 patents expired in 2017 |
| [Font Awesome Free 6](https://fontawesome.com) (icons) | SIL OFL 1.1 (font) / CC BY 4.0 (icons) |
| [Inter](https://rsms.me/inter/) (text font) | SIL OFL 1.1 |
| [IconFontCppHeaders](https://github.com/juliettef/IconFontCppHeaders) | zlib |
