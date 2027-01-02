cmake_minimum_required(VERSION 3.16)
# For macOS only, and it has to come first. Older versions lack what the threads wait with.
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Oldest macOS that the program runs on")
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
if(NOT WIN32 AND NOT APPLE)
  find_package(ALSA)
endif()

# On Windows everything goes into the program itself, so that it needs nothing but its folder.
if(WIN32)
  add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00 _USE_MATH_DEFINES)
  add_link_options(-static)
endif()

add_library(synth_core STATIC
  src/core/files.cpp
  src/core/param_text.cpp
  src/core/threads.cpp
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
  src/edit/sound_edit.cpp
  src/edit/take_edit.cpp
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
  src/track/track_color.cpp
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
  src/gui/fader_lanes.cpp
  src/gui/font_data.cpp
  src/gui/icons.cpp
  src/gui/layout.cpp
  src/gui/help_panel.cpp
  src/gui/help_text.cpp
  src/gui/mapping_bar.cpp
  src/gui/preset_menus.cpp
  src/gui/leave.cpp
  src/gui/mic_panel.cpp
  src/gui/mix_picture.cpp
  src/gui/prefs.cpp
  src/gui/project_panel.cpp
  src/gui/song_panel.cpp
  src/gui/sound_editor.cpp
  src/gui/tape_panel.cpp
  src/gui/theme.cpp
  src/gui/tracks.cpp
  src/gui/visualizer.cpp
  src/gui/widgets.cpp
)
target_link_libraries(synth_panel PUBLIC synth_core synth_imgui PRIVATE synth_warnings)

add_library(synth_midi STATIC)
if(ALSA_FOUND)
  target_sources(synth_midi PRIVATE src/midi/alsa_input.cpp src/midi/alsa_output.cpp)
  target_link_libraries(synth_midi PUBLIC synth_core ALSA::ALSA PRIVATE synth_warnings)
  target_compile_definitions(synth_midi PUBLIC SYNTH_WITH_ALSA)
elseif(WIN32)
  target_sources(synth_midi PRIVATE src/midi/win_input.cpp src/midi/win_output.cpp)
  target_link_libraries(synth_midi PUBLIC synth_core winmm PRIVATE synth_warnings)
  target_compile_definitions(synth_midi PUBLIC SYNTH_WITH_WINMM)
elseif(APPLE)
  target_sources(synth_midi PRIVATE src/midi/mac_input.cpp src/midi/mac_output.cpp)
  target_link_libraries(synth_midi PUBLIC synth_core "-framework CoreMIDI" "-framework CoreFoundation" PRIVATE synth_warnings)
  target_compile_definitions(synth_midi PUBLIC SYNTH_WITH_COREMIDI)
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
  tests/test_automation.cpp
  tests/test_chords.cpp
  tests/test_control.cpp
  tests/test_effects.cpp
  tests/test_engine.cpp
  tests/test_gui.cpp
  tests/test_loop.cpp
  tests/test_song.cpp
  tests/test_tape.cpp
  tests/test_main.cpp
  tests/test_edit.cpp
  tests/test_mic.cpp
  tests/test_midi_bytes.cpp
  tests/test_modules.cpp
  tests/test_notes.cpp
  tests/test_panel.cpp
  tests/test_prefs.cpp
  tests/test_presets.cpp
  tests/test_project.cpp
  tests/test_visualizer.cpp
)
if(ALSA_FOUND)
  target_sources(synth_tests PRIVATE tests/test_midi.cpp)
elseif(WIN32)
  target_sources(synth_tests PRIVATE tests/test_midi_win.cpp)
elseif(APPLE)
  target_sources(synth_tests PRIVATE tests/test_midi_mac.cpp)
endif()
target_include_directories(synth_tests SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/third_party/doctest)
target_compile_definitions(synth_tests PRIVATE SYNTH_PRESET_DIR="${CMAKE_SOURCE_DIR}/presets")
target_link_libraries(synth_tests PRIVATE synth_panel synth_midi synth_warnings)
add_test(NAME synth_tests COMMAND synth_tests)
add_test(NAME render_preset COMMAND synth-render --preset "Acid Sequence" --no-note --ms 200 --out ${CMAKE_BINARY_DIR}/acid.wav)
set_tests_properties(render_preset PROPERTIES ENVIRONMENT "SYNTH_PRESET_DIR=${CMAKE_SOURCE_DIR}/presets")

find_package(SDL2 QUIET)
if(NOT DEFINED OpenGL_GL_PREFERENCE)
  set(OpenGL_GL_PREFERENCE GLVND)
endif()
find_package(OpenGL QUIET)
if(NOT WIN32 AND NOT APPLE)  # a Mac may have X11 too, but its windows are not X11's
  find_package(X11 QUIET)
endif()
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
  target_link_libraries(synth PRIVATE synth_panel synth_midi synth_warnings OpenGL::GL)
  if(X11_FOUND)
    target_compile_definitions(synth PRIVATE SYNTH_WITH_X11)
    target_link_libraries(synth PRIVATE X11::X11)
  endif()
  if(WIN32)
    # By hand, because windres can't take paths with spaces: it hands them to a shell without quotes.
    enable_language(RC)
    get_filename_component(SYNTH_CPP ${CMAKE_CXX_COMPILER} NAME)
    add_custom_command(OUTPUT synth_rc.o
      COMMAND ${CMAKE_RC_COMPILER} --preprocessor=${SYNTH_CPP} --preprocessor-arg=-E --preprocessor-arg=-xc-header
              --preprocessor-arg=-DRC_INVOKED synth.rc -O coff -o ${CMAKE_CURRENT_BINARY_DIR}/synth_rc.o
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/data
      DEPENDS data/synth.rc data/synth.manifest data/synth.ico VERBATIM)
    target_sources(synth PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/synth_rc.o)
    set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/synth_rc.o PROPERTIES EXTERNAL_OBJECT ON GENERATED ON)
    set_target_properties(synth PROPERTIES OUTPUT_NAME Synthia WIN32_EXECUTABLE ON)
    target_link_libraries(synth PRIVATE SDL2::SDL2main SDL2::SDL2-static)
  elseif(TARGET SDL2::SDL2)
    target_link_libraries(synth PRIVATE SDL2::SDL2)
  else()
    target_link_libraries(synth PRIVATE SDL2::SDL2-static)
  endif()
  if(APPLE)
    set_target_properties(synth PROPERTIES
      OUTPUT_NAME Synthia
      MACOSX_BUNDLE ON
      MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/data/Info.plist.in
      INSTALL_RPATH "@executable_path/../Frameworks")
    target_compile_definitions(synth PRIVATE GL_SILENCE_DEPRECATION)  # Apple wants everyone to use Metal
  endif()
endif()

# Put the licenses of what is built into the program beside it. They ask for that when the program is given to others.
function(synth_install_licenses folder component)
  install(FILES third_party/imgui/LICENSE.txt DESTINATION ${folder} RENAME "Dear ImGui.txt" COMPONENT ${component} ${ARGN})
  install(FILES third_party/inter/OFL.txt DESTINATION ${folder} RENAME "Inter font.txt" COMPONENT ${component} ${ARGN})
  install(FILES third_party/nlohmann/LICENSE.txt DESTINATION ${folder} RENAME "nlohmann json.txt" COMPONENT ${component} ${ARGN})
endfunction()
if(WIN32 AND TARGET synth)
  # One folder with everything in it. "portable" is where the program keeps what belongs to the user.
  install(TARGETS synth RUNTIME DESTINATION . COMPONENT windows)
  install(DIRECTORY presets maps DESTINATION . COMPONENT windows FILES_MATCHING PATTERN "*.json")
  install(DIRECTORY DESTINATION portable COMPONENT windows)
  install(FILES LICENSE DESTINATION . RENAME LICENSE.txt COMPONENT windows)
  synth_install_licenses(licenses windows)
  install(FILES third_party/mingw-w64/runtime.txt DESTINATION licenses RENAME "MinGW-w64 runtime.txt" COMPONENT windows)
  install(FILES third_party/mingw-w64/winpthreads.txt DESTINATION licenses RENAME "MinGW-w64 winpthreads.txt" COMPONENT windows)
elseif(APPLE AND TARGET synth)
  # Synthia.app has everything in it, also SDL2 when that is a framework, as in the package from libsdl.org.
  set(SYNTH_RESOURCES Synthia.app/Contents/Resources)
  install(TARGETS synth BUNDLE DESTINATION . COMPONENT macos)
  install(DIRECTORY presets maps DESTINATION ${SYNTH_RESOURCES} COMPONENT macos FILES_MATCHING PATTERN "*.json")
  install(FILES data/synth.icns LICENSE DESTINATION ${SYNTH_RESOURCES} COMPONENT macos)
  synth_install_licenses(${SYNTH_RESOURCES}/licenses macos)
  if(SDL2_DIR MATCHES "^(.*/SDL2[.]framework)/")
    install(DIRECTORY ${CMAKE_MATCH_1} DESTINATION Synthia.app/Contents/Frameworks COMPONENT macos USE_SOURCE_PERMISSIONS
      PATTERN "Headers" EXCLUDE PATTERN "CMake" EXCLUDE)
  endif()
  # macOS starts nothing on newer Macs that isn't signed, and installing has changed the program. "-" is a signature
  # without a name, which needs no account at Apple.
  install(CODE "
    foreach(part Frameworks/SDL2.framework .)
      set(path \"\${CMAKE_INSTALL_PREFIX}/Synthia.app/Contents/\${part}\")
      if(part STREQUAL .)
        set(path \"\${CMAKE_INSTALL_PREFIX}/Synthia.app\")
      endif()
      if(EXISTS \"\${path}\")
        execute_process(COMMAND xattr -cr \"\${path}\")  # notes from Finder or iCloud, which codesign refuses
        execute_process(COMMAND codesign --force --sign - \"\${path}\" RESULT_VARIABLE result)
        if(NOT result EQUAL 0)
          message(FATAL_ERROR \"\${path} can't be signed\")
        endif()
      endif()
    endforeach()" COMPONENT macos)
elseif(TARGET synth)
  install(TARGETS synth RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES data/synth.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  install(FILES data/synth.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps)
  # One folder with everything in it, for tools/release_linux.sh. A normal installation leaves it out.
  install(PROGRAMS $<TARGET_FILE:synth> DESTINATION . RENAME synthia COMPONENT linux EXCLUDE_FROM_ALL)
  install(DIRECTORY presets maps DESTINATION . COMPONENT linux EXCLUDE_FROM_ALL FILES_MATCHING PATTERN "*.json")
  install(FILES LICENSE DESTINATION . RENAME LICENSE.txt COMPONENT linux EXCLUDE_FROM_ALL)
  synth_install_licenses(licenses linux EXCLUDE_FROM_ALL)
endif()
if(NOT TARGET synth)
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
