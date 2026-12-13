# The interface

320 x 170, keyboard only. These are the rules the screens were built to;
`tools/capture.sh` photographs every screen in both themes so they can be
checked against them.

## The one idea

**A device is drawn as what is inside it.** A USB plug, and behind it one
block for each part the device has: `DRIVE`, `KEYS`, `NET`. A flash drive is a
plug and one block. A block that has no business in something that looks the
way you said is the one in colour: amber when it is out of place, red when it
can type. The same drawing is on the reading, in every row of the Attached
list, and in the icon. It is made of the device's own data and nothing else.

## Answer first

A reading opens with the grade, a short name for the heaviest finding, and one
sentence ("You said a flash drive. It is a keyboard and a drive."). Everything
after it is for whoever wants to check: the plug, what the device calls
itself, the findings heaviest first, the parts, its own account of itself,
where it sits here, and what the check cannot see.

## Honest by construction

- The app never says a device is safe, clean or trusted. `run-tests.sh` greps
  the screens for it and `test_verdict` reads every verdict for it.
- Every verdict ends with what it cannot see, the best one most of all: an A
  carries "By its own account. A device can lie." inside the verdict itself.
- Green is used once, for A, and says "Nothing odd", not "OK".
- Red is for a device that can act by itself or that changed. Amber is for one
  that is more than it looks. Brass is for things worth knowing.
- The Limits page is a page, not a footnote.
- A state that is not being watched is not drawn as watched: no socket and no
  pulse when the USB cannot be read, or when the port is switched off.

## Type and colour

- Source Serif 4 for the name, the question and the verdict's letter; Inter
  for reading; JetBrains Mono for anything measured or quoted from the device
  (numbers, the port, the blocks).
- Light is warm paper `#F3F1EC`; dark is true black `#000000`, and no grey
  leans blue. Every colour is a (light, dark) pair in `palette.h`.
- Two golds: brass carries small text, shine is for marks only.
- `test_contrast` holds every pairing the screens use to WCAG AA in both themes.

## Keys

- The foot shows only the keys that do something now, drawn as keycaps, five
  at most.
- F and X are up and down, as in the stock apps.
- No key does anything that cannot be undone. The thing in the port may be
  typing.
- A held key repeats only for moving through a list or a page.

## Not done

No emoji, no card grid, no hint under a control, no page called Home or
Settings.
