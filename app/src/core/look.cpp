#include "look.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>

namespace core::look {

namespace {

constexpr float kObjectCut = 0.14f;   // how far from the background a pixel must be

float clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

struct Pixel {
    float r, g, b;
};

Pixel at(const cam::Frame& f, int x, int y) {
    const std::size_t i = (static_cast<std::size_t>(y) * f.width + x) * 3;
    return {f.rgb[i] / 255.f, f.rgb[i + 1] / 255.f, f.rgb[i + 2] / 255.f};
}

float grey_of(const Pixel& p) { return 0.299f * p.r + 0.587f * p.g + 0.114f * p.b; }

float apart(const Pixel& a, const Pixel& b) {
    return (std::fabs(a.r - b.r) + std::fabs(a.g - b.g) + std::fabs(a.b - b.b)) / 3.f;
}

} // namespace

Features features_of(const cam::Frame& f) {
    Features out{};
    if (!f.ok() || f.width < 8 || f.height < 8) {
        return out;
    }
    const int w = f.width, h = f.height;

    // What is behind it: the ring of pixels round the edge of the frame.
    Pixel back{0, 0, 0};
    int ring = 0;
    for (int x = 0; x < w; ++x) {
        for (int y : {0, 1, h - 2, h - 1}) {
            const Pixel p = at(f, x, y);
            back.r += p.r; back.g += p.g; back.b += p.b;
            ++ring;
        }
    }
    for (int y = 2; y < h - 2; ++y) {
        for (int x : {0, 1, w - 2, w - 1}) {
            const Pixel p = at(f, x, y);
            back.r += p.r; back.g += p.g; back.b += p.b;
            ++ring;
        }
    }
    if (ring > 0) {
        back.r /= static_cast<float>(ring);
        back.g /= static_cast<float>(ring);
        back.b /= static_cast<float>(ring);
    }

    // The object: whatever is not the background.
    long area = 0;
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    double cx = 0, cy = 0;
    double sr = 0, sg = 0, sb = 0, sgrey = 0;
    double frame_grey = 0;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const Pixel p = at(f, x, y);
            frame_grey += grey_of(p);
            if (apart(p, back) > kObjectCut) {
                ++area;
                x0 = std::min(x0, x); x1 = std::max(x1, x);
                y0 = std::min(y0, y); y1 = std::max(y1, y);
                cx += x; cy += y;
                sr += p.r; sg += p.g; sb += p.b; sgrey += grey_of(p);
            }
        }
    }
    const double pixels = static_cast<double>(w) * h;
    const bool found = area > pixels / 400;
    const double n = found ? static_cast<double>(area) : pixels;
    if (!found) {
        // Nothing stands out: describe the whole frame instead, honestly.
        x0 = 0; y0 = 0; x1 = w - 1; y1 = h - 1;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const Pixel p = at(f, x, y);
                sr += p.r; sg += p.g; sb += p.b; sgrey += grey_of(p);
                cx += x; cy += y;
            }
        }
    }

    // Edges, and which way they run: a cable bends, a stick has corners.
    double edge = 0, vert = 0, horz = 0;
    for (int y = 1; y < h - 1; ++y) {
        for (int x = 1; x < w - 1; ++x) {
            const float gx = grey_of(at(f, x + 1, y)) - grey_of(at(f, x - 1, y));
            const float gy = grey_of(at(f, x, y + 1)) - grey_of(at(f, x, y - 1));
            edge += std::fabs(gx) + std::fabs(gy);
            vert += std::fabs(gx);
            horz += std::fabs(gy);
        }
    }
    const double inner = static_cast<double>(w - 2) * (h - 2);

    const float mr = static_cast<float>(sr / n), mg = static_cast<float>(sg / n), mb = static_cast<float>(sb / n);
    const float hi = std::max(mr, std::max(mg, mb)), lo = std::min(mr, std::min(mg, mb));
    const int bw = x1 - x0 + 1, bh = y1 - y0 + 1;

    out[0] = clamp01(mr);
    out[1] = clamp01(mg);
    out[2] = clamp01(mb);
    out[3] = clamp01(static_cast<float>(sgrey / n));
    out[4] = clamp01(hi > 0.f ? (hi - lo) / hi : 0.f);                      // how colourful it is
    out[5] = clamp01(static_cast<float>(edge / inner) * 2.f);               // how busy
    out[6] = clamp01(static_cast<float>(area / pixels));                    // how much it fills
    out[7] = clamp01(static_cast<float>(bw) / static_cast<float>(bw + bh)); // long or square
    out[8] = clamp01(static_cast<float>(cx / n) / static_cast<float>(w));
    out[9] = clamp01(static_cast<float>(cy / n) / static_cast<float>(h));
    out[10] = clamp01(vert + horz > 0 ? static_cast<float>(vert / (vert + horz)) : 0.5f);
    out[11] = clamp01(static_cast<float>(frame_grey / pixels));
    // Four coarse brightnesses across the object's box: its shading.
    for (int q = 0; q < 4; ++q) {
        const int qx = x0 + (q % 2) * bw / 2, qy = y0 + (q / 2) * bh / 2;
        double s = 0;
        int count = 0;
        for (int y = qy; y < std::min(qy + bh / 2 + 1, h); ++y) {
            for (int x = qx; x < std::min(qx + bw / 2 + 1, w); ++x) {
                s += grey_of(at(f, x, y));
                ++count;
            }
        }
        out[12 + q] = clamp01(count ? static_cast<float>(s / count) : 0.f);
    }
    return out;
}

void Model::teach(Looks what, const Features& f) {
    for (Kind& k : kinds_) {
        if (k.what == what) {
            // A running mean, so an old lesson is not thrown away.
            const float n = static_cast<float>(k.count);
            for (int i = 0; i < kFeatures; ++i) {
                k.mean[i] = (k.mean[i] * n + f[i]) / (n + 1.f);
            }
            ++k.count;
            return;
        }
    }
    if (kinds_.size() < 8) {
        kinds_.push_back({what, 1, f});
    }
}

Guess Model::guess(const Features& f) const {
    Guess g;
    if (kinds_.empty()) {
        g.why = "it has not been shown anything yet";
        return g;
    }
    const Kind* best = nullptr;
    float best_d = 1e9f, next_d = 1e9f;
    for (const Kind& k : kinds_) {
        float d = 0;
        for (int i = 0; i < kFeatures; ++i) {
            const float e = k.mean[i] - f[i];
            d += e * e;
        }
        d = std::sqrt(d);
        if (d < best_d) {
            next_d = best_d;
            best_d = d;
            best = &k;
        } else if (d < next_d) {
            next_d = d;
        }
    }
    if (!best) {
        return g;
    }
    g.what = best->what;
    if (kinds_.size() == 1) {
        // With one kind taught there is nothing to be nearer to: say how close
        // it is, and never call that sure.
        g.confidence = static_cast<int>(clamp01(1.f - best_d) * 60.f);
        g.why = "only one kind has been taught, so this is a likeness, not a choice";
        return g;
    }
    const float margin = next_d > 0.f ? (next_d - best_d) / next_d : 0.f;
    g.confidence = static_cast<int>(clamp01(margin) * 100.f);
    g.sure = g.confidence >= kSureAt && best->count >= kNeedExamples;
    char buf[96];
    std::snprintf(buf, sizeof(buf), "from %d picture%s you showed it", best->count, best->count == 1 ? "" : "s");
    g.why = buf;
    return g;
}

int Model::taught(Looks what) const {
    for (const Kind& k : kinds_) {
        if (k.what == what) {
            return k.count;
        }
    }
    return 0;
}

int Model::examples() const {
    int n = 0;
    for (const Kind& k : kinds_) {
        n += k.count;
    }
    return n;
}

std::vector<Looks> Model::kinds() const {
    std::vector<Looks> out;
    for (const Kind& k : kinds_) {
        out.push_back(k.what);
    }
    return out;
}

void Model::forget() { kinds_.clear(); }

namespace {

const char* word_of(Looks l) {
    switch (l) {
        case Looks::Drive: return "drive";
        case Looks::Cable: return "cable";
        case Looks::Keyboard: return "keyboard";
        case Looks::Other: return "other";
        case Looks::NotSaid: break;
    }
    return "other";
}

bool looks_of(const std::string& word, Looks* out) {
    if (word == "drive") { *out = Looks::Drive; return true; }
    if (word == "cable") { *out = Looks::Cable; return true; }
    if (word == "keyboard") { *out = Looks::Keyboard; return true; }
    if (word == "other") { *out = Looks::Other; return true; }
    return false;
}

} // namespace

std::string model_path() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    std::string root;
    if (xdg && xdg[0] == '/') {
        root = xdg;
    } else if (const char* home = std::getenv("HOME"); home && home[0] == '/') {
        root = std::string(home) + "/.config";
    } else {
        return {};
    }
    return root + "/usb-quarantine/looks";
}

bool Model::save(const std::string& path) const {
    if (path.empty()) {
        return false;
    }
    const std::size_t slash = path.rfind('/');
    if (slash != std::string::npos) {
        std::error_code ec;
        std::filesystem::create_directories(path.substr(0, slash), ec);
    }
    std::ofstream out(path, std::ios::trunc);
    if (!out) {
        return false;
    }
    out << "usb-quarantine-looks 1\n";
    for (const Kind& k : kinds_) {
        out << word_of(k.what) << ' ' << k.count;
        for (int i = 0; i < kFeatures; ++i) {
            out << ' ' << k.mean[i];
        }
        out << '\n';
    }
    return static_cast<bool>(out);
}

bool Model::load(const std::string& path) {
    kinds_.clear();
    if (path.empty()) {
        return false;
    }
    std::ifstream in(path);
    if (!in) {
        return false;
    }
    std::string head;
    int version = 0;
    in >> head >> version;
    if (head != "usb-quarantine-looks" || version != 1) {
        return false;
    }
    std::string word;
    while (in >> word) {
        Kind k;
        if (!looks_of(word, &k.what)) {
            return !kinds_.empty();
        }
        if (!(in >> k.count) || k.count < 1 || k.count > 100000) {
            return !kinds_.empty();
        }
        bool good = true;
        for (int i = 0; i < kFeatures && good; ++i) {
            good = static_cast<bool>(in >> k.mean[i]);
            if (good && !(k.mean[i] >= 0.f && k.mean[i] <= 1.f)) {
                good = false;
            }
        }
        if (!good) {
            return !kinds_.empty();
        }
        if (kinds_.size() < 8) {
            kinds_.push_back(k);
        }
    }
    return !kinds_.empty();
}

} // namespace core::look
