#!/usr/bin/env bash
# Builds the version it came with and puts it in the place of the installed one.
#
# This is not for typing. The program starts it when "Update" is pressed, out of
# the source of the new version that it has just fetched. So everything below
# belongs to the NEW version and may be changed at will. How it is started and
# the words it answers with may not: it is an OLD version that speaks to it, and
# nobody knows how old.
#
#   update.sh --own <folder>     put there by scripts/install.sh, as in ~/.local
#   update.sh --package          put there by pacman, and pacman is to replace it
#             --version 1.2.3    which one this is
#             --archive <file>   its source as it was fetched
#
# A line that begins with "::" and a word right after it is for the program, every
# other one for its log:
#
#   ::prepare            something is going on that has no measure
#   ::build 42           so much of it is built, in hundredths
#   ::password cmake     the system asks for the password; what for, if it is not
#                        for the program itself
#   ::install            it is being put in its place
#   ::missing cmake      without these it cannot be built
#   ::refused            the password has not been given
set -uo pipefail

ROOT="$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd)"
how="" prefix="" version="" archive=""
while (( $# )); do
    case "$1" in
        --own)     how=own; prefix="$2"; shift 2 ;;
        --package) how=package; shift ;;
        --version) version="$2"; shift 2 ;;
        --archive) archive="$2"; shift 2 ;;
        *)         shift ;; # from a version that knows more than this one
    esac
done

say() { printf '::%s\n' "$*"; }

# As many at a time as there is memory for. One compiler takes up to a gigabyte,
# and a computer that runs out of it takes the game down together with the build.
jobs="$(nproc)"
room="$(awk '/^MemAvailable/ { print int($2 / 1000000) }' /proc/meminfo 2>/dev/null || true)"
(( ${room:-1} < 1 )) && room=1
(( jobs > room )) && jobs="$room"

# Passes the build on to the log and tells how far it is: ninja counts "[12/90]",
# make "[ 13%]". What cmake has not found is gathered on the way.
follow() {
    local line listed="" names=()
    while IFS= read -r line; do
        printf '%s\n' "$line"
        if [[ "$line" =~ ^\[([0-9]+)/([0-9]+)\] ]]; then
            say "build $(( BASH_REMATCH[1] * 100 / BASH_REMATCH[2] ))"
        elif [[ "$line" =~ ^\[\ *([0-9]+)%\] ]]; then
            say "build ${BASH_REMATCH[1]}"
        elif [[ "$line" == *"==>"*"Installing into"* ]]; then
            say install
        elif [[ "$line" =~ package\ configuration\ file\ provided\ by\ \"([A-Za-z0-9_.+-]+)\" ]]; then
            names+=("${BASH_REMATCH[1]}")
        elif [[ "$line" == *"required packages were not found"* ]]; then
            listed=1
        elif [[ "$listed" && "$line" =~ ^\ +-\ ([A-Za-z0-9_.+-]+)$ ]]; then
            names+=("${BASH_REMATCH[1]}")
        elif [[ "$line" == *"No CMAKE_CXX_COMPILER could be found"* ]]; then
            names+=("g++")
        elif [[ "$line" == *"unable to find a build program"* ]]; then
            names+=("make")
        fi
    done
    (( ${#names[@]} )) && say "missing ${names[*]}"
    return 0
}

own() {
    if ! command -v cmake >/dev/null; then
        say "missing cmake"
        return 1
    fi
    PREFIX="$prefix" JOBS="$jobs" "$ROOT/scripts/install.sh" 2>&1 | follow
    return "${PIPESTATUS[0]}"
}

# As root. The window that asks for the password is the desktop's own, and what
# it answers with is told apart from what the command does. $1: the word to say
# as soon as the command itself has something to say.
as_root() {
    local word="$1" code
    shift
    pkexec "$@" 2>&1 | {
        if IFS= read -r line; then
            [[ "$line" == *"Error executing command as another user"* ]] || say "$word"
            printf '%s\n' "$line"
        fi
        cat
    }
    code="${PIPESTATUS[0]}"
    # 126: the window was closed. 127: not allowed, or there is no such window.
    if [[ "$code" == 126 || "$code" == 127 ]]; then
        say refused
    fi
    return "$code"
}

package() {
    local need=() file
    cd "$ROOT/packaging/aur/pipecast" || return 1
    # The recipe is that of a release. Its number is this one, whatever has been
    # forgotten in it, and the source is already here, under the name it looks for.
    sed -i "s/^pkgver=.*/pkgver=$version/; s/^pkgrel=.*/pkgrel=1/" PKGBUILD
    cp -- "$archive" "pipecast-$version.tar.gz" || return 1
    export PKGDEST="$PWD" SRCDEST="$PWD" BUILDDIR="$PWD/work" CMAKE_BUILD_PARALLEL_LEVEL="$jobs"

    # What a build needs is often tidied away after the last one.
    mapfile -t need < <(. ./PKGBUILD && pacman -T "${depends[@]}" "${makedepends[@]}")
    if (( ${#need[@]} )); then
        say "password ${need[*]}"
        as_root prepare pacman -S --needed --noconfirm --asdeps "${need[@]}" || return 1
    fi

    file="$(makepkg --packagelist | grep -v -- '-debug-' | head -n 1)"
    if [[ ! -f "$file" ]]; then
        # Not checked against the sums in the recipe: the archive comes from the
        # very place they would be compared with, and those are of another one.
        makepkg --force --skipinteg --nocheck --noconfirm 2>&1 | follow
        [[ "${PIPESTATUS[0]}" == 0 && -f "$file" ]] || return 1
    fi
    say password
    # --ask 4: yes, it may replace the package it is in conflict with. That is
    # pipecast-git, the same program out of the latest source.
    as_root install pacman -U --noconfirm --ask 4 "$file"
}

say prepare
case "$how" in
    own)     own ;;
    package) package ;;
    *)       echo "scripts/update.sh is started by Pipecast itself; for typing there is scripts/install.sh"; exit 2 ;;
esac
