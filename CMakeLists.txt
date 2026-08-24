cmake_minimum_required(VERSION 3.24)

project(pipecast
    VERSION 0.1.0
    DESCRIPTION "Soundboard and system audio relay for PipeWire"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

# KF6Config тянет за собой Qt6Qml, а тот определяет безверсионные
# функции только если знает мажорную версию Qt. В нашей раскладке она
# к этому моменту ещё не выставлена, и конфигурирование падало с
# «qt_generate_foreign_qml_types() is only available in Qt 6».
set(QT_DEFAULT_MAJOR_VERSION 6)

find_package(ECM REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(FeatureSummary)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets Network LinguistTools)
find_package(KF6 REQUIRED COMPONENTS
    Config
    ConfigWidgets
    CoreAddons
    I18n
    WidgetsAddons
    IconThemes
    Notifications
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

add_executable(pipecast
    src/main.cpp

    src/audio/Decoder.cpp
    src/audio/DecodeManager.cpp
    src/audio/AudioEngine.cpp
    src/audio/VirtualMic.cpp
    src/audio/BroadcastMixer.cpp
    src/audio/BroadcastRouter.cpp
    src/audio/PipeWireGraph.cpp
    src/audio/Speech.cpp

    src/core/Settings.cpp
    src/core/Sound.cpp
    src/core/SoundLibrary.cpp

    src/net/SoundCatalog.cpp

    src/input/HotkeyClient.cpp
    src/input/KeyNames.cpp

    src/ui/BroadcastPage.cpp
    src/ui/CatalogWindow.cpp
    src/ui/CategoryBar.cpp
    src/ui/Theme.cpp
    src/ui/SoundGrid.cpp
    src/ui/SoundTile.cpp
    src/ui/SourceCard.cpp
    src/ui/MainWindow.cpp
    src/ui/SettingsDialog.cpp
    src/ui/ShortcutsPage.cpp
    src/ui/WaveformWidget.cpp
    src/ui/VolumePanel.cpp
)

# Служба сквозных клавиш. Отдельный бинарник, и намеренно без Qt: она
# работает от root и читает /dev/input, поэтому в ней не должно быть
# ничего, кроме libc и трёхсот строк, которые можно прочитать целиком.
add_executable(pipecast-hotkeyd src/hotkeyd/main.cpp)

target_include_directories(pipecast PRIVATE src)

target_link_libraries(pipecast PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    Qt6::Widgets
    KF6::ConfigCore
    KF6::ConfigGui
    KF6::ConfigWidgets
    KF6::CoreAddons
    KF6::I18n
    KF6::WidgetsAddons
    KF6::IconThemes
    KF6::Notifications
    PkgConfig::PIPEWIRE
    PkgConfig::FFMPEG
)

# Перевод интерфейса.
#
# Язык оригинала — английский: строки написаны по-английски прямо в
# коде, а русский лежит переводом в translations/pipecast_ru.ts.
# Так проект читается снаружи и так же устроены все Qt-программы.
#
# Готовые .qm встраиваются в сам бинарник (ресурс :/i18n/), поэтому
# перевод не может отстать от программы или потеряться при установке.
#
# Собрано вручную, а не готовым qt_add_translations. Та функция ломается
# о пробел в пути к проекту: путь «/data/Code Projects/Pipecast» она
# режет по пробелу и ищет несуществующую цель «Projects/Pipecast/build».
# Здесь пути передаются в кавычках и VERBATIM, поэтому пробел безвреден.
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

# Пересобрать .ts по строкам из кода: cmake --build build --target update_translations
# Отдельной целью, а не при каждой сборке: lupdate переписывает файл
# переводчика, и делать это молча за спиной нельзя.
add_custom_target(update_translations
    COMMAND Qt6::lupdate -no-obsolete -locations relative
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
            -ts ${PIPECAST_TS_FILES}
    COMMENT "lupdate: собираю строки из src/ в translations/"
    VERBATIM
)

install(TARGETS pipecast ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
install(FILES data/io.github.pipecast.desktop
        DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES data/io.github.pipecast.metainfo.xml
        DESTINATION ${KDE_INSTALL_METAINFODIR})
# Скрипт установки виртуального микрофона и его systemd-юниты.
# Раскладка scripts/ + systemd/ должна сохраниться: скрипт ищет юниты
# в соседней папке относительно себя.
install(PROGRAMS scripts/install-virtual-mic.sh scripts/install-hotkeyd.sh
        DESTINATION ${KDE_INSTALL_DATADIR}/pipecast/scripts)
# pipecast-hotkeyd ставится не сюда, а системно и от root — этим занят
# scripts/install-hotkeyd.sh. Здесь только его юнит, чтобы скрипту было
# что подставлять.
install(FILES systemd/pipecast-hotkeyd.service
        DESTINATION ${KDE_INSTALL_DATADIR}/pipecast/systemd)
install(PROGRAMS systemd/pipecast-virtualmic systemd/pipecast-micbridge
        DESTINATION ${KDE_INSTALL_DATADIR}/pipecast/systemd)
install(FILES systemd/pipecast-virtualmic.service systemd/pipecast-micbridge.service
        DESTINATION ${KDE_INSTALL_DATADIR}/pipecast/systemd)

feature_summary(WHAT ALL INCLUDE_QUIET_PACKAGES FATAL_ON_MISSING_REQUIRED_PACKAGES)
