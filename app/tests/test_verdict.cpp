// The judgement: the grade each kind of device gets, what it is told about,
// and what the app must never say.
#include "check.h"
#include "demo.h"
#include "desc_build.h"
#include "verdict.h"

#include <algorithm>
#include <cctype>

using namespace core;
using namespace core::usb::build;

static Subject subject(std::vector<uint8_t> blob, const char* maker = "", const char* product = "") {
    Subject s;
    s.device = usb::parse(blob);
    s.manufacturer = maker;
    s.product = product;
    return s;
}
static bool titled(const Verdict& v, const char* title) {
    return std::any_of(v.findings.begin(), v.findings.end(), [&](const Finding& f) { return f.title == title; });
}
static std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
// Every sentence a verdict can put on the screen.
static std::string all_text(const Verdict& v) {
    std::string t = v.word + "\n" + v.sentence + "\n" + v.says + "\n" + v.is;
    for (const Finding& f : v.findings) t += "\n" + f.title + "\n" + f.detail;
    for (const std::string& c : v.ceilings) t += "\n" + c;
    return t;
}

int main() {
    const auto drive = device(0x0781, 0x5583, {storage()});
    {   // a drive that looks like a drive
        const Verdict v = judge(subject(drive, "SanDisk", "Ultra Fit"), Looks::Drive);
        CHECK_EQ(v.grade, 'A');
        CHECK_EQ(v.word, std::string("Nothing odd"));
        CHECK(v.findings.empty());
        CHECK(v.ceilings.size() >= 2u);   // even the best grade says what it cannot see
        CHECK(all_text(v).find("No file on it was opened") != std::string::npos);
    }
    {   // the same drive, called a cable
        const Verdict v = judge(subject(drive, "SanDisk", "Ultra Fit"), Looks::Cable);
        CHECK_EQ(v.grade, 'D');
        CHECK(titled(v, "It holds files"));
        CHECK_EQ(v.word, std::string("It holds files"));
        CHECK_EQ(v.sentence, std::string("You said a cable or charger. It is a drive."));
    }
    {   // the BadUSB shape: a drive that is also a keyboard
        const Subject s = subject(device(0x2E8A, 0x000A, {storage(), keyboard()}), "General", "USB DISK 3.0");
        const Verdict v = judge(s, Looks::Drive);
        CHECK_EQ(v.grade, 'F');
        CHECK_EQ(v.word, std::string("It can type"));
        CHECK(titled(v, "Built on a hobbyist board"));
        CHECK(v.findings.front().weight == Weight::Severe);   // heaviest first
        // Not told what it looks like: still flagged, one step down.
        const Verdict u = judge(s, Looks::NotSaid);
        CHECK_EQ(u.grade, 'D');
        CHECK(titled(u, "A keyboard and a drive in one"));
    }
    {   // an input device that does not say which kind, on a "drive"
        const Verdict v = judge(subject(device(0x090C, 0x1000, {storage(), plain_hid()})), Looks::Drive);
        CHECK_EQ(v.grade, 'F');
        CHECK(titled(v, "It is an input device"));
    }
    {   // a keyboard that looks like a keyboard
        const Verdict v = judge(subject(device(0x046D, 0xC31C, {keyboard(), plain_hid()}), "Logitech", "USB Keyboard"), Looks::Keyboard);
        CHECK_EQ(v.grade, 'A');
        // Nobody said what it was: it is still only a keyboard, and that is a note.
        const Verdict u = judge(subject(device(0x046D, 0xC31C, {keyboard()}), "Logitech", "USB Keyboard"), Looks::NotSaid);
        CHECK_EQ(u.grade, 'A');
        CHECK(titled(u, "It is a keyboard"));
    }
    {   // a cable: anything that answers is a finding
        const Verdict v = judge(subject(device(0x16C0, 0x047C, {keyboard()}), "Apple Inc.", "Keyboard"), Looks::Cable);
        CHECK_EQ(v.grade, 'F');
        CHECK(titled(v, "It can type"));
        CHECK(titled(v, "The name and the number disagree"));
        CHECK(titled(v, "A hobbyist's vendor number"));
        CHECK(v.sentence.find("You said a cable or charger. It is a keyboard.") == 0);
        const Verdict w = judge(subject(device(0x10C4, 0xEA60, {vendor()})), Looks::Cable);
        CHECK_EQ(w.grade, 'D');
        CHECK(titled(w, "This cable answers like a device"));
    }
    {   // a network adapter where none was expected
        const Verdict v = judge(subject(device(0x1D6B, 0x0104, {rndis(), cdc_data()}, 0xEF)), Looks::Cable);
        CHECK_EQ(v.grade, 'D');
        CHECK(titled(v, "It is a network adapter"));
        const Verdict u = judge(subject(device(0x0BDA, 0x8153, {rndis(), cdc_data()}, 0xEF)), Looks::Other);
        CHECK_EQ(u.grade, 'A');
    }
    {   // a real maker's name on its own number is not a mismatch
        const Verdict v = judge(subject(device(0x05AC, 0x024F, {keyboard()}), "Apple Inc.", "Magic Keyboard"), Looks::Keyboard);
        CHECK(!titled(v, "The name and the number disagree"));
        CHECK_EQ(v.grade, 'A');
    }
    {   // it came back as something else
        Subject s = subject(device(0x090C, 0x1000, {storage(), plain_hid()}));
        s.changed = true;
        s.earlier_roles = {usb::Role::Storage};
        const Verdict v = judge(s, Looks::NotSaid);
        CHECK_EQ(v.grade, 'F');
        CHECK_EQ(v.word, std::string("It changed after it was plugged in"));
        // A change that adds no way to act is one step down.
        Subject t = subject(drive);
        t.changed = true;
        t.earlier_roles = {usb::Role::Storage, usb::Role::Opaque};
        CHECK_EQ(judge(t, Looks::Drive).grade, 'D');
    }
    {   // a broken description is a finding of its own
        auto blob = drive;
        blob[18 + 2] = 0xFF;
        const Verdict v = judge(subject(blob), Looks::Drive);
        CHECK_EQ(v.grade, 'D');
        CHECK(titled(v, "Its description is broken"));
        CHECK_EQ(v.word, std::string("Its description is broken"));
        // A drive that looks like a drive: no "you said", there is no mismatch.
        CHECK(v.sentence.find("You said") == std::string::npos);
        const Verdict n = judge(Subject{}, Looks::Drive);
        CHECK_EQ(n.grade, 'F');
        CHECK(!n.ceilings.empty());
    }
    {   // one soft finding is B, two are C
        const Verdict b = judge(subject(device(0x0781, 0x5583, {storage(), vendor()}), "SanDisk", "Ultra"), Looks::Drive);
        CHECK_EQ(b.grade, 'B');
        const Verdict c = judge(subject(device(0x2E8A, 0x0003, {storage(), vendor()}), "RPI", "RP2"), Looks::Drive);
        CHECK_EQ(c.grade, 'C');
    }
    {   // live on this device
        Subject s = subject(device(0x046D, 0xC31C, {keyboard()}), "Logitech", "USB Keyboard");
        s.drivers = {"usbhid"};
        CHECK(titled(judge(s, Looks::Keyboard), "It is live on this Cardputer"));
        CHECK_EQ(judge(s, Looks::Keyboard).grade, 'A');
    }

    // --- the words. Across every demo device and every answer to "what does
    // it look like", no verdict says a device is safe, clean or trusted, every
    // one says what it cannot see, and nothing overflows a line.
    {
        int verdicts = 0;
        for (const demo::Scene& scene : demo::scenes()) {
            for (const auto& stage : scene.stages) {
                if (!stage.present) continue;
                for (Looks looks : {Looks::NotSaid, Looks::Drive, Looks::Cable, Looks::Keyboard, Looks::Other}) {
                    Subject s;
                    s.device = usb::parse(stage.device.blob);
                    s.manufacturer = stage.device.manufacturer;
                    s.product = stage.device.product;
                    s.drivers = stage.device.drivers;
                    const Verdict v = judge(s, looks);
                    ++verdicts;
                    const std::string t = lower(all_text(v));
                    for (const char* banned : {"safe", "clean", "trusted", "secure", "harmless", "malware", "virus", "guarantee"}) {
                        if (t.find(banned) != std::string::npos && std::string(banned) != "trusted") {
                            ++g_failures;
                            std::printf("  FAIL a verdict says \"%s\": %s\n", banned, scene.title);
                        }
                        ++g_checks;
                    }
                    // "after it is trusted" is the one allowed use: it is the warning itself.
                    CHECK(t.find("is trusted.") != std::string::npos || t.find("trusted") == std::string::npos);
                    CHECK(!v.ceilings.empty());
                    CHECK(v.grade == 'A' || v.grade == 'B' || v.grade == 'C' || v.grade == 'D' || v.grade == 'F');
                    CHECK(v.grade == 'A' || !v.findings.empty());
                    CHECK(v.word.size() <= 36u);
                    for (const Finding& f : v.findings) {
                        CHECK(f.title.size() <= 36u);
                        CHECK(!f.detail.empty());
                    }
                }
            }
        }
        std::printf("  words: %d verdicts read\n", verdicts);
    }
    {   // the demo devices get the grades the demo promises
        auto grade_of = [](const char* title, Looks looks) {
            for (const demo::Scene& sc : demo::scenes()) {
                if (std::string(sc.title) == title) {
                    const auto& d = sc.stages.back().device;
                    Subject s;
                    s.device = usb::parse(d.blob);
                    s.manufacturer = d.manufacturer;
                    s.product = d.product;
                    return judge(s, looks).grade;
                }
            }
            return '?';
        };
        CHECK_EQ(grade_of("A plain flash drive", Looks::Drive), 'A');
        CHECK_EQ(grade_of("A drive that types", Looks::Drive), 'F');
        CHECK_EQ(grade_of("A cable that types", Looks::Cable), 'F');
        CHECK_EQ(grade_of("A charger that is a network", Looks::Cable), 'D');
        CHECK_EQ(grade_of("An ordinary keyboard", Looks::Keyboard), 'A');
        CHECK_EQ(grade_of("A phone", Looks::Other), 'A');
        CHECK_EQ(grade_of("A broken description", Looks::Drive), 'D');
    }

    // --- a device's own strings are input from the thing being inspected
    CHECK_EQ(clean_text("  SanDisk \n"), std::string("SanDisk"));
    CHECK_EQ(clean_text("a\x1b[31mb\x07" "c"), std::string("a[31mbc"));
    CHECK_EQ(clean_text("Ultra   Fit\t3.0"), std::string("Ultra Fit 3.0"));
    CHECK_EQ(clean_text(std::string(500, 'A')).size(), 48u);
    CHECK_EQ(clean_text("caf\xC3\xA9"), std::string("caf\xC3\xA9"));
    CHECK_EQ(clean_text("bad\xFF\xFE" "end"), std::string("badend"));
    CHECK_EQ(clean_text("cut\xE2\x82"), std::string("cut"));            // a character cut in half
    CHECK_EQ(clean_text("x\xC2\x9By"), std::string("xy"));              // a C1 control character
    CHECK_EQ(clean_text(std::string("a\0b", 3)), std::string("ab"));
    {   // never cut in the middle of a character
        const std::string s = clean_text(std::string(47, 'a') + "\xC3\xA9", 48);
        CHECK_EQ(s.size(), 47u);
    }
    return finish("verdict");
}
