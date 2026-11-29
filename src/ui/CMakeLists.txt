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
    # Ad-hoc signing by default; override with
    #   -DCODE_SIGN_IDENTITY="Developer ID Application: ..." if needed
    XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "-"
)

# Bundle the ROM images so the app finds them at
# <bundle>/Contents/Resources/rom (first path scanned at startup)
if(IS_DIRECTORY "${CMAKE_SOURCE_DIR}/share/rom")
    add_custom_command(TARGET PC1500Emulator POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/share/rom"
            "$<TARGET_BUNDLE_CONTENT_DIR:PC1500Emulator>/Resources/rom"
        COMMENT "Copying ROM images into the app bundle"
    )
endif()

# Bundle the BASIC example programs (<bundle>/Contents/Resources/examples)
add_custom_command(TARGET PC1500Emulator POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/share/examples"
        "$<TARGET_BUNDLE_CONTENT_DIR:PC1500Emulator>/Resources/examples"
    COMMENT "Copying BASIC examples into the app bundle"
)
