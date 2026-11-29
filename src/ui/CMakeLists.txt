# src/ui/ — SwiftUI macOS application
#
# Pure Swift target. The C++ core is consumed through Swift/C++
# interoperability:
#   - src/core/include/module.modulemap exposes `module PC1500Core`
#   - Swift sources `import PC1500Core` (+ CxxStdlib for std.string)
#   - flags: -cxx-interoperability-mode=default and -I src/core/include

set(APP_SOURCES
    Sources/PC1500App.swift
    Sources/EmulatorModel.swift
    Sources/ContentView.swift
    Sources/LCDView.swift
    Sources/KeyboardView.swift
    Sources/PaperView.swift
    Sources/PlotterPDF.swift
    Sources/ProgramView.swift
    Sources/CassetteView.swift
    Sources/CassetteTape.swift
    Sources/ScopedFileAccess.swift
)

# App icon (generated from share/icon/app_icon.svg by share/icon/make_icns.sh)
set(APP_ICON "${CMAKE_SOURCE_DIR}/share/icon/AppIcon.icns")
set_source_files_properties(${APP_ICON} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

add_executable(PC1500Emulator MACOSX_BUNDLE ${APP_SOURCES} ${APP_ICON})

target_compile_options(PC1500Emulator PRIVATE
    "$<$<COMPILE_LANGUAGE:Swift>:-cxx-interoperability-mode=default>"
    "$<$<COMPILE_LANGUAGE:Swift>:-parse-as-library>"
    "$<$<COMPILE_LANGUAGE:Swift>:SHELL:-I ${CMAKE_SOURCE_DIR}/src/core/include>"
)

target_link_libraries(PC1500Emulator PRIVATE pc1500core)

set_target_properties(PC1500Emulator PROPERTIES
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
    MACOSX_BUNDLE_BUNDLE_NAME "PC-1500 Emulator"
    MACOSX_BUNDLE_ICON_FILE "AppIcon"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.example.pc1500emulator"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "com.example.pc1500emulator"
    XCODE_ATTRIBUTE_SWIFT_VERSION "5.0"
    XCODE_ATTRIBUTE_CODE_SIGN_ENTITLEMENTS "${CMAKE_CURRENT_SOURCE_DIR}/PC1500Emulator.entitlements"
    XCODE_ATTRIBUTE_CODE_SIGN_INJECT_BASE_ENTITLEMENTS "$<IF:$<CONFIG:Debug>,YES,NO>"
    XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "-"
)

if(PC1500_DISTRIBUTION)
    set(PC1500_BUILD_NUMBER "2" CACHE STRING "Distribution build number")
    set(PC1500_BUNDLE_IDENTIFIER "com.example.pc1500emulator" CACHE STRING "Distribution bundle identifier")
    set_target_properties(PC1500Emulator PROPERTIES
        MACOSX_BUNDLE_BUNDLE_VERSION "${PC1500_BUILD_NUMBER}"
        MACOSX_BUNDLE_GUI_IDENTIFIER "${PC1500_BUNDLE_IDENTIFIER}"
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${PC1500_BUNDLE_IDENTIFIER}"
        XCODE_ATTRIBUTE_CURRENT_PROJECT_VERSION "${PC1500_BUILD_NUMBER}"
        XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "Apple Development"
        XCODE_ATTRIBUTE_CODE_SIGN_STYLE "Automatic"
        XCODE_ATTRIBUTE_ENABLE_HARDENED_RUNTIME "YES"
        XCODE_ATTRIBUTE_CLANG_CXX_LANGUAGE_STANDARD "c++17"
        XCODE_ATTRIBUTE_INSTALL_PATH "/Applications"
        XCODE_ATTRIBUTE_SKIP_INSTALL "NO"
    )
endif()

# Remove ROM resources left by older builds and bundle the BASIC examples.
add_custom_command(TARGET PC1500Emulator POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E rm -rf
        "$<TARGET_BUNDLE_CONTENT_DIR:PC1500Emulator>/Resources/rom"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/share/examples"
        "$<TARGET_BUNDLE_CONTENT_DIR:PC1500Emulator>/Resources/examples"
    COMMENT "Copying BASIC examples into the app bundle"
)
