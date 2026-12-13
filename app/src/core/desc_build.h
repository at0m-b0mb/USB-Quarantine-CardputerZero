// Builds the bytes a USB device would send to describe itself. Used by the
// demo devices and by the tests; nothing here talks to hardware.
#pragma once

#include <cstdint>
#include <vector>

namespace core::usb::build {

struct Ep {
    uint8_t address;      // 0x81 = endpoint 1, towards the host
    uint8_t attributes;   // 2 bulk, 3 interrupt
    uint16_t max_packet = 64;
    uint8_t interval = 0;
};

struct Iface {
    uint8_t cls, sub, proto;
    std::vector<Ep> eps;
    uint16_t hid_report_length = 0;   // non-zero adds a HID descriptor
};

inline std::vector<uint8_t> device(uint16_t vid, uint16_t pid, const std::vector<Iface>& ifaces,
                                   uint8_t device_class = 0, uint8_t max_power_units = 50,
                                   uint16_t bcd_usb = 0x0200) {
    std::vector<uint8_t> cfg = {9, 0x02, 0, 0, static_cast<uint8_t>(ifaces.size()), 1, 0, 0x80, max_power_units};
    uint8_t number = 0;
    for (const Iface& i : ifaces) {
        cfg.insert(cfg.end(), {9, 0x04, number++, 0, static_cast<uint8_t>(i.eps.size()), i.cls, i.sub, i.proto, 0});
        if (i.hid_report_length) {
            cfg.insert(cfg.end(), {9, 0x21, 0x11, 0x01, 0, 1, 0x22, static_cast<uint8_t>(i.hid_report_length & 0xFF),
                                   static_cast<uint8_t>(i.hid_report_length >> 8)});
        }
        for (const Ep& e : i.eps) {
            cfg.insert(cfg.end(), {7, 0x05, e.address, e.attributes, static_cast<uint8_t>(e.max_packet & 0xFF),
                                   static_cast<uint8_t>(e.max_packet >> 8), e.interval});
        }
    }
    cfg[2] = static_cast<uint8_t>(cfg.size() & 0xFF);
    cfg[3] = static_cast<uint8_t>(cfg.size() >> 8);
    std::vector<uint8_t> out = {18, 0x01, static_cast<uint8_t>(bcd_usb & 0xFF), static_cast<uint8_t>(bcd_usb >> 8),
                                device_class, 0, 0, 64,
                                static_cast<uint8_t>(vid & 0xFF), static_cast<uint8_t>(vid >> 8),
                                static_cast<uint8_t>(pid & 0xFF), static_cast<uint8_t>(pid >> 8),
                                0x00, 0x01, 1, 2, 3, 1};
    out.insert(out.end(), cfg.begin(), cfg.end());
    return out;
}

// The usual shapes.
inline Iface storage() { return {0x08, 0x06, 0x50, {{0x81, 2, 512}, {0x02, 2, 512}}}; }
inline Iface keyboard() { return {0x03, 0x01, 0x01, {{0x83, 3, 8, 10}}, 63}; }
inline Iface mouse() { return {0x03, 0x01, 0x02, {{0x84, 3, 8, 10}}, 52}; }
inline Iface plain_hid() { return {0x03, 0x00, 0x00, {{0x83, 3, 64, 1}}, 34}; }
inline Iface rndis() { return {0xEF, 0x04, 0x01, {{0x85, 3, 8, 9}}}; }
inline Iface cdc_data() { return {0x0A, 0x00, 0x00, {{0x86, 2, 512}, {0x07, 2, 512}}}; }
inline Iface serial() { return {0x02, 0x02, 0x01, {{0x85, 3, 8, 16}}}; }
inline Iface vendor() { return {0xFF, 0x00, 0x00, {{0x88, 2, 512}}}; }
inline Iface still_image() { return {0x06, 0x01, 0x01, {{0x81, 2, 512}, {0x02, 2, 512}, {0x83, 3, 28, 6}}}; }
inline Iface hub() { return {0x09, 0x00, 0x00, {{0x81, 3, 1, 12}}}; }

} // namespace core::usb::build
