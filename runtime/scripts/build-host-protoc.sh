#!/usr/bin/env bash
# Builds protoc for the build machine from externals/protobuf (same version as the
# protobuf runtime linked into shadPS4), for cross builds that cannot run the
# target's own protoc. Prints the path of the protoc binary on the last line.
set -euo pipefail

project_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
out_dir="${HOST_PROTOC_BUILD_DIR:-$project_root/runtime/build/host-protoc}"
protoc="$out_dir/protoc"

if [[ ! -x "$protoc" ]]; then
  compilers=()
  if command -v clang >/dev/null && command -v clang++ >/dev/null; then
    compilers=(-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++)
  fi
  cmake -S "$project_root/externals/protobuf" -B "$out_dir" -G Ninja "${compilers[@]}" \
    -DCMAKE_BUILD_TYPE=Release \
    -Dprotobuf_BUILD_TESTS=OFF \
    -Dprotobuf_BUILD_CONFORMANCE=OFF \
    -Dprotobuf_BUILD_EXAMPLES=OFF \
    -Dprotobuf_BUILD_LIBUPB=OFF \
    -Dprotobuf_INSTALL=OFF \
    -Dprotobuf_WITH_ZLIB=OFF \
    -Dprotobuf_BUILD_SHARED_LIBS=OFF \
    -Dprotobuf_ABSL_PROVIDER=module \
    -DABSL_ROOT_DIR="$project_root/externals/abseil-cpp" \
    -DABSL_PROPAGATE_CXX_STD=ON \
    -DCMAKE_CXX_STANDARD=17 >&2
  cmake --build "$out_dir" --target protoc >&2
fi

test -x "$protoc"
echo "$protoc"
