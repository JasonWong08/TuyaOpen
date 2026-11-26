/**
 * @file cute_eye_draw.h
 * @brief Local eyes painted into an RGB565 buffer. The talking mouth is not drawn.
 *
 * round_eyes selects round cartoon eyes. When it is off, the eyes are
 * the original rounded trapezoids from eyeStyleClassic.h. Layout is the 160x80
 * face, then scaled with the buffer.
 */
#ifndef CUTE_EYE_DRAW_H
#define CUTE_EYE_DRAW_H

#include <math.h>
#include <string.h>

#include "cute_eye_config.h"
#include "cute_eye_state.h"

#define CUTE_EYE_RGB(r, g, b) \
    ((uint16_t)((((uint16_t)((r) & 0xF8)) << 8) | (((uint16_t)((g) & 0xFC)) << 3) | ((uint16_t)(b) >> 3)))

#define CUTE_EYE_WHITE CUTE_EYE_RGB(255, 255, 255)
#define CUTE_EYE_BLACK CUTE_EYE_RGB(0, 0, 0)

/* Layout x is inside the shifted view. Pixels are stored on the full panel stride. */
static int s_cute_eye_origin_x;
static int s_cute_eye_stride;
static uint32_t s_cute_eye_now_ms;

static inline void cute_eye_px(uint16_t *fb, int w, int h, int x, int y, uint16_t color)
{
    int stride = s_cute_eye_stride > 0 ? s_cute_eye_stride : w;

    x += s_cute_eye_origin_x;
    if ((unsigned)x >= (unsigned)stride || (unsigned)y >= (unsigned)h) {
        return;
    }
    fb[(size_t)y * (size_t)stride + (size_t)x] = color;
}

static inline uint16_t cute_eye_iris_color(char scheme)
{
    if (scheme == 'o') {
        return CUTE_EYE_RGB(255, 128, 0);
    }
    if (scheme == 'p') {
        return CUTE_EYE_RGB(255, 105, 180);
    }
    if (scheme == 'g') {
        return CUTE_EYE_RGB(0, 150, 40);
    }
    if (scheme == 'r') {
        return CUTE_EYE_RGB(255, 0, 0);
    }
    if (scheme == 'y') {
        return CUTE_EYE_RGB(255, 255, 0);
    }
    if (scheme == 'v') {
        return CUTE_EYE_RGB(160, 64, 220);
    }
    return CUTE_EYE_RGB(64, 156, 255);
}

static inline int cute_eye_scaled(int px, float g)
{
    int v = (int)((float)px * g + 0.5f);

    if (v < 1) {
        v = 1;
    }
    return v;
}

static inline void cute_eye_fill_ellipse(uint16_t *fb, int w, int h, int cx, int cy, int rx, int ry, uint16_t color)
{
    int y;

    if (rx <= 0 || ry <= 0) {
        return;
    }
    for (y = -ry; y <= ry; y++) {
        float ny    = (float)y / (float)ry;
        float nx    = sqrtf(1.0f - ny * ny);
        int   x_bound = (int)(nx * (float)rx + 0.5f);
        int   x;

        for (x = -x_bound; x <= x_bound; x++) {
            cute_eye_px(fb, w, h, cx + x, cy + y, color);
        }
    }
}

static inline bool cute_eye_in_ellipse(int x, int y, int cx, int cy, int rx, int ry)
{
    long long dx;
    long long dy;

    if (rx <= 0 || ry <= 0) {
        return false;
    }
    dx = (long long)x - cx;
    dy = (long long)y - cy;
    return dx * dx * ry * ry + dy * dy * rx * rx <= (long long)rx * rx * ry * ry;
}

/* Highlight circle. Drawn only where it covers the pupil and stays inside the socket. */
static inline void cute_eye_fill_highlight(uint16_t *fb, int w, int h, int hx, int hy, int hr, int px, int py, int prx,
                                           int pry, int cx, int cy, int rx, int ry)
{
    int y;

    if (hr <= 0 || prx <= 0 || pry <= 0 || rx <= 0 || ry <= 0) {
        return;
    }
    for (y = -hr; y <= hr; y++) {
        int yy = hr * hr - y * y;
        int x_bound;
        int x;

        if (yy < 0) {
            continue;
        }
        x_bound = (int)(sqrtf((float)yy) + 0.5f);
        for (x = -x_bound; x <= x_bound; x++) {
            int sx = hx + x;
            int sy = hy + y;

            if (!cute_eye_in_ellipse(sx, sy, px, py, prx, pry)) {
                continue;
            }
            if (!cute_eye_in_ellipse(sx, sy, cx, cy, rx, ry)) {
                continue;
            }
            cute_eye_px(fb, w, h, sx, sy, CUTE_EYE_WHITE);
        }
    }
}

static inline void cute_eye_fill_ellipse_in_ellipse(uint16_t *fb, int w, int h, int px, int py, int erx, int ery,
                                                    int cx, int cy, int rx, int ry, uint16_t color)
{
    int y;

    if (erx <= 0 || ery <= 0 || rx <= 0 || ry <= 0) {
        return;
    }
    for (y = -ery; y <= ery; y++) {
        float ny      = (float)y / (float)ery;
        float nx      = sqrtf(1.0f - ny * ny);
        int   x_bound = (int)(nx * (float)erx + 0.5f);
        int   x;

        for (x = -x_bound; x <= x_bound; x++) {
            if (cute_eye_in_ellipse(px + x, py + y, cx, cy, rx, ry)) {
                cute_eye_px(fb, w, h, px + x, py + y, color);
            }
        }
    }
}

static inline void cute_eye_draw_heart(uint16_t *fb, int w, int h, int px, int py, int prx, int pry, int eye_cx,
                                       int eye_cy, int eye_rx, int eye_ry, uint16_t color)
{
    int s = prx * 2 / 3;
    int hcy;
    int dy;

    if (s < 3) {
        return;
    }
    hcy = py - s / 8;
    for (dy = -s - 1; dy <= s + 1; dy++) {
        int dx;

        for (dx = -s - 1; dx <= s + 1; dx++) {
            float fx = (float)dx / (float)s;
            float fy = (float)(-dy) / (float)s;
            float a  = fx * fx + fy * fy - 1.0f;
            int   x;
            int   y;

            if (a * a * a - fx * fx * fy * fy * fy > 0.0f) {
                continue;
            }
            x = px + dx;
            y = hcy + dy;
            if (!cute_eye_in_ellipse(x, y, px, py, prx, pry)) {
                continue;
            }
            if (!cute_eye_in_ellipse(x, y, eye_cx, eye_cy, eye_rx, eye_ry)) {
                continue;
            }
            cute_eye_px(fb, w, h, x, y, color);
        }
    }
}

static inline void cute_eye_draw_tear(uint16_t *fb, int w, int h, int px, int py, int prx, int pry, int eye_cx,
                                      int eye_cy, int eye_rx, int eye_ry, uint16_t color)
{
    int s = prx * 2 / 3;
    int body_r;
    int body_cy;
    int tip_y;
    int dy;
    int y;

    if (s < 3) {
        return;
    }
    body_r = s / 2;
    if (body_r < 2) {
        body_r = 2;
    }
    body_cy = py - body_r / 3;
    tip_y   = py + s * 2 / 3;
    if (tip_y <= body_cy) {
        return;
    }
    for (dy = -body_r; dy <= body_r; dy++) {
        int yy = body_r * body_r - dy * dy;
        int x_bound;
        int dx;

        if (yy < 0) {
            continue;
        }
        x_bound = (int)(sqrtf((float)yy) + 0.5f);
        for (dx = -x_bound; dx <= x_bound; dx++) {
            int x = px + dx;
            int yy_px = body_cy + dy;

            if (!cute_eye_in_ellipse(x, yy_px, px, py, prx, pry)) {
                continue;
            }
            if (!cute_eye_in_ellipse(x, yy_px, eye_cx, eye_cy, eye_rx, eye_ry)) {
                continue;
            }
            cute_eye_px(fb, w, h, x, yy_px, color);
        }
    }
    for (y = body_cy; y <= tip_y; y++) {
        int half = body_r * (tip_y - y) / (tip_y - body_cy);
        int dx;

        for (dx = -half; dx <= half; dx++) {
            int x = px + dx;

            if (!cute_eye_in_ellipse(x, y, px, py, prx, pry)) {
                continue;
            }
            if (!cute_eye_in_ellipse(x, y, eye_cx, eye_cy, eye_rx, eye_ry)) {
                continue;
            }
            cute_eye_px(fb, w, h, x, y, color);
        }
    }
}

static inline void cute_eye_draw_round(uint16_t *fb, int w, int h, const CUTE_EYE_STATE_T *s, int x0, int x1, int top,
                                       int bottom, float look_x, float look_y, uint16_t iris_color)
{
    int      bw;
    int      bh;
    int      rx;
    int      ry;
    int      cx;
    int      cy;
    int      rim;
    uint16_t iris;
    int      prx;
    int      pry;
    int      room_x;
    int      room_y;
    int      px;
    int      py;
    int      pr;
    int      h1;

    look_x = cute_eye_clampf(look_x, -1.0f, 1.0f);
    look_y = cute_eye_clampf(look_y, -1.0f, 1.0f);
    bw     = x1 - x0;
    bh     = bottom - top;
    if (bw < 2) {
        bw = 2;
    }
    if (bh < 2) {
        bh = 2;
    }
    rx = bw / 2;
    ry = bh / 2;
    if (rx < 1) {
        rx = 1;
    }
    if (ry < 1) {
        ry = 1;
    }
    if (ry * 4 >= rx * 3 && rx * 4 >= ry * 3) {
        /* Circle follows the opening. The clamp below keeps the rim on screen. */
        int r = ry;

        if (r < 2) {
            r = 2;
        }
        rx = r;
        ry = r;
    } else {
        if (rx < 1) {
            rx = 1;
        }
        if (ry < 1) {
            ry = 1;
        }
    }
    cx  = (x0 + x1) / 2;
    cy  = (top + bottom) / 2;
    rim = s->listen ? 4 : 2;
    {
        /* Fit the resting 2px rim. The thicker listen ring may clip at the edge. */
        int edge  = 2;
        int fit_x = cx - edge;
        int fit_y = cy - edge;
        int right = (w - 1) - cx - edge;
        int below = (h - 1) - cy - edge;
        int fit;

        if (right < fit_x) {
            fit_x = right;
        }
        if (below < fit_y) {
            fit_y = below;
        }
        fit = fit_x < fit_y ? fit_x : fit_y;
        if (fit < 1) {
            fit = 1;
        }
        if (rx > fit) {
            rx = fit;
        }
        if (ry > fit) {
            ry = fit;
        }
    }
    iris = iris_color;
    if (s->color == 'b') {
        iris = CUTE_EYE_RGB(64, 156, 255);
    }
    cute_eye_fill_ellipse(fb, w, h, cx, cy, rx + rim, ry + rim, CUTE_EYE_WHITE);
    cute_eye_fill_ellipse(fb, w, h, cx, cy, rx, ry, iris);
    if (rx < 5 || ry < 3) {
        return;
    }
    prx = rx * 76 / 100;
    if (ry < rx) {
        prx = prx * (rx * 3 + ry) / (rx * 4);
    }
    if (s->squint) {
        prx = prx * 3 / 4;
    }
    if (prx < 2) {
        prx = 2;
    }
    pry = prx * 6 / 5;
    if (pry < 2) {
        pry = 2;
    }
    /* Keep pupil center inside the socket (was rx*2/3 and could leave the rim). */
    room_x = rx - prx;
    if (room_x > rx / 3) {
        room_x = rx / 3;
    }
    room_y = ry - pry;
    if (room_y > room_x / 2) {
        room_y = room_x / 2;
    }
    if (room_x < 1) {
        room_x = 1;
    }
    if (room_y < 1) {
        room_y = 1;
    }
    px = cx + (int)(look_x * (float)room_x + (look_x >= 0.0f ? 0.5f : -0.5f));
    py = cy + (int)(look_y * (float)room_y + (look_y >= 0.0f ? 0.5f : -0.5f));
    cute_eye_fill_ellipse_in_ellipse(fb, w, h, px, py, prx, pry, cx, cy, rx, ry,
                                      cute_eye_wake_pupil_color(s, s_cute_eye_now_ms));
    if (s->happy) {
        cute_eye_draw_heart(fb, w, h, px, py, prx, pry, cx, cy, rx, ry, CUTE_EYE_RGB(255, 105, 180));
    } else if (s->sad) {
        cute_eye_draw_tear(fb, w, h, px, py, prx, pry, cx, cy, rx, ry, CUTE_EYE_RGB(140, 210, 255));
    }
    pr = prx;
    h1 = pr / 3;
    if (h1 < 1) {
        h1 = 1;
    }
    cute_eye_fill_highlight(fb, w, h, px - pr / 2, py - pr / 2, h1, px, py, prx, pry, cx, cy, rx, ry);
    if (pr >= 5) {
        int h2 = pr / 5;

        if (h2 < 1) {
            h2 = 1;
        }
        cute_eye_fill_highlight(fb, w, h, px + pr / 4, py - pr / 2, h2, px, py, prx, pry, cx, cy, rx, ry);
    }
    if (pr >= 8) {
        int hx = px - pr / 3;
        int hy = py + pr / 5;

        if (cute_eye_in_ellipse(hx, hy, px, py, prx, pry) && cute_eye_in_ellipse(hx, hy, cx, cy, rx, ry)) {
            cute_eye_px(fb, w, h, hx, hy, CUTE_EYE_WHITE);
        }
    }
}

static inline void cute_eye_apply_blink_y(const CUTE_EYE_STATE_T *s, int *y, int center_y)
{
    int closed_y;

    if (s->blink_t <= 0.0f) {
        return;
    }
    closed_y = (*y <= center_y) ? center_y - 1 : center_y + 1;
    *y       = (int)((float)(*y) + ((float)closed_y - (float)(*y)) * s->blink_t + 0.5f);
}

static inline void cute_eye_soften(const CUTE_EYE_STATE_T *s, int *top_l, int bot_l, int *top_r, int bot_r)
{
    int h_l = bot_l - *top_l;
    int h_r = bot_r - *top_r;

    if (h_l < 1) {
        h_l = 1;
    }
    if (h_r < 1) {
        h_r = 1;
    }
    if (s->happy || s->sad) {
        h_l = (h_l * 3 + 1) / 2;
        h_r = (h_r * 3 + 1) / 2;
    }
    if (h_l < 2) {
        h_l = 2;
    }
    if (h_r < 2) {
        h_r = 2;
    }
    *top_l = bot_l - h_l;
    *top_r = bot_r - h_r;
}

static inline void cute_eye_draw_mouth(uint16_t *fb, int w, int h, const CUTE_EYE_STATE_T *s, float g, int left, int right)
{
    /* The AI core shows eyes only. Talking does not paint a mouth. */
    (void)fb;
    (void)w;
    (void)h;
    (void)s;
    (void)g;
    (void)left;
    (void)right;
}

#define CUTE_EYE_CORNER_R     7
#define CUTE_EYE_BORDER       3
#define CUTE_EYE_BORDER_LISTEN 6

typedef struct {
    int   t1x, t1y, t2x, t2y;
    float cx, cy;
    float a1, a2;
    int   r;
    bool  ok;
} CUTE_EYE_FILLET_T;

static CUTE_EYE_FILLET_T s_classic_ears[4];
static int               s_classic_vx[4];
static int               s_classic_vy[4];
static bool              s_classic_ear_skip;

static inline uint16_t cute_eye_classic_fill(char scheme)
{
    if (scheme == 'o') {
        return CUTE_EYE_RGB(255, 128, 0);
    }
    if (scheme == 'p') {
        return CUTE_EYE_RGB(255, 105, 180);
    }
    if (scheme == 'g') {
        return CUTE_EYE_RGB(0, 150, 40);
    }
    if (scheme == 'r') {
        return CUTE_EYE_RGB(255, 0, 0);
    }
    if (scheme == 'y') {
        return CUTE_EYE_RGB(255, 255, 0);
    }
    if (scheme == 'v') {
        return CUTE_EYE_RGB(160, 64, 220);
    }
    return CUTE_EYE_RGB(0, 0, 255);
}

static inline uint16_t cute_eye_classic_socket(char scheme)
{
    if (scheme == 'b') {
        return CUTE_EYE_RGB(0, 255, 0);
    }
    if (scheme == 'o' || scheme == 'p' || scheme == 'r' || scheme == 'y') {
        return CUTE_EYE_RGB(80, 220, 255);
    }
    return CUTE_EYE_RGB(255, 200, 64);
}

static inline int cute_eye_corner_r(const CUTE_EYE_STATE_T *s, int corner, float g)
{
    int  r   = cute_eye_scaled(CUTE_EYE_CORNER_R, g);
    bool top = (corner == 0 || corner == 1);

    if (s->happy) {
        r = top ? r * 4 : r / 2;
    } else if (s->sad) {
        r = top ? r / 2 : r * 3;
    }
    if (r < 1) {
        r = 1;
    }
    return r;
}

static inline int cute_eye_tri_sign(int px, int py, int ax, int ay, int bx, int by)
{
    return (px - bx) * (ay - by) - (ax - bx) * (py - by);
}

static inline bool cute_eye_point_in_tri(int x, int y, int x0, int y0, int x1, int y1, int x2, int y2)
{
    int  d0     = cute_eye_tri_sign(x, y, x0, y0, x1, y1);
    int  d1     = cute_eye_tri_sign(x, y, x1, y1, x2, y2);
    int  d2     = cute_eye_tri_sign(x, y, x2, y2, x0, y0);
    bool has_neg = (d0 < 0) || (d1 < 0) || (d2 < 0);
    bool has_pos = (d0 > 0) || (d1 > 0) || (d2 > 0);

    return !(has_neg && has_pos);
}

static inline bool cute_eye_make_fillet(int ax, int ay, int px, int py, int bx, int by, int r_req, CUTE_EYE_FILLET_T *f)
{
    float u1x;
    float u1y;
    float u2x;
    float u2y;
    float len1;
    float len2;
    float dot;
    float ang;
    float half;
    float s;
    float t;
    float d;
    float max_d;
    float edge_frac;
    float dist_c;
    float bis_x;
    float bis_y;
    float bis_len;
    int   r;

    f->ok = false;
    f->r  = 0;
    if (r_req <= 0) {
        return false;
    }
    u1x  = (float)(ax - px);
    u1y  = (float)(ay - py);
    u2x  = (float)(bx - px);
    u2y  = (float)(by - py);
    len1 = sqrtf(u1x * u1x + u1y * u1y);
    len2 = sqrtf(u2x * u2x + u2y * u2y);
    if (len1 < 2.0f || len2 < 2.0f) {
        return false;
    }
    u1x /= len1;
    u1y /= len1;
    u2x /= len2;
    u2y /= len2;
    dot = cute_eye_clampf(u1x * u2x + u1y * u2y, -1.0f, 1.0f);
    ang = acosf(dot);
    if (ang < 0.25f || ang > 2.95f) {
        return false;
    }
    half = ang * 0.5f;
    s    = sinf(half);
    t    = tanf(half);
    if (s < 0.05f || t < 0.05f) {
        return false;
    }
    r         = r_req;
    d         = (float)r / t;
    edge_frac = 0.45f;
    if (r_req >= cute_eye_scaled(CUTE_EYE_CORNER_R, 1.0f) * 2) {
        edge_frac = 0.85f;
    }
    max_d = (len1 < len2 ? len1 : len2) * edge_frac;
    if (d > max_d) {
        d = max_d;
        r = (int)(d * t + 0.5f);
        if (r < 1) {
            return false;
        }
    }
    f->t1x = (int)((float)px + u1x * d + (u1x >= 0.0f ? 0.5f : -0.5f));
    f->t1y = (int)((float)py + u1y * d + (u1y >= 0.0f ? 0.5f : -0.5f));
    f->t2x = (int)((float)px + u2x * d + (u2x >= 0.0f ? 0.5f : -0.5f));
    f->t2y = (int)((float)py + u2y * d + (u2y >= 0.0f ? 0.5f : -0.5f));
    dist_c = (float)r / s;
    bis_x  = u1x + u2x;
    bis_y  = u1y + u2y;
    bis_len = sqrtf(bis_x * bis_x + bis_y * bis_y);
    if (bis_len < 0.01f) {
        return false;
    }
    bis_x /= bis_len;
    bis_y /= bis_len;
    f->cx = (float)px + bis_x * dist_c;
    f->cy = (float)py + bis_y * dist_c;
    f->a1 = atan2f((float)f->t1y - f->cy, (float)f->t1x - f->cx);
    f->a2 = atan2f((float)f->t2y - f->cy, (float)f->t2x - f->cx);
    f->r  = r;
    f->ok = true;
    return true;
}

static inline bool cute_eye_pixel_in_ear(const CUTE_EYE_FILLET_T *f, int vx, int vy, int x, int y)
{
    float dx;
    float dy;

    if (!f->ok) {
        return false;
    }
    if (!cute_eye_point_in_tri(x, y, vx, vy, f->t1x, f->t1y, f->t2x, f->t2y)) {
        return false;
    }
    dx = (float)x - f->cx;
    dy = (float)y - f->cy;
    return dx * dx + dy * dy > (float)f->r * (float)f->r;
}

static inline bool cute_eye_pixel_in_ears(int x, int y)
{
    int i;

    if (!s_classic_ear_skip) {
        return false;
    }
    for (i = 0; i < 4; i++) {
        if (cute_eye_pixel_in_ear(&s_classic_ears[i], s_classic_vx[i], s_classic_vy[i], x, y)) {
            return true;
        }
    }
    return false;
}

static inline void cute_eye_set_ears(const CUTE_EYE_STATE_T *s, const int vx[4], const int vy[4], float g)
{
    int i;

    s_classic_ear_skip = true;
    for (i = 0; i < 4; i++) {
        int prev = (i + 3) & 3;
        int next = (i + 1) & 3;

        s_classic_vx[i] = vx[i];
        s_classic_vy[i] = vy[i];
        cute_eye_make_fillet(vx[prev], vy[prev], vx[i], vy[i], vx[next], vy[next], cute_eye_corner_r(s, i, g),
                             &s_classic_ears[i]);
    }
}

static inline void cute_eye_draw_line(uint16_t *fb, int w, int h, int x0, int y0, int x1, int y1, uint16_t color)
{
    int dx  = x1 - x0;
    int sx  = x0 < x1 ? 1 : -1;
    int dy  = y1 - y0;
    int sy  = y0 < y1 ? 1 : -1;
    int err;

    if (dx < 0) {
        dx = -dx;
    }
    if (dy < 0) {
        dy = -dy;
    }
    dy  = -dy;
    err = dx + dy;

    for (;;) {
        int e2;

        cute_eye_px(fb, w, h, x0, y0, color);
        if (x0 == x1 && y0 == y1) {
            break;
        }
        e2 = err * 2;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

static inline void cute_eye_draw_line_thick(uint16_t *fb, int fw, int fh, int x0, int y0, int x1, int y1, uint16_t color,
                                            int thickness)
{
    float len;
    float nx;
    float ny;
    int   half;
    int   i;
    int   dx = x1 - x0;
    int   dy = y1 - y0;

    if (thickness < 1) {
        return;
    }
    len = sqrtf((float)dx * (float)dx + (float)dy * (float)dy);
    if (len < 0.5f) {
        cute_eye_px(fb, fw, fh, x0, y0, color);
        return;
    }
    nx   = (float)(-dy) / len;
    ny   = (float)dx / len;
    half = thickness / 2;
    for (i = -half; i <= thickness - 1 - half; i++) {
        float ox = nx * (float)i;
        float oy = ny * (float)i;
        int   xa = x0 + (int)(ox + (ox >= 0.0f ? 0.5f : -0.5f));
        int   ya = y0 + (int)(oy + (oy >= 0.0f ? 0.5f : -0.5f));
        int   xb = x1 + (int)(ox + (ox >= 0.0f ? 0.5f : -0.5f));
        int   yb = y1 + (int)(oy + (oy >= 0.0f ? 0.5f : -0.5f));

        cute_eye_draw_line(fb, fw, fh, xa, ya, xb, yb, color);
    }
}

static inline void cute_eye_draw_arc(uint16_t *fb, int w, int h, float cx, float cy, float r, float a1, float a2,
                                     uint16_t color, int thickness)
{
    float delta;
    float ad;
    int   steps;
    int   half;
    int   i;

    if (r < 0.5f || thickness < 1) {
        return;
    }
    delta = a2 - a1;
    while (delta <= -3.1415926f) {
        delta += 2.0f * 3.1415926f;
    }
    while (delta > 3.1415926f) {
        delta -= 2.0f * 3.1415926f;
    }
    ad    = fabsf(delta);
    steps = (int)(ad * r * 2.0f + 0.5f) + 4;
    if (steps < 6) {
        steps = 6;
    }
    half = thickness / 2;
    for (i = 0; i <= steps; i++) {
        float a = a1 + delta * ((float)i / (float)steps);
        float c = cosf(a);
        float s = sinf(a);
        int   t;

        for (t = -half; t <= thickness - 1 - half; t++) {
            float rr = r + (float)t;

            if (rr < 0.5f) {
                continue;
            }
            cute_eye_px(fb, w, h, (int)(cx + c * rr + 0.5f), (int)(cy + s * rr + 0.5f), color);
        }
    }
}

static inline void cute_eye_fill_scan(uint16_t *fb, int w, int h, int y, int xa, int xb, uint16_t color)
{
    int x;

    if (y < 0 || y >= h) {
        return;
    }
    if (xa > xb) {
        int t = xa;
        xa    = xb;
        xb    = t;
    }
    if (xa < 0) {
        xa = 0;
    }
    if (xb > w - 1) {
        xb = w - 1;
    }
    for (x = xa; x <= xb; x++) {
        if (cute_eye_pixel_in_ears(x, y)) {
            continue;
        }
        cute_eye_px(fb, w, h, x, y, color);
    }
}

static inline void cute_eye_fill_triangle(uint16_t *fb, int w, int h, int x0, int y0, int x1, int y1, int x2, int y2,
                                          uint16_t color)
{
    int dx01;
    int dy01;
    int dx02;
    int dy02;
    int dx12;
    int dy12;
    int sa;
    int sb;
    int y;
    int y_end;

    if (y0 > y1) {
        int tx = x0;
        int ty = y0;
        x0 = x1;
        y0 = y1;
        x1 = tx;
        y1 = ty;
    }
    if (y1 > y2) {
        int tx = x1;
        int ty = y1;
        x1 = x2;
        y1 = y2;
        x2 = tx;
        y2 = ty;
    }
    if (y0 > y1) {
        int tx = x0;
        int ty = y0;
        x0 = x1;
        y0 = y1;
        x1 = tx;
        y1 = ty;
    }
    if (y0 == y2) {
        int xa = x0;
        int xb = x0;

        if (x1 < xa) {
            xa = x1;
        }
        if (x2 < xa) {
            xa = x2;
        }
        if (x1 > xb) {
            xb = x1;
        }
        if (x2 > xb) {
            xb = x2;
        }
        cute_eye_fill_scan(fb, w, h, y0, xa, xb, color);
        return;
    }
    dx01  = x1 - x0;
    dy01  = y1 - y0;
    dx02  = x2 - x0;
    dy02  = y2 - y0;
    dx12  = x2 - x1;
    dy12  = y2 - y1;
    sa    = 0;
    sb    = 0;
    y_end = (y1 == y2) ? y1 : y1 - 1;
    for (y = y0; y <= y_end; y++) {
        int xa = x0 + (dy01 ? sa / dy01 : 0);
        int xb = x0 + (dy02 ? sb / dy02 : 0);

        sa += dx01;
        sb += dx02;
        cute_eye_fill_scan(fb, w, h, y, xa, xb, color);
    }
    sa = dx12 * (y_end + 1 - y1);
    sb = dx02 * (y_end + 1 - y0);
    for (y = y_end + 1; y <= y2; y++) {
        int xa = x1 + (dy12 ? sa / dy12 : 0);
        int xb = x0 + (dy02 ? sb / dy02 : 0);

        sa += dx12;
        sb += dx02;
        cute_eye_fill_scan(fb, w, h, y, xa, xb, color);
    }
}

static inline void cute_eye_draw_socket(uint16_t *fb, int w, int h, const CUTE_EYE_STATE_T *s, const int vx[4],
                                        const int vy[4], uint16_t border, float g)
{
    CUTE_EYE_FILLET_T fillet[4];
    int               thick = s->listen ? cute_eye_scaled(CUTE_EYE_BORDER_LISTEN, g) : cute_eye_scaled(CUTE_EYE_BORDER, g);
    int               i;

    for (i = 0; i < 4; i++) {
        int prev = (i + 3) & 3;
        int next = (i + 1) & 3;

        cute_eye_make_fillet(vx[prev], vy[prev], vx[i], vy[i], vx[next], vy[next], cute_eye_corner_r(s, i, g),
                             &fillet[i]);
    }
    for (i = 0; i < 4; i++) {
        int next = (i + 1) & 3;
        int x0   = fillet[i].ok ? fillet[i].t2x : vx[i];
        int y0   = fillet[i].ok ? fillet[i].t2y : vy[i];
        int x1   = fillet[next].ok ? fillet[next].t1x : vx[next];
        int y1   = fillet[next].ok ? fillet[next].t1y : vy[next];

        cute_eye_draw_line_thick(fb, w, h, x0, y0, x1, y1, border, thick);
    }
    for (i = 0; i < 4; i++) {
        if (fillet[i].ok) {
            cute_eye_draw_arc(fb, w, h, fillet[i].cx, fillet[i].cy, (float)fillet[i].r, fillet[i].a1, fillet[i].a2,
                              border, thick);
        }
    }
}

static inline void cute_eye_paint_quad(uint16_t *fb, int w, int h, const CUTE_EYE_STATE_T *s, const int vx[4],
                                       const int vy[4], uint16_t fill, uint16_t border, float g)
{
    cute_eye_set_ears(s, vx, vy, g);
    cute_eye_fill_triangle(fb, w, h, vx[0], vy[0], vx[1], vy[1], vx[0], vy[3], fill);
    cute_eye_fill_triangle(fb, w, h, vx[0], vy[3], vx[1], vy[1], vx[1], vy[2], fill);
    s_classic_ear_skip = false;
    cute_eye_draw_socket(fb, w, h, s, vx, vy, border, g);
}

static inline int cute_eye_top_at(int x, int x0, int span, int top0, int top1)
{
    if (span <= 0) {
        return top0;
    }
    return top0 + (top1 - top0) * (x - x0) / span;
}

static inline void cute_eye_draw_classic(uint16_t *fb, int w, int h, const CUTE_EYE_STATE_T *s, float g, int base_w,
                                         int pupil_w, int offset_x, int bottom_y, int left_height, int right_height)
{
    int eye_w = base_w;
    int total = eye_w * 2 + pupil_w;
    int x0    = w / 2 - total / 2 + offset_x;
    int x1    = x0 + eye_w;
    int x2    = x1 + pupil_w;
    int x3    = x2 + eye_w;
    int top0  = bottom_y - left_height;
    int top1  = bottom_y - right_height;
    int span  = x3 - x0;
    int left_vx[4];
    int left_vy[4];
    int right_vx[4];
    int right_vy[4];
    int top_most;
    int center_y;
    uint16_t fill   = cute_eye_classic_fill(s->color);
    uint16_t border = cute_eye_classic_socket(s->color);

    left_vx[0] = x0;
    left_vx[1] = x1;
    left_vx[2] = x1;
    left_vx[3] = x0;
    left_vy[0] = cute_eye_top_at(x0, x0, span, top0, top1);
    left_vy[1] = cute_eye_top_at(x1, x0, span, top0, top1);
    left_vy[2] = bottom_y;
    left_vy[3] = bottom_y;
    right_vx[0] = x2;
    right_vx[1] = x3;
    right_vx[2] = x3;
    right_vx[3] = x2;
    right_vy[0] = cute_eye_top_at(x2, x0, span, top0, top1);
    right_vy[1] = cute_eye_top_at(x3, x0, span, top0, top1);
    right_vy[2] = bottom_y;
    right_vy[3] = bottom_y;
    top_most = left_vy[0];
    if (left_vy[1] < top_most) {
        top_most = left_vy[1];
    }
    if (right_vy[0] < top_most) {
        top_most = right_vy[0];
    }
    if (right_vy[1] < top_most) {
        top_most = right_vy[1];
    }
    center_y = (top_most + bottom_y) / 2;
    if (s->blink_t > 0.0f) {
        cute_eye_apply_blink_y(s, &left_vy[0], center_y);
        cute_eye_apply_blink_y(s, &left_vy[1], center_y);
        cute_eye_apply_blink_y(s, &right_vy[0], center_y);
        cute_eye_apply_blink_y(s, &right_vy[1], center_y);
        cute_eye_apply_blink_y(s, &left_vy[2], center_y);
        cute_eye_apply_blink_y(s, &left_vy[3], center_y);
        cute_eye_apply_blink_y(s, &right_vy[2], center_y);
        cute_eye_apply_blink_y(s, &right_vy[3], center_y);
    }
    cute_eye_paint_quad(fb, w, h, s, left_vx, left_vy, fill, border, g);
    cute_eye_paint_quad(fb, w, h, s, right_vx, right_vy, fill, border, g);
    (void)h;
}

/* font6x8 columns; bit 0 is the top row. Same glyphs as the body sleep puff. */
static inline void cute_eye_glyph6x8(uint16_t *fb, int w, int h, int x, int y, const uint8_t cols[6], float scale,
                                     uint16_t color, bool bold)
{
    int block;
    int x_end;
    int y_end;
    int col;
    int row;

    if (scale < 1.0f) {
        scale = 1.0f;
    }
    block = (int)(scale + 0.5f);
    x_end = x + (int)(6.0f * scale + 0.5f);
    y_end = y + (int)(8.0f * scale + 0.5f);
    for (col = 0; col < 6; col++) {
        int px     = x + (int)((float)col * scale);
        int next_x = (col + 1 < 6) ? x + (int)((float)(col + 1) * scale) : x_end;
        int pw     = next_x - px;

        if (pw < block) {
            pw = block;
        }
        for (row = 0; row < 8; row++) {
            int py;
            int next_y;
            int ph;
            int dx;
            int dy;

            if (!(cols[col] & (1 << row))) {
                continue;
            }
            py     = y + (int)((float)row * scale);
            next_y = (row + 1 < 8) ? y + (int)((float)(row + 1) * scale) : y_end;
            ph     = next_y - py;
            if (ph < block) {
                ph = block;
            }
            for (dy = 0; dy < ph; dy++) {
                for (dx = 0; dx < pw; dx++) {
                    cute_eye_px(fb, w, h, px + dx, py + dy, color);
                }
            }
            if (bold) {
                for (dy = 0; dy < ph; dy++) {
                    cute_eye_px(fb, w, h, px + pw, py + dy, color);
                }
                for (dx = 0; dx < pw; dx++) {
                    cute_eye_px(fb, w, h, px + dx, py + ph, color);
                }
                cute_eye_px(fb, w, h, px + pw, py + ph, color);
            }
        }
    }
}

static inline void cute_eye_draw_sleep_puff(uint16_t *fb, int w, int h, const CUTE_EYE_STATE_T *s, int anchor_x,
                                            int anchor_y)
{
    static bool     armed;
    static uint32_t epoch;
    static const uint8_t dot_cols[6] = {0x00, 0x60, 0x60, 0x00, 0x00, 0x00};
    static const uint8_t z_cols[6]   = {0x44, 0x64, 0x54, 0x4C, 0x44, 0x00};
    static const uint8_t Z_cols[6]   = {0x61, 0x51, 0x49, 0x45, 0x43, 0x00};
    uint32_t        t;
    uint32_t        cycle_ms;
    int             stage;
    float           u;
    float           scale;
    int             travel_x;
    int             travel_y;
    int             room_x;
    int             room_y;
    int             gw;
    int             gh;
    int             cx;
    int             y_base;
    int             x;
    int             y;
    bool            bold;
    const uint8_t  *cols;
    uint16_t        color = CUTE_EYE_RGB(255, 255, 0);

    if (!s || !s->sleep_on || s->sleep_h > 1) {
        armed = false;
        return;
    }
    if (!armed) {
        armed = true;
        epoch = s_cute_eye_now_ms;
    }
    cycle_ms = 420u * 3u + 240u;
    t        = (s_cute_eye_now_ms - epoch) % cycle_ms;
    if (t >= 420u * 3u) {
        return;
    }
    stage = (int)(t / 420u);
    if (stage > 2) {
        stage = 2;
    }
    u     = (float)t / (float)(420u * 3u);
    cols  = dot_cols;
    scale = 2.0f;
    bold  = false;
    if (stage == 1) {
        cols  = z_cols;
        scale = 1.5f;
        bold  = true;
    } else if (stage == 2) {
        cols  = Z_cols;
        scale = 2.0f;
        bold  = true;
    }
    gw       = (int)(6.0f * scale + 0.5f);
    gh       = (int)(8.0f * scale + 0.5f);
    travel_x = w / 5;
    travel_y = h / 4 + h / 5;
    room_x   = w - 2 - (anchor_x + 12 / 2);
    room_y   = anchor_y - 16 - 1;
    if (room_x < 6) {
        room_x = 6;
    }
    if (room_y < 6) {
        room_y = 6;
    }
    if (travel_x > room_x) {
        travel_x = room_x;
    }
    if (travel_y > room_y) {
        travel_y = room_y;
    }
    cx     = anchor_x + (int)(u * (float)travel_x + 0.5f);
    y_base = anchor_y - (int)(u * (float)travel_y + 0.5f);
    x      = cx - gw / 2;
    y      = y_base - gh;
    if (x + gw > w - 1) {
        x = w - 1 - gw;
    }
    if (x < 0) {
        x = 0;
    }
    if (y < 0) {
        y = 0;
    }
    cute_eye_glyph6x8(fb, w, h, x, y, cols, scale, color, bold);
}

static inline void cute_eye_draw_frame(uint16_t *fb, int w, int h, const CUTE_EYE_STATE_T *s, uint32_t now_ms)
{
    float g;
    float look_x;
    float look_y;
    int   base_w;
    int   base_h;
    int   pupil_w;
    int   offset_x;
    int   offset_y;
    int   typ_h;
    int   bottom_y;
    float eye_h_scale;
    float cute_rest;
    float left_scale;
    float right_scale;
    float grow;
    int   left_height;
    int   right_height;
    int   total_w;
    int   left_x;
    int   right_x;
    int   left_top;
    int   right_top;
    int   top_most;
    int   center_y;
    int   gap;
    int   eye_w;
    int   sep;
    int   lx0;
    int   lx1;
    int   rx0;
    int   rx1;
    int   top_l;
    int   top_r;
    int   bot_l;
    int   bot_r;
    uint16_t iris;

    int panel_w;
    int shift;
    int view_w;

    if (!fb || w < 8 || h < 8 || !s) {
        return;
    }
    s_cute_eye_now_ms = now_ms;
    panel_w = w;
    shift   = CUTE_EYE_VIEW_SHIFT_X;
    if (shift < 0) {
        shift = 0;
    }
    if (shift > panel_w - 8) {
        shift = panel_w - 8;
    }
    view_w              = panel_w - shift;
    s_cute_eye_origin_x = shift;
    s_cute_eye_stride   = panel_w;
    w                   = view_w;
    memset(fb, 0, (size_t)panel_w * (size_t)h * sizeof(uint16_t));

    g = (float)panel_w / 160.0f;
    if ((float)h / 80.0f < g) {
        g = (float)h / 80.0f;
    }
    if (g < 0.5f) {
        g = 0.5f;
    }

    look_x = cute_eye_clampf(s->gaze_x, -1.0f, 1.0f);
    look_y = cute_eye_clampf(s->gaze_y, -1.0f, 1.0f);

    base_w  = cute_eye_scaled(35, g);
    base_h  = cute_eye_scaled(37, g);
    /* A little larger. The inner gap stays at pupil_w. */
    base_w = base_w * 6 / 5;
    base_h = base_h * 6 / 5;
    if (s->round_eyes) {
        /* Opening tall enough for a circle whose rim meets the screen edge. */
        base_h = base_h * 5 / 4;
    } else if (s->happy) {
        base_w = base_w * 6 / 5;
    }
    pupil_w = cute_eye_scaled(20, g) * 5 / 4;
    /* Wider inner gap for both styles. Eye width is unchanged. */
    pupil_w = pupil_w * 4 / 3;
    /* Round sockets stay put; pupils slide. Classic used to slide the whole
     * socket — under external Jr gaze (gamepad/App) keep sockets fixed too. */
    offset_x = 0;
    offset_y = 0;
    if (!s->round_eyes && !s->gaze_external) {
        offset_x = (int)((float)base_w / 2.5f * look_x);
        offset_y = (int)((float)base_w / 2.5f * look_y);
    }
    eye_h_scale = 1.0f;
    if (!s->round_eyes && !s->gaze_external) {
        float pitch = fabsf(look_y * 45.0f);

        if (pitch > 20.0f) {
            pitch = 20.0f;
        }
        eye_h_scale = 1.0f + 0.2f * (1.0f - pitch / 20.0f);
        typ_h       = (int)((float)base_h * eye_h_scale * 0.8f + 0.5f);
    } else if (!s->round_eyes) {
        typ_h = (int)((float)base_h * 0.8f + 0.5f);
    } else {
        typ_h = (int)((float)base_h * 0.8f * 1.1f + 0.5f);
    }
    if (s->round_eyes) {
        /* Another 5px below the centered pair. */
        bottom_y = h / 2 + typ_h / 2 + offset_y + cute_eye_scaled(5, g);
    } else {
        bottom_y = h / 2 + typ_h / 2 + offset_y - cute_eye_scaled(5, g);
    }
    if (bottom_y > h) {
        bottom_y = h;
    }

    (void)grow;
    if (s->round_eyes || s->gaze_external) {
        /* Both sockets keep the same rest size. Gaze moves only the pupil. */
        cute_rest    = s->round_eyes ? (0.8f * 1.1f) : 0.8f;
        left_scale   = cute_rest;
        right_scale  = cute_rest;
        left_height  = (int)((float)base_h * left_scale);
        right_height = (int)((float)base_h * right_scale);
    } else {
        cute_rest    = 0.0f;
        left_scale   = 0.8f - 0.2f * look_x;
        right_scale  = 0.8f + 0.2f * look_x;
        left_height  = (int)((float)base_h * eye_h_scale * left_scale);
        right_height = (int)((float)base_h * eye_h_scale * right_scale);
    }
    if (left_height < cute_eye_scaled(12, g)) {
        left_height = cute_eye_scaled(12, g);
    }
    if (right_height < cute_eye_scaled(12, g)) {
        right_height = cute_eye_scaled(12, g);
    }
    if (s->squint || s->happy || s->sad) {
        int num = (s->squint) ? 1 : 2;
        int den = (s->squint) ? 2 : 3;
        int left_top_y  = bottom_y - left_height;
        int right_top_y = bottom_y - right_height;
        int top         = (left_top_y < right_top_y) ? left_top_y : right_top_y;
        int mid_y       = (top + bottom_y) / 2;
        int new_span;

        left_height  = left_height * num / den;
        right_height = right_height * num / den;
        if (left_height < 6) {
            left_height = 6;
        }
        if (right_height < 6) {
            right_height = 6;
        }
        new_span = (left_height > right_height) ? left_height : right_height;
        bottom_y = mid_y + new_span / 2;
    }
    if (s->sleep_on) {
        int tenths      = s->sleep_h;
        int left_top_y  = bottom_y - left_height;
        int right_top_y = bottom_y - right_height;
        int top         = (left_top_y < right_top_y) ? left_top_y : right_top_y;
        int mid_y       = (top + bottom_y) / 2;
        int new_span;

        if (tenths < 0) {
            tenths = 0;
        }
        if (tenths > 10) {
            tenths = 10;
        }
        left_height  = (left_height * tenths + 5) / 10;
        right_height = (right_height * tenths + 5) / 10;
        if (tenths > 0) {
            if (left_height < 1) {
                left_height = 1;
            }
            if (right_height < 1) {
                right_height = 1;
            }
        }
        new_span = (left_height > right_height) ? left_height : right_height;
        bottom_y = mid_y + new_span / 2;
    }

    total_w   = base_w * 2 + pupil_w;
    left_x    = w / 2 - total_w / 2 + offset_x;
    right_x   = left_x + total_w;
    left_top  = bottom_y - left_height;
    right_top = bottom_y - right_height;
    top_most  = (left_top < right_top) ? left_top : right_top;
    center_y  = (top_most + bottom_y) / 2;
    if (s->round_eyes && s->blink_t > 0.0f) {
        cute_eye_apply_blink_y(s, &left_top, center_y);
        cute_eye_apply_blink_y(s, &right_top, center_y);
        cute_eye_apply_blink_y(s, &bottom_y, center_y);
    }
    if (left_x < 0) {
        left_x = 0;
    }
    if (right_x > w) {
        right_x = w;
    }

    if (s->round_eyes) {
        gap   = pupil_w;
        if (gap < 4) {
            gap = 4;
        }
        eye_w = (right_x - left_x - gap) / 2;
        /* 2px closer to the middle than the old outward nudge of 4. */
        sep   = cute_eye_scaled(2, g);
        top_l = left_top;
        top_r = right_top;
        bot_l = bottom_y;
        bot_r = bottom_y;
        cute_eye_soften(s, &top_l, bot_l, &top_r, bot_r);
        if (eye_w < 8) {
            cute_eye_draw_round(fb, w, h, s, left_x, right_x, top_most, bottom_y, look_x, look_y,
                                cute_eye_iris_color(s->color));
        } else {
            lx0  = left_x - sep;
            lx1  = left_x + eye_w - sep;
            rx0  = right_x - eye_w + sep;
            rx1  = right_x + sep;
            iris = cute_eye_iris_color(s->color);
            cute_eye_draw_round(fb, w, h, s, lx0, lx1, top_l, bot_l, look_x, look_y, iris);
            cute_eye_draw_round(fb, w, h, s, rx0, rx1, top_r, bot_r, look_x, look_y, iris);
        }
    } else {
        cute_eye_draw_classic(fb, w, h, s, g, base_w, pupil_w, offset_x, bottom_y, left_height, right_height);
    }
    cute_eye_draw_mouth(fb, w, h, s, g, left_x, right_x);
    if (s->sleep_on && s->sleep_h <= 1) {
        cute_eye_draw_sleep_puff(fb, w, h, s, (left_x + right_x) / 2, top_most > 2 ? top_most - 2 : 2);
    }
#if CUTE_EYE_VIEW_CENTER_LINE
    {
        int cx = s_cute_eye_origin_x + w / 2;
        int y;

        if ((unsigned)cx < (unsigned)s_cute_eye_stride) {
            for (y = 0; y < h; y++) {
                fb[(size_t)y * (size_t)s_cute_eye_stride + (size_t)cx] = CUTE_EYE_WHITE;
            }
        }
    }
#endif
}

#endif /* CUTE_EYE_DRAW_H */
