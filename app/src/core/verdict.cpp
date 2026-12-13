#include "verdict.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace core {

using usb::Role;

const char* looks_words(Looks l) {
    switch (l) {
        case Looks::Drive: return "a flash drive";
        case Looks::Cable: return "a cable or charger";
        case Looks::Keyboard: return "a keyboard or mouse";
        case Looks::Other: return "something else";
        default: return "not said";
    }
}

std::string clean_text(const std::string& raw, std::size_t max_bytes) {
    std::string out;
    bool space = false;
    std::size_t i = 0;
    while (i < raw.size() && out.size() < max_bytes) {
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        if (c < 0x80) {
            ++i;
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                space = !out.empty();
                continue;
            }
            if (c < 0x20 || c == 0x7F) {
                continue;
            }
            if (space) {
                out.push_back(' ');
                space = false;
            }
            out.push_back(static_cast<char>(c));
            continue;
        }
        // A multi-byte character: taken whole and well-formed, or not at all.
        const std::size_t need = (c >= 0xF0 && c <= 0xF4) ? 4 : (c >= 0xE0 && c < 0xF0) ? 3 : (c >= 0xC2 && c < 0xE0) ? 2 : 0;
        bool ok = need != 0 && i + need <= raw.size();
        for (std::size_t k = 1; ok && k < need; ++k) {
            ok = (static_cast<unsigned char>(raw[i + k]) & 0xC0) == 0x80;
        }
        // C1 control characters arrive as C2 80..9F.
        if (ok && c == 0xC2 && static_cast<unsigned char>(raw[i + 1]) < 0xA0) {
            ok = false;
            i += 2;
            continue;
        }
        if (!ok) {
            ++i;
            continue;
        }
        if (out.size() + need + (space ? 1 : 0) > max_bytes) {
            break;
        }
        if (space) {
            out.push_back(' ');
            space = false;
        }
        out.append(raw, i, need);
        i += need;
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

namespace {

std::string lower(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

// A brand a device names in its own strings, with the vendor number that
// brand really ships under. Only names that are not ordinary words.
struct Brand {
    const char* word;
    uint16_t vid;
};
constexpr Brand kBrands[] = {
    {"apple", 0x05AC},     {"logitech", 0x046D}, {"microsoft", 0x045E}, {"sandisk", 0x0781},
    {"kingston", 0x0951},  {"samsung", 0x04E8},  {"lenovo", 0x17EF},    {"dell", 0x413C},
};

void add(Verdict& v, Weight w, std::string title, std::string detail) {
    v.findings.push_back({w, std::move(title), std::move(detail)});
}

std::string says_line(const Subject& s) {
    std::string out;
    if (!s.product.empty()) {
        out = "\"" + s.product + "\"";
    }
    if (!s.manufacturer.empty()) {
        out += out.empty() ? "\"" + s.manufacturer + "\"" : " by \"" + s.manufacturer + "\"";
    }
    if (out.empty()) {
        out = "nothing: it carries no name";
    }
    return out;
}

} // namespace

bool out_of_place(usb::Role r, Looks looks) {
    switch (looks) {
        case Looks::Cable: return true;
        case Looks::Drive:
            return r == Role::Keyboard || r == Role::Input || r == Role::Pointer || r == Role::Network;
        case Looks::Keyboard: return r == Role::Network;
        default: return false;
    }
}

Verdict judge(const Subject& s, Looks looks) {
    Verdict v;
    v.says = says_line(s);
    if (!s.device.valid) {
        v.grade = 'F';
        v.word = "Could not read it";
        v.sentence = "It did not give a description of itself.";
        v.is = "unknown";
        add(v, Weight::Severe, "No description",
            "Every USB device has to describe itself. This one sent nothing that could be read.");
        v.ceilings = {"Nothing was read, so nothing can be said about what it does."};
        return v;
    }
    v.roles = usb::roles_of(s.device);
    v.is = usb::roles_sentence(v.roles);

    const bool types = usb::has(v.roles, Role::Keyboard);
    const bool input = usb::has(v.roles, Role::Input);
    const bool points = usb::has(v.roles, Role::Pointer);
    const bool net = usb::has(v.roles, Role::Network);
    const bool serial = usb::has(v.roles, Role::Serial);
    const bool drive = usb::has(v.roles, Role::Storage);
    const bool hub = usb::has(v.roles, Role::Hub);
    const bool opaque = usb::has(v.roles, Role::Opaque);
    const bool said_drive = looks == Looks::Drive;
    const bool said_cable = looks == Looks::Cable;
    const bool said_keys = looks == Looks::Keyboard;
    // Looked like one ordinary thing, as opposed to "something else" or no answer.
    const bool said_plain = said_drive || said_cable || said_keys;

    // --- it came back as something else
    if (s.changed) {
        const bool gained = (types && !usb::has(s.earlier_roles, Role::Keyboard)) ||
                            (input && !usb::has(s.earlier_roles, Role::Input)) ||
                            (net && !usb::has(s.earlier_roles, Role::Network));
        add(v, gained ? Weight::Severe : Weight::Hard, "It changed after it was plugged in",
            "A moment ago this port showed " + usb::roles_sentence(s.earlier_roles) + ". Now it shows " + v.is +
                ". Swapping the device by hand looks the same to this check.");
    }

    // --- it can type
    if (types && (said_drive || said_cable)) {
        add(v, Weight::Severe, "It can type",
            std::string(said_drive ? "A flash drive" : "A cable") +
                " has no reason to be a keyboard. Plugged into a computer, it could type commands by itself.");
    } else if (types && drive) {
        add(v, Weight::Hard, "A keyboard and a drive in one",
            "It can type, and it carries files it could type about. Few honest devices are both.");
    } else if (types && !said_keys) {
        add(v, Weight::Note, "It is a keyboard", "Anything it types, a computer takes as typed by you.");
    }
    if (input && (said_drive || said_cable)) {
        add(v, types ? Weight::Hard : Weight::Severe, "It is an input device",
            "It does not say which kind. A keyboard is one of the kinds, and neither a drive nor a cable needs to be one.");
    } else if (input && !said_keys && !types) {
        add(v, Weight::Note, "An input device, kind not stated",
            "It could be a keyboard, a game pad or a security key. Its description does not say.");
    }
    if (points && (said_drive || said_cable)) {
        add(v, Weight::Hard, "It can move the pointer",
            "It presents a mouse. Neither a drive nor a cable needs one.");
    }

    // --- traffic and lines
    if (net && said_plain) {
        add(v, Weight::Hard, "It is a network adapter",
            "A computer may start sending its traffic through it, where it can be read or redirected.");
    } else if (net) {
        add(v, Weight::Note, "It is a network adapter", "A computer may send its traffic through it.");
    }
    if (serial && said_plain) {
        add(v, Weight::Soft, "It opens a serial line",
            "Common on development boards, unusual on " + std::string(looks_words(looks)) + ".");
    }

    // --- files, hubs, a cable that answers
    if (drive && said_cable) {
        add(v, Weight::Hard, "It holds files", "A cable or charger with storage inside is not only a cable.");
    } else if (drive && said_keys && !types) {
        add(v, Weight::Soft, "It is also a drive", "Some keyboards carry their own software. Most do not.");
    }
    if (said_cable && !types && !input && !drive && !net) {
        add(v, Weight::Hard, "This cable answers like a device",
            "A plain cable has nothing to say when it is plugged in. This one has a chip that introduces itself as " +
                v.is + ".");
    }
    if (hub && (said_drive || said_keys)) {
        add(v, Weight::Soft, "It has a hub inside", "More devices can sit behind a hub than the one you see.");
    }
    if (opaque) {
        add(v, said_drive || said_cable ? Weight::Soft : Weight::Note, "One part needs its own driver",
            "Its description does not say what that part does, so neither can this check.");
    }

    // --- who made it, by its own account
    const char* owner = usb::vendor_name(s.device.vid);
    if (usb::maker_board_vendor(s.device.vid) && looks != Looks::Other) {
        if (usb::shared_vendor(s.device.vid)) {
            add(v, said_plain ? Weight::Soft : Weight::Note, "A hobbyist's vendor number",
                "Its vendor number is one that home-made and kit devices share, so it says nothing about who built this.");
        } else {
            add(v, said_plain ? Weight::Soft : Weight::Note, "Built on a hobbyist board",
                std::string("Its vendor number belongs to ") + owner +
                    ", whose boards are sold for building your own USB devices.");
        }
    }
    const std::string named = lower(s.manufacturer + " " + s.product);
    for (const Brand& b : kBrands) {
        if (named.find(b.word) != std::string::npos && s.device.vid != b.vid) {
            char num[8];
            std::snprintf(num, sizeof(num), "%04X", s.device.vid);
            std::string whose = owner[0] ? std::string("belongs to ") + owner : std::string("is not that maker's");
            add(v, Weight::Soft, "The name and the number disagree",
                "It names a well-known maker, but its vendor number " + std::string(num) + " " + whose +
                    ". Names are free to copy.");
            break;
        }
    }
    if (s.product.empty() && s.manufacturer.empty() && (drive || types || input)) {
        add(v, Weight::Note, "It carries no name", "Cheap parts often leave the name out. It tells you nothing either way.");
    }
    if (!s.device.problems.empty()) {
        add(v, Weight::Hard, "Its description is broken",
            "Part of what it sent does not add up: " + s.device.problems.front() +
                ". Broken descriptions are also how drivers get attacked.");
    }

    // --- what it did when it was given somewhere safe to type
    if (s.watched && s.typing && s.typing->keys > 0) {
        const hid::Typing& ty = *s.typing;
        const std::string count = std::to_string(ty.keys) + (ty.keys == 1 ? " key" : " keys");
        std::string how = count + " in " + std::to_string((ty.duration_ms() + 500) / 1000) + " seconds";
        if (ty.duration_ms() < 1000) {
            how = count + " in under a second";
        }
        add(v, Weight::Severe, "It typed by itself",
            "Nobody touched it. It typed " + how + ", with nothing to type into but this box." +
                (s.watch_held ? " The keys reached nothing else on this Cardputer." : ""));
        if (ty.machine_regular) {
            char gap[16];
            std::snprintf(gap, sizeof(gap), "%d", ty.median_gap_ms);
            add(v, Weight::Hard, "It types like a machine",
                std::string("Its keys landed ") + gap +
                    " milliseconds apart, evenly. A hand is slower than that, and never that regular.");
        }
        const std::string aims = hid::aims_sentence(s.intents);
        if (!aims.empty()) {
            add(v, Weight::Severe, "What it was trying to do", "At a computer it would " + aims + ".");
        }
        // The heaviest few only: the step list says the rest, in order, and a
        // screen of twenty findings is a screen nobody reads.
        int shown = 0;
        for (const hid::Intent& i : s.intents) {
            if (i.weight < 2 || shown >= 3) {
                continue;
            }
            ++shown;
            add(v, Weight::Hard, i.chip,
                i.sentence + (i.quote.empty() ? "" : "  It typed: " + clean_text(i.quote, 72)));
        }
    } else if (s.watched) {
        add(v, Weight::Note, "It typed nothing",
            "It was given a keyboard to type into for " + std::to_string(s.watch_seconds) +
                " seconds and used none of it. A stick that waits, or needs the right computer, would look the same.");
    }

    // --- what this machine has already done with it
    if (!s.drivers.empty() && (types || input)) {
        add(v, Weight::Note, "It is live on this Cardputer",
            "The system here took it as an input device the moment it was plugged in, so it could already type here.");
    }

    std::stable_sort(v.findings.begin(), v.findings.end(),
                     [](const Finding& a, const Finding& b) { return static_cast<int>(a.weight) > static_cast<int>(b.weight); });

    int severe = 0, hard = 0, soft = 0;
    for (const Finding& f : v.findings) {
        severe += f.weight == Weight::Severe;
        hard += f.weight == Weight::Hard;
        soft += f.weight == Weight::Soft;
    }
    // A device that actually typed leads with that, whatever else was found.
    std::stable_sort(v.findings.begin(), v.findings.end(), [](const Finding& a, const Finding& b) {
        const auto rank = [](const Finding& f) { return f.title == "It typed by itself" ? 1 : 0; };
        return rank(a) > rank(b);
    });

    // "You said a flash drive. It is a keyboard and a drive." is only worth
    // saying when a part has no business in something that looks like that.
    bool mismatch = false;
    for (Role r : v.roles) {
        mismatch = mismatch || out_of_place(r, looks);
    }
    const std::string plain = "It is " + v.is + ".";
    const std::string against = "You said " + std::string(looks_words(looks)) + ". " + plain;
    if (severe || hard) {
        v.grade = severe ? 'F' : 'D';
        v.word = v.findings.front().title;
        v.sentence = mismatch ? against : plain;
    } else if (soft) {
        v.grade = soft >= 2 ? 'C' : 'B';
        v.word = "Worth knowing";
        v.sentence = "It is " + v.is + ", with " + (soft >= 2 ? "a few things" : "one thing") + " to read below.";
    } else {
        v.grade = 'A';
        v.word = "Nothing odd";
        v.sentence = looks == Looks::NotSaid || looks == Looks::Other
                         ? "It says it is " + v.is + ", and nothing in that is unusual."
                         : "It says it is " + v.is + ", which is what it looks like.";
    }

    // Nothing a device says about itself outranks what it was seen doing.
    if (s.watched && s.typing && s.typing->keys > 0) {
        const std::string aims = hid::aims_sentence(s.intents);
        v.sentence = "Nobody touched it. It typed " + std::to_string(s.typing->keys) + " keys" +
                     (s.typing->machine_regular ? " at a speed no hand reaches" : "") + ", and at a computer it would " +
                     (aims.empty() ? "have sent them to whatever was in front" : aims) + ".";
    }

    v.ceilings.push_back("This reads what the device says about itself. A device can lie, and can change after it is trusted.");
    if (drive) {
        v.ceilings.push_back("No file on it was opened or checked.");
    }
    if (s.watched && s.typing && s.typing->keys > 0) {
        v.ceilings.push_back("What it typed is what it would have typed at a computer. What that computer would "
                             "have done with it is not known here.");
    } else {
        v.ceilings.push_back("A part that stays asleep until later shows nothing now.");
    }
    return v;
}

} // namespace core
