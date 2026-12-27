#!/bin/bash
# Dumps the running Next-Gen Last Light Redux and checks the known addresses.
# Never starts or stops the game and writes nothing in its folder.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; APP=287390
STEAM="${STEAM_ROOT:-$HOME/.local/share/Steam}"; OUT="${1:-$HOME/Dev/Mods/Metro/LastLight-nextgen-ref}"
TOOL="$HERE/../../Builds/nextgen-tools/metro_mem.exe"; PFX="$STEAM/steamapps/compatdata/$APP/pfx"
pid=""; WAIT="${WAIT_SECONDS:-0}"
for ((t = 0; ; t++)); do  # match the game process itself, not Proton's launcher processes
  for p in $(pgrep '^metro\.exe' || true); do
    if tr '\0' '\n' < "/proc/$p/environ" 2>/dev/null | grep -qx "SteamAppId=$APP"; then pid=$p; break; fi
  done
  [ -z "$pid" ] && [ "$t" -lt "$((WAIT * 5))" ] || break
  sleep 0.2
done
[ -n "$pid" ] || { echo "Metro Last Light Redux is not running"; exit 1; }
PROTON="$(sed -n 2p "$PFX/../config_info" | sed 's:/files/.*::')"
[ -x "$PROTON/files/bin/wine" ] || { echo "Proton not found: $PROTON"; exit 1; }
mkdir -p "$OUT"
WINEPREFIX="$PFX" WINEDEBUG=-all "$PROTON/files/bin/wine" "$TOOL" --wait 45 dump "Z:$OUT/metro-image.bin"
python3 -I "$HERE/verify_addresses.py" "$OUT/metro-image.bin" "$STEAM/steamapps/common/Metro Last Light Redux/metro.exe" | tee "$OUT/address-check.txt"
