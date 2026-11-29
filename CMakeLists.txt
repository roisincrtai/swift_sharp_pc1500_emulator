cmake_minimum_required(VERSION 3.25)

# PC-1500 Emulator — Sharp PC-1500 pocket computer emulator
#
#   UI:   Swift / SwiftUI (macOS only)
#   Core: pure C++17 (no Qt, no Apple dependencies)
#   Glue: Swift/C++ interoperability via src/core/include/module.modulemap
#
# Presets (recommended):
#   cmake --preset macos                  # configure macOS (Xcode generator)
#   cmake --build --preset macos -j       # build Release app bundle
#   open build/unsigned/Release/PC1500Emulator.app
#
# Headless core test (any platform, used for CI / emulation verification):
#   cmake --preset linux                  # or macos
#   cmake --build --preset linux -j
#   ./build/unsigned/Release/pc1500coretest "/path/to/your/roms/SYS-1500.rom"
#
# Manual (without presets):
#   cmake -S . -B build/artifacts -GXcode # macOS
#   cmake -S . -B build/artifacts         # Linux (core + test only)
#   cmake --build build/artifacts --config Release
#
# Output layout:
#   build/artifacts/  — CMake build intermediates (binaryDir)
#   build/unsigned/   — app bundle / test executable
#   build/lib/        — static libraries
#
# Clean:
#   rm -rf build/

# ============================================================================
# In-source build guard — all generated files must stay under build/
# ============================================================================
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
    message(FATAL_ERROR
        "\nIn-source builds are not allowed.\n"
        "Run one of:\n"
        "  cmake --preset macos             (macOS — recommended)\n"
        "  cmake -S . -B build/artifacts -GXcode\n"
        "If you already ran cmake in the source root, clean up first:\n"
        "  rm -rf CMakeCache.txt CMakeFiles/ cmake_install.cmake\n"
    )
endif()

# On macOS, enable Swift for the SwiftUI layer
if(APPLE)
    project(PC1500Emulator VERSION 1.0.0 LANGUAGES C CXX Swift)
    set(CMAKE_Swift_LANGUAGE_VERSION 5)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0" CACHE STRING "Minimum macOS deployment target")
else()
    project(PC1500Emulator VERSION 1.0.0 LANGUAGES C CXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Output directories
option(PC1500_DISTRIBUTION "Configure the macOS app for Xcode archive export" OFF)
set(BUILD_OUTPUT_ROOT "${CMAKE_SOURCE_DIR}/build")
if(PC1500_DISTRIBUTION)
    set(BUILD_OUTPUT_ROOT "${CMAKE_BINARY_DIR}/products")
    set(CMAKE_XCODE_ATTRIBUTE_SKIP_INSTALL "YES")
endif()
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${BUILD_OUTPUT_ROOT}/unsigned)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${BUILD_OUTPUT_ROOT}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${BUILD_OUTPUT_ROOT}/lib)

# Multi-config generators (Xcode) need per-config output directories
foreach(CONFIG Release Debug RelWithDebInfo MinSizeRel)
    string(TOUPPER ${CONFIG} CONFIG_UPPER)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${CONFIG_UPPER} ${BUILD_OUTPUT_ROOT}/unsigned/${CONFIG})
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${CONFIG_UPPER} ${BUILD_OUTPUT_ROOT}/lib/${CONFIG})
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${CONFIG_UPPER} ${BUILD_OUTPUT_ROOT}/lib/${CONFIG})
endforeach()

# Pure C++ emulator core (LH5801 CPU, memory bus, LH5811 I/O, facade)
add_subdirectory(src/core)

# SwiftUI application (macOS only)
if(APPLE)
    add_subdirectory(src/ui)
endif()
