// FRIDAY's face, drawn live with LVGL instead of GIFs (stage 2 of our own firmware).
//
// Same look as her GIF faces (tools/robot_faces/draw_faces.py in the friday repo): pink eyes with a deeper
// pupil and two shines, a small pink mouth, blush ovals, on her warm dark #21171f screen. Face units from
// draw_faces.py are scaled by 1.3 px around the screen centre (120, 120).
//
// Alive bits: random blinks (sometimes a double blink), glancing around now and then, and dozing off after
// 30 s in standby with "z Z Z" floating up forever (no GIF, so almost no memory: "Jarvis" stays safe).
//
// Everything runs in one LVGL timer (LVGL task, display already locked). Public methods must be called
// with the display locked (DisplayLockGuard), like every other LVGL call.

#pragma once

#include <lvgl.h>
#include <esp_random.h>

#include <cstdint>
#include <cstring>

namespace friday {

class FridayFace {
public:
    void Create(lv_obj_t* parent) {
        root_ = lv_obj_create(parent);
        lv_obj_remove_style_all(root_);
        lv_obj_set_size(root_, kScreen, kScreen);
        lv_obj_set_pos(root_, 0, 0);
        Plain(root_);

        // blush first, so the eyes/mouth are drawn above it
        for (int side = 0; side < 2; side++) {
            blush_[side] = Blob(root_, 39, 21, kBlush, LV_OPA_70);
            lv_obj_set_pos(blush_[side], side == 0 ? 31 : 170, 139);
        }

        for (int side = 0; side < 2; side++) {
            Eye& eye = eyes_[side];
            eye.cx = side == 0 ? 81 : 159;
            eye.cy = 110;
            eye.body = Blob(root_, kEyeW, kEyeH, kEyeColor);
            eye.pupil = Blob(eye.body, 27, 39, kEyeDeep);
            eye.shine_big = Blob(eye.body, 16, 16, kShine);
            eye.shine_small = Blob(eye.body, 8, 8, kShine);
        }

        mouth_arc_ = lv_arc_create(root_);
        lv_obj_remove_style_all(mouth_arc_);
        Plain(mouth_arc_);
        lv_obj_set_style_arc_color(mouth_arc_, lv_color_hex(kMouth), LV_PART_MAIN);
        lv_obj_set_style_arc_opa(mouth_arc_, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_arc_rounded(mouth_arc_, true, LV_PART_MAIN);
        lv_obj_set_style_arc_opa(mouth_arc_, LV_OPA_TRANSP, LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(mouth_arc_, LV_OPA_TRANSP, LV_PART_KNOB);

        mouth_o_ = Blob(root_, 16, 20, kMouth, LV_OPA_TRANSP);
        lv_obj_set_style_border_color(mouth_o_, lv_color_hex(kMouth), 0);
        lv_obj_set_style_border_width(mouth_o_, 3, 0);
        lv_obj_set_style_border_opa(mouth_o_, LV_OPA_COVER, 0);
        lv_obj_set_pos(mouth_o_, 112, 158);

        mouth_flat_ = Blob(root_, 20, 5, kMouth);
        lv_obj_set_pos(mouth_flat_, 110, 165);

        for (int i = 0; i < kZzCount; i++) {
            zz_[i] = lv_label_create(root_);
            lv_label_set_text(zz_[i], i == 0 ? "z" : "Z");
            lv_obj_set_style_text_color(zz_[i], lv_color_hex(kMouth), 0);
            lv_obj_add_flag(zz_[i], LV_OBJ_FLAG_HIDDEN);
        }

        // thought dots: small to big, going up towards the top right (where her eyes look while thinking)
        const int dot_x[3] = {166, 179, 191}, dot_y[3] = {94, 77, 58}, dot_size[3] = {8, 11, 14};
        for (int i = 0; i < 3; i++) {
            dots_[i] = Blob(root_, dot_size[i], dot_size[i], kMouth, LV_OPA_40);
            lv_obj_set_pos(dots_[i], dot_x[i], dot_y[i]);
            lv_obj_add_flag(dots_[i], LV_OBJ_FLAG_HIDDEN);
        }

        uint32_t now = lv_tick_get();
        next_blink_ = now + Random(1500, 4000);
        next_look_ = now + Random(3000, 7000);
        created_ = true;
        SetMood("neutral");
        timer_ = lv_timer_create(TickCallback, kTickMs, this);
    }

    bool created() const { return created_; }

    // Emotion names come from the server (FRIDAY's mood tags) or from the firmware ("neutral", "sleepy").
    void SetMood(const char* emotion) {
        if (!created_ || emotion == nullptr) {
            return;
        }
        Mood mood = MoodFor(emotion);
        if (mood == mood_) {
            return;
        }
        mood_ = mood;
        Apply();
    }

    // "Standby" status = idle: she dozes off after kDozeMs and wakes as soon as anything else happens.
    void SetStandby(bool standby) {
        if (!created_ || standby == standby_) {
            return;
        }
        standby_ = standby;
        standby_since_ = lv_tick_get();
        if (!standby && dozing_) {
            dozing_ = false;
            Apply();
        }
    }

private:
    enum class Mood { kNeutral, kHappy, kLaughing, kLoving, kEmbarrassed, kSad, kSurprised, kThinking, kSleepy };

    struct Eye {
        lv_obj_t* body = nullptr;
        lv_obj_t* pupil = nullptr;
        lv_obj_t* shine_big = nullptr;
        lv_obj_t* shine_small = nullptr;
        int cx = 0;
        int cy = 0;
    };

    static constexpr int kScreen = 240;
    static constexpr int kEyeW = 49;
    static constexpr int kEyeH = 68;
    static constexpr int kClosedH = 6;
    static constexpr uint32_t kTickMs = 40;
    static constexpr uint32_t kDozeMs = 30000;
    static constexpr int kZzCount = 3;
    static constexpr uint32_t kZzCycleMs = 3000;

    static constexpr uint32_t kEyeColor = 0xff5c8a;
    static constexpr uint32_t kEyeDeep = 0xd93670;
    static constexpr uint32_t kShine = 0xfff6e0;
    static constexpr uint32_t kMouth = 0xffb3c7;
    static constexpr uint32_t kBlush = 0xff8fb1;
    static constexpr uint32_t kBlushStrong = 0xff7aa2;

    lv_obj_t* root_ = nullptr;
    Eye eyes_[2];
    lv_obj_t* blush_[2] = {nullptr, nullptr};
    lv_obj_t* mouth_arc_ = nullptr;
    lv_obj_t* mouth_o_ = nullptr;
    lv_obj_t* mouth_flat_ = nullptr;
    lv_obj_t* zz_[kZzCount] = {nullptr, nullptr, nullptr};
    lv_obj_t* dots_[3] = {nullptr, nullptr, nullptr};   // thinking: little thought dots, lighting up in turn
    lv_timer_t* timer_ = nullptr;

    bool created_ = false;
    Mood mood_ = Mood::kSleepy;     // anything but neutral, so the first SetMood("neutral") draws
    bool standby_ = false;
    bool dozing_ = false;
    uint32_t standby_since_ = 0;

    uint32_t next_blink_ = 0;
    uint32_t blink_start_ = 0;
    bool blinking_ = false;
    int blink_level_ = 0;           // 0 = open .. 1000 = closed
    uint32_t next_look_ = 0;
    int look_x_ = 0;
    int look_y_ = 0;

    static uint32_t Random(uint32_t low, uint32_t high) { return low + esp_random() % (high - low + 1); }

    static void Plain(lv_obj_t* obj) {
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    }

    static lv_obj_t* Blob(lv_obj_t* parent, int w, int h, uint32_t color, lv_opa_t opa = LV_OPA_COVER) {
        lv_obj_t* obj = lv_obj_create(parent);
        lv_obj_remove_style_all(obj);
        Plain(obj);
        lv_obj_set_size(obj, w, h);
        lv_obj_set_style_radius(obj, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
        lv_obj_set_style_bg_opa(obj, opa, 0);
        return obj;
    }

    static void Show(lv_obj_t* obj, bool visible) {
        if (visible) {
            lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
        }
    }

    static bool Is(const char* emotion, const char* name) { return std::strcmp(emotion, name) == 0; }

    static Mood MoodFor(const char* e) {
        if (Is(e, "happy") || Is(e, "cool") || Is(e, "confident") || Is(e, "winking") || Is(e, "relaxed") ||
            Is(e, "delicious") || Is(e, "silly")) {
            return Mood::kHappy;
        }
        if (Is(e, "laughing") || Is(e, "funny")) {
            return Mood::kLaughing;
        }
        if (Is(e, "loving") || Is(e, "kissy")) {
            return Mood::kLoving;
        }
        if (Is(e, "embarrassed")) {
            return Mood::kEmbarrassed;
        }
        if (Is(e, "sad") || Is(e, "crying") || Is(e, "angry")) {
            return Mood::kSad;
        }
        if (Is(e, "surprised") || Is(e, "shocked")) {
            return Mood::kSurprised;
        }
        if (Is(e, "thinking") || Is(e, "confused")) {
            return Mood::kThinking;
        }
        if (Is(e, "sleepy")) {
            return Mood::kSleepy;
        }
        return Mood::kNeutral;
    }

    bool EyesClosed() const { return mood_ == Mood::kSleepy || dozing_; }

    // mouth as an arc: circle of radius r centred at (cx, cy), drawn between two angles (0 = right, 90 = down)
    void MouthArc(int cx, int cy, int r, int width, int start, int end) {
        lv_obj_set_size(mouth_arc_, 2 * r, 2 * r);
        lv_obj_set_pos(mouth_arc_, cx - r, cy - r);
        lv_obj_set_style_arc_width(mouth_arc_, width, LV_PART_MAIN);
        lv_arc_set_bg_angles(mouth_arc_, start, end);
        Show(mouth_arc_, true);
    }

    void Apply() {
        Show(mouth_arc_, false);
        Show(mouth_o_, false);
        Show(mouth_flat_, false);

        bool blush = mood_ == Mood::kHappy || mood_ == Mood::kLaughing || mood_ == Mood::kLoving ||
                     mood_ == Mood::kEmbarrassed;
        bool strong = mood_ == Mood::kLaughing || mood_ == Mood::kEmbarrassed;
        for (lv_obj_t* b : blush_) {
            Show(b, blush && !dozing_);
            lv_obj_set_style_bg_color(b, lv_color_hex(strong ? kBlushStrong : kBlush), 0);
            lv_obj_set_style_bg_opa(b, strong ? LV_OPA_90 : LV_OPA_70, 0);
        }

        if (dozing_) {
            MouthArc(120, 156, 16, 5, 43, 137);
        } else {
            switch (mood_) {
                case Mood::kHappy:
                case Mood::kLoving:
                    MouthArc(120, 164, 18, 6, 15, 165);
                    break;
                case Mood::kLaughing:
                    MouthArc(120, 160, 22, 8, 10, 170);
                    break;
                case Mood::kSad:
                    MouthArc(120, 182, 16, 5, 225, 315);
                    break;
                case Mood::kSurprised:
                    lv_obj_set_size(mouth_o_, 16, 20);
                    lv_obj_set_pos(mouth_o_, 112, 158);
                    Show(mouth_o_, true);
                    break;
                case Mood::kThinking:
                    // 6 Dec: the flat line + eyes up looked annoyed ("why is she mad?"), the little "o" wasn't cute
                    // either. Now: a small soft smile a bit to the side + thought dots lighting up in turn.
                    MouthArc(124, 154, 14, 5, 40, 140);
                    break;
                default:  // neutral, embarrassed, sleepy: her small soft smile
                    MouthArc(120, 156, 16, 5, 43, 137);
                    break;
            }
        }

        if (mood_ == Mood::kThinking) {
            look_x_ = 5;
            look_y_ = -5;
        } else if (mood_ == Mood::kEmbarrassed) {
            look_x_ = 4;
            look_y_ = 5;
        } else if (mood_ == Mood::kSad) {
            look_x_ = 0;
            look_y_ = 4;
        }
        for (int i = 0; i < kZzCount; i++) {
            Show(zz_[i], dozing_);
        }
        for (lv_obj_t* dot : dots_) {
            Show(dot, mood_ == Mood::kThinking && !dozing_);
        }
        blinking_ = false;
        blink_level_ = 0;
        DrawEyes();
    }

    void DrawEyes() {
        bool closed = EyesClosed();
        int level = closed ? 1000 : blink_level_;
        int h = kEyeH - (kEyeH - kClosedH) * level / 1000;
        for (Eye& eye : eyes_) {
            int cy = eye.cy + (closed ? 6 : 0);
            lv_obj_set_size(eye.body, kEyeW, h);
            lv_obj_set_pos(eye.body, eye.cx - kEyeW / 2, cy - h / 2);
            bool details = level < 300;
            Show(eye.pupil, details);
            Show(eye.shine_big, details);
            Show(eye.shine_small, details);
            if (details) {
                // pupil follows 60% of the glance, shines the full glance (like draw_faces.py)
                lv_obj_set_pos(eye.pupil, (kEyeW - 27) / 2 + look_x_ * 6 / 10, (h - 39) / 2 + 5 + look_y_ * 6 / 10);
                lv_obj_set_pos(eye.shine_big, 8 + look_x_, h / 2 - 22 + look_y_);
                lv_obj_set_pos(eye.shine_small, 28 + look_x_, h / 2 + 3 + look_y_);
            }
        }
    }

    static void TickCallback(lv_timer_t* timer) {
        static_cast<FridayFace*>(lv_timer_get_user_data(timer))->Tick();
    }

    void Tick() {
        uint32_t now = lv_tick_get();

        if (standby_ && !dozing_ && now - standby_since_ >= kDozeMs) {
            dozing_ = true;
            Apply();
        }
        if (dozing_) {
            FloatZz(now);
            return;
        }
        if (EyesClosed()) {
            return;
        }
        if (mood_ == Mood::kThinking) {
            PulseDots(now);
        }

        bool redraw = false;
        if (!blinking_ && (int32_t)(now - next_blink_) >= 0) {
            blinking_ = true;
            blink_start_ = now;
            // one in five blinks is a double blink
            next_blink_ = now + (Random(1, 5) == 1 ? 350 : Random(2500, 6000));
        }
        if (blinking_) {
            uint32_t t = now - blink_start_;
            int level;
            if (t < 80) {
                level = (int)(t * 1000 / 80);                   // closing
            } else if (t < 200) {
                level = 1000 - (int)((t - 80) * 1000 / 120);    // opening
            } else {
                level = 0;
                blinking_ = false;
            }
            if (level != blink_level_) {
                blink_level_ = level;
                redraw = true;
            }
        }

        bool free_look = mood_ != Mood::kThinking && mood_ != Mood::kEmbarrassed && mood_ != Mood::kSad;
        if (free_look && (int32_t)(now - next_look_) >= 0) {
            if (Random(1, 2) == 1) {
                look_x_ = 0;
                look_y_ = 0;
            } else {
                look_x_ = (int)Random(0, 10) - 5;
                look_y_ = (int)Random(0, 6) - 3;
            }
            next_look_ = now + Random(3000, 8000);
            redraw = true;
        }

        if (redraw) {
            DrawEyes();
        }
    }

    // thinking: the dots light up one after another (small -> big), then all fade, every 1.5 s
    void PulseDots(uint32_t now) {
        uint32_t step = (now % 1500) / 300;              // 0,1,2 = dots lighting up; 3,4 = all lit, then rest
        for (int i = 0; i < 3; i++) {
            lv_opa_t opa = (step <= 3 && (uint32_t)i <= step) ? LV_OPA_COVER : LV_OPA_30;
            if (lv_obj_get_style_bg_opa(dots_[i], LV_PART_MAIN) != opa) {
                lv_obj_set_style_bg_opa(dots_[i], opa, 0);
            }
        }
    }

    // "z Z Z" drifting up and to the right from above her eyes, fading in and out, forever
    void FloatZz(uint32_t now) {
        for (int i = 0; i < kZzCount; i++) {
            uint32_t phase = (now + i * (kZzCycleMs / kZzCount)) % kZzCycleMs;   // 0..cycle
            int p = (int)(phase * 1000 / kZzCycleMs);                           // 0..1000
            lv_obj_set_pos(zz_[i], 150 + p * 30 / 1000, 80 - p * 50 / 1000);
            int opa = p < 200 ? p * 255 / 200 : (p > 700 ? (1000 - p) * 255 / 300 : 255);
            lv_obj_set_style_text_opa(zz_[i], (lv_opa_t)opa, 0);
        }
    }
};

}  // namespace friday
