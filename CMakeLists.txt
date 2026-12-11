cmake_minimum_required(VERSION 3.16)
project(synth VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

add_compile_options(-Wall -Wextra -Wpedantic)
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  add_compile_options(-O2)
endif()

add_library(synth_core STATIC
  src/modules/oscillator.cpp
  src/modules/envelope.cpp
  src/modules/amp.cpp
  src/modules/noise.cpp
  src/modules/mixer.cpp
  src/modules/svf_filter.cpp
  src/modules/lfo.cpp
  src/voice/voice.cpp
  src/voice/voice_manager.cpp
  src/engine/audio_engine.cpp
  src/engine/final_mixer.cpp
  src/fx/distortion.cpp
  src/fx/compressor.cpp
  src/fx/modulation.cpp
  src/fx/delay.cpp
  src/midi/midi_input.cpp
  src/presets/preset_store.cpp
  src/plugin/plugin_params.cpp
  src/gui/prefs.cpp
)
target_include_directories(synth_core PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/third_party)
find_package(Threads REQUIRED)
target_link_libraries(synth_core PUBLIC Threads::Threads)

add_executable(synth-render src/standalone/render_main.cpp)
target_link_libraries(synth-render PRIVATE synth_core)

add_executable(synth_tests
  tests/test_main.cpp
  tests/test_oscillator.cpp
  tests/test_envelope.cpp
  tests/test_amp.cpp
  tests/test_voice.cpp
  tests/test_phase2.cpp
  tests/test_phase3.cpp
  tests/test_phase4.cpp
  tests/test_phase5.cpp
  tests/test_phase6.cpp
  tests/test_phase8.cpp
  tests/test_prefs.cpp
)
target_include_directories(synth_tests PRIVATE
  ${CMAKE_SOURCE_DIR}/third_party/doctest
  ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(synth_tests PRIVATE SYNTH_PRESET_DIR="${CMAKE_SOURCE_DIR}/presets")
target_link_libraries(synth_tests PRIVATE synth_core)

enable_testing()
add_test(NAME synth_tests COMMAND synth_tests)

find_package(SDL2 QUIET)
find_package(OpenGL QUIET)
if(SDL2_FOUND AND OpenGL_FOUND)
  add_executable(synth
    src/standalone/main.cpp
    src/gui/app.cpp
    src/gui/theme.cpp
    src/gui/widgets.cpp
    src/gui/graphs.cpp
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_sdl2.cpp
    third_party/imgui/backends/imgui_impl_opengl3.cpp
    third_party/imgui-knobs/imgui-knobs.cpp
    third_party/implot/implot.cpp
    third_party/implot/implot_items.cpp
  )
  target_include_directories(synth PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/third_party/imgui
    ${CMAKE_SOURCE_DIR}/third_party/imgui/backends
    ${CMAKE_SOURCE_DIR}/third_party/imgui-knobs
    ${CMAKE_SOURCE_DIR}/third_party/implot)
  foreach(_p ${CMAKE_PREFIX_PATH})
    if(EXISTS "${_p}/include/x86_64-linux-gnu")
      target_include_directories(synth PRIVATE "${_p}/include/x86_64-linux-gnu")
    endif()
  endforeach()
  target_link_libraries(synth PRIVATE synth_core SDL2::SDL2 OpenGL::GL)
  target_compile_definitions(synth PRIVATE SYNTH_WITH_GUI)
  install(TARGETS synth RUNTIME DESTINATION bin)
endif()

install(TARGETS synth-render RUNTIME DESTINATION bin)
install(DIRECTORY presets/ DESTINATION share/synth/presets OPTIONAL)
install(FILES data/synth.desktop DESTINATION share/applications OPTIONAL)
install(FILES data/synth.png DESTINATION share/icons/hicolor/256x256/apps OPTIONAL)

include(GNUInstallDirs)

# VST3 / CLAP / LV2 via DISTRHO Plugin Framework (optional).
option(SYNTH_WITH_DPF "Build plugins with DPF" OFF)
if(SYNTH_WITH_DPF)
  if(NOT DPF_DIR)
    set(DPF_DIR "${CMAKE_SOURCE_DIR}/third_party/dpf")
  endif()
  if(EXISTS "${DPF_DIR}/CMakeLists.txt" OR EXISTS "${DPF_DIR}/Makefile")
    add_library(synth_plugin MODULE
      src/plugin/SynthPlugin.cpp
      src/plugin/SynthUI.cpp)
    target_include_directories(synth_plugin PRIVATE ${DPF_DIR} ${DPF_DIR}/distrho ${CMAKE_SOURCE_DIR}/src)
    target_compile_definitions(synth_plugin PRIVATE SYNTH_WITH_DPF)
    target_link_libraries(synth_plugin PRIVATE synth_core)
    install(TARGETS synth_plugin DESTINATION lib)
  else()
    message(WARNING "SYNTH_WITH_DPF is ON but DPF was not found at ${DPF_DIR}")
  endif()
endif()
