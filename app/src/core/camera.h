// A still from the camera, if this machine has one.
//
// The Cardputer Zero carries a camera sensor on its CSI connector, and the
// board's own user may read it (the `video` group). Getting a picture out of
// it means debayering raw sensor data, which the Pi's image pipeline already
// does: this asks that pipeline for one frame, as raw bytes, and reads them.
// No shell is involved, nothing is fetched, and the picture never leaves the
// device: it is looked at here and dropped.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace core::cam {

constexpr int kWidth = 160;
constexpr int kHeight = 120;

struct Frame {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgb;    // width * height * 3, red first
    bool ok() const { return width > 0 && rgb.size() == static_cast<std::size_t>(width) * height * 3; }
    // Average brightness, 0..255. A frame of nothing is the usual failure.
    int brightness() const;
};

// Whether a camera and the program that reads it are both here. `why` is
// filled in when they are not.
bool possible(std::string* why = nullptr);

// Take one, and wait for it. A second or two: the sensor needs that to set
// its exposure. Only for the tests and for a caller with nothing else to do.
Frame still(std::string* why = nullptr);

// Taking one without standing still for it. The app is watching a keyboard
// that may be typing this very second, so it cannot stop for the camera:
// begin() starts the capture, poll() is called each frame until it says the
// picture is there, and take() hands it over.
class Shot {
public:
    ~Shot();
    Shot() = default;
    Shot(const Shot&) = delete;
    Shot& operator=(const Shot&) = delete;

    bool begin();                 // false if it could not even start
    bool running() const { return pid_ > 0 || test_; }
    bool poll();                  // true once it is finished, well or badly
    bool done() const { return done_; }
    Frame take();                 // the picture; empty if it failed
    void cancel();                // stops waiting, and stops the program
    const std::string& error() const { return error_; }
    int waited_ms() const { return waited_ms_; }

private:
    int pid_ = -1;
    bool done_ = false;
    bool test_ = false;
    int waited_ms_ = 0;
    std::string path_;
    std::string error_;
};

// Only for the tests and the demo: the next still() answers with this.
void set_test_frame(const Frame& f);
void clear_test_frame();

} // namespace core::cam
