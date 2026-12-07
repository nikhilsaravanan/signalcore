#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/signalcore_demo --frames 8 > build/clean.bin 2> build/clean.json
PYTHONPATH=host python3 -m signalcore build/clean.bin > build/clean.jsonl
./build/signalcore_demo --frames 12 --faults > build/faults.bin 2> build/faults.json
PYTHONPATH=host python3 -m signalcore build/faults.bin > build/faults.jsonl
cat build/clean.json build/faults.json
