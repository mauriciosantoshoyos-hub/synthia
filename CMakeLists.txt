cmake_minimum_required(VERSION 3.16)
project(synth VERSION 0.9.0 LANGUAGES CXX)

include(GNUInstallDirs)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(SYNTH_WERROR "Treat warnings in this project's own code as errors" OFF)
set(SYNTH_SANITIZE "" CACHE STRING "Sanitizers for every target, such as address,undefined or thread")
if(SYNTH_SANITIZE)
  add_compile_options(-fsanitize=${SYNTH_SANITIZE} -g -fno-omit-frame-pointer)
  add_link_options(-fsanitize=${SYNTH_SANITIZE})
endif()

# Warnings apply to this project's code only, not to vendored libraries.
add_library(synth_warnings INTERFACE)
target_compile_options(synth_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow $<$<BOOL:${SYNTH_WERROR}>:-Werror>)

find_package(Threads REQUIRED)
find_package(ALSA)

add_library(synth_core STATIC
  src/core/files.cpp
  src/core/param_text.cpp
  src/engine/audio_engine.cpp
  src/engine/final_mixer.cpp
  src/fx/compressor.cpp
  src/fx/delay.cpp
  src/fx/distortion.cpp
  src/fx/effect.cpp
  src/fx/modulation.cpp
  src/modules/amp.cpp
  src/modules/envelope.cpp
  src/modules/lfo.cpp
  src/modules/mixer.cpp
  src/modules/noise.cpp
  src/modules/oscillator.cpp
  src/modules/svf_filter.cpp
  src/plugin/plugin_params.cpp
  src/control/control_map.cpp
  src/control/controllers.cpp
  src/control/mapper.cpp
  src/control/targets.cpp
  src/mic/mic_input.cpp
  src/mic/mic_part.cpp
  src/mic/take_file.cpp
  src/presets/preset_store.cpp
  src/project/bounce.cpp
  src/project/project.cpp
  src/tape/midi_file.cpp
  src/tape/recorder.cpp
  src/tape/wav_file.cpp
  src/track/track.cpp
  src/track/track_manager.cpp
)
set_target_properties(synth_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(synth_core PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_include_directories(synth_core SYSTEM PUBLIC ${CMAKE_SOURCE_DIR}/third_party)
target_link_libraries(synth_core PUBLIC Threads::Threads PRIVATE synth_warnings)

add_library(synth_imgui STATIC
  third_party/imgui/imgui.cpp
  third_party/imgui/imgui_draw.cpp
  third_party/imgui/imgui_tables.cpp
  third_party/imgui/imgui_widgets.cpp
)
target_include_directories(synth_imgui SYSTEM PUBLIC ${CMAKE_SOURCE_DIR}/third_party/imgui)

add_library(synth_panel STATIC
  src/gui/analysis.cpp
  src/gui/app.cpp
  src/gui/cards.cpp
  src/gui/font_data.cpp
  src/gui/layout.cpp
  src/gui/help_panel.cpp
  src/gui/help_text.cpp
  src/gui/mapping_bar.cpp
  src/gui/preset_menus.cpp
  src/gui/mic_panel.cpp
  src/gui/prefs.cpp
  src/gui/project_panel.cpp
  src/gui/song_panel.cpp
  src/gui/tape_panel.cpp
  src/gui/theme.cpp
  src/gui/tracks.cpp
  src/gui/widgets.cpp
)
target_link_libraries(synth_panel PUBLIC synth_core synth_imgui PRIVATE synth_warnings)

add_library(synth_midi STATIC)
if(ALSA_FOUND)
  target_sources(synth_midi PRIVATE src/midi/alsa_input.cpp src/midi/alsa_output.cpp)
  target_link_libraries(synth_midi PUBLIC synth_core ALSA::ALSA PRIVATE synth_warnings)
  target_compile_definitions(synth_midi PUBLIC SYNTH_WITH_ALSA)
else()
  message(WARNING "ALSA not found: building without MIDI keyboard support")
  file(WRITE ${CMAKE_BINARY_DIR}/no_midi.cpp "")
  target_sources(synth_midi PRIVATE ${CMAKE_BINARY_DIR}/no_midi.cpp)
endif()

add_executable(synth-render src/standalone/render_main.cpp)
target_link_libraries(synth-render PRIVATE synth_core synth_warnings)
install(TARGETS synth-render RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

enable_testing()
add_executable(synth_tests
  tests/allocation_trap.cpp
  tests/test_audit.cpp
  tests/test_chords.cpp
  tests/test_control.cpp
  tests/test_effects.cpp
  tests/test_engine.cpp
  tests/test_gui.cpp
  tests/test_loop.cpp
  tests/test_song.cpp
  tests/test_tape.cpp
  tests/test_main.cpp
  tests/test_mic.cpp
  tests/test_modules.cpp
  tests/test_notes.cpp
  tests/test_panel.cpp
  tests/test_prefs.cpp
  tests/test_presets.cpp
  tests/test_project.cpp
)
if(ALSA_FOUND)
  target_sources(synth_tests PRIVATE tests/test_midi.cpp)
endif()
target_include_directories(synth_tests SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/third_party/doctest)
target_compile_definitions(synth_tests PRIVATE SYNTH_PRESET_DIR="${CMAKE_SOURCE_DIR}/presets")
target_link_libraries(synth_tests PRIVATE synth_panel synth_midi synth_warnings)
add_test(NAME synth_tests COMMAND synth_tests)
add_test(NAME render_preset COMMAND synth-render --preset "Acid Sequence" --no-note --ms 200 --out ${CMAKE_BINARY_DIR}/acid.wav)
set_tests_properties(render_preset PROPERTIES ENVIRONMENT "SYNTH_PRESET_DIR=${CMAKE_SOURCE_DIR}/presets")

find_package(SDL2 QUIET)
set(OpenGL_GL_PREFERENCE GLVND)
find_package(OpenGL QUIET)
find_package(X11 QUIET)
if(SDL2_FOUND AND OpenGL_FOUND)
  add_executable(synth
    src/standalone/audio_input.cpp
    src/standalone/audio_output.cpp
    src/standalone/display_scale.cpp
    src/standalone/main.cpp
    third_party/imgui/backends/imgui_impl_opengl3.cpp
    third_party/imgui/backends/imgui_impl_sdl2.cpp
  )
  target_include_directories(synth SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/third_party/imgui/backends)
  target_link_libraries(synth PRIVATE synth_panel synth_midi synth_warnings SDL2::SDL2 OpenGL::GL)
  if(X11_FOUND)
    target_compile_definitions(synth PRIVATE SYNTH_WITH_X11)
    target_link_libraries(synth PRIVATE X11::X11)
  endif()
  install(TARGETS synth RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES data/synth.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  install(FILES data/synth.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps)
else()
  message(WARNING "SDL2 or OpenGL not found: building without the synth program itself")
endif()
install(DIRECTORY presets/ DESTINATION ${CMAKE_INSTALL_DATADIR}/synth/presets FILES_MATCHING PATTERN "*.json")
install(DIRECTORY maps/ DESTINATION ${CMAKE_INSTALL_DATADIR}/synth/maps FILES_MATCHING PATTERN "*.json")

# VST3, CLAP and LV2 through DISTRHO Plugin Framework.
option(SYNTH_WITH_DPF "Build plugins with DPF" OFF)
set(DPF_DIR "${CMAKE_SOURCE_DIR}/third_party/dpf" CACHE PATH "DPF source tree")
if(SYNTH_WITH_DPF)
  if(NOT EXISTS "${DPF_DIR}/cmake/DPF-plugin.cmake")
    message(FATAL_ERROR "SYNTH_WITH_DPF is ON, but there is no DPF source tree at ${DPF_DIR}")
  endif()
  enable_language(C)
  add_subdirectory(${DPF_DIR} dpf EXCLUDE_FROM_ALL)
  dpf_add_plugin(synthia
    TARGETS lv2 vst3 clap
    FILES_DSP src/plugin/SynthPlugin.cpp)
  target_include_directories(synthia PUBLIC src/plugin)
  target_link_libraries(synthia PUBLIC synth_core)
endif()
