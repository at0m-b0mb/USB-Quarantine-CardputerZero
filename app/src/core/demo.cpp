#include "demo.h"

#include "desc_build.h"

namespace core::demo {

namespace {

using namespace usb::build;

usb::Attached make(std::vector<uint8_t> blob, const char* maker, const char* product, const char* serial,
                   std::vector<std::string> drivers) {
    usb::Attached a;
    a.port = "1-1.2";
    a.blob = std::move(blob);
    a.manufacturer = maker;
    a.product = product;
    a.serial = serial;
    a.speed = "480";
    a.drivers = std::move(drivers);
    return a;
}

std::vector<Scene> build_scenes() {
    std::vector<Scene> s;
    const auto drive = make(device(0x0781, 0x5583, {storage()}), "SanDisk", "Ultra Fit", "4C5300011906", {"usb-storage"});
    s.push_back({"A plain flash drive", Looks::Drive, {{0, true, drive}}});

    s.push_back({"A drive that types", Looks::Drive,
                 {{0, true, make(device(0x2E8A, 0x000A, {storage(), keyboard()}), "General", "USB DISK 3.0", "",
                                 {"usb-storage", "usbhid"})}}});

    s.push_back({"A cable that types", Looks::Cable,
                 {{0, true, make(device(0x16C0, 0x047C, {keyboard()}), "Apple Inc.", "Keyboard", "", {"usbhid"})}}});

    s.push_back({"A charger that is a network", Looks::Cable,
                 {{0, true, make(device(0x1D6B, 0x0104, {rndis(), cdc_data()}, 0xEF), "Linux", "Ethernet Gadget", "",
                                 {"rndis_host"})}}});

    // A drive for three seconds, gone for half a second, then back as a
    // drive and a keyboard: the trick that gets past a first look.
    Scene sw{"It changes after three seconds", Looks::Drive, {}};
    sw.stages.push_back({3000, true, make(device(0x090C, 0x1000, {storage()}), "Generic", "Mass Storage", "", {"usb-storage"})});
    sw.stages.push_back({3600, false, {}});
    sw.stages.push_back({0, true, make(device(0x090C, 0x1000, {storage(), plain_hid()}), "Generic", "Mass Storage", "",
                                       {"usb-storage", "usbhid"})});
    s.push_back(std::move(sw));

    s.push_back({"An ordinary keyboard", Looks::Keyboard,
                 {{0, true, make(device(0x046D, 0xC31C, {keyboard(), plain_hid()}), "Logitech", "USB Keyboard", "", {"usbhid"})}}});

    s.push_back({"A phone", Looks::Other,
                 {{0, true, make(device(0x18D1, 0x4EE1, {still_image()}), "Google", "Pixel", "8A2X0DEMO", {})}}});

    // A description whose own length field promises more than it sent.
    auto broken = device(0x0000, 0x0000, {storage()});
    broken[18 + 2] = 0xFF;
    s.push_back({"A broken description", Looks::Drive, {{0, true, make(std::move(broken), "", "USB2.0-Device", "", {})}}});
    return s;
}

} // namespace

const std::vector<Scene>& scenes() {
    static const std::vector<Scene> all = build_scenes();
    return all;
}

std::vector<usb::Attached> at(const Scene& scene, int elapsed_ms) {
    for (std::size_t i = 0; i < scene.stages.size(); ++i) {
        const auto& st = scene.stages[i];
        const bool last = i + 1 == scene.stages.size();
        if (last || elapsed_ms < st.until_ms) {
            return st.present ? std::vector<usb::Attached>{st.device} : std::vector<usb::Attached>{};
        }
    }
    return {};
}

} // namespace core::demo
