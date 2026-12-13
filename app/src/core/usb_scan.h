// What is attached to this machine's USB ports right now, read from sysfs
// without any privilege, and what has come and gone since the app started.
//
// The kernel reads a device's whole description before any driver is attached
// and keeps it in `descriptors`, readable by everyone. That is what makes it
// possible to say what a thing is without being root and without talking to
// the thing.
#pragma once

#include "usb_desc.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace core::usb {

constexpr std::size_t kMaxDevices = 64;
constexpr const char* kSysfsRoot = "/sys/bus/usb/devices";

struct Attached {
    std::string port;             // the kernel's name for where it sits: "1-1.2"
    std::vector<uint8_t> blob;    // device descriptor + configurations
    std::string manufacturer;     // cleaned for the screen
    std::string product;
    std::string serial;
    std::string speed;            // megabits a second, as the kernel prints it
    std::vector<std::string> drivers;   // attached to its interfaces
    bool held = false;            // the kernel has it, and has been told not to use it
};

// True for "1-1", "1-1.2.3": a device on a port. Not "usb1" (a controller's
// own hub) and not "1-1:1.0" (one interface of a device).
bool is_port_name(const std::string& name);

// Every device on a port, sorted by port. `root` is a parameter so the tests
// can point it at a made-up tree.
std::vector<Attached> scan(const std::string& root = kSysfsRoot);

// Whether this machine is holding new devices back instead of attaching them:
// the controllers' `authorized_default`. `known` is false when it cannot be
// read (not Linux, or no USB at all).
struct Guard {
    bool known = false;
    bool holding = false;
};
Guard guard_state(const std::string& root = kSysfsRoot);

// What has happened on the ports since the app started.
class Tracker {
public:
    // Within this long of one thing leaving a port, a different thing arriving
    // on the same port is reported as "it changed". A person swapping two
    // sticks that fast looks the same, and the finding says so.
    static constexpr int64_t kSwitchWindowMs = 4000;

    // Feed it each scan. The first one is the baseline: what was already
    // there is not treated as something the user just plugged in.
    void update(std::vector<Attached> now, int64_t now_ms);

    const std::vector<Attached>& attached() const { return now_; }
    const Attached* find(const std::string& port) const;
    bool here_at_start(const std::string& port) const;
    // The most recent arrival still attached that was not there at the start.
    const Attached* newest() const;
    // What this port showed just before, when it differs from what is there now.
    const std::vector<uint8_t>* earlier(const std::string& port) const;
    // Goes up whenever anything arrives, leaves or changes.
    uint64_t generation() const { return generation_; }

private:
    struct Port {
        uint64_t fingerprint = 0;
        std::vector<uint8_t> blob;
        std::vector<uint8_t> earlier;   // set when a different device replaced one here
        int64_t arrived_ms = 0;
        int64_t left_ms = -1;           // -1 while attached
        bool at_start = false;
    };
    std::vector<Attached> now_;
    std::map<std::string, Port> ports_;
    bool primed_ = false;
    uint64_t generation_ = 0;
};

} // namespace core::usb
