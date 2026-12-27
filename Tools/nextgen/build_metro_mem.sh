#!/bin/bash
# Builds metro_mem.exe with the same clang-cl/xwin setup as Tools/build_linux.sh.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; OUT="${1:-$HERE/../../Builds/nextgen-tools}"; SDK="${XWIN_SDK:-$HOME/.local/share/xwin-sdk/sdk}"
mkdir -p "$OUT"
clang-cl --target=x86_64-pc-windows-msvc /nologo /c /O2 /MT /W3 -D_CRT_SECURE_NO_WARNINGS \
  /imsvc "$SDK/crt/include" /imsvc "$SDK/sdk/include/ucrt" /imsvc "$SDK/sdk/include/um" /imsvc "$SDK/sdk/include/shared" \
  /Fo"$OUT/metro_mem.obj" -- "$HERE/metro_mem.c"
lld-link /nologo /machine:x64 /subsystem:console /out:"$OUT/metro_mem.exe" \
  /libpath:"$SDK/crt/lib/x86_64" /libpath:"$SDK/sdk/lib/ucrt/x86_64" /libpath:"$SDK/sdk/lib/um/x86_64" \
  "$OUT/metro_mem.obj" kernel32.lib psapi.lib
ls -la "$OUT/metro_mem.exe"
