#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
test_build=$(mktemp -d "${TMPDIR:-/tmp}/mideauart-ac.XXXXXX")
trap 'rm -rf "$test_build"' EXIT
flags=(-std=c++17 -Wall -Wextra -Wno-unused-parameter)
if [[ "${SANITIZE:-0}" == 1 ]]; then
  flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer -g)
fi
for test in follow_me telemetry; do
  "${CXX:-c++}" "${flags[@]}" -Itest/parser/stubs -Iinclude \
    "test/ac/${test}_test.cpp" src/Helpers/*.cpp src/Frame/*.cpp \
    src/Appliance/ApplianceBase.cpp src/Appliance/AirConditioner/*.cpp -o "$test_build/$test-test"
  "$test_build/$test-test"
done
