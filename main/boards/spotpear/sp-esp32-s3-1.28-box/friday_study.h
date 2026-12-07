// FRIDAY's study screen (7 Dec, his finals): the server's study session shown on her round screen.
//
// A ring around the edge empties as the phase runs out (pink = focus, mint = break), a big countdown in the middle,
// "FOCUS 1/3" / "BREAK" above it and the subject below. The board asks the server every ~15 s (StudyPoller in the
// board file) and this screen counts down by itself every second in between.
// 7 Dec (2): it pops in (ring sweeps round, the time bounces up, the lines slide in) when a session starts, at every
// focus/break change and when it comes back after they talk; "done" adds a confetti burst; stopping pops it out.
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

        // the bounce grows from the middle of the numbers
        lv_obj_set_style_transform_pivot_x(time_, lv_pct(50), 0);
        lv_obj_set_style_transform_pivot_y(time_, lv_pct(50), 0);

        for (int i = 0; i < kConfetti; i++) {
            lv_obj_t* dot = lv_obj_create(root_);
            lv_obj_remove_style_all(dot);
            int size = 5 + (i % 3) * 2;
            lv_obj_set_size(dot, size, size);
            lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
            lv_obj_set_style_bg_color(dot, lv_color_hex(kConfettiColors[i % 4]), 0);
            lv_obj_remove_flag(dot, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_flag(dot, LV_OBJ_FLAG_HIDDEN);
            confetti_[i] = dot;
        }

        lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
        timer_ = lv_timer_create(TickCallback, 1000, this);
    }

    bool visible() const { return root_ != nullptr && !lv_obj_has_flag(root_, LV_OBJ_FLAG_HIDDEN); }

    void Show(bool show) {
        if (root_ == nullptr) {
            return;
        }
        if (show) {
            bool was_hidden = !visible() || leaving_;
            if (was_hidden) {
                StopAnimations();
                lv_obj_remove_flag(root_, LV_OBJ_FLAG_HIDDEN);
                lv_obj_move_foreground(root_);
            }
            if (was_hidden || pending_intro_) {
                PopIn(pending_intro_ && state_.phase == "done");
            }
            pending_intro_ = false;
        } else {
            StopAnimations();
            lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
        }
    }

    // The session ended (he stopped it, or "done" ran out): shrink away, then hide. Show(false) still hides at once.
    void PopOut() {
        if (!visible() || leaving_) {
            return;
        }
        StopAnimations();
        leaving_ = true;
        last_moment_.clear();
        Animate(time_, 256, kMinScale, 320, 0, lv_anim_path_ease_in, SetScale);
        Animate(ring_, 255, 0, 320, 0, lv_anim_path_linear, SetRingOpa);
        Animate(title_, 255, 0, 220, 0, lv_anim_path_linear, SetTextOpa);
        Animate(subject_, 255, 0, 220, 0, lv_anim_path_linear, SetTextOpa);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, this);
        lv_anim_set_values(&a, 0, 1);
        lv_anim_set_duration(&a, 340);
        lv_anim_set_exec_cb(&a, NoOp);
        lv_anim_set_completed_cb(&a, [](lv_anim_t* anim) {
            auto* self = static_cast<StudyScreen*>(anim->var);
            self->leaving_ = false;
            lv_obj_add_flag(self->root_, LV_OBJ_FLAG_HIDDEN);
            self->ResetLook();
        });
        lv_anim_start(&a);
    }

    // A fresh state from the server.
    void Apply(const StudyState& state) {
        std::string moment = state.phase + std::to_string(state.round);
        if (moment != last_moment_) {            // new session, or focus <-> break, or done: pop in again
            last_moment_ = moment;
            pending_intro_ = true;
        }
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

    // the time label never scales below ~1/6: LVGL got stuck drawing a nearly zero-size transformed label
    static constexpr int32_t kMinScale = 40;
    static constexpr int kConfetti = 18;
    static constexpr uint32_t kConfettiColors[4] = {0xff5c8a, 0x7fe0c3, 0xffd27f, 0xc9a7ff};
    lv_obj_t* confetti_[kConfetti] = {};
    std::string last_moment_;      // "focus1", "break1", "done3"...: a change plays the pop-in
    bool pending_intro_ = false;
    bool leaving_ = false;
    int32_t sweep_ = 1000;         // ring pop-in: 0..1000 of the real value

    // ---------- animations ----------
    static void NoOp(void*, int32_t) {}
    static void SetScale(void* obj, int32_t v) { lv_obj_set_style_transform_scale((lv_obj_t*)obj, v, 0); }
    static void SetTextOpa(void* obj, int32_t v) { lv_obj_set_style_text_opa((lv_obj_t*)obj, v, 0); }
    static void SetMoveY(void* obj, int32_t v) { lv_obj_set_style_translate_y((lv_obj_t*)obj, v, 0); }
    static void SetRingOpa(void* obj, int32_t v) {
        lv_obj_set_style_arc_opa((lv_obj_t*)obj, v, LV_PART_MAIN);
        lv_obj_set_style_arc_opa((lv_obj_t*)obj, v, LV_PART_INDICATOR);
    }
    static void SetRingWidth(void* obj, int32_t v) {
        lv_obj_set_style_arc_width((lv_obj_t*)obj, v, LV_PART_MAIN);
        lv_obj_set_style_arc_width((lv_obj_t*)obj, v, LV_PART_INDICATOR);
    }
    static void SetSweep(void* self, int32_t v) {
        static_cast<StudyScreen*>(self)->sweep_ = v;
        static_cast<StudyScreen*>(self)->Draw();
    }

    static void Animate(void* var, int32_t from, int32_t to, uint32_t ms, uint32_t delay,
                        lv_anim_path_cb_t path, lv_anim_exec_xcb_t exec) {
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, var);
        lv_anim_set_values(&a, from, to);
        lv_anim_set_duration(&a, ms);
        lv_anim_set_delay(&a, delay);
        lv_anim_set_path_cb(&a, path);
        lv_anim_set_exec_cb(&a, exec);
        exec(var, from);                       // start from the first frame right away (no flash of the end state)
        lv_anim_start(&a);
    }

    void StopAnimations() {
        lv_anim_delete(this, nullptr);
        lv_anim_delete(ring_, nullptr);
        lv_anim_delete(time_, nullptr);
        lv_anim_delete(title_, nullptr);
        lv_anim_delete(subject_, nullptr);
        for (lv_obj_t* dot : confetti_) {
            lv_anim_delete(dot, nullptr);
            lv_obj_add_flag(dot, LV_OBJ_FLAG_HIDDEN);
        }
        leaving_ = false;
        ResetLook();
    }

    void ResetLook() {
        sweep_ = 1000;
        SetScale(time_, 256);
        SetTextOpa(title_, 255);
        SetTextOpa(subject_, 255);
        SetMoveY(title_, 0);
        SetMoveY(subject_, 0);
        SetRingOpa(ring_, 255);
        SetRingWidth(ring_, 10);
        Draw();
    }

    // Ring sweeps round from the top, the time bounces up from nothing, title and subject slide in.
    void PopIn(bool celebrate) {
        StopAnimations();
        Animate(this, 0, 1000, 650, 0, lv_anim_path_ease_out, SetSweep);
        Animate(time_, kMinScale, 256, 520, 120, lv_anim_path_overshoot, SetScale);
        Animate(title_, 0, 255, 320, 300, lv_anim_path_linear, SetTextOpa);
        Animate(title_, -18, 0, 380, 300, lv_anim_path_ease_out, SetMoveY);
        Animate(subject_, 0, 255, 320, 420, lv_anim_path_linear, SetTextOpa);
        Animate(subject_, 18, 0, 380, 420, lv_anim_path_ease_out, SetMoveY);
        if (celebrate) {
            Confetti();
            lv_anim_t a;                       // the gold ring breathes a few times
            lv_anim_init(&a);
            lv_anim_set_var(&a, ring_);
            lv_anim_set_values(&a, 10, 17);
            lv_anim_set_duration(&a, 380);
            lv_anim_set_delay(&a, 650);
            lv_anim_set_reverse_duration(&a, 380);
            lv_anim_set_repeat_count(&a, 3);
            lv_anim_set_repeat_delay(&a, 120);
            lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
            lv_anim_set_exec_cb(&a, SetRingWidth);
            lv_anim_start(&a);
        }
    }

    // Little dots burst out of the middle and fade, three times.
    void Confetti() {
        for (int i = 0; i < kConfetti; i++) {
            lv_obj_t* dot = confetti_[i];
            lv_obj_remove_flag(dot, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(dot);
            lv_anim_t a;
            lv_anim_init(&a);
            lv_anim_set_var(&a, dot);
            lv_anim_set_user_data(&a, (void*)(intptr_t)i);
            lv_anim_set_values(&a, 0, 1000);
            lv_anim_set_duration(&a, 1100);
            lv_anim_set_delay(&a, 250 + (i % 3) * 60);
            lv_anim_set_repeat_count(&a, 2);
            lv_anim_set_repeat_delay(&a, 700);
            lv_anim_set_path_cb(&a, lv_anim_path_linear);
            lv_anim_set_custom_exec_cb(&a, ConfettiStep);
            lv_anim_set_completed_cb(&a, [](lv_anim_t* anim) {
                lv_obj_add_flag((lv_obj_t*)anim->var, LV_OBJ_FLAG_HIDDEN);
            });
            ConfettiStep(&a, 0);
            lv_anim_start(&a);
        }
    }

    static void ConfettiStep(lv_anim_t* a, int32_t v) {
        auto* dot = (lv_obj_t*)a->var;
        int i = (int)(intptr_t)lv_anim_get_user_data(a);
        int angle = (i * 360 / kConfetti + (i % 2) * 9) % 360;
        int reach = 62 + (i * 37) % 40;                          // 62..101 px from the middle
        int eased = 1000 - (1000 - v) * (1000 - v) / 1000;       // fast out, then slows
        int r = reach * eased / 1000;
        int x = 120 + (lv_trigo_cos(angle) * r >> LV_TRIGO_SHIFT) - lv_obj_get_width(dot) / 2;
        int y = 120 + (lv_trigo_sin(angle) * r >> LV_TRIGO_SHIFT) + (v * v / 1000) * 18 / 1000   // a bit of fall
                - lv_obj_get_height(dot) / 2;
        lv_obj_set_pos(dot, x, y);
        lv_obj_set_style_bg_opa(dot, v < 550 ? LV_OPA_COVER : (lv_opa_t)(255 * (1000 - v) / 450), 0);
    }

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
            lv_arc_set_value(ring_, sweep_);
            return;
        }
        snprintf(text, sizeof(text), "%02d:%02d", left / 60, left % 60);
        lv_label_set_text(time_, text);
        int total = state_.phase_seconds > 0 ? state_.phase_seconds : 1;
        int value = (int)((int64_t)left * 1000 / total);                // empties as time passes
        lv_arc_set_value(ring_, value * sweep_ / 1000);
    }

    static void TickCallback(lv_timer_t* timer) {
        auto* self = static_cast<StudyScreen*>(lv_timer_get_user_data(timer));
        if (self->visible()) {
            self->Draw();
        }
    }
};

}  // namespace friday
