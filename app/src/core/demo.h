// Made-up devices for the demo mode (D), so the app can be shown and filmed
// with nothing plugged in. Each is a description built in memory, not a
// capture of a real product. A real maker's name and number appear only on the
// devices that do nothing odd; the ones that misbehave are generic, a hobby
// board, or (once, on purpose) something wearing a famous name that its vendor
// number does not back up.
#pragma once

#include "keystrokes.h"
#include "usb_scan.h"
#include "verdict.h"

#include <string>
#include <vector>

namespace core::demo {

struct Scene {
    const char* title;                    // "A drive that types"
    Looks looks;                          // what it would look like in your hand
    // What the port shows at each moment, in order. `until_ms` is when that
    // stage ends, counted from the start of the scene; the last stage stays.
    struct Stage {
        int until_ms;
        bool present;
        usb::Attached device;
    };
    std::vector<Stage> stages;
};

const std::vector<Scene>& scenes();

// What a demo device types once the watch is held open, and how long after it
// starts. Null for the scenes whose device types nothing. The addresses in
// them end in .invalid, which can never resolve: nothing here is a real
// address and nothing is fetched.
struct Script {
    int begins_ms = 0;
    std::vector<hid::Key> keys;
};
const Script* script_for(std::size_t scene);

// What the port shows `elapsed_ms` into a scene: one device or none.
std::vector<usb::Attached> at(const Scene& scene, int elapsed_ms);

} // namespace core::demo
