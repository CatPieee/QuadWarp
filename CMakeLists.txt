cmake_minimum_required(VERSION 3.20)
project(QuadWarp VERSION 1.0.0 LANGUAGES CXX)

# 界面按平台各用系统自带的 API，谁也不带第三方运行时：
#   macOS   AppKit + ImageIO
#   Windows Win32 + GDI
#   Linux   X11 + FreeType + fontconfig
# 布局与交互逻辑统一在 src/qw_ui_model.cpp，三个前端共用。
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

# 平台相关的图像读写实现：macOS 用 ImageIO，其它平台用 stb
if(APPLE)
    set(QW_IO_SRC src/qw_io.mm)
else()
    set(QW_IO_SRC src/qw_io_portable.cpp)
endif()

# MSVC 下源码含中文字符串
set(QW_MSVC_FLAGS $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)

# ---- 命令行工具（所有平台）----
add_executable(qwctl tools/qwctl.cpp src/qw_core.cpp ${QW_IO_SRC})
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

# ---- macOS 图形界面 ----
if(APPLE AND QUADWARP_BUILD_GUI)
    add_executable(QuadWarp MACOSX_BUNDLE
        src/qw_core.cpp
        src/qw_io.mm
        src/qw_i18n.cpp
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

# ---- Windows 图形界面（Win32 + GDI，零第三方依赖）----
if(WIN32 AND QUADWARP_BUILD_GUI)
    add_executable(QuadWarp WIN32
        src/qw_core.cpp
        src/qw_io_portable.cpp
        src/qw_i18n.cpp
        src/qw_ui_model.cpp
        src/ui_win32.cpp
    )
    target_include_directories(QuadWarp PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_compile_options(QuadWarp PRIVATE ${QW_MSVC_FLAGS})
    target_link_libraries(QuadWarp PRIVATE gdi32 user32 comdlg32 shell32 msimg32)
    if(MINGW)
        target_link_options(QuadWarp PRIVATE -municode)
    endif()
    set_target_properties(QuadWarp PROPERTIES OUTPUT_NAME "QuadWarp")
endif()

# ---- Linux 图形界面（X11 + FreeType + fontconfig）----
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
            src/qw_io_portable.cpp
            src/qw_i18n.cpp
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
        message(STATUS "跳过 Linux 图形界面：缺少 libx11-dev / libfreetype-dev / libfontconfig-dev")
    endif()
endif()

# ---- 算法回归测试 ----
if(QUADWARP_BUILD_TESTS)
    add_executable(qw_test tests/qw_test.cpp src/qw_core.cpp ${QW_IO_SRC})
    # 界面模型的回归测试：不建窗口，只跑"点四下 -> 变正 -> 存盘"这条链
    add_executable(qw_ui_test tests/qw_ui_test.cpp src/qw_core.cpp ${QW_IO_SRC}
                 src/qw_i18n.cpp src/qw_ui_model.cpp)
    target_include_directories(qw_ui_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_compile_options(qw_ui_test PRIVATE ${QW_MSVC_FLAGS})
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
