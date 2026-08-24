#!/usr/bin/env bash
# A fallback build without cmake, in case cmake is not installed.
# The usual road is still cmake (see the README); this script is here so
# that nothing has to be installed for the sake of a single build.
#
#   ./scripts/build-without-cmake.sh [build-directory]

set -euo pipefail

ROOT="$(dirname "$(readlink -f "$0")")/.."
BUILD="${1:-$ROOT/build-manual}"
MOC="${MOC:-/usr/lib/qt6/moc}"

mkdir -p "$BUILD/moc"

CXXFLAGS=(
    -std=c++20 -O2 -g -fPIC
    -I"$ROOT/src" -I"$BUILD/moc"
    $(pkg-config --cflags Qt6Widgets Qt6DBus)
    -I/usr/include/KF6
    -I/usr/include/KF6/KConfig
    -I/usr/include/KF6/KConfigCore
    -I/usr/include/KF6/KConfigGui
    -I/usr/include/KF6/KCoreAddons
    -I/usr/include/KF6/KI18n
    $(pkg-config --cflags libpipewire-0.3 libavformat libavcodec libavutil libswresample)
)

LDFLAGS=(
    $(pkg-config --libs Qt6Widgets Qt6DBus)
    -lKF6ConfigCore -lKF6ConfigGui -lKF6CoreAddons -lKF6I18n
    $(pkg-config --libs libpipewire-0.3 libavformat libavcodec libavutil libswresample)
    -lpthread
)

# Headers with Q_OBJECT — they need moc.
MOC_HEADERS=(
    src/core/Settings.h
    src/core/SoundLibrary.h
    src/audio/VirtualMic.h
    src/audio/BroadcastRouter.h
    src/audio/Speech.h
    src/input/GlobalShortcuts.h
    src/ui/BroadcastPage.h
    src/ui/CategoryBar.h
    src/ui/MainWindow.h
    src/ui/SoundGrid.h
    src/ui/SoundTile.h
    src/ui/SourceCard.h
    src/ui/SettingsDialog.h
    src/ui/VolumePanel.h
    src/ui/WaveformWidget.h
)

SOURCES=(
    src/main.cpp
    src/audio/Decoder.cpp
    src/audio/DecodeManager.cpp
    src/audio/AudioEngine.cpp
    src/audio/VirtualMic.cpp
    src/audio/BroadcastRouter.cpp
    src/audio/Speech.cpp
    src/core/Settings.cpp
    src/core/Sound.cpp
    src/core/SoundLibrary.cpp
    src/input/GlobalShortcuts.cpp
    src/ui/BroadcastPage.cpp
    src/ui/CategoryBar.cpp
    src/ui/SoundGrid.cpp
    src/ui/SoundTile.cpp
    src/ui/SourceCard.cpp
    src/ui/MainWindow.cpp
    src/ui/SettingsDialog.cpp
    src/ui/VolumePanel.cpp
    src/ui/WaveformWidget.cpp
)

echo "==> moc"
MOC_SOURCES=()
for header in "${MOC_HEADERS[@]}"; do
    name="$(basename "$header" .h)"
    "$MOC" -I"$ROOT/src" "$ROOT/$header" -o "$BUILD/moc/moc_$name.cpp"
    MOC_SOURCES+=("$BUILD/moc/moc_$name.cpp")
done

echo "==> compiling"
OBJECTS=()
for source in "${SOURCES[@]}"; do
    object="$BUILD/$(echo "$source" | tr '/' '_').o"
    g++ "${CXXFLAGS[@]}" -c "$ROOT/$source" -o "$object"
    OBJECTS+=("$object")
done
for source in "${MOC_SOURCES[@]}"; do
    object="${source%.cpp}.o"
    g++ "${CXXFLAGS[@]}" -c "$source" -o "$object"
    OBJECTS+=("$object")
done

echo "==> linking"
g++ "${OBJECTS[@]}" "${LDFLAGS[@]}" -o "$BUILD/pipecast"

echo "==> done: $BUILD/pipecast"
