cmake_minimum_required(VERSION 3.21)
# Versão do app: aumente a cada alteração (aparece na barra de status e nas propriedades do .exe).
project(SimpleRecorder VERSION 1.12.1 LANGUAGES C CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# runtime estático: um único .exe, sem DLLs extras
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

find_package(mp3lame CONFIG REQUIRED)

set(IMGUI_DIR ${CMAKE_SOURCE_DIR}/third_party/imgui)

# version.h e app.rc gerados (o .rc embute as fontes no executável)
set(FONTS_DIR ${CMAKE_SOURCE_DIR}/assets/fonts)
set(ICON_DIR ${CMAKE_SOURCE_DIR}/assets/icon)
configure_file(src/version.h.in ${CMAKE_BINARY_DIR}/generated/version.h @ONLY)
configure_file(src/app.rc.in ${CMAKE_BINARY_DIR}/generated/app.rc @ONLY)

add_executable(SimpleRecorder WIN32
    src/main.cpp
    src/App.cpp
    src/AudioEngine.cpp
    src/FileIO.cpp
    ${CMAKE_BINARY_DIR}/generated/app.rc
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
    ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp
)

target_include_directories(SimpleRecorder PRIVATE
    src
    ${CMAKE_BINARY_DIR}/generated
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
    third_party/miniaudio
    third_party/icons
)

target_compile_definitions(SimpleRecorder PRIVATE
    NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
    IMGUI_DEFINE_MATH_OPERATORS
)
target_compile_options(SimpleRecorder PRIVATE $<$<COMPILE_LANGUAGE:C,CXX>:/utf-8 /W3>)

target_link_libraries(SimpleRecorder PRIVATE mp3lame::mp3lame d3d11 dxgi dwmapi comdlg32 ole32)

# o .rc depende das fontes e da versão: recompila se algo mudar
set_source_files_properties(${CMAKE_BINARY_DIR}/generated/app.rc PROPERTIES
    OBJECT_DEPENDS "${CMAKE_BINARY_DIR}/generated/version.h;${FONTS_DIR}/Inter-Medium.ttf;${FONTS_DIR}/Inter-SemiBold.ttf;${FONTS_DIR}/fa-solid-900.ttf;${ICON_DIR}/app.ico")

# Versão de release sempre atualizada: todo build copia o .exe (arquivo único, fontes embutidas) para release/
add_custom_command(TARGET SimpleRecorder POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_SOURCE_DIR}/release
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SimpleRecorder> ${CMAKE_SOURCE_DIR}/release/SimpleRecorder.exe
    COMMENT "Atualizando release/SimpleRecorder.exe (v${PROJECT_VERSION})"
)
