#!/usr/bin/env bash
set -euo pipefail

if [[ $# -gt 2 ]]; then
    echo "Usage: bash build-macos.sh [arm64|x64] [debug|release]" >&2
    exit 2
fi
if [[ "$(uname -s)" != Darwin ]]; then
    echo "This script requires macOS." >&2
    exit 1
fi

case "${1:-$(uname -m)}" in
    arm64) preset=macos-arm64; architecture=arm64 ;;
    x86_64|x64) preset=macos-x64; architecture=x86_64 ;;
    *) echo "Usage: bash build-macos.sh [arm64|x64] [debug|release]" >&2; exit 2 ;;
esac

case "${2:-}" in
    "") ;;
    debug|release) preset="$preset-$2" ;;
    *) echo "Usage: bash build-macos.sh [arm64|x64] [debug|release]" >&2; exit 2 ;;
esac

if ! macos_sdk="$(xcrun --sdk macosx --show-sdk-path)" || [[ ! -d "$macos_sdk" ]]; then
    echo "The active Xcode tools must provide a macOS SDK. Check xcode-select or run xcode-select --install." >&2
    exit 1
fi
project_dir="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)"
# GUI-launched VS Code may inherit only the system paths.
export PATH="$PATH:/opt/homebrew/bin:/usr/local/bin"
for tool in cmake ninja; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "$tool is required. With Homebrew, run brew install cmake ninja." >&2
        exit 1
    fi
done
if [[ -z "${VCPKG_ROOT:-}" && -x "$HOME/.local/share/vcpkg/vcpkg" &&
      -f "$HOME/.local/share/vcpkg/scripts/buildsystems/vcpkg.cmake" ]]; then
    VCPKG_ROOT="$HOME/.local/share/vcpkg"
fi
VCPKG_ROOT="${VCPKG_ROOT:-$project_dir/.cache/vcpkg}"
if [[ ! -x "$VCPKG_ROOT/vcpkg" ||
      ! -f "$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" ]]; then
    echo "Set VCPKG_ROOT or prepare a vcpkg checkout at $project_dir/.cache/vcpkg." >&2
    exit 1
fi
# Resolve a relative VCPKG_ROOT before switching to the project directory.
VCPKG_ROOT="$(CDPATH= cd -- "$VCPKG_ROOT" && pwd -P)"
export VCPKG_ROOT

# The pinned Libevent still declares CMake 3.1 compatibility. CMake 4
# needs a policy floor when an older vcpkg checkout builds this dependency.
export CMAKE_POLICY_VERSION_MINIMUM="${CMAKE_POLICY_VERSION_MINIMUM:-3.5}"
export VCPKG_KEEP_ENV_VARS="${VCPKG_KEEP_ENV_VARS:+$VCPKG_KEEP_ENV_VARS;}CMAKE_POLICY_VERSION_MINIMUM"

cd -- "$project_dir"
build_dir="$project_dir/build/$preset"
output_dir="$project_dir/out/$preset"
toolchain="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cache_file="$build_dir/CMakeCache.txt"
cmake_files="$build_dir/CMakeFiles"
cached_toolchain=""
if [[ -f "$cache_file" ]]; then
    cached_toolchain="$(sed -n 's/^CMAKE_TOOLCHAIN_FILE:[^=]*=//p' "$cache_file")"
fi

# A failed configure can update the cache while CMakeSystem.cmake still points
# at the old checkout. Check both before CMake tries to include it again.
for system_file in "$cmake_files"/*/CMakeSystem.cmake; do
    [[ -f "$system_file" ]] || continue
    system_toolchain="$(sed -n 's|^include("\(.*/scripts/buildsystems/vcpkg\.cmake\)")$|\1|p' "$system_file")"
    if [[ -n "$system_toolchain" && "$system_toolchain" != "$toolchain" ]]; then
        cached_toolchain="$system_toolchain"
        break
    fi
done

if [[ -n "$cached_toolchain" && "$cached_toolchain" != "$toolchain" ]]; then
    backup_dir="$(mktemp -d "$build_dir/.cmake-stale.XXXXXX")"
    echo "vcpkg toolchain changed from $cached_toolchain to $toolchain." >&2
    echo "Moving previous CMake configuration to $backup_dir." >&2
    for entry in "$cache_file" "$cmake_files"; do
        if [[ -e "$entry" ]]; then
            mv -- "$entry" "$backup_dir/"
        fi
    done
fi

cmake --preset "$preset" -DCMAKE_TOOLCHAIN_FILE="$toolchain" -DCMAKE_OSX_SYSROOT="$macos_sdk"
cmake --build "$build_dir"
cmake --install "$build_dir" --prefix "$output_dir"

executable="$output_dir/mosaic"
if [[ ! -f "$executable" || ! -x "$executable" ||
      ! -s "$output_dir/chrome.zip" || ! -s "$output_dir/firefox.zip" ]]; then
    echo "Incomplete package in $output_dir. Expected mosaic, chrome.zip and firefox.zip." >&2
    exit 1
fi
installed_architecture="$(xcrun --sdk macosx lipo -archs "$executable")"
if [[ "$installed_architecture" != "$architecture" ]]; then
    echo "Expected $architecture in $executable, found $installed_architecture." >&2
    exit 1
fi
printf 'Built %s\n' "$executable"
