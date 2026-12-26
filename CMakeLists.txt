cmake_minimum_required(VERSION 3.21)

# Version of Vapr: v[MAJOR].[MINOR]-b[BUILDRUN]
set(VAPR_VERSION_MAJOR 0)
set(VAPR_VERSION_MINOR 5)

project(Vapr VERSION ${VAPR_VERSION_MAJOR}.${VAPR_VERSION_MINOR} LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The Servo engine (vapr_servo.dll, Rust, x86_64-pc-windows-msvc) links only with the MSVC kit
if(MINGW)
    message(FATAL_ERROR "Vapr uses the Servo engine built for MSVC, which cannot be linked with MinGW. "
                        "Configure with the Qt 6 MSVC 2022 64-bit kit (Visual Studio 2022 or newer).")
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Qml Quick QuickControls2 Network Svg LinguistTools)

# Servo bridge (engine/vapr_servo), built with "mach build --release" in the Servo checkout
set(VAPR_SERVO_DIR "C:/servo/target/release" CACHE PATH "Folder with vapr_servo.dll, vapr_servo.dll.lib and Servo's runtime DLLs")

if(NOT EXISTS "${VAPR_SERVO_DIR}/vapr_servo.dll.lib")
    message(FATAL_ERROR "vapr_servo.dll.lib not found in ${VAPR_SERVO_DIR}. Build the Servo bridge first "
                        "(see engine/README.md) or set VAPR_SERVO_DIR.")
endif()

add_library(vapr_servo SHARED IMPORTED)
set_target_properties(vapr_servo PROPERTIES
    IMPORTED_LOCATION "${VAPR_SERVO_DIR}/vapr_servo.dll"
    IMPORTED_IMPLIB "${VAPR_SERVO_DIR}/vapr_servo.dll.lib"
    INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_LIST_DIR}/engine/vapr_servo/include")

# Built-in VPN (engine/vapr_wireguard): a small Rust DLL, built here with cargo (https://rustup.rs)
find_program(VAPR_CARGO cargo HINTS "$ENV{USERPROFILE}/.cargo/bin" REQUIRED)
set(VAPR_WIREGUARD_SOURCE "${CMAKE_CURRENT_LIST_DIR}/engine/vapr_wireguard")
set(VAPR_WIREGUARD_TARGET "${CMAKE_BINARY_DIR}/wireguard")
set(VAPR_WIREGUARD_DLL "${VAPR_WIREGUARD_TARGET}/release/vapr_wireguard.dll")

# Always a release build: the tunnel encrypts all traffic, and cargo itself knows what is out of date
add_custom_target(build_wireguard
    COMMAND ${VAPR_CARGO} build --release --locked --manifest-path ${VAPR_WIREGUARD_SOURCE}/Cargo.toml
            --target-dir ${VAPR_WIREGUARD_TARGET}
    BYPRODUCTS ${VAPR_WIREGUARD_DLL} ${VAPR_WIREGUARD_DLL}.lib
    COMMENT "Building the WireGuard VPN client"
    VERBATIM)

add_library(vapr_wireguard SHARED IMPORTED)
set_target_properties(vapr_wireguard PROPERTIES
    IMPORTED_LOCATION "${VAPR_WIREGUARD_DLL}"
    IMPORTED_IMPLIB "${VAPR_WIREGUARD_DLL}.lib"
    INTERFACE_INCLUDE_DIRECTORIES "${VAPR_WIREGUARD_SOURCE}/include")

qt_standard_project_setup(REQUIRES 6.8)

# Content of downloaded design from Figma to Qt or similar
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/importedcontent/CMakeLists.txt")
    add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/importedcontent)
endif()

# ---------------------------------------------------------------------------
# BUILDRUN: increased by one on every build (buildrun.txt)
# ---------------------------------------------------------------------------
set(VAPR_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated")
set(VAPR_BUILDRUN_FILE "${CMAKE_SOURCE_DIR}/buildrun.txt")
set(VAPR_BUILDRUN_HEADER "${VAPR_GENERATED_DIR}/vapr_buildrun.h")
set(VAPR_BUILDRUN_ISS "${VAPR_GENERATED_DIR}/vapr_version.iss")

# Make sure the header exists at configure time so the first compile works
execute_process(COMMAND ${CMAKE_COMMAND}
    -DBUILDRUN_FILE=${VAPR_BUILDRUN_FILE}
    -DHEADER_FILE=${VAPR_BUILDRUN_HEADER}
    -DISS_FILE=${VAPR_BUILDRUN_ISS}
    -DVERSION_MAJOR=${VAPR_VERSION_MAJOR}
    -DVERSION_MINOR=${VAPR_VERSION_MINOR}
    -DBUMP=OFF
    -P ${CMAKE_SOURCE_DIR}/cmake/BumpBuildRun.cmake)

add_custom_target(bump_buildrun ALL
    COMMAND ${CMAKE_COMMAND}
        -DBUILDRUN_FILE=${VAPR_BUILDRUN_FILE}
        -DHEADER_FILE=${VAPR_BUILDRUN_HEADER}
        -DISS_FILE=${VAPR_BUILDRUN_ISS}
        -DVERSION_MAJOR=${VAPR_VERSION_MAJOR}
        -DVERSION_MINOR=${VAPR_VERSION_MINOR}
        -DBUMP=ON
        -P ${CMAKE_SOURCE_DIR}/cmake/BumpBuildRun.cmake
    BYPRODUCTS ${VAPR_BUILDRUN_HEADER} ${VAPR_BUILDRUN_ISS}
    COMMENT "Increasing Vapr BUILDRUN"
    VERBATIM)

# ---------------------------------------------------------------------------
# Application
# ---------------------------------------------------------------------------
qt_add_executable(Vapr
    src/main.cpp
    src/AppInfo.h src/AppInfo.cpp
    src/SecureMemory.h src/SecureMemory.cpp
    src/Settings.h src/Settings.cpp
    src/SingleInstance.h src/SingleInstance.cpp
    src/TrayController.h src/TrayController.cpp
    src/TrustList.h src/TrustList.cpp
    src/AccountCrypto.h src/AccountCrypto.cpp
    src/Bookmarks.h src/Bookmarks.cpp
    src/VpnManager.h src/VpnManager.cpp
    src/Language.h src/Language.cpp
    src/EventLog.h src/EventLog.cpp
    src/RequestFilter.h src/RequestFilter.cpp
    src/DohResolver.h src/DohResolver.cpp
    src/InterceptorProxy.h src/InterceptorProxy.cpp
    src/ProxyConnection.h src/ProxyConnection.cpp
    src/ProfileShredder.h src/ProfileShredder.cpp
    src/RequestInterceptor.h src/RequestInterceptor.cpp
    src/BrowserEngine.h src/BrowserEngine.cpp
    src/ServoView.h src/ServoView.cpp
    src/HelpDocument.h src/HelpDocument.cpp
    resources/vapr.rc
)

add_dependencies(Vapr bump_buildrun build_wireguard)

# Official languages of the European Union besides English, whose texts are in the sources.
# New texts: "cmake --build <dir> --target update_translations", then translate them in translations/*.ts
set(VAPR_LANGUAGES bg cs da de el es et fi fr ga hr hu it lt lv mt nl pl pt ro sk sl sv)
list(TRANSFORM VAPR_LANGUAGES REPLACE "(.+)" "translations/vapr_\\1.ts" OUTPUT_VARIABLE VAPR_TS_FILES)
list(TRANSFORM VAPR_LANGUAGES REPLACE "(.+)" "resources/help/help_\\1.html" OUTPUT_VARIABLE VAPR_HELP_FILES)

qt_add_translations(Vapr
    TS_FILES ${VAPR_TS_FILES}
    RESOURCE_PREFIX "/i18n")

target_include_directories(Vapr PRIVATE ${VAPR_GENERATED_DIR} src)

target_compile_definitions(Vapr PRIVATE
    VAPR_VERSION_MAJOR=${VAPR_VERSION_MAJOR}
    VAPR_VERSION_MINOR=${VAPR_VERSION_MINOR}
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)

qt_add_qml_module(Vapr
    URI Vapr
    QML_FILES
        qml/Main.qml
        qml/BrowserWindow.qml
        qml/BrowserTab.qml
        qml/SplashWindow.qml
        qml/SettingsDialog.qml
        qml/BookmarkDialog.qml
        qml/BookmarksWindow.qml
        qml/VpnWindow.qml
        qml/VpnProfileDialog.qml
        qml/HelpDialog.qml
        qml/AboutDialog.qml
        qml/ExitDialog.qml
        qml/Card.qml
        qml/StatTile.qml
        qml/PushButton.qml
        qml/IconButton.qml
        qml/ShortcutMenuItem.qml
        qml/CertificatePopup.qml
    RESOURCES
        resources/icons/vapr.svg
        resources/icons/back.svg
        resources/icons/forward.svg
        resources/icons/reload.svg
        resources/icons/stop.svg
        resources/images/splash.svg
        resources/images/pronic_apps_logo.png
        resources/help/help.html
        ${VAPR_HELP_FILES}
        resources/filters/blocklist.txt
        resources/filters/decoy.txt
        resources/engine/shield.js
        resources/engine/consent.js
)

set_target_properties(Vapr PROPERTIES
    WIN32_EXECUTABLE TRUE
    OUTPUT_NAME Vapr
)

target_link_libraries(Vapr PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Network Qt6::Svg
    vapr_servo vapr_wireguard
    advapi32 crypt32 user32 shell32)

# The VPN client goes next to Vapr.exe
add_custom_command(TARGET Vapr POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${VAPR_WIREGUARD_DLL} $<TARGET_FILE_DIR:Vapr>
    VERBATIM)

# Servo's runtime (vapr_servo.dll, ANGLE, GStreamer) goes next to Vapr.exe
add_custom_command(TARGET Vapr POST_BUILD
    COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${VAPR_SERVO_DIR} -DTARGET_DIR=$<TARGET_FILE_DIR:Vapr>
            -P ${CMAKE_CURRENT_LIST_DIR}/cmake/CopyServoRuntime.cmake
    VERBATIM)

install(TARGETS Vapr
    RUNTIME DESTINATION .
)

# ---------------------------------------------------------------------------
# Installer (Inno Setup): cmake --build <dir> --target installer
# ---------------------------------------------------------------------------
get_target_property(_vapr_qmake Qt6::qmake IMPORTED_LOCATION)
get_filename_component(_vapr_qt_bin "${_vapr_qmake}" DIRECTORY)
find_program(VAPR_WINDEPLOYQT windeployqt HINTS "${_vapr_qt_bin}")
get_filename_component(_vapr_compiler_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
find_program(VAPR_ISCC ISCC
    HINTS "$ENV{LOCALAPPDATA}/Programs/Inno Setup 6"
          "C:/Program Files (x86)/Inno Setup 6"
          "C:/Program Files/Inno Setup 6")

set(VAPR_DEPLOY_DIR "${CMAKE_BINARY_DIR}/deploy")

if(VAPR_WINDEPLOYQT AND VAPR_ISCC)
    add_custom_target(installer
        COMMAND ${CMAKE_COMMAND} -E rm -rf ${VAPR_DEPLOY_DIR}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${VAPR_DEPLOY_DIR}
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:Vapr> ${VAPR_WIREGUARD_DLL} ${VAPR_DEPLOY_DIR}
        COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${VAPR_SERVO_DIR} -DTARGET_DIR=${VAPR_DEPLOY_DIR}
            -P ${CMAKE_SOURCE_DIR}/cmake/CopyServoRuntime.cmake
        COMMAND ${CMAKE_COMMAND} -E env "PATH=${_vapr_compiler_bin};${_vapr_qt_bin};$ENV{PATH}"
            ${VAPR_WINDEPLOYQT} --release --compiler-runtime
            --qmldir ${CMAKE_SOURCE_DIR}/qml ${VAPR_DEPLOY_DIR}/Vapr.exe
        COMMAND ${VAPR_ISCC} /Q
            "/DSourceDir=${VAPR_DEPLOY_DIR}"
            "/DVersionFile=${VAPR_BUILDRUN_ISS}"
            "/O${CMAKE_SOURCE_DIR}/installables"
            ${CMAKE_SOURCE_DIR}/installer/Vapr.iss
        DEPENDS Vapr
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/installer
        COMMENT "Building Vapr installer"
        VERBATIM)
else()
    message(STATUS "Vapr: windeployqt or Inno Setup (ISCC) not found, 'installer' target disabled")
endif()
