# USB Quarantine

Plug an unknown USB stick, cable or gadget into a Cardputer Zero and see what
it says it is, before a computer has to trust it.

A flash drive that is also a keyboard is the classic keystroke-injection stick.
A charging cable that answers like a device is not only a cable. Both look
ordinary in the hand, and both announce what they are the instant they are
plugged in, to anything that reads the announcement. This app reads it.

It is a **reading, not a clearance**. It reads the description a device gives
of itself, and a device can lie in it. No grade means a device is harmless,
and no screen in the app says so.

Status: **0.1.0, first build.** It runs in the desktop simulator and passes
its tests there and in an arm64 Debian container, and its reader has been run
as an ordinary user against a real Linux kernel's USB tree (a virtual
machine's own keyboard). It has **not yet been run on a Cardputer Zero or on a
real USB stick**; see [What is not verified](#what-is-not-verified).

## What it does

1. **Watches the port.** Whatever was attached when the app started (the
   Cardputer's own hub and network chip) is the baseline. Anything that
   appears later is the thing you plugged in.
2. **Asks what it looks like**: a flash drive, a cable or charger, a keyboard
   or mouse, something else. A keyboard is only odd if you were handed a
   flash drive, so the app has to know.
3. **Grades it A to F**, answer first:

   | Grade | Means |
   |---|---|
   | A | Nothing odd in what it says. |
   | B, C | Something worth knowing (a part that needs its own driver, a hobbyist board's vendor number, a famous name on someone else's number). |
   | D | It is more than it looks (a "cable" with storage, a "charger" that is a network adapter, a description that does not add up). |
   | F | It can act by itself (a "drive" or "cable" that can type), or it changed after it was plugged in. |

4. **Shows why**: the plug drawn with one block for each part inside it (the
   part with no business there is the one in colour), the findings heaviest
   first, the parts list, what it says about its maker, and what this check
   cannot see.
5. **Keeps watching.** A stick that enumerates as a plain drive and comes back
   seconds later as a drive and a keyboard gets an F that says so.

**T** starts a demo with eight made-up devices, so all of this can be seen with
nothing plugged in.

## What it cannot see

- Whether the description is true. The device writes it.
- A part that stays asleep until later. The port is watched only while the
  thing stays plugged in here.
- The files on a drive. None is opened.
- Anything electrical. A device built to burn out a port would burn out the
  Cardputer's.

And one thing about this version in particular: **it does not hold a device
back.** Linux puts a USB device to use the moment it is plugged in, here as on
any computer, and 0.1 only reads. Holding new devices unattached until they
have been read needs root, and is the next piece of work (see
[Roadmap](#roadmap)). Until then the name is ahead of the app.

## How it reads a device without root

The kernel fetches a device's whole description (device descriptor and every
configuration) while enumerating it, before any driver is attached, and keeps
the raw bytes in `/sys/bus/usb/devices/<port>/descriptors`, readable by any
user. The app polls that folder twice a second, parses the bytes itself, and
never talks to the device. It writes nothing outside its own settings file.

Those bytes come from the thing being inspected, so the parser treats them as
hostile: every length is checked against what is left, counts are capped, and
anything that does not add up becomes a finding instead of being trusted. The
device's name strings are stripped of control characters before they reach the
screen.

## Keys

| Key | Does |
|---|---|
| Tab | next page (Port, Attached, Limits) |
| F / X (or the arrows) | up / down |
| Enter | choose; in the demo, the next device |
| 1 to 4 | answer "what does it look like?" directly |
| L | change that answer on a reading |
| T | start the demo |
| D | light / dark |
| Esc | back; twice on the Port page closes the app |

No key does anything that cannot be undone. The thing in the port may be a
keyboard typing on its own, and the app has to stay standing when it does.

## Build

Simulator (macOS, Homebrew `sdl2 freetype libpng jpeg-turbo fmt cmake ninja`):

```bash
cd app && cmake --preset darwin-arm64 && cmake --build build/darwin-arm64 --config Debug
```

```bash
./app/build/darwin-arm64/Debug/usb-quarantine
```

A Mac has no `/sys`, so the simulator says it has no USB ports to read; press
**T** for the demo, or point it at a made-up tree:

```bash
python3 tools/fixture.py base /tmp/usbq && USB_QUARANTINE_SYSFS=/tmp/usbq ./app/build/darwin-arm64/Debug/usb-quarantine
```

```bash
python3 tools/fixture.py add /tmp/usbq 1-1.2 badusb
```

Device package (arm64 Debian trixie, in Docker or Colima):

```bash
./build-deb.sh
```

## Tests

```bash
./run-tests.sh
```

| Suite | What it checks |
|---|---|
| `test_desc` | the descriptor reader on well-formed devices, on each way a length or a count can lie, and on 200,000 mutated descriptions, under AddressSanitizer and UndefinedBehaviorSanitizer |
| `test_verdict` | the grade each kind of device gets; that every verdict says what it cannot see and none says "safe"; that device strings are cleaned |
| `test_scan` | the sysfs reader on a made-up tree; the tracker on "there at the start", "plugged in", "swapped a minute later" and "came back as something else" |
| `test_keymap`, `test_contrast` | key meanings; WCAG AA contrast for every colour pairing, both themes |
| `app/tests/flows.sh` | the simulator driven through its screens: the eight demo devices, and devices plugged in, pulled out and swapped while it runs; a burst of injected keystrokes |

## What is not verified

- Anything on a real Cardputer Zero: the screen, the keys, the launcher entry,
  and what its `/sys/bus/usb/devices` looks like with the USB-SW slider on USB.
  The "USB ports are off" page assumes an empty bus means the slider is on USB.
- Any real USB device. Every device in the tests and the demo is made up.
- The vendor names are a short hand-kept table (see `app/src/core/usb_roles.cpp`),
  not the full USB ID list.

## Roadmap

1. **Hold, then read.** With the owner's password, set the controller's
   `authorized_default` to 0 so a new device is described but not put to use,
   and put it back on exit.
2. **Let it type into a box.** Attach only a keyboard part while holding its
   input exclusively, and show what it types.
3. **Look at a drive without running anything**: mount read-only, list what is
   on it, flag autorun files and shortcuts.

## Layout

```
app/src/core/      the engine: no LVGL, no I/O beyond sysfs, host-tested
  usb_desc.*       the descriptor reader
  usb_roles.*      class codes to plain words; the vendor table
  verdict.*        the grade, the findings, the ceilings
  usb_scan.*       the sysfs reader and the port tracker
  demo.*           the eight made-up devices
app/src/ui/        panel.cpp is every screen; palette.h the colours
app/src/app/       display, input, settings, the loop
app/tests/         the suites; flows.sh drives the simulator
tools/             fixture.py (made-up USB tree), capture.sh, gen_icon.py
docs/UI.md         the interface rules
```

## Licence

MIT. See [LICENSE](LICENSE). The build skeleton, simulator frame, asset
manager, input layer and screenshot service are M5Stack's, also MIT.
