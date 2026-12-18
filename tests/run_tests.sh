#!/usr/bin/env bash
# Runs every test. Needs lua5.1 (or luajit) and a C++ compiler for tests/test_auto.cpp.
set -uo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"; cd "$here"
rc=0
lua_bin="${LUA:-lua5.1}"
"$lua_bin" tests/test_client.lua || rc=1
out="$(mktemp -d)"
${CXX:-$(command -v g++ || command -v c++ || echo gcc)} -x c++ -std=c++20 -Wall -Wextra -Isrc tests/test_auto.cpp -o "$out/test_auto" && "$out/test_auto" || rc=1
rm -rf "$out"
exit $rc
