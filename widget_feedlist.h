/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * widget_feedlist.h - List widget over Atom and RSS feeds
 *
 * Runs a widget that shows rows read from feeds: either the leading entries
 * of one feed, or the first entry of each feed named in the settings. The
 * widget supplies the feed addresses and draws a row.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef SURFACE_WIDGET_FEEDLIST_H_
#define SURFACE_WIDGET_FEEDLIST_H_

/*---------------------------------------------------------------------------*/
/* INCLUDES                                                                  */
/*---------------------------------------------------------------------------*/

#include "widget_feed.h"
#include "widget_net.h"

/*---------------------------------------------------------------------------*/
/* CONSTANTS AND MACROS                                                      */
/*---------------------------------------------------------------------------*/

#define WFL_ROWS_MAX     6u
#define WFL_SETTING_MAX  200u
#define WFL_URL_MAX      320u
#define WFL_LABEL_MAX    48u

/*---------------------------------------------------------------------------*/
/* TYPES                                                                     */
/*---------------------------------------------------------------------------*/

typedef enum {
    WFL_ROW_WAITING = 0,   /**< No reply yet */
    WFL_ROW_ENTRY,         /**< @c entry holds data */
    WFL_ROW_EMPTY,         /**< The feed has no entries */
    WFL_ROW_ERROR          /**< The last request failed and no data is held */
} wfl_row_state_t;

/** @brief One row of the list. */
typedef struct {
    wfeed_entry_t entry;
    char          label[WFL_LABEL_MAX];   /**< Source named in the settings */
    char          feed_title[64];
    uint8_t       state;                  /**< wfl_row_state_t */
} wfl_row_t;

struct wfl;

/** @brief What a widget supplies to the list. */
typedef struct {
    const char *title;        /**< Window and banner title */
    const char *store_path;   /**< Settings file */
    const char *key;          /**< Settings key that holds the sources */
    const char *def;          /**< Value used when the key is absent or invalid */
    tiku_rgb_t  accent;
    int         width;
    int         row_h;
    unsigned    rows;         /**< Rows shown, at most WFL_ROWS_MAX */
    unsigned    slot;         /**< Schedule slot, distinct per widget */
    uint32_t    refresh;      /**< Schedule units between refreshes */
    uint8_t     per_source;   /**< One row per feed instead of per entry */
    uint8_t     head_only;    /**< Rows use no entry text: see wfeed_t */
    /** Return zero for an entry that gets no row. May be NULL. */
    int (*keep)(const wfeed_entry_t *e);
    /**
     * Write the address of feed @p i for @p setting, and for a per-source
     * list the row label. Return zero past the last feed or for a setting
     * that names no valid feed.
     */
    int (*source)(const char *setting, unsigned i, char *url, size_t url_cap,
                  char *label, size_t label_cap);
    /** Draw @p row inside @p r. @p now is the wall clock in seconds. */
    void (*row)(tiku_surface_t *s, tiku_rect_t r, const wfl_row_t *row,
                uint32_t now);
    /** Write the caption line, or leave it empty. May be NULL. */
    void (*caption)(const struct wfl *w, char *out, size_t cap);
} wfl_spec_t;

/** @brief State of a list widget. */
typedef struct wfl {
    wnet_core_t       core;
    const wfl_spec_t *spec;
    char              setting[WFL_SETTING_MAX];
    wfl_row_t         rows[WFL_ROWS_MAX];
    unsigned          count;     /**< Rows in use */
    unsigned          step;      /**< Feed of the request in progress */
    uint8_t           running;   /**< A refresh is part way through its feeds */
    uint8_t           any_ok;    /**< A request of this refresh completed */
    wfeed_t           reader;
    wfeed_entry_t     incoming[WFL_ROWS_MAX];
} wfl_t;

/*---------------------------------------------------------------------------*/
/* SETTINGS                                                                  */
/*---------------------------------------------------------------------------*/

/** @brief Height of the window for the rows in use. */
static inline int wfl_height(const wfl_t *w)
{
    unsigned rows = w->spec->per_source ? w->count : w->spec->rows;

    if (rows == 0u) rows = 1u;
    return 7 + WNET_BANNER_H + 1 + WNET_SUB_H + (int)rows * w->spec->row_h +
           4 + 7;
}

/**
 * @brief Read the sources from the settings file. A per-source list gets
 *        one waiting row per feed. Return 1 if the setting changed.
 */
static inline int wfl_load(wfl_t *w)
{
    const wfl_spec_t *sp = w->spec;
    char setting[WFL_SETTING_MAX], url[WFL_URL_MAX], label[WFL_LABEL_MAX];

    if (!wsdk_kv_read(sp->store_path, sp->key, setting, sizeof setting) ||
        !sp->source(setting, 0u, url, sizeof url, label, sizeof label)) {
        snprintf(setting, sizeof setting, "%s", sp->def);
    }
    w->core.cfg_stamp = wsdk_file_stamp(sp->store_path);
    if (strcmp(setting, w->setting) == 0) return 0;

    memcpy(w->setting, setting, sizeof w->setting);
    memset(w->rows, 0, sizeof w->rows);
    w->count = 0u;
    w->step = 0u;
    w->running = 0u;
    if (sp->per_source) {
        while (w->count < sp->rows && w->count < WFL_ROWS_MAX &&
               sp->source(w->setting, w->count, url, sizeof url, label,
                          sizeof label)) {
            snprintf(w->rows[w->count].label, WFL_LABEL_MAX, "%s", label);
            w->count++;
        }
    }
    return 1;
}

/*---------------------------------------------------------------------------*/
/* REQUESTS                                                                  */
/*---------------------------------------------------------------------------*/

/** @brief Pass body bytes to the reader until it holds the rows it needs. */
static inline int wfl_sink(void *ctx, const uint8_t *data, size_t len)
{
    wfl_t *w = ctx;

    return wfeed_feed(&w->reader, data, len);
}

/** @brief Store what the reader holds for the feed of the current step. */
static inline void wfl_take(wfl_t *w, int ok)
{
    const wfl_spec_t *sp = w->spec;

    if (sp->per_source) {
        wfl_row_t *row = &w->rows[w->step];
        if (ok && w->reader.count > 0u) {
            row->entry = w->incoming[0];
            row->state = WFL_ROW_ENTRY;
        } else if (ok) {
            row->state = WFL_ROW_EMPTY;
        } else if (row->state != WFL_ROW_ENTRY) {
            row->state = WFL_ROW_ERROR;
        }
        if (ok && w->reader.feed_title[0] != '\0') {
            memcpy(row->feed_title, w->reader.feed_title,
                   sizeof row->feed_title);
        }
    } else if (ok) {
        w->count = w->reader.count;
        for (unsigned i = 0u; i < w->count; i++) {
            w->rows[i].entry = w->incoming[i];
            w->rows[i].state = WFL_ROW_ENTRY;
            memcpy(w->rows[i].feed_title, w->reader.feed_title,
                   sizeof w->rows[i].feed_title);
        }
        if (w->count == 0u) {
            memcpy(w->rows[0].feed_title, w->reader.feed_title,
                   sizeof w->rows[0].feed_title);
            w->rows[0].state = WFL_ROW_EMPTY;
        }
    }
}

/**
 * @brief Start the request for the feed of the current step, moving past
 *        feeds whose request cannot start. With no feed left the refresh
 *        ends: complete if a request of it completed, failed otherwise.
 */
static inline void wfl_advance(wfl_t *w, int64_t now_us)
{
    const wfl_spec_t *sp = w->spec;
    unsigned feeds = sp->per_source ? w->count : 1u;
    char url[WFL_URL_MAX], label[WFL_LABEL_MAX];

    while (w->step < feeds) {
        unsigned want = sp->per_source ? 1u : sp->rows;
        if (want > WFL_ROWS_MAX) want = WFL_ROWS_MAX;
        wfeed_init(&w->reader, w->incoming, want);
        w->reader.keep = sp->keep;
        w->reader.head_only = sp->head_only;
        if (sp->source(w->setting, w->step, url, sizeof url, label,
                       sizeof label) &&
            wnet_fetch_start(&w->core.fetch, url)) {
            return;
        }
        wfl_take(w, 0);
        w->step++;
    }
    w->running = 0u;
    if (w->any_ok) wnet_sched_ok(&w->core.sched, now_us, sp->refresh);
    else wnet_sched_failed(&w->core.sched, now_us, sp->refresh);
    wsdk_redraw(&w->core.win);
}

/*---------------------------------------------------------------------------*/
/* DRAWING                                                                   */
/*---------------------------------------------------------------------------*/

/** @brief Draw the card and each row between rules. */
static inline void wfl_paint(void *ctx, uint32_t id, tiku_surface_t *s)
{
    wfl_t *w = ctx;
    const wfl_spec_t *sp = w->spec;
    tiku_rect_t r = { 0, 0, s->w, s->h };
    wnet_frame_t l = wnet_frame(r);
    uint32_t now = WNET_NOW();
    char caption[72];

    (void)id;
    caption[0] = '\0';
    if (sp->caption) sp->caption(w, caption, sizeof caption);
    wnet_paint_frame(s, &l, r, sp->title, NULL, wsdk_color(sp->accent),
                     caption, w->core.status, w->core.sync_pressed);

    if (w->count == 0u || (!sp->per_source &&
                           w->rows[0].state != WFL_ROW_ENTRY)) {
        const char *text = w->rows[0].state == WFL_ROW_EMPTY ? "No entries"
                         : w->core.sched.failed ? "No reply from the feed"
                                                : "Waiting for the feed";
        tiku_text_centered(s, wsdk_small_font(),
                           (tiku_rect_t){ l.body.x, l.body.y, l.body.w,
                                          sp->row_h },
                           text, tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
        return;
    }
    for (unsigned i = 0u; i < w->count; i++) {
        tiku_rect_t row = { l.body.x + 10, l.body.y + 2 + (int)i * sp->row_h,
                            l.body.w - 20, sp->row_h };
        tiku_rect_t saved = s->clip;

        if (row.y + row.h > l.body.y + l.body.h) break;
        if (i > 0u) tiku_hline(s, row.x, row.y, row.w, wnet_rule());
        tiku_clip_set(s, wsdk_clip_intersect(saved, row));
        sp->row(s, row, &w->rows[i], now);
        tiku_clip_set(s, saved);
    }
}

/*---------------------------------------------------------------------------*/
/* EVENTS AND LIFECYCLE                                                      */
/*---------------------------------------------------------------------------*/

/** @brief Start a refresh when the button is released. */
static inline int wfl_event(void *state, const tiku_event_t *ev)
{
    wfl_t *w = state;
    wnet_frame_t l = wnet_frame((tiku_rect_t){ 0, 0, w->core.win.w,
                                               w->core.win.h });

    if (wsdk_common_event(&w->core.win, ev)) return 1;
    if (wnet_sync_event(&l, ev, &w->core.sync_pressed, &w->core.win) &&
        w->core.fetch.id == 0u) {
        w->running = 0u;
        wnet_sched_now(&w->core.sched, w->core.last_poll_us);
    }
    return 0;
}

/**
 * @brief Follow the settings file, the open request and the schedule. A
 *        refresh whose request was replaced resumes at the same feed.
 */
static inline void wfl_tick(void *state, int64_t now_us)
{
    wfl_t *w = state;
    wnet_core_t *c = &w->core;

    if (!wnet_core_poll(c, now_us, w->spec->slot)) return;
    if (wsdk_file_stamp(w->spec->store_path) != c->cfg_stamp && wfl_load(w)) {
        wnet_fetch_cancel(&c->fetch);
        wnet_sched_now(&c->sched, now_us);
        wsdk_redraw(&c->win);
    }
    if (c->fetch.id != 0u) {
        wnet_result_t res = wnet_fetch_pump(&c->fetch, wfl_sink, w);
        if (res == WNET_OK || res == WNET_FAILED) {
            if (res == WNET_OK) w->any_ok = 1u;
            wfl_take(w, res == WNET_OK);
            w->step++;
            wfl_advance(w, now_us);
        } else if (res == WNET_LOST) {
            wnet_sched_lost(&c->sched, now_us);
        }
    } else if (wnet_sched_due(&c->sched, now_us)) {
        if (!w->running) {
            w->running = 1u;
            w->any_ok = 0u;
            w->step = 0u;
        }
        wfl_advance(w, now_us);
    }
    wnet_core_caption(c, now_us);
}

/** @brief End the open request and free the window state. */
static inline void wfl_stop(void *state)
{
    wfl_t *w = state;

    if (!w) return;
    wnet_core_stop(&w->core);
    free(w);
}

/** @brief Read the settings and open the window for @p spec. */
static inline int wfl_start(void **state, const tiku_app_services_t *services,
                            const wfl_spec_t *spec)
{
    wfl_t *w = calloc(1u, sizeof *w);

    if (!w) return -1;
    w->spec = spec;
    (void)wfl_load(w);
    snprintf(w->core.status, sizeof w->core.status, "Saved");
    if (wsdk_open(&w->core.win, services, spec->title, spec->width,
                  wfl_height(w), 0, wfl_paint, w) != 0) {
        wfl_stop(w);
        return -1;
    }
    *state = w;
    return 0;
}

/*---------------------------------------------------------------------------*/
/* ROW HELPERS                                                               */
/*---------------------------------------------------------------------------*/

/** @brief Return the entry's time: @p prefer_published selects that field. */
static inline uint32_t wfl_entry_time(const wfeed_entry_t *e,
                                      int prefer_published)
{
    uint32_t pub = wnet_parse_time(e->published);
    uint32_t upd = wnet_parse_time(e->updated);

    if (prefer_published) return pub != 0u ? pub : upd;
    return upd != 0u ? upd : pub;
}

/**
 * @brief Draw a row of two lines: @p head in bold and @p sub in the small
 *        face, starting @p indent pixels into the row. @p head is shortened
 *        to leave @p head_right_w pixels free at the right for the caller,
 *        and @p sub to leave room for @p sub_right, drawn at the right edge.
 */
static inline void wfl_two_lines(tiku_surface_t *s, tiku_rect_t r, int indent,
                                 const char *head, const char *sub,
                                 const char *sub_right, int head_right_w)
{
    const tiku_font_t *sf = wsdk_small_font();
    const tiku_font_t *bold = tiku_font_bold();
    tiku_rgb_t quiet = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    int block = bold->height + 2 + sf->height;
    int top = r.y + (r.h - block) / 2;
    int sub_w = (sub_right && sub_right[0]) ? tiku_text_width(sf, sub_right) + 8
                                            : 0;
    char fitted[WFEED_TITLE_MAX];

    wsdk_fit_text(bold, head, r.w - indent - head_right_w, fitted,
                  sizeof fitted);
    tiku_text(s, bold, r.x + indent, top + bold->ascent, fitted, TIKU_C_TEXT);
    wsdk_fit_text(sf, sub ? sub : "", r.w - indent - sub_w, fitted,
                  sizeof fitted);
    tiku_text(s, sf, r.x + indent, top + bold->height + 2 + sf->ascent, fitted,
              quiet);
    if (sub_w > 0) {
        tiku_text(s, sf, r.x + r.w - sub_w + 8,
                  top + bold->height + 2 + sf->ascent, sub_right, quiet);
    }
}

/** @brief Return whether @p c may appear in a feed address taken from settings. */
static inline int wfl_safe_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
}

/**
 * @brief Copy token @p i of a space-separated @p list. Return zero if the
 *        list has no such token.
 */
static inline int wfl_token(const char *list, unsigned i, char *out, size_t cap)
{
    const char *p = list;

    for (;;) {
        size_t len = 0u;
        while (*p == ' ' || *p == ',') p++;
        if (*p == '\0') return 0;
        while (p[len] != '\0' && p[len] != ' ' && p[len] != ',') len++;
        if (i == 0u) {
            if (len >= cap) return 0;
            memcpy(out, p, len);
            out[len] = '\0';
            return 1;
        }
        i--;
        p += len;
    }
}

#endif /* SURFACE_WIDGET_FEEDLIST_H_ */
