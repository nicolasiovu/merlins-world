#!/bin/bash
# Build llama.cpp (llama-server) with CUDA inside WSL2.
#
# Requires the Linux CUDA toolkit installed inside WSL (not the Windows one).
# The GPU driver comes from Windows via /usr/lib/wsl/lib; the toolkit does not.
# Override the toolkit location with CUDA_HOME if it is not /usr/local/cuda.
# Set NO_CUDA=1 to build CPU-only.
set -euo pipefail
cd "$(dirname "$0")"

# llama.cpp is a git submodule at the repo root (third_party/llama.cpp).
SRC="../third_party/llama.cpp"
if [ ! -f "$SRC/CMakeLists.txt" ]; then
    echo "error: llama.cpp source not found at $SRC" >&2
    echo "       Run: git submodule update --init" >&2
    exit 1
fi

# A cache from a previous configure that points at a Windows nvcc (/mnt/...)
# or at another source directory will keep failing. Make that explicit.
if [ -f build/CMakeCache.txt ] && grep -q '^CUDAToolkit_NVCC_EXECUTABLE:FILEPATH=/mnt/' build/CMakeCache.txt; then
    echo "error: build/ was configured with a Windows CUDA toolkit (/mnt/...)." >&2
    echo "       Remove it once and rerun: rm -rf build" >&2
    exit 1
fi
if [ -f build/CMakeCache.txt ] && ! grep -q "^CMAKE_HOME_DIRECTORY:INTERNAL=$(cd "$SRC" && pwd)\$" build/CMakeCache.txt; then
    echo "error: build/ was configured from a different llama.cpp source directory." >&2
    echo "       Remove it once and rerun: rm -rf build" >&2
    exit 1
fi

CUDA_HOME="${CUDA_HOME:-/usr/local/cuda}"
CMAKE_ARGS=(-G Ninja -DCMAKE_BUILD_TYPE=Release)

if [ "${NO_CUDA:-0}" = "1" ]; then
    CMAKE_ARGS+=(-DGGML_CUDA=OFF)
else
    if [ ! -x "$CUDA_HOME/bin/nvcc" ]; then
        echo "error: nvcc not found at $CUDA_HOME/bin/nvcc" >&2
        echo "Install the WSL toolkit (see llama/README or the setup notes), or run NO_CUDA=1 ./compile.sh" >&2
        exit 1
    fi
    export PATH="$CUDA_HOME/bin:$PATH"
    export CUDACXX="$CUDA_HOME/bin/nvcc"
    # GTX 1660 is Turing (sm_75). Building only this arch is much faster.
    CMAKE_ARGS+=(-DGGML_CUDA=ON -DCMAKE_CUDA_ARCHITECTURES=75)
fi

cmake -S "$SRC" -B build "${CMAKE_ARGS[@]}"
cmake --build build -j "$(nproc)"
