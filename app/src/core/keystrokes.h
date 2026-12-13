// What a keyboard typed, from the key codes Linux reports to the words a
// person would have seen appear. Pure: no files, no LVGL, so the tests can
// throw any sequence at it.
//
// The codes are Linux's (`input-event-codes.h`), which is what both a real
// evdev stream and the demo produce. The layout is US, because that is what a
// keystroke-injecting stick assumes when it types at a machine it has never
// seen.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace core::hid {

struct Key {
    int64_t at_ms = 0;    // when it arrived, from the first key of this watch
    uint16_t code = 0;
    bool down = false;
    // The kernel repeating one held key, not the device sending another.
    // It reaches a computer like any other key, so it is typed out; it says
    // nothing about how fast the device types, so it is kept out of the
    // timing.
    bool repeat = false;
};

// A chord is a key pressed while a modifier was held: GUI+r, CTRL+ALT+t.
struct Chord {
    uint8_t mods = 0;
    uint16_t code = 0;
};

enum Mod : uint8_t { kCtrl = 1, kShift = 2, kAlt = 4, kGui = 8 };

// What a run of typing amounts to.
struct Typing {
    int keys = 0;          // key presses, modifiers not counted
    int repeats = 0;       // of those, how many were one key held down
    int64_t first_ms = 0;      // the first press, from the moment watching began
    int64_t last_ms = 0;
    int min_gap_ms = 0;        // between presses
    int median_gap_ms = 0;
    int max_gap_ms = 0;
    bool machine_regular = false;   // gaps too even, and too short, for a hand
    std::string text;          // what it typed, as a person would read it
    std::vector<Chord> chords; // the combinations it used, in order
    std::vector<std::string> lines;   // the text, split where it pressed Enter
    std::vector<int> recent;   // the gaps before the last few keys, for the live strip

    int duration_ms() const { return static_cast<int>(last_ms - first_ms); }
    // Keys a second over the whole run, rounded.
    int keys_per_second() const;
};

// Feeds on key events and keeps the running answer. One per watch.
class Decoder {
public:
    void feed(const Key& k);
    const Typing& typing() const { return typing_; }
    // The modifiers held right now, for the live display.
    uint8_t held() const { return held_; }
    void reset();

private:
    void record(uint16_t code, int64_t at_ms, bool repeat);

    Typing typing_;
    uint8_t held_ = 0;
    bool have_first_ = false;
    int64_t last_press_ms_ = 0;
    std::vector<int> gaps_;
    std::string line_;
};

// The name of a key for a transcript: "a", "A" with shift, "<ENTER>".
std::string key_text(uint16_t code, bool shift);
// The key that types a character, and whether shift is needed for it.
// False when nothing on a US keyboard types it.
bool code_for_char(char c, uint16_t* code, bool* shift);

// "GUI+r", "CTRL+ALT+t"
std::string chord_text(const Chord& c);
// 0 when the code is not a modifier.
uint8_t modifier_of(uint16_t code);

// A hand types unevenly and rarely faster than this. Both have to hold before
// the app says a machine typed it.
constexpr int kHumanFloorMs = 25;      // a hand almost never goes below this
constexpr int kEvennessPercent = 100;  // spread of the middle gaps, as % of the median;
                                       // the floor above is the real test, this only
                                       // throws out a burst that is wildly ragged

} // namespace core::hid
