// WCAG contrast for every pairing the app actually draws, in both themes.
// Checked rather than eyeballed: the eye is worst at small text on a ground it
// has been staring at, which is most of this screen.
#include "check.h"
#include "palette.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace ui::color;

static double channel(double v) {
    const double c = v / 255.0;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}
static double lum(uint32_t rgb) {
    return 0.2126 * channel((rgb >> 16) & 0xFF) + 0.7152 * channel((rgb >> 8) & 0xFF) +
           0.0722 * channel(rgb & 0xFF);
}
static double ratio(uint32_t a, uint32_t b) {
    const double x = lum(a), y = lum(b);
    return ((x > y ? x : y) + 0.05) / ((x > y ? y : x) + 0.05);
}

struct Pair {
    const char* what;
    Tone fg, bg;
    double floor;   // 4.5 text, 3.0 marks and UI edges
};

int main() {
    const std::vector<Pair> pairs = {
        // Text the app sets, on every ground it sets it on.
        {"primary on body", kTextPrimary, kBody, 4.5},
        {"primary on card (selected row)", kTextPrimary, kCard, 4.5},
        {"primary on bar (header)", kTextPrimary, kBar, 4.5},
        {"secondary on body", kTextSecondary, kBody, 4.5},
        {"secondary on card (selected row)", kTextSecondary, kCard, 4.5},
        {"secondary on bar (footer labels)", kTextSecondary, kBar, 4.5},
        {"brass on bar (DEMO)", kBrass, kBar, 4.5},
        {"brass on body (section labels, plug blocks)", kBrass, kBody, 4.5},
        {"brass on card (port in the selected row)", kBrass, kCard, 4.5},
        {"primary on button (keycap letters)", kTextPrimary, kButton, 4.5},
        // The verdict: the word in its grade's colour on that grade's tint,
        // and the sentence and the small print under it.
        {"success on its tint (A)", kSuccess, kTintGood, 4.5},
        {"brass on its tint (B, C, DEMO)", kBrass, kTintBrass, 4.5},
        {"warning on its tint (D, a part out of place)", kWarning, kTintWarn, 4.5},
        {"error on its tint (F, a part that can type)", kError, kTintBad, 4.5},
        {"primary on good tint", kTextPrimary, kTintGood, 4.5},
        {"primary on brass tint", kTextPrimary, kTintBrass, 4.5},
        {"primary on warn tint", kTextPrimary, kTintWarn, 4.5},
        {"primary on bad tint", kTextPrimary, kTintBad, 4.5},
        {"secondary on good tint (a device can lie)", kTextSecondary, kTintGood, 4.5},
        // The grade letter, set in the ground colour on the grade's colour.
        {"body on success (the letter A)", kBody, kSuccess, 4.5},
        {"body on brass (the letters B, C)", kBody, kBrass, 4.5},
        {"body on warning (the letter D)", kBody, kWarning, 4.5},
        {"body on error (the letter F)", kBody, kError, 4.5},
        // Marks: the socket, the selection bar, the finding marks, the plug.
        {"shine mark on body", kShine, kBody, 3.0},
        {"shine mark on card", kShine, kCard, 3.0},
        {"brass ring on body (soft finding, socket)", kBrass, kBody, 3.0},
        {"error mark on body (severe finding)", kError, kBody, 3.0},
        {"warning mark on body (hard finding)", kWarning, kBody, 3.0},
        {"secondary ring on body (note, plug shell)", kTextSecondary, kBody, 3.0},
        {"secondary on card (plug shell in the selected row)", kTextSecondary, kCard, 3.0},
    };
    for (int dark = 0; dark < 2; ++dark) {
        std::printf("  %s\n", dark ? "DARK (true black)" : "LIGHT (warm paper)");
        for (const auto& p : pairs) {
            const double r = ratio(pick(p.fg, dark), pick(p.bg, dark));
            const bool ok = r >= p.floor;
            std::printf("    %-52s %5.2f:1 (>= %.1f) %s\n", p.what, r, p.floor, ok ? "pass" : "FAIL");
            CHECK(ok);
        }
    }
    // True black, and nothing in the dark greys leans blue.
    CHECK_EQ(kBody.dark, 0x000000u);
    for (const Tone& t : {kCard, kBar, kButton, kBorder}) {
        const uint32_t v = t.dark;
        CHECK(((v >> 16) & 0xFF) == ((v >> 8) & 0xFF) && ((v >> 8) & 0xFF) == (v & 0xFF));
    }
    return finish("contrast");
}
