#!/bin/bash
# Runs the engine tests, then builds the VST3, AU and standalone app and installs the plugins.
set -e
cd "$(dirname "$0")"
c++ -O2 -std=c++17 -I core tests/core_tests.cpp -o /tmp/amen_core_tests
/tmp/amen_core_tests
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build build --config Release --parallel
echo
echo "Built. Plugins are in build/Amen_artefacts/Release and have been copied to your plugin folders."
