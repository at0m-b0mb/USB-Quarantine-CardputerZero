#!/bin/bash
# The app's flows, driven through the simulator: the demo scenes, and a made-up
# USB tree (tools/fixture.py) that has things plugged in, pulled out and
# swapped while the app is running. Each case replays keys, lets the app exit,
# and reads the one-line state it logs on the way out.
#
#   app/tests/flows.sh            run every case
#   KEEP=1 app/tests/flows.sh     keep the logs and screenshots of each case
set -uo pipefail
cd "$(dirname "$0")/.."
BIN=./build/darwin-arm64/Debug/usb-quarantine
[ "$(uname)" = Linux ] && BIN=./build/linux-x86-64/Debug/usb-quarantine
[ -x "$BIN" ] || { echo "no simulator binary at $BIN"; exit 1; }
FIX="python3 ../tools/fixture.py"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/usbq-flows.XXXXXX")"
[ -n "${KEEP:-}" ] || trap 'rm -rf "$WORK"' EXIT
LIMIT=""
command -v timeout >/dev/null 2>&1 && LIMIT="timeout 90"

pass=0
fail=0
state=""

# run NAME KEYS [ENV...]   -> $state holds the final state line
run() {
  local name="$1" keys="$2"; shift 2
  env "$@" USB_QUARANTINE_THEME=light USB_QUARANTINE_KEYS="$keys" USB_QUARANTINE_SHOT=400 \
      USB_QUARANTINE_SHOT_PATH="$WORK/$name.png" XDG_CONFIG_HOME="$WORK/config" \
      $LIMIT "$BIN" >"$WORK/$name.log" 2>&1
  local rc=$?
  state="$(grep -a 'state: ' "$WORK/$name.log" | tail -1 | sed 's/.*state: //')"
  [ $rc -eq 0 ] || state="EXIT-$rc $state"
}

# Like run, but in the background, so the tree can change under it.
launch() {
  local name="$1" keys="$2"; shift 2
  env "$@" USB_QUARANTINE_THEME=light USB_QUARANTINE_KEYS="$keys" USB_QUARANTINE_SHOT=400 \
      USB_QUARANTINE_SHOT_PATH="$WORK/$name.png" XDG_CONFIG_HOME="$WORK/config" \
      $LIMIT "$BIN" >"$WORK/$name.log" 2>&1 &
  pid=$!
  current="$name"
}
land() {
  wait "$pid"
  local rc=$?
  state="$(grep -a 'state: ' "$WORK/$current.log" | tail -1 | sed 's/.*state: //')"
  [ $rc -eq 0 ] || state="EXIT-$rc $state"
}

# expect NAME FRAGMENT...   every fragment must be in $state
expect() {
  local name="$1"; shift
  local ok=1 f
  for f in "$@"; do
    case "$state" in *"$f"*) ;; *) ok=0; echo "  FAIL $name: no '$f' in: $state" ;; esac
  done
  if [ $ok -eq 1 ]; then pass=$((pass + 1)); echo "  ok   $name"; else fail=$((fail + 1)); fi
}
refuse() {
  local name="$1" f="$2"
  case "$state" in
    *"$f"*) fail=$((fail + 1)); echo "  FAIL $name: '$f' in: $state" ;;
    *) pass=$((pass + 1)); echo "  ok   $name" ;;
  esac
}

echo "--- demo scenes"
grades=(A F F D A A A D)
for n in 1 2 3 4 5 6 7 8; do
  run "demo$n" "enter" USB_QUARANTINE_DEMO=$n USB_QUARANTINE_HOLD=no
  expect "demo $n is graded ${grades[$((n - 1))]}" "flow=verdict" "demo=$n" "grade=${grades[$((n - 1))]}"
done
run demo5-later "enter,wait,wait,wait,wait,wait" USB_QUARANTINE_DEMO=5 USB_QUARANTINE_HOLD=no
expect "demo 5 changes under the reader" "grade=F" 'word="It changed after it was plugged in"' "gone=0"
run demo2-unsure "esc" USB_QUARANTINE_DEMO=2 USB_QUARANTINE_HOLD=no
expect "Esc at the question means not said" "flow=verdict" "looks=notsaid" "grade=D"
run demo2-relook "enter,l,down,enter" USB_QUARANTINE_DEMO=2 USB_QUARANTINE_HOLD=no
expect "L asks again, and the answer changes the reading" "looks=cable" "grade=F"
run demo-next "enter,enter,enter" USB_QUARANTINE_DEMO=1 USB_QUARANTINE_HOLD=no
expect "Enter goes to the next scene" "demo=2" "flow=verdict" "grade=F"
run demo-leave "enter,esc" USB_QUARANTINE_DEMO=3 USB_QUARANTINE_HOLD=no
expect "Esc leaves the demo" "demo=0" "page=port" "flow=none"
run demo-keyed "t,3" USB_QUARANTINE_HOLD=no USB_QUARANTINE_SYSFS="$WORK/nowhere"
expect "T starts the demo, a digit answers" "demo=1" "looks=keyboard" "flow=verdict"

echo "--- held the moment it arrives"
# A stick types in the first seconds, while a person is still reading the
# first screen. Anything that can type has its keys taken up at once.
run hold-types "" USB_QUARANTINE_DEMO=2
expect "a device that can type is held at once, with nothing pressed" "flow=watch" "held=1"
run hold-reads "wait,wait,wait,wait" USB_QUARANTINE_DEMO=2
expect "and what it types is read" "typed=198" "intents=9" "held=1"
run hold-cable "wait,wait,wait,wait,wait,wait" USB_QUARANTINE_DEMO=3
expect "a cable that types is caught the same way" "flow=watch" "held=1" "intents=3"
run hold-plain "" USB_QUARANTINE_DEMO=1
expect "a device that cannot type is not held" "flow=picker"
run hold-off "" USB_QUARANTINE_DEMO=2 USB_QUARANTINE_HOLD=no
expect "turning the holding off leaves it asking, as before" "flow=picker"
run hold-judge "wait,wait,wait,wait,esc" USB_QUARANTINE_DEMO=2
expect "Esc judges what it did" "flow=verdict" "grade=F" 'word="It typed by itself"'
run hold-nothing "esc" USB_QUARANTINE_DEMO=6
expect "a keyboard that types nothing still gets its question" "flow=picker" "typed=0"
run hold-change "enter,wait,wait,wait,wait,wait" USB_QUARANTINE_DEMO=5
expect "a device that turns into one that can type is held the moment it does" "flow=watch" "held=1" "changed=1"
run hold-byhand "esc,w" USB_QUARANTINE_DEMO=6
expect "and W opens it again by hand" "flow=watch" "held=1"

echo "--- looking at it"
# The camera answers the one question the descriptors cannot. It knows
# nothing until it is taught, and says so.
CAM="$WORK/cam"; mkdir -p "$CAM"
python3 - "$CAM" <<'PYEOF'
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
run look-untaught "esc,p" USB_QUARANTINE_DEMO=2 USB_QUARANTINE_CAM="$CAM/drive.rgb"
expect "the camera opens, and says it has not been taught" "flow=look"
run look-teach1 "esc,p,1,1" USB_QUARANTINE_DEMO=2 USB_QUARANTINE_CAM="$CAM/drive.rgb"
run look-teach2 "esc,p,2,2" USB_QUARANTINE_DEMO=2 USB_QUARANTINE_CAM="$CAM/cable.rgb"
if [ -s "$WORK/config/usb-quarantine/looks" ]; then
  pass=$((pass + 1)); echo "  ok   what it was taught is written down"
else
  fail=$((fail + 1)); echo "  FAIL nothing was written to the model file"
fi
run look-again "esc,p" USB_QUARANTINE_DEMO=2 USB_QUARANTINE_CAM="$CAM/drive.rgb"
expect "and then it answers for itself" "flow=look"

echo "--- the port"
$FIX empty "$WORK/off"
run off "" USB_QUARANTINE_SYSFS="$WORK/off"
expect "a bus with nothing on it" "page=port" "flow=none" "attached=0"
$FIX base "$WORK/full"
$FIX add "$WORK/full" 1-1.2 badusb
run baseline "" USB_QUARANTINE_SYSFS="$WORK/full"
expect "what was there at the start is not announced" "page=port" "flow=none" "attached=3"
run baseline-read "tab,down,down,enter,1" USB_QUARANTINE_SYSFS="$WORK/full"
expect "but it can be read from the list" "page=attached" "flow=verdict" "port=1-1.2" "grade=F"
run baseline-back "tab,down,down,enter,1,esc" USB_QUARANTINE_SYSFS="$WORK/full"
expect "and Esc goes back to the list" "page=attached" "flow=none"

echo "--- plugged in while watching"
# Only a Linux machine can be handed a keyboard, so only there does a real
# device get held. The demo cases above cover the rest of this on any machine.
if [ "$(uname)" = Linux ]; then
  $FIX base "$WORK/a"
  launch plug "wait,wait,wait,wait" USB_QUARANTINE_SYSFS="$WORK/a"
  sleep 1.2; $FIX add "$WORK/a" 1-1.2 badusb
  land
  expect "a device plugged in while watching has its keys held at once" "flow=watch" "held=1" "port=1-1.2"
else
  echo "  skip a device plugged in while watching has its keys held at once (not Linux)"
fi

$FIX base "$WORK/a2"
launch plug-ask "wait,wait,wait,wait,enter,wait" USB_QUARANTINE_HOLD=no USB_QUARANTINE_SYSFS="$WORK/a2"
sleep 1.2; $FIX add "$WORK/a2" 1-1.2 badusb
land
expect "and with the holding off it opens the question instead" "flow=verdict" "port=1-1.2" "grade=F" 'word="It can type"'

$FIX base "$WORK/b"
launch unplug "wait,wait,wait,enter,wait,wait,wait" USB_QUARANTINE_SYSFS="$WORK/b"
sleep 1.2; $FIX add "$WORK/b" 1-1.2 drive
sleep 4.5; $FIX remove "$WORK/b" 1-1.2
land
expect "unplugging keeps the reading, marked as gone" "flow=verdict" "gone=1" "grade=A"

$FIX base "$WORK/c"
# About the reading of a device that changed, so the holding is off here: the
# case above covers a device that is held the moment it appears.
launch turn "wait,wait,wait,enter,wait,wait,wait,wait" USB_QUARANTINE_HOLD=no USB_QUARANTINE_SYSFS="$WORK/c"
sleep 1.2; $FIX add "$WORK/c" 1-1.2 plain
sleep 4.5; $FIX remove "$WORK/c" 1-1.2; sleep 0.7; $FIX add "$WORK/c" 1-1.2 turned
land
expect "a drive that comes back as an input device" "flow=verdict" "gone=0" "changed=1" "grade=F" 'word="It changed after it was plugged in"'

$FIX base "$WORK/d"
launch done "wait,wait,wait,enter,esc,wait,wait" USB_QUARANTINE_SYSFS="$WORK/d"
sleep 1.2; $FIX add "$WORK/d" 1-1.2 drive
land
expect "a reading that was closed is not asked about again" "page=port" "flow=none" "attached=3"

echo "--- keys from something else"
# What a keystroke-injecting stick types, aimed at this app instead of a
# computer: it must end still running its own loop, with nothing changed that
# a key cannot change back.
payload="r,c,m,d,enter,p,o,w,e,r,s,h,e,l,l,space,-,w,space,h,i,d,d,e,n,enter,tab,tab,enter,1,2,3,4,l,l,enter,esc,t,enter,esc,d,d"
run storm "$(echo "$payload" | sed 's/,/,!/g')" USB_QUARANTINE_SYSFS="$WORK/full"
expect "a burst of injected keys leaves the app standing" "page=" "flow="
refuse "and it did not crash" "EXIT-"

echo
echo "flows: $pass passed, $fail failed"
[ $fail -eq 0 ]
