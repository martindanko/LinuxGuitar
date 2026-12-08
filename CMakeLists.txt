cmake_minimum_required(VERSION 3.16)
project(GuitarStudio C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include(GNUInstallDirs)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Native build optimized for the current CPU. -fopenmp-simd only enables "#pragma omp simd"; no OpenMP runtime needed.
set(GS_OPT_FLAGS -march=native -fno-math-errno -fno-trapping-math -ffp-contract=fast -fopenmp-simd)
set(CMAKE_CXX_FLAGS_RELEASE "-O3 -g1")
set(CMAKE_C_FLAGS_RELEASE "-O3")

find_package(PkgConfig REQUIRED)
pkg_check_modules(ALSA REQUIRED IMPORTED_TARGET alsa)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
pkg_check_modules(PULSE REQUIRED IMPORTED_TARGET libpulse-simple libpulse)
pkg_check_modules(DBUS REQUIRED IMPORTED_TARGET dbus-1)
find_package(OpenGL REQUIRED)
find_package(ZLIB REQUIRED)
find_package(Threads REQUIRED)

function(gs_target_defaults tgt)
    target_compile_options(${tgt} PRIVATE ${GS_OPT_FLAGS} -Wall -Wextra -Wno-unused-parameter)
    target_include_directories(${tgt} PUBLIC ${CMAKE_SOURCE_DIR}/src)
endfunction()

# Static library per module; configures fine even while a module has no .cpp files yet
function(gs_library name)
    file(GLOB _src CONFIGURE_DEPENDS ${ARGN})
    set(_stub ${CMAKE_BINARY_DIR}/stub_${name}.cpp)
    if(NOT EXISTS ${_stub})
        file(WRITE ${_stub} "// generated empty file\n")
    endif()
    add_library(${name} STATIC ${_src} ${_stub})
    gs_target_defaults(${name})
endfunction()

# ---------------------------------------------------------------- module libraries
# DSP + effects
gs_library(gs_common src/common/*.cpp)
target_link_libraries(gs_common PUBLIC Threads::Threads ZLIB::ZLIB)

gs_library(gs_fx src/dsp/*.cpp src/fx/*.cpp)

# NAM captures (NeuralAmpModelerCore, MIT; fetched into third_party/nam by scripts/fetch_deps.sh). Built as its own
# library: NAM wants C++20 and Eigen, the rest of the app stays C++17. NAM_SAMPLE_FLOAT must be the same everywhere.
set(NAM_DIR ${CMAKE_SOURCE_DIR}/third_party/nam)
if(EXISTS ${NAM_DIR}/NAM/dsp.h)
    file(GLOB NAM_SOURCES ${NAM_DIR}/NAM/*.cpp ${NAM_DIR}/NAM/*/*.cpp)
    add_library(gs_nam STATIC ${NAM_SOURCES})
    set_target_properties(gs_nam PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
    target_compile_definitions(gs_nam PUBLIC NAM_SAMPLE_FLOAT PRIVATE NAM_ENABLE_A2_FAST)
    target_include_directories(gs_nam PUBLIC ${NAM_DIR})
    target_include_directories(gs_nam SYSTEM PUBLIC ${NAM_DIR}/Dependencies/eigen ${NAM_DIR}/Dependencies/nlohmann)
    target_compile_options(gs_nam PRIVATE -O3 -ffast-math -w)
    target_compile_options(gs_nam PUBLIC -include ${CMAKE_SOURCE_DIR}/src/fx/nam/JsonAssert.h)
    # The effect itself lives in gs_fx, compiled as C++20 because it includes NAM's headers
    target_sources(gs_fx PRIVATE src/fx/nam/NamCapture.cpp)
    set_source_files_properties(src/fx/nam/NamCapture.cpp PROPERTIES COMPILE_OPTIONS "-std=c++20;-Wno-terminate")
    target_compile_definitions(gs_fx PUBLIC GS_WITH_NAM)
    # NAM registers its model types (WaveNet, LSTM, ...) from static initialisers; link all of it, or a plain static
    # link drops them and every capture fails with "no config parser registered"
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.24)
        target_link_libraries(gs_fx PUBLIC "$<LINK_LIBRARY:WHOLE_ARCHIVE,gs_nam>")
    else()
        target_link_libraries(gs_fx PUBLIC -Wl,--whole-archive gs_nam -Wl,--no-whole-archive)
    endif()
else()
    message(WARNING "third_party/nam is missing: building without NAM captures (run scripts/fetch_deps.sh)")
endif()
target_link_libraries(gs_fx PUBLIC gs_common)
target_link_libraries(gs_fx PUBLIC Threads::Threads)

# Song model + import (gtab / ASCII tab / MusicXML / MIDI / Guitar Pro)
gs_library(gs_song src/song/*.cpp)
target_link_libraries(gs_song PUBLIC gs_common ZLIB::ZLIB)

# Pitch / onset analysis
gs_library(gs_analysis src/analysis/*.cpp)
target_link_libraries(gs_analysis PUBLIC gs_common Threads::Threads)

# Practice: transport / scoring / reference synth / metronome
gs_library(gs_practice src/practice/*.cpp)
target_link_libraries(gs_practice PUBLIC gs_song gs_analysis)

# Audio engine: direct ALSA / device reservation / rtkit / card mixer / PulseAudio bridge
gs_library(gs_audio src/audio/*.cpp)
target_link_libraries(gs_audio PUBLIC gs_fx gs_practice PkgConfig::ALSA PkgConfig::PULSE PkgConfig::DBUS Threads::Threads ${CMAKE_DL_LIBS})

# ---------------------------------------------------------------- Dear ImGui
set(IMGUI_DIR ${CMAKE_SOURCE_DIR}/third_party/imgui)
if(NOT EXISTS ${IMGUI_DIR}/imgui.h)
    message(FATAL_ERROR "Dear ImGui is missing; run scripts/fetch_deps.sh first")
endif()
add_library(imgui STATIC
    ${IMGUI_DIR}/imgui.cpp ${IMGUI_DIR}/imgui_draw.cpp ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp ${IMGUI_DIR}/imgui_demo.cpp
    ${IMGUI_DIR}/backends/imgui_impl_sdl2.cpp ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends)
target_link_libraries(imgui PUBLIC PkgConfig::SDL2 OpenGL::GL ${CMAKE_DL_LIBS})

# ---------------------------------------------------------------- 3D guitar scene (OpenGL 3.3, GLM)
set(GLM_DIR ${CMAKE_SOURCE_DIR}/third_party/glm)
if(NOT EXISTS ${GLM_DIR}/glm/glm.hpp)
    message(FATAL_ERROR "GLM is missing; run scripts/fetch_deps.sh first")
endif()
gs_library(gs_scene src/scene/*.cpp)
target_include_directories(gs_scene SYSTEM PUBLIC ${GLM_DIR})
target_link_libraries(gs_scene PUBLIC PkgConfig::SDL2 OpenGL::GL)

# ---------------------------------------------------------------- application
if(EXISTS ${CMAKE_SOURCE_DIR}/src/main.cpp)
    file(GLOB GS_UI_SRC CONFIGURE_DEPENDS src/ui/*.cpp)
    add_executable(guitarstudio src/main.cpp ${GS_UI_SRC})
    gs_target_defaults(guitarstudio)
    target_link_libraries(guitarstudio PRIVATE gs_audio gs_scene imgui)
    # Once installed, the built-in lessons are found relative to the executable, so any install prefix works
    file(RELATIVE_PATH GS_LESSON_DIR_REL ${CMAKE_INSTALL_FULL_BINDIR} ${CMAKE_INSTALL_FULL_DATADIR}/guitarstudio/lessons)
    target_compile_definitions(guitarstudio PRIVATE GS_ASSET_DIR="${CMAKE_SOURCE_DIR}/assets" GS_LESSON_DIR_REL="${GS_LESSON_DIR_REL}")
    # The 128 px icon is compiled in as the window icon (main.cpp)
    set(GS_ICON_PNG ${CMAKE_SOURCE_DIR}/packaging/icons/hicolor/128x128/apps/guitarstudio.png)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${GS_ICON_PNG})
    file(READ ${GS_ICON_PNG} _icon_hex HEX)
    string(REGEX REPLACE "(..)" "0x\\1," _icon_hex "${_icon_hex}")
    file(WRITE ${CMAKE_BINARY_DIR}/gs_app_icon.cpp.tmp
        "// Generated by CMake from packaging/icons/hicolor/128x128/apps/guitarstudio.png\n"
        "namespace gs {\nextern const unsigned char kAppIconPng[];\nextern const unsigned kAppIconPngSize;\n"
        "const unsigned char kAppIconPng[] = {${_icon_hex}};\nconst unsigned kAppIconPngSize = sizeof(kAppIconPng);\n}\n")
    configure_file(${CMAKE_BINARY_DIR}/gs_app_icon.cpp.tmp ${CMAKE_BINARY_DIR}/gs_app_icon.cpp COPYONLY)  # rewritten only on change
    target_sources(guitarstudio PRIVATE ${CMAKE_BINARY_DIR}/gs_app_icon.cpp)

    # ------------------------------------------------------------ install (install.sh wraps this; keep its uninstall list in sync)
    install(TARGETS guitarstudio RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(DIRECTORY assets/songs/ DESTINATION ${CMAKE_INSTALL_DATADIR}/guitarstudio/lessons)
    install(DIRECTORY packaging/icons/hicolor DESTINATION ${CMAKE_INSTALL_DATADIR}/icons)
    install(FILES packaging/guitarstudio-mime.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages RENAME guitarstudio.xml)
    # The desktop entry starts the binary by absolute path. It is generated at install time so that a prefix
    # given only to "cmake --install --prefix" still ends up in it.
    install(CODE "
        set(GS_EXEC \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}/guitarstudio\")
        configure_file(\"${CMAKE_SOURCE_DIR}/packaging/guitarstudio.desktop.in\" \"${CMAKE_BINARY_DIR}/guitarstudio.desktop\" @ONLY)")
    install(FILES ${CMAKE_BINARY_DIR}/guitarstudio.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
endif()

# ---------------------------------------------------------------- tests
# Run with: ctest --test-dir build   (all offline: no sound card needed)
# test_engine drives the real sound card through ALSA (hw:PCH,0), so it is built but only registered with CTest when
# GS_HARDWARE_TESTS is on: cmake -DGS_HARDWARE_TESTS=ON, then ctest -L hardware
option(GS_HARDWARE_TESTS "Register tests that need audio hardware (ALSA) with CTest" OFF)
enable_testing()
macro(gs_test name)
    if(EXISTS ${CMAKE_SOURCE_DIR}/tests/${name}.cpp)
        add_executable(${name} tests/${name}.cpp)
        gs_target_defaults(${name})
        target_link_libraries(${name} PRIVATE ${ARGN})
        target_compile_definitions(${name} PRIVATE GS_ASSET_DIR="${CMAKE_SOURCE_DIR}/assets")
        add_test(NAME ${name} COMMAND ${name})
        set_tests_properties(${name} PROPERTIES LABELS offline TIMEOUT 600)
    endif()
endmacro()
gs_test(test_common gs_common)
gs_test(test_fx gs_fx)
gs_test(test_looper gs_audio)
gs_test(test_alsa_calib gs_audio)
if(TARGET gs_nam)
    gs_test(test_nam gs_fx)
    target_compile_definitions(test_nam PRIVATE GS_NAM_DIR="${NAM_DIR}")
endif()
gs_test(test_song gs_song)
gs_test(test_export gs_song)
gs_test(test_lead gs_practice)
gs_test(test_analysis gs_analysis)
gs_test(test_practice gs_practice)
gs_test(test_strum gs_practice)
gs_test(test_phrase gs_practice)
gs_test(test_chordcheck gs_practice)
gs_test(test_recognition gs_practice)
gs_test(test_scene gs_scene)
# Settings load/save (the UI's settings file, without the UI)
add_executable(test_settings tests/test_settings.cpp src/ui/Settings.cpp)
gs_target_defaults(test_settings)
target_link_libraries(test_settings PRIVATE gs_practice)
add_test(NAME test_settings COMMAND test_settings)
set_tests_properties(test_settings PROPERTIES LABELS offline TIMEOUT 60)
# Needs the sound card
add_executable(test_engine tests/test_engine.cpp)
gs_target_defaults(test_engine)
target_link_libraries(test_engine PRIVATE gs_audio)
target_compile_definitions(test_engine PRIVATE GS_ASSET_DIR="${CMAKE_SOURCE_DIR}/assets")
if(GS_HARDWARE_TESTS)
    add_test(NAME test_engine COMMAND test_engine)
    set_tests_properties(test_engine PROPERTIES LABELS hardware TIMEOUT 120)
endif()

# ---------------------------------------------------------------- tools
# Real round-trip latency through a cable loop (see the comment at the top of the file)
add_executable(latency_test tools/latency_test.cpp)
gs_target_defaults(latency_test)
target_link_libraries(latency_test PRIVATE gs_audio)

# Detection accuracy on GuitarSet (see tools/guitarset_notes.py)
add_executable(eval_guitarset tools/eval_guitarset.cpp)
gs_target_defaults(eval_guitarset)
target_link_libraries(eval_guitarset PRIVATE gs_practice gs_fx)
