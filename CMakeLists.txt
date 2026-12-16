cmake_minimum_required(VERSION 3.24)
project(SpectralSketchbookDemo LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(FetchContent)
option(SPECTRAL_SKETCHBOOK_CORE_ONLY "Build DSP tests without GUI dependencies" OFF)
add_library(draw_core src/Spectrogram.cpp src/Preferences.cpp src/SpectralImport.cpp src/ImportedSynthesis.cpp src/ProjectIO.cpp)
target_include_directories(draw_core PUBLIC src)
enable_testing()
add_executable(core_tests tests/core_tests.cpp)
target_link_libraries(core_tests PRIVATE draw_core)
add_test(NAME core_tests COMMAND core_tests)
add_executable(preferences_tests tests/preferences_tests.cpp)
target_link_libraries(preferences_tests PRIVATE draw_core)
add_test(NAME preferences_tests COMMAND preferences_tests)
add_executable(timeline_tests tests/timeline_tests.cpp)
target_link_libraries(timeline_tests PRIVATE draw_core)
add_test(NAME timeline_tests COMMAND timeline_tests)
add_executable(timbre_tests tests/timbre_tests.cpp)
target_link_libraries(timbre_tests PRIVATE draw_core)
add_test(NAME timbre_tests COMMAND timbre_tests)
add_executable(fidelity_tests tests/fidelity_tests.cpp)
target_link_libraries(fidelity_tests PRIVATE draw_core)
add_test(NAME fidelity_tests COMMAND fidelity_tests)
add_executable(project_tests tests/project_tests.cpp)
target_link_libraries(project_tests PRIVATE draw_core)
add_test(NAME project_tests COMMAND project_tests)
if(SPECTRAL_SKETCHBOOK_CORE_ONLY)
  return()
endif()
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(SDL3 GIT_REPOSITORY https://github.com/libsdl-org/SDL.git GIT_TAG 68bfcb6c5419f51104e74e72ea0f8d405a4615b0 GIT_SHALLOW FALSE)
FetchContent_Declare(imgui GIT_REPOSITORY https://github.com/ocornut/imgui.git GIT_TAG f5befd2d29e66809cd1110a152e375a7f1981f06 GIT_SHALLOW FALSE)
FetchContent_MakeAvailable(SDL3 imgui)
# Keep the pinned upstream backend intact. Generate a small integration variant:
# classify pen input correctly and avoid stale OS mouse positions during pen use.
file(READ "${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp" DRAWDAW_SDL_BACKEND)
string(REPLACE "SDL_CaptureMouse(want_capture);"
  "SDL_CaptureMouse(want_capture && !SDL_GetBooleanProperty(SDL_GetGlobalProperties(), \"drawdaw.pen_active\", false));"
  DRAWDAW_SDL_BACKEND "${DRAWDAW_SDL_BACKEND}")
string(REPLACE "bd->MousePendingLeaveFrame && bd->MousePendingLeaveFrame >= ImGui::GetFrameCount() && bd->MouseButtonsDown == 0"
  "bd->MousePendingLeaveFrame && bd->MousePendingLeaveFrame >= ImGui::GetFrameCount() && bd->MouseButtonsDown == 0 && !SDL_GetBooleanProperty(SDL_GetGlobalProperties(), \"drawdaw.pen_active\", false)"
  DRAWDAW_SDL_BACKEND "${DRAWDAW_SDL_BACKEND}")
string(REPLACE "bd->MouseCanUseGlobalState && bd->MouseButtonsDown == 0 && !is_relative_mouse_mode"
  "bd->MouseCanUseGlobalState && bd->MouseButtonsDown == 0 && !is_relative_mouse_mode && !SDL_GetBooleanProperty(SDL_GetGlobalProperties(), \"drawdaw.pen_active\", false)"
  DRAWDAW_SDL_BACKEND "${DRAWDAW_SDL_BACKEND}")
foreach(event_field motion button)
  string(REPLACE "event->${event_field}.which == SDL_TOUCH_MOUSEID ? ImGuiMouseSource_TouchScreen : ImGuiMouseSource_Mouse"
    "event->${event_field}.which == SDL_PEN_MOUSEID ? ImGuiMouseSource_Pen : event->${event_field}.which == SDL_TOUCH_MOUSEID ? ImGuiMouseSource_TouchScreen : ImGuiMouseSource_Mouse"
    DRAWDAW_SDL_BACKEND "${DRAWDAW_SDL_BACKEND}")
endforeach()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/imgui_impl_sdl3_drawdaw.cpp" CONTENT "${DRAWDAW_SDL_BACKEND}" @ONLY)
add_library(imgui_backend STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${CMAKE_CURRENT_BINARY_DIR}/imgui_impl_sdl3_drawdaw.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp)
target_include_directories(imgui_backend PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui_backend PUBLIC SDL3::SDL3)
add_executable(spectral_sketchbook src/main.cpp src/AudioEngine.cpp src/PenUiBridge.cpp src/AudioFiles.cpp)
set_target_properties(spectral_sketchbook PROPERTIES OUTPUT_NAME "SpectralSketchbook")
target_link_libraries(spectral_sketchbook PRIVATE draw_core imgui_backend)
if(POLICY CMP0207)
  cmake_policy(SET CMP0207 NEW)
endif()
set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
include(InstallRequiredSystemLibraries)
install(TARGETS spectral_sketchbook
  RUNTIME_DEPENDENCIES
    PRE_EXCLUDE_REGEXES "api-ms-" "ext-ms-"
    POST_EXCLUDE_REGEXES ".*[Ww][Ii][Nn][Dd][Oo][Ww][Ss].*[Ss][Yy][Ss][Tt][Ee][Mm]32.*" ".*[Ww][Ii][Nn][Dd][Oo][Ww][Ss].*[Ss][Yy][Ss][Ww][Oo][Ww]64.*"
  RUNTIME DESTINATION .)
install(FILES "${sdl3_SOURCE_DIR}/LICENSE.txt" DESTINATION . RENAME SDL3-LICENSE.txt)
install(FILES "${imgui_SOURCE_DIR}/LICENSE.txt" DESTINATION . RENAME DearImGui-LICENSE.txt)
add_executable(audio_tests tests/audio_tests.cpp src/AudioEngine.cpp)
target_link_libraries(audio_tests PRIVATE draw_core SDL3::SDL3)
add_test(NAME audio_tests COMMAND audio_tests)
add_executable(file_tests tests/file_tests.cpp src/AudioEngine.cpp src/AudioFiles.cpp)
target_link_libraries(file_tests PRIVATE draw_core SDL3::SDL3)
add_test(NAME file_tests COMMAND file_tests)
add_executable(compare_audio tests/compare_audio.cpp src/AudioFiles.cpp)
target_link_libraries(compare_audio PRIVATE draw_core SDL3::SDL3)
if(MSVC)
  target_compile_options(draw_core PRIVATE /W4 /permissive-)
  target_compile_options(spectral_sketchbook PRIVATE /W4 /permissive-)
endif()
