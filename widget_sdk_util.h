/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * widget_sdk_util.h - Window, drawing and settings helpers for widgets
 *
 * Handles host window callbacks, shared controls and access to widget settings
 * through the board SDK.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef SURFACE_WIDGET_SDK_UTIL_H_
#define SURFACE_WIDGET_SDK_UTIL_H_

/*---------------------------------------------------------------------------*/
/* INCLUDES                                                                  */
/*---------------------------------------------------------------------------*/

#include "tiku_app.h"
#include "tiku_font.h"
#include "tiku_geom.h"
#include "tiku_gfx.h"
#include "tiku_ui.h"
#include <ctype.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/*---------------------------------------------------------------------------*/
/* CONSTANTS AND MACROS                                                      */
/*---------------------------------------------------------------------------*/

#define WSDK_PI 3.14159265f
#define WSDK_ICON_W 36   /**< Width of a button with a symbol */

/** @brief Export the module entry or a linked descriptor for host tests. */
#if defined(TIKU_APP_SO) && TIKU_APP_SO
#define WSDK_EXPORT_APP(sym, desc) \
    const tiku_app_export_t tiku_app_v1 = { TIKU_APP_ABI, sizeof(desc), &(desc) }
#else
#define WSDK_EXPORT_APP(sym, desc) \
    const tiku_app_descriptor_t sym = desc
#endif

/*---------------------------------------------------------------------------*/
/* TYPES                                                                     */
/*---------------------------------------------------------------------------*/

/** @brief A host window with an optional frame owned by the widget. */
typedef struct {
    const tiku_app_services_t *services;   /**< Borrowed for the window lifetime */
    uint32_t                   win_id;     /**< Zero after close */
    tiku_surface_t            *frame;   /**< Owned pixels for hosts without a paint callback */
    int                        w;
    int                        h;
    void                     (*paint)(void *ctx, uint32_t id, tiku_surface_t *s);
    void                      *ctx;      /**< Argument passed back to paint */
} wsdk_win_t;

/*---------------------------------------------------------------------------*/
/* WINDOW MANAGEMENT                                                         */
/*---------------------------------------------------------------------------*/

/**
 * @brief Open and draw a window. Return -1 if the host or frame is
 *        unavailable.
 */
static inline int wsdk_open(wsdk_win_t *w, const tiku_app_services_t *services,
                            const char *title, int width, int height,
                            int sizeable,
                            void (*paint)(void *, uint32_t, tiku_surface_t *),
                            void *ctx)
{
    memset(w, 0, sizeof *w);
    w->services = services;
    w->w = width;
    w->h = height;
    w->paint = paint;
    w->ctx = ctx;

    if (services == NULL) return -1;
    if (services->open_drawn && services->redraw) {
        w->win_id = services->open_drawn(services->ctx, title, width, height,
                                         paint, ctx);
        if (!w->win_id) return -1;
    } else if (services->open && services->frame) {
        w->frame = tiku_surface_new(width, height, 0);
        if (!w->frame) return -1;
        w->win_id = services->open(services->ctx, title, width, height);
        if (!w->win_id) {
            tiku_surface_free(w->frame);
            w->frame = NULL;
            return -1;
        }
    } else {
        return -1;
    }
    if (services->place) {
        (void)services->place(services->ctx, w->win_id, TIKU_APP_PLACE_NOTE);
    }
    if (sizeable && services->sizeable) {
        services->sizeable(services->ctx, w->win_id);
    }
    if (w->frame) {
        paint(ctx, w->win_id, w->frame);
        (void)services->frame(services->ctx, w->win_id, w->frame->px,
                              w->frame->w, w->frame->h);
    } else {
        services->redraw(services->ctx, w->win_id);
    }
    return 0;
}

/** @brief Paint and submit the owned frame or request a host redraw. */
static inline void wsdk_redraw(wsdk_win_t *w)
{
    if (!w || !w->services || !w->win_id) return;
    if (w->frame && w->paint && w->services->frame) {
        w->paint(w->ctx, w->win_id, w->frame);
        (void)w->services->frame(w->services->ctx, w->win_id, w->frame->px,
                                 w->frame->w, w->frame->h);
    } else if (w->services->redraw) {
        w->services->redraw(w->services->ctx, w->win_id);
    }
}

/**
 * @brief Redraw only the part @p r of the window: the paint callback gets a
 *        surface whose clip stays inside @p r. A host without redraw_part()
 *        draws the whole window.
 */
static inline void wsdk_redraw_part(wsdk_win_t *w, tiku_rect_t r)
{
    tiku_surface_t part;

    if (!w || !w->services || !w->win_id) return;
    if (!w->frame && w->services->redraw_part) {
        w->services->redraw_part(w->services->ctx, w->win_id, r);
        return;
    }
    if (!w->frame || !w->paint || !w->services->frame) {
        wsdk_redraw(w);
        return;
    }
    part = *w->frame;
    part.damage = r;
    part.damage_active = 1;
    tiku_clip_reset(&part);
    w->paint(w->ctx, w->win_id, &part);
    (void)w->services->frame(w->services->ctx, w->win_id, w->frame->px,
                             w->frame->w, w->frame->h);
}

/** @brief Call the person: a time they set has passed. A host without
 *         ring() stays silent. */
static inline void wsdk_ring(const wsdk_win_t *w)
{
    if (w && w->services && w->services->ring) {
        w->services->ring(w->services->ctx);
    }
}

/** @brief Free the local frame and invalidate the window ID. */
static inline void wsdk_close(wsdk_win_t *w)
{
    if (!w) return;
    if (w->frame) {
        tiku_surface_free(w->frame);
        w->frame = NULL;
    }
    w->win_id = 0u;
}

/** @brief Handle resize and return 1 when the widget should close. */
static inline int wsdk_common_event(wsdk_win_t *w, const tiku_event_t *ev)
{
    if (ev->type == TIKU_EVENT_CLOSE ||
        (ev->type == TIKU_EVENT_KEY_DOWN &&
         (ev->key == TIKU_KEY_ESCAPE ||
          ((ev->modifiers & TIKU_MOD_CMD) &&
           (ev->key == 'w' || ev->key == 'q'))))) {
        return 1;
    }
    if (ev->type == TIKU_EVENT_RESIZE && ev->width > 0 && ev->height > 0) {
        w->w = ev->width;
        w->h = ev->height;
        if (w->frame && (w->frame->w != ev->width || w->frame->h != ev->height)) {
            tiku_surface_t *next = tiku_surface_new(ev->width, ev->height, 0);
            if (next) {
                tiku_surface_free(w->frame);
                w->frame = next;
            }
        }
        wsdk_redraw(w);
    }
    return 0;
}

/*---------------------------------------------------------------------------*/
/* FONTS AND COLOURS                                                         */
/*---------------------------------------------------------------------------*/

/** @brief Return the small face for labels and captions. */
static inline const tiku_font_t *wsdk_small_font(void)
{
    return tiku_font_small();
}

/** @brief Select a bold 16-pixel face or the default bold face. */
static inline const tiku_font_t *wsdk_med_font(void)
{
    const tiku_font_t *base = tiku_font_at(16);
    const tiku_font_t *bold = base ? tiku_font_styled(base, TIKU_FONT_BOLD) : NULL;
    return bold ? bold : tiku_font_bold();
}

/** @brief Prefer the high resolution variant of the 14-pixel face. */
static inline const tiku_font_t *wsdk_big_font(void)
{
    const tiku_font_t *base = tiku_font_at(14);
    const tiku_font_t *bold = base ? tiku_font_styled(base, TIKU_FONT_BOLD) : NULL;
    if (bold && bold->hi) return bold->hi;
    if (base && base->hi) return base->hi;
    return tiku_font_bold();
}

/** @brief Test a pointer position against a widget rectangle. */
static inline int wsdk_pt_in(tiku_rect_t r, int x, int y)
{
    return tiku_rect_contains(r, x, y);
}

/** @brief Test a position against a button with a symbol in a banner, which
 *         also answers 4 pixels beside it and 6 above and below it. */
static inline int wsdk_icon_hit(tiku_rect_t r, int x, int y)
{
    return tiku_rect_contains((tiku_rect_t){ r.x - 4, r.y - 6, r.w + 8,
                                             r.h + 12 }, x, y);
}

/** @brief Map a drawing colour through the active theme. */
static inline tiku_rgb_t wsdk_color(tiku_rgb_t c)
{
    return tiku_theme_color(c);
}

/** @brief Return whether the desktop uses the dark theme. */
static inline int wsdk_is_dark(void)
{
    return tiku_theme_is_dark();
}

/** @brief Select the panel tint for the interior of a card. */
static inline tiku_rgb_t wsdk_card_bg(void)
{
    return wsdk_is_dark()
               ? tiku_tint(TIKU_C_PANEL, 0.86f)
               : tiku_tint(TIKU_C_PANEL, 0.50f);
}

/** @brief Select the outline tint for the active theme. */
static inline tiku_rgb_t wsdk_border(void)
{
    return wsdk_is_dark()
               ? tiku_tint(TIKU_C_PANEL, 1.40f)
               : tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2);
}

/*---------------------------------------------------------------------------*/
/* BACKGROUND AND TEXT                                                       */
/*---------------------------------------------------------------------------*/

/** @brief Fill the widget bounds and draw the outer frame. */
static inline void wsdk_paint_bg(tiku_surface_t *s, tiku_rect_t r)
{
    tiku_fill(s, r, TIKU_C_PANEL);
    tiku_frame(s, r, wsdk_border());
}

/** @brief Draw at a top coordinate, adding the ascent for the baseline. */
static inline void wsdk_text(tiku_surface_t *s, const tiku_font_t *f,
                             int x, int top_y, const char *text, tiku_rgb_t c)
{
    tiku_text(s, f, x, top_y + f->ascent, text, c);
}

/** @brief Right-align text within the box and centre it vertically. */
static inline void wsdk_text_right(tiku_surface_t *s, const tiku_font_t *f,
                                   tiku_rect_t r, const char *text,
                                   tiku_rgb_t c)
{
    int tw = tiku_text_width(f, text);
    int tx = r.x + r.w - tw;
    int ty = r.y + (r.h - f->height) / 2 + f->ascent;
    if (tx < r.x) tx = r.x;
    tiku_text(s, f, tx, ty, text, c);
}

/** @brief Copy a string with room for a terminator. NULL supplies empty text. */
static inline void wsdk_copy(char *dst, size_t cap, const char *src)
{
    size_t n;
    if (!dst || cap == 0u) return;
    if (!src) { dst[0] = '\0'; return; }
    n = strlen(src);
    if (n >= cap) n = cap - 1u;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/** @brief Shorten text to the available pixel width, adding dots if they fit. */
static inline void wsdk_fit_text(const tiku_font_t *f, const char *src,
                                 int max_w, char *out, size_t cap)
{
    size_t len;
    if (!out || cap == 0u) return;
    if (!src || max_w <= 0) {
        out[0] = '\0';
        return;
    }
    snprintf(out, cap, "%s", src);
    if (tiku_text_width(f, out) <= max_w) return;
    len = strlen(out);
    while (len > 0u) {
        len--;
        if (len + 4u < cap) {
            memcpy(out + len, "...", 4u);
            if (tiku_text_width(f, out) <= max_w) return;
        }
    }
    out[0] = '\0';
}

/** @brief Return the bounds common to both clip rectangles. */
static inline tiku_rect_t wsdk_clip_intersect(tiku_rect_t a, tiku_rect_t b)
{
    int x0 = a.x > b.x ? a.x : b.x;
    int y0 = a.y > b.y ? a.y : b.y;
    int x1 = (a.x + a.w) < (b.x + b.w) ? (a.x + a.w) : (b.x + b.w);
    int y1 = (a.y + a.h) < (b.y + b.h) ? (a.y + a.h) : (b.y + b.h);
    if (x1 <= x0 || y1 <= y0) return (tiku_rect_t){ 0, 0, 0, 0 };
    return (tiku_rect_t){ x0, y0, x1 - x0, y1 - y0 };
}

/*---------------------------------------------------------------------------*/
/* CONTROLS                                                                  */
/*---------------------------------------------------------------------------*/

/** @brief Draw a labelled selector with the active choice highlighted. */
static inline void wsdk_pill(tiku_surface_t *s, tiku_rect_t r,
                             const char *label, int active)
{
    tiku_ui_button(s, r, label, active ? TIKU_S_ON : 0u);
}

/** @brief Draw a button with its label centred in the hit rectangle. */
static inline void wsdk_button(tiku_surface_t *s, tiku_rect_t r,
                               const char *label, int primary)
{
    tiku_ui_button(s, r, label, primary ? TIKU_S_DEFAULT : 0u);
}

/** @brief Fill the fraction of a horizontal track in the range zero to one. */
static inline void wsdk_bar(tiku_surface_t *s, tiku_rect_t r, float frac,
                            tiku_rgb_t track, tiku_rgb_t fill)
{
    tiku_ui_bar(s, r, frac, track, tiku_theme_color(fill));
}

/** @brief Round the filled fraction of a ring to thousandths of a turn. */
static inline void wsdk_ring_arc(tiku_surface_t *s, int cx, int cy,
                                 int r_out, int r_in, float frac,
                                 tiku_rgb_t track, tiku_rgb_t fill)
{
    int pm;
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;
    pm = (int)(frac * 1000.0f + 0.5f);
    tiku_ring_arc(s, cx, cy, r_out, r_in, 1000, track);
    if (pm > 0) {
        tiku_ring_arc(s, cx, cy, r_out, r_in, pm, tiku_theme_color(fill));
    }
}

/*---------------------------------------------------------------------------*/
/* SETTINGS FILES                                                            */
/*---------------------------------------------------------------------------*/

#ifdef WSDK_HOST_TEST
extern const char *wsdk_test_map_path(const char *path);
#define WSDK_MAP_PATH(p) wsdk_test_map_path(p)
#else
#define WSDK_MAP_PATH(p) (p)
#endif

/**
 * @brief Read up to cap - 1 bytes and terminate the text. Return the byte
 *        count or -1 for invalid arguments or an open failure.
 */
static inline int wsdk_read_file(const char *path, char *out, size_t cap)
{
    int fd;
    size_t total = 0u;
    if (!path || !out || cap < 2u) return -1;
    out[0] = '\0';
    fd = open(WSDK_MAP_PATH(path), O_RDONLY);
    if (fd < 0) return -1;
    while (total + 1u < cap) {
        ssize_t r = read(fd, out + total, cap - 1u - total);
        if (r <= 0) break;
        total += (size_t)r;
    }
    (void)close(fd);
    out[total] = '\0';
    return (int)total;
}

/** @brief Truncate the file and return zero if the full write succeeds. */
static inline int wsdk_write_file(const char *path, const char *data, size_t len)
{
    int fd;
    ssize_t w;
    if (!path || !data) return -1;
    fd = open(WSDK_MAP_PATH(path), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return -1;
    w = write(fd, data, len);
    (void)close(fd);
    return (w == (ssize_t)len) ? 0 : -1;
}

/** @brief Return 1 after copying the first value for the requested key. */
static inline int wsdk_kv_read(const char *path, const char *key,
                               char *out, size_t cap)
{
    char buf[512];
    size_t klen;
    if (!path || !key || !out || cap == 0u) return 0;
    out[0] = '\0';
    if (wsdk_read_file(path, buf, sizeof buf) <= 0) return 0;
    klen = strlen(key);
    char *p = buf;
    while (*p != '\0') {
        char *nl = strchr(p, '\n');
        if (nl) *nl = '\0';
        size_t n = strlen(p);
        while (n > 0u && (p[n - 1u] == '\r' || p[n - 1u] == ' ')) p[--n] = '\0';
        if (strncmp(p, key, klen) == 0 && p[klen] == '=') {
            snprintf(out, cap, "%s", p + klen + 1u);
            return 1;
        }
        if (!nl) break;
        p = nl + 1;
    }
    return 0;
}

/**
 * @brief Return a hash of the file's bytes (FNV-1a), or zero if it cannot be
 *        opened. The board's file store reports no modification time, and a
 *        new setting may have the size of the old one.
 */
static inline uint32_t wsdk_file_stamp(const char *path)
{
    uint8_t part[128];
    uint32_t hash = 2166136261u;
    ssize_t got;
    int fd;

    if (!path) return 0u;
    fd = open(WSDK_MAP_PATH(path), O_RDONLY);
    if (fd < 0) return 0u;
    while ((got = read(fd, part, sizeof part)) > 0) {
        for (ssize_t i = 0; i < got; i++) hash = (hash ^ part[i]) * 16777619u;
    }
    (void)close(fd);
    return hash;
}

#endif /* SURFACE_WIDGET_SDK_UTIL_H_ */
