#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Builds the unsigned iOS .ipa on a macOS machine with Xcode, ninja and the xcodeproj gem.
# Used by .github/workflows/ios.yml and codemagic.yaml.
#   bash runtime/scripts/build-ios-ipa-ci.sh [output-dir]
set -euo pipefail

project_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
cd "$project_root"

out_dir="${1:-$project_root/dist}"
build_dir="${BUILD_DIR:-runtime/build/shadps4-ios}"
fex_build_dir="${FEX_BUILD_DIR:-$build_dir/fexcore-ios-libs}"
ios_target="${IOS_TARGET:-18.0}"

launcher=()
if command -v ccache >/dev/null; then
  launcher=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
fi

if [[ "${SKIP_SUBMODULES:-0}" != 1 ]]; then
  # mesa-kosmickrisp and winlator-app are huge and unused by the iOS target.
  git submodule status | awk '{print $2}' \
    | grep -v -E '^externals/(mesa-kosmickrisp|winlator-app)$' \
    | xargs git submodule update --init --recursive --depth 1 --jobs 8
fi

echo "== FEXCore (arm64-apple-ios)"
cmake -S runtime/sources/fexcore-darwin -B "$fex_build_dir" -G Ninja \
  -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_SYSTEM_PROCESSOR=arm64 \
  -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET="$ios_target" \
  -DCMAKE_BUILD_TYPE=Release \
  "${launcher[@]}" \
  -DTUNE_CPU=none \
  -DBUILD_FEXCORE_ONLY=ON \
  -DBUILD_FEXCORE_SMOKE=OFF \
  -DFEXCORE_PROJECT_SOURCE_DIR="$project_root/src" \
  -DBUILD_TESTING=OFF \
  -DBUILD_FEX_LINUX_TESTS=OFF \
  -DBUILD_THUNKS=OFF \
  -DBUILD_FEXCONFIG=OFF \
  -DENABLE_CCACHE=OFF \
  -DENABLE_GDB_SYMBOLS=OFF \
  -DENABLE_LTO=OFF \
  -DENABLE_JEMALLOC_GLIBC_ALLOC=OFF \
  -DENABLE_OFFLINE_TELEMETRY=OFF \
  -DENABLE_VIXL_DISASSEMBLER=OFF \
  -DENABLE_VIXL_SIMULATOR=OFF \
  -DENABLE_ZYDIS=OFF \
  -DENABLE_FEXCORE_PROFILER=OFF
# With BUILD_FEXCORE_ONLY and no smoke executable, FEXCore and its tools libraries are
# EXCLUDE_FROM_ALL, so name the static libraries shadPS4 links (see FEXCORE_GUEST_CPU_LIBRARIES).
fex_libs=(
  FEXCore/Source/libFEXCore.a
  Source/Common/libCommon.a
  Source/Tools/CommonTools/libCommonTools.a
  FEXCore/Source/libJemallocLibs.a
  Source/Common/cpp-optparse/libcpp-optparse.a
  External/tiny-json/libtiny-json.a
  FEXCore/Source/libFEXCore_Base.a
  External/fmt/libfmt.a
  External/xxhash/cmake_unofficial/libxxhash.a
  External/cephes/libcephes_128bit.a
  External/SoftFloat-3e/libsoftfloat_3e.a
  External/rpmalloc/librpmalloc.a
)
cmake --build "$fex_build_dir" --parallel -- "${fex_libs[@]}"

echo "== host protoc"
host_protoc=$(bash runtime/scripts/build-host-protoc.sh | tail -n 1)

echo "== host font embed"
host_font_embed="$project_root/runtime/build/host-tools/Dear_ImGui_FontEmbed"
mkdir -p "$(dirname "$host_font_embed")"
xcrun --sdk macosx clang++ -std=c++17 -O2 \
  externals/dear_imgui/misc/fonts/binary_to_compressed_c.cpp -o "$host_font_embed"
test -x "$host_font_embed"

echo "== shadps4_ios"
cmake -S . -B "$build_dir" -G Ninja \
  -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_SYSTEM_PROCESSOR=arm64 \
  -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET="$ios_target" \
  -DCMAKE_BUILD_TYPE=Release \
  "${launcher[@]}" \
  -DENABLE_SHADPS4_IOS_LIB=ON \
  -DENABLE_FEX_GUEST_CPU=ON \
  -DFEXCORE_GUEST_CPU_SOURCE_DIR="$project_root/runtime/sources/fexcore-darwin" \
  -DFEXCORE_GUEST_CPU_BUILD_DIR="$project_root/$fex_build_dir" \
  -DSHADNET_PROTOC_EXECUTABLE="$host_protoc" \
  -DIMGUI_FONT_EMBED_EXECUTABLE="$host_font_embed" \
  -DALLOWS_ONESHOT_TIMERS_WITH_TIMEOUT_ZERO_EXITCODE=0 \
  -DENABLE_DISCORD_RPC=OFF \
  -DENABLE_UPDATER=OFF \
  -DENABLE_TESTS=OFF
set +e
cmake --build "$build_dir" --target shadps4_ios --parallel -- -k 0 2>&1 | tee build-ios.log
status=${PIPESTATUS[0]}
set -e
if [[ $status -ne 0 ]]; then
  grep -E "error:|FAILED:" build-ios.log | sort -u | head -100 >&2 || true
  exit "$status"
fi

echo "== Xcode project and IPA"
ruby generate_project.rb
mkdir -p "$out_dir"
bash runtime/scripts/build-ipa.sh "$out_dir"
mv "$out_dir/AetherPS4-iOS.ipa" "$out_dir/JStarsRe-iOS-unsigned.ipa"
ls -la "$out_dir"
