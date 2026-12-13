#include "usb_scan.h"

#include "verdict.h"   // clean_text

#include <algorithm>
#include <cctype>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>

namespace core::usb {

namespace {

// At most `cap` bytes of a small file. sysfs attributes are short; anything
// longer is cut, never read without limit.
std::string read_file(const std::string& path, std::size_t cap) {
    std::string out;
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) {
        return out;
    }
    char buf[4096];
    while (out.size() < cap) {
        const ssize_t n = ::read(fd, buf, std::min(sizeof(buf), cap - out.size()));
        if (n <= 0) {
            break;
        }
        out.append(buf, static_cast<std::size_t>(n));
    }
    ::close(fd);
    return out;
}

std::string trimmed(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) {
        s.pop_back();
    }
    return s;
}

std::string link_target_name(const std::string& path) {
    char buf[512];
    const ssize_t n = ::readlink(path.c_str(), buf, sizeof(buf) - 1);
    if (n <= 0) {
        return {};
    }
    buf[n] = '\0';
    const char* slash = std::strrchr(buf, '/');
    return clean_text(slash ? slash + 1 : buf, 32);
}

} // namespace

bool is_port_name(const std::string& name) {
    // digits '-' digits ('.' digits)*
    std::size_t i = 0;
    auto digits = [&]() {
        const std::size_t from = i;
        while (i < name.size() && std::isdigit(static_cast<unsigned char>(name[i]))) {
            ++i;
        }
        return i > from;
    };
    if (name.size() > 32 || !digits() || i >= name.size() || name[i] != '-') {
        return false;
    }
    ++i;
    if (!digits()) {
        return false;
    }
    while (i < name.size()) {
        if (name[i] != '.') {
            return false;
        }
        ++i;
        if (!digits()) {
            return false;
        }
    }
    return true;
}

std::vector<Attached> scan(const std::string& root) {
    std::vector<Attached> out;
    std::vector<std::string> names;
    DIR* dir = ::opendir(root.c_str());
    if (!dir) {
        return out;
    }
    while (const dirent* e = ::readdir(dir)) {
        names.emplace_back(e->d_name);
        if (names.size() >= 1024) {
            break;
        }
    }
    ::closedir(dir);
    std::sort(names.begin(), names.end());

    for (const std::string& name : names) {
        if (!is_port_name(name)) {
            continue;
        }
        if (out.size() >= kMaxDevices) {
            break;
        }
        const std::string base = root + "/" + name + "/";
        Attached a;
        a.port = name;
        const std::string blob = read_file(base + "descriptors", kMaxBlobBytes);
        a.blob.assign(blob.begin(), blob.end());
        if (a.blob.size() < 18) {
            continue;   // going away, or not a device at all
        }
        a.manufacturer = clean_text(read_file(base + "manufacturer", 256));
        a.product = clean_text(read_file(base + "product", 256));
        a.serial = clean_text(read_file(base + "serial", 256), 32);
        a.speed = clean_text(read_file(base + "speed", 16), 8);
        a.held = trimmed(read_file(base + "authorized", 8)) == "0";
        const std::string prefix = name + ":";
        for (const std::string& other : names) {
            if (other.compare(0, prefix.size(), prefix) != 0) {
                continue;
            }
            const std::string driver = link_target_name(root + "/" + other + "/driver");
            if (!driver.empty() && a.drivers.size() < 16 &&
                std::find(a.drivers.begin(), a.drivers.end(), driver) == a.drivers.end()) {
                a.drivers.push_back(driver);
            }
        }
        out.push_back(std::move(a));
    }
    return out;
}

Guard guard_state(const std::string& root) {
    Guard g;
    DIR* dir = ::opendir(root.c_str());
    if (!dir) {
        return g;
    }
    bool any = false, all_held = true;
    while (const dirent* e = ::readdir(dir)) {
        const std::string name = e->d_name;
        if (name.size() < 4 || name.size() > 8 || name.compare(0, 3, "usb") != 0 ||
            !std::all_of(name.begin() + 3, name.end(), [](unsigned char c) { return std::isdigit(c); })) {
            continue;
        }
        const std::string v = trimmed(read_file(root + "/" + name + "/authorized_default", 8));
        if (v.empty()) {
            continue;
        }
        any = true;
        all_held = all_held && v == "0";
    }
    ::closedir(dir);
    g.known = any;
    g.holding = any && all_held;
    return g;
}

void Tracker::update(std::vector<Attached> now, int64_t now_ms) {
    bool moved = false;
    for (auto& entry : ports_) {
        const std::string& name = entry.first;
        Port& port = entry.second;
        const bool still = std::any_of(now.begin(), now.end(), [&](const Attached& a) { return a.port == name; });
        if (!still && port.left_ms < 0) {
            port.left_ms = now_ms;
            moved = true;
        }
    }
    for (const Attached& a : now) {
        const uint64_t fp = fingerprint(a.blob);
        auto it = ports_.find(a.port);
        if (it == ports_.end()) {
            Port p;
            p.fingerprint = fp;
            p.blob = a.blob;
            p.arrived_ms = now_ms;
            p.at_start = !primed_;
            ports_.emplace(a.port, std::move(p));
            moved = true;
            continue;
        }
        Port& p = it->second;
        const bool was_gone = p.left_ms >= 0;
        if (fp != p.fingerprint) {
            // Something else on the same port: at once, or soon after the
            // first thing left. Either way the earlier description is kept.
            const bool soon = !was_gone || now_ms - p.left_ms <= kSwitchWindowMs;
            p.earlier = soon ? p.blob : std::vector<uint8_t>{};
            p.fingerprint = fp;
            p.blob = a.blob;
            p.arrived_ms = now_ms;
            p.at_start = false;
            moved = true;
        } else if (was_gone) {
            p.arrived_ms = now_ms;   // the same thing, plugged in again
            p.at_start = false;
            p.earlier.clear();
            moved = true;
        }
        p.left_ms = -1;
    }
    if (!moved && now.size() == now_.size()) {
        for (std::size_t i = 0; i < now.size() && !moved; ++i) {
            moved = now[i].drivers != now_[i].drivers || now[i].held != now_[i].held;
        }
    }
    now_ = std::move(now);
    primed_ = true;
    if (moved) {
        ++generation_;
    }
}

const Attached* Tracker::find(const std::string& port) const {
    for (const Attached& a : now_) {
        if (a.port == port) {
            return &a;
        }
    }
    return nullptr;
}

bool Tracker::here_at_start(const std::string& port) const {
    const auto it = ports_.find(port);
    return it != ports_.end() && it->second.at_start;
}

const Attached* Tracker::newest() const {
    const Attached* best = nullptr;
    int64_t best_at = -1;
    for (const Attached& a : now_) {
        const auto it = ports_.find(a.port);
        if (it == ports_.end() || it->second.at_start) {
            continue;
        }
        if (it->second.arrived_ms >= best_at) {
            best_at = it->second.arrived_ms;
            best = &a;
        }
    }
    return best;
}

const std::vector<uint8_t>* Tracker::earlier(const std::string& port) const {
    const auto it = ports_.find(port);
    if (it == ports_.end() || it->second.earlier.empty() || it->second.left_ms >= 0) {
        return nullptr;
    }
    return &it->second.earlier;
}

} // namespace core::usb
