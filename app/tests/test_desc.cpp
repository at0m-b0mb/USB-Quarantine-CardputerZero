// The descriptor parser, against well-formed devices and against the ways a
// hostile one can lie about lengths and counts.
#include "check.h"
#include "desc_build.h"
#include "usb_desc.h"
#include "usb_roles.h"

#include <cstdlib>

using namespace core::usb;
using namespace core::usb::build;

static uint32_t g_seed = 12345;
static uint32_t rnd() {
    g_seed = g_seed * 1664525u + 1013904223u;
    return g_seed >> 8;
}

int main() {
    {   // a plain drive
        const auto blob = device(0x0781, 0x5583, {storage()});
        const Device d = parse(blob);
        CHECK(d.valid);
        CHECK_EQ(d.vid, 0x0781);
        CHECK_EQ(d.pid, 0x5583);
        CHECK_EQ(d.configs.size(), 1u);
        CHECK_EQ(d.configs[0].interfaces.size(), 1u);
        CHECK_EQ(d.configs[0].interfaces[0].cls, 0x08);
        CHECK_EQ(d.configs[0].interfaces[0].endpoints.size(), 2u);
        CHECK(d.configs[0].interfaces[0].endpoints[0].in());
        CHECK_EQ(d.configs[0].interfaces[0].endpoints[0].type(), 2);
        CHECK_EQ(d.configs[0].interfaces[0].endpoints[0].max_packet, 512);
        CHECK(d.problems.empty());
        CHECK_EQ(d.max_power_ma(), 100);
        CHECK_EQ(roles_of(d).size(), 1u);
        CHECK(roles_of(d)[0] == Role::Storage);
    }
    {   // SuperSpeed counts power in 8 mA units
        const Device d = parse(device(0x0781, 0x5583, {storage()}, 0, 112, 0x0320));
        CHECK_EQ(d.max_power_ma(), 896);
    }
    {   // a keyboard carries a HID descriptor with its report length
        const Device d = parse(device(0x046D, 0xC31C, {keyboard(), plain_hid()}));
        CHECK_EQ(d.configs[0].interfaces.size(), 2u);
        CHECK(d.configs[0].interfaces[0].hid.present);
        CHECK_EQ(d.configs[0].interfaces[0].hid.report_length, 63);
        CHECK(role_of(d.configs[0].interfaces[0]) == Role::Keyboard);
        CHECK(role_of(d.configs[0].interfaces[1]) == Role::Input);
        CHECK(d.problems.empty());
    }
    {   // roles: what can act comes first, data halves are folded away
        const Device d = parse(device(0x1D6B, 0x0104, {rndis(), cdc_data(), storage(), keyboard()}, 0xEF));
        const auto r = roles_of(d);
        CHECK_EQ(r.size(), 3u);
        CHECK(r[0] == Role::Keyboard);
        CHECK(r[1] == Role::Network);
        CHECK(r[2] == Role::Storage);
        CHECK_EQ(roles_sentence(r), std::string("a keyboard, a network adapter and a drive"));
    }
    {   // class names never come back empty
        for (int cls = 0; cls < 256; ++cls) {
            Interface i;
            i.cls = static_cast<uint8_t>(cls);
            CHECK(!class_name(i).empty());
        }
        CHECK_EQ(std::string(vendor_name(0x05AC)), std::string("Apple"));
        CHECK_EQ(std::string(vendor_name(0xABCD)), std::string(""));
        CHECK(maker_board_vendor(0x2E8A));
        CHECK(!maker_board_vendor(0x0781));
    }

    // --- nothing, and not a device
    CHECK(!parse(nullptr, 0).valid);
    {
        std::vector<uint8_t> tiny(17, 0);
        CHECK(!parse(tiny).valid);
        auto blob = device(0x0781, 0x5583, {storage()});
        blob[1] = 0x02;   // not a device descriptor
        CHECK(!parse(blob).valid);
    }
    {   // only the device descriptor: valid, and it says so
        auto blob = device(0x0781, 0x5583, {storage()});
        blob.resize(18);
        const Device d = parse(blob);
        CHECK(d.valid);
        CHECK(d.configs.empty());
        CHECK(!d.problems.empty());
    }

    // --- lies about length
    {   // total length promises more than was sent
        auto blob = device(0x0781, 0x5583, {storage()});
        blob[18 + 2] = 0xFF;
        blob[18 + 3] = 0xFF;
        const Device d = parse(blob);
        CHECK(d.valid);
        CHECK_EQ(d.configs.size(), 1u);
        CHECK_EQ(d.configs[0].interfaces.size(), 1u);   // what was there is still read
        CHECK(!d.problems.empty());
    }
    {   // a descriptor of length zero would loop for ever
        auto blob = device(0x0781, 0x5583, {storage()});
        blob[18 + 9] = 0;
        const Device d = parse(blob);
        CHECK(d.valid);
        CHECK(!d.problems.empty());
    }
    {   // a descriptor that runs off the end
        auto blob = device(0x0781, 0x5583, {storage()});
        blob[blob.size() - 7] = 200;
        const Device d = parse(blob);
        CHECK(!d.problems.empty());
    }
    {   // a HID descriptor that claims 255 sub-descriptors in nine bytes
        auto blob = device(0x046D, 0xC31C, {keyboard()});
        blob[18 + 9 + 9 + 5] = 255;
        const Device d = parse(blob);
        CHECK(d.valid);
        CHECK_EQ(d.configs[0].interfaces[0].hid.report_length, 63);
    }
    {   // hundreds of interfaces: capped, and reported
        std::vector<Iface> many(200, vendor());
        const Device d = parse(device(0x1234, 0x0001, many));
        CHECK(d.valid);
        CHECK(d.configs[0].interfaces.size() <= kMaxInterfaces);
        CHECK(!d.problems.empty());
    }
    {   // an endpoint before any interface
        std::vector<uint8_t> blob = device(0x1234, 0x0001, {});
        const std::vector<uint8_t> ep = {7, 0x05, 0x81, 2, 0, 2, 0};
        blob.insert(blob.end(), ep.begin(), ep.end());
        blob[18 + 2] = static_cast<uint8_t>(9 + 7);
        const Device d = parse(blob);
        CHECK(!d.problems.empty());
    }
    {   // more than the blob cap is cut, not read
        std::vector<uint8_t> blob = device(0x0781, 0x5583, {storage()});
        blob.resize(200000, 0x00);
        const Device d = parse(blob);
        CHECK(d.valid);
    }
    {   // the count it declares against the count it describes
        auto blob = device(0x0781, 0x5583, {storage()});
        blob[18 + 4] = 3;
        const Device d = parse(blob);
        CHECK(!d.problems.empty());
    }

    // --- fingerprints
    CHECK(fingerprint(device(0x0781, 0x5583, {storage()})) == fingerprint(device(0x0781, 0x5583, {storage()})));
    CHECK(fingerprint(device(0x0781, 0x5583, {storage()})) != fingerprint(device(0x0781, 0x5583, {storage(), keyboard()})));

    // --- noise: every mutation parses to something bounded, and returns.
    // Run under AddressSanitizer by run-tests.sh, which is what makes it a test.
    {
        const std::vector<std::vector<uint8_t>> seeds = {
            device(0x0781, 0x5583, {storage()}),
            device(0x046D, 0xC31C, {keyboard(), plain_hid(), mouse()}),
            device(0x1D6B, 0x0104, {rndis(), cdc_data(), storage(), keyboard(), serial(), vendor(), hub()}, 0xEF),
        };
        const int rounds = std::getenv("FUZZ_ROUNDS") ? std::atoi(std::getenv("FUZZ_ROUNDS")) : 200000;
        std::size_t most_interfaces = 0;
        for (int n = 0; n < rounds; ++n) {
            std::vector<uint8_t> b = seeds[rnd() % seeds.size()];
            const int edits = 1 + static_cast<int>(rnd() % 6);
            for (int e = 0; e < edits; ++e) {
                switch (rnd() % 5) {
                    case 0: b[rnd() % b.size()] = static_cast<uint8_t>(rnd()); break;
                    case 1: b.resize(rnd() % (b.size() + 1)); break;
                    case 2: b.insert(b.begin() + static_cast<long>(rnd() % (b.size() + 1)), static_cast<uint8_t>(rnd())); break;
                    case 3: b.insert(b.end(), b.begin(), b.end()); break;
                    default: if (b.size() > 18) b[18 + rnd() % (b.size() - 18)] = static_cast<uint8_t>(rnd() % 3 ? 0xFF : 0x00); break;
                }
                if (b.empty()) {
                    b.push_back(static_cast<uint8_t>(rnd()));
                }
            }
            const Device d = parse(b);
            CHECK(d.configs.size() <= kMaxConfigs);
            CHECK(d.problems.size() <= kMaxProblems);
            for (const Config& c : d.configs) {
                most_interfaces = c.interfaces.size() > most_interfaces ? c.interfaces.size() : most_interfaces;
                CHECK(c.interfaces.size() <= kMaxInterfaces);
                for (const Interface& i : c.interfaces) {
                    CHECK(i.endpoints.size() <= kMaxEndpoints);
                    (void)class_name(i);
                }
            }
            (void)roles_sentence(roles_of(d));
            (void)d.max_power_ma();
        }
        std::printf("  fuzz: %d mutated descriptions, most interfaces in one %zu\n", rounds, most_interfaces);
    }
    return finish("desc");
}
