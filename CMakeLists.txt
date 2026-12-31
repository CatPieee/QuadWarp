cmake_minimum_required(VERSION 3.20)
project(QuadWarp VERSION 1.12.1 LANGUAGES CXX)

# Each platform uses the APIs its OS already ships; no third-party runtime anywhere:
#   macOS   AppKit + ImageIO
#   Windows Win32 + GDI
#   Linux   X11 + FreeType + fontconfig
# Layout and interaction live in src/qw_ui_model.cpp, shared by the three front ends.
if(APPLE)
    enable_language(OBJCXX)
    if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
        set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version" FORCE)
    endif()
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Target architectures" FORCE)
    endif()
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
    set(CMAKE_OBJCXX_STANDARD 17)
    set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(QUADWARP_BUILD_GUI "Build the macOS GUI app (ignored on other platforms)" ON)
option(QUADWARP_BUILD_TESTS "Build the algorithm regression test" ON)

# Platform image I/O: ImageIO on macOS, bundled stb everywhere else
if(APPLE)
    set(QW_IO_SRC src/qw_io.mm)
else()
    set(QW_IO_SRC src/qw_io_portable.cpp)
endif()

# MSVC: the sources carry non-ASCII strings (UI translations)
set(QW_MSVC_FLAGS $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)

# ---- command line tool (all platforms) ----
add_executable(qwctl tools/qwctl.cpp src/qw_core.cpp src/qw_formats.cpp src/qw_tiff.cpp ${QW_IO_SRC})
target_include_directories(qwctl PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(qwctl PRIVATE ${QW_MSVC_FLAGS})
if(APPLE)
    target_compile_options(qwctl PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    find_library(FOUNDATION_LIBRARY Foundation REQUIRED)
    find_library(IMAGEIO_LIBRARY ImageIO REQUIRED)
    find_library(COREGRAPHICS_LIBRARY CoreGraphics REQUIRED)
    find_library(UTI_LIBRARY UniformTypeIdentifiers REQUIRED)
    target_link_libraries(qwctl PRIVATE
        ${FOUNDATION_LIBRARY} ${IMAGEIO_LIBRARY}
        ${COREGRAPHICS_LIBRARY} ${UTI_LIBRARY})
endif()

# ---- detection benchmark (all platforms) ----
add_executable(qw_eval tests/qw_eval.cpp src/qw_core.cpp src/qw_formats.cpp src/qw_tiff.cpp ${QW_IO_SRC})
target_include_directories(qw_eval PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(qw_eval PRIVATE ${QW_MSVC_FLAGS})
if(APPLE)
    target_link_libraries(qw_eval PRIVATE
        ${FOUNDATION_LIBRARY} ${IMAGEIO_LIBRARY}
        ${COREGRAPHICS_LIBRARY} ${UTI_LIBRARY})
endif()

# ---- macOS GUI ----
if(APPLE AND QUADWARP_BUILD_GUI)
    add_executable(QuadWarp MACOSX_BUNDLE
        src/qw_core.cpp
        src/qw_enhance.cpp
        src/qw_refine.cpp
        src/qw_pdf.cpp src/qw_tiff.cpp
        src/qw_io.mm
        src/qw_i18n.cpp
        src/qw_theme.cpp
    src/qw_prefs.cpp
    src/qw_progress.cpp
    src/qw_job.cpp
    src/qw_cli.cpp
        src/qw_formats.cpp
        src/qw_ui.mm
    )
    target_include_directories(QuadWarp PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_compile_options(QuadWarp PRIVATE
        $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>
        -Wall
    )
    target_compile_options(QuadWarp PRIVATE ${QW_MSVC_FLAGS})
    find_library(COCOA_LIBRARY Cocoa REQUIRED)
    target_link_libraries(QuadWarp PRIVATE
        ${COCOA_LIBRARY} ${IMAGEIO_LIBRARY}
        ${COREGRAPHICS_LIBRARY} ${UTI_LIBRARY})

    set_target_properties(QuadWarp PROPERTIES
        OUTPUT_NAME "QuadWarp"
        MACOSX_BUNDLE_BUNDLE_NAME "QuadWarp"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.ruiling.quadwarp.native"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_COPYRIGHT "MIT License, 2026"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/resources/Info.plist.in"
        MACOSX_BUNDLE_ICON_FILE "AppIcon.icns"
    )

    add_custom_command(
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/AppIcon.icns"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/resources/AppIcon.icns"
                "${CMAKE_CURRENT_BINARY_DIR}/AppIcon.icns"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/AppIcon.icns"
        COMMENT "Copying app icon"
    )
    add_custom_target(quadwarp_icon ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/AppIcon.icns")
    add_dependencies(QuadWarp quadwarp_icon)
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/AppIcon.icns"
        PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
    target_sources(QuadWarp PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/AppIcon.icns")

    add_custom_command(TARGET QuadWarp POST_BUILD
        COMMAND codesign --force --deep --sign - "$<TARGET_BUNDLE_DIR:QuadWarp>"
        COMMENT "Ad-hoc signing"
    )
endif()

# ---- Windows GUI (Win32 + GDI, no third-party dependencies) ----
if(WIN32 AND QUADWARP_BUILD_GUI)
    add_executable(QuadWarp WIN32
        src/qw_core.cpp
        src/qw_enhance.cpp
        src/qw_refine.cpp
        src/qw_pdf.cpp src/qw_tiff.cpp
        src/qw_io_portable.cpp
        src/qw_i18n.cpp
        src/qw_theme.cpp
    src/qw_prefs.cpp
    src/qw_progress.cpp
    src/qw_job.cpp
    src/qw_cli.cpp
        src/qw_formats.cpp
        src/qw_ui_model.cpp
        src/ui_win32.cpp
    )
    target_include_directories(QuadWarp PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_compile_options(QuadWarp PRIVATE ${QW_MSVC_FLAGS})
    target_link_libraries(QuadWarp PRIVATE gdi32 user32 comdlg32 shell32 msimg32 advapi32)
    if(MINGW)
        target_link_options(QuadWarp PRIVATE -municode)
    endif()
    set_target_properties(QuadWarp PROPERTIES OUTPUT_NAME "QuadWarp")
endif()

# ---- Linux GUI (X11 + FreeType + fontconfig) ----
if(UNIX AND NOT APPLE AND QUADWARP_BUILD_GUI)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(QW_X11 QUIET x11)
        pkg_check_modules(QW_FT QUIET freetype2)
        pkg_check_modules(QW_FC QUIET fontconfig)
    endif()
    if(PkgConfig_FOUND AND QW_X11_FOUND AND QW_FT_FOUND AND QW_FC_FOUND)
        add_executable(QuadWarp
            src/qw_core.cpp
            src/qw_enhance.cpp
            src/qw_refine.cpp
            src/qw_pdf.cpp src/qw_tiff.cpp
            src/qw_io_portable.cpp
            src/qw_i18n.cpp
            src/qw_theme.cpp
    src/qw_prefs.cpp
    src/qw_progress.cpp
    src/qw_job.cpp
    src/qw_cli.cpp
            src/qw_formats.cpp
            src/qw_ui_model.cpp
            src/ui_linux.cpp
        )
        target_include_directories(QuadWarp PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
            ${QW_X11_INCLUDE_DIRS} ${QW_FT_INCLUDE_DIRS} ${QW_FC_INCLUDE_DIRS})
        target_compile_options(QuadWarp PRIVATE ${QW_X11_CFLAGS_OTHER} ${QW_FT_CFLAGS_OTHER})
        target_link_libraries(QuadWarp PRIVATE
            ${QW_X11_LIBRARIES} ${QW_FT_LIBRARIES} ${QW_FC_LIBRARIES})
        target_link_directories(QuadWarp PRIVATE
            ${QW_X11_LIBRARY_DIRS} ${QW_FT_LIBRARY_DIRS} ${QW_FC_LIBRARY_DIRS})
    else()
        message(STATUS "skipping the Linux GUI: libx11-dev / libfreetype-dev / libfontconfig-dev not found")
    endif()
endif()

# every target knows its own version, for --version
foreach(tgt QuadWarp)
    if(TARGET ${tgt})
        target_compile_definitions(${tgt} PRIVATE QW_VERSION="${PROJECT_VERSION}")
    endif()
endforeach()

# ---- regression tests ----
if(QUADWARP_BUILD_TESTS)
    add_executable(qw_test tests/qw_test.cpp src/qw_core.cpp src/qw_formats.cpp
                 src/qw_enhance.cpp src/qw_refine.cpp src/qw_pdf.cpp src/qw_tiff.cpp src/qw_progress.cpp src/qw_job.cpp
                 src/qw_prefs.cpp ${QW_IO_SRC})
    # UI model test: no window, just the click four corners -> warp -> save chain
    add_executable(qw_ui_test tests/qw_ui_test.cpp src/qw_core.cpp src/qw_formats.cpp ${QW_IO_SRC}
                 src/qw_i18n.cpp src/qw_theme.cpp
                 src/qw_prefs.cpp src/qw_progress.cpp src/qw_job.cpp src/qw_cli.cpp src/qw_formats.cpp
                 src/qw_ui_model.cpp src/qw_enhance.cpp src/qw_refine.cpp src/qw_pdf.cpp src/qw_tiff.cpp)
    target_include_directories(qw_ui_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_compile_options(qw_ui_test PRIVATE ${QW_MSVC_FLAGS})
    target_compile_definitions(qw_ui_test PRIVATE QW_VERSION="${PROJECT_VERSION}")
    target_compile_definitions(qw_test PRIVATE QW_VERSION="${PROJECT_VERSION}")
    target_include_directories(qw_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_compile_options(qw_test PRIVATE ${QW_MSVC_FLAGS})
    if(APPLE)
        target_compile_options(qw_test PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
        target_compile_options(qw_ui_test PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
        target_link_libraries(qw_test PRIVATE
            ${FOUNDATION_LIBRARY} ${IMAGEIO_LIBRARY}
            ${COREGRAPHICS_LIBRARY} ${UTI_LIBRARY})
        target_link_libraries(qw_ui_test PRIVATE
            ${FOUNDATION_LIBRARY} ${IMAGEIO_LIBRARY}
            ${COREGRAPHICS_LIBRARY} ${UTI_LIBRARY})
    endif()

    enable_testing()
    set(QW_SAMPLE "${CMAKE_CURRENT_SOURCE_DIR}/examples/before.jpg")
    if(EXISTS "${QW_SAMPLE}")
        add_test(NAME algorithm COMMAND qw_test "${QW_SAMPLE}")
        add_test(NAME ui_model COMMAND qw_ui_test "${QW_SAMPLE}")
    endif()
endif()
