// Watching what a plugged-in keyboard actually types, and holding it so that
// what it types reaches nothing else.
//
// Linux hands a USB keyboard's key presses to every reader of its
// /dev/input/eventN, and lets one reader take it exclusively (EVIOCGRAB).
// Neither needs root: it needs membership of the `input` group, which the
// Cardputer's own user has. While the app holds a device, the system sees
// none of its keys, so a stick that types commands types them into a box here
// instead of into the machine.
//
// The app never holds anything by itself: the owner asks for it, by name, on
// the device that is being read. It only ever holds nodes that belong to the
// USB port under inspection, so the Cardputer's own keyboard (which is on I2C
// and has no USB port) can never be among them.
#pragma once

#include "keystrokes.h"
#include "usb_scan.h"

#include <string>
#include <vector>

namespace core::hid {

struct Node {
    std::string path;        // /dev/input/eventN
    std::string name;        // what the kernel calls it
    std::string interface;   // the USB interface it came from: "1-1.3:1.0"
};

// The event nodes belonging to one USB port, in order. Empty when the device
// presents no input device (a drive that only says it is a keyboard in its
// descriptors has none until a driver binds).
std::vector<Node> inputs_of(const std::string& port, const std::string& sys_root = usb::kSysfsRoot);

class Watch {
public:
    ~Watch();

    // Open every node; with `hold`, take each exclusively. Returns false and
    // sets error() when nothing could be opened.
    bool start(const std::vector<Node>& nodes, bool hold);
    void stop();                      // releases and closes; safe to call twice

    bool running() const { return !open_.empty() || demo_; }
    bool holding() const { return holding_; }      // every open node is held
    bool partial() const { return partial_; }      // some opened, some refused
    const std::string& error() const { return error_; }
    const std::vector<Node>& nodes() const { return nodes_; }

    // Read whatever is waiting and feed the decoder. `now_ms` is the app's own
    // clock, used when an event carries no usable time. Returns how many key
    // presses arrived.
    int poll(int64_t now_ms);

    // The demo's way in: no files, same decoder.
    void start_demo();
    void feed(const Key& k);

    const Decoder& decoder() const { return decoder_; }
    const Typing& typing() const { return decoder_.typing(); }

private:
    std::vector<Node> nodes_;
    std::vector<int> open_;
    bool holding_ = false;
    bool partial_ = false;
    bool demo_ = false;
    int64_t first_event_ms_ = -1;
    std::string error_;
    Decoder decoder_;
};

// True when this system can watch input devices at all (Linux, and the user
// may read /dev/input). `reason` says why not.
bool watching_possible(std::string* reason = nullptr);

} // namespace core::hid
