// The camera's reading of what a thing looks like, and the small model that
// learns it from pictures the owner takes.
#include "camera.h"
#include "check.h"
#include "look.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>

using namespace core;
using namespace core::look;

namespace {

uint32_t g_seed = 1;
int rnd(int span) {
    g_seed = g_seed * 1664525u + 1013904223u;
    return static_cast<int>((g_seed >> 16) % static_cast<uint32_t>(span));
}

// A made-up picture: a plain background with one rectangle on it.
cam::Frame scene(int back, int x, int y, int w, int h, int r, int g, int b, int noise = 4) {
    cam::Frame f;
    f.width = cam::kWidth;
    f.height = cam::kHeight;
    f.rgb.assign(static_cast<std::size_t>(f.width) * f.height * 3, 0);
    for (int py = 0; py < f.height; ++py) {
        for (int px = 0; px < f.width; ++px) {
            const bool on = px >= x && px < x + w && py >= y && py < y + h;
            const int base_r = on ? r : back, base_g = on ? g : back, base_b = on ? b : back;
            const std::size_t i = (static_cast<std::size_t>(py) * f.width + px) * 3;
            auto jitter = [&](int v) {
                const int out = v + (noise ? rnd(noise * 2) - noise : 0);
                return static_cast<uint8_t>(out < 0 ? 0 : (out > 255 ? 255 : out));
            };
            f.rgb[i] = jitter(base_r);
            f.rgb[i + 1] = jitter(base_g);
            f.rgb[i + 2] = jitter(base_b);
        }
    }
    return f;
}

// Something a flash drive might look like: a short, pale, blocky thing.
cam::Frame drive_like(int n) { return scene(30, 50 + n, 44 + n / 2, 56, 26, 205, 200, 190); }
// A cable: long, thin, dark, running across the frame.
cam::Frame cable_like(int n) { return scene(220, 8, 56 + n, 144, 7, 35, 35, 40); }
// A keyboard: fills most of the frame, dark, busy.
cam::Frame keyboard_like(int n) { return scene(235, 4 + n, 10, 150, 96, 60, 60, 65); }

} // namespace

int main() {
    // --- a frame knows whether it is a frame at all
    {
        cam::Frame empty;
        CHECK(!empty.ok());
        CHECK_EQ(empty.brightness(), 0);
        cam::Frame f = scene(0, 0, 0, 0, 0, 0, 0, 0, 0);
        CHECK(f.ok());
        CHECK_EQ(f.brightness(), 0);          // a frame of nothing: the usual failure
        cam::Frame white = scene(255, 0, 0, 0, 0, 0, 0, 0, 0);
        CHECK(white.brightness() > 250);
    }

    // --- the sixteen numbers
    {
        const Features d = features_of(drive_like(0));
        const Features c = features_of(cable_like(0));
        for (const Features* f : {&d, &c}) {
            for (int i = 0; i < kFeatures; ++i) {
                ++g_checks;
                if (!((*f)[i] >= 0.f && (*f)[i] <= 1.f)) {
                    ++g_failures;
                    std::printf("  FAIL feature %d out of range: %f\n", i, static_cast<double>((*f)[i]));
                }
            }
        }
        // A pale blocky thing and a long dark line do not read alike.
        float apart = 0;
        for (int i = 0; i < kFeatures; ++i) {
            apart += (d[i] - c[i]) * (d[i] - c[i]);
        }
        CHECK(apart > 0.05f);
        // The same thing, photographed twice, reads nearly the same.
        const Features d2 = features_of(drive_like(1));
        float same = 0;
        for (int i = 0; i < kFeatures; ++i) {
            same += (d[i] - d2[i]) * (d[i] - d2[i]);
        }
        CHECK(same < apart);
        // The long thin one is wider than it is tall; the drive is not.
        CHECK(c[7] > d[7]);
        // An empty frame gives numbers, not a crash.
        const Features none = features_of(cam::Frame{});
        CHECK_EQ(none[0], 0.f);
    }

    // --- it says it cannot tell until it has been taught
    {
        Model m;
        CHECK(m.empty());
        CHECK_EQ(m.examples(), 0);
        const Guess g = m.guess(features_of(drive_like(0)));
        CHECK(g.what == Looks::NotSaid);
        CHECK(!g.sure);
        CHECK_EQ(g.confidence, 0);
        CHECK(!g.why.empty());
    }
    {   // with one kind taught it is never sure: there is nothing to choose between
        Model m;
        m.teach(Looks::Drive, features_of(drive_like(0)));
        m.teach(Looks::Drive, features_of(drive_like(2)));
        const Guess g = m.guess(features_of(cable_like(0)));
        CHECK(!g.sure);
        CHECK(g.why.find("one kind") != std::string::npos);
    }

    // --- taught three kinds, it tells them apart
    Model m;
    for (int n = 0; n < 4; ++n) {
        m.teach(Looks::Drive, features_of(drive_like(n)));
        m.teach(Looks::Cable, features_of(cable_like(n)));
        m.teach(Looks::Keyboard, features_of(keyboard_like(n)));
    }
    CHECK_EQ(m.examples(), 12);
    CHECK_EQ(m.taught(Looks::Drive), 4);
    CHECK_EQ(m.taught(Looks::Other), 0);
    CHECK_EQ(m.kinds().size(), 3u);
    {
        struct Case { cam::Frame f; Looks want; const char* name; };
        const Case cases[] = {
            {drive_like(9), Looks::Drive, "drive"},
            {cable_like(9), Looks::Cable, "cable"},
            {keyboard_like(9), Looks::Keyboard, "keyboard"},
        };
        for (const Case& c : cases) {
            const Guess g = m.guess(features_of(c.f));
            ++g_checks;
            if (g.what != c.want) {
                ++g_failures;
                std::printf("  FAIL a %s was read as something else\n", c.name);
            }
            ++g_checks;
            if (!g.sure) {
                ++g_failures;
                std::printf("  FAIL not sure about the %s (%d%%)\n", c.name, g.confidence);
            }
            CHECK(g.why.find("picture") != std::string::npos);
        }
    }
    {   // something it has never seen is not forced into a kind with confidence
        const Guess g = m.guess(features_of(scene(128, 70, 50, 20, 20, 255, 0, 0)));
        CHECK(g.confidence <= 100);
        CHECK(g.what != Looks::NotSaid);     // it names its nearest...
        ++g_checks;
        if (g.sure && g.confidence < kSureAt) {
            ++g_failures;
            std::printf("  FAIL sure below the bar\n");
        }
    }

    // --- it keeps what it was taught
    {
        char dir[] = "/tmp/usbq-look-XXXXXX";
        CHECK(mkdtemp(dir) != nullptr);
        const std::string path = std::string(dir) + "/looks";
        CHECK(m.save(path));
        Model back;
        CHECK(back.load(path));
        CHECK_EQ(back.examples(), m.examples());
        CHECK_EQ(back.taught(Looks::Cable), 4);
        const Guess a = m.guess(features_of(drive_like(3)));
        const Guess b = back.guess(features_of(drive_like(3)));
        CHECK(a.what == b.what);
        CHECK_EQ(a.confidence, b.confidence);

        // Nonsense in the file is refused, not half-read into a model that
        // then answers with confidence.
        const std::string bad = std::string(dir) + "/bad";
        {
            FILE* f = std::fopen(bad.c_str(), "w");
            std::fprintf(f, "something-else 9\ndrive 1 0.1\n");
            std::fclose(f);
        }
        Model junk;
        CHECK(!junk.load(bad));
        CHECK(junk.empty());
        {
            FILE* f = std::fopen(bad.c_str(), "w");
            std::fprintf(f, "usb-quarantine-looks 1\ndrive 2 9.9 9.9 9.9\n");
            std::fclose(f);
        }
        CHECK(!junk.load(bad));
        CHECK(junk.empty());
        CHECK(!junk.load("/nowhere/at/all"));
        std::remove(path.c_str());
        std::remove(bad.c_str());
        ::rmdir(dir);
    }
    {   // forgetting really forgets
        Model f = m;
        f.forget();
        CHECK(f.empty());
        CHECK(!f.guess(features_of(drive_like(0))).sure);
    }

    // --- the camera's own door: a test frame stands in for the hardware
    {
        cam::clear_test_frame();
        std::string why;
        const bool real = cam::possible(&why);
        CHECK(real || !why.empty());
        cam::set_test_frame(drive_like(0));
        CHECK(cam::possible());
        const cam::Frame f = cam::still();
        CHECK(f.ok());
        CHECK(f.brightness() > 0);
        cam::clear_test_frame();
    }
    return finish("look");
}
