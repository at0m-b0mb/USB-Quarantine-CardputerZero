#include "usb_roles.h"

#include <algorithm>
#include <cstdio>

namespace core::usb {

Role role_of(const Interface& i) {
    switch (i.cls) {
        case 0x01: return Role::Audio;
        case 0x02:   // communications
            if (i.sub == 0x02) return Role::Serial;                    // abstract control: a modem or serial line
            if (i.sub == 0x06 || i.sub == 0x0D || i.sub == 0x0E || i.sub == 0x0C) return Role::Network;   // ECM, NCM, MBIM, EEM
            return Role::Other;
        case 0x03:
            if (i.proto == 0x01) return Role::Keyboard;
            if (i.proto == 0x02) return Role::Pointer;
            return Role::Input;
        case 0x06: return Role::Phone;
        case 0x07: return Role::Printer;
        case 0x08: return Role::Storage;
        case 0x09: return Role::Hub;
        case 0x0A: return Role::Other;       // the data half of a communications function
        case 0x0B: return Role::SmartCard;
        case 0x0E: return Role::Camera;
        case 0xE0:
            if (i.sub == 0x01 && i.proto == 0x01) return Role::Bluetooth;
            if (i.sub == 0x01 && i.proto == 0x03) return Role::Network;   // RNDIS
            return Role::Other;
        case 0xEF:
            if (i.sub == 0x04 && i.proto == 0x01) return Role::Network;   // RNDIS over Ethernet
            return Role::Other;
        case 0xFE:
            if (i.sub == 0x01) return Role::Firmware;
            return Role::Other;
        case 0xFF: return Role::Opaque;
        default: return Role::Other;
    }
}

std::string class_name(const Interface& i) {
    switch (i.cls) {
        case 0x01: return "Audio";
        case 0x02:
            if (i.sub == 0x02) return "Serial (CDC ACM)";
            if (i.sub == 0x06) return "Network (CDC ECM)";
            if (i.sub == 0x0D) return "Network (CDC NCM)";
            if (i.sub == 0x0E) return "Network (MBIM)";
            if (i.sub == 0x0C) return "Network (CDC EEM)";
            return "Communications";
        case 0x03:
            if (i.proto == 0x01) return "HID keyboard";
            if (i.proto == 0x02) return "HID mouse";
            return "HID, kind not stated";
        case 0x05: return "Physical";
        case 0x06: return "Still image (PTP or MTP)";
        case 0x07: return "Printer";
        case 0x08: return "Mass storage";
        case 0x09: return "Hub";
        case 0x0A: return "Communications data";
        case 0x0B: return "Smart card";
        case 0x0D: return "Content security";
        case 0x0E: return "Video";
        case 0x0F: return "Personal healthcare";
        case 0x10: return "Audio/video";
        case 0x11: return "Billboard";
        case 0xDC: return "Diagnostic";
        case 0xE0:
            if (i.sub == 0x01 && i.proto == 0x01) return "Bluetooth";
            if (i.sub == 0x01 && i.proto == 0x03) return "Network (RNDIS)";
            return "Wireless controller";
        case 0xEF:
            if (i.sub == 0x04 && i.proto == 0x01) return "Network (RNDIS)";
            return "Miscellaneous";
        case 0xFE:
            if (i.sub == 0x01) return "Firmware update (DFU)";
            return "Application specific";
        case 0xFF: return "Vendor specific";
        default: {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "Class 0x%02X", i.cls);
            return buf;
        }
    }
}

const char* role_tag(Role r) {
    switch (r) {
        case Role::Storage: return "DRIVE";
        case Role::Keyboard: return "KEYS";
        case Role::Pointer: return "MOUSE";
        case Role::Input: return "INPUT";
        case Role::Network: return "NET";
        case Role::Serial: return "SERIAL";
        case Role::Phone: return "PHONE";
        case Role::Audio: return "SOUND";
        case Role::Camera: return "CAMERA";
        case Role::Printer: return "PRINT";
        case Role::Hub: return "HUB";
        case Role::Bluetooth: return "BT";
        case Role::SmartCard: return "CARD";
        case Role::Firmware: return "DFU";
        case Role::Opaque: return "CUSTOM";
        default: return "OTHER";
    }
}

const char* role_noun(Role r) {
    switch (r) {
        case Role::Storage: return "a drive";
        case Role::Keyboard: return "a keyboard";
        case Role::Pointer: return "a mouse";
        case Role::Input: return "an input device";
        case Role::Network: return "a network adapter";
        case Role::Serial: return "a serial line";
        case Role::Phone: return "a phone or camera";
        case Role::Audio: return "a sound device";
        case Role::Camera: return "a camera";
        case Role::Printer: return "a printer";
        case Role::Hub: return "a hub";
        case Role::Bluetooth: return "a Bluetooth radio";
        case Role::SmartCard: return "a card reader";
        case Role::Firmware: return "a firmware updater";
        case Role::Opaque: return "something that needs its own driver";
        default: return "something else";
    }
}

std::vector<Role> roles_of(const Device& d) {
    std::vector<Role> out;
    bool other = false;
    for (const Interface* i : d.active_interfaces()) {
        const Role r = role_of(*i);
        if (r == Role::Other) {
            // The data half of a function already counted adds nothing.
            other = other || i->cls != 0x0A;
            continue;
        }
        if (std::find(out.begin(), out.end(), r) == out.end()) {
            out.push_back(r);
        }
    }
    if (out.empty() && d.cls == 0x09) {
        out.push_back(Role::Hub);
    }
    if (other || (out.empty() && d.valid)) {
        out.push_back(Role::Other);
    }
    // The order of the enum is the order of the sentence: what can act first.
    std::sort(out.begin(), out.end(), [](Role a, Role b) {
        auto rank = [](Role r) {
            switch (r) {
                case Role::Keyboard: return 0;
                case Role::Input: return 1;
                case Role::Pointer: return 2;
                case Role::Network: return 3;
                case Role::Storage: return 4;
                case Role::Serial: return 5;
                case Role::Opaque: return 14;
                case Role::Other: return 15;
                default: return 6 + static_cast<int>(r) % 8;
            }
        };
        return rank(a) < rank(b);
    });
    return out;
}

std::string roles_sentence(const std::vector<Role>& roles) {
    if (roles.empty()) {
        return "nothing it could describe";
    }
    std::string s;
    for (std::size_t k = 0; k < roles.size(); ++k) {
        if (k > 0) {
            s += k + 1 == roles.size() ? " and " : ", ";
        }
        s += role_noun(roles[k]);
    }
    return s;
}

bool has(const std::vector<Role>& roles, Role r) {
    return std::find(roles.begin(), roles.end(), r) != roles.end();
}

namespace {
struct Vendor {
    uint16_t vid;
    const char* name;
    int kind;   // 0 a maker of products, 1 a maker of boards for building devices, 2 a number many hobby projects share
};
// Registrations from the USB-IF list as carried by usb.ids. Kept short on
// purpose: only makers this app has a reason to name. Sorted by number.
constexpr Vendor kVendors[] = {
    {0x03EB, "Atmel", 0},
    {0x03F0, "HP", 0},
    {0x0403, "FTDI", 0},
    {0x045E, "Microsoft", 0},
    {0x046D, "Logitech", 0},
    {0x0483, "STMicroelectronics", 0},
    {0x04D8, "Microchip", 0},
    {0x04E8, "Samsung", 0},
    {0x054C, "Sony", 0},
    {0x05AC, "Apple", 0},
    {0x05E3, "Genesys Logic", 0},
    {0x067B, "Prolific", 0},
    {0x0781, "SanDisk", 0},
    {0x090C, "Silicon Motion", 0},
    {0x0930, "Toshiba", 0},
    {0x0951, "Kingston", 0},
    {0x0B95, "ASIX", 0},
    {0x0BDA, "Realtek", 0},
    {0x0E8D, "MediaTek", 0},
    {0x1058, "Western Digital", 0},
    {0x10C4, "Silicon Labs", 0},
    {0x1209, "pid.codes", 2},
    {0x12D1, "Huawei", 0},
    {0x154B, "PNY", 0},
    {0x16C0, "Van Ooijen", 2},
    {0x16D0, "MCS", 2},
    {0x17EF, "Lenovo", 0},
    {0x18D1, "Google", 0},
    {0x1A40, "Terminus", 0},
    {0x1A86, "QinHeng", 0},
    {0x1B4F, "SparkFun", 1},
    {0x1D6B, "Linux Foundation", 0},
    {0x2341, "Arduino", 1},
    {0x239A, "Adafruit", 1},
    {0x2717, "Xiaomi", 0},
    {0x2886, "Seeed", 1},
    {0x2A03, "Arduino", 1},
    {0x2E8A, "Raspberry Pi", 1},
    {0x303A, "Espressif", 1},
    {0x413C, "Dell", 0},
    {0x8087, "Intel", 0},
    {0x8564, "Transcend", 0},
};
const Vendor* find_vendor(uint16_t vid) {
    for (const Vendor& v : kVendors) {
        if (v.vid == vid) {
            return &v;
        }
    }
    return nullptr;
}
} // namespace

const char* vendor_name(uint16_t vid) {
    const Vendor* v = find_vendor(vid);
    return v ? v->name : "";
}

bool maker_board_vendor(uint16_t vid) {
    const Vendor* v = find_vendor(vid);
    return v && v->kind != 0;
}

bool shared_vendor(uint16_t vid) {
    const Vendor* v = find_vendor(vid);
    return v && v->kind == 2;
}

} // namespace core::usb
