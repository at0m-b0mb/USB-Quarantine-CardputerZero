#include "keystrokes.h"

#include <algorithm>
#include <cstdio>

namespace core::hid {

namespace {

struct Named {
    uint16_t code;
    const char* plain;
    const char* shifted;
};

// US layout, the codes Linux uses. Only the keys a keyboard can type with.
constexpr Named kKeys[] = {
    {2, "1", "!"},   {3, "2", "@"},  {4, "3", "#"},  {5, "4", "$"},  {6, "5", "%"},
    {7, "6", "^"},   {8, "7", "&"},  {9, "8", "*"},  {10, "9", "("}, {11, "0", ")"},
    {12, "-", "_"},  {13, "=", "+"},
    {16, "q", "Q"},  {17, "w", "W"}, {18, "e", "E"}, {19, "r", "R"}, {20, "t", "T"},
    {21, "y", "Y"},  {22, "u", "U"}, {23, "i", "I"}, {24, "o", "O"}, {25, "p", "P"},
    {26, "[", "{"},  {27, "]", "}"},
    {30, "a", "A"},  {31, "s", "S"}, {32, "d", "D"}, {33, "f", "F"}, {34, "g", "G"},
    {35, "h", "H"},  {36, "j", "J"}, {37, "k", "K"}, {38, "l", "L"}, {39, ";", ":"},
    {40, "'", "\""}, {41, "`", "~"}, {43, "\\", "|"},
    {44, "z", "Z"},  {45, "x", "X"}, {46, "c", "C"}, {47, "v", "V"}, {48, "b", "B"},
    {49, "n", "N"},  {50, "m", "M"}, {51, ",", "<"}, {52, ".", ">"}, {53, "/", "?"},
    {57, " ", " "},
};

struct Special {
    uint16_t code;
    const char* name;
};
constexpr Special kSpecial[] = {
    {1, "ESC"},    {14, "BACKSPACE"}, {15, "TAB"},  {28, "ENTER"}, {58, "CAPS"},
    {59, "F1"},    {60, "F2"},        {61, "F3"},   {62, "F4"},    {63, "F5"},
    {64, "F6"},    {65, "F7"},        {66, "F8"},   {67, "F9"},    {68, "F10"},
    {87, "F11"},   {88, "F12"},       {96, "ENTER"},
    {102, "HOME"}, {103, "UP"},       {104, "PGUP"}, {105, "LEFT"},
    {106, "RIGHT"},{107, "END"},      {108, "DOWN"}, {109, "PGDN"},
    {110, "INSERT"},{111, "DELETE"},  {119, "PAUSE"},{139, "MENU"},
};

const Named* find_key(uint16_t code) {
    for (const Named& n : kKeys) {
        if (n.code == code) {
            return &n;
        }
    }
    return nullptr;
}

const char* find_special(uint16_t code) {
    for (const Special& s : kSpecial) {
        if (s.code == code) {
            return s.name;
        }
    }
    return nullptr;
}

} // namespace

uint8_t modifier_of(uint16_t code) {
    switch (code) {
        case 29: case 97: return kCtrl;     // left, right control
        case 42: case 54: return kShift;
        case 56: case 100: return kAlt;     // alt, alt gr
        case 125: case 126: return kGui;    // left, right meta
        default: return 0;
    }
}

std::string key_text(uint16_t code, bool shift) {
    if (const Named* n = find_key(code)) {
        return shift ? n->shifted : n->plain;
    }
    if (const char* s = find_special(code)) {
        return std::string("<") + s + ">";
    }
    char buf[16];
    std::snprintf(buf, sizeof(buf), "<%u>", code);
    return buf;
}

bool code_for_char(char c, uint16_t* code, bool* shift) {
    for (const Named& n : kKeys) {
        if (n.plain[0] == c && n.plain[1] == '\0') {
            *code = n.code;
            *shift = false;
            return true;
        }
        if (n.shifted[0] == c && n.shifted[1] == '\0') {
            *code = n.code;
            *shift = true;
            return true;
        }
    }
    if (c >= 'A' && c <= 'Z') {
        return code_for_char(static_cast<char>(c + 32), code, shift) ? (*shift = true, true) : false;
    }
    if (c == '\n') {
        *code = 28;
        *shift = false;
        return true;
    }
    if (c == '\t') {
        *code = 15;
        *shift = false;
        return true;
    }
    return false;
}

std::string chord_text(const Chord& c) {
    std::string s;
    if (c.mods & kCtrl) s += "CTRL+";
    if (c.mods & kAlt) s += "ALT+";
    if (c.mods & kShift) s += "SHIFT+";
    if (c.mods & kGui) s += "GUI+";
    const std::string k = key_text(c.code, false);
    s += k.size() > 2 && k.front() == '<' ? k.substr(1, k.size() - 2) : k;
    return s;
}

int Typing::keys_per_second() const {
    const int ms = duration_ms();
    if (keys < 2 || ms <= 0) {
        return 0;
    }
    return static_cast<int>((static_cast<int64_t>(keys) * 1000 + ms / 2) / ms);
}

void Decoder::reset() {
    typing_ = Typing{};
    held_ = 0;
    have_first_ = false;
    last_press_ms_ = 0;
    gaps_.clear();
    line_.clear();
}

void Decoder::record(uint16_t code, int64_t at_ms, bool repeat) {
    if (!have_first_) {
        have_first_ = true;
        typing_.first_ms = at_ms;
    } else if (!repeat) {
        // A repeat is the kernel's doing, and timing it would let a held key
        // pass for a machine typing. The character still goes in; the gap
        // does not.
        const int gap = static_cast<int>(at_ms - last_press_ms_);
        if (gap >= 0 && gaps_.size() < 20000) {
            gaps_.push_back(gap);
        }
        if (gap >= 0) {
            typing_.recent.push_back(gap);
            if (typing_.recent.size() > 64) {
                typing_.recent.erase(typing_.recent.begin());
            }
        }
    }
    if (!repeat) {
        last_press_ms_ = at_ms;
    }
    typing_.last_ms = at_ms;
    ++typing_.keys;
    if (repeat) {
        ++typing_.repeats;
    }

    const uint8_t mods = held_;
    const bool shift = (mods & kShift) != 0;
    // A key held with anything but shift is a command, not a letter.
    if (mods & (kCtrl | kAlt | kGui)) {
        if (typing_.chords.size() < 512) {
            typing_.chords.push_back({mods, code});
        }
        typing_.text += "[" + chord_text({mods, code}) + "]";
        line_ += " ";   // a chord breaks a word without pretending to be one
    } else if (code == 28 || code == 96) {   // Enter
        typing_.text += "\n";
        if (typing_.lines.size() < 256) {
            typing_.lines.push_back(line_);
        }
        line_.clear();
    } else if (code == 14) {                  // Backspace
        typing_.text += "<BACKSPACE>";
        if (!line_.empty()) {
            line_.pop_back();
        }
    } else {
        const std::string t = key_text(code, shift);
        typing_.text += t;
        if (line_.size() < 4096) {
            line_ += t;
        }
    }
    if (typing_.text.size() > 16 * 1024) {
        typing_.text.erase(0, typing_.text.size() - 16 * 1024);
    }

    // Timing. The middle of the sorted gaps decides: a run that pauses once
    // for a second is still machine typing if everything else is even.
    if (gaps_.size() >= 8) {
        std::vector<int> g = gaps_;
        std::sort(g.begin(), g.end());
        typing_.min_gap_ms = g.front();
        typing_.max_gap_ms = g.back();
        typing_.median_gap_ms = g[g.size() / 2];
        const std::size_t lo = g.size() / 4, hi = (g.size() * 3) / 4;
        const int spread = g[hi] - g[lo];
        const int median = typing_.median_gap_ms > 0 ? typing_.median_gap_ms : 1;
        typing_.machine_regular = typing_.median_gap_ms < kHumanFloorMs &&
                                  spread * 100 / median <= kEvennessPercent;
    }
}

void Decoder::feed(const Key& k) {
    if (const uint8_t m = modifier_of(k.code)) {
        if (k.down) {
            held_ |= m;
        } else {
            held_ = static_cast<uint8_t>(held_ & ~m);
        }
        return;
    }
    if (k.down) {
        record(k.code, k.at_ms, k.repeat);
    }
}

} // namespace core::hid
