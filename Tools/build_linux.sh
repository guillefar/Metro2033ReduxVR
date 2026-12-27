#!/bin/bash
# Cross-compile the Release|x64 d3d11.dll on Linux with clang-cl and lld-link.
# Needs an xwin "splat" of the MSVC CRT and Windows SDK (XWIN_SDK) and the
# embedded reload assets in Builds/manual-reload-assets. Mirrors DirectX11.vcxproj.
set -euo pipefail
REPO="$(cd "$(dirname "$0")/.." && pwd)"
SDK="${XWIN_SDK:-$HOME/.local/share/xwin-sdk/sdk}"
SRC="$REPO/ThirdParty/3Dmigoto"
OUT="${1:-$REPO/Builds/linux}"
JOBS="${JOBS:-12}"
mkdir -p "$OUT/obj"

# Windows sources and SDK headers mix file-name casing. Give clang a
# case-insensitive view instead of renaming anything, and patch one UCRT macro
# that redeclares an inline function at block scope (MSVC extension).
python3 - "$SDK" "$SRC" "$REPO/ThirdParty/openvr/headers" "$OUT" <<'PY'
import json, os, re, sys
sdk, src, openvr, out = sys.argv[1:5]
crt = f"{sdk}/sdk/include/ucrt/corecrt.h"
text = open(crt, encoding="utf-8", errors="surrogateescape").read()
text = re.sub(r"^( {8,})_DeclSpec (_ReturnType _CC _V\w*FuncName)", r"\1\2", text, flags=re.M)
patched = f"{out}/corecrt.h"
if not os.path.exists(patched) or open(patched, encoding="utf-8", errors="surrogateescape").read() != text:
    open(patched, "w", encoding="utf-8", errors="surrogateescape").write(text)
roots = []
seen = set()
for root in [f"{sdk}/crt/include"] + [f"{sdk}/sdk/include/{d}" for d in ("ucrt", "um", "shared", "winrt")] + [src, openvr]:
    for base, dirs, files in os.walk(root):
        names = {}
        for f in files:
            if f.lower().endswith((".h", ".hpp", ".inl", ".c", ".cpp", ".ipp")) or "." not in f:
                names.setdefault(f.lower(), f)
        if names:
            roots.append({"type": "directory", "name": base, "contents": [
                {"type": "file", "name": f, "external-contents":
                    patched if f"{base}/{f}" == crt else f"{base}/{f}"} for f in names.values()]})
data = json.dumps({"version": 0, "case-sensitive": "false", "use-external-names": "false", "roots": roots})
path = f"{out}/vfs.yaml"
if not os.path.exists(path) or open(path).read() != data:
    open(path, "w").write(data)
PY

FLAGS=(--target=x86_64-pc-windows-msvc -fms-compatibility-version=19.44 -msse4.2 -mcrc32
  /nologo /c /O2 /Ot /Oi /Gy /GS- /MT /EHa /std:c++14 -ferror-limit=200 /W0 /Z7 /Zc:dllexportInlines-
  -Wno-everything -Wno-error -fms-extensions
  /imsvc "$SDK/crt/include" /imsvc "$SDK/sdk/include/ucrt" /imsvc "$SDK/sdk/include/um"
  /imsvc "$SDK/sdk/include/shared" /imsvc "$SDK/sdk/include/winrt")
FLAGS+=(-Xclang -ivfsoverlay -Xclang "$OUT/vfs.yaml")
INC=(/I"$SRC" /I"$SRC/BinaryDecompiler" /I"$SRC/BinaryDecompiler/include" /I"$SRC/crc32c-hw-1.0.5/include" /I"$SRC/HLSLDecompiler" /I"$SRC/ThirdPartyLibs/Nektra-lib"
  /I"$SRC/ThirdPartyLibs/nvapi-lib/nvapi-main"
  /I"$SRC/ThirdPartyLibs/pcre2-lib/pcre2_x64-windows-static/include"
  /I"$SRC/ThirdPartyLibs/DirectXTK-lib/include" /I"$SRC/D3D_Shaders"
  /I"$REPO/ThirdParty/openvr/headers")
DEF=(/DUNICODE /D_UNICODE /DQUEUE_USE_CONFORMANT_NEW /DCRC32C_STATIC=1 /DPCRE2_STATIC
  /DPCRE2_CODE_UNIT_WIDTH=8 /D_CRT_SECURE_CPP_OVERLOAD_STANDARD_NAMES=1
  /D_CRT_SECURE_CPP_OVERLOAD_STANDARD_NAMES_COUNT=1 /D_WINDOWS /D_USRDLL /DMIGOTO_DX=11
  /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=_WIN32_WINNT_WINBLUE /DNDEBUG)
for f in VISUAL_EQUIPMENT IK_ARMS GAS_MASK_VISUAL ARTICULATED_HANDS CONTROLLER_GRIP_POSES \
  CONTROLLER_GRIP_HANDS WEAPON_HOLSTER SHARED_BODY_GRAB PHYSICAL_THROWABLES MANUAL_RELOAD EMBEDDED_RELOAD; do
  DEF+=("/DMETRO_$f=1")
done

mapfile -t UNITS < <(tr -d '\r' < "$SRC/DirectX11/DirectX11.vcxproj" \
  | sed -n 's/.*ClCompile Include="\([^"]*\)".*/\1/p' | tr '\\' '/')
{
  for u in "${UNITS[@]}"; do echo "DirectX11/$u"; done
  for u in decode decodeDX9 reflect; do echo "BinaryDecompiler/$u.cpp"; done
} > "$OUT/units.txt"

compile() {
  local unit="$1" name obj
  name="$(echo "$unit" | tr '/.' '__')"; obj="$OUT/obj/$name.obj"
  if [ -f "$obj" ] && [ -f "$obj.d" ] && [ -z "$(find $(sed 's/\\$//;s/^[^ ]*: //' "$obj.d") -newer "$obj" 2>/dev/null | head -1)" ]; then return 0; fi
  local d=("${DEF[@]}") i=("${INC[@]}")
  local extra=()
  # clang 23 crashes on this unit with /EHa. Its one __try block guards calls only.
  case "$unit" in */HookedDXGI.cpp) extra=(/EHsc) ;; esac
  case "$unit" in BinaryDecompiler/*) d=(/DNDEBUG /DUNICODE /D_UNICODE); i=(/I"$SRC" /I"$SRC/BinaryDecompiler" /I"$SRC/BinaryDecompiler/include") ;; esac
  ( cd "$SRC/$(dirname "$unit" | cut -d/ -f1)" && f="$(find "$SRC/$(dirname "$unit")" -maxdepth 1 -iname "$(basename "$unit")" | head -1)"; clang-cl "${FLAGS[@]}" "${extra[@]}" "${d[@]}" "${i[@]}" \
      -Xclang -dependency-file -Xclang "$obj.d" -Xclang -MT -Xclang x /Fo"$obj" -- "$f" ) \
    > "$OUT/obj/$name.log" 2>&1 && echo "ok   $unit" || { echo "FAIL $unit"; rm -f "$obj"; return 1; }
}
export -f compile 2>/dev/null || true
fail=0; running=0
while read -r u; do
  compile "$u" & running=$((running+1))
  if [ "$running" -ge "$JOBS" ]; then wait -n || fail=1; running=$((running-1)); fi
done < "$OUT/units.txt"
while [ "$running" -gt 0 ]; do wait -n || fail=1; running=$((running-1)); done
[ "$fail" = 0 ] || { echo "compile errors: see $OUT/obj/*.log"; exit 1; }

python3 "$REPO/Tools/prepare_embedded_reload_assets.py" "$REPO/Packaging/manual-reload-assets.sha256" \
  "$REPO/Builds/manual-reload-assets" "$OUT/ManualReloadAssets.utf16.rc"
iconv -f UTF-16 -t UTF-8 "$OUT/ManualReloadAssets.utf16.rc" > "$OUT/ManualReloadAssets.rc"
( cd "$SRC/DirectX11" && tr -d '\r' < DirectX11.rc | sed 's:\\\\:/:g;s:\\:/:g' > "$OUT/DirectX11.rc" )
RC=(/nologo /I "$SRC/DirectX11" /I "$SRC" /I "$SDK/sdk/include/um" /I "$SDK/sdk/include/shared"
  /I "$SDK/sdk/include/ucrt" /I "$SDK/crt/include")
( cd "$SRC/DirectX11" && llvm-rc "${RC[@]}" /FO "$OUT/DirectX11.res" "$OUT/DirectX11.rc" )
llvm-rc "${RC[@]}" /FO "$OUT/ManualReloadAssets.res" "$OUT/ManualReloadAssets.rc"

L="$SRC/ThirdPartyLibs"
( cd "$SRC/DirectX11" && lld-link /nologo /dll /machine:x64 /subsystem:windows /opt:ref /opt:icf /debug \
  /pdb:"$OUT/d3d11.pdb" /def:d3d11Wrapper.def /include:CreateDXGIFactory /out:"$OUT/d3d11.dll" \
  /libpath:"$SDK/crt/lib/x86_64" /libpath:"$SDK/sdk/lib/ucrt/x86_64" /libpath:"$SDK/sdk/lib/um/x86_64" \
  "$OUT"/obj/*.obj "$OUT/DirectX11.res" "$OUT/ManualReloadAssets.res" \
  "$L/Nektra-lib/NktHookLib64.lib" "$L/nvapi-lib/nvapi-main/amd64/nvapi64.lib" \
  "$L/pcre2-lib/pcre2_x64-windows-static/lib/pcre2-8.lib" "$L/DirectXTK-lib/lib/x64/Release/DirectXTK.lib" \
  "$REPO/ThirdParty/openvr/lib/win64/openvr_api.lib" XINPUT9_1_0.lib d3dcompiler.lib dxgi.lib shlwapi.lib \
  dbghelp.lib kernel32.lib user32.lib gdi32.lib winspool.lib comdlg32.lib advapi32.lib shell32.lib \
  ole32.lib oleaut32.lib uuid.lib odbc32.lib odbccp32.lib )
ls -la "$OUT/d3d11.dll"
