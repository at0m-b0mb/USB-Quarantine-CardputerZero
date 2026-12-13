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
  run "demo$n" "enter" USB_QUARANTINE_DEMO=$n
  expect "demo $n is graded ${grades[$((n - 1))]}" "flow=verdict" "demo=$n" "grade=${grades[$((n - 1))]}"
done
run demo5-later "enter,wait,wait,wait,wait,wait" USB_QUARANTINE_DEMO=5
expect "demo 5 changes under the reader" "grade=F" 'word="It changed after it was plugged in"' "gone=0"
run demo2-unsure "esc" USB_QUARANTINE_DEMO=2
expect "Esc at the question means not said" "flow=verdict" "looks=notsaid" "grade=D"
run demo2-relook "enter,l,down,enter" USB_QUARANTINE_DEMO=2
expect "L asks again, and the answer changes the reading" "looks=cable" "grade=F"
run demo-next "enter,enter,enter" USB_QUARANTINE_DEMO=1
expect "Enter goes to the next scene" "demo=2" "flow=verdict" "grade=F"
run demo-leave "enter,esc" USB_QUARANTINE_DEMO=3
expect "Esc leaves the demo" "demo=0" "page=port" "flow=none"
run demo-keyed "t,3" USB_QUARANTINE_SYSFS="$WORK/nowhere"
expect "T starts the demo, a digit answers" "demo=1" "looks=keyboard" "flow=verdict"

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
$FIX base "$WORK/a"
launch plug "wait,wait,wait,enter" USB_QUARANTINE_SYSFS="$WORK/a"
sleep 1.2; $FIX add "$WORK/a" 1-1.2 badusb
land
expect "a new device opens the question by itself" "flow=verdict" "port=1-1.2" "looks=drive" "grade=F" 'word="It can type"'

$FIX base "$WORK/b"
launch unplug "wait,wait,wait,enter,wait,wait,wait" USB_QUARANTINE_SYSFS="$WORK/b"
sleep 1.2; $FIX add "$WORK/b" 1-1.2 drive
sleep 4.5; $FIX remove "$WORK/b" 1-1.2
land
expect "unplugging keeps the reading, marked as gone" "flow=verdict" "gone=1" "grade=A"

$FIX base "$WORK/c"
launch turn "wait,wait,wait,enter,wait,wait,wait,wait" USB_QUARANTINE_SYSFS="$WORK/c"
sleep 1.2; $FIX add "$WORK/c" 1-1.2 plain
sleep 4.5; $FIX remove "$WORK/c" 1-1.2; sleep 0.7; $FIX add "$WORK/c" 1-1.2 turned
land
expect "a drive that comes back as an input device" "flow=verdict" "gone=0" "grade=F" 'word="It changed after it was plugged in"'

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
