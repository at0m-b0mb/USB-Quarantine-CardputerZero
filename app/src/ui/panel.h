// The whole app: three pages (the port, what is attached, what this cannot
// see) and the reading of one device, which goes picker -> verdict.
//
// It draws by rebuilding the visible content from state whenever the state
// changes. At 320x170 that is a few dozen objects, cheaper than keeping every
// widget in step by hand, and it means a screen can never show a value the
// state no longer holds.
//
// No key here does anything that cannot be undone. The thing plugged into the
// port may be a keyboard built to type on its own, and this app is the one
// program that must stay standing when it does.
#pragma once

#include "lvgl.h"

#include "camera.h"
#include "demo.h"
#include "hid_watch.h"
#include "look.h"
#include "intents.h"
#include "theme.h"
#include "usb_scan.h"
#include "verdict.h"

#include <chrono>
#include <functional>
#include <string>
#include <vector>

namespace app {
class AssetManager;
}

namespace ui {

struct Options {
    bool dark = false;
    std::string sysfs_root;   // empty: the real one
    int demo_scene = 0;       // 1..n: start in that demo scene
    bool auto_hold = true;    // hold a new keyboard's keys the moment it arrives
    std::function<void(bool)> on_hold_changed;   // the app writes it to the settings file
};

class Panel {
public:
    enum class Page { Port, Attached, Limits };
    enum class Flow { None, Picker, Verdict, Watch, Look };

    Panel(app::AssetManager& assets, Options opts);
    ~Panel() = default;

    void build();
    void start();
    // true when handled. `repeat` is a held key's autorepeat: it moves through
    // lists and long pages and is ignored everywhere else, so a held Enter is
    // still one decision.
    bool key(uint32_t key, bool long_pressed, bool repeat = false);
    void tick();   // every ~20 ms

    bool quit_requested() const { return quit_; }
    bool dark() const { return opts_.dark; }
    void set_dark(bool dark);
    lv_subject_t* dark_subject() { return &dark_subject_; }

    // For the screenshot/replay tooling: true while a demo scene has started
    // and its device has not arrived yet, so replayed keys wait for it.
    bool busy() const;
    bool loaded() const { return true; }
    // Where the app is, in one line, for the flow tests.
    std::string state_line() const;

    void open_page(Page p);

private:
    const core::usb::Tracker& ports() const { return demo_ >= 0 ? demo_tracker_ : tracker_; }
    void scan_now();
    void on_ports_changed();
    void take_subject(const core::usb::Attached& a);
    void refresh_verdict();
    void dismiss();
    // The owner asks for these two, on the device, and nothing else starts them.
    void begin_watch();
    void end_watch();
    void poll_watch();
    bool can_watch() const;

public:
    // Whether a device that can type has its keys held as soon as it arrives.
    // Saved with the theme; the Limits page turns it off.
    static bool holds_by_default();
    static void set_holds_by_default(bool on);

private:
    void start_demo(int scene);
    void leave_demo();
    void toast(const std::string& text, int ms = 2400);

    void mark_dirty() { dirty_ = true; }
    void rebuild();
    void draw_header();
    void draw_footer();
    void draw_port(lv_obj_t* area);
    void draw_picker(lv_obj_t* area);
    void draw_verdict(lv_obj_t* col);
    void draw_watch(lv_obj_t* area);
    void draw_look(lv_obj_t* area);
    void begin_look(bool by_hand);
    void finish_look();
    void teach_look(core::Looks what);
    void draw_watch_live(lv_obj_t* page, int inner);
    void draw_watch_read(lv_obj_t* area, int inner);
    bool watch_settled() const;   // it has stopped typing, and there is something to read
    void draw_attached(lv_obj_t* area);
    void draw_limits(lv_obj_t* col);
    void draw_plug(lv_obj_t* parent, const std::vector<core::usb::Role>& roles, core::Looks looks, bool small);
    lv_obj_t* scroll_column(lv_obj_t* parent, int y, int h);
    void draw_scroll_hint();
    bool scrolls() const;
    void scroll(int dy);

    app::AssetManager& assets_;
    Options opts_;
    Fonts fonts_;
    Colors c_;
    lv_subject_t dark_subject_{};

    lv_obj_t* root_ = nullptr;
    lv_obj_t* header_ = nullptr;
    lv_obj_t* content_ = nullptr;
    lv_obj_t* footer_ = nullptr;
    lv_obj_t* scroller_ = nullptr;
    lv_obj_t* scroll_track_ = nullptr;
    std::string view_key_;
    int32_t scroll_y_ = 0;
    bool dirty_ = true;
    std::chrono::steady_clock::time_point last_draw_{};

    Page page_ = Page::Port;
    Flow flow_ = Flow::None;
    bool quit_ = false;
    bool esc_armed_ = false;

    // the ports
    core::usb::Tracker tracker_;
    core::usb::Guard guard_;
    bool usb_readable_ = false;        // the sysfs folder exists
    std::chrono::steady_clock::time_point started_{};
    std::chrono::steady_clock::time_point next_scan_{};
    std::chrono::steady_clock::time_point last_tick_{};
    uint64_t seen_generation_ = ~0ull;

    // the demo
    int demo_ = -1;                    // scene index, -1 when off
    int demo_ms_ = 0;                  // into the scene; stands still while the picker is open
    int64_t demo_clock_ = 0;
    std::chrono::steady_clock::time_point next_demo_feed_{};
    core::usb::Tracker demo_tracker_;

    // the device being read
    bool have_subject_ = false;
    bool from_list_ = false;           // opened from the Attached page: Esc goes back there
    bool gone_ = false;                // unplugged while its reading is on screen
    core::usb::Attached shown_;
    core::Looks looks_ = core::Looks::NotSaid;
    core::Verdict verdict_;
    core::usb::Device device_;
    bool changed_ = false;             // this port showed something else a moment earlier
    std::vector<core::usb::Role> earlier_roles_;
    int pick_ = 0;
    std::string dismissed_;            // port and fingerprint of the reading last closed

    // letting it type
    core::hid::Watch watch_;
    std::vector<core::hid::Node> watch_nodes_;
    core::hid::Typing watch_typing_;          // kept after the watch is stopped
    std::vector<core::hid::Intent> intents_;
    bool watched_ = false;                    // a watch ran on this device
    bool watch_held_ = false;
    std::string watch_error_;
    int64_t watch_began_ms_ = 0;
    int watch_ms_ = 0;
    std::size_t demo_keys_fed_ = 0;
    int last_intent_count_ = 0;
    std::vector<core::hid::Step> steps_;
    core::hid::Aimed aimed_ = core::hid::Aimed::Unknown;
    std::vector<std::string> hosts_;
    int quiet_ms_ = 0;            // since the last key arrived
    bool watch_raw_ = false;      // the owner asked to see the keys themselves
    bool watch_auto_ = false;     // this watch opened on its own, not by a key press
    uint64_t auto_watch_print_ = 0;   // the device this opened on its own for, once

    // looking at it
    core::cam::Shot shot_;
    core::cam::Frame frame_;
    core::look::Model model_;
    core::look::Guess guess_;
    bool have_frame_ = false;
    bool look_by_hand_ = false;     // the owner asked for this picture
    bool looked_ = false;           // a picture has been taken for this device
    std::string look_error_;
    std::vector<uint8_t> preview_;  // the frame, in the order LVGL wants it
    lv_image_dsc_t preview_dsc_{};

    int cursor_ = 0;                   // Attached page

    std::string toast_;
    std::chrono::steady_clock::time_point toast_until_{};
};

} // namespace ui
