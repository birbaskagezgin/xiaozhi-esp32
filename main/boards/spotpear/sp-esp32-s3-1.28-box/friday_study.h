// FRIDAY's study screen (7 Dec, his finals): the server's study session shown on her round screen.
//
// A ring around the edge empties as the phase runs out (pink = focus, mint = break), a big countdown in the middle,
// "FOCUS 1/3" / "BREAK" above it and the subject below. The board asks the server every ~15 s (StudyPoller in the
// board file) and this screen counts down by itself every second in between.
// Call everything with the display locked (DisplayLockGuard), like every other LVGL call.

#pragma once

#include <lvgl.h>

#include <cstdint>
#include <cstdio>
#include <string>

LV_FONT_DECLARE(lv_font_montserrat_48);

namespace friday {

struct StudyState {
    bool active = false;
    std::string phase;          // "focus" | "break" | "done"
    int round = 0;
    int rounds = 0;
    std::string subject;
    int seconds_left = 0;
    int phase_seconds = 1;
};

class StudyScreen {
public:
    void Create(lv_obj_t* parent, const lv_font_t* small_font) {
        root_ = lv_obj_create(parent);
        lv_obj_remove_style_all(root_);
        lv_obj_set_size(root_, 240, 240);
        lv_obj_set_pos(root_, 0, 0);
        lv_obj_set_style_bg_color(root_, lv_color_hex(kBackground), 0);
        lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
        lv_obj_remove_flag(root_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(root_, LV_OBJ_FLAG_SCROLLABLE);

        ring_ = lv_arc_create(root_);
        lv_obj_set_size(ring_, 228, 228);
        lv_obj_center(ring_);
        lv_arc_set_rotation(ring_, 270);               // start at the top
        lv_arc_set_bg_angles(ring_, 0, 360);
        lv_arc_set_range(ring_, 0, 1000);
        lv_obj_remove_flag(ring_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_arc_width(ring_, 10, LV_PART_MAIN);
        lv_obj_set_style_arc_color(ring_, lv_color_hex(kTrack), LV_PART_MAIN);
        lv_obj_set_style_arc_width(ring_, 10, LV_PART_INDICATOR);
        lv_obj_set_style_arc_rounded(ring_, true, LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(ring_, LV_OPA_TRANSP, LV_PART_KNOB);
        lv_obj_set_style_pad_all(ring_, 0, LV_PART_KNOB);

        title_ = Label(small_font, kText);
        lv_obj_align(title_, LV_ALIGN_CENTER, 0, -52);
        time_ = Label(&lv_font_montserrat_48, kText);
        lv_obj_align(time_, LV_ALIGN_CENTER, 0, 0);
        subject_ = Label(small_font, kSoft);
        lv_obj_set_width(subject_, 150);
        lv_label_set_long_mode(subject_, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(subject_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(subject_, LV_ALIGN_CENTER, 0, 46);

        lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
        timer_ = lv_timer_create(TickCallback, 1000, this);
    }

    bool visible() const { return root_ != nullptr && !lv_obj_has_flag(root_, LV_OBJ_FLAG_HIDDEN); }

    void Show(bool show) {
        if (root_ == nullptr) {
            return;
        }
        if (show) {
            lv_obj_remove_flag(root_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(root_);
        } else {
            lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
        }
    }

    // A fresh state from the server.
    void Apply(const StudyState& state) {
        state_ = state;
        synced_at_ = lv_tick_get();
        bool focus = state.phase == "focus";
        bool rest = state.phase == "break";
        uint32_t color = focus ? kFocus : (rest ? kBreak : kDone);
        lv_obj_set_style_arc_color(ring_, lv_color_hex(color), LV_PART_INDICATOR);
        char line[48];
        if (focus) {
            snprintf(line, sizeof(line), "FOCUS  %d/%d", state.round, state.rounds);
        } else if (rest) {
            snprintf(line, sizeof(line), "BREAK  %d/%d", state.round, state.rounds);
        } else {
            snprintf(line, sizeof(line), "ALL DONE");
        }
        lv_label_set_text(title_, line);
        lv_obj_set_style_text_color(title_, lv_color_hex(color), 0);
        if (rest) {
            lv_label_set_text(subject_, "stretch & drink water");
        } else if (state.phase == "done") {
            lv_label_set_text(subject_, "so proud of you!");
        } else {
            lv_label_set_text(subject_, state.subject.c_str());
        }
        Draw();
    }

private:
    static constexpr uint32_t kBackground = 0x21171f;
    static constexpr uint32_t kTrack = 0x3a2a36;
    static constexpr uint32_t kFocus = 0xff5c8a;
    static constexpr uint32_t kBreak = 0x7fe0c3;
    static constexpr uint32_t kDone = 0xffd27f;
    static constexpr uint32_t kText = 0xfff6e0;
    static constexpr uint32_t kSoft = 0xffb3c7;

    lv_obj_t* root_ = nullptr;
    lv_obj_t* ring_ = nullptr;
    lv_obj_t* title_ = nullptr;
    lv_obj_t* time_ = nullptr;
    lv_obj_t* subject_ = nullptr;
    lv_timer_t* timer_ = nullptr;
    StudyState state_;
    uint32_t synced_at_ = 0;

    lv_obj_t* Label(const lv_font_t* font, uint32_t color) {
        lv_obj_t* label = lv_label_create(root_);
        if (font != nullptr) {
            lv_obj_set_style_text_font(label, font, 0);
        }
        lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
        lv_label_set_text(label, "");
        return label;
    }

    int SecondsLeft() const {
        int passed = (int)((lv_tick_get() - synced_at_) / 1000);
        int left = state_.seconds_left - passed;
        return left > 0 ? left : 0;
    }

    void Draw() {
        if (!state_.active) {
            return;
        }
        int left = SecondsLeft();
        char text[16];
        if (state_.phase == "done") {
            lv_label_set_text(time_, "00:00");
            lv_arc_set_value(ring_, 1000);
            return;
        }
        snprintf(text, sizeof(text), "%02d:%02d", left / 60, left % 60);
        lv_label_set_text(time_, text);
        int total = state_.phase_seconds > 0 ? state_.phase_seconds : 1;
        lv_arc_set_value(ring_, (int)((int64_t)left * 1000 / total));   // empties as time passes
    }

    static void TickCallback(lv_timer_t* timer) {
        auto* self = static_cast<StudyScreen*>(lv_timer_get_user_data(timer));
        if (self->visible()) {
            self->Draw();
        }
    }
};

}  // namespace friday
