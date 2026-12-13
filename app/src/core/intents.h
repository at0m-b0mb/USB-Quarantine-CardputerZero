// What a device that types is trying to do, read off what it typed.
//
// This is pattern matching on a transcript, and it is honest about that: a
// match is what the keystrokes say, not proof of what would have happened.
// A stick typing `powershell -w hidden` at a Windows machine is trying to
// start a hidden shell there; typed at this Cardputer it does nothing at all,
// because the keys are held and go nowhere.
//
// Pure: no files, no LVGL.
#pragma once

#include <string>
#include <vector>

namespace core::hid {

struct Typing;

enum class Aim {
    CommandLine,   // getting somewhere it can type commands
    Hiding,        // keeping the window or the command out of sight
    Fetching,      // pulling something off the network and running it
    Staying,       // making itself run again later
    Disarming,     // turning a protection off
    Looking,       // finding out who and where it is
    CallingHome,   // opening a way back in
    Covering,      // removing the traces
    Taking,        // helping itself to what is on the machine
};

struct Intent {
    Aim aim;
    const char* chip;       // two or three words for the live screen
    std::string sentence;   // "It opened the box Windows uses to run a command."
    std::string quote;      // the text that matched, as it was typed
    int weight = 1;         // 2 for the ones that are hard to explain away
    std::size_t at = 0;     // where in the typing it matched, so order is kept
};

// In the order it typed them, each kind once. `text` is Typing::text.
std::vector<Intent> intents_of(const std::string& text);

// "open a command line, hide the window and fetch a script" - for one line
// under the verdict. Empty when there is nothing to say.
std::string aims_sentence(const std::vector<Intent>& intents);

// One move it made: a shortcut it pressed, or a line it ran. In the order it
// made them, which is the order a person would read to understand the payload.
struct Step {
    std::string did;     // "Started PowerShell with its window hidden"
    std::string raw;     // what it actually typed for this move
    int weight = 0;      // 2: hard to explain away. 0: nothing known about it
};
std::vector<Step> steps_of(const std::string& text);

// Which machine the payload was written for. A stick that presses the Windows
// shortcut for the Run box is aiming at Windows, and would do nothing here.
enum class Aimed { Unknown, Windows, Mac, Linux, Several };
Aimed aimed_at(const std::string& text);
const char* aimed_name(Aimed a);

// The names it reached for: hosts in what it typed, newest last, at most four.
// Nothing is looked up or connected to; this is only what it typed.
std::vector<std::string> hosts_of(const std::string& text);

// A whole reading of a run of typing, for the verdict and the screen.
struct Watched {
    bool ran = false;            // the watch was started at all
    bool held = false;           // the keys reached nothing else while it typed
    bool typed = false;          // anything arrived
    int seconds_watched = 0;
    std::vector<Intent> intents;
};

} // namespace core::hid
