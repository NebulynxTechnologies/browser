cmake_minimum_required(VERSION 3.24)
project(NebulynxLynxion VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(WIN32)
if(NOT DEFINED WEBKIT_SDK_DIR)
    file(TO_CMAKE_PATH "$ENV{LOCALAPPDATA}/webkit-sdk/webkit" WEBKIT_SDK_DIR)
endif()

if(NOT EXISTS "${WEBKIT_SDK_DIR}/include/WebKit/WebKit2_C.h")
    message(FATAL_ERROR "WebKit headers not found in ${WEBKIT_SDK_DIR}/include/WebKit")
endif()

if(NOT EXISTS "${WEBKIT_SDK_DIR}/lib/WebKit2.lib")
    message(FATAL_ERROR "WebKit2.lib not found in ${WEBKIT_SDK_DIR}/lib")
endif()

add_executable(lynxion WIN32
    src/main.cpp
    src/browser_window.cpp
    src/browser_window.h
    src/webkit_tab.cpp
    src/webkit_tab.h
    src/chromium_tab.cpp
    src/chromium_tab.h
    src/gecko_tab.cpp
    src/gecko_tab.h
    src/downloader.cpp
    src/downloader.h
    src/media_bridge.cpp
    src/media_bridge.h
    src/browser_state.cpp
    src/browser_state.h
    src/adblock.cpp
    src/adblock.h
    src/extensions.cpp
    src/extensions.h
    src/lynxion_pages.cpp
    src/lynxion_pages.h
    src/assets.cpp
    src/assets.h
    src/favicon_cache.cpp
    src/favicon_cache.h
    src/popup_menu.cpp
    src/popup_menu.h
    src/json_lite.h
    src/icon.rc
    src/app.manifest
)

target_compile_definitions(lynxion PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

target_include_directories(lynxion PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${WEBKIT_SDK_DIR}/include"
)

target_link_libraries(lynxion PRIVATE
    "${WEBKIT_SDK_DIR}/lib/WebKit2.lib"
    crypt32
    d2d1
    dwrite
    dwmapi
    uxtheme
    shlwapi
    shell32
    windowscodecs
    winhttp
    wininet
    ws2_32
    ole32
    comctl32
    user32
    gdi32
)

# Copy WebKit runtime DLLs, subprocesses, resources, and Lynxion assets beside lynxion.exe
file(GLOB WEBKIT_RUNTIME_DLLS "${WEBKIT_SDK_DIR}/bin/*.dll")
set(WEBKIT_SUBPROCESSES
    "${WEBKIT_SDK_DIR}/bin/WebKitWebProcess.exe"
    "${WEBKIT_SDK_DIR}/bin/WebKitNetworkProcess.exe"
    "${WEBKIT_SDK_DIR}/bin/WebKitGPUProcess.exe"
)

add_custom_command(TARGET lynxion POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${WEBKIT_RUNTIME_DLLS}
        ${WEBKIT_SUBPROCESSES}
        "$<TARGET_FILE_DIR:lynxion>"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${WEBKIT_SDK_DIR}/bin/WebKit.resources"
        "$<TARGET_FILE_DIR:lynxion>/WebKit.resources"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:lynxion>/assets"
    COMMENT "Syncing WebKit runtime DLLs, subprocesses, resources, and Lynxion assets"
)

set(WEBVIEW2_LOADER_DLL "C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/Markdown/runtimes/win-x64/native/WebView2Loader.dll")
if(EXISTS "${WEBVIEW2_LOADER_DLL}")
    add_custom_command(TARGET lynxion POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${WEBVIEW2_LOADER_DLL}"
            "$<TARGET_FILE_DIR:lynxion>/WebView2Loader.dll"
    )
endif()

add_executable(lynxion_installer WIN32
    src/installer_main.cpp
    src/installer.rc
    src/installer.manifest
)

target_link_options(lynxion_installer PRIVATE "/MANIFESTUAC:NO")

target_compile_definitions(lynxion_installer PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

target_link_libraries(lynxion_installer PRIVATE
    cabinet
    d2d1
    dwrite
    windowscodecs
    shell32
    ole32
    shlwapi
    user32
    gdi32
    advapi32
)

add_executable(lynxion-updater WIN32
    src/updater_main.cpp
    src/installer.rc
    src/app.manifest
)
target_compile_definitions(lynxion-updater PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_include_directories(lynxion-updater PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(lynxion-updater PRIVATE d2d1 dwrite windowscodecs winhttp shell32 ole32 user32 gdi32 advapi32)

add_executable(lynxion_sfx_packer src/sfx_packer_main.cpp)
target_compile_definitions(lynxion_sfx_packer PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(lynxion_sfx_packer PRIVATE cabinet)

add_custom_target(lynxion_package_installer ALL
    DEPENDS lynxion lynxion-updater lynxion_installer lynxion_sfx_packer
    COMMAND "$<TARGET_FILE:lynxion_sfx_packer>" "$<TARGET_FILE_DIR:lynxion>" "$<TARGET_FILE:lynxion_installer>"
    COMMENT "Packing standalone Lynxion runtime payload inside lynxion_installer.exe"
)
else()
# Linux native WebKitGTK build configuration (uses normal app icon assets/icon.png)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK3 REQUIRED gtk+-3.0)
pkg_check_modules(WEBKITGTK REQUIRED webkit2gtk-4.1)
add_executable(lynxion
    src/linux_main.cpp
    src/adblock.cpp
    src/adblock.h
    src/browser_state.h
)
target_include_directories(lynxion PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" ${GTK3_INCLUDE_DIRS} ${WEBKITGTK_INCLUDE_DIRS})
target_link_libraries(lynxion PRIVATE ${GTK3_LIBRARIES} ${WEBKITGTK_LIBRARIES})
install(TARGETS lynxion RUNTIME DESTINATION bin)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png" DESTINATION share/icons/hicolor/256x256/apps RENAME lynxion.png)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/linux/lynxion.desktop" DESTINATION share/applications)
endif()
