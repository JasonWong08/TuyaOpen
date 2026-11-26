/**
 * @file cute_eye_state.h
 * @brief Expression state for the local CUTE face.
 *
 * Tokens match OpenCat view commands: vT / vt talk, vH / vh happy, ve* stacks,
 * vL listen, vP squint, vS sad, vR sleep, vb blink, vd reset, vc* iris color.
 * vU selects round eyes and vu selects rounded trapezoids.
 */
#ifndef CUTE_EYE_STATE_H
#define CUTE_EYE_STATE_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <math.h>

#include "cute_eye_config.h"

#ifndef CUTE_EYE_ROUND_DEFAULT
#define CUTE_EYE_ROUND_DEFAULT 1
#endif

#define CUTE_EYE_BLINK_IDLE    0
#define CUTE_EYE_BLINK_CLOSING 1
#define CUTE_EYE_BLINK_CLOSED  2
#define CUTE_EYE_BLINK_OPENING 3

#define CUTE_EYE_TALK_MOUTH_MS      30u
#define CUTE_EYE_TALK_MOUTH_MS_FAST 10u
#define CUTE_EYE_TALK_GAZE_MS       90u
#define CUTE_EYE_BLINK_PERIOD_MS    3000u
#define CUTE_EYE_BLINK_CLOSE_MS     60u
#define CUTE_EYE_BLINK_HOLD_MS      40u
#define CUTE_EYE_BLINK_OPEN_MS      80u
#define CUTE_EYE_SLEEP_FALL_MS      500u
#define CUTE_EYE_SLEEP_RISE_MS      160u
#define CUTE_EYE_SLEEP_HOLD_MS      500u
#define CUTE_EYE_WAKE_PUPIL_MS      2000u

typedef struct {
    bool     listen;
    bool     talk;
    bool     squint;
    bool     happy;
    bool     sad;
    bool     sleep_on;
    int      sleep_h;
    uint32_t sleep_start_ms;
    /* After ver: pupil fades light-gray -> black (matches body wakePupil). */
    bool     wake_pupil;
    uint32_t wake_pupil_ms;

    float    talk_width;
    float    talk_vel;
    float    talk_target;
    float    talk_speed;
    uint32_t talk_last_ms;

    float    gaze_x;
    float    gaze_y;
    float    talk_origin_x;
    float    talk_origin_y;
    float    talk_target_x;
    float    talk_target_y;
    float    talk_vel_x;
    float    talk_vel_y;
    uint32_t talk_gaze_ms;
    bool     talk_gaze_init;

    float    idle_tx;
    float    idle_ty;
    uint32_t idle_next_ms;

    /* Saccade: ease in, fast middle, ease out. Not a constant glide. */
    float    sacc_from_x;
    float    sacc_from_y;
    float    sacc_to_x;
    float    sacc_to_y;
    uint32_t sacc_t0;
    uint32_t sacc_dur_ms;
    bool     saccading;
    float    sacc_last_dx;
    float    sacc_last_dy;
    bool     sacc_reverse;
    uint32_t sacc_pause_until;
    uint32_t sacc_fix_until;

    /* Body forwards gamepad/App Jr gaze over UART. Hold overrides idle saccades. */
    bool     gaze_external;
    uint32_t gaze_external_ms;

    uint8_t  blink_phase;
    float    blink_t;
    uint32_t blink_phase_ms;
    uint32_t blink_next_ms;
    uint8_t  blink_remain;

    char color;
    bool round_eyes;
} CUTE_EYE_STATE_T;

#ifndef CUTE_EYE_GAZE_EXTERNAL_HOLD_MS
#define CUTE_EYE_GAZE_EXTERNAL_HOLD_MS 400u
#endif
/* Match OpenCat RSTICK_EYE_VSTICK_FRACTION: full stick maps past ±1 then clamps. */
#ifndef CUTE_EYE_JR_VSTICK_FRACTION
#define CUTE_EYE_JR_VSTICK_FRACTION 0.40f
#endif

static inline int cute_eye_rand(int span)
{
    static uint32_t rng = 0xC0FFEEU;

    rng = rng * 1664525u + 1013904223u;
    if (span <= 1) {
        return 0;
    }
    return (int)((rng >> 16) % (uint32_t)span);
}

static inline float cute_eye_clampf(float v, float lo, float hi)
{
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static inline void cute_eye_state_init(CUTE_EYE_STATE_T *s)
{
    memset(s, 0, sizeof(*s));
    s->talk_width  = 0.875f;
    s->talk_target = 1.0f;
    s->talk_speed  = 0.05f;
    s->color       = 'b';
    s->round_eyes  = CUTE_EYE_ROUND_DEFAULT ? true : false;
}

static inline void cute_eye_state_reset_fx(CUTE_EYE_STATE_T *s)
{
    char color      = s->color;
    bool round_eyes = s->round_eyes;

    cute_eye_state_init(s);
    s->color      = color;
    s->round_eyes = round_eyes;
}

static inline void cute_eye_state_set_mood(CUTE_EYE_STATE_T *s, int which, bool on)
{
    if (on) {
        s->squint = false;
        s->happy  = false;
        s->sad    = false;
        if (which == 0) {
            s->squint = true;
        } else if (which == 1) {
            s->happy = true;
        } else if (which == 2) {
            s->sad = true;
        }
    } else if (which == 0) {
        s->squint = false;
    } else if (which == 1) {
        s->happy = false;
    } else if (which == 2) {
        s->sad = false;
    }
}

static inline bool cute_eye_color_ok(char c)
{
    if (c == 'u') {
        c = 'v';
    }
    return c == 'b' || c == 'o' || c == 'p' || c == 'g' || c == 'r' || c == 'y' || c == 'v';
}

static inline bool cute_eye_subtoken(char c)
{
    switch (c) {
    case 'T':
    case 't':
    case 'H':
    case 'h':
    case 'L':
    case 'l':
    case 'S':
    case 's':
    case 'P':
    case 'p':
    case 'R':
    case 'r':
    case 'b':
    case 'd':
    case 'e':
    case 'U':
    case 'u':
        return true;
    default:
        return false;
    }
}

static inline void cute_eye_copy_token(const char *cmd, char *out, size_t out_len)
{
    size_t n = 0;

    if (!out || out_len == 0) {
        return;
    }
    out[0] = '\0';
    if (!cmd) {
        return;
    }
    while (*cmd == ' ' || *cmd == '\t') {
        cmd++;
    }
    while (*cmd != '\0' && *cmd != ' ' && *cmd != '\t' && *cmd != '\r' && *cmd != '\n' && n + 1 < out_len) {
        out[n++] = *cmd++;
    }
    out[n] = '\0';
}

static inline bool cute_eye_is_color_token(const char *tok)
{
    char c;

    if (!tok || tok[0] != 'v' || tok[1] != 'c' || tok[2] == '\0' || tok[3] != '\0') {
        return false;
    }
    c = tok[2];
    return cute_eye_color_ok(c);
}

static inline bool cute_eye_is_expression_token(const char *tok)
{
    size_t i;

    if (!tok || tok[0] != 'v' || tok[1] == '\0') {
        return false;
    }
    /* vtL / vt2L are gaits. The talk-off token is exactly "vt". */
    if (tok[1] == 't' && tok[2] != '\0') {
        return false;
    }
    if (tok[1] == 'c') {
        return false;
    }
    for (i = 1; tok[i] != '\0'; i++) {
        if (!cute_eye_subtoken(tok[i])) {
            return false;
        }
    }
    return true;
}

static inline void cute_eye_state_apply_sub(CUTE_EYE_STATE_T *s, char c, uint32_t now_ms)
{
    if (c == 'e') {
        return;
    }
    if (c == 'd') {
        cute_eye_state_reset_fx(s);
        return;
    }
    if (c == 'L') {
        s->listen = true;
    } else if (c == 'l') {
        s->listen = false;
    } else if (c == 'T') {
        s->talk           = true;
        s->talk_gaze_init = false;
        s->talk_last_ms   = 0;
    } else if (c == 't') {
        s->talk           = false;
        s->talk_gaze_init = false;
    } else if (c == 'P') {
        cute_eye_state_set_mood(s, 0, true);
    } else if (c == 'p') {
        cute_eye_state_set_mood(s, 0, false);
    } else if (c == 'H') {
        cute_eye_state_set_mood(s, 1, true);
    } else if (c == 'h') {
        cute_eye_state_set_mood(s, 1, false);
    } else if (c == 'S') {
        cute_eye_state_set_mood(s, 2, true);
    } else if (c == 's') {
        cute_eye_state_set_mood(s, 2, false);
    } else if (c == 'R') {
        s->wake_pupil     = false;
        s->wake_pupil_ms  = 0;
        s->sleep_on       = true;
        s->sleep_h        = 10;
        s->sleep_start_ms = now_ms;
        s->blink_remain   = 0;
        s->blink_phase    = CUTE_EYE_BLINK_IDLE;
        s->blink_t        = 0.0f;
    } else if (c == 'r') {
        if (s->sleep_on) {
            s->wake_pupil    = true;
            s->wake_pupil_ms = now_ms;
        }
        s->sleep_on       = false;
        s->sleep_h        = 0;
        s->sleep_start_ms = 0;
    } else if (c == 'b') {
        s->blink_remain   = 0;
        s->blink_phase    = CUTE_EYE_BLINK_CLOSING;
        s->blink_phase_ms = now_ms;
        s->blink_t        = 0.0f;
    } else if (c == 'U') {
        s->round_eyes = true;
    } else if (c == 'u') {
        s->round_eyes = false;
    }
}

static inline void cute_eye_state_apply_token(CUTE_EYE_STATE_T *s, const char *tok, uint32_t now_ms)
{
    size_t i;

    if (cute_eye_is_color_token(tok)) {
        char c = tok[2];

        if (c == 'u') {
            c = 'v';
        }
        s->color = c;
        return;
    }
    if (!cute_eye_is_expression_token(tok)) {
        return;
    }
    for (i = 1; tok[i] != '\0'; i++) {
        cute_eye_state_apply_sub(s, tok[i], now_ms);
    }
}

static inline int cute_eye_sleep_lerp(int from_h, int to_h, uint32_t t, uint32_t dur)
{
    if (t >= dur) {
        return to_h;
    }
    return from_h + (int)((to_h - from_h) * (int)t / (int)dur);
}

static inline int cute_eye_sleep_height_at(uint32_t elapsed)
{
    uint32_t t = elapsed;

    if (t < CUTE_EYE_SLEEP_HOLD_MS) {
        return 10;
    }
    t -= CUTE_EYE_SLEEP_HOLD_MS;
    if (t < CUTE_EYE_SLEEP_FALL_MS) {
        return cute_eye_sleep_lerp(10, 5, t, CUTE_EYE_SLEEP_FALL_MS);
    }
    t -= CUTE_EYE_SLEEP_FALL_MS;
    if (t < CUTE_EYE_SLEEP_RISE_MS) {
        return cute_eye_sleep_lerp(5, 7, t, CUTE_EYE_SLEEP_RISE_MS);
    }
    t -= CUTE_EYE_SLEEP_RISE_MS;
    if (t < CUTE_EYE_SLEEP_HOLD_MS) {
        return 7;
    }
    t -= CUTE_EYE_SLEEP_HOLD_MS;
    if (t < CUTE_EYE_SLEEP_FALL_MS) {
        return cute_eye_sleep_lerp(7, 3, t, CUTE_EYE_SLEEP_FALL_MS);
    }
    t -= CUTE_EYE_SLEEP_FALL_MS;
    if (t < CUTE_EYE_SLEEP_RISE_MS) {
        return cute_eye_sleep_lerp(3, 5, t, CUTE_EYE_SLEEP_RISE_MS);
    }
    t -= CUTE_EYE_SLEEP_RISE_MS;
    if (t < CUTE_EYE_SLEEP_HOLD_MS) {
        return 5;
    }
    t -= CUTE_EYE_SLEEP_HOLD_MS;
    if (t < CUTE_EYE_SLEEP_FALL_MS) {
        return cute_eye_sleep_lerp(5, 1, t, CUTE_EYE_SLEEP_FALL_MS);
    }
    return 1;
}

static inline void cute_eye_state_step_talk(CUTE_EYE_STATE_T *s, uint32_t now_ms)
{
    uint32_t dt;
    float    dir;
    float    desired;

    if (!s->talk) {
        return;
    }
    if (s->talk_last_ms == 0) {
        s->talk_last_ms = now_ms;
    }
    dt = now_ms - s->talk_last_ms;
    if (dt < CUTE_EYE_TALK_MOUTH_MS_FAST) {
        return;
    }
    s->talk_last_ms = now_ms;
    if (s->talk_width > s->talk_target - 0.03f && s->talk_width < s->talk_target + 0.03f) {
        s->talk_target = 0.75f + (float)cute_eye_rand(251) / 1000.0f;
        s->talk_speed += (float)(cute_eye_rand(41) - 20) / 1000.0f;
        if (s->talk_speed < 0.03f) {
            s->talk_speed = 0.03f;
        }
        if (s->talk_speed > 0.20f) {
            s->talk_speed = 0.20f;
        }
    }
    dir     = (s->talk_target > s->talk_width) ? 1.0f : -1.0f;
    desired = dir * s->talk_speed;
    s->talk_vel += (desired - s->talk_vel) * 0.25f;
    s->talk_vel = cute_eye_clampf(s->talk_vel, -0.20f, 0.20f);
    s->talk_width += s->talk_vel;
    if (s->talk_width < 0.75f) {
        s->talk_width = 0.75f;
        s->talk_vel   = 0.0f;
    }
    if (s->talk_width > 1.0f) {
        s->talk_width = 1.0f;
        s->talk_vel   = 0.0f;
    }
}

static inline float cute_eye_ease_inout(float t)
{
    float u;

    if (t <= 0.0f) {
        return 0.0f;
    }
    if (t >= 1.0f) {
        return 1.0f;
    }
    if (t < 0.5f) {
        return 4.0f * t * t * t;
    }
    u = -2.0f * t + 2.0f;
    return 1.0f - (u * u * u) * 0.5f;
}

static inline float cute_eye_rand_unit(void)
{
    return (float)(cute_eye_rand(2001) - 1000) / 1000.0f;
}

static inline void cute_eye_start_saccade(CUTE_EYE_STATE_T *s, float tx, float ty, uint32_t now_ms)
{
    float dx;
    float dy;
    float amp;
    float dms;

    s->sacc_from_x = s->gaze_x;
    s->sacc_from_y = s->gaze_y;
    s->sacc_to_x   = tx;
    s->sacc_to_y   = ty;
    dx             = tx - s->gaze_x;
    dy             = ty - s->gaze_y;
    amp            = sqrtf(dx * dx + dy * dy);
    if (amp < 0.04f) {
        s->sacc_to_x = cute_eye_clampf(s->gaze_x + (dx >= 0.0f ? 0.12f : -0.12f), -1.0f, 1.0f);
        s->sacc_to_y = cute_eye_clampf(s->gaze_y + (dy >= 0.0f ? 0.08f : -0.08f), -1.0f, 1.0f);
        dx           = s->sacc_to_x - s->gaze_x;
        dy           = s->sacc_to_y - s->gaze_y;
        amp          = sqrtf(dx * dx + dy * dy);
    }
    dms = 48.0f + 95.0f * amp;
    if (dms < 55.0f) {
        dms = 55.0f;
    }
    if (dms > 200.0f) {
        dms = 200.0f;
    }
    s->sacc_dur_ms = (uint32_t)(dms + 0.5f);
    s->sacc_t0     = now_ms;
    s->saccading   = true;
}

static inline void cute_eye_pick_saccade_target(const CUTE_EYE_STATE_T *s, float *tx, float *ty)
{
    float reach;

    reach = s->talk ? 0.70f : 0.40f;
    if (cute_eye_rand(100) < (s->talk ? 12 : 7)) {
        *tx = cute_eye_rand_unit();
        *ty = cute_eye_rand_unit();
    } else {
        *tx = s->gaze_x + reach * cute_eye_rand_unit();
        *ty = s->gaze_y + reach * cute_eye_rand_unit();
    }
    *tx = cute_eye_clampf(*tx, -1.0f, 1.0f);
    *ty = cute_eye_clampf(*ty, -1.0f, 1.0f);
    if (!s->talk) {
        *tx = cute_eye_clampf(*tx, -0.5f, 0.5f);
    }
}

static inline void cute_eye_state_set_jr_gaze(CUTE_EYE_STATE_T *s, int hx, int ry, uint32_t now_ms)
{
    float sF = CUTE_EYE_JR_VSTICK_FRACTION;

    if (!s) {
        return;
    }
    if (hx < -125) {
        hx = -125;
    } else if (hx > 125) {
        hx = 125;
    }
    if (ry < -125) {
        ry = -125;
    } else if (ry > 125) {
        ry = 125;
    }
    if (hx > -3 && hx < 3 && ry > -3 && ry < 3) {
        s->gaze_external = false;
        s->saccading     = false;
        s->sacc_reverse  = false;
        s->gaze_external_ms = now_ms;
        return;
    }
    if (sF < 0.05f) {
        sF = 0.05f;
    }
    s->gaze_external    = true;
    s->gaze_external_ms = now_ms;
    s->saccading        = false;
    s->sacc_reverse     = false;
    s->gaze_x           = cute_eye_clampf(-(float)hx / (125.0f * sF), -1.0f, 1.0f);
    s->gaze_y           = cute_eye_clampf((float)ry / (125.0f * sF), -1.0f, 1.0f);
}

static inline void cute_eye_state_step_gaze(CUTE_EYE_STATE_T *s, uint32_t now_ms)
{
    float t;
    float u;
    float tx;
    float ty;
    float dx;
    float dy;
    float last_l2;
    float new_l2;
    float dot;

    if (s->gaze_external) {
        if ((uint32_t)(now_ms - s->gaze_external_ms) > CUTE_EYE_GAZE_EXTERNAL_HOLD_MS) {
            s->gaze_external = false;
        } else {
            return;
        }
    }

    if (s->sacc_reverse) {
        if ((int32_t)(now_ms - s->sacc_pause_until) < 0) {
            return;
        }
        s->sacc_reverse = false;
        cute_eye_start_saccade(s, s->sacc_to_x, s->sacc_to_y, now_ms);
        return;
    }
    if (s->saccading) {
        if (s->sacc_dur_ms < 1u) {
            s->sacc_dur_ms = 1u;
        }
        t = (float)(now_ms - s->sacc_t0) / (float)s->sacc_dur_ms;
        if (t >= 1.0f) {
            s->gaze_x      = s->sacc_to_x;
            s->gaze_y      = s->sacc_to_y;
            s->sacc_last_dx = s->sacc_to_x - s->sacc_from_x;
            s->sacc_last_dy = s->sacc_to_y - s->sacc_from_y;
            s->saccading   = false;
            if (!s->talk && fabsf(s->gaze_x) > 0.5f) {
                s->sacc_fix_until = now_ms;
            } else if (s->talk) {
                s->sacc_fix_until = now_ms + 90u + (uint32_t)cute_eye_rand(140);
            } else {
                s->sacc_fix_until = now_ms + 220u + (uint32_t)cute_eye_rand(260);
            }
        } else {
            u         = cute_eye_ease_inout(t);
            s->gaze_x = s->sacc_from_x + (s->sacc_to_x - s->sacc_from_x) * u;
            s->gaze_y = s->sacc_from_y + (s->sacc_to_y - s->sacc_from_y) * u;
        }
        return;
    }
    if (!s->talk && fabsf(s->gaze_x) > 0.5f) {
        s->sacc_fix_until = now_ms;
    }
    if ((int32_t)(now_ms - s->sacc_fix_until) < 0) {
        return;
    }
    cute_eye_pick_saccade_target(s, &tx, &ty);
    dx = tx - s->gaze_x;
    dy = ty - s->gaze_y;
    if (dx * dx + dy * dy < 1.0e-4f) {
        tx = cute_eye_clampf(s->gaze_x + 0.12f, s->talk ? -1.0f : -0.5f, s->talk ? 1.0f : 0.5f);
        dx = tx - s->gaze_x;
        dy = ty - s->gaze_y;
    }
    last_l2 = s->sacc_last_dx * s->sacc_last_dx + s->sacc_last_dy * s->sacc_last_dy;
    new_l2  = dx * dx + dy * dy;
    if (fabsf(s->gaze_x) <= 0.5f && last_l2 > 1.0e-5f && new_l2 > 1.0e-5f) {
        dot = (dx * s->sacc_last_dx + dy * s->sacc_last_dy) / (sqrtf(last_l2) * sqrtf(new_l2) + 1.0e-5f);
        if (dot < -0.55f) {
            s->sacc_to_x       = tx;
            s->sacc_to_y       = ty;
            s->sacc_pause_until = now_ms + 260u;
            s->sacc_reverse    = true;
            return;
        }
    }
    cute_eye_start_saccade(s, tx, ty, now_ms);
}

static inline void cute_eye_state_step_blink(CUTE_EYE_STATE_T *s, uint32_t now_ms)
{
    uint32_t elapsed;

    if (s->blink_phase == CUTE_EYE_BLINK_IDLE) {
        if (s->sleep_on) {
            return;
        }
        if (s->blink_next_ms == 0) {
            s->blink_next_ms = now_ms + CUTE_EYE_BLINK_PERIOD_MS;
        }
        if ((int32_t)(now_ms - s->blink_next_ms) < 0) {
            return;
        }
        s->blink_next_ms = now_ms + CUTE_EYE_BLINK_PERIOD_MS;
        if (cute_eye_rand(2) != 0) {
            return;
        }
        s->blink_phase    = CUTE_EYE_BLINK_CLOSING;
        s->blink_phase_ms = now_ms;
        s->blink_t        = 0.0f;
        s->blink_remain   = (cute_eye_rand(2) != 0) ? 1 : 0;
        return;
    }

    elapsed = now_ms - s->blink_phase_ms;
    if (s->blink_phase == CUTE_EYE_BLINK_CLOSING) {
        s->blink_t = (elapsed >= CUTE_EYE_BLINK_CLOSE_MS) ? 1.0f : (float)elapsed / (float)CUTE_EYE_BLINK_CLOSE_MS;
        if (elapsed >= CUTE_EYE_BLINK_CLOSE_MS) {
            s->blink_phase    = CUTE_EYE_BLINK_CLOSED;
            s->blink_phase_ms = now_ms;
            s->blink_t        = 1.0f;
        }
    } else if (s->blink_phase == CUTE_EYE_BLINK_CLOSED) {
        s->blink_t = 1.0f;
        if (elapsed >= CUTE_EYE_BLINK_HOLD_MS) {
            s->blink_phase    = CUTE_EYE_BLINK_OPENING;
            s->blink_phase_ms = now_ms;
        }
    } else if (s->blink_phase == CUTE_EYE_BLINK_OPENING) {
        s->blink_t = (elapsed >= CUTE_EYE_BLINK_OPEN_MS) ? 0.0f : 1.0f - (float)elapsed / (float)CUTE_EYE_BLINK_OPEN_MS;
        if (elapsed >= CUTE_EYE_BLINK_OPEN_MS) {
            s->blink_phase = CUTE_EYE_BLINK_IDLE;
            s->blink_t     = 0.0f;
            if (s->blink_remain > 0) {
                s->blink_remain--;
                s->blink_phase    = CUTE_EYE_BLINK_CLOSING;
                s->blink_phase_ms = now_ms;
                s->blink_t        = 0.0f;
            }
        }
    }
}

static inline float cute_eye_wake_pupil_mix(const CUTE_EYE_STATE_T *s, uint32_t now_ms)
{
    uint32_t elapsed;

    if (!s || !s->wake_pupil) {
        return 0.0f;
    }
    elapsed = now_ms - s->wake_pupil_ms;
    if (elapsed >= CUTE_EYE_WAKE_PUPIL_MS) {
        return 0.0f;
    }
    return 1.0f - (float)elapsed / (float)CUTE_EYE_WAKE_PUPIL_MS;
}

static inline uint16_t cute_eye_wake_pupil_color(const CUTE_EYE_STATE_T *s, uint32_t now_ms)
{
    float mix = cute_eye_wake_pupil_mix(s, now_ms);
    int   c;

    if (mix <= 0.0f) {
        return 0;
    }
    c = (int)(200.0f * mix + 0.5f);
    return (uint16_t)((((uint16_t)(c & 0xF8)) << 8) | (((uint16_t)(c & 0xFC)) << 3) | ((uint16_t)c >> 3));
}

static inline void cute_eye_state_step(CUTE_EYE_STATE_T *s, uint32_t now_ms)
{
    if (s->sleep_on) {
        s->sleep_h = cute_eye_sleep_height_at(now_ms - s->sleep_start_ms);
    }
    if (s->wake_pupil && (uint32_t)(now_ms - s->wake_pupil_ms) >= CUTE_EYE_WAKE_PUPIL_MS) {
        s->wake_pupil = false;
    }
    cute_eye_state_step_blink(s, now_ms);
    cute_eye_state_step_talk(s, now_ms);
    cute_eye_state_step_gaze(s, now_ms);
}

#endif /* CUTE_EYE_STATE_H */
