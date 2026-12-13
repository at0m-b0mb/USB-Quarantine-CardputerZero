#!/bin/bash
# Every host-runnable check. None of them needs a device or anything plugged in.
#
#   engine   the descriptor reader, the judgement and the port tracker, built
#            with AddressSanitizer and UndefinedBehaviorSanitizer, including
#            200,000 mutated descriptions thrown at the reader
#   app      the same suites plus keys and contrast, from the simulator build
#   flows    the simulator driven through its screens, with made-up devices
#            plugged in, pulled out and swapped while it runs
#   words    nothing the app can say calls a device safe
set -uo pipefail
cd "$(dirname "$0")"
fail=0

echo "=== engine, under sanitizers ==="
SAN="$(mktemp -d "${TMPDIR:-/tmp}/usbq-san.XXXXXX")"
trap 'rm -rf "$SAN"' EXIT
CORE=(app/src/core/usb_desc.cpp app/src/core/usb_roles.cpp app/src/core/verdict.cpp app/src/core/usb_scan.cpp
      app/src/core/demo.cpp app/src/core/keystrokes.cpp app/src/core/intents.cpp app/src/core/hid_watch.cpp
      app/src/core/camera.cpp app/src/core/look.cpp)
for t in desc verdict scan typing look; do
  if ! c++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -g -O1 -fsanitize=address,undefined \
        -fno-sanitize-recover=undefined -Iapp/src/core -Iapp/tests "${CORE[@]}" "app/tests/test_$t.cpp" -o "$SAN/$t"; then
    echo "FAIL test_$t did not build"; fail=1; continue
  fi
  # symbolize=0: on macOS the symbolizer can wait for a permission nobody is
  # there to give, which looks like a hang.
  ASAN_OPTIONS=detect_leaks=0:symbolize=0 UBSAN_OPTIONS=symbolize=0:halt_on_error=1 "$SAN/$t" || fail=1
done

echo "=== app ==="
BUILD=app/build/darwin-arm64
[ "$(uname)" = Linux ] && BUILD=app/build/linux-x86-64
if [ -d "$BUILD" ]; then
  cmake --build "$BUILD" --config Debug >/dev/null && \
    (cd "$BUILD" && ctest -C Debug --output-on-failure) || fail=1
else
  echo "no build at $BUILD: configure it first (see README, Build)"; fail=1
fi

echo "=== flows ==="
if [ -x "$BUILD/Debug/usb-quarantine" ]; then
  app/tests/flows.sh || fail=1
else
  echo "no simulator binary in $BUILD: the flow tests were not run"; fail=1
fi

echo "=== words ==="
# The app reads what a device says about itself, and a device can lie. So no
# string it can show may call one safe. (test_verdict checks every verdict the
# demo devices can get; this checks the source, screens included.)
if grep -nEi '"[^"]*\b(safe|harmless to|is clean|trusted device|no threat|secure)\b' app/src/ui/panel.cpp app/src/core/*.cpp app/src/main.cpp \
     | grep -v 'No grade says a device is harmless'; then
  echo "FAIL a screen could call a device safe"; fail=1
else
  echo "ok   no screen calls a device safe"
fi

echo "=== store ==="
# The store's validator refuses a package whose install scripts match this
# pattern (CardputerZero/packages, validate-package-pr.sh). This package has
# no install scripts; the check is here so that adding one is noticed.
STORE_RE='rm[[:space:]]+(-[a-zA-Z]+[[:space:]]+)*(/([[:space:]]|$)|/(bin|etc|usr|var|home|boot|lib))|(curl|wget)[^|]*\|[[:space:]]*(ba)?sh|mkfs|/etc/(passwd|shadow|sudoers)|dd[[:space:]][^|]*of=/dev/'
found=0
for s in app/packaging/preinst app/packaging/postinst app/packaging/prerm app/packaging/postrm; do
  [ -f "$s" ] || continue
  found=1
  if grep -nE "$STORE_RE" "$s"; then
    echo "FAIL $s has a pattern the store refuses"; fail=1
  else
    echo "ok   $s"
  fi
done
[ $found -eq 0 ] && echo "ok   no install scripts"

echo
[ $fail -eq 0 ] && echo "ALL SUITES PASS" || echo "SUITE FAILURES"
exit $fail
