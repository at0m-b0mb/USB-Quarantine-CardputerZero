#include "panel.h"

#include "keys.h"
#include "logger.h"
#include "usb_roles.h"
#include "usbsw_frames.h"

#include <algorithm>
#include <cstdio>
#include <sys/stat.h>

#ifndef USB_QUARANTINE_VERSION
#define USB_QUARANTINE_VERSION "0.0.0"
#endif

namespace ui {

using core::Looks;
using core::Weight;
using core::usb::Role;
using Clock = std::chrono::steady_clock;

namespace {

// Whether a device that can type is held the moment it arrives. It lives
// here, not in the panel, because the app writes it to the settings file.
bool g_auto_hold = true;

constexpr int kDrawIntervalMs = 100;
constexpr int kScanIntervalMs = 500;
constexpr int kDemoFeedMs = 100;
constexpr int kDemoLeadMs = 900;   // the empty port, before a demo device "arrives"
constexpr int kListRow = 26;
constexpr int kListRows = view::kContentHeight / kListRow;   // 5

enum class Tone { Neutral, Good, Caution, Bad, Accent };

lv_obj_t* bare(lv_obj_t* parent) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

lv_obj_t* rect(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t bg) {
    lv_obj_t* o = bare(parent);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, bg, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}

lv_obj_t* text(lv_obj_t* parent, const std::string& s, const lv_font_t* font, lv_color_t color) {
    lv_obj_t* l = lv_label_create(parent);
    lv_label_set_text(l, s.c_str());
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    return l;
}

// A label that wraps to the column's width (flex children).
lv_obj_t* para(lv_obj_t* col, const std::string& s, const lv_font_t* font, lv_color_t color) {
    lv_obj_t* l = text(col, s, font, color);
    lv_obj_set_width(l, lv_pct(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    return l;
}

// A single line clipped with an ellipsis at a fixed width.
lv_obj_t* line(lv_obj_t* parent, const std::string& s, const lv_font_t* font, lv_color_t color,
               int x, int y, int w) {
    lv_obj_t* l = text(parent, s, font, color);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_width(l, w);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(l, lv_font_get_line_height(font));
    return l;
}

lv_color_t tone_color(const Colors& c, Tone t) {
    switch (t) {
        case Tone::Good: return c.good;
        case Tone::Caution: return c.warn;
        case Tone::Bad: return c.bad;
        case Tone::Accent: return c.brass;
        default: return c.text2;
    }
}

lv_color_t tone_tint(const Colors& c, Tone t) {
    switch (t) {
        case Tone::Good: return c.tint_good;
        case Tone::Caution: return c.tint_warn;
        case Tone::Bad: return c.tint_bad;
        case Tone::Accent: return c.tint_brass;
        default: return c.tint_plain;
    }
}

// The grade's colour. Red is kept for a device that can act by itself or that
// changed; amber for one that is more than it looks; brass for things worth
// knowing. Green says "nothing odd", and the page says the rest in words.
Tone grade_tone(char grade) {
    switch (grade) {
        case 'A': return Tone::Good;
        case 'B': case 'C': return Tone::Accent;
        case 'D': return Tone::Caution;
        default: return Tone::Bad;
    }
}

// A quiet rounded surface that stacks its children, full width of a column.
lv_obj_t* card(lv_obj_t* col, lv_color_t bg, int pad = 7) {
    lv_obj_t* o = bare(col);
    lv_obj_set_size(o, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(o, bg, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, 6, 0);
    lv_obj_set_style_pad_all(o, pad, 0);
    lv_obj_set_style_pad_row(o, 2, 0);
    lv_obj_set_flex_flow(o, LV_FLEX_FLOW_COLUMN);
    return o;
}

// A section starts with a small spaced capital label in brass: the only
// structure a long page needs. No boxes around sections.
lv_obj_t* section(lv_obj_t* col, const std::string& title, const Fonts& f, const Colors& c) {
    std::string up;
    for (char ch : title) {
        up.push_back(ch >= 'a' && ch <= 'z' ? static_cast<char>(ch - 32) : ch);
    }
    lv_obj_t* l = para(col, up, f.tiny, c.brass);
    lv_obj_set_style_text_letter_space(l, 1, 0);
    lv_obj_set_style_margin_top(l, 7, 0);
    return l;
}

// A state word on its own tint: the verdict in the list, a root step.
lv_obj_t* chip(lv_obj_t* parent, const std::string& word, const lv_font_t* font, lv_color_t fg, lv_color_t bg) {
    lv_obj_t* o = bare(parent);
    lv_obj_set_size(o, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(o, bg, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, 3, 0);
    lv_obj_set_style_pad_hor(o, 5, 0);
    lv_obj_set_style_pad_ver(o, 0, 0);
    text(o, word, font, fg);
    return o;
}

// A key drawn as the key: a face with a hairline edge sitting on a darker
// base one pixel taller, so it reads as a cap seen from the front, like the
// Cardputer's own keyboard.
lv_obj_t* keycap(lv_obj_t* parent, const std::string& k, const lv_font_t* font, const Colors& c) {
    lv_obj_t* base = bare(parent);
    lv_obj_set_size(base, LV_SIZE_CONTENT, 14);
    lv_obj_set_style_bg_color(base, c.border, 0);
    lv_obj_set_style_bg_opa(base, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(base, 3, 0);
    lv_obj_t* face = bare(base);
    lv_obj_set_size(face, LV_SIZE_CONTENT, 13);
    lv_obj_set_style_bg_color(face, c.button, 0);
    lv_obj_set_style_bg_opa(face, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(face, c.border, 0);
    lv_obj_set_style_border_width(face, 1, 0);
    lv_obj_set_style_radius(face, 3, 0);
    lv_obj_set_style_pad_hor(face, 4, 0);
    lv_obj_t* t = text(face, k, font, c.text);
    lv_obj_align(t, LV_ALIGN_LEFT_MID, 0, 0);
    return base;
}

// The USB-SW slider, moving: the device's real side edge (frames built from
// photos of it, usbsw_frames.c) with the white slider going from USB to HUB
// and the green light coming on when it gets there. The same picture the
// AirDriver app uses: anything plugged into the USB-A port needs the slider
// on HUB.
//
// One animation drives it: a value 0..kSwitchLoop ms, repeating, mapped to
// hold-left / slide / hold-right, and the image's source set to the frame for
// that moment (only when it changes). The image is the animation's object, so
// deleting the page deletes the animation with it.
constexpr int32_t kSwitchLoop = 3400;   // one full loop, ms
constexpr int32_t kSwitchHold = 1000;   // red only: still on USB
constexpr int32_t kSwitchSlide = 420;   // the slider moving right
// The empty list is not idle: the port is being watched. A ring that swells
// and fades round the drawn socket says so without a word.
void pulse_cb(void* var, int32_t t) {
    auto* ring = static_cast<lv_obj_t*>(var);
    const int32_t grow = (t * 10) / 1000;                 // 0..10 px each side
    lv_obj_set_size(ring, 34 + 2 * grow, 14 + 2 * grow);
    lv_obj_align(ring, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_border_opa(ring, static_cast<lv_opa_t>(200 - (t * 200) / 1000), 0);
}

void switch_anim_cb(void* var, int32_t t) {
    auto* img = static_cast<lv_obj_t*>(var);
    int frame = USBSW_FRAME_COUNT - 1;   // arrived: green lit
    if (t < kSwitchHold) {
        frame = 0;
    } else if (t < kSwitchHold + kSwitchSlide) {
        frame = 1 + ((t - kSwitchHold) * (USBSW_SLIDE_FRAMES - 1)) / kSwitchSlide;
        frame = std::min(frame, USBSW_SLIDE_FRAMES - 1);
    }
    const void* src = &usbsw_frames[frame];
    if (lv_image_get_src(img) != src) {
        lv_image_set_src(img, src);
    }
}

lv_obj_t* usb_switch(lv_obj_t* parent) {
    // The frames carry their own alpha (the device is cut out of the photo),
    // so the page's colour shows around it in light and dark mode alike.
    lv_obj_t* img = lv_image_create(parent);
    lv_image_set_src(img, &usbsw_frames[0]);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, img);
    lv_anim_set_exec_cb(&a, switch_anim_cb);
    lv_anim_set_values(&a, 0, kSwitchLoop);
    lv_anim_set_duration(&a, kSwitchLoop);
    lv_anim_set_path_cb(&a, lv_anim_path_linear);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
    return img;
}


std::string hex4(uint16_t v) {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%04X", v);
    return buf;
}

std::string capital(std::string s) {
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') {
        s[0] = static_cast<char>(s[0] - 32);
    }
    return s;
}

std::string lower_first(std::string s) {
    if (!s.empty() && s[0] >= 'A' && s[0] <= 'Z') {
        s[0] = static_cast<char>(s[0] + 32);
    }
    return s;
}

std::string speed_words(const std::string& mbit) {
    if (mbit.empty()) return {};
    if (mbit == "5000") return "5 Gbit/s";
    if (mbit == "10000") return "10 Gbit/s";
    if (mbit == "20000") return "20 Gbit/s";
    return mbit + " Mbit/s";
}

std::string usb_version(uint16_t bcd) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%u.%u", (bcd >> 8) & 0xFF, (bcd >> 4) & 0x0F);
    return buf;
}

std::string port_key(const core::usb::Attached& a) {
    char buf[24];
    std::snprintf(buf, sizeof(buf), ":%016llx", static_cast<unsigned long long>(core::usb::fingerprint(a.blob)));
    return a.port + buf;
}

Looks looks_at(int pick) {
    switch (pick) {
        case 0: return Looks::Drive;
        case 1: return Looks::Cable;
        case 2: return Looks::Keyboard;
        default: return Looks::Other;
    }
}

int pick_of(Looks l) {
    switch (l) {
        case Looks::Cable: return 1;
        case Looks::Keyboard: return 2;
        case Looks::Other: return 3;
        default: return 0;
    }
}

const char* looks_key(Looks l) {
    switch (l) {
        case Looks::Drive: return "drive";
        case Looks::Cable: return "cable";
        case Looks::Keyboard: return "keyboard";
        case Looks::Other: return "other";
        default: return "notsaid";
    }
}

// The name a row or a title gives a device: its own, or what it is.
std::string display_name(const core::usb::Attached& a, const core::usb::Device& d) {
    if (!a.product.empty()) {
        return a.product;
    }
    return capital(core::usb::roles_sentence(core::usb::roles_of(d)));
}

} // namespace

// --------------------------------------------------------------------------
// lifecycle

Panel::Panel(app::AssetManager& assets, Options opts) : assets_(assets), opts_(std::move(opts)) {
    lv_subject_init_int(&dark_subject_, opts_.dark ? 1 : 0);
    // dark_subject_ is never deinitialised: the simulator frame holds an
    // observer on it and removes that observer itself, after the panel.
}

void Panel::build() {
    g_auto_hold = opts_.auto_hold;
    model_.load(core::look::model_path());
    fonts_ = load_fonts(assets_);
    c_ = colors(opts_.dark);
    root_ = lv_screen_active();
    lv_obj_remove_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    rebuild();
}

void Panel::start() {
    started_ = Clock::now();
    last_tick_ = started_;
    scan_now();
    const int scenes = static_cast<int>(core::demo::scenes().size());
    if (opts_.demo_scene >= 1 && opts_.demo_scene <= scenes) {
        start_demo(opts_.demo_scene - 1);
    }
    on_ports_changed();
}

void Panel::set_dark(bool dark) {
    if (dark == opts_.dark) {
        return;
    }
    opts_.dark = dark;
    c_ = colors(dark);
    apply_lvgl_theme(lv_display_get_default(), dark, fonts_.body);
    lv_subject_set_int(&dark_subject_, dark ? 1 : 0);
    mark_dirty();
    rebuild();
}

bool Panel::busy() const {
    return demo_ >= 0 && flow_ == Flow::None && !have_subject_;
}

std::string Panel::state_line() const {
    static const char* pages[] = {"port", "attached", "limits"};
    static const char* flows[] = {"none", "picker", "verdict", "watch", "look"};
    std::string s = std::string("page=") + pages[static_cast<int>(page_)] + " flow=" + flows[static_cast<int>(flow_)];
    s += " demo=" + std::to_string(demo_ + 1);
    s += " attached=" + std::to_string(ports().attached().size());
    if (have_subject_) {
        s += " port=" + shown_.port + " looks=" + looks_key(looks_) + " gone=" + (gone_ ? "1" : "0");
        s += std::string(" changed=") + (changed_ ? "1" : "0") + " canwatch=" + (can_watch() ? "1" : "0") +
             " hold=" + (g_auto_hold ? "1" : "0");
        if (watched_) {
            s += " typed=" + std::to_string(watch_typing_.keys) + " held=" + (watch_held_ ? "1" : "0") +
                 " intents=" + std::to_string(intents_.size());
        }
        if (flow_ == Flow::Verdict) {
            s += std::string(" grade=") + verdict_.grade + " findings=" + std::to_string(verdict_.findings.size()) +
                 " word=\"" + verdict_.word + "\"";
        }
    }
    return s;
}

void Panel::open_page(Page p) {
    page_ = p;
    flow_ = Flow::None;
    mark_dirty();
}

void Panel::toast(const std::string& t, int ms) {
    toast_ = t;
    toast_until_ = Clock::now() + std::chrono::milliseconds(ms);
    mark_dirty();
}

// --------------------------------------------------------------------------
// the ports

void Panel::scan_now() {
    const std::string root = opts_.sysfs_root.empty() ? core::usb::kSysfsRoot : opts_.sysfs_root;
    struct stat st {};
    usb_readable_ = ::stat(root.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
    guard_ = core::usb::guard_state(root);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started_).count();
    tracker_.update(core::usb::scan(root), ms);
    next_scan_ = Clock::now() + std::chrono::milliseconds(kScanIntervalMs);
}

void Panel::refresh_verdict() {
    core::Subject s;
    s.device = device_;
    s.manufacturer = shown_.manufacturer;
    s.product = shown_.product;
    s.serial = shown_.serial;
    s.drivers = shown_.drivers;
    s.changed = changed_;
    s.earlier_roles = earlier_roles_;
    s.watched = watched_;
    s.watch_held = watch_held_;
    s.watch_seconds = (watch_ms_ + 500) / 1000;
    s.typing = watched_ ? &watch_typing_ : nullptr;
    s.intents = intents_;
    verdict_ = core::judge(s, looks_);
}

void Panel::take_subject(const core::usb::Attached& a) {
    end_watch();
    watched_ = false;
    watch_held_ = false;
    watch_typing_ = core::hid::Typing{};
    intents_.clear();
    watch_error_.clear();
    watch_ms_ = 0;
    have_subject_ = true;
    gone_ = false;
    shown_ = a;
    device_ = core::usb::parse(a.blob);
    changed_ = false;
    earlier_roles_.clear();
    if (const auto* was = ports().earlier(a.port)) {
        changed_ = true;
        earlier_roles_ = core::usb::roles_of(core::usb::parse(*was));
    }
    looks_ = Looks::NotSaid;
    pick_ = demo_ >= 0 ? pick_of(core::demo::scenes()[static_cast<size_t>(demo_)].looks) : 0;
    flow_ = Flow::Picker;
    mark_dirty();

    // A stick that types does it in the first seconds, while a person is
    // still reading the first screen. So the keys of anything that can type
    // are taken up at once, before anything is asked: by the time the owner
    // has said what it looks like, the typing would be over and gone into
    // whatever had the keyboard. What it looks like is asked afterwards.
    // A picture of it, taken while the watch runs: the camera answers the one
    // question the device itself cannot be asked. Only when it has been
    // taught, so it has something to compare against.
    have_frame_ = false;
    looked_ = false;
    if (!model_.empty() && core::cam::possible() && demo_ < 0) {
        begin_look(false);
    }

    auto_watch_print_ = 0;
    if (g_auto_hold && can_watch()) {
        auto_watch_print_ = core::usb::fingerprint(shown_.blob);
        begin_watch();
        if (flow_ == Flow::Watch) {
            watch_auto_ = true;
        }
    }
}

void Panel::on_ports_changed() {
    const core::usb::Tracker& tr = ports();
    seen_generation_ = tr.generation();
    if (have_subject_) {
        if (const core::usb::Attached* a = tr.find(shown_.port)) {
            // Still there, or back. If it came back as something else, the
            // reading changes under the reader, and says that it did.
            shown_ = *a;
            device_ = core::usb::parse(a->blob);
            gone_ = false;
            if (const auto* was = tr.earlier(a->port)) {
                changed_ = true;
                earlier_roles_ = core::usb::roles_of(core::usb::parse(*was));
            }
            refresh_verdict();
            // It has turned into something else on the same port. If what it
            // became can type, its keys are taken up now - this is the whole
            // trick: look like a drive until somebody trusts you, then be a
            // keyboard. Once per shape, so stopping the watch is final.
            const uint64_t print = core::usb::fingerprint(shown_.blob);
            if (changed_ && g_auto_hold && flow_ != Flow::Watch && print != auto_watch_print_ && can_watch()) {
                auto_watch_print_ = print;
                begin_watch();
                if (flow_ == Flow::Watch) {
                    watch_auto_ = true;
                    toast("It became something that can type", 3000);
                }
            }
        } else {
            gone_ = true;   // the reading stays: it is what it said while it was here
        }
    }
    if (const core::usb::Attached* n = tr.newest()) {
        const bool free_to_take = !have_subject_ || (gone_ && n->port != shown_.port);
        if (free_to_take && port_key(*n) != dismissed_) {
            from_list_ = false;
            page_ = Page::Port;
            take_subject(*n);
        }
    }
    const int count = static_cast<int>(tr.attached().size());
    cursor_ = std::clamp(cursor_, 0, std::max(0, count - 1));
    mark_dirty();
}

void Panel::dismiss() {
    dismissed_ = port_key(shown_);
    have_subject_ = false;
    gone_ = false;
    flow_ = Flow::None;
    page_ = from_list_ ? Page::Attached : Page::Port;
    from_list_ = false;
    mark_dirty();
}

void Panel::start_demo(int scene) {
    demo_ = scene;
    demo_ms_ = -kDemoLeadMs;
    demo_clock_ = 0;
    demo_tracker_ = core::usb::Tracker();
    demo_tracker_.update({}, 0);
    next_demo_feed_ = Clock::now();
    have_subject_ = false;
    gone_ = false;
    from_list_ = false;
    flow_ = Flow::None;
    page_ = Page::Port;
    seen_generation_ = demo_tracker_.generation();
    mark_dirty();
}

void Panel::leave_demo() {
    demo_ = -1;
    have_subject_ = false;
    gone_ = false;
    flow_ = Flow::None;
    page_ = Page::Port;
    on_ports_changed();
}

void Panel::tick() {
    const auto now = Clock::now();
    const int dt = static_cast<int>(
        std::clamp<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(now - last_tick_).count(), 0, 200));
    last_tick_ = now;

    if (demo_ >= 0) {
        // The scene's clock stands still while the question is on screen, so
        // a device that changes after three seconds changes where it can be
        // seen, not behind the picker.
        if (flow_ != Flow::Picker) {
            demo_ms_ += dt;
        }
        demo_clock_ += dt;
        if (now >= next_demo_feed_) {
            next_demo_feed_ = now + std::chrono::milliseconds(kDemoFeedMs);
            const auto& scene = core::demo::scenes()[static_cast<size_t>(demo_)];
            demo_tracker_.update(demo_ms_ < 0 ? std::vector<core::usb::Attached>{} : core::demo::at(scene, demo_ms_),
                                 demo_clock_);
        }
    } else if (now >= next_scan_) {
        scan_now();
    }
    if (flow_ == Flow::Watch) {
        watch_ms_ += dt;
        const bool was_settled = watch_settled();
        if (watch_typing_.keys > 0) {
            quiet_ms_ += dt;
        }
        poll_watch();
        if (watch_settled() != was_settled) {
            // It has stopped. Show what it did, not the keys it did it with.
            scroll_y_ = 0;
            mark_dirty();
        }
        // The figures move while it types, and the clock while it waits, so
        // the screen is redrawn on a cadence either way.
        const int every = watch_typing_.keys > 0 ? 200 : 500;
        if (watch_ms_ % every < dt) {
            mark_dirty();
        }
    }
    if (shot_.running() && shot_.poll()) {
        finish_look();
    }
    if (ports().generation() != seen_generation_) {
        on_ports_changed();
    }
    if (flow_ == Flow::Watch && gone_) {
        end_watch();
        refresh_verdict();
        flow_ = Flow::Verdict;
        toast("It was unplugged", 2600);
        mark_dirty();
    }
    if (!toast_.empty() && now > toast_until_) {
        toast_.clear();
        esc_armed_ = false;
        mark_dirty();
    }
    if (dirty_ && now - last_draw_ >= std::chrono::milliseconds(kDrawIntervalMs)) {
        rebuild();
    }
}

// --------------------------------------------------------------------------
// letting it type
//
// Nothing here starts by itself. The owner, holding the device, presses W on
// the reading of a device that can type. The app then takes that device's
// keyboard exclusively, so what it types reaches this box and nothing else,
// and gives it back the moment the owner presses Esc or the device leaves.

bool Panel::holds_by_default() { return g_auto_hold; }
void Panel::set_holds_by_default(bool on) { g_auto_hold = on; }

bool Panel::can_watch() const {
    if (!have_subject_ || gone_) {
        return false;
    }
    const auto roles = core::usb::roles_of(device_);
    const bool types = core::usb::has(roles, Role::Keyboard) || core::usb::has(roles, Role::Input) ||
                       core::usb::has(roles, Role::Pointer);
    return types && (demo_ >= 0 || core::hid::watching_possible());
}

void Panel::begin_watch() {
    watch_error_.clear();
    intents_.clear();
    last_intent_count_ = 0;
    demo_keys_fed_ = 0;
    watch_ms_ = 0;
    watch_began_ms_ = 0;
    watch_typing_ = core::hid::Typing{};
    steps_.clear();
    hosts_.clear();
    aimed_ = core::hid::Aimed::Unknown;
    quiet_ms_ = 0;
    watch_raw_ = false;
    watch_auto_ = false;
    scroll_y_ = 0;
    if (demo_ >= 0) {
        watch_.start_demo();
        watched_ = true;
        watch_held_ = true;
        flow_ = Flow::Watch;
        mark_dirty();
        return;
    }
    const std::string root = opts_.sysfs_root.empty() ? core::usb::kSysfsRoot : opts_.sysfs_root;
    watch_nodes_ = core::hid::inputs_of(shown_.port, root);
    if (!watch_.start(watch_nodes_, true)) {
        watch_error_ = watch_.error().empty() ? "its keyboard cannot be held here" : watch_.error();
        toast("Cannot hold it: " + watch_error_, 3200);
        return;
    }
    watched_ = true;
    watch_held_ = watch_.holding();
    if (!watch_held_) {
        watch_error_ = "its keys also reach the rest of the system";
    }
    flow_ = Flow::Watch;
    mark_dirty();
}

void Panel::end_watch() {
    if (watch_.running()) {
        watch_typing_ = watch_.typing();
        watch_.stop();
    }
    watch_nodes_.clear();
}

void Panel::poll_watch() {
    if (!watch_.running()) {
        return;
    }
    if (demo_ >= 0) {
        // The demo types from a script, at the speed a stick types.
        const core::demo::Script* s = core::demo::script_for(static_cast<std::size_t>(demo_));
        if (s) {
            const int64_t into = watch_ms_ - s->begins_ms;
            while (demo_keys_fed_ < s->keys.size() && s->keys[demo_keys_fed_].at_ms <= into) {
                watch_.feed(s->keys[demo_keys_fed_]);
                ++demo_keys_fed_;
            }
        }
    } else {
        watch_.poll(watch_ms_);
    }
    watch_typing_ = watch_.typing();
    // Reading what it typed is cheap, but not worth doing on a frame where
    // nothing arrived.
    if (watch_typing_.keys != last_intent_count_) {
        last_intent_count_ = watch_typing_.keys;
        quiet_ms_ = 0;
        intents_ = core::hid::intents_of(watch_typing_.text);
        steps_ = core::hid::steps_of(watch_typing_.text);
        aimed_ = core::hid::aimed_at(watch_typing_.text);
        hosts_ = core::hid::hosts_of(watch_typing_.text);
        mark_dirty();
    }
}

// --------------------------------------------------------------------------
// looking at it
//
// The one question the descriptors cannot answer is what the thing in your
// hand looks like, and until now the app had to ask. With a camera it can
// look for itself - but only once it has been shown what your own gear looks
// like, and it says plainly which it is doing.

void Panel::begin_look(bool by_hand) {
    look_by_hand_ = by_hand;
    look_error_.clear();
    if (!shot_.begin()) {
        look_error_ = shot_.error();
        if (by_hand) {
            toast("No picture: " + look_error_, 3000);
        }
        return;
    }
    looked_ = true;
    if (by_hand) {
        flow_ = Flow::Look;
    }
    mark_dirty();
}

void Panel::finish_look() {
    frame_ = shot_.take();
    look_error_ = shot_.error();
    have_frame_ = frame_.ok();
    if (!have_frame_) {
        if (look_error_.empty()) {
            look_error_ = "the camera gave nothing back";
        }
        mark_dirty();
        return;
    }
    guess_ = model_.guess(core::look::features_of(frame_));

    // LVGL wants the three bytes the other way round from the camera.
    preview_.resize(frame_.rgb.size());
    for (std::size_t i = 0; i + 2 < frame_.rgb.size(); i += 3) {
        preview_[i] = frame_.rgb[i + 2];
        preview_[i + 1] = frame_.rgb[i + 1];
        preview_[i + 2] = frame_.rgb[i];
    }
    preview_dsc_ = lv_image_dsc_t{};
    preview_dsc_.header.magic = LV_IMAGE_HEADER_MAGIC;
    preview_dsc_.header.cf = LV_COLOR_FORMAT_RGB888;
    preview_dsc_.header.w = static_cast<uint32_t>(frame_.width);
    preview_dsc_.header.h = static_cast<uint32_t>(frame_.height);
    preview_dsc_.header.stride = static_cast<uint32_t>(frame_.width) * 3;
    preview_dsc_.data = preview_.data();
    preview_dsc_.data_size = static_cast<uint32_t>(preview_.size());

    // It only overrules the owner when it is sure, and it says that it did.
    if (!look_by_hand_ && guess_.sure && looks_ == Looks::NotSaid) {
        looks_ = guess_.what;
        refresh_verdict();
        toast(std::string("The camera says it looks like ") + core::looks_words(looks_), 3200);
    }
    mark_dirty();
}

void Panel::teach_look(Looks what) {
    if (!have_frame_) {
        return;
    }
    model_.teach(what, core::look::features_of(frame_));
    model_.save(core::look::model_path());
    guess_ = model_.guess(core::look::features_of(frame_));
    const int n = model_.taught(what);
    toast("Taught: " + std::string(core::looks_words(what)) + " (" + std::to_string(n) +
              (n == 1 ? " picture)" : " pictures)"),
          2600);
    mark_dirty();
}

// --------------------------------------------------------------------------
// keys

void Panel::scroll(int dy) {
    if (!scroller_) {
        return;
    }
    lv_obj_scroll_by_bounded(scroller_, 0, -dy, LV_ANIM_OFF);
    scroll_y_ = lv_obj_get_scroll_y(scroller_);
    draw_scroll_hint();
}

bool Panel::key(uint32_t raw, bool long_pressed, bool repeat) {
    using namespace core::keys;
    const uint32_t k = nav(raw, Context::Navigate);
    const char ch = letter(k);

    // A held key repeats only where repeating is plainly what the hand wants:
    // moving through a list or a long page. Every answer is one press.
    if (repeat && (long_pressed || (k != kUp && k != kDown))) {
        return true;
    }
    if (long_pressed) {
        return false;
    }
    if (k != kEsc && esc_armed_) {
        esc_armed_ = false;
        toast_.clear();
        mark_dirty();
    }

    // The camera answers "what does it look like", so it is reachable from
    // every screen that asks it, and from the reading.
    // Letting it type is reachable from the question as well as the reading:
    // after a watch that caught nothing, the question is where the owner is.
    if (ch == 'w' && flow_ != Flow::Watch && flow_ != Flow::Look && can_watch()) {
        begin_watch();
        return true;
    }

    // Not C: on this keyboard C is the right arrow. P, for picture.
    if (ch == 'p' && flow_ != Flow::Look && flow_ != Flow::Watch && core::cam::possible()) {
        begin_look(true);
        return true;
    }

    switch (flow_) {
        case Flow::Picker:
            if (k == kUp) {
                pick_ = (pick_ + 3) % 4;
            } else if (k == kDown) {
                pick_ = (pick_ + 1) % 4;
            } else if (k >= '1' && k <= '4') {
                pick_ = static_cast<int>(k - '1');
                looks_ = looks_at(pick_);
                refresh_verdict();
                flow_ = Flow::Verdict;
            } else if (k == kEnter) {
                looks_ = looks_at(pick_);
                refresh_verdict();
                flow_ = Flow::Verdict;
            } else if (k == kEsc) {
                looks_ = Looks::NotSaid;
                refresh_verdict();
                flow_ = Flow::Verdict;
            } else {
                return false;
            }
            mark_dirty();
            return true;

        case Flow::Verdict:
            if (k == kUp) {
                scroll(-28);
            } else if (k == kDown) {
                scroll(28);
            } else if (ch == 'l') {
                pick_ = pick_of(looks_);
                flow_ = Flow::Picker;
                mark_dirty();
            } else if (k == kEnter && demo_ >= 0) {
                start_demo((demo_ + 1) % static_cast<int>(core::demo::scenes().size()));
            } else if (k == kEsc) {
                if (demo_ >= 0) {
                    leave_demo();
                } else {
                    dismiss();
                }
            } else {
                return false;
            }
            return true;

        case Flow::Watch:
            if (k == kEsc || k == kEnter) {
                // Both of these give the device its keys back.
                const bool nothing = watch_typing_.keys == 0;
                end_watch();
                refresh_verdict();
                // An automatic watch that caught nothing has not asked the one
                // question only the owner can answer, so it asks it now.
                flow_ = watch_auto_ && nothing && looks_ == Looks::NotSaid ? Flow::Picker : Flow::Verdict;
                scroll_y_ = 0;
                mark_dirty();
                return true;
            }
            if (ch == ' ' && !steps_.empty()) {
                watch_raw_ = !watch_raw_;
                scroll_y_ = 0;
                mark_dirty();
                return true;
            }
            if (k == kUp) {
                scroll(-26);
                return true;
            }
            if (k == kDown) {
                scroll(26);
                return true;
            }
            return false;

        case Flow::Look:
            if (k == kEsc || k == kEnter) {
                shot_.cancel();
                flow_ = have_subject_ ? Flow::Verdict : Flow::None;
                mark_dirty();
                return true;
            }
            if (ch == 'r' || ch == 'p') {
                begin_look(true);
                return true;
            }
            if (k >= '1' && k <= '4' && have_frame_) {
                static const Looks kinds[] = {Looks::Drive, Looks::Cable, Looks::Keyboard, Looks::Other};
                teach_look(kinds[k - '1']);
                return true;
            }
            return false;

        case Flow::None:
            break;
    }

    if (ch == 'h' && page_ == Page::Limits && flow_ == Flow::None) {
        g_auto_hold = !g_auto_hold;
        if (opts_.on_hold_changed) {
            opts_.on_hold_changed(g_auto_hold);
        }
        toast(g_auto_hold ? "A new keyboard is held at once" : "Nothing is held unless you ask", 2600);
        mark_dirty();
        return true;
    }

    if (k == kTab) {
        page_ = static_cast<Page>((static_cast<int>(page_) + 1) % 3);
        mark_dirty();
        return true;
    }
    if (k == kPrev) {
        page_ = static_cast<Page>((static_cast<int>(page_) + 2) % 3);
        mark_dirty();
        return true;
    }
    if (ch == 'd') {
        set_dark(!opts_.dark);
        return true;
    }
    if (ch == 't' && demo_ < 0) {
        start_demo(0);
        return true;
    }
    if (k == kEsc) {
        if (demo_ >= 0) {
            leave_demo();
        } else if (page_ != Page::Port) {
            page_ = Page::Port;
            mark_dirty();
        } else if (esc_armed_) {
            quit_ = true;
        } else {
            esc_armed_ = true;
            toast("Esc again to close");
        }
        return true;
    }
    if (page_ == Page::Attached) {
        const auto& list = ports().attached();
        const int n = static_cast<int>(list.size());
        if (k == kUp && n > 0) {
            cursor_ = (cursor_ + n - 1) % n;
            mark_dirty();
            return true;
        }
        if (k == kDown && n > 0) {
            cursor_ = (cursor_ + 1) % n;
            mark_dirty();
            return true;
        }
        if (k == kEnter && cursor_ < n) {
            from_list_ = true;
            take_subject(list[static_cast<size_t>(cursor_)]);
            return true;
        }
    }
    if (page_ == Page::Limits) {
        if (k == kUp) {
            scroll(-28);
            return true;
        }
        if (k == kDown) {
            scroll(28);
            return true;
        }
    }
    return false;
}

// --------------------------------------------------------------------------
// drawing

lv_obj_t* Panel::scroll_column(lv_obj_t* parent, int y, int h) {
    lv_obj_t* col = bare(parent);
    lv_obj_set_pos(col, 0, y);
    lv_obj_set_size(col, view::kScreenWidth, h);
    lv_obj_add_flag(col, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(col, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_left(col, view::kPad, 0);
    lv_obj_set_style_pad_right(col, view::kPad + 4, 0);
    lv_obj_set_style_pad_top(col, 6, 0);
    lv_obj_set_style_pad_bottom(col, 8, 0);
    lv_obj_set_style_pad_row(col, 3, 0);
    scroller_ = col;
    return col;
}

void Panel::draw_scroll_hint() {
    if (!scroller_) {
        return;
    }
    if (scroll_track_) {
        lv_obj_delete(scroll_track_);
        scroll_track_ = nullptr;
    }
    const int32_t top = lv_obj_get_scroll_top(scroller_);
    const int32_t bottom = lv_obj_get_scroll_bottom(scroller_);
    const int32_t h = lv_obj_get_height(scroller_);
    const int32_t total = top + h + bottom;
    if (total <= h + 2) {
        return;
    }
    const int32_t y0 = lv_obj_get_y(scroller_);
    scroll_track_ = rect(content_, view::kScreenWidth - 4, y0 + 3, 2, h - 6, c_.border);
    lv_obj_set_style_radius(scroll_track_, 1, 0);
    const int32_t th = std::max<int32_t>(12, (h - 6) * h / total);
    const int32_t ty = (h - 6 - th) * top / std::max<int32_t>(1, top + bottom);
    lv_obj_t* thumb = rect(scroll_track_, 0, ty, 2, th, c_.brass);
    lv_obj_set_style_radius(thumb, 1, 0);
}

bool Panel::scrolls() const {
    if (!scroller_) {
        return false;
    }
    return lv_obj_get_scroll_top(scroller_) > 0 || lv_obj_get_scroll_bottom(scroller_) > 0;
}

void Panel::rebuild() {
    dirty_ = false;
    last_draw_ = Clock::now();

    // Same view: keep the reader's place. A different view starts at the top.
    const std::string key = std::to_string(static_cast<int>(page_)) + ":" + std::to_string(static_cast<int>(flow_)) +
                            ":" + (flow_ == Flow::None ? std::string() : shown_.port);
    if (scroller_ && lv_obj_is_valid(scroller_) && key == view_key_) {
        scroll_y_ = lv_obj_get_scroll_y(scroller_);
    } else if (key != view_key_) {
        scroll_y_ = 0;
    }
    view_key_ = key;
    scroller_ = nullptr;
    scroll_track_ = nullptr;   // deleted with everything else below

    lv_obj_clean(root_);
    lv_obj_set_style_bg_color(root_, c_.body, 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);

    header_ = rect(root_, 0, 0, view::kScreenWidth, view::kHeaderHeight, c_.bar);
    content_ = bare(root_);
    lv_obj_set_pos(content_, 0, view::kContentTop);
    lv_obj_set_size(content_, view::kScreenWidth, view::kContentHeight);
    footer_ = rect(root_, 0, view::kScreenHeight - view::kFooterHeight, view::kScreenWidth,
                   view::kFooterHeight, c_.bar);

    draw_header();
    switch (flow_) {
        case Flow::Look: draw_look(content_); break;
        case Flow::Watch: draw_watch(content_); break;
        case Flow::Picker: draw_picker(content_); break;
        case Flow::Verdict: draw_verdict(scroll_column(content_, 0, view::kContentHeight)); break;
        case Flow::None:
            if (page_ == Page::Port) {
                draw_port(content_);
            } else if (page_ == Page::Attached) {
                draw_attached(content_);
            } else {
                draw_limits(scroll_column(content_, 0, view::kContentHeight));
            }
            break;
    }

    if (scroller_) {
        lv_obj_update_layout(scroller_);
        if (scroll_y_ > 0) {
            lv_obj_scroll_to_y(scroller_, scroll_y_, LV_ANIM_OFF);
        }
        draw_scroll_hint();
    }
    draw_footer();
}

void Panel::draw_header() {
    rect(header_, 0, view::kHeaderHeight - 1, view::kScreenWidth, 1, c_.border);
    lv_obj_t* word = text(header_, "Quarantine", fonts_.serif, c_.text);
    lv_obj_set_pos(word, view::kPad, 1);
    lv_obj_update_layout(word);

    int x = view::kPad + lv_obj_get_width(word) + 14;
    if (flow_ == Flow::Watch || flow_ == Flow::Look) {
        // The pages are not reachable from here, so the strip of them would
        // only be furniture. Say what this screen is instead.
        lv_obj_t* here = text(header_, flow_ == Flow::Look ? "Looking at it" : "Letting it type",
                              fonts_.strong, c_.text);
        lv_obj_set_pos(here, x, 4);
        if (flow_ == Flow::Watch && watch_typing_.keys > 0) {
            lv_obj_update_layout(here);
            lv_obj_t* dot = rect(header_, x + lv_obj_get_width(here) + 7, 9, 4, 4,
                                 watch_settled() ? c_.text2 : c_.bad);
            lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        }
    } else {

    const char* names[] = {"Port", "Attached", "Limits"};
    for (int i = 0; i < 3; ++i) {
        const bool on = static_cast<int>(page_) == i;
        lv_obj_t* t = text(header_, names[i], on ? fonts_.strong : fonts_.small, on ? c_.text : c_.text2);
        lv_obj_set_pos(t, x, 4);
        lv_obj_update_layout(t);
        const int w = lv_obj_get_width(t);
        if (on) {
            lv_obj_t* u = rect(header_, x, view::kHeaderHeight - 3, w, 2, c_.shine);
            lv_obj_set_style_radius(u, 1, 0);
        }
        x += w + 12;
    }
    }

    if (demo_ >= 0) {
        const std::string label = "DEMO " + std::to_string(demo_ + 1) + "/" + std::to_string(core::demo::scenes().size());
        lv_obj_t* badge = chip(header_, label, fonts_.mono, c_.brass, c_.tint_brass);
        lv_obj_align(badge, LV_ALIGN_RIGHT_MID, -view::kPad, -1);
    }
}

void Panel::draw_footer() {
    rect(footer_, 0, 0, view::kScreenWidth, 1, c_.border);
    lv_obj_t* row = bare(footer_);
    lv_obj_set_pos(row, view::kPad, 1);
    lv_obj_set_size(row, view::kScreenWidth - 2 * view::kPad, view::kFooterHeight - 1);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 4, 0);

    if (!toast_.empty()) {
        lv_obj_t* dot = bare(row);
        lv_obj_set_size(dot, 5, 5);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, c_.shine, 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        text(row, toast_, fonts_.small, c_.text);
        return;
    }

    // Only the keys that do something now.
    const char* arrows = "\xE2\x86\x91\xE2\x86\x93";
    const char* theme = opts_.dark ? "light" : "dark";
    std::vector<std::pair<std::string, std::string>> hints;
    switch (flow_) {
        case Flow::Picker:
            hints = {{arrows, "choose"}, {"Enter", "this one"}};
            if (can_watch()) {
                hints.push_back({"W", "let it type"});
            }
            if (core::cam::possible()) {
                hints.push_back({"P", "let it look"});
            }
            hints.push_back({"Esc", "not sure"});
            break;
        case Flow::Watch: {
            const bool typed = watch_typing_.keys > 0;
            hints.push_back({"Esc", typed ? "stop and judge" : "stop"});
            if (!steps_.empty()) {
                hints.push_back({"Space", watch_raw_ ? "what it did" : "what it typed"});
            }
            if (scrolls()) {
                hints.push_back({arrows, "read"});
            }
            break;
        }
        case Flow::Look:
            hints.push_back({"Esc", "back"});
            if (have_frame_) hints.push_back({"1-4", "tell it what this is"});
            hints.push_back({"R", "again"});
            break;
        case Flow::Verdict:
            if (can_watch()) hints.push_back({"W", "let it type"});
            if (core::cam::possible()) hints.push_back({"P", "look at it"});
            if (scrolls()) hints.push_back({arrows, "read"});
            hints.push_back({"L", "looks like"});
            if (demo_ >= 0) {
                hints.push_back({"Enter", "next"});
                hints.push_back({"Esc", "leave demo"});
            } else {
                hints.push_back({"Esc", "done"});
            }
            break;
        case Flow::None:
            if (demo_ >= 0) {
                hints = {{"Esc", "leave demo"}};
            } else if (page_ == Page::Port) {
                hints = {{"T", "try a demo"}, {"D", theme}, {"Tab", "next"}};
            } else if (page_ == Page::Attached) {
                const size_t n = ports().attached().size();
                if (n > 1) hints.push_back({arrows, "choose"});
                if (n > 0) hints.push_back({"Enter", "read it"});
                hints.push_back({"D", theme});
                hints.push_back({"Tab", "next"});
            } else {
                if (scrolls()) hints.push_back({arrows, "read"});
                hints.push_back({"T", "demo"});
                hints.push_back({"D", theme});
                hints.push_back({"Tab", "next"});
            }
            break;
    }
    for (size_t i = 0; i < hints.size(); ++i) {
        keycap(row, hints[i].first, fonts_.mono, c_);
        lv_obj_t* l = text(row, hints[i].second, fonts_.tiny, c_.text2);
        if (i + 1 < hints.size()) {
            lv_obj_set_style_margin_right(l, 6, 0);
        }
    }
}

// The device drawn as what it is: a USB plug, and behind it one block for
// each thing inside. A flash drive is a plug and one block. The block that
// has no business being there is the one in colour.
void Panel::draw_plug(lv_obj_t* parent, const std::vector<Role>& roles, Looks looks, bool small) {
    // A USB stick, drawn: the metal connector, the neck, and the body with
    // one block for each part the device says it has. The blocks are the
    // point of the drawing - a stick with a key block in it is the thing this
    // app exists to show - so they are inside the body, not floating beside it.
    const int h = small ? 13 : 17;
    const int shell_w = small ? 15 : 21;
    const int shell_h = small ? 10 : 14;

    lv_obj_t* row = bare(parent);
    lv_obj_set_size(row, LV_SIZE_CONTENT, h);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 0, 0);

    // The connector: a shell, the plastic tongue inside it, and its contacts.
    lv_obj_t* shell = bare(row);
    lv_obj_set_size(shell, shell_w, shell_h);
    lv_obj_set_style_border_color(shell, c_.text2, 0);
    lv_obj_set_style_border_width(shell, 1, 0);
    lv_obj_set_style_radius(shell, 1, 0);
    const int tongue_h = small ? 4 : 6;
    lv_obj_t* tongue = rect(shell, 2, shell_h - tongue_h - 2, shell_w - 7, tongue_h, c_.text2);
    lv_obj_set_style_bg_opa(tongue, LV_OPA_10, 0);
    lv_obj_set_style_border_color(tongue, c_.text2, 0);
    lv_obj_set_style_border_width(tongue, 1, 0);
    if (!small) {
        // The four contacts, in gold, the way they sit on the tongue.
        for (int i = 0; i < 4; ++i) {
            rect(shell, 4 + i * 3, shell_h - 5, 2, 2, c_.brass);
        }
    }

    // The neck between connector and body.
    lv_obj_t* neck = rect(row, 0, 0, small ? 2 : 3, small ? 6 : 8, c_.text2);
    lv_obj_set_style_bg_opa(neck, LV_OPA_40, 0);

    // The body, holding the blocks.
    lv_obj_t* body = bare(row);
    lv_obj_set_size(body, LV_SIZE_CONTENT, h);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_radius(body, small ? 2 : 4, 0);
    lv_obj_set_style_border_color(body, c_.border, 0);
    lv_obj_set_style_border_width(body, 1, 0);
    lv_obj_set_style_bg_color(body, c_.card, 0);
    lv_obj_set_style_bg_opa(body, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(body, 1, 0);
    lv_obj_set_style_pad_column(body, 1, 0);
    lv_obj_set_style_clip_corner(body, true, 0);

    const size_t limit = small ? 3u : 5u;
    if (roles.empty()) {
        lv_obj_t* blank = bare(body);
        lv_obj_set_size(blank, small ? 18 : 26, h - 4);
        lv_obj_t* q = text(blank, "?", fonts_.mono, c_.text2);
        lv_obj_align(q, LV_ALIGN_CENTER, 0, 0);
    }
    for (size_t i = 0; i < roles.size(); ++i) {
        const bool more = i == limit && roles.size() > limit;
        const bool odd = !more && core::out_of_place(roles[i], looks);
        const bool acts = roles[i] == Role::Keyboard || roles[i] == Role::Input;
        lv_obj_t* block = bare(body);
        lv_obj_set_size(block, LV_SIZE_CONTENT, h - 4);
        lv_obj_set_style_radius(block, small ? 1 : 2, 0);
        lv_obj_set_style_pad_hor(block, small ? 3 : 5, 0);
        lv_color_t ink = c_.brass;
        lv_color_t fill = c_.tint_brass;
        if (odd) {
            // The part that does not belong is the one the eye should find.
            ink = acts ? c_.bad : c_.warn;
            fill = acts ? c_.tint_bad : c_.tint_warn;
        }
        lv_obj_set_style_bg_color(block, fill, 0);
        lv_obj_set_style_bg_opa(block, LV_OPA_COVER, 0);
        if (odd && acts) {
            lv_obj_set_style_border_color(block, ink, 0);
            lv_obj_set_style_border_width(block, 1, 0);
        }
        const std::string word = more ? "+" + std::to_string(roles.size() - limit) : core::usb::role_tag(roles[i]);
        lv_obj_t* tx = text(block, word, fonts_.mono, ink);
        lv_obj_align(tx, LV_ALIGN_CENTER, 0, 0);
        if (more) {
            break;
        }
    }
    if (!small && !roles.empty()) {
        lv_obj_t* seam = bare(body);
        lv_obj_set_size(seam, 2, h - 6);
        lv_obj_set_style_bg_color(seam, c_.border, 0);
        lv_obj_set_style_bg_opa(seam, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(seam, 1, 0);
    }
}

void Panel::draw_port(lv_obj_t* area) {
    lv_obj_t* col = bare(area);
    lv_obj_set_size(col, lv_pct(100), lv_pct(100));
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(col, 4, 0);
    lv_obj_set_style_pad_hor(col, 18, 0);

    const bool demo = demo_ >= 0;
    if (!demo && !usb_readable_) {
        // Not a Cardputer, or a system that keeps USB away from programs: say
        // so, and do not draw a port that is not being watched.
        text(col, "No USB ports to read here", fonts_.serif, c_.text);
        lv_obj_t* s = text(col, "Nothing plugged into this machine can be read\nfrom here. The demo shows what a reading is.",
                           fonts_.small, c_.text2);
        lv_obj_set_style_text_align(s, LV_TEXT_ALIGN_CENTER, 0);
        return;
    }
    if (!demo && ports().attached().empty()) {
        // The Cardputer's own hub and network chip sit on the same USB, so a
        // bus with nothing on it means the USB-SW slider is on USB: the port
        // is not connected, and a stick could be plugged in all day unseen.
        lv_obj_set_style_pad_row(col, 2, 0);
        text(col, "USB ports are off: slide USB-SW to HUB", fonts_.serif, c_.text);
        usb_switch(col);
        lv_obj_t* line = bare(col);
        lv_obj_set_size(line, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(line, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(line, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(line, 3, 0);
        for (uint32_t led : {0x2FB55Au, 0xE0352Bu}) {
            lv_obj_t* dot = bare(line);
            lv_obj_set_size(dot, 7, 7);
            lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
            lv_obj_set_style_bg_color(dot, lv_color_hex(led), 0);
        }
        lv_obj_t* cap = text(line, "Green and red lit: the port is watched.", fonts_.small, c_.text2);
        lv_obj_set_style_margin_left(cap, 3, 0);
        return;
    }

    // A USB-A socket, drawn: the shell and its tongue, with a ring that
    // pulses round it while the port is watched.
    lv_obj_t* stage = bare(col);
    lv_obj_set_size(stage, 60, 36);
    lv_obj_t* ring = bare(stage);
    lv_obj_set_style_border_color(ring, c_.shine, 0);
    lv_obj_set_style_border_width(ring, 1, 0);
    lv_obj_set_style_radius(ring, 6, 0);
    lv_anim_t pulse;
    lv_anim_init(&pulse);
    lv_anim_set_var(&pulse, ring);
    lv_anim_set_exec_cb(&pulse, pulse_cb);
    lv_anim_set_values(&pulse, 0, 1000);
    lv_anim_set_duration(&pulse, 1600);
    lv_anim_set_repeat_delay(&pulse, 500);
    lv_anim_set_path_cb(&pulse, lv_anim_path_ease_out);
    lv_anim_set_repeat_count(&pulse, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&pulse);
    lv_obj_t* port = bare(stage);
    lv_obj_set_size(port, 34, 14);
    lv_obj_align(port, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_border_color(port, c_.brass, 0);
    lv_obj_set_style_border_width(port, 2, 0);
    lv_obj_set_style_radius(port, 2, 0);
    rect(port, 4, 3, 22, 4, c_.shine);

    text(col, "Plug it into the USB-A port", fonts_.serif, c_.text);
    lv_obj_t* s = text(col, "A stick, a cable, a gadget someone handed you.\nSee what it says it is before a computer has to.",
                       fonts_.small, c_.text2);
    lv_obj_set_style_text_align(s, LV_TEXT_ALIGN_CENTER, 0);

    // What is already there is said, so nothing attached goes unmentioned.
    std::string note;
    if (demo) {
        note = "Demo: " + lower_first(core::demo::scenes()[static_cast<size_t>(demo_)].title);
    } else {
        size_t later = 0;
        for (const auto& a : ports().attached()) {
            later += ports().here_at_start(a.port) ? 0 : 1;
        }
        const size_t before = ports().attached().size() - later;
        if (later > 0) {
            note = later == 1 ? "1 thing plugged in since is on the Attached page"
                              : std::to_string(later) + " things plugged in since are on the Attached page";
        } else {
            note = before == 1 ? "1 thing was attached before the app started"
                               : std::to_string(before) + " things were attached before the app started";
        }
    }
    lv_obj_t* n = text(col, note, fonts_.tiny, c_.text2);
    lv_obj_set_style_margin_top(n, 2, 0);
}

void Panel::draw_picker(lv_obj_t* area) {
    lv_obj_t* q = text(area, "What does it look like?", fonts_.serif, c_.text);
    lv_obj_set_pos(q, view::kPad, 4);
    std::string sub;
    if (demo_ >= 0) {
        sub = "In your hand: " + lower_first(core::demo::scenes()[static_cast<size_t>(demo_)].title);
    } else if (gone_) {
        sub = "It was unplugged. What did it look like?";
    } else {
        sub = "Something answered on port " + shown_.port + ". Say what you see.";
    }
    line(area, sub, fonts_.tiny, c_.text2, view::kPad, 24, view::kScreenWidth - 2 * view::kPad);

    const char* rows[] = {"A flash drive", "A cable or a charger", "A keyboard or a mouse", "Something else"};
    for (int i = 0; i < 4; ++i) {
        const int y = 40 + i * 22;
        const bool on = i == pick_;
        lv_obj_t* row = on ? rect(area, view::kPad, y, view::kScreenWidth - 2 * view::kPad, 20, c_.card) : bare(area);
        if (on) {
            lv_obj_set_style_radius(row, 5, 0);
            lv_obj_t* bar = rect(row, 0, 4, 3, 12, c_.shine);
            lv_obj_set_style_radius(bar, 1, 0);
        } else {
            lv_obj_set_pos(row, view::kPad, y);
            lv_obj_set_size(row, view::kScreenWidth - 2 * view::kPad, 20);
        }
        lv_obj_t* num = text(row, std::to_string(i + 1), fonts_.mono, c_.brass);
        lv_obj_set_pos(num, 10, 4);
        lv_obj_t* name = text(row, rows[i], on ? fonts_.title : fonts_.body, on ? c_.text : c_.text2);
        lv_obj_set_pos(name, 26, on ? 2 : 3);
    }
}

void Panel::draw_verdict(lv_obj_t* col) {
    const core::Verdict& v = verdict_;
    const Tone tone = grade_tone(v.grade);
    const int inner = view::kScreenWidth - 2 * view::kPad - 4;   // the column's width

    // The answer first: the grade, the word, and one sentence.
    lv_obj_t* hero = bare(col);
    lv_obj_set_size(hero, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(hero, tone_tint(c_, tone), 0);
    lv_obj_set_style_bg_opa(hero, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(hero, 6, 0);
    lv_obj_set_style_pad_all(hero, 7, 0);
    lv_obj_t* box = rect(hero, 0, 0, 34, 34, tone_color(c_, tone));
    lv_obj_set_style_radius(box, 5, 0);
    lv_obj_t* letter = text(box, std::string(1, v.grade), fonts_.serif_lg, c_.body);
    lv_obj_align(letter, LV_ALIGN_CENTER, 0, -1);
    const int tx = 43;
    const int tw = inner - 14 - tx;
    lv_obj_t* word = text(hero, v.word, fonts_.title, tone_color(c_, tone));
    lv_obj_set_pos(word, tx, -1);
    lv_obj_set_width(word, tw);
    lv_label_set_long_mode(word, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_update_layout(word);
    lv_obj_t* sentence = text(hero, v.sentence, fonts_.small, c_.text);
    lv_obj_set_pos(sentence, tx, lv_obj_get_height(word));
    lv_obj_set_width(sentence, tw);
    lv_label_set_long_mode(sentence, LV_LABEL_LONG_MODE_WRAP);
    if (v.grade == 'A') {
        // The best grade is the one most easily read as a promise.
        lv_obj_update_layout(sentence);
        lv_obj_t* own = text(hero, "By its own account. A device can lie.", fonts_.tiny, c_.text2);
        lv_obj_set_pos(own, tx, lv_obj_get_y(sentence) + lv_obj_get_height(sentence) + 1);
    }
    if (gone_) {
        para(col, "It has been unplugged. This is what it said while it was here.", fonts_.tiny, c_.text2);
    }

    // What is inside the plug, drawn.
    lv_obj_t* strip = bare(col);
    lv_obj_set_size(strip, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(strip, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(strip, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(strip, 8, 0);
    lv_obj_set_style_margin_top(strip, 5, 0);
    if (!v.roles.empty()) {
        draw_plug(strip, v.roles, looks_, false);
    }
    lv_obj_t* said = text(strip, looks_ == Looks::NotSaid ? "looks: not said" : std::string("looks like ") + core::looks_words(looks_),
                          fonts_.tiny, c_.text2);
    lv_obj_set_flex_grow(said, 1);
    lv_obj_set_style_text_align(said, LV_TEXT_ALIGN_RIGHT, 0);

    // The way to find out more than the descriptors can say: let it type.
    if (can_watch()) {
        lv_obj_t* invite = card(col, c_.tint_brass, 6);
        lv_obj_set_style_margin_top(invite, 5, 0);
        lv_obj_t* cap = keycap(invite, "W", fonts_.tiny, c_);
        lv_obj_set_pos(cap, 0, 4);
        lv_obj_update_layout(cap);
        const int ix = lv_obj_get_width(cap) + 7;
        lv_obj_t* h = text(invite, watched_ ? "Let it type again" : "Let it type", fonts_.strong, c_.text);
        lv_obj_set_pos(h, ix, 0);
        lv_obj_t* d = text(invite,
                           "Its keys are held here and reach nothing else. Watch what it types, and what it is after.",
                           fonts_.tiny, c_.text2);
        lv_obj_set_pos(d, ix, 13);
        lv_obj_set_width(d, inner - 14 - ix);
        lv_label_set_long_mode(d, LV_LABEL_LONG_MODE_WRAP);
    } else if (!watch_error_.empty()) {
        para(col, "It could not be held: " + watch_error_, fonts_.tiny, c_.text2);
    }

    section(col, "It calls itself", fonts_, c_);
    para(col, v.says, fonts_.small, c_.text);

    if (watched_ && !steps_.empty()) {
        section(col, "What it did, in order", fonts_, c_);
        int n = 0;
        for (const core::hid::Step& s : steps_) {
            ++n;
            lv_obj_t* row = bare(col);
            lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
            lv_obj_t* num = text(row, std::to_string(n), fonts_.mono, s.weight >= 2 ? c_.bad : c_.brass);
            lv_obj_set_pos(num, 0, 1);
            lv_obj_t* did = text(row, s.did, fonts_.small, c_.text);
            lv_obj_set_pos(did, 14, 0);
            lv_obj_set_width(did, inner - 14);
            lv_label_set_long_mode(did, LV_LABEL_LONG_MODE_WRAP);
        }
        if (aimed_ != core::hid::Aimed::Unknown) {
            para(col, std::string("It was written for ") + core::hid::aimed_name(aimed_) +
                          ". Held here, none of it ran.",
                 fonts_.tiny, c_.text2);
        }
    }

    if (!v.findings.empty()) {
        section(col, v.findings.size() == 1 ? "What stands out" : "What stands out, heaviest first", fonts_, c_);
        for (const core::Finding& f : v.findings) {
            lv_obj_t* row = bare(col);
            lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
            lv_obj_set_style_margin_top(row, 2, 0);
            lv_obj_t* mark = bare(row);
            lv_obj_set_pos(mark, 0, 4);
            lv_obj_set_size(mark, 6, 6);
            lv_obj_set_style_radius(mark, f.weight == Weight::Severe ? 1 : LV_RADIUS_CIRCLE, 0);
            if (f.weight == Weight::Severe || f.weight == Weight::Hard) {
                lv_obj_set_style_bg_color(mark, f.weight == Weight::Severe ? c_.bad : c_.warn, 0);
                lv_obj_set_style_bg_opa(mark, LV_OPA_COVER, 0);
            } else {
                lv_obj_set_style_border_color(mark, f.weight == Weight::Soft ? c_.brass : c_.text2, 0);
                lv_obj_set_style_border_width(mark, 1, 0);
            }
            lv_obj_t* title = text(row, f.title, fonts_.strong, c_.text);
            lv_obj_set_pos(title, 12, 0);
            lv_obj_t* detail = text(row, f.detail, fonts_.small, c_.text2);
            lv_obj_set_pos(detail, 12, 14);
            lv_obj_set_width(detail, inner - 12);
            lv_label_set_long_mode(detail, LV_LABEL_LONG_MODE_WRAP);
        }
    }

    auto kv = [&](const std::string& label, const std::string& value, const lv_font_t* font) {
        lv_obj_t* row = bare(col);
        lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
        lv_obj_t* l = text(row, label, fonts_.tiny, c_.text2);
        lv_obj_set_pos(l, 0, 1);
        lv_obj_t* val = text(row, value, font, c_.text);
        lv_obj_set_pos(val, 84, 0);
        lv_obj_set_width(val, inner - 84);
        lv_label_set_long_mode(val, LV_LABEL_LONG_MODE_WRAP);
    };

    if (device_.valid) {
        const auto parts = device_.active_interfaces();
        if (!parts.empty()) {
            section(col, parts.size() == 1 ? "The one part inside" : "The " + std::to_string(parts.size()) + " parts inside",
                    fonts_, c_);
            for (const core::usb::Interface* i : parts) {
                lv_obj_t* row = bare(col);
                lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
                lv_obj_t* num = text(row, std::to_string(i->number), fonts_.mono, c_.brass);
                lv_obj_set_pos(num, 0, 1);
                lv_obj_t* name = text(row, core::usb::class_name(*i), fonts_.small, c_.text);
                lv_obj_set_pos(name, 18, 0);
                const size_t eps = i->endpoints.size();
                lv_obj_t* count = text(row, std::to_string(eps) + (eps == 1 ? " pipe" : " pipes"), fonts_.mono, c_.text2);
                lv_obj_align(count, LV_ALIGN_TOP_RIGHT, 0, 1);
            }
        }

        section(col, "By its own account", fonts_, c_);
        const char* owner = core::usb::vendor_name(device_.vid);
        kv("Vendor number", hex4(device_.vid) + (owner[0] ? std::string("  ") + owner : std::string()), fonts_.mono_md);
        kv("Product number", hex4(device_.pid), fonts_.mono_md);
        kv("Serial", shown_.serial.empty() ? "none given" : shown_.serial, shown_.serial.empty() ? fonts_.small : fonts_.mono_md);
        if (!shown_.speed.empty()) {
            kv("Speed", speed_words(shown_.speed), fonts_.mono_md);
        }
        kv("Asks for", std::to_string(device_.max_power_ma()) + " mA", fonts_.mono_md);
        kv("USB version", usb_version(device_.bcd_usb), fonts_.mono_md);

        section(col, "On this Cardputer", fonts_, c_);
        kv("Port", shown_.port, fonts_.mono_md);
        std::string here;
        if (shown_.held) {
            here = "held back: nothing is using it";
        } else if (shown_.drivers.empty()) {
            here = "nothing here is using it";
        } else {
            here = "in use by ";
            for (size_t i = 0; i < shown_.drivers.size(); ++i) {
                here += (i ? ", " : "") + shown_.drivers[i];
            }
        }
        kv("Right now", here, fonts_.small);
    }

    section(col, "What this cannot see", fonts_, c_);
    for (const std::string& ceiling : v.ceilings) {
        para(col, ceiling, fonts_.small, c_.text2);
    }
}

// What it types goes into this box and nowhere else. Two views: while the
// keys are arriving, the keys themselves; once it stops, what it did.
bool Panel::watch_settled() const {
    return watch_typing_.keys > 0 && quiet_ms_ > 1200 && !steps_.empty();
}

void Panel::draw_watch(lv_obj_t* area) {
    const int inner = view::kScreenWidth - 2 * view::kPad;
    if (watch_settled() && !watch_raw_) {
        draw_watch_read(area, inner);
        return;
    }
    lv_obj_t* page = bare(area);
    lv_obj_set_pos(page, view::kPad, 0);
    lv_obj_set_size(page, inner, view::kContentHeight);
    draw_watch_live(page, inner);
}

void Panel::draw_watch_live(lv_obj_t* page, int inner) {
    const core::hid::Typing& ty = watch_typing_;
    const bool typed = ty.keys > 0;
    const bool machine = ty.machine_regular;

    // --- how much, how fast, how long, and whether its keys are held
    lv_obj_t* top = bare(page);
    lv_obj_set_pos(top, 0, 0);
    lv_obj_set_size(top, inner, 30);
    auto figure = [&](int x, const std::string& value, const std::string& label, lv_color_t colour) {
        lv_obj_t* v = text(top, value, fonts_.mono_lg, colour);
        lv_obj_set_pos(v, x, 0);
        lv_obj_t* l = text(top, label, fonts_.tiny, c_.text2);
        lv_obj_set_pos(l, x + 1, 16);
    };
    char secs[16];
    std::snprintf(secs, sizeof(secs), "%.1f", (typed ? ty.duration_ms() : watch_ms_) / 1000.0);
    figure(0, std::to_string(ty.keys), "keys", typed ? c_.text : c_.text_off);
    figure(74, typed ? std::to_string(ty.keys_per_second()) : "0", "a second",
           machine ? c_.bad : (typed ? c_.text : c_.text_off));
    figure(150, secs, "seconds", c_.text);
    lv_obj_t* badge = chip(top, watch_held_ ? "HELD" : "NOT HELD", fonts_.tiny,
                           watch_held_ ? c_.good : c_.warn, watch_held_ ? c_.tint_good : c_.tint_warn);
    lv_obj_align(badge, LV_ALIGN_TOP_RIGHT, 0, 1);


    // --- the pulse: a bar for each of the last keys, taller the faster it
    // came. A hand draws a ragged line; a stick draws a comb.
    lv_obj_t* pulse = bare(page);
    lv_obj_set_pos(pulse, 0, 32);
    lv_obj_set_size(pulse, inner, 14);
    if (ty.recent.empty()) {
        lv_obj_t* base = rect(pulse, 0, 13, inner, 1, c_.border);
        lv_obj_set_style_bg_opa(base, LV_OPA_60, 0);
        if (watch_auto_) {
            lv_obj_t* why = text(pulse, "It can type, so this opened by itself.", fonts_.tiny, c_.text2);
            lv_obj_set_pos(why, 0, 1);
        }
    } else {
        constexpr int kPitch = 4;
        const int room = (inner - 62) / kPitch;
        const int n = static_cast<int>(ty.recent.size());
        const int from = n > room ? n - room : 0;
        for (int i = from; i < n; ++i) {
            const int gap = ty.recent[static_cast<std::size_t>(i)];
            int h = 14 - gap / 14;          // 0 ms -> 14 px, 200 ms -> 0
            h = h < 2 ? 2 : (h > 14 ? 14 : h);
            lv_obj_t* bar = rect(pulse, (i - from) * kPitch, 14 - h, 2, h,
                                 gap < core::hid::kHumanFloorMs ? c_.bad : c_.brass);
            lv_obj_set_style_radius(bar, 1, 0);
        }
        if (ty.median_gap_ms > 0) {
            lv_obj_t* gap = text(pulse, std::to_string(ty.median_gap_ms) + " ms apart", fonts_.tiny,
                                 machine ? c_.bad : c_.text2);
            lv_obj_align(gap, LV_ALIGN_BOTTOM_RIGHT, 0, 1);
        }
    }

    // --- the box
    lv_obj_t* box = bare(page);
    lv_obj_set_pos(box, 0, 48);
    lv_obj_set_size(box, inner, 56);
    lv_obj_set_style_bg_color(box, c_.card, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 5, 0);
    lv_obj_set_style_border_color(box, machine ? c_.bad : c_.border, 0);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_set_style_pad_all(box, 5, 0);
    if (typed) {
        std::string shown = ty.text;
        for (char& ch : shown) {
            if (ch == '\n') {
                ch = ' ';          // one running line, so a wrap hides nothing
            }
        }
        constexpr std::size_t kFits = 186;
        if (shown.size() > kFits) {
            shown = "..." + shown.substr(shown.size() - kFits);
        }
        lv_obj_t* body = text(box, shown, fonts_.mono, c_.text);
        lv_obj_set_width(body, inner - 12);
        lv_label_set_long_mode(body, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_align(body, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    } else {
        lv_obj_t* waiting = text(box, watch_held_ ? "Its keys are held. Nothing typed yet."
                                                  : "Watching its keys. Nothing typed yet.",
                                 fonts_.small, c_.text2);
        lv_obj_align(waiting, LV_ALIGN_LEFT_MID, 0, -7);
        lv_obj_t* caret = rect(box, 0, 0, 6, 2, c_.brass);
        lv_obj_align(caret, LV_ALIGN_LEFT_MID, 0, 9);
        lv_obj_set_style_bg_opa(caret, (watch_ms_ / 500) % 2 ? LV_OPA_30 : LV_OPA_COVER, 0);
    }

    // --- what it is after, as it becomes readable
    lv_obj_t* foot = bare(page);
    lv_obj_set_pos(foot, 0, 107);
    lv_obj_set_size(foot, inner, 14);
    if (!intents_.empty()) {
        int x = 0;
        std::size_t shown = 0;
        for (const core::hid::Intent& i : intents_) {
            lv_obj_t* c = chip(foot, i.chip, fonts_.tiny, i.weight >= 2 ? c_.bad : c_.brass,
                               i.weight >= 2 ? c_.tint_bad : c_.tint_brass);
            lv_obj_update_layout(c);
            const int w = lv_obj_get_width(c);
            if (x + w > inner - 16) {
                lv_obj_delete(c);
                lv_obj_t* more = text(foot, "+" + std::to_string(intents_.size() - shown), fonts_.tiny, c_.text2);
                lv_obj_set_pos(more, x, 2);
                break;
            }
            lv_obj_set_pos(c, x, 0);
            x += w + 4;
            ++shown;
        }
    }

    // --- where its keys go, said plainly, the whole time
    lv_obj_t* where = text(page,
                           watch_held_ ? "Held here: nothing it types reaches this Cardputer."
                                       : "NOT held: its keys reach this Cardputer as well.",
                           fonts_.tiny, watch_held_ ? c_.brass : c_.warn);
    lv_obj_set_pos(where, 0, 121);
    lv_obj_set_width(where, inner);
}

// The picture, and what the app makes of it. Nothing here leaves the device:
// the frame is looked at, used, and dropped when the next one is taken.
void Panel::draw_look(lv_obj_t* area) {
    const int inner = view::kScreenWidth - 2 * view::kPad;
    lv_obj_t* page = bare(area);
    lv_obj_set_pos(page, view::kPad, 0);
    lv_obj_set_size(page, inner, view::kContentHeight);

    constexpr int kShotW = 128, kShotH = 96;
    lv_obj_t* well = bare(page);
    lv_obj_set_pos(well, 0, 2);
    lv_obj_set_size(well, kShotW, kShotH);
    lv_obj_set_style_bg_color(well, c_.card, 0);
    lv_obj_set_style_bg_opa(well, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(well, 4, 0);
    lv_obj_set_style_border_color(well, c_.border, 0);
    lv_obj_set_style_border_width(well, 1, 0);
    lv_obj_set_style_clip_corner(well, true, 0);

    if (have_frame_) {
        lv_obj_t* img = lv_image_create(well);
        lv_image_set_src(img, &preview_dsc_);
        lv_image_set_scale(img, 256 * kShotW / core::cam::kWidth);
        lv_obj_align(img, LV_ALIGN_CENTER, 0, 0);
        if (frame_.brightness() < 12) {
            lv_obj_t* dark = text(well, "too dark to see\nanything", fonts_.tiny, c_.warn);
            lv_obj_set_style_text_align(dark, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_align(dark, LV_ALIGN_CENTER, 0, 0);
        }
    } else {
        lv_obj_t* waiting = text(well, shot_.running() ? "taking a picture..."
                                                       : (look_error_.empty() ? "no picture" : look_error_),
                                 fonts_.tiny, c_.text2);
        lv_obj_set_width(waiting, kShotW - 12);
        lv_label_set_long_mode(waiting, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_text_align(waiting, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(waiting, LV_ALIGN_CENTER, 0, 0);
    }

    const int rx = kShotW + 10;
    const int rw = inner - rx;
    lv_obj_t* right = bare(page);
    lv_obj_set_pos(right, rx, 0);
    lv_obj_set_size(right, rw, view::kContentHeight - 20);

    if (model_.empty()) {
        lv_obj_t* h = text(right, "It has not been taught", fonts_.serif, c_.text);
        lv_obj_set_pos(h, 0, 0);
        lv_obj_set_width(h, rw);
        lv_label_set_long_mode(h, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_update_layout(h);
        lv_obj_t* d = text(right,
                           "Hold your own gear in front of the camera and say what it is with the number keys. "
                           "After two kinds it can start telling them apart - and it will only say so when the "
                           "answer is not a coin toss.",
                           fonts_.tiny, c_.text2);
        lv_obj_set_pos(d, 0, lv_obj_get_height(h) + 2);
        lv_obj_set_width(d, rw);
        lv_label_set_long_mode(d, LV_LABEL_LONG_MODE_WRAP);
    } else if (have_frame_) {
        const bool sure = guess_.sure;
        lv_obj_t* h = text(right, sure ? std::string("It looks like ") + core::looks_words(guess_.what)
                                       : "It cannot tell",
                           fonts_.serif, sure ? c_.text : c_.text2);
        lv_obj_set_pos(h, 0, 0);
        lv_obj_set_width(h, rw);
        lv_label_set_long_mode(h, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_update_layout(h);
        int y = lv_obj_get_height(h) + 1;

        // The figure, drawn: how far ahead the nearest kind is.
        lv_obj_t* track = rect(right, 0, y + 3, rw - 40, 4, c_.border);
        lv_obj_set_style_radius(track, 2, 0);
        const int fill = (rw - 40) * guess_.confidence / 100;
        if (fill > 0) {
            lv_obj_t* bar = rect(right, 0, y + 3, fill, 4, sure ? c_.brass : c_.text2);
            lv_obj_set_style_radius(bar, 2, 0);
        }
        lv_obj_t* pct = text(right, std::to_string(guess_.confidence) + "%", fonts_.mono, c_.text2);
        lv_obj_set_pos(pct, rw - 34, y);
        y += 13;
        lv_obj_t* why = text(right, guess_.why, fonts_.tiny, c_.text2);
        lv_obj_set_pos(why, 0, y);
        lv_obj_set_width(why, rw);
        lv_label_set_long_mode(why, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_update_layout(why);
        y += lv_obj_get_height(why) + 3;

        // What the device says of itself, against what it looks like.
        if (have_subject_) {
            const auto roles = core::usb::roles_of(device_);
            bool clash = false;
            for (Role r : roles) {
                clash = clash || core::out_of_place(r, sure ? guess_.what : Looks::NotSaid);
            }
            lv_obj_t* says = text(right, clash ? "It says it can type." : "It says it is " + core::usb::roles_sentence(roles) + ".",
                                  fonts_.tiny, clash ? c_.bad : c_.text2);
            lv_obj_set_pos(says, 0, y);
            lv_obj_set_width(says, rw);
            lv_label_set_long_mode(says, LV_LABEL_LONG_MODE_WRAP);
        }
    } else {
        lv_obj_t* h = text(right, shot_.running() ? "Looking" : "No picture", fonts_.serif, c_.text);
        lv_obj_set_pos(h, 0, 0);
        lv_obj_t* d = text(right,
                           shot_.running() ? "Hold the thing in front of the camera, in the light."
                                           : look_error_,
                           fonts_.tiny, c_.text2);
        lv_obj_set_pos(d, 0, 18);
        lv_obj_set_width(d, rw);
        lv_label_set_long_mode(d, LV_LABEL_LONG_MODE_WRAP);
    }

    // Teaching it, along the bottom.
    lv_obj_t* teach = bare(page);
    lv_obj_set_pos(teach, 0, view::kContentHeight - 16);
    lv_obj_set_size(teach, inner, 14);
    lv_obj_t* say = text(teach, have_frame_ ? "This is a:" : "", fonts_.tiny, c_.text2);
    lv_obj_set_pos(say, 0, 2);
    if (have_frame_) {
        static const char* const kWords[] = {"drive", "cable", "keyboard", "other"};
        int x = 52;
        for (int i = 0; i < 4; ++i) {
            lv_obj_t* cap = keycap(teach, std::to_string(i + 1), fonts_.tiny, c_);
            lv_obj_set_pos(cap, x, 0);
            lv_obj_update_layout(cap);
            x += lv_obj_get_width(cap) + 3;
            lv_obj_t* w = text(teach, kWords[i], fonts_.tiny, c_.text2);
            lv_obj_set_pos(w, x, 2);
            lv_obj_update_layout(w);
            x += lv_obj_get_width(w) + 9;
        }
    }
}

// What it did, in the order it did it: the payload, read back in words.
void Panel::draw_watch_read(lv_obj_t* area, int inner) {
    const core::hid::Typing& ty = watch_typing_;
    lv_obj_t* top = bare(area);
    lv_obj_set_pos(top, view::kPad, 2);
    lv_obj_set_size(top, inner, 28);

    lv_obj_t* title = text(top, "What it did", fonts_.serif, c_.text);
    lv_obj_set_pos(title, 0, 0);
    char figures[64];
    std::snprintf(figures, sizeof(figures), "%d keys  %d/s  %d ms", ty.keys, ty.keys_per_second(),
                  ty.median_gap_ms);
    lv_obj_t* fig = text(top, figures, fonts_.mono, ty.machine_regular ? c_.bad : c_.text2);
    lv_obj_align(fig, LV_ALIGN_TOP_RIGHT, 0, 3);

    std::string aimed = "Written for ";
    aimed += core::hid::aimed_name(aimed_);
    aimed += aimed_ == core::hid::Aimed::Unknown ? ". " : ", not for this Cardputer. ";
    aimed += watch_held_ ? "None of it ran: its keys were held." : "Its keys were not held.";
    lv_obj_t* sub = text(top, aimed, fonts_.tiny, c_.brass);
    lv_obj_set_pos(sub, 0, 17);
    lv_obj_set_width(sub, inner);

    lv_obj_t* col = scroll_column(area, 31, view::kContentHeight - 31);
    lv_obj_set_style_pad_top(col, 2, 0);
    lv_obj_set_style_pad_row(col, 5, 0);
    const int cw = view::kScreenWidth - 2 * view::kPad - 4;
    int n = 0;
    for (const core::hid::Step& s : steps_) {
        ++n;
        lv_obj_t* row = bare(col);
        lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
        lv_obj_t* num = text(row, std::to_string(n), fonts_.mono, s.weight >= 2 ? c_.bad : c_.brass);
        lv_obj_set_pos(num, 0, 1);
        lv_obj_t* did = text(row, s.did, fonts_.small, c_.text);
        lv_obj_set_pos(did, 14, 0);
        lv_obj_set_width(did, cw - 14);
        lv_label_set_long_mode(did, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_update_layout(did);
        lv_obj_t* raw = text(row, s.raw, fonts_.mono, c_.text2);
        lv_obj_set_pos(raw, 14, lv_obj_get_height(did) + 1);
        lv_obj_set_size(raw, cw - 14, 11);
        lv_label_set_long_mode(raw, LV_LABEL_LONG_MODE_DOTS);
    }
    if (!hosts_.empty()) {
        lv_obj_t* h = text(col, "It reached for " + hosts_.front() +
                                    (hosts_.size() > 1 ? " and " + std::to_string(hosts_.size() - 1) + " more" : "") +
                                    ". Nothing here looked it up.",
                           fonts_.tiny, c_.text2);
        lv_obj_set_width(h, cw);
        lv_label_set_long_mode(h, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_margin_top(h, 3, 0);
    }
}

void Panel::draw_attached(lv_obj_t* area) {
    const auto& list = ports().attached();
    const int n = static_cast<int>(list.size());
    if (n == 0) {
        lv_obj_t* t = text(area, demo_ < 0 && !usb_readable_ ? "No USB ports to read here" : "Nothing is attached",
                           fonts_.serif, c_.text);
        lv_obj_align(t, LV_ALIGN_CENTER, 0, -8);
        lv_obj_t* s = text(area, "Whatever is on the USB shows here, built in or plugged in.", fonts_.small, c_.text2);
        lv_obj_align(s, LV_ALIGN_CENTER, 0, 12);
        return;
    }
    int first = 0;
    if (n > kListRows) {
        first = std::clamp(cursor_ - kListRows / 2, 0, n - kListRows);
    }
    for (int r = 0; r < kListRows && first + r < n; ++r) {
        const core::usb::Attached& a = list[static_cast<size_t>(first + r)];
        const core::usb::Device d = core::usb::parse(a.blob);
        const bool on = first + r == cursor_;
        const int y = r * kListRow;
        lv_obj_t* row = on ? rect(area, 4, y + 1, view::kScreenWidth - 12, kListRow - 2, c_.card) : bare(area);
        if (on) {
            lv_obj_set_style_radius(row, 5, 0);
            lv_obj_t* bar = rect(row, 0, 5, 3, kListRow - 12, c_.shine);
            lv_obj_set_style_radius(bar, 1, 0);
        } else {
            lv_obj_set_pos(row, 4, y + 1);
            lv_obj_set_size(row, view::kScreenWidth - 12, kListRow - 2);
        }
        // The plug on the right, the name taking what is left; under the
        // name, where it sits and who it says made it.
        lv_obj_t* plug_box = bare(row);
        lv_obj_set_size(plug_box, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        draw_plug(plug_box, core::usb::roles_of(d), Looks::NotSaid, true);
        lv_obj_align(plug_box, LV_ALIGN_RIGHT_MID, -6, 0);
        lv_obj_update_layout(plug_box);
        const int name_w = view::kScreenWidth - 12 - 10 - lv_obj_get_width(plug_box) - 14;
        line(row, display_name(a, d), on ? fonts_.strong : fonts_.small, c_.text, 10, 0, name_w);
        lv_obj_t* where = text(row, a.port, fonts_.mono, c_.brass);
        lv_obj_set_pos(where, 10, 12);
        lv_obj_update_layout(where);
        std::string who = a.manufacturer;
        if (who.empty()) {
            who = core::usb::vendor_name(d.vid);
        }
        if (who.empty()) {
            who = "no maker named";
        }
        const bool before = ports().here_at_start(a.port);
        const int who_x = 10 + lv_obj_get_width(where) + 7;
        line(row, who + (before ? "" : "  \xC2\xB7  plugged in since"), fonts_.tiny, c_.text2, who_x, 12, name_w + 10 - who_x);
    }
    if (n > kListRows) {
        const int h = view::kContentHeight - 6;
        const int th = std::max(12, h * kListRows / n);
        const int ty = (h - th) * first / std::max(1, n - kListRows);
        lv_obj_t* track = rect(area, view::kScreenWidth - 4, 3, 2, h, c_.border);
        rect(track, 0, ty, 2, th, c_.brass);
    }
}

void Panel::draw_limits(lv_obj_t* col) {
    para(col, "A reading, not a clearance", fonts_.serif, c_.text);
    para(col, "Every USB device has to describe itself the moment it is plugged in: who made it and each part "
              "inside it. This app reads that description and compares it with what the thing looks like.",
         fonts_.small, c_.text);

    // The one thing on this page that can be changed, so it comes first.
    section(col, "Holding a keyboard", fonts_, c_);
    lv_obj_t* row = bare(col);
    lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_t* cap = keycap(row, "H", fonts_.tiny, c_);
    lv_obj_set_pos(cap, 0, 2);
    lv_obj_update_layout(cap);
    const int hx = lv_obj_get_width(cap) + 7;
    lv_obj_t* state = chip(row, g_auto_hold ? "ON" : "OFF", fonts_.tiny,
                           g_auto_hold ? c_.good : c_.text2, g_auto_hold ? c_.tint_good : c_.tint_plain);
    lv_obj_set_pos(state, hx, 0);
    lv_obj_t* what = text(row,
                          g_auto_hold
                              ? "A device that can type has its keys held the moment it is plugged in, before it "
                                "can type anything into this Cardputer. Turn it off and nothing is held unless you "
                                "press W."
                              : "Nothing is held unless you press W on a reading. A stick that types does it in "
                                "the first seconds, so turning this on is the only way to catch it.",
                          fonts_.tiny, c_.text2);
    lv_obj_set_pos(what, hx, 15);
    lv_obj_set_width(what, view::kScreenWidth - 2 * view::kPad - 4 - hx);
    lv_label_set_long_mode(what, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_update_layout(what);
    lv_obj_set_height(row, 15 + lv_obj_get_height(what));

    section(col, "What it cannot see", fonts_, c_);
    const char* blind[] = {
        "Whether the description is true. The device writes it, and can write anything.",
        "A part that wakes up later. It is watched while it stays plugged in here, and no longer.",
        "The files on a drive. None is opened.",
        "Anything electrical. A device built to burn out a port would burn out this one.",
    };
    for (const char* b : blind) {
        lv_obj_t* row = bare(col);
        lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
        lv_obj_t* dash = rect(row, 0, 6, 5, 1, c_.brass);
        (void)dash;
        lv_obj_t* t = text(row, b, fonts_.small, c_.text2);
        lv_obj_set_pos(t, 11, 0);
        lv_obj_set_width(t, view::kScreenWidth - 2 * view::kPad - 4 - 11);
        lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_WRAP);
    }

    section(col, "The grades", fonts_, c_);
    const std::pair<const char*, const char*> grades[] = {
        {"A", "Nothing odd in what it says."},
        {"B C", "Something worth knowing."},
        {"D", "It is more than it looks."},
        {"F", "It can act by itself, or it changed."},
    };
    for (const auto& g : grades) {
        lv_obj_t* row = bare(col);
        lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
        lv_obj_t* l = text(row, g.first, fonts_.mono_md, c_.brass);
        lv_obj_set_pos(l, 0, 0);
        lv_obj_t* t = text(row, g.second, fonts_.small, c_.text);
        lv_obj_set_pos(t, 30, 0);
    }
    para(col, "No grade says a device is harmless.", fonts_.small, c_.text2);

    section(col, "On this Cardputer", fonts_, c_);
    if (!usb_readable_) {
        para(col, "This machine's USB cannot be read from here, so only the demo works.", fonts_.small, c_.text2);
    } else if (guard_.known && guard_.holding) {
        para(col, "This system is set to hold new devices back until someone allows them.", fonts_.small, c_.text2);
    } else {
        para(col, "A device is put to use here the moment it is plugged in, as on any computer. This version "
                  "reads it; it does not hold it back.",
             fonts_.small, c_.text2);
    }
    para(col, "The app listens only to the keyboards that were there when it started, and no key in it does "
              "anything that cannot be undone.",
         fonts_.small, c_.text2);

    lv_obj_t* ver = para(col, std::string("USB Quarantine ") + USB_QUARANTINE_VERSION, fonts_.mono, c_.text2);
    lv_obj_set_style_margin_top(ver, 6, 0);
}

} // namespace ui
