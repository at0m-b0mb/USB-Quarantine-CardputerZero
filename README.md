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

Status: **0.2.0.** 0.1 read what a device said about itself. 0.2 watches what
it *does*: a device that can type has its keys taken exclusively the moment it
is plugged in, so what it types lands in a box here and reaches nothing else,
and the app reads the payload back as the steps it took. It can also look at
the thing through the camera and say what it appears to be, once it has been
shown your own gear. It runs in the desktop simulator and passes its tests
there and in an arm64 Debian container, and **it has been run on a Cardputer
Zero against a real keystroke-injecting stick**: 192 keys at 21 a second, every
gap 16 ms, held, with the payload read back correctly as a Mac payload. See
[What is not verified](#what-is-not-verified) for what that run did not cover.

## What it does

1. **Watches the port.** Whatever was attached when the app started (the
   Cardputer's own hub and network chip) is the baseline. Anything that
   appears later is the thing you plugged in.
2. **Takes its keys, at once, if it can type.** A keystroke-injecting stick
   types in its first seconds, while a person is still reading the first
   screen, so there is no time to ask anything first. Anything that enumerates
   as a keyboard has its input device opened exclusively
   (`EVIOCGRAB`, no root needed) before it can type into this Cardputer, and
   the typing screen opens by itself. See
   [Letting it type](#letting-it-type).
3. **Asks what it looks like**: a flash drive, a cable or charger, a keyboard
   or mouse, something else. A keyboard is only odd if you were handed a
   flash drive, so the app has to know. With a camera and a taught model it
   can answer that itself, see [Looking at it](#looking-at-it).
4. **Grades it A to F**, answer first:

   | Grade | Means |
   |---|---|
   | A | Nothing odd in what it says. |
   | B, C | Something worth knowing (a part that needs its own driver, a hobbyist board's vendor number, a famous name on someone else's number). |
   | D | It is more than it looks (a "cable" with storage, a "charger" that is a network adapter, a description that does not add up). |
   | F | It can act by itself (a "drive" or "cable" that can type), or it changed after it was plugged in. |

5. **Shows why**: the plug drawn with one block for each part inside it (the
   part with no business there is the one in colour), the findings heaviest
   first, the parts list, what it says about its maker, and what this check
   cannot see.
6. **Keeps watching.** A stick that enumerates as a plain drive and comes back
   seconds later as a drive and a keyboard gets an F that says so - and has
   its keys taken the moment it becomes something that can type.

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
off the bus.** Linux puts a USB device to use the moment it is plugged in,
here as on any computer. What 0.2 can do without root is take a keyboard's
keys away from the rest of the system once the kernel has bound it, which is
what the typing box rests on; stopping a device from being bound at all needs
root and is still on the [roadmap](#roadmap).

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

## Letting it type

A keystroke-injecting stick is only dangerous because its keys reach whatever
has the keyboard. Linux hands a USB keyboard's key presses to every reader of
its `/dev/input/eventN`, and lets one reader take it exclusively with
`EVIOCGRAB`. Neither needs root: it needs membership of the `input` group,
which the Cardputer's own user has.

So the app takes it. While a device is held, the system sees none of its keys,
and what it types goes into a box on the screen and nowhere else. The screen
shows, live: how many keys, how fast, the gap between them drawn as a strip
(a hand draws a ragged line, a stick draws a comb), and what it has typed.

When it stops, the screen turns into **what it did**: the payload read back as
numbered steps in the order it took them, the host it reached for, and which
system it was written for.

> 1. Opened the Run box, where one line starts anything
> 2. Started PowerShell with its window hidden, then fetched a script and ran
>    it, reaching for cdn.example.invalid
> 3. Made a scheduled task so it runs again

That reading is pattern matching on the keystrokes, and the app says so: it is
what the device typed, not proof of what a computer would have done with it.
Typed at this Cardputer it did nothing at all, because the keys were held.

The holding is on by default and the Limits page turns it off (**H**). It only
ever holds input devices that belong to the USB port being read, so the
Cardputer's own keyboard - which is on I2C and has no USB port - can never be
among them.

## Looking at it

The one question the descriptors cannot answer is what the thing in your hand
looks like, and the app has had to ask. With a camera it can look (**P**).

The model is small and it is yours: it knows nothing until you hold your own
gear in front of the camera and say what it is with the number keys. Until
then it answers "cannot tell" and the app asks you, as before. A classifier
trained on somebody else's pictures would be guessing at your desk and would
sound just as confident either way.

It reads sixteen numbers off a 160x120 frame - colour, how much of the frame
the object fills, its shape, how busy its edges are - and keeps a running mean
per kind in `~/.config/usb-quarantine/looks`, a few hundred bytes of plain
text you can read. It names the nearest kind and how far ahead of the next one
it is, and only acts on the answer when that margin is wide and it has seen
the kind more than once. The frame is looked at and dropped; no picture is
kept, and none leaves the device.

## Keys

| Key | Does |
|---|---|
| Tab | next page (Port, Attached, Limits) |
| F / X (or the arrows) | up / down |
| Enter | choose; in the demo, the next device |
| 1 to 4 | answer "what does it look like?" directly; on the camera screen, teach it |
| L | change that answer on a reading |
| W | let it type (opens by itself for anything that can) |
| Space | on the typing screen: what it did / what it typed |
| P | look at it through the camera |
| R | on the camera screen: another picture |
| H | on the Limits page: hold a new keyboard's keys, on or off |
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

- The camera screen on the real sensor. The capture itself is proven on the
  device - a 160x120 frame, as an ordinary user - but the model has never been
  taught real gear, and on real gear it starts out knowing nothing at all.
- Most USB devices. One real keystroke-injecting stick has been read, held and
  decoded on the device; every other device in the tests and the demo is made
  up.
- Anything a device does after the app gives its keys back. Pressing Esc hands
  them over.
- The vendor names are a short hand-kept table (see `app/src/core/usb_roles.cpp`),
  not the full USB ID list.

## Roadmap

1. **Hold, then read.** With the owner's password, set the controller's
   `authorized_default` to 0 so a new device is described but not put to use,
   and put it back on exit. The typing box holds a keyboard after the kernel
   has bound it; this would hold it before.
2. **Look at a drive without running anything**: mount read-only, list what is
   on it, flag autorun files and shortcuts.
3. **Keep what it typed**, on the owner's say-so, so a stick can be read now
   and its payload compared with the next one.

## Layout

```
app/src/core/      the engine: no LVGL, no I/O beyond sysfs, host-tested
  usb_desc.*       the descriptor reader
  usb_roles.*      class codes to plain words; the vendor table
  keystrokes.*     key codes to what a person would read, and how fast
  intents.*        what a run of typing was trying to do, step by step
  hid_watch.*      finding a device's input nodes, and holding them
  camera.*         one still from the camera, without stopping the app
  look.*           sixteen numbers off a frame, and the model that learns them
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
