#!/bin/bash
# Screenshot every screen of the simulator, light and dark, into $1
# (default: screenshot/). Uses the demo devices and a made-up USB tree
# (tools/fixture.py): nothing real is plugged in or read.
set -uo pipefail
cd "$(dirname "$0")/../app"
OUT="${1:-../screenshot}"
mkdir -p "$OUT"
OUT="$(cd "$OUT" && pwd)"
BIN=./build/darwin-arm64/Debug/usb-quarantine
[ -x "$BIN" ] || BIN=./build/darwin-arm64/Release/usb-quarantine
[ -x "$BIN" ] || { echo "no simulator build: see README, Build"; exit 1; }

FX="$(mktemp -d "${TMPDIR:-/tmp}/usbq-fixture.XXXXXX")"
trap 'rm -rf "$FX"' EXIT
python3 ../tools/fixture.py base "$FX/base"
python3 ../tools/fixture.py empty "$FX/off"
python3 ../tools/fixture.py base "$FX/full"
python3 ../tools/fixture.py add "$FX/full" 1-1.2 drive
python3 ../tools/fixture.py add "$FX/full" 1-1.3 keyboard
python3 ../tools/fixture.py add "$FX/full" 1-1.4 badusb
python3 ../tools/fixture.py add "$FX/full" 1-1.4.1 serial-chip

# name | page | keys | extra env | ms before the picture (500 if blank)
SHOTS=(
  "port|port||USB_QUARANTINE_SYSFS=$FX/base USB_QUARANTINE_HOLD=no"
  "port-off|port||USB_QUARANTINE_SYSFS=$FX/off USB_QUARANTINE_HOLD=no"
  "port-no-usb|port||USB_QUARANTINE_SYSFS=$FX/nowhere USB_QUARANTINE_HOLD=no"
  "picker|port||USB_QUARANTINE_DEMO=2 USB_QUARANTINE_HOLD=no"
  "verdict-plain|port|enter|USB_QUARANTINE_DEMO=1 USB_QUARANTINE_HOLD=no"
  "verdict-plain-2|port|enter,down,down,down|USB_QUARANTINE_DEMO=1 USB_QUARANTINE_HOLD=no"
  "verdict-plain-3|port|enter,down,down,down,down,down,down|USB_QUARANTINE_DEMO=1 USB_QUARANTINE_HOLD=no"
  "verdict-types|port|enter|USB_QUARANTINE_DEMO=2 USB_QUARANTINE_HOLD=no"
  "verdict-types-2|port|enter,down,down,down|USB_QUARANTINE_DEMO=2 USB_QUARANTINE_HOLD=no"
  "verdict-types-3|port|enter,down,down,down,down,down,down|USB_QUARANTINE_DEMO=2 USB_QUARANTINE_HOLD=no"
  "verdict-types-4|port|enter,down,down,down,down,down,down,down,down,down|USB_QUARANTINE_DEMO=2 USB_QUARANTINE_HOLD=no"
  "verdict-types-5|port|enter,down,down,down,down,down,down,down,down,down,down,down,down,down,down,down|USB_QUARANTINE_DEMO=2 USB_QUARANTINE_HOLD=no"
  "verdict-types-notsaid|port|esc|USB_QUARANTINE_DEMO=2 USB_QUARANTINE_HOLD=no"
  "verdict-cable|port|enter|USB_QUARANTINE_DEMO=3 USB_QUARANTINE_HOLD=no"
  "verdict-cable-2|port|enter,down,down,down|USB_QUARANTINE_DEMO=3 USB_QUARANTINE_HOLD=no"
  "verdict-network|port|enter|USB_QUARANTINE_DEMO=4 USB_QUARANTINE_HOLD=no"
  "verdict-before-change|port|enter|USB_QUARANTINE_DEMO=5 USB_QUARANTINE_HOLD=no"
  "verdict-changed|port|enter,wait,wait,wait,wait,wait|USB_QUARANTINE_DEMO=5 USB_QUARANTINE_HOLD=no"
  "verdict-keyboard|port|enter|USB_QUARANTINE_DEMO=6 USB_QUARANTINE_HOLD=no"
  "verdict-phone|port|enter|USB_QUARANTINE_DEMO=7 USB_QUARANTINE_HOLD=no"
  "verdict-broken|port|enter|USB_QUARANTINE_DEMO=8 USB_QUARANTINE_HOLD=no"
  "attached|attached||USB_QUARANTINE_SYSFS=$FX/full USB_QUARANTINE_HOLD=no"
  "attached-down|attached|down,down,down,down,down|USB_QUARANTINE_SYSFS=$FX/full USB_QUARANTINE_HOLD=no"
  "attached-read|attached|down,down,enter,enter|USB_QUARANTINE_SYSFS=$FX/full USB_QUARANTINE_HOLD=no"
  "limits|limits||USB_QUARANTINE_SYSFS=$FX/base USB_QUARANTINE_HOLD=no"
  "limits-2|limits|down,down,down,down|USB_QUARANTINE_SYSFS=$FX/base USB_QUARANTINE_HOLD=no"
  "limits-3|limits|down,down,down,down,down,down,down,down,down,down,down,down|USB_QUARANTINE_SYSFS=$FX/base USB_QUARANTINE_HOLD=no"
  "closing|port|esc|USB_QUARANTINE_SYSFS=$FX/base USB_QUARANTINE_HOLD=no"
  "watch-waiting|port||USB_QUARANTINE_DEMO=6|5000"
  "watch-typing|port||USB_QUARANTINE_DEMO=2|3600"
  "watch-read|port||USB_QUARANTINE_DEMO=2|7000"
  "watch-raw|port|space|USB_QUARANTINE_DEMO=2|8000"
  "watch-cable|port||USB_QUARANTINE_DEMO=3|4200"
  "watch-changed|port|enter|USB_QUARANTINE_DEMO=5|8000"
  "verdict-typed|port|esc|USB_QUARANTINE_DEMO=2|8000"
  "verdict-typed-2|port|esc,down,down|USB_QUARANTINE_DEMO=2|9000"
  "verdict-typed-3|port|esc,down,down,down,down,down|USB_QUARANTINE_DEMO=2|10000"
  "look-untaught|port|esc,p|USB_QUARANTINE_DEMO=2 USB_QUARANTINE_CAM=$FX/drive.rgb|4500"
  "look-taught|port|esc,p|USB_QUARANTINE_DEMO=2 USB_QUARANTINE_CAM=$FX/drive.rgb|4500"
  "look-cable|port|esc,p|USB_QUARANTINE_DEMO=2 USB_QUARANTINE_CAM=$FX/cable.rgb|4500"
)

# Two made-up photographs, so the camera screens can be shown on a machine
# with no camera: a pale blocky thing, and a long dark one.
python3 - "$FX" <<'PYEOF'
import random, sys
W, H = 160, 120
def scene(back, x, y, w, h, col, path):
    random.seed(7)
    buf = bytearray()
    for py in range(H):
        for px in range(W):
            on = x <= px < x + w and y <= py < y + h
            c = col if on else (back, back, back)
            for v in c:
                buf.append(max(0, min(255, v + random.randint(-4, 4))))
    open(path, "wb").write(bytes(buf))
scene(30, 50, 44, 56, 26, (205, 200, 190), sys.argv[1] + "/drive.rgb")
scene(220, 8, 56, 144, 7, (35, 35, 40), sys.argv[1] + "/cable.rgb")
PYEOF

fail=0
for theme in light dark; do
  for spec in "${SHOTS[@]}"; do
    IFS='|' read -r name page keys extra ms <<<"$spec"
    ms=${ms:-500}
    # The taught shots want a model: teach it two kinds first, the same way a
    # person would, and throw it away again for the untaught shot.
    case "$name" in
      look-untaught) rm -f "$FX/config/usb-quarantine/looks" ;;
      look-taught|look-cable)
        if [ ! -s "$FX/config/usb-quarantine/looks" ]; then
          for pair in "drive 1" "cable 2"; do
            set -- $pair
            env USB_QUARANTINE_DEMO=2 USB_QUARANTINE_CAM="$FX/$1.rgb" USB_QUARANTINE_THEME=light \
                USB_QUARANTINE_KEYS="esc,p,$2,$2" USB_QUARANTINE_SHOT=5000 \
                USB_QUARANTINE_SHOT_PATH="$OUT/.teach.png" XDG_CONFIG_HOME="$FX/config" \
                timeout 60 "$BIN" >/dev/null 2>&1
          done
          rm -f "$OUT/.teach.png"
        fi ;;
    esac
    file="$OUT/$name-$theme.png"
    rm -f "$file"
    env ${extra:+$extra} USB_QUARANTINE_THEME=$theme USB_QUARANTINE_PAGE=$page \
        USB_QUARANTINE_KEYS="$keys" USB_QUARANTINE_SHOT=$ms USB_QUARANTINE_SHOT_PATH="$file" \
        XDG_CONFIG_HOME="$FX/config" timeout 60 "$BIN" >"$OUT/.last.log" 2>&1
    rc=$?
    if [ $rc -ne 0 ] || [ ! -s "$file" ]; then
      echo "FAIL $name-$theme (exit $rc)"; tail -5 "$OUT/.last.log"; fail=1
    else
      echo "ok   $name-$theme"
    fi
  done
done
rm -f "$OUT/.last.log"
exit $fail
