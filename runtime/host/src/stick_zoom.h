#ifndef BLUEWAKE_STICK_ZOOM_H
#define BLUEWAKE_STICK_ZOOM_H

#include <math.h>
#include <stdbool.h>

typedef struct {
    bool down;
    bool zooming;
    bool block_camera;
} BwStickZoomGesture;

typedef enum {
    BW_STICK_ZOOM_IDLE,
    BW_STICK_ZOOM_ACTIVE,
    BW_STICK_ZOOM_TAP,
    BW_STICK_ZOOM_FINISHED,
} BwStickZoomAction;

typedef enum {
    BW_STICK_TAP_IDLE,
    BW_STICK_TAP_HOLD,
    BW_STICK_TAP_ACCEPTED,
    BW_STICK_TAP_TIMED_OUT,
} BwStickTapAction;

// Distinguish a right-stick click from a click-and-tilt zoom gesture. A tap is
// reported on release, after the stick has had a chance to cross the dead zone.
// Up is negative (closer) and down is positive (farther).
static inline BwStickZoomAction bw_stick_zoom_update(BwStickZoomGesture* gesture, bool available, bool down,
                                                      double horizontal, double vertical, double dead_zone,
                                                      double* axis) {
    *axis = 0.0;
    if (!available) {
        gesture->down = false;
        gesture->zooming = false;
        gesture->block_camera = false;
        return BW_STICK_ZOOM_IDLE;
    }

    // A released stick often springs through a small arc. Keep that residual
    // motion out of the camera until the stick has actually returned to centre
    // after a zoom gesture.
    if (!down && gesture->block_camera && fabs(horizontal) <= dead_zone && fabs(vertical) <= dead_zone)
        gesture->block_camera = false;

    if (down && !gesture->down)
        gesture->zooming = false;
    if (down && (fabs(horizontal) > dead_zone || fabs(vertical) > dead_zone))
        gesture->zooming = true;

    BwStickZoomAction action = BW_STICK_ZOOM_IDLE;
    if (down && gesture->zooming) {
        if (fabs(vertical) > dead_zone) {
            const double magnitude = (fabs(vertical) - dead_zone) / (1.0 - dead_zone);
            *axis = copysign(magnitude > 1.0 ? 1.0 : magnitude, vertical);
        }
        action = BW_STICK_ZOOM_ACTIVE;
    } else if (!down && gesture->down) {
        action = gesture->zooming ? BW_STICK_ZOOM_FINISHED : BW_STICK_ZOOM_TAP;
        if (gesture->zooming)
            gesture->block_camera = true;
        gesture->zooming = false;
    }
    gesture->down = down;
    return action;
}

static inline double bw_stick_zoom_advance(double scale, double axis, double speed, double seconds,
                                            double minimum, double maximum) {
    const double next = scale + axis * speed * seconds;
    return next < minimum ? minimum : next > maximum ? maximum : next;
}

// A C-stick-up pulse must span game frames; a single pad sample is too short
// to enter first person. Keep it held until the camera accepts it or the
// bounded window expires. Store retrace+1 so zero remains the idle sentinel.
static inline BwStickTapAction bw_stick_tap_update(unsigned long long* started, unsigned long long retrace,
                                                    bool start, bool accepted, unsigned long long limit) {
    if (start && !accepted && *started == 0)
        *started = retrace + 1u;
    if (*started == 0)
        return BW_STICK_TAP_IDLE;
    if (accepted) {
        *started = 0;
        return BW_STICK_TAP_ACCEPTED;
    }
    if (retrace + 1u - *started < limit)
        return BW_STICK_TAP_HOLD;
    *started = 0;
    return BW_STICK_TAP_TIMED_OUT;
}

// Track whether the controller's right stick (rather than the keyboard's
// C-stick, T F G H) is driving the C-stick input. When the controller right
// stick moves past the dead zone, is clicked, or has an R3 first-person
// transition running, controller mode is active. When the controller right
// stick is truly at rest (within stick_in_use) and the pad still carries
// non-zero C-stick axes from the keyboard, hand manual camera back to the
// keyboard.
static inline bool bw_stick_track_controller_source(bool was_controller, double stick_x, double stick_y,
                                                    double dead_zone, double stick_in_use, bool click,
                                                    bool tap_or_exit_active, int pad_substick_x, int pad_substick_y) {
    const double tilt = sqrt(stick_x * stick_x + stick_y * stick_y);
    if (tilt > dead_zone || click || tap_or_exit_active)
        return true;
    if (tilt <= stick_in_use && (pad_substick_x != 0 || pad_substick_y != 0))
        return false;
    return was_controller;
}

// With direct right-stick camera enabled and the controller driving the right
// stick, dCamera_c::m144 (0 = manual C-stick camera mode 12, where up/down
// zooms the camera in and out) must not remain latched at 0 after temporary
// non-follow camera modes such as throwing a bomb (ForceLockOn, mode 2) or
// talking to an NPC (dialogue).
static inline bool bw_stick_should_clear_manual_camera(bool stick_on, bool controller_active,
                                                       unsigned int manual_off_flag) {
    return stick_on && controller_active && manual_off_flag == 0u;
}

#endif
