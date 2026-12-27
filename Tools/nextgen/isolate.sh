#!/bin/bash
# Isolation tests: hides part of an installed test build, or sets tessellation.
#   isolate.sh hide mod | hide headset | hide dxvk | tess 0 | tess 1 | restore | status     GAME=<folder> overrides the target
set -euo pipefail
GAME="${GAME:-$HOME/.local/share/Steam/steamapps/common/Metro Last Light Redux}"
B="$GAME/.vr-test"; OFF="$B/hidden"
MOD=(d3d11.dll nvapi64.dll openvr_api.dll metrovr_steamvr.dll D3DCompiler_47.dll d3dx.ini ShaderFixes)
[ -d "$B" ] || { echo "test build not installed"; exit 1; }
status() {
  for f in "${MOD[@]}" dxvk.conf; do
    if [ -e "$GAME/$f" ]; then s=active; elif [ -e "$OFF/$f" ]; then s=hidden; else s=MISSING; fi
    printf '%-22s %s\n' "$f" "$s"
  done
  grep -a "^r_dx11_tess " "$(cat "$B/cfg-path")"
}
[ "${1:-}" = status ] && { status; exit; }
pgrep '^metro\.exe' >/dev/null && { echo "Metro is running, close it first"; exit 1; }
case "${1:-} ${2:-}" in
"hide mod") list=("${MOD[@]}") ;;
# Without this bridge the mod finds no headset and stays on the monitor.
"hide headset") list=(metrovr_steamvr.dll) ;;
"hide dxvk") list=(dxvk.conf) ;;
"tess 0"|"tess 1")
  cfg="$(cat "$B/cfg-path")"
  [ "$(grep -ac "^r_dx11_tess " "$cfg")" = 1 ] || { echo "r_dx11_tess not found once, stopping"; exit 1; }
  sed -i "s/^r_dx11_tess [0-9]*/r_dx11_tess $2/" "$cfg"
  status; exit ;;
"restore ")
  if [ -d "$OFF" ]; then
    for f in "${MOD[@]}" dxvk.conf; do
      [ -e "$OFF/$f" ] || continue
      [ ! -e "$GAME/$f" ] || { echo "$f exists in both places, stopping"; exit 1; }
      mv "$OFF/$f" "$GAME/$f"
    done
    rmdir "$OFF"
  fi
  status; exit ;;
*) echo "usage: $0 hide mod | hide headset | hide dxvk | tess 0 | tess 1 | restore | status"; exit 2 ;;
esac
for f in "${list[@]}"; do [ -e "$GAME/$f" ] && [ ! -e "$OFF/$f" ] || { echo "$f is not active, stopping"; exit 1; }; done
mkdir -p "$OFF"; for f in "${list[@]}"; do mv "$GAME/$f" "$OFF/$f"; done
status
