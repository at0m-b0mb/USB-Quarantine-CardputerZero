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

# name | page | keys | extra env
SHOTS=(
  "port|port||USB_QUARANTINE_SYSFS=$FX/base"
  "port-off|port||USB_QUARANTINE_SYSFS=$FX/off"
  "port-no-usb|port||USB_QUARANTINE_SYSFS=$FX/nowhere"
  "picker|port||USB_QUARANTINE_DEMO=2"
  "verdict-plain|port|enter|USB_QUARANTINE_DEMO=1"
  "verdict-plain-2|port|enter,down,down,down|USB_QUARANTINE_DEMO=1"
  "verdict-plain-3|port|enter,down,down,down,down,down,down|USB_QUARANTINE_DEMO=1"
  "verdict-types|port|enter|USB_QUARANTINE_DEMO=2"
  "verdict-types-2|port|enter,down,down,down|USB_QUARANTINE_DEMO=2"
  "verdict-types-3|port|enter,down,down,down,down,down,down|USB_QUARANTINE_DEMO=2"
  "verdict-types-4|port|enter,down,down,down,down,down,down,down,down,down|USB_QUARANTINE_DEMO=2"
  "verdict-types-5|port|enter,down,down,down,down,down,down,down,down,down,down,down,down,down,down,down|USB_QUARANTINE_DEMO=2"
  "verdict-types-notsaid|port|esc|USB_QUARANTINE_DEMO=2"
  "verdict-cable|port|enter|USB_QUARANTINE_DEMO=3"
  "verdict-cable-2|port|enter,down,down,down|USB_QUARANTINE_DEMO=3"
  "verdict-network|port|enter|USB_QUARANTINE_DEMO=4"
  "verdict-before-change|port|enter|USB_QUARANTINE_DEMO=5"
  "verdict-changed|port|enter,wait,wait,wait,wait,wait|USB_QUARANTINE_DEMO=5"
  "verdict-keyboard|port|enter|USB_QUARANTINE_DEMO=6"
  "verdict-phone|port|enter|USB_QUARANTINE_DEMO=7"
  "verdict-broken|port|enter|USB_QUARANTINE_DEMO=8"
  "attached|attached||USB_QUARANTINE_SYSFS=$FX/full"
  "attached-down|attached|down,down,down,down,down|USB_QUARANTINE_SYSFS=$FX/full"
  "attached-read|attached|down,down,enter,enter|USB_QUARANTINE_SYSFS=$FX/full"
  "limits|limits||USB_QUARANTINE_SYSFS=$FX/base"
  "limits-2|limits|down,down,down,down|USB_QUARANTINE_SYSFS=$FX/base"
  "limits-3|limits|down,down,down,down,down,down,down,down,down,down,down,down|USB_QUARANTINE_SYSFS=$FX/base"
  "closing|port|esc|USB_QUARANTINE_SYSFS=$FX/base"
)

fail=0
for theme in light dark; do
  for spec in "${SHOTS[@]}"; do
    IFS='|' read -r name page keys extra <<<"$spec"
    file="$OUT/$name-$theme.png"
    rm -f "$file"
    env ${extra:+$extra} USB_QUARANTINE_THEME=$theme USB_QUARANTINE_PAGE=$page \
        USB_QUARANTINE_KEYS="$keys" USB_QUARANTINE_SHOT=500 USB_QUARANTINE_SHOT_PATH="$file" \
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
