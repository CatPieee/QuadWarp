cmake_minimum_required(VERSION 3.20)
project(QuadWarp VERSION 1.0.0 LANGUAGES CXX OBJCXX)

# macOS 11 及以上；默认出 arm64 + x86_64 通用二进制
if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version" FORCE)
endif()
if(NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Target architectures" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OBJCXX_STANDARD 17)
set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(QUADWARP_BUILD_TESTS "Build the algorithm regression test" ON)

set(APP_SOURCES
    qw_core.cpp
    qw_io.mm
    qw_ui.mm
)

add_executable(QuadWarp MACOSX_BUNDLE ${APP_SOURCES})

target_include_directories(QuadWarp PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# Objective-C++ 用 ARC；C++ 部分不需要
target_compile_options(QuadWarp PRIVATE
    $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>
    -Wall
)

find_library(COCOA_LIBRARY Cocoa REQUIRED)
find_library(IMAGEIO_LIBRARY ImageIO REQUIRED)
find_library(COREGRAPHICS_LIBRARY CoreGraphics REQUIRED)
find_library(UTI_LIBRARY UniformTypeIdentifiers REQUIRED)

target_link_libraries(QuadWarp PRIVATE
    ${COCOA_LIBRARY}
    ${IMAGEIO_LIBRARY}
    ${COREGRAPHICS_LIBRARY}
    ${UTI_LIBRARY}
)

# ---- App bundle ----
set_target_properties(QuadWarp PROPERTIES
    OUTPUT_NAME "QuadWarp"
    MACOSX_BUNDLE_BUNDLE_NAME "QuadWarp"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.ruiling.quadwarp.native"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
    MACOSX_BUNDLE_ICON_FILE "AppIcon.icns"
    MACOSX_BUNDLE_COPYRIGHT "MIT License, 2026"
)

# 图标：拷成 AppIcon.icns 放进 Resources
add_custom_command(
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/AppIcon.icns"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/app.icns"
            "${CMAKE_CURRENT_BINARY_DIR}/AppIcon.icns"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/app.icns"
    COMMENT "Copying app icon"
)
add_custom_target(quadwarp_icon ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/AppIcon.icns")
add_dependencies(QuadWarp quadwarp_icon)
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/AppIcon.icns"
    PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
target_sources(QuadWarp PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/AppIcon.icns")

# ad-hoc 签名，双击即可运行
add_custom_command(TARGET QuadWarp POST_BUILD
    COMMAND codesign --force --deep --sign - "$<TARGET_BUNDLE_DIR:QuadWarp>"
    COMMENT "Ad-hoc signing"
)

# ---- 算法回归测试 ----
if(QUADWARP_BUILD_TESTS)
    add_executable(qw_test qw_core.cpp qw_io.mm qw_test.mm)
    target_include_directories(qw_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_options(qw_test PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    find_library(FOUNDATION_LIBRARY Foundation REQUIRED)
    target_link_libraries(qw_test PRIVATE
        ${FOUNDATION_LIBRARY} ${IMAGEIO_LIBRARY}
        ${COREGRAPHICS_LIBRARY} ${UTI_LIBRARY})
    enable_testing()
    set(QW_SAMPLE "${CMAKE_CURRENT_SOURCE_DIR}/../示例/原图-斜拍.jpg")
    if(EXISTS "${QW_SAMPLE}")
        add_test(NAME algorithm COMMAND qw_test "${QW_SAMPLE}")
    endif()
endif()
