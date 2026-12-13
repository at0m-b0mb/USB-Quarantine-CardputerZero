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

The plug is drawn as a plug: the metal shell with its tongue and four gold
contacts, a neck, and the body that holds the blocks. The blocks sit inside
the body, because a stick with a key block in it is the thing this app exists
to show.

## Two screens that are made of what happened

The reading is made of what a device *says*. Two screens are made of what it
*did*, and they are the ones worth looking at.

**Letting it type** opens by itself when something that can type is plugged
in. Live, it shows three figures (keys, keys a second, seconds), the gaps
between keystrokes drawn as a strip of bars - a hand draws a ragged line, a
stick draws a comb, and the bars go red below 25 ms - and the text itself in a
bordered box that is the whole point: what it types lands there and nowhere
else. A badge says HELD, and a line under it says so again in words, because
that is the claim the screen is making.

When the typing stops, the same screen turns into **what it did**: numbered
steps in the order it took them, each with the line it typed underneath in
mono, then the host it reached for. Space goes back to the keys themselves.
A reader should be able to understand a payload without reading a transcript,
and check it against the transcript if they want to.

**Looking at it** is the picture, at the left, and what the app makes of it at
the right: the kind, a bar for how far ahead that kind is of the next, and the
plain reason ("from 4 pictures you showed it"). Along the bottom, the four
keys that teach it. Untaught, the right-hand side says so and the bar is not
drawn at all.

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

## Saying which it is doing

The app does two different things and must never blur them: reading what a
device claims, and watching what it does. So the header stops showing the page
strip on those two screens and names them instead ("Letting it type",
"Looking at it"), the typing screen carries a live dot while keys arrive, and
the camera says "cannot tell" rather than naming a kind it is not sure of.

## Keys

- The foot shows only the keys that do something now, drawn as keycaps, five
  at most.
- F and X are up and down, as in the stock apps. F, Z, X and C are the
  arrows, so **no command may use those four letters** - the camera is P, for
  picture, because C is the right arrow.
- No key does anything that cannot be undone. The thing in the port may be
  typing.
- A held key repeats only for moving through a list or a page.

## Not done

No emoji, no card grid, no hint under a control, no page called Home or
Settings.
