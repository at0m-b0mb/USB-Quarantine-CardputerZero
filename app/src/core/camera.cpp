#include "camera.h"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace core::cam {

namespace {

// The Pi's own still-capture program, under either of its names.
const char* const kPrograms[] = {"/usr/bin/rpicam-still", "/usr/bin/libcamera-still"};
constexpr int kWaitMs = 12000;   // it has this long, then it is stopped

Frame g_test;
bool g_have_test = false;

const char* find_program() {
    for (const char* p : kPrograms) {
        if (::access(p, X_OK) == 0) {
            return p;
        }
    }
    return nullptr;
}

bool have_camera() {
    // A capture device of some kind. Which one it is, the pipeline decides.
    for (const char* dev : {"/dev/video0", "/dev/media0"}) {
        if (::access(dev, R_OK) == 0) {
            return true;
        }
    }
    return false;
}

std::string scratch_path() {
    const char* run = std::getenv("XDG_RUNTIME_DIR");
    std::string dir = run && run[0] == '/' ? run : "/tmp";
    return dir + "/usb-quarantine-frame.rgb";
}

// Start the capture program with a fixed argument list: no shell, nothing
// from the device under inspection, nothing a name could change.
pid_t start_capture(const char* program, const std::string& out) {
    const std::string w = std::to_string(kWidth);
    const std::string h = std::to_string(kHeight);
    const char* argv[] = {program, "-n",      "-t",     "700",          "--width", w.c_str(),
                          "--height", h.c_str(), "--encoding", "rgb",   "-o",      out.c_str(),
                          nullptr};
    const pid_t pid = ::fork();
    if (pid < 0) {
        return -1;
    }
    if (pid == 0) {
        const int null = ::open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (null >= 0) {
            ::dup2(null, STDOUT_FILENO);
            ::dup2(null, STDERR_FILENO);
        }
        ::execv(program, const_cast<char* const*>(argv));
        ::_exit(127);
    }
    return pid;
}

// Read back what it wrote, and tidy up after it.
Frame read_frame(const std::string& path, std::string* why) {
    Frame f;
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        if (why) *why = "the picture could not be read back";
        return f;
    }
    const std::size_t want = static_cast<std::size_t>(kWidth) * kHeight * 3;
    std::vector<uint8_t> buf(want);
    std::size_t got = 0;
    while (got < want) {
        const ssize_t n = ::read(fd, buf.data() + got, want - got);
        if (n <= 0) {
            break;
        }
        got += static_cast<std::size_t>(n);
    }
    ::close(fd);
    ::unlink(path.c_str());
    if (got != want) {
        if (why) *why = "the picture came back the wrong size";
        return f;
    }
    f.width = kWidth;
    f.height = kHeight;
    f.rgb = std::move(buf);
    return f;
}

} // namespace

int Frame::brightness() const {
    if (rgb.empty()) {
        return 0;
    }
    uint64_t sum = 0;
    for (uint8_t v : rgb) {
        sum += v;
    }
    return static_cast<int>(sum / rgb.size());
}

bool possible(std::string* why) {
    if (g_have_test) {
        return true;
    }
    if (!have_camera()) {
        if (why) *why = "there is no camera on this machine";
        return false;
    }
    if (!find_program()) {
        if (why) *why = "the program that reads the camera is not installed";
        return false;
    }
    return true;
}

void set_test_frame(const Frame& f) {
    g_test = f;
    g_have_test = true;
}

void clear_test_frame() {
    g_have_test = false;
    g_test = Frame{};
}

Shot::~Shot() { cancel(); }

bool Shot::begin() {
    cancel();
    done_ = false;
    waited_ms_ = 0;
    error_.clear();
    if (g_have_test) {
        test_ = true;
        return true;
    }
    if (!possible(&error_)) {
        done_ = true;
        return false;
    }
    path_ = scratch_path();
    ::unlink(path_.c_str());
    pid_ = start_capture(find_program(), path_);
    if (pid_ < 0) {
        error_ = "the camera program could not be started";
        done_ = true;
        return false;
    }
    return true;
}

bool Shot::poll() {
    if (done_) {
        return true;
    }
    if (test_) {
        done_ = true;
        return true;
    }
    if (pid_ <= 0) {
        return false;
    }
    waited_ms_ += 50;
    int status = 0;
    const pid_t got = ::waitpid(pid_, &status, WNOHANG);
    if (got == pid_) {
        if (!(WIFEXITED(status) && WEXITSTATUS(status) == 0)) {
            error_ = "the camera program did not give a picture";
        }
        pid_ = -1;
        done_ = true;
        return true;
    }
    if (got < 0) {
        error_ = "the camera program was lost";
        pid_ = -1;
        done_ = true;
        return true;
    }
    if (waited_ms_ > kWaitMs) {
        cancel();
        error_ = "the camera did not answer in time";
        done_ = true;
        return true;
    }
    return false;
}

Frame Shot::take() {
    if (test_) {
        test_ = false;
        return g_test;
    }
    if (!error_.empty() || path_.empty()) {
        return Frame{};
    }
    Frame f = read_frame(path_, &error_);
    path_.clear();
    return f;
}

void Shot::cancel() {
    if (pid_ > 0) {
        ::kill(pid_, SIGKILL);
        ::waitpid(pid_, nullptr, 0);
        pid_ = -1;
    }
    if (!path_.empty()) {
        ::unlink(path_.c_str());
        path_.clear();
    }
    test_ = false;
}

Frame still(std::string* why) {
    if (g_have_test) {
        return g_test;
    }
    Shot s;
    if (!s.begin()) {
        if (why) *why = s.error();
        return Frame{};
    }
    while (!s.poll()) {
        ::usleep(50 * 1000);
    }
    if (!s.error().empty()) {
        if (why) *why = s.error();
        return Frame{};
    }
    return s.take();
}

} // namespace core::cam
