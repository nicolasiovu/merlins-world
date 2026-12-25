#!/bin/bash

set -e
cd "$(dirname "$0")"

cmake -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
