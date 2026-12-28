#!/bin/bash
set -eu
cd "$(dirname "$0")"
mkdir -p build
g++ -std=c++17 -O3 -Wall -Wextra encode.cpp -o build/encode
build/encode
