// The sysfs reader against a made-up tree, and the tracker against the
// sequences that matter: there at the start, plugged in, swapped, changed.
#include "check.h"
#include "demo.h"
#include "desc_build.h"
#include "usb_scan.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

using namespace core::usb;
using namespace core::usb::build;

static std::string g_root;

static void put(const std::string& rel, const std::string& bytes) {
    std::ofstream f(g_root + "/" + rel, std::ios::binary);
    f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}
static void put(const std::string& rel, const std::vector<uint8_t>& bytes) {
    put(rel, std::string(bytes.begin(), bytes.end()));
}
static void dir(const std::string& rel) {
    ::mkdir((g_root + "/" + rel).c_str(), 0755);
}
static Attached attached(const char* port, std::vector<uint8_t> blob) {
    Attached a;
    a.port = port;
    a.blob = std::move(blob);
    return a;
}

int main() {
    CHECK(is_port_name("1-1"));
    CHECK(is_port_name("1-1.2"));
    CHECK(is_port_name("12-3.4.5.6"));
    CHECK(!is_port_name("usb1"));
    CHECK(!is_port_name("1-1:1.0"));
    CHECK(!is_port_name("1-"));
    CHECK(!is_port_name("1x1"));
    CHECK(!is_port_name("1.1"));
    CHECK(!is_port_name("1:1"));
    CHECK(!is_port_name("1-1x"));
    CHECK(!is_port_name("1-1/../2-1"));
    CHECK(!is_port_name("-1"));
    CHECK(!is_port_name("1-1."));
    CHECK(!is_port_name("1-1..2"));
    CHECK(!is_port_name(""));
    CHECK(!is_port_name(".."));
    CHECK(!is_port_name(std::string(64, '1')));

    char tmpl[] = "/tmp/usbq-scan-XXXXXX";
    const char* made = ::mkdtemp(tmpl);
    CHECK(made != nullptr);
    if (!made) {
        return finish("scan");
    }
    g_root = made;

    // A controller, a hub on it, a drive on the hub with a driver attached, a
    // held device, and noise that must be ignored.
    dir("usb1");
    put("usb1/authorized_default", "1\n");
    put("usb1/descriptors", device(0x1D6B, 0x0002, {hub()}, 0x09));
    dir("1-1");
    put("1-1/descriptors", device(0x05E3, 0x0608, {hub()}, 0x09));
    put("1-1/product", "USB2.0 Hub\n");
    put("1-1/authorized", "1\n");
    dir("1-1.2");
    put("1-1.2/descriptors", device(0x0781, 0x5583, {storage()}));
    put("1-1.2/manufacturer", " SanDisk\x1b[2J\n");
    put("1-1.2/product", std::string(900, 'P'));
    put("1-1.2/serial", "4C53\n");
    put("1-1.2/speed", "480\n");
    put("1-1.2/authorized", "1\n");
    dir("1-1.2:1.0");
    dir("drivers");
    dir("drivers/usb-storage");
    CHECK_EQ(::symlink("../drivers/usb-storage", (g_root + "/1-1.2:1.0/driver").c_str()), 0);
    dir("1-1.3");
    put("1-1.3/descriptors", device(0x046D, 0xC31C, {keyboard()}));
    put("1-1.3/authorized", "0\n");
    dir("1-1.3:1.0");   // no driver: it is held
    dir("1-1.4");
    put("1-1.4/descriptors", std::string("short"));   // going away
    dir("1-1.5");        // no descriptors file at all
    put("stray-file", "x");

    const std::vector<Attached> found = scan(g_root);
    CHECK_EQ(found.size(), 3u);
    if (found.size() == 3) {
        CHECK_EQ(found[0].port, std::string("1-1"));
        CHECK_EQ(found[1].port, std::string("1-1.2"));
        CHECK_EQ(found[1].manufacturer, std::string("SanDisk[2J"));   // the escape byte is gone
        CHECK_EQ(found[1].product.size(), 48u);                        // cut, not read whole
        CHECK_EQ(found[1].serial, std::string("4C53"));
        CHECK_EQ(found[1].speed, std::string("480"));
        CHECK_EQ(found[1].drivers.size(), 1u);
        CHECK(found[1].drivers.size() == 1 && found[1].drivers[0] == "usb-storage");
        CHECK(!found[1].held);
        CHECK_EQ(found[2].port, std::string("1-1.3"));
        CHECK(found[2].held);
        CHECK(found[2].drivers.empty());
        CHECK(parse(found[1].blob).valid);
    }
    const Guard open = guard_state(g_root);
    CHECK(open.known);
    CHECK(!open.holding);
    put("usb1/authorized_default", "0\n");
    CHECK(guard_state(g_root).holding);
    CHECK(!guard_state(g_root + "/nowhere").known);
    CHECK(scan(g_root + "/nowhere").empty());

    // --- the tracker
    const auto drive = device(0x0781, 0x5583, {storage()});
    const auto drive_keys = device(0x0781, 0x5583, {storage(), plain_hid()});
    const auto board = device(0x05E3, 0x0608, {hub()}, 0x09);
    {   // what was there at the start is not "just plugged in"
        Tracker t;
        t.update({attached("1-1", board)}, 0);
        CHECK(t.here_at_start("1-1"));
        CHECK(t.newest() == nullptr);
        const uint64_t g0 = t.generation();
        t.update({attached("1-1", board)}, 500);
        CHECK_EQ(t.generation(), g0);              // nothing moved, nothing redrawn
        t.update({attached("1-1", board), attached("1-1.2", drive)}, 1000);
        CHECK(t.generation() > g0);
        CHECK(t.newest() != nullptr && t.newest()->port == "1-1.2");
        CHECK(!t.here_at_start("1-1.2"));
        CHECK(t.earlier("1-1.2") == nullptr);
        // unplugged
        t.update({attached("1-1", board)}, 2000);
        CHECK(t.newest() == nullptr);
        CHECK(t.find("1-1.2") == nullptr);
        // the same thing again: no change to report
        t.update({attached("1-1", board), attached("1-1.2", drive)}, 2500);
        CHECK(t.newest() != nullptr);
        CHECK(t.earlier("1-1.2") == nullptr);
    }
    {   // it left and came back as something else within the window
        Tracker t;
        t.update({}, 0);
        t.update({attached("1-1.2", drive)}, 1000);
        t.update({}, 4000);
        t.update({attached("1-1.2", drive_keys)}, 4600);
        const auto* was = t.earlier("1-1.2");
        CHECK(was != nullptr);
        CHECK(was && *was == drive);
    }
    {   // it changed between two scans without being seen to leave
        Tracker t;
        t.update({}, 0);
        t.update({attached("1-1.2", drive)}, 1000);
        t.update({attached("1-1.2", drive_keys)}, 1500);
        CHECK(t.earlier("1-1.2") != nullptr);
    }
    {   // a different stick a minute later is a different stick
        Tracker t;
        t.update({}, 0);
        t.update({attached("1-1.2", drive)}, 1000);
        t.update({}, 2000);
        t.update({attached("1-1.2", drive_keys)}, 2000 + Tracker::kSwitchWindowMs + 1);
        CHECK(t.earlier("1-1.2") == nullptr);
        CHECK(t.newest() != nullptr);
    }
    {   // something there at the start that changes is no longer part of the furniture
        Tracker t;
        t.update({attached("1-1.2", drive)}, 0);
        CHECK(t.newest() == nullptr);
        t.update({attached("1-1.2", drive_keys)}, 500);
        CHECK(t.newest() != nullptr);
        CHECK(t.earlier("1-1.2") != nullptr);
    }
    {   // the demo's switching scene, played through the tracker
        for (const core::demo::Scene& sc : core::demo::scenes()) {
            if (std::string(sc.title) != "It changes after three seconds") continue;
            Tracker t;
            t.update({}, 0);
            bool saw_plain = false, saw_change = false;
            for (int ms = 0; ms <= 6000; ms += 250) {
                t.update(core::demo::at(sc, ms), 1000 + ms);
                if (const Attached* a = t.newest()) {
                    (t.earlier(a->port) ? saw_change : saw_plain) = true;
                }
            }
            CHECK(saw_plain);
            CHECK(saw_change);
        }
    }

    std::string cmd = "rm -rf '" + g_root + "'";
    if (g_root.rfind("/tmp/usbq-scan-", 0) == 0) {
        CHECK_EQ(std::system(cmd.c_str()), 0);
    }
    return finish("scan");
}
