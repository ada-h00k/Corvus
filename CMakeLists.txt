cmake_minimum_required(VERSION 3.16)

# Stable local/default version; release builds take their version from the
# vX.Y.Z or pre-release vX.Y.Z-beta.N Git tag. The numeric part feeds project()
# and the package metadata; the suffix is only shown in the app's About dialog.
set(CORVUS_VERSION "2.5.5")
set(CORVUS_VERSION_SUFFIX "-beta.1")
if(DEFINED ENV{GITHUB_REF_TYPE} AND "$ENV{GITHUB_REF_TYPE}" STREQUAL "tag")
    set(CORVUS_TAG "$ENV{GITHUB_REF_NAME}")
    if(NOT CORVUS_TAG MATCHES "^v([0-9]+\\.[0-9]+\\.[0-9]+)(-[0-9A-Za-z.]+)?$")
        message(FATAL_ERROR "Release tags must use the vMAJOR.MINOR.PATCH format, optionally with a suffix such as -beta.1 (for example v1.0.0)")
    endif()
    set(CORVUS_VERSION "${CMAKE_MATCH_1}")
    set(CORVUS_VERSION_SUFFIX "${CMAKE_MATCH_2}")
endif()

project(corvus VERSION ${CORVUS_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network Multimedia MultimediaWidgets Svg)
find_package(Qt6Keychain 0.14 REQUIRED)
find_package(Threads REQUIRED)

# Desktop notifications use the freedesktop.org D-Bus service (Linux/BSD).
if(UNIX AND NOT APPLE)
    find_package(Qt6 QUIET OPTIONAL_COMPONENTS DBus)
endif()

# Spell checking uses Hunspell (optional; without it the message field is simply not checked).
option(CORVUS_SPELLCHECK "Spell checking with Hunspell" ON)
if(CORVUS_SPELLCHECK)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(HUNSPELL QUIET IMPORTED_TARGET hunspell)
    endif()
endif()

# ---- Rust: encrypted history store (static library with C ABI) ------------
find_program(CARGO cargo REQUIRED)
set(STORE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/history-store)
set(CARGO_TARGET_DIR ${CMAKE_BINARY_DIR}/cargo)
set(STORE_LIB ${CARGO_TARGET_DIR}/release/${CMAKE_STATIC_LIBRARY_PREFIX}history_store${CMAKE_STATIC_LIBRARY_SUFFIX})

add_custom_target(history_store_cargo
    COMMAND ${CMAKE_COMMAND} -E env CARGO_TARGET_DIR=${CARGO_TARGET_DIR}
            ${CARGO} build --release --locked --manifest-path ${STORE_DIR}/Cargo.toml
    BYPRODUCTS ${STORE_LIB}
    COMMENT "Building Rust history store"
    USES_TERMINAL
)

add_library(history_store STATIC IMPORTED GLOBAL)
set_target_properties(history_store PROPERTIES
    IMPORTED_LOCATION ${STORE_LIB}
    INTERFACE_INCLUDE_DIRECTORIES ${STORE_DIR}/include
)
add_dependencies(history_store history_store_cargo)

# ---- Rust: application core behind CXX-Qt --------------------------------
# Non-visual logic lives in Rust; CXX-Qt (KDAB) generates the QObject glue and
# the C++ headers that the Qt Widgets front end includes. The crate is built
# while configuring as well, because its generated headers have to exist before
# any target that includes them is configured.
set(CORE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/crates/corvus-core)
set(CORE_TARGET_DIR ${CMAKE_BINARY_DIR}/cargo-core)
set(CORE_LIB ${CORE_TARGET_DIR}/release/${CMAKE_STATIC_LIBRARY_PREFIX}corvus_core${CMAKE_STATIC_LIBRARY_SUFFIX})

# Build the core with the same Qt CMake found, instead of whatever qmake the
# Rust build would otherwise pick up from PATH.
set(CORE_CARGO_ENV CARGO_TARGET_DIR=${CORE_TARGET_DIR})
if(TARGET Qt6::qmake)
    get_target_property(CORVUS_QMAKE Qt6::qmake IMPORTED_LOCATION)
    if(CORVUS_QMAKE)
        list(APPEND CORE_CARGO_ENV QMAKE=${CORVUS_QMAKE})
    endif()
endif()

function(corvus_core_cargo_build)
    execute_process(
        COMMAND ${CMAKE_COMMAND} -E env ${CORE_CARGO_ENV}
                ${CARGO} build --release --locked --manifest-path ${CORE_DIR}/Cargo.toml
        RESULT_VARIABLE core_result
    )
    if(NOT core_result EQUAL 0)
        message(FATAL_ERROR "Building the Rust application core (crates/corvus-core) failed")
    endif()
endfunction()

corvus_core_cargo_build()

# CXX-Qt writes the bridge headers into cargo's build directory; collect the
# include roots once the crate has been built above. The nesting depends on the
# cargo version - build/<crate>-<hash>/out on older releases and
# build/<crate>/<hash>/out on newer ones - so accept both layouts.
file(GLOB CORE_INCLUDE_DIRS
    "${CORE_TARGET_DIR}/release/build/*/out/cxxqtbuild/include"
    "${CORE_TARGET_DIR}/release/build/*/*/out/cxxqtbuild/include"
)
if(NOT CORE_INCLUDE_DIRS)
    message(FATAL_ERROR "CXX-Qt did not generate headers for the Rust application core")
endif()

add_custom_target(corvus_core_cargo
    COMMAND ${CMAKE_COMMAND} -E env ${CORE_CARGO_ENV}
            ${CARGO} build --release --locked --manifest-path ${CORE_DIR}/Cargo.toml
    BYPRODUCTS ${CORE_LIB}
    COMMENT "Building Rust application core"
    USES_TERMINAL
)

add_library(corvus_core STATIC IMPORTED GLOBAL)
set_target_properties(corvus_core PROPERTIES
    IMPORTED_LOCATION ${CORE_LIB}
    INTERFACE_INCLUDE_DIRECTORIES "${CORE_INCLUDE_DIRS}"
)
add_dependencies(corvus_core corvus_core_cargo)
# The CXX-Qt bindings inside the archive call into QtGui (QRegion and friends).
# A static archive needs that library after it on the link line, not only ahead
# of it through app_core's own Qt dependencies.
target_link_libraries(corvus_core INTERFACE Qt6::Gui)

# ---- Qt GUI ---------------------------------------------------------------
set(APP_SOURCES
    resources/sounds.qrc
    resources/icons.qrc

    src/ApngMovie.h
    src/ApngMovie.cpp
    src/Model.h
    src/Model.cpp
    src/NotificationSettings.h
    src/NotificationSettings.cpp
    src/SoundPlayer.h
    src/SoundPlayer.cpp
    src/Notifier.h
    src/Notifier.cpp
    src/NotificationPage.h
    src/NotificationPage.cpp
    src/AppIcon.h
    src/AppIcon.cpp
    src/AppFonts.h
    src/AppFonts.cpp
    src/Appearance.h
    src/Appearance.cpp
    src/AppearancePage.h
    src/AppearancePage.cpp
    src/ProfilePage.h
    src/ProfilePage.cpp
    src/ProfileDialog.h
    src/ProfileDialog.cpp
    src/MatrixGroupDialog.h
    src/MatrixGroupDialog.cpp
    src/MatrixGroupSettingsDialog.h
    src/MatrixGroupSettingsDialog.cpp
    src/MatrixJoinDialog.h
    src/MatrixJoinDialog.cpp
    src/IrcJoinDialog.h
    src/IrcJoinDialog.cpp
    src/XmppGroupDialog.h
    src/XmppGroupDialog.cpp
    src/XmppJoinDialog.h
    src/XmppJoinDialog.cpp
    src/InviteMembersDialog.h
    src/InviteMembersDialog.cpp
    src/MatrixVerifyDialog.h
    src/MatrixVerifyDialog.cpp
    src/SettingsDialog.h
    src/SettingsDialog.cpp
    src/Attachments.h
    src/Attachments.cpp
    src/Records.h
    src/Records.cpp
    src/Conversations.h
    src/Conversations.cpp
    src/Envelope.h
    src/Envelope.cpp
    src/EmojiPicker.h
    src/EmojiPicker.cpp
    src/GiphyPicker.h
    src/GiphyPicker.cpp
    src/GiphyApiKeyStore.h
    src/GiphyApiKeyStore.cpp
    src/StickerPicker.h
    src/StickerPicker.cpp
    src/ChatView.h
    src/ChatView.cpp
    src/ImageViewer.h
    src/ImageViewer.cpp
    src/VideoSurface.h
    src/VideoSurface.cpp
    src/MediaGallery.h
    src/MediaGallery.cpp
    src/SignalCli.h
    src/SignalCli.cpp
    src/Backends.h
    src/Backends.cpp
    src/Accounts.h
    src/Accounts.cpp
    src/AccountsDialog.h
    src/AccountsDialog.cpp
    src/MatrixAccountDialog.h
    src/MatrixAccountDialog.cpp
    src/IrcAccountDialog.h
    src/IrcAccountDialog.cpp
    src/XmppAccountDialog.h
    src/XmppAccountDialog.cpp
    src/TelegramAccountDialog.h
    src/TelegramAccountDialog.cpp
    src/HistoryStore.h
    src/HistoryStore.cpp
    src/HistoryKeychain.h
    src/HistoryKeychain.cpp
    src/PassphraseDialog.h
    src/PassphraseDialog.cpp
    src/AppLockSettings.h
    src/AppLockSettings.cpp
    src/AppLockPasswordDialog.h
    src/AppLockPasswordDialog.cpp
    src/LockDialog.h
    src/LockDialog.cpp
    src/GroupInfo.h
    src/GroupInfo.cpp
    src/GroupDialog.h
    src/GroupDialog.cpp
    src/GroupMemberDialog.h
    src/GroupMemberDialog.cpp
    src/GroupInvitesDialog.h
    src/GroupInvitesDialog.cpp
    src/MessageRequestsDialog.h
    src/MessageRequestsDialog.cpp
    src/VoiceRecorder.h
    src/VoiceRecorder.cpp
    src/SafetyNumber.h
    src/SafetyNumber.cpp
    src/SafetyNumberDialog.h
    src/SafetyNumberDialog.cpp
    src/MessageInput.h
    src/MessageInput.cpp
    src/SpellChecker.h
    src/SpellChecker.cpp
    src/PollDialog.h
    src/PollDialog.cpp
    src/MainWindow.h
    src/MainWindow.cpp
    src/LinkDialog.h
    src/LinkDialog.cpp
)

add_library(app_core STATIC ${APP_SOURCES})
target_include_directories(app_core PUBLIC src)
target_compile_definitions(app_core PUBLIC APP_VERSION="${PROJECT_VERSION}${CORVUS_VERSION_SUFFIX}")

target_link_libraries(app_core PUBLIC
    Qt6::Widgets
    Qt6::Network
    Qt6::Multimedia
    Qt6::MultimediaWidgets
    Qt6::Svg
    Qt6Keychain::Qt6Keychain
    history_store
    corvus_core
    Threads::Threads
    ${CMAKE_DL_LIBS}
)

if(WIN32)
    # System libraries required by the Rust static library (std + OS RNG, see history-store/src/rng.rs).
    target_link_libraries(app_core PUBLIC
        advapi32 bcrypt kernel32 ntdll userenv ws2_32 synchronization)
    # M_PI etc. in <cmath>; keep <windows.h> from defining min/max macros.
    target_compile_definitions(app_core PUBLIC _USE_MATH_DEFINES NOMINMAX WIN32_LEAN_AND_MEAN)
    if(MSVC)
        # The sources contain UTF-8 literals (…, ⏎, emoji).
        target_compile_options(app_core PUBLIC /utf-8)
    endif()
else()
    target_link_libraries(app_core PUBLIC m)
endif()

if(TARGET PkgConfig::HUNSPELL)
    target_link_libraries(app_core PUBLIC PkgConfig::HUNSPELL)
    target_compile_definitions(app_core PUBLIC HAVE_HUNSPELL)
    message(STATUS "Spell checking: Hunspell ${HUNSPELL_VERSION}")
else()
    message(STATUS "Spell checking: disabled (Hunspell not found)")
endif()

if(TARGET Qt6::DBus)
    target_link_libraries(app_core PUBLIC Qt6::DBus)
    target_compile_definitions(app_core PUBLIC HAVE_QT_DBUS)
    message(STATUS "Desktop notifications: desktop portal + freedesktop.org D-Bus fallback")
else()
    message(STATUS "Desktop notifications: tray icon fallback only (Qt DBus not found)")
endif()

# ---- Application executable -----------------------------------------------
if(WIN32)
    # GUI subsystem (no console window) with application icon and version info.
    configure_file(packaging/windows/corvus.rc.in ${CMAKE_BINARY_DIR}/corvus.rc @ONLY)
    add_executable(corvus WIN32 src/main.cpp ${CMAKE_BINARY_DIR}/corvus.rc)
else()
    add_executable(corvus src/main.cpp)
endif()
target_link_libraries(corvus PRIVATE app_core)

# Build only the main Qt application as a macOS .app bundle.
# Linux and other platforms continue to build a normal executable.
if(APPLE)
    # Own Info.plist: sets LSFileQuarantineEnabled, so files created by the app
    # (received attachments, temporary copies) get the com.apple.quarantine flag.
    # Child processes inherit that, hence the corvus-cli helper app below.
    configure_file(packaging/macos/Info.plist.in
        ${CMAKE_BINARY_DIR}/Info.plist @ONLY)
    set_target_properties(corvus PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_BINARY_DIR}/Info.plist
        MACOSX_BUNDLE_ICON_FILE AppIcon.icns
    )

    # Finder and Dock use the .icns referenced by CFBundleIconFile. Generate the
    # native macOS icon from the same SVG used by the other packages.
    find_program(QLMANAGE_EXECUTABLE qlmanage REQUIRED)
    find_program(SIPS_EXECUTABLE sips REQUIRED)
    find_program(ICONUTIL_EXECUTABLE iconutil REQUIRED)

    set(CORVUS_ICONSET_DIR "${CMAKE_BINARY_DIR}/AppIcon.iconset")
    set(CORVUS_ICON_PNG "${CMAKE_BINARY_DIR}/corvus.svg.png")
    set(CORVUS_ICON_ICNS "${CMAKE_BINARY_DIR}/AppIcon.icns")

    set(CORVUS_ICONSET_COMMANDS)
    foreach(size IN ITEMS 16 32 128 256 512)
        math(EXPR retina_size "${size} * 2")
        list(APPEND CORVUS_ICONSET_COMMANDS
            COMMAND "${SIPS_EXECUTABLE}" -z "${size}" "${size}" "${CORVUS_ICON_PNG}"
                    --out "${CORVUS_ICONSET_DIR}/icon_${size}x${size}.png"
            COMMAND "${SIPS_EXECUTABLE}" -z "${retina_size}" "${retina_size}" "${CORVUS_ICON_PNG}"
                    --out "${CORVUS_ICONSET_DIR}/icon_${size}x${size}@2x.png"
        )
    endforeach()

    add_custom_command(
        OUTPUT "${CORVUS_ICON_ICNS}"
        COMMAND ${CMAKE_COMMAND} -E rm -rf "${CORVUS_ICONSET_DIR}" "${CORVUS_ICON_PNG}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CORVUS_ICONSET_DIR}"
        COMMAND "${QLMANAGE_EXECUTABLE}" -t -s 1024 -o "${CMAKE_BINARY_DIR}"
                "${CMAKE_CURRENT_SOURCE_DIR}/packaging/corvus.svg"
        ${CORVUS_ICONSET_COMMANDS}
        COMMAND "${ICONUTIL_EXECUTABLE}" -c icns "${CORVUS_ICONSET_DIR}" -o "${CORVUS_ICON_ICNS}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/corvus.svg"
        COMMENT "Generating Corvus macOS application icon"
        VERBATIM
    )
    set_source_files_properties("${CORVUS_ICON_ICNS}" PROPERTIES
        GENERATED TRUE
        MACOSX_PACKAGE_LOCATION Resources
    )
    target_sources(corvus PRIVATE "${CORVUS_ICON_ICNS}")

    # corvus-cli helper, embedded as Contents/Helpers/corvus-signal-cli.app (src/SignalCliHelper.cpp).
    configure_file(packaging/macos/SignalCliHelper.plist.in
        ${CMAKE_BINARY_DIR}/SignalCliHelper.plist @ONLY)
    add_executable(corvus-signal-cli MACOSX_BUNDLE src/SignalCliHelper.cpp)
    set_target_properties(corvus-signal-cli PROPERTIES
        AUTOMOC OFF
        AUTORCC OFF
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_BINARY_DIR}/SignalCliHelper.plist
    )
    # Whenever either bundle is rebuilt; the outer bundle is signed again around the new helper.
    set(CORVUS_HELPER_APP "$<TARGET_BUNDLE_CONTENT_DIR:corvus>/Helpers/corvus-signal-cli.app")
    set(CORVUS_HELPER_STAMP ${CMAKE_BINARY_DIR}/corvus-signal-cli-embedded.stamp)
    add_custom_command(OUTPUT ${CORVUS_HELPER_STAMP}
        COMMAND ${CMAKE_COMMAND} -E copy_directory "$<TARGET_BUNDLE_DIR:corvus-signal-cli>" "${CORVUS_HELPER_APP}"
        COMMAND codesign --force --sign - "${CORVUS_HELPER_APP}"
        COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:corvus>"
        COMMAND ${CMAKE_COMMAND} -E touch ${CORVUS_HELPER_STAMP}
        DEPENDS corvus corvus-signal-cli
        VERBATIM
    )
    add_custom_target(corvus-signal-cli-embed ALL DEPENDS ${CORVUS_HELPER_STAMP})
endif()

# A small standalone test used by the AppImage packaging job. Keep it
# available even when the regular (larger) CORVUS_TESTS suite is disabled.
add_executable(emoji_font_test EXCLUDE_FROM_ALL tests/emoji_font_test.cpp)
target_link_libraries(emoji_font_test PRIVATE app_core)

# The Flatpak runs this from /app/bin before removing it from the finished bundle.
option(CORVUS_FLATPAK_TEST "Check backend discovery inside the Flatpak" OFF)
if(CORVUS_FLATPAK_TEST)
    add_executable(flatpak_backend_test tests/flatpak_backend_test.cpp)
    target_link_libraries(flatpak_backend_test PRIVATE app_core)
    install(TARGETS flatpak_backend_test RUNTIME DESTINATION bin)
endif()

# ---- Tests (headless): cmake -DCORVUS_TESTS=ON, then ctest ------------------
option(CORVUS_TESTS "Build the GUI integration test" OFF)

if(CORVUS_TESTS)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)

    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS tests/mock-signal-cli.py)
    file(COPY tests/mock-signal-cli.py DESTINATION ${CMAKE_BINARY_DIR}/tests
         FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
                         GROUP_READ GROUP_EXECUTE
                         WORLD_READ WORLD_EXECUTE)

    add_executable(gui_integration_test tests/gui_integration_test.cpp)
    target_link_libraries(gui_integration_test PRIVATE app_core Qt6::Test)
    target_compile_definitions(gui_integration_test PRIVATE
        MOCK_CLI="${CMAKE_BINARY_DIR}/tests/mock-signal-cli.py")
    if(TARGET Qt6::DBus)
        find_program(DBUS_RUN_SESSION dbus-run-session)
    endif()
    if(DBUS_RUN_SESSION)
        add_test(NAME gui_integration
            COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:gui_integration_test>)
    else()
        add_test(NAME gui_integration COMMAND gui_integration_test)
    endif()

    add_executable(catchup_order_test tests/catchup_order_test.cpp)
    target_link_libraries(catchup_order_test PRIVATE app_core Qt6::Test)
    target_compile_definitions(catchup_order_test PRIVATE
        MOCK_CLI="${CMAKE_BINARY_DIR}/tests/mock-signal-cli.py")
    add_test(NAME catchup_order COMMAND catchup_order_test)
    set_tests_properties(catchup_order PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 180
    )

    add_executable(safety_number_test tests/safety_number_test.cpp)
    target_link_libraries(safety_number_test PRIVATE app_core Qt6::Test)
    target_compile_definitions(safety_number_test PRIVATE
        MOCK_CLI="${CMAKE_BINARY_DIR}/tests/mock-signal-cli.py")
    add_test(NAME safety_number COMMAND safety_number_test)
    set_tests_properties(safety_number PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 120
    )

    add_executable(safety_change_test tests/safety_change_test.cpp)
    target_link_libraries(safety_change_test PRIVATE app_core)
    target_compile_definitions(safety_change_test PRIVATE
        MOCK_CLI="${CMAKE_BINARY_DIR}/tests/mock-signal-cli.py")
    add_test(NAME safety_change COMMAND safety_change_test)
    set_tests_properties(safety_change PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 180
    )

    add_executable(group_management_test tests/group_management_test.cpp)
    target_link_libraries(group_management_test PRIVATE app_core Qt6::Test)
    target_compile_definitions(group_management_test PRIVATE
        MOCK_CLI="${CMAKE_BINARY_DIR}/tests/mock-signal-cli.py")
    add_test(NAME group_management COMMAND group_management_test)
    set_tests_properties(group_management PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 180
    )

    add_executable(group_window_test tests/group_window_test.cpp)
    target_link_libraries(group_window_test PRIVATE app_core)
    target_compile_definitions(group_window_test PRIVATE
        MOCK_CLI="${CMAKE_BINARY_DIR}/tests/mock-signal-cli.py")
    add_test(NAME group_window COMMAND group_window_test)
    set_tests_properties(group_window PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 180
    )

    add_executable(profile_forward_test tests/profile_forward_test.cpp)
    target_link_libraries(profile_forward_test PRIVATE app_core)
    target_compile_definitions(profile_forward_test PRIVATE
        MOCK_CLI="${CMAKE_BINARY_DIR}/tests/mock-signal-cli.py")
    add_test(NAME profile_forward COMMAND profile_forward_test)
    set_tests_properties(profile_forward PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 180
    )

    add_executable(voice_recorder_test tests/voice_recorder_test.cpp)
    target_link_libraries(voice_recorder_test PRIVATE app_core Qt6::Test)
    add_test(NAME voice_recorder COMMAND voice_recorder_test)
    set_tests_properties(voice_recorder PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

    add_executable(voice_window_test tests/voice_window_test.cpp)
    target_link_libraries(voice_window_test PRIVATE app_core)
    target_compile_definitions(voice_window_test PRIVATE
        MOCK_CLI="${CMAKE_BINARY_DIR}/tests/mock-signal-cli.py")
    add_test(NAME voice_window COMMAND voice_window_test)
    set_tests_properties(voice_window PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)

    add_executable(startup_test tests/startup_test.cpp)
    target_link_libraries(startup_test PRIVATE app_core)
    target_compile_definitions(startup_test PRIVATE
        MOCK_CLI="${CMAKE_BINARY_DIR}/tests/mock-signal-cli.py")
    add_test(NAME startup COMMAND startup_test)
    set_tests_properties(startup PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 240
    )

    add_executable(multiaccount_test tests/multiaccount_test.cpp)
    target_link_libraries(multiaccount_test PRIVATE app_core)
    target_compile_definitions(multiaccount_test PRIVATE
        MOCK_CLI="${CMAKE_BINARY_DIR}/tests/mock-signal-cli.py")
    add_test(NAME multiaccount COMMAND multiaccount_test)
    set_tests_properties(multiaccount PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 180
    )

    if(TARGET Qt6::DBus)
        find_program(DBUS_RUN_SESSION dbus-run-session)
        if(DBUS_RUN_SESSION)
            add_executable(alerts_test tests/alerts_test.cpp)
            target_link_libraries(alerts_test PRIVATE app_core Qt6::DBus Qt6::Test)
            target_compile_definitions(alerts_test PRIVATE
                MOCK_CLI="${CMAKE_BINARY_DIR}/tests/mock-signal-cli.py")

            find_program(XVFB_RUN xvfb-run)
            if(XVFB_RUN)
                add_test(NAME alerts
                    COMMAND ${XVFB_RUN} -a ${DBUS_RUN_SESSION} -- $<TARGET_FILE:alerts_test>)
                set_tests_properties(alerts PROPERTIES
                    ENVIRONMENT "QT_QPA_PLATFORM=xcb"
                    TIMEOUT 300
                )
            else()
                add_test(NAME alerts
                    COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:alerts_test>)
                set_tests_properties(alerts PROPERTIES
                    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                    TIMEOUT 300
                )
            endif()
        else()
            message(STATUS "dbus-run-session not found: alerts test skipped")
        endif()
    endif()

    add_executable(media_gallery_test tests/media_gallery_test.cpp)
    target_link_libraries(media_gallery_test PRIVATE app_core Qt6::Test)
    add_test(NAME media_gallery COMMAND media_gallery_test)
    set_tests_properties(media_gallery PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
    )

    add_executable(attachment_safety_test tests/attachment_safety_test.cpp)
    target_link_libraries(attachment_safety_test PRIVATE app_core Qt6::Test)
    add_test(NAME attachment_safety COMMAND attachment_safety_test)
    set_tests_properties(attachment_safety PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
    )

    add_executable(emoji_gif_test tests/emoji_gif_test.cpp)
    target_link_libraries(emoji_gif_test PRIVATE app_core Qt6::Test)
    add_test(NAME emoji_gif COMMAND emoji_gif_test)
    set_tests_properties(emoji_gif PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
    )

    add_executable(view_once_test tests/view_once_test.cpp)
    target_link_libraries(view_once_test PRIVATE app_core Qt6::Test)
    add_test(NAME view_once COMMAND view_once_test)
    set_tests_properties(view_once PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
    )

    add_executable(polls_test tests/polls_test.cpp)
    target_link_libraries(polls_test PRIVATE app_core Qt6::Test)
    add_test(NAME polls COMMAND polls_test)

    add_executable(contact_test tests/contact_test.cpp)
    target_link_libraries(contact_test PRIVATE app_core Qt6::Test)
    add_test(NAME contact COMMAND contact_test)
    set_tests_properties(polls contact PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
    )

    add_executable(link_preview_test tests/link_preview_test.cpp)
    target_link_libraries(link_preview_test PRIVATE app_core Qt6::Test)
    add_test(NAME link_preview COMMAND link_preview_test)
    set_tests_properties(link_preview PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
    )

    add_executable(receipt_typing_test tests/receipt_typing_test.cpp)
    target_link_libraries(receipt_typing_test PRIVATE app_core Qt6::Test)
    add_test(NAME receipt_typing COMMAND receipt_typing_test)
    set_tests_properties(receipt_typing PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
    )

    add_executable(spellchecker_test tests/spellchecker_test.cpp)
    target_link_libraries(spellchecker_test PRIVATE app_core Qt6::Test)
    add_test(NAME spellchecker COMMAND spellchecker_test)
    set_tests_properties(spellchecker PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
    )

    add_executable(mentions_test tests/mentions_test.cpp)
    target_link_libraries(mentions_test PRIVATE app_core Qt6::Test)
    add_test(NAME mentions COMMAND mentions_test)
    set_tests_properties(mentions PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
    )

    add_executable(mention_ui_test tests/mention_ui_test.cpp)
    target_link_libraries(mention_ui_test PRIVATE app_core)
    target_compile_definitions(mention_ui_test PRIVATE
        MOCK_CLI="${CMAKE_BINARY_DIR}/tests/mock-signal-cli.py")
    add_test(NAME mention_ui COMMAND mention_ui_test)
    set_tests_properties(mention_ui PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 180
    )

    add_executable(message_styles_test tests/message_styles_test.cpp)
    target_link_libraries(message_styles_test PRIVATE app_core Qt6::Test)
    add_test(NAME message_styles COMMAND message_styles_test)
    set_tests_properties(message_styles PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
    )

    add_executable(conversation_order_test tests/conversation_order_test.cpp)
    target_link_libraries(conversation_order_test PRIVATE app_core Qt6::Test)
    add_test(NAME conversation_order COMMAND conversation_order_test)
    set_tests_properties(conversation_order PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
    )

    add_executable(notifier_test tests/notifier_test.cpp)
    target_link_libraries(notifier_test PRIVATE app_core Qt6::Test)
    add_test(NAME notifier COMMAND notifier_test)
    set_tests_properties(notifier PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
    )

    add_executable(signalcli_drain_test tests/signalcli_drain_test.cpp)
    target_link_libraries(signalcli_drain_test PRIVATE app_core Qt6::Test)
    add_test(NAME signalcli_drain COMMAND signalcli_drain_test)
    set_tests_properties(signalcli_drain PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 120
    )

    add_executable(history_store_test tests/history_store_test.cpp)
    target_link_libraries(history_store_test PRIVATE app_core)
    add_test(NAME history_store COMMAND history_store_test)
    set_tests_properties(history_store PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 120
    )

    # Layout benchmark (run by hand: ./chatview_bench [messages]); not part of ctest.
    add_executable(chatview_bench tests/chatview_bench.cpp)
    target_link_libraries(chatview_bench PRIVATE app_core)

    # Chat-switch benchmark (run by hand: ./conversations_bench [messages]); not part of ctest.
    add_executable(conversations_bench tests/conversations_bench.cpp)
    target_link_libraries(conversations_bench PRIVATE app_core)

    add_executable(backends_test tests/backends_test.cpp)
    target_link_libraries(backends_test PRIVATE app_core)
    add_test(NAME backends COMMAND backends_test)
    set_tests_properties(backends PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
    )

    add_executable(duress_wipe_test tests/duress_wipe_test.cpp)
    target_link_libraries(duress_wipe_test PRIVATE app_core)
    add_test(NAME duress_wipe COMMAND duress_wipe_test)
    set_tests_properties(duress_wipe PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60
    )

    add_executable(chatview_test tests/chatview_test.cpp)
    target_link_libraries(chatview_test PRIVATE app_core Qt6::Test)
    add_test(NAME chatview COMMAND chatview_test)
    set_tests_properties(chatview PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 120
    )

    set_tests_properties(gui_integration PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 240
    )
endif()

# ---- Installation ---------------------------------------------------------
include(GNUInstallDirs)

install(TARGETS corvus
    # Required when corvus is built as a MACOSX_BUNDLE.
    BUNDLE DESTINATION .
    # Used for regular executables on Linux and other platforms.
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

if(NOT WIN32)
    install(FILES packaging/corvus.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
    )

    install(FILES packaging/corvus.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
    )
endif()
# Screenshot tool (only built on request: cmake --build build --target shots)
add_executable(shots EXCLUDE_FROM_ALL tests/shots.cpp)
target_link_libraries(shots PRIVATE app_core)
