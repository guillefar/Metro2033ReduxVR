#!/bin/bash
# Installs or removes the test build in Metro Last Light Redux (Next-Gen).
#   test_install.sh install | uninstall     GAME=<folder> overrides the target
set -euo pipefail
W="$(cd "$(dirname "$0")/../.." && pwd)"; C="$HOME/.local/share/Steam/steamapps/common"
GAME="${GAME:-$C/Metro Last Light Redux}"; RUNTIME="${RUNTIME:-$C/Metro 2033 Redux}"
SHA=8b16746b2786ea3de533c8aec6fddb96de72633ef0b4234f6eb0eed1509adb31
B="$GAME/.vr-test"; CFGROOT="${CFGROOT:-$HOME/.local/share/Steam/userdata}"
FILES=(d3d11.dll openvr_api.dll metrovr_steamvr.dll D3DCompiler_47.dll nvapi64.dll d3dx.ini dxvk.conf ShaderFixes)
pgrep '^metro\.exe' >/dev/null && { echo "Metro is running, close it first"; exit 1; }
case "${1:-}" in
install)
  [ "$(sha256sum "$GAME/metro.exe" | cut -d' ' -f1)" = $SHA ] || { echo "metro.exe is not the verified build"; exit 1; }
  [ ! -e "$B" ] || { echo "already installed, uninstall first"; exit 1; }
  for f in "${FILES[@]}"; do [ ! -e "$GAME/$f" ] || { echo "$f already exists in the game folder, stopping"; exit 1; }; done
  # Next-Gen reads the Steam Cloud copy, not the user.cfg in the game folder.
  mapfile -t cfg < <(find "$CFGROOT" -path "*/287390/remote/user.cfg"); [ "${#cfg[@]}" = 1 ] || { echo "expected one user.cfg, found ${#cfg[@]}"; exit 1; }
  mkdir "$B"; cp -p "${cfg[0]}" "$B/user.cfg"; printf '%s' "${cfg[0]}" > "$B/cfg-path"
  cp "$W/Builds/linux/d3d11.dll" "$GAME/"; for f in openvr_api.dll metrovr_steamvr.dll D3DCompiler_47.dll nvapi64.dll dxvk.conf; do cp "$RUNTIME/$f" "$GAME/"; done
  cp "$W/ThirdParty/3Dmigoto/Dependencies/d3dx.ini" "$GAME/d3dx.ini"
  mkdir "$GAME/ShaderFixes"; cp "$W/ShaderFixes/2b8e982a84191f98-ps_replace.txt" "$GAME/ShaderFixes/"
  # Medium quality (1): the only preset whose shaders this mod was matched against.
  # FXAA (0): the default TSR (1) blends previous frames of a single mono camera.
  python3 - "${cfg[0]}" <<'PY'
import re,sys
p=sys.argv[1];d=open(p,'rb').read();n=b'\r\n' if b'\r\n' in d else b'\n'
for key,value in((b'r_upscaler_type',b'0'),(b'r_quality_level',b'1')):
    d,k=re.subn(rb'(?m)^'+key+rb' [^\r\n]*',key+b' '+value,d)
    if not k:d=d.rstrip(b'\r\n')+n+key+b' '+value+n
open(p,'wb').write(d)
PY
  echo installed ;;
uninstall)
  [ -d "$B" ] || { echo "not installed"; exit 1; }
  for f in "${FILES[@]}" ShaderCache vr_singlepass_cache d3d11_log.txt nvapi_log.txt vr_nextgen_log.txt vr_nextgen_previous.txt vr_compatibility_log.txt vr_compatibility_previous.txt vr_menu_settings.txt; do rm -rf "${GAME:?}/$f"; done
  rm -f "$GAME"/vr_capture_*.raw
  cp -p "$B/user.cfg" "$(cat "$B/cfg-path")"; rm -r "$B"; echo "removed, user.cfg restored" ;;
*) echo "usage: $0 install|uninstall"; exit 2 ;;
esac
