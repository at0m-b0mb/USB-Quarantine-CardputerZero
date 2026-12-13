// The judgement: what a device says it is, set against what its owner says it
// looks like. A flash drive that is also a keyboard is only odd if you were
// told it was a flash drive, so the app asks.
//
// It grades A to F and never says "safe". Descriptors are claims: a device can
// lie in them and can change after it has been trusted, so A means "nothing
// odd in what it says", and every verdict carries what this check cannot see.
#pragma once

#include "intents.h"
#include "keystrokes.h"
#include "usb_desc.h"
#include "usb_roles.h"

#include <string>
#include <vector>

namespace core {

// What the person holding it says it looks like.
enum class Looks { NotSaid, Drive, Cable, Keyboard, Other };
const char* looks_words(Looks l);   // "a flash drive"

enum class Weight { Note, Soft, Hard, Severe };

struct Finding {
    Weight weight = Weight::Note;
    std::string title;    // short enough for one line of the screen
    std::string detail;   // one or two sentences
};

// Everything known about the thing in the port.
struct Subject {
    usb::Device device;
    std::string manufacturer;   // its own words, already cleaned for the screen
    std::string product;
    std::string serial;
    // Names of the drivers this system has attached to its interfaces
    // ("usbhid", "usb-storage"); empty when nothing has, or it is being held.
    std::vector<std::string> drivers;
    // Set when the same port showed something else moments earlier.
    bool changed = false;
    std::vector<usb::Role> earlier_roles;

    // What it did when the owner let it type into the app (see hid_watch.h).
    // `watched` means a watch ran at all; without one, none of this is said.
    bool watched = false;
    bool watch_held = false;      // its keys reached nothing else while it typed
    int watch_seconds = 0;
    const hid::Typing* typing = nullptr;
    std::vector<hid::Intent> intents;
};

struct Verdict {
    char grade = 'A';            // A B C D F
    std::string word;            // "Nothing odd", "It can type"
    std::string sentence;        // one line under the word
    std::string says;            // what it calls itself
    std::string is;              // what its interfaces make it
    std::vector<usb::Role> roles;
    std::vector<Finding> findings;   // heaviest first
    std::vector<std::string> ceilings;   // what this check cannot see
};

Verdict judge(const Subject& s, Looks looks);

// True when a part of this kind has no business inside something that looks
// like that. It is what the drawing of the plug marks; the findings say why.
bool out_of_place(usb::Role r, Looks looks);

// Text written by the device, made fit for a screen: printable ASCII and
// well-formed UTF-8 only, control characters dropped, runs of spaces
// collapsed, and at most `max_bytes` long. A device's strings are input from
// the thing being inspected and are treated like it.
std::string clean_text(const std::string& raw, std::size_t max_bytes = 48);

} // namespace core
