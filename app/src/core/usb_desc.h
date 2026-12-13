// What a USB device says about itself, read from the bytes the kernel keeps in
// sysfs (`descriptors`: the 18-byte device descriptor, then every
// configuration as the device sent it).
//
// Every byte here was written by the device under inspection, and a device
// that is being inspected because it may be hostile gets no benefit of the
// doubt: lengths are checked against what is left, counts are capped, and
// anything that does not add up is recorded as a problem instead of trusted.
// No LVGL and no I/O, so the host tests and the fuzzer link it directly.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace core::usb {

// Caps. A real device has one or two configurations and a handful of
// interfaces; these are far above that and far below "unbounded".
constexpr std::size_t kMaxBlobBytes = 16 * 1024;
constexpr std::size_t kMaxConfigs = 8;
constexpr std::size_t kMaxInterfaces = 32;   // per configuration, alternates included
constexpr std::size_t kMaxEndpoints = 32;    // per interface
constexpr std::size_t kMaxProblems = 8;

struct Endpoint {
    uint8_t address = 0;      // bit 7: direction, 1 = towards the host
    uint8_t attributes = 0;   // bits 0-1: 0 control, 1 isochronous, 2 bulk, 3 interrupt
    uint16_t max_packet = 0;
    uint8_t interval = 0;
    bool in() const { return (address & 0x80) != 0; }
    int type() const { return attributes & 0x03; }
};

struct Hid {
    bool present = false;
    uint8_t country = 0;
    uint16_t report_length = 0;   // 0 when the device did not say
};

struct Interface {
    uint8_t number = 0;
    uint8_t alternate = 0;
    uint8_t cls = 0;
    uint8_t sub = 0;
    uint8_t proto = 0;
    std::vector<Endpoint> endpoints;
    Hid hid;
};

struct Config {
    uint8_t value = 0;
    uint8_t attributes = 0;          // bit 6 self-powered, bit 5 remote wakeup
    uint8_t max_power_units = 0;     // as sent: 2 mA each below USB 3, 8 mA from it
    uint8_t declared_interfaces = 0;
    std::vector<Interface> interfaces;
    bool self_powered() const { return (attributes & 0x40) != 0; }
};

struct Device {
    bool valid = false;              // false: not even a device descriptor
    uint16_t bcd_usb = 0;
    uint8_t cls = 0, sub = 0, proto = 0;
    uint16_t vid = 0, pid = 0, bcd_device = 0;
    uint8_t declared_configs = 0;
    std::vector<Config> configs;
    // Things that did not add up, in plain words, at most kMaxProblems.
    std::vector<std::string> problems;

    // Milliamps the first configuration asks for.
    int max_power_ma() const;
    // Every interface of the first configuration at its default setting
    // (alternate 0). That is what a host uses when the device is plugged in.
    std::vector<const Interface*> active_interfaces() const;
};

Device parse(const uint8_t* data, std::size_t size);
inline Device parse(const std::vector<uint8_t>& blob) { return parse(blob.data(), blob.size()); }

// A short stable name for a set of descriptors, to tell "the same thing came
// back" from "something else came back". FNV-1a, not a security hash: the
// device chooses the bytes, so a match proves nothing; a difference does.
uint64_t fingerprint(const std::vector<uint8_t>& blob);

} // namespace core::usb
