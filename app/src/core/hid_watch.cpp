#include "hid_watch.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#if defined(__linux__)
#include <linux/input.h>
#include <sys/ioctl.h>
#endif

namespace core::hid {

namespace {

constexpr std::size_t kMaxNodes = 8;
constexpr int kMaxDepth = 6;

std::string read_small(const std::string& path) {
    std::string out;
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return out;
    }
    char buf[256];
    const ssize_t n = ::read(fd, buf, sizeof(buf));
    ::close(fd);
    if (n > 0) {
        out.assign(buf, static_cast<std::size_t>(n));
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) {
        out.pop_back();
    }
    return out;
}

bool is_dir(const std::string& path) {
    DIR* d = ::opendir(path.c_str());
    if (!d) {
        return false;
    }
    ::closedir(d);
    return true;
}

// Walk one USB interface folder for `input/inputN/eventM`. sysfs entries are
// symlinks, so the walk follows them by opening each folder by its path.
void walk(const std::string& dir, const std::string& iface, int depth, std::vector<Node>& out) {
    if (depth > kMaxDepth || out.size() >= kMaxNodes) {
        return;
    }
    DIR* d = ::opendir(dir.c_str());
    if (!d) {
        return;
    }
    std::vector<std::string> names;
    while (const dirent* e = ::readdir(d)) {
        const std::string n = e->d_name;
        if (n != "." && n != ".." && names.size() < 256) {
            names.push_back(n);
        }
    }
    ::closedir(d);
    std::sort(names.begin(), names.end());
    for (const std::string& n : names) {
        if (out.size() >= kMaxNodes) {
            return;
        }
        const std::string path = dir + "/" + n;
        if (n.compare(0, 5, "event") == 0 && n.size() > 5 && is_dir(path)) {
            Node node;
            node.path = "/dev/input/" + n;
            node.name = read_small(dir + "/name");
            node.interface = iface;
            if (std::none_of(out.begin(), out.end(), [&](const Node& k) { return k.path == node.path; })) {
                out.push_back(std::move(node));
            }
            continue;
        }
        // Only the folders that can lead to an input device, so this does not
        // wander the whole device tree.
        if (n == "input" || n.compare(0, 5, "input") == 0 || n.find(':') != std::string::npos ||
            n.compare(0, 4, "0003") == 0 || n.compare(0, 3, "hid") == 0) {
            if (is_dir(path)) {
                walk(path, iface, depth + 1, out);
            }
        }
    }
}

} // namespace

std::vector<Node> inputs_of(const std::string& port, const std::string& sys_root) {
    std::vector<Node> out;
    DIR* d = ::opendir(sys_root.c_str());
    if (!d) {
        return out;
    }
    std::vector<std::string> ifaces;
    const std::string prefix = port + ":";
    while (const dirent* e = ::readdir(d)) {
        const std::string n = e->d_name;
        if (n.size() > prefix.size() && n.compare(0, prefix.size(), prefix) == 0 && ifaces.size() < 32) {
            ifaces.push_back(n);
        }
    }
    ::closedir(d);
    std::sort(ifaces.begin(), ifaces.end());
    for (const std::string& iface : ifaces) {
        walk(sys_root + "/" + iface, iface, 0, out);
    }
    return out;
}

bool watching_possible(std::string* reason) {
#if defined(__linux__)
    DIR* d = ::opendir("/dev/input");
    if (!d) {
        if (reason) {
            *reason = "this system keeps input devices out of reach";
        }
        return false;
    }
    ::closedir(d);
    return true;
#else
    if (reason) {
        *reason = "only a Linux machine can hand over a keyboard's keys";
    }
    return false;
#endif
}

Watch::~Watch() {
    stop();
}

bool Watch::start(const std::vector<Node>& nodes, bool hold) {
    stop();
    nodes_ = nodes;
    decoder_.reset();
    first_event_ms_ = -1;
    error_.clear();
    if (nodes_.empty()) {
        error_ = "it has no keyboard the system has taken up";
        return false;
    }
#if defined(__linux__)
    std::size_t held = 0;
    for (const Node& n : nodes_) {
        const int fd = ::open(n.path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
        if (fd < 0) {
            if (error_.empty()) {
                error_ = std::string("cannot read ") + n.path + ": " + std::strerror(errno);
            }
            continue;
        }
        if (hold) {
            if (::ioctl(fd, EVIOCGRAB, 1) == 0) {
                ++held;
            } else if (error_.empty()) {
                error_ = std::string("cannot hold ") + n.path + ": " + std::strerror(errno);
            }
        }
        open_.push_back(fd);
    }
    if (open_.empty()) {
        return false;
    }
    holding_ = hold && held == open_.size();
    partial_ = open_.size() != nodes_.size() || (hold && !holding_);
    return true;
#else
    (void)hold;
    error_ = "only a Linux machine can hand over a keyboard's keys";
    return false;
#endif
}

void Watch::stop() {
#if defined(__linux__)
    for (int fd : open_) {
        if (holding_) {
            ::ioctl(fd, EVIOCGRAB, 0);
        }
        ::close(fd);
    }
#endif
    open_.clear();
    holding_ = false;
    partial_ = false;
    demo_ = false;
}

void Watch::start_demo() {
    stop();
    nodes_.clear();
    decoder_.reset();
    first_event_ms_ = -1;
    error_.clear();
    demo_ = true;
    holding_ = true;
}

void Watch::feed(const Key& k) {
    decoder_.feed(k);
}

int Watch::poll(int64_t now_ms) {
    if (open_.empty()) {
        return 0;
    }
    int before = decoder_.typing().keys;
#if defined(__linux__)
    for (int fd : open_) {
        struct pollfd p {};
        p.fd = fd;
        p.events = POLLIN;
        if (::poll(&p, 1, 0) <= 0 || !(p.revents & POLLIN)) {
            continue;
        }
        constexpr std::size_t kMaxEventsPerPoll = 512;   // a flood cannot hold the loop
        input_event buf[64];
        std::size_t seen = 0;
        while (seen < kMaxEventsPerPoll) {
            const ssize_t n = ::read(fd, buf, sizeof(buf));
            if (n <= 0) {
                break;
            }
            const std::size_t count = static_cast<std::size_t>(n) / sizeof(input_event);
            for (std::size_t i = 0; i < count; ++i) {
                const input_event& e = buf[i];
                if (e.type != EV_KEY) {
                    continue;
                }
                int64_t at = static_cast<int64_t>(e.input_event_sec) * 1000 + e.input_event_usec / 1000;
                if (first_event_ms_ < 0) {
                    first_event_ms_ = at;
                }
                // A kernel without usable times still gets an ordered stream.
                at = at >= first_event_ms_ ? at - first_event_ms_ : now_ms;
                decoder_.feed({at, e.code, e.value != 0, e.value == 2});
            }
            seen += count;
            if (count < 64) {
                break;
            }
        }
    }
#else
    (void)now_ms;
#endif
    return decoder_.typing().keys - before;
}

} // namespace core::hid
