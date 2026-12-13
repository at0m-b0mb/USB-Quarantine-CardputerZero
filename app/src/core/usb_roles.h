// From an interface's three class bytes to what the thing can do to a
// computer, in words. The class codes are the USB-IF's; the wording is ours.
// No I/O and no LVGL.
#pragma once

#include "usb_desc.h"

#include <cstdint>
#include <string>
#include <vector>

namespace core::usb {

enum class Role {
    Storage,     // holds files
    Keyboard,    // types
    Pointer,     // moves the pointer
    Input,       // an input device that does not say which kind
    Network,     // a network adapter: traffic can go through it
    Serial,      // a serial line
    Phone,       // photos and files the way a phone or camera offers them
    Audio,
    Camera,
    Printer,
    Hub,
    Bluetooth,
    SmartCard,
    Firmware,    // offers to have its own firmware replaced
    Opaque,      // needs its own driver; the descriptors do not say what it does
    Other,
};

Role role_of(const Interface& i);

// "Mass storage", "HID keyboard": the class as the standard names it, for the
// parts list. Never empty.
std::string class_name(const Interface& i);

// "DRIVE", "KEYS": the role in at most six capitals, for the drawing of what
// is inside the plug.
const char* role_tag(Role r);

// "a drive", "a keyboard": the role in a sentence.
const char* role_noun(Role r);

// The distinct roles of a device's active interfaces, in a stable order with
// the ones that can act on a computer first. The data half of a network or
// serial function is folded into its control half.
std::vector<Role> roles_of(const Device& d);

// "a drive", "a drive and a keyboard", "a keyboard, a drive and a serial line".
std::string roles_sentence(const std::vector<Role>& roles);

bool has(const std::vector<Role>& roles, Role r);

// Who a vendor number is registered to, for the few makers this app names.
// Empty when it is not in the table: that says nothing about the device.
const char* vendor_name(uint16_t vid);

// True for numbers that mostly appear on boards sold for building your own
// USB device, and for the few numbers that hobby projects share.
bool maker_board_vendor(uint16_t vid);
// True for the shared ones: the registered owner did not make the device.
bool shared_vendor(uint16_t vid);

} // namespace core::usb
