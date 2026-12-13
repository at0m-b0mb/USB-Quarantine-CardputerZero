#include "usb_desc.h"

#include <algorithm>

namespace core::usb {

namespace {

constexpr uint8_t kTypeDevice = 0x01;
constexpr uint8_t kTypeConfig = 0x02;
constexpr uint8_t kTypeInterface = 0x04;
constexpr uint8_t kTypeEndpoint = 0x05;
constexpr uint8_t kTypeHid = 0x21;
constexpr uint8_t kTypeHidReport = 0x22;
constexpr uint8_t kClassHid = 0x03;

uint16_t le16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

void problem(Device& d, const char* what) {
    if (d.problems.size() < kMaxProblems &&
        std::find(d.problems.begin(), d.problems.end(), what) == d.problems.end()) {
        d.problems.emplace_back(what);
    }
}

// One configuration: `size` bytes starting at its 9-byte header. Everything
// inside is walked by each descriptor's own length byte, never past `size`.
void parse_config(Device& d, const uint8_t* p, std::size_t size) {
    Config cfg;
    cfg.declared_interfaces = p[4];
    cfg.value = p[5];
    cfg.attributes = p[7];
    cfg.max_power_units = p[8];

    Interface* current = nullptr;
    std::size_t at = p[0];   // skip the header by its own length (checked by the caller)
    while (at + 2 <= size) {
        const uint8_t len = p[at];
        const uint8_t type = p[at + 1];
        if (len < 2) {
            problem(d, "a descriptor gives its own length as less than two bytes");
            break;
        }
        if (at + len > size) {
            problem(d, "a descriptor runs past the end of what the device sent");
            break;
        }
        const uint8_t* b = p + at;
        if (type == kTypeInterface && len >= 9) {
            if (cfg.interfaces.size() >= kMaxInterfaces) {
                problem(d, "more interfaces than any real device has; the rest were not read");
                break;
            }
            Interface i;
            i.number = b[2];
            i.alternate = b[3];
            i.cls = b[5];
            i.sub = b[6];
            i.proto = b[7];
            cfg.interfaces.push_back(std::move(i));
            current = &cfg.interfaces.back();
        } else if (type == kTypeEndpoint && len >= 7) {
            if (!current) {
                problem(d, "an endpoint appears before any interface");
            } else if (current->endpoints.size() >= kMaxEndpoints) {
                problem(d, "more endpoints than an interface can have; the rest were not read");
            } else {
                Endpoint e;
                e.address = b[2];
                e.attributes = b[3];
                e.max_packet = le16(b + 4);
                e.interval = b[6];
                current->endpoints.push_back(e);
            }
        } else if (type == kTypeHid && len >= 6 && current && current->cls == kClassHid) {
            current->hid.present = true;
            current->hid.country = b[4];
            // bNumDescriptors pairs of (type, length) follow; only as many as
            // this descriptor's own length has room for are read.
            const std::size_t pairs = std::min<std::size_t>(b[5], (len - 6u) / 3u);
            for (std::size_t k = 0; k < pairs; ++k) {
                const uint8_t* q = b + 6 + 3 * k;
                if (q[0] == kTypeHidReport) {
                    current->hid.report_length = le16(q + 1);
                    break;
                }
            }
        } else if (type == kTypeConfig || type == kTypeDevice) {
            problem(d, "a second header sits inside one configuration");
        }
        at += len;
    }
    if (at < size && d.problems.empty()) {
        problem(d, "stray bytes follow the last descriptor");
    }
    d.configs.push_back(std::move(cfg));
}

} // namespace

Device parse(const uint8_t* data, std::size_t size) {
    Device d;
    if (!data || size < 18 || data[0] < 18 || data[1] != kTypeDevice) {
        return d;
    }
    size = std::min(size, kMaxBlobBytes);
    d.valid = true;
    d.bcd_usb = le16(data + 2);
    d.cls = data[4];
    d.sub = data[5];
    d.proto = data[6];
    d.vid = le16(data + 8);
    d.pid = le16(data + 10);
    d.bcd_device = le16(data + 12);
    d.declared_configs = data[17];

    std::size_t at = 18;   // the kernel stores exactly 18 bytes of device descriptor
    while (at + 9 <= size && d.configs.size() < kMaxConfigs) {
        const uint8_t* p = data + at;
        if (p[0] < 9 || p[1] != kTypeConfig) {
            problem(d, "what follows the device descriptor is not a configuration");
            break;
        }
        std::size_t total = le16(p + 2);
        if (total < 9) {
            problem(d, "a configuration gives its total length as less than its own header");
            break;
        }
        if (at + total > size) {
            problem(d, "a configuration claims more bytes than the device sent");
            total = size - at;
        }
        parse_config(d, p, total);
        at += total;
    }
    if (d.configs.empty()) {
        problem(d, "no configuration could be read");
    } else if (d.declared_configs != 0 && d.configs.size() < d.declared_configs &&
               d.configs.size() < kMaxConfigs && d.problems.empty()) {
        // The kernel keeps only the configurations it managed to read.
        problem(d, "it declares more configurations than could be read");
    }
    for (const Config& c : d.configs) {
        std::size_t distinct = 0;
        uint8_t seen[32] = {0};
        for (const Interface& i : c.interfaces) {
            if (!(seen[i.number / 8] & (1u << (i.number % 8)))) {
                seen[i.number / 8] |= static_cast<uint8_t>(1u << (i.number % 8));
                ++distinct;
            }
        }
        if (distinct != c.declared_interfaces && d.problems.empty()) {
            problem(d, "the number of interfaces it declares is not the number it describes");
        }
    }
    return d;
}

int Device::max_power_ma() const {
    if (configs.empty()) {
        return 0;
    }
    return configs.front().max_power_units * (bcd_usb >= 0x0300 ? 8 : 2);
}

std::vector<const Interface*> Device::active_interfaces() const {
    std::vector<const Interface*> out;
    if (configs.empty()) {
        return out;
    }
    for (const Interface& i : configs.front().interfaces) {
        if (i.alternate == 0) {
            out.push_back(&i);
        }
    }
    return out;
}

uint64_t fingerprint(const std::vector<uint8_t>& blob) {
    uint64_t h = 1469598103934665603ull;
    for (uint8_t b : blob) {
        h ^= b;
        h *= 1099511628211ull;
    }
    return h;
}

} // namespace core::usb
