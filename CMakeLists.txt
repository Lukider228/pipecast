cmake_minimum_required(VERSION 3.24)

project(pipecast
    VERSION 1.1.1
    DESCRIPTION "Soundboard and system audio relay for PipeWire"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

# KF6Config drags Qt6Qml in with it, and that one defines the versionless
# functions only if it knows Qt's major version. In our layout it has not
# been set by this point, and configuring failed with
# "qt_generate_foreign_qml_types() is only available in Qt 6".
set(QT_DEFAULT_MAJOR_VERSION 6)

find_package(ECM REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(FeatureSummary)

find_package(Qt6 6.7 REQUIRED COMPONENTS Core DBus Gui Widgets Network Svg LinguistTools)
find_package(KF6 REQUIRED COMPONENTS
    Config
    CoreAddons
    I18n
)

find_package(PkgConfig REQUIRED)
pkg_check_modules(PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
pkg_check_modules(FFMPEG   REQUIRED IMPORTED_TARGET
    libavformat
    libavcodec
    libavutil
    libswresample
)

qt_standard_project_setup()

# PipeWire's tables of callbacks are filled in by name and only as far as they
# are needed; that is how they are meant to be used. A hundred warnings about the
# rest hide the one that matters.
add_compile_options(-Wno-missing-field-initializers)

set(PIPECAST_SOURCES
    src/audio/CoverCache.cpp
    src/audio/Decoder.cpp
    src/audio/DecodeManager.cpp
    src/audio/AudioEngine.cpp
    src/audio/VirtualMic.cpp
    src/audio/BroadcastMixer.cpp
    src/audio/BroadcastRouter.cpp
    src/audio/LoudnessMeter.cpp
    src/audio/MicListener.cpp
    src/audio/PipeWireGraph.cpp
    src/audio/Spectrum.cpp
    src/audio/Speech.cpp
    src/audio/WaveCache.cpp

    src/core/Autostart.cpp
    src/core/Search.cpp
    src/core/Settings.cpp
    src/core/SingleInstance.cpp
    src/core/Sound.cpp
    src/core/SoundLibrary.cpp

    src/net/PictureSearch.cpp
    src/net/SoundCatalog.cpp
    src/net/UpdateChecker.cpp
    src/net/Updater.cpp

    src/input/HotkeyClient.cpp
    src/input/KeyService.cpp
    src/input/KeyNames.cpp

    src/playback/Player.cpp

    src/ui/AirPage.cpp
    src/ui/CatalogPage.cpp
    src/ui/ColourPicker.cpp
    src/ui/Controls.cpp
    src/ui/Effects.cpp
    src/ui/Equalizer.cpp
    src/ui/Frames.cpp
    src/ui/Pictures.cpp
    src/ui/PicturePicker.cpp
    src/ui/Icons.cpp
    src/ui/KeyPrompt.cpp
    src/ui/MainWindow.cpp
    src/ui/MasterVolume.cpp
    src/ui/Overdrive.cpp
    src/ui/PageStack.cpp
    src/ui/PlayerBar.cpp
    src/ui/SearchField.cpp
    src/ui/SettingRow.cpp
    src/ui/SettingsPage.cpp
    src/ui/Sidebar.cpp
    src/ui/SoundGrid.cpp
    src/ui/SoundPanel.cpp
    src/ui/SoundTile.cpp
    src/ui/SpeechPage.cpp
    src/ui/Theme.cpp
    src/ui/ThemeRow.cpp
    src/ui/Timeline.cpp
    src/ui/TrayIcon.cpp
    src/ui/VoiceWay.cpp
    src/ui/Welcome.cpp
)
add_executable(pipecast src/main.cpp ${PIPECAST_SOURCES})

# One place for the version: the project() line at the top.
add_compile_definitions(PIPECAST_VERSION="${PROJECT_VERSION}")

# The pass-through key service. A binary of its own, and deliberately
# without Qt: it runs as root and reads /dev/input, so it must contain
# nothing beyond libc and few enough lines to be read in full.
add_executable(pipecast-hotkeyd src/hotkeyd/main.cpp)

target_include_directories(pipecast PRIVATE src)

set(PIPECAST_LIBRARIES
    Qt6::Core
    Qt6::Gui
    Qt6::DBus
    Qt6::Network
    Qt6::Svg
    Qt6::Widgets
    KF6::ConfigCore
    KF6::CoreAddons
    KF6::I18n
    PkgConfig::PIPEWIRE
    PkgConfig::FFMPEG
)
target_link_libraries(pipecast PRIVATE ${PIPECAST_LIBRARIES})

# The interface translation.
#
# The source language is English: the strings are written in English right
# in the code, and Russian lives as a translation in
# translations/pipecast_ru.ts. That way the project reads from the outside,
# and that is how every Qt program is arranged.
#
# The finished .qm files are embedded into the binary itself (the :/i18n/
# resource), so the translation cannot fall behind the program or get lost
# during installation.
#
# Assembled by hand rather than with the ready-made qt_add_translations.
# That function breaks on a space in the path to the project: it cuts
# "/data/Code Projects/Pipecast" at the space and looks for a target
# "Projects/Pipecast/build" that does not exist. Here the paths are passed
# quoted and VERBATIM, so a space does no harm.
set(PIPECAST_TS_FILES "${CMAKE_CURRENT_SOURCE_DIR}/translations/pipecast_ru.ts")
set(PIPECAST_QM_DIR "${CMAKE_CURRENT_BINARY_DIR}/i18n")
file(MAKE_DIRECTORY "${PIPECAST_QM_DIR}")

set(PIPECAST_QM_FILES "")
foreach(ts IN LISTS PIPECAST_TS_FILES)
    get_filename_component(ts_name "${ts}" NAME_WE)
    set(qm "${PIPECAST_QM_DIR}/${ts_name}.qm")
    add_custom_command(
        OUTPUT "${qm}"
        COMMAND Qt6::lrelease "${ts}" -qm "${qm}"
        DEPENDS "${ts}"
        COMMENT "lrelease ${ts_name}.qm"
        VERBATIM
    )
    list(APPEND PIPECAST_QM_FILES "${qm}")
endforeach()

qt_add_resources(pipecast "pipecast_translations"
    PREFIX "/i18n"
    BASE "${PIPECAST_QM_DIR}"
    FILES ${PIPECAST_QM_FILES}
)

# Rebuild the .ts from the strings in the code:
#     cmake --build build --target update_translations
# A target of its own rather than part of every build: lupdate rewrites the
# translator's file, and that must not happen silently behind their back.
add_custom_target(update_translations
    COMMAND Qt6::lupdate -no-obsolete -locations relative
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
            -ts ${PIPECAST_TS_FILES}
    COMMENT "lupdate: gathering the strings from src/ into translations/"
    VERBATIM
)

# Tests: cmake -B build-tests -DPIPECAST_TESTS=ON, build, then ctest.
# Off by default: whoever installs the program should not have to build them.
option(PIPECAST_TESTS "Build the regression tests" OFF)
if(PIPECAST_TESTS)
    find_package(Qt6 6.7 REQUIRED COMPONENTS Test)
    enable_testing()
    # The program is compiled once for all of them. The defects behind these
    # tests were found by the sanitizer, and some do not show without it.
    add_library(pipecast_tested OBJECT ${PIPECAST_SOURCES})
    target_include_directories(pipecast_tested PUBLIC src)
    target_link_libraries(pipecast_tested PUBLIC ${PIPECAST_LIBRARIES})
    target_compile_options(pipecast_tested PUBLIC -fsanitize=address -D_GLIBCXX_ASSERTIONS)
    target_link_options(pipecast_tested PUBLIC -fsanitize=address)
    # Apart from one another, so that ctest -j runs them side by side: each
    # gets a PipeWire of its own.
    foreach(suite library window playback monkey)
        add_executable(test-${suite} tests/${suite}.cpp)
        target_link_libraries(test-${suite} PRIVATE pipecast_tested Qt6::Test)
        target_compile_definitions(test-${suite} PRIVATE PIPECAST_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME ${suite}
            COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/tests/with-private-pipewire.sh"
                    "$<TARGET_FILE:test-${suite}>")
        set_tests_properties(${suite} PROPERTIES
            TIMEOUT 120 ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
    endforeach()
    # Takes pictures of the program; see the top of the file. Not a test.
    add_executable(test-pictures EXCLUDE_FROM_ALL tests/pictures.cpp)
    target_link_libraries(test-pictures PRIVATE pipecast_tested Qt6::Test)
endif()

install(TARGETS pipecast ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
install(FILES data/io.github.pipecast.desktop
        DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES data/io.github.pipecast.metainfo.xml
        DESTINATION ${KDE_INSTALL_METAINFODIR})
install(FILES data/icons/pipecast.svg
        DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps)
# The virtual microphone's install script and its systemd units.
# The scripts/ + systemd/ layout has to be preserved: the script looks for
# the units in a folder next to itself.
install(PROGRAMS scripts/install-virtual-mic.sh scripts/install-hotkeyd.sh
        DESTINATION ${KDE_INSTALL_DATADIR}/pipecast/scripts)
# pipecast-hotkeyd is not installed here but system-wide and as root —
# scripts/install-hotkeyd.sh takes care of that. Only its unit lives here,
# so the script has something to put in place.
install(FILES systemd/pipecast-hotkeyd.service
        DESTINATION ${KDE_INSTALL_DATADIR}/pipecast/systemd)

# A package is installed as root anyway and brings the service with it. The unit
# is the same one, only that the user is named when it is switched on:
#     systemctl enable --now pipecast-hotkeyd@1000
option(PIPECAST_KEY_SERVICE "Install the key service for the whole system, for packages" OFF)
if(PIPECAST_KEY_SERVICE)
    install(TARGETS pipecast-hotkeyd DESTINATION ${KDE_INSTALL_LIBEXECDIR}/pipecast)
    file(READ systemd/pipecast-hotkeyd.service unit)
    string(REPLACE "/usr/local/libexec/pipecast" "${KDE_INSTALL_FULL_LIBEXECDIR}/pipecast" unit "${unit}")
    string(REPLACE "@UID@" "%i" unit "${unit}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/pipecast-hotkeyd@.service" "${unit}")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/pipecast-hotkeyd@.service"
            DESTINATION ${KDE_INSTALL_SYSTEMDUNITDIR}/system)
endif()
install(PROGRAMS systemd/pipecast-virtualmic systemd/pipecast-micbridge
        DESTINATION ${KDE_INSTALL_DATADIR}/pipecast/systemd)
install(FILES systemd/pipecast-virtualmic.service systemd/pipecast-micbridge.service
        DESTINATION ${KDE_INSTALL_DATADIR}/pipecast/systemd)

feature_summary(WHAT ALL INCLUDE_QUIET_PACKAGES FATAL_ON_MISSING_REQUIRED_PACKAGES)
