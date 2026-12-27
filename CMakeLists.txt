cmake_minimum_required(VERSION 3.24)
project(PVRBetterOverlay VERSION 0.10.2 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT: the exe runs from Pimax's Runtime folder, so don't depend on a VC++ redist being present.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(PD_COMMON_DEFS NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
set(PD_COMMON_OPTS /W4 /permissive- /EHsc /utf-8 /Zc:__cplusplus /external:W0)

# Pure math/layout code, no Windows or PVR dependencies, so it can be unit tested.
add_library(overlay_core STATIC src/layout.cpp src/idle.cpp src/updatecore.cpp src/keyboardlayout.cpp src/pimaxconfig.cpp
    src/fpsmeter.cpp src/controllers.cpp src/windowmatch.cpp src/sim/lmuconvert.cpp src/sim/simcalc.cpp src/sim/damage.cpp src/sim/trackers.cpp src/sim/simdemo.cpp
    src/system/pimaxplay.cpp src/system/sysdemo.cpp src/system/cpusensors.cpp src/handsfree.cpp
    src/capturesettings.cpp src/swipedecoder.cpp src/swipegesture.cpp src/swipelearning.cpp)
target_include_directories(overlay_core PUBLIC src)
target_compile_options(overlay_core PRIVATE ${PD_COMMON_OPTS})

add_executable(overlay WIN32
    src/main.cpp
    src/overlay.cpp
    src/capture.cpp
    src/background.cpp
    src/filebrowser.cpp src/pickerpanel.cpp
    src/eyelayer.cpp
    src/games.cpp
    src/piservice.cpp
    src/quality.cpp
    src/gamespanel.cpp
    src/input.cpp
    src/keyboardpanel.cpp
    src/keyinjector.cpp
    src/models.cpp
    src/panel.cpp
    src/recorder.cpp
    src/pimaxcapture.cpp
    src/settingspanel.cpp
    src/audio.cpp
    src/uisurface.cpp
    src/log.cpp
    src/settings.cpp
    src/shortcutfield.cpp
    src/inputcode.cpp
    src/inputwatcher.cpp
    src/diagnostics.cpp
    src/texutil.cpp
    src/updater.cpp
    src/sim/simsource.cpp src/sim/lmurest.cpp
    src/widgets/canvas.cpp
    src/widgets/racing.cpp
    src/widgets/system.cpp
    src/system/hwmonitor.cpp src/system/batteryreader.cpp src/system/systemsource.cpp
    src/widgets/widgetpreview.cpp
    src/widgets/presets.cpp
    src/widgets/pluginhost.cpp
    src/widgets/widgethost.cpp
    src/widgets/widgetspanel.cpp
    src/windowlist.cpp
    src/windowsurface.cpp
    src/windowhost.cpp
    src/windowbar.cpp
    src/windowspanel.cpp src/noticepanel.cpp src/hudpanel.cpp
    src/swipetyper.cpp src/swipewords.rc
    src/version.rc)
set_source_files_properties(src/swipewords.rc PROPERTIES OBJECT_DEPENDS
    "${CMAKE_SOURCE_DIR}/data/swipe/en.txt;${CMAKE_SOURCE_DIR}/data/swipe/uk.txt;${CMAKE_SOURCE_DIR}/data/swipe/en.pairs.txt;${CMAKE_SOURCE_DIR}/data/swipe/uk.pairs.txt")
# pi_server.exe launches "<Runtime>\pi_overlay.exe" and the PVR client treats that process as the overlay,
# so the binary has to carry that name.
set_target_properties(overlay PROPERTIES OUTPUT_NAME pi_overlay)
target_include_directories(overlay SYSTEM PRIVATE external/PVR)
target_include_directories(overlay PRIVATE sdk/include)
target_compile_definitions(overlay PRIVATE ${PD_COMMON_DEFS} PD_VERSION="${PROJECT_VERSION}"
    PD_VERSION_MAJOR=${PROJECT_VERSION_MAJOR} PD_VERSION_MINOR=${PROJECT_VERSION_MINOR} PD_VERSION_PATCH=${PROJECT_VERSION_PATCH})
# C4505: PVR_API.h defines every API function as static inline.
target_compile_options(overlay PRIVATE ${PD_COMMON_OPTS} /wd4505)
target_link_libraries(overlay PRIVATE overlay_core dinput8 dxguid xinput d3d11 dxgi d3dcompiler d2d1 dwrite windowscodecs urlmon mfplat mfreadwrite mfuuid propsys windowsapp shell32 shlwapi ole32 advapi32 winhttp bcrypt version dwmapi pdh)

enable_testing()
add_executable(layout_test tests/layout_test.cpp)
target_link_libraries(layout_test PRIVATE overlay_core)
target_compile_options(layout_test PRIVATE ${PD_COMMON_OPTS})
add_test(NAME layout_test COMMAND layout_test)
add_executable(idle_test tests/idle_test.cpp)
target_link_libraries(idle_test PRIVATE overlay_core)
target_compile_options(idle_test PRIVATE ${PD_COMMON_OPTS})
add_test(NAME idle_test COMMAND idle_test)
add_executable(controllers_test tests/controllers_test.cpp)
target_link_libraries(controllers_test PRIVATE overlay_core)
target_compile_options(controllers_test PRIVATE ${PD_COMMON_OPTS})
add_test(NAME controllers_test COMMAND controllers_test)
add_executable(roll_test tests/roll_test.cpp)
target_link_libraries(roll_test PRIVATE overlay_core)
target_compile_options(roll_test PRIVATE ${PD_COMMON_OPTS})
add_test(NAME roll_test COMMAND roll_test)
add_executable(updatecore_test tests/updatecore_test.cpp)
target_link_libraries(updatecore_test PRIVATE overlay_core)
target_compile_options(updatecore_test PRIVATE ${PD_COMMON_OPTS})
add_test(NAME updatecore_test COMMAND updatecore_test)
add_executable(pimaxconfig_test tests/pimaxconfig_test.cpp)
target_link_libraries(pimaxconfig_test PRIVATE overlay_core)
target_compile_options(pimaxconfig_test PRIVATE ${PD_COMMON_OPTS})
add_test(NAME pimaxconfig_test COMMAND pimaxconfig_test)
add_executable(fpsmeter_test tests/fpsmeter_test.cpp)
target_link_libraries(fpsmeter_test PRIVATE overlay_core)
target_compile_options(fpsmeter_test PRIVATE ${PD_COMMON_OPTS})
add_test(NAME fpsmeter_test COMMAND fpsmeter_test)
add_executable(handsfree_test tests/handsfree_test.cpp)
target_link_libraries(handsfree_test PRIVATE overlay_core)
target_compile_options(handsfree_test PRIVATE ${PD_COMMON_OPTS})
add_test(NAME handsfree_test COMMAND handsfree_test)
add_executable(inputcode_test tests/inputcode_test.cpp src/inputcode.cpp src/settings.cpp)
target_include_directories(inputcode_test PRIVATE src)
target_compile_definitions(inputcode_test PRIVATE ${PD_COMMON_DEFS})
target_compile_options(inputcode_test PRIVATE ${PD_COMMON_OPTS})
target_link_libraries(inputcode_test PRIVATE ole32 user32)
add_test(NAME inputcode_test COMMAND inputcode_test)
add_executable(filebrowser_test tests/filebrowser_test.cpp src/filebrowser.cpp)
target_include_directories(filebrowser_test PRIVATE src)
target_compile_definitions(filebrowser_test PRIVATE ${PD_COMMON_DEFS})
target_compile_options(filebrowser_test PRIVATE ${PD_COMMON_OPTS})
target_link_libraries(filebrowser_test PRIVATE shell32 shlwapi ole32)
add_test(NAME filebrowser_test COMMAND filebrowser_test)
add_executable(sim_test tests/sim_test.cpp)
target_link_libraries(sim_test PRIVATE overlay_core)
target_compile_options(sim_test PRIVATE ${PD_COMMON_OPTS})
add_test(NAME sim_test COMMAND sim_test)
add_executable(system_test tests/system_test.cpp)
target_link_libraries(system_test PRIVATE overlay_core)
target_compile_options(system_test PRIVATE ${PD_COMMON_OPTS})
add_test(NAME system_test COMMAND system_test)
add_executable(windows_test tests/windows_test.cpp)
target_link_libraries(windows_test PRIVATE overlay_core)
target_compile_options(windows_test PRIVATE ${PD_COMMON_OPTS})
add_test(NAME windows_test COMMAND windows_test)
add_executable(capture_test tests/capture_test.cpp)
target_link_libraries(capture_test PRIVATE overlay_core)
target_compile_options(capture_test PRIVATE ${PD_COMMON_OPTS})
add_test(NAME capture_test COMMAND capture_test)
add_executable(swipe_test tests/swipe_test.cpp)
target_link_libraries(swipe_test PRIVATE overlay_core)
target_compile_definitions(swipe_test PRIVATE PD_SWIPE_DATA="${CMAKE_SOURCE_DIR}/data/swipe")
target_compile_options(swipe_test PRIVATE ${PD_COMMON_OPTS})
add_test(NAME swipe_test COMMAND swipe_test)
# The decoder's thread, the word lists inside the exe and the Windows layouts.
add_executable(swipetyper_test tests/swipetyper_test.cpp src/swipetyper.cpp src/swipewords.rc src/log.cpp)
target_compile_definitions(swipetyper_test PRIVATE ${PD_COMMON_DEFS})
target_compile_options(swipetyper_test PRIVATE ${PD_COMMON_OPTS})
target_link_libraries(swipetyper_test PRIVATE overlay_core user32 shell32 ole32)
add_test(NAME swipetyper_test COMMAND swipetyper_test)
# The laser's clicks and drags, with a fake mouse (Windows types and the PVR headers).
add_executable(input_test tests/input_test.cpp src/input.cpp src/log.cpp)
target_include_directories(input_test SYSTEM PRIVATE external/PVR)
target_compile_definitions(input_test PRIVATE ${PD_COMMON_DEFS})
target_compile_options(input_test PRIVATE ${PD_COMMON_OPTS})
target_link_libraries(input_test PRIVATE overlay_core user32 shell32 ole32)
add_test(NAME input_test COMMAND input_test)

# Presets and the plugin host (WinRT JSON, shared memory): Windows-only like the overlay.
add_executable(widgets_test tests/widgets_test.cpp src/widgets/presets.cpp src/widgets/pluginhost.cpp src/sim/lmurest.cpp src/log.cpp)
target_include_directories(widgets_test SYSTEM PRIVATE external/PVR)
target_include_directories(widgets_test PRIVATE sdk/include)
target_compile_definitions(widgets_test PRIVATE ${PD_COMMON_DEFS})
target_compile_options(widgets_test PRIVATE ${PD_COMMON_OPTS} /wd4505)
target_link_libraries(widgets_test PRIVATE overlay_core windowsapp shell32 ole32 winhttp)
add_test(NAME widgets_test COMMAND widgets_test)
