/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * flights.c - Flights widget
 *
 * Draws the airborne aircraft around one place on a scope with north up and
 * describes the tapped aircraft or the nearest one. Positions come from
 * adsb.lol, adsb.fi or a receiver on the local network.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*---------------------------------------------------------------------------*/
/* INCLUDES                                                                  */
/*---------------------------------------------------------------------------*/

#include "flights.h"

/*---------------------------------------------------------------------------*/
/* CONSTANTS                                                                 */
/*---------------------------------------------------------------------------*/

/*
 * Settings writes /data/ts/flights with "place": a name or
 * "latitude,longitude", then optionally ";" and a source. The widget adds
 * the resolved coordinates and the range.
 *
 * adsb.lol allows 500 requests a day from one address without a key, and
 * its interval of 180 schedule units makes 457. adsb.fi allows one request
 * a second. A receiver has no limit; its interval leaves time for the
 * requests of other widgets, which a request of this one replaces.
 */

#define FL_W             296
#define FL_RADIUS        104
#define FL_SEG_H         24
#define FL_LINE_H        18
#define FL_STORE_PATH    "/data/ts/flights"
#define FL_DEFAULT       "Singapore"
#define FL_SLOT          7u
#define FL_GAP           2u      /**< Least units between request starts */
#define FL_LIMITED_WAIT  900u    /**< Units to wait after status 429 */
#define FL_CHECK_US      1000000LL
#define FL_TAP_PX        16      /**< Farthest a tap may be from a mark */
#define FL_NAMES         14      /**< Most callsigns drawn on the scope */
#define FL_FIXED         7       /**< Texts that are part of the scope */

/** @brief Schedule units between refreshes, by fl_source_t. */
static const uint16_t fl_refresh[] = { 180u, 30u, 10u, 180u };
static const uint16_t fl_range_nm[FL_RANGES] = { 10u, 25u, 50u, 100u };
static const char *const fl_range_label[FL_RANGES] = {
    "10 nm", "25 nm", "50 nm", "100 nm"
};
static const char *const fl_half_label[FL_RANGES] = {
    "5", "12.5", "25", "50"
};

/*---------------------------------------------------------------------------*/
/* LAYOUT                                                                    */
/*---------------------------------------------------------------------------*/

typedef struct {
    wnet_frame_t frame;
    tiku_rect_t  scope;    /**< Square around the disc */
    tiku_rect_t  ranges;
    tiku_rect_t  detail;
    int          cx;
    int          cy;
} fl_layout_t;

#define FL_SCOPE_D  (2 * FL_RADIUS + 1)
#define FL_BODY_Y   (7 + WNET_BANNER_H + 1 + WNET_SUB_H)
#define FL_H        (FL_BODY_Y + 6 + FL_SCOPE_D + 6 + FL_SEG_H + 6 + \
                     3 * FL_LINE_H + 4 + 7)

/** @brief Place the scope, the range control and the description. */
static fl_layout_t fl_layout(int w)
{
    fl_layout_t l;

    l.frame = wnet_frame((tiku_rect_t){ 0, 0, w, FL_H });
    l.cx = l.frame.card.x + l.frame.card.w / 2;
    l.cy = l.frame.body.y + 6 + FL_RADIUS;
    l.scope = (tiku_rect_t){ l.cx - FL_RADIUS, l.cy - FL_RADIUS, FL_SCOPE_D,
                             FL_SCOPE_D };
    l.ranges = (tiku_rect_t){ l.frame.card.x + 10, l.cy + FL_RADIUS + 7,
                              l.frame.card.w - 20, FL_SEG_H };
    l.detail = (tiku_rect_t){ l.ranges.x, l.ranges.y + FL_SEG_H + 6,
                              l.ranges.w, 3 * FL_LINE_H };
    return l;
}

/*---------------------------------------------------------------------------*/
/* SETTINGS                                                                  */
/*---------------------------------------------------------------------------*/

/** @brief Read a saved number. Return zero if the key is absent. */
static int fl_kv_float(const char *key, float *out)
{
    char val[24];

    return wsdk_kv_read(FL_STORE_PATH, key, val, sizeof val) &&
           wnet_parse_float(val, out, NULL);
}

/** @brief Save the setting, the range and the place's coordinates. */
static void fl_save(fl_app_t *st)
{
    char buf[400], lat[16], lon[16];
    int n = snprintf(buf, sizeof buf, "place=%s\nrange=%u\n", st->setting,
                     (unsigned)fl_range_nm[st->range]);

    if (st->have_geo) {
        wnet_fmt_fixed(st->lat, 4, lat, sizeof lat);
        wnet_fmt_fixed(st->lon, 4, lon, sizeof lon);
        n += snprintf(buf + n, sizeof buf - (size_t)n,
                      "geo_for=%s\nname=%s\nlat=%s\nlon=%s\n", st->geo_for,
                      st->name, lat, lon);
    }
    if ((size_t)n < sizeof buf) {
        (void)wsdk_write_file(FL_STORE_PATH, buf, (size_t)n);
        st->core.cfg_stamp = wsdk_file_stamp(FL_STORE_PATH);
    }
}

/**
 * @brief Read the setting and the range, with the saved coordinates if they
 *        belong to the place. Return 1 if the setting changed.
 */
static int fl_load(fl_app_t *st)
{
    char setting[sizeof st->setting];
    float nm;

    if (!wsdk_kv_read(FL_STORE_PATH, "place", setting, sizeof setting) ||
        setting[0] == '\0') {
        snprintf(setting, sizeof setting, "%s", FL_DEFAULT);
    }
    st->range = 2u;
    if (fl_kv_float("range", &nm)) {
        for (unsigned i = 0u; i < FL_RANGES; i++) {
            if (nm == (float)fl_range_nm[i]) st->range = (uint8_t)i;
        }
    }
    st->core.cfg_stamp = wsdk_file_stamp(FL_STORE_PATH);
    if (strcmp(setting, st->setting) == 0) return 0;

    memcpy(st->setting, setting, sizeof st->setting);
    st->source = (uint8_t)fl_split_setting(st->setting, st->place,
                                           sizeof st->place, st->url,
                                           sizeof st->url);
    if (st->place[0] == '\0') {
        wsdk_copy(st->place, sizeof st->place, FL_DEFAULT);
    }
    st->have_geo = 0u;
    st->have_air = 0u;
    st->not_found = 0u;
    st->limited = 0u;
    st->loaded_nm = 0;
    st->chosen[0] = '\0';
    st->name[0] = '\0';
    if (wnet_place_coords(st->place, &st->lat, &st->lon)) {
        st->have_geo = 1u;
        memcpy(st->geo_for, st->place, sizeof st->geo_for);
        memcpy(st->name, st->place, sizeof st->name);
    } else if (wsdk_kv_read(FL_STORE_PATH, "geo_for", st->geo_for,
                            sizeof st->geo_for) &&
               strcmp(st->geo_for, st->place) == 0 &&
               fl_kv_float("lat", &st->lat) && fl_kv_float("lon", &st->lon)) {
        st->have_geo = 1u;
        (void)wsdk_kv_read(FL_STORE_PATH, "name", st->name, sizeof st->name);
    }
    return 1;
}

/*---------------------------------------------------------------------------*/
/* REQUESTS                                                                  */
/*---------------------------------------------------------------------------*/

/**
 * @brief Return the radius to request: the range shown and the distance
 *        that an aircraft at 480 knots covers before the next refresh.
 */
static int fl_need_nm(const fl_app_t *st)
{
    return (int)fl_range_nm[st->range] +
           (int)fl_refresh[st->source] * 2 / 15 + 2;
}

/** @brief Take body bytes of the place search or of the aircraft list. */
static int fl_sink(void *ctx, const uint8_t *data, size_t len)
{
    fl_app_t *st = ctx;
    size_t room = (FL_BODY_CAP - 1u) - st->body_len;

    if (!st->finding) return fl_reader_feed(&st->reader, data, len);
    if (len > room) len = room;
    memcpy(st->body + st->body_len, data, len);
    st->body_len += len;
    return 1;
}

/**
 * @brief Start the place search or, once the place is known, the aircraft
 *        list. The services receive the place rounded to 0.01 degree.
 *        Return zero if the request cannot start.
 */
static int fl_start(fl_app_t *st, int64_t now_us)
{
    char url[320], lat[16], lon[16];

    st->started = WNET_UNITS(now_us);
    st->finding = !st->have_geo;
    st->body_len = 0u;
    if (st->finding) {
        return wnet_place_url(url, sizeof url, st->place) &&
               wnet_fetch_start(&st->core.fetch, url);
    }
    st->asked_nm = fl_need_nm(st);
    wnet_fmt_fixed(st->lat, 2, lat, sizeof lat);
    wnet_fmt_fixed(st->lon, 2, lon, sizeof lon);
    if (st->source == FL_SRC_LOL) {
        snprintf(url, sizeof url, "https://api.adsb.lol/v2/point/%s/%s/%d",
                 lat, lon, st->asked_nm);
    } else if (st->source == FL_SRC_FI) {
        snprintf(url, sizeof url,
                 "https://opendata.adsb.fi/api/v3/lat/%s/lon/%s/dist/%d",
                 lat, lon, st->asked_nm);
    } else {
        snprintf(url, sizeof url, "%s", st->url);
    }
    fl_reader_init(&st->reader, &st->table[!st->live], st->lat, st->lon);
    return wnet_fetch_start(&st->core.fetch, url);
}

/** @brief Show the table just read and keep the choice if it is in it. */
static void fl_show(fl_app_t *st, int64_t now_us)
{
    st->live = !st->live;
    st->have_air = 1u;
    st->limited = 0u;
    st->loaded_nm = st->asked_nm;
    st->loaded_us = now_us;
    if (!fl_table_find(&st->table[st->live], st->chosen)) {
        st->chosen[0] = '\0';
    }
}

/**
 * @brief Take the finished reply. A place search is followed by the first
 *        aircraft list, and a list that is cut short leaves the table shown
 *        as it was.
 */
static void fl_done(fl_app_t *st, int ok, unsigned status, int64_t now_us)
{
    wnet_core_t *c = &st->core;
    uint32_t refresh = fl_refresh[st->source];

    if (st->finding) {
        st->body[st->body_len] = '\0';
        if (ok && wnet_place_result(st->body, st->place, &st->lat, &st->lon,
                                    st->name, sizeof st->name)) {
            st->have_geo = 1u;
            st->not_found = 0u;
            memcpy(st->geo_for, st->place, sizeof st->geo_for);
            fl_save(st);
            wnet_sched_now(&c->sched, now_us);
        } else {
            st->not_found = (uint8_t)ok;
            wnet_sched_failed(&c->sched, now_us, 900u);
        }
    } else if (ok && fl_reader_whole(&st->reader)) {
        fl_show(st, now_us);
        wnet_sched_ok(&c->sched, now_us, refresh);
        if (fl_need_nm(st) > st->loaded_nm) wnet_sched_now(&c->sched, now_us);
    } else {
        wnet_sched_failed(&c->sched, now_us, refresh);
        if (status == 429u) {
            st->limited = 1u;
            c->sched.due = WNET_UNITS(now_us) + FL_LIMITED_WAIT;
        }
    }
    wsdk_redraw(&c->win);
}

/*---------------------------------------------------------------------------*/
/* MARKS                                                                     */
/*---------------------------------------------------------------------------*/

/** @brief Return the whole number nearest to @p v. */
static int fl_round(float v)
{
    return (int)(v < 0.0f ? v - 0.5f : v + 0.5f);
}

typedef struct {
    const fl_air_t *air;
    float           away;   /**< Nautical miles from the centre */
    int             x;
    int             y;
} fl_mark_t;

/**
 * @brief Return the seconds since the table shown was loaded, counted in
 *        steps of 1024 microseconds.
 */
static float fl_since(const fl_app_t *st)
{
    return (float)(uint32_t)((st->now_us - st->loaded_us) >> 10) * 0.001024f;
}

/** @brief Return whether the table is older than positions are advanced. */
static int fl_stale(const fl_app_t *st)
{
    return fl_since(st) > FL_COAST_S;
}

/** @brief Place one aircraft on the scope of layout @p l. */
static fl_mark_t fl_mark(const fl_app_t *st, const fl_layout_t *l,
                         const fl_air_t *a)
{
    float scale = (float)FL_RADIUS / (float)fl_range_nm[st->range];
    float east, north;
    fl_mark_t m;

    fl_where(a, fl_since(st), &east, &north);
    m.air = a;
    m.away = fl_length(east, north);
    m.x = l->cx + fl_round(east * scale);
    m.y = l->cy - fl_round(north * scale);
    return m;
}

/**
 * @brief Collect the aircraft within the range, nearest first. Return their
 *        count, at most FL_ROWS.
 */
static unsigned fl_marks(const fl_app_t *st, const fl_layout_t *l,
                         fl_mark_t *out)
{
    const fl_table_t *t = &st->table[st->live];
    unsigned n = 0u;

    if (!st->have_air) return 0u;
    for (unsigned i = 0u; i < t->count; i++) {
        fl_mark_t m = fl_mark(st, l, &t->row[i]);
        unsigned at = n;

        if (m.away > (float)fl_range_nm[st->range]) continue;
        while (at > 0u && out[at - 1u].away > m.away) {
            out[at] = out[at - 1u];
            at--;
        }
        out[at] = m;
        n++;
    }
    return n;
}

/** @brief Return the digest of all that movement changes in the drawing. */
static uint32_t fl_digest(const fl_app_t *st)
{
    fl_layout_t l = fl_layout(st->core.win.w);
    const fl_table_t *t = &st->table[st->live];
    uint32_t h = 2166136261u;

    if (!st->have_air) return 0u;
    for (unsigned i = 0u; i < t->count; i++) {
        fl_mark_t m = fl_mark(st, &l, &t->row[i]);
        if (m.away > (float)fl_range_nm[st->range]) continue;
        h = (h ^ (uint32_t)(m.x * 1024 + m.y)) * 16777619u;
        h = (h ^ (uint32_t)(m.away * 10.0f)) * 16777619u;
    }
    return h ^ (uint32_t)fl_stale(st);
}

/*---------------------------------------------------------------------------*/
/* DRAWING                                                                   */
/*---------------------------------------------------------------------------*/

/** @brief Return whether the squawk is one of the three emergency codes. */
static int fl_emergency(const fl_air_t *a)
{
    return strcmp(a->squawk, "7500") == 0 || strcmp(a->squawk, "7600") == 0 ||
           strcmp(a->squawk, "7700") == 0;
}

/** @brief Lowest altitude of each colour above the first, in feet. */
static const float fl_band_ft[] = { 5000.0f, 15000.0f, 30000.0f };
static const char *const fl_band_label[] = {
    "<5k ft", "<15k", "<30k", "30k+"
};
static const tiku_rgb_t fl_band_rgb[] = {
    TIKU_RGB(0xea, 0x58, 0x0c), TIKU_RGB(0x16, 0xa3, 0x4a),
    TIKU_RGB(0x25, 0x63, 0xeb), TIKU_RGB(0x93, 0x33, 0xea)
};

/**
 * @brief Return the colour of an altitude band. A theme without colour has
 *        four greys, of which the lowest band has the strongest.
 */
static tiku_rgb_t fl_band_colour(unsigned band)
{
    static const uint8_t fade[] = { 0u, 80u, 135u, 185u };

    if (tiku_theme_achromatic()) {
        return tiku_rgb_mix(TIKU_C_TEXT, TIKU_C_DOC, fade[band]);
    }
    return wnet_accent_ink(wsdk_color(fl_band_rgb[band]));
}

/** @brief Return the colour of an aircraft's mark, grey in a stale table. */
static tiku_rgb_t fl_colour(const fl_app_t *st, const fl_air_t *a)
{
    unsigned band = 0u;

    if (fl_stale(st)) return tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    if (fl_emergency(a)) return wsdk_color(TIKU_RGB(0xdc, 0x26, 0x26));
    if (!(a->has & FL_HAS_ALT)) return tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    while (band < 3u && a->alt_ft >= fl_band_ft[band]) band++;
    return fl_band_colour(band);
}

/** @brief Return the callsign, the registration or the address. */
static const char *fl_name(const fl_air_t *a)
{
    return a->flight[0] ? a->flight : a->reg[0] ? a->reg : a->hex;
}

/** @brief Draw an aircraft pointing along its track, or a dot without one. */
static void fl_draw_mark(tiku_surface_t *s, const fl_mark_t *m, tiku_rgb_t c)
{
    float turn = m->air->track * (WSDK_PI / 180.0f);
    float fx = sinf(turn), fy = -cosf(turn);
    int x = m->x, y = m->y;

    if (!(m->air->has & FL_HAS_TRACK)) {
        tiku_fill_circle(s, x, y, 3, c);
        return;
    }
    tiku_line(s, x + fl_round(5.0f * fx), y + fl_round(5.0f * fy),
              x - fl_round(5.0f * fx), y - fl_round(5.0f * fy), 2, c);
    for (int side = -1; side <= 1; side += 2) {
        float wx = -fy * (float)side, wy = fx * (float)side;
        tiku_line(s, x + fl_round(fx), y + fl_round(fy),
                  x + fl_round(5.0f * wx - 2.0f * fx),
                  y + fl_round(5.0f * wy - 2.0f * fy), 2, c);
        tiku_line(s, x - fl_round(4.0f * fx), y - fl_round(4.0f * fy),
                  x + fl_round(2.0f * wx - 6.0f * fx),
                  y + fl_round(2.0f * wy - 6.0f * fy), 1, c);
    }
}

/** @brief Return whether two rectangles share a pixel. */
static int fl_overlap(tiku_rect_t a, tiku_rect_t b)
{
    return a.x < b.x + b.w && b.x < a.x + a.w &&
           a.y < b.y + b.h && b.y < a.y + a.h;
}

/** @brief Draw a text of the scope and return the rectangle it covers. */
static tiku_rect_t fl_fixed(tiku_surface_t *s, int x, int y, const char *text)
{
    const tiku_font_t *sf = wsdk_small_font();

    wsdk_text(s, sf, x, y, text, tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
    return (tiku_rect_t){ x, y, tiku_text_width(sf, text), sf->height };
}

/**
 * @brief Draw the disc with its rings, and the altitude colours beside it.
 *        @p used receives the FL_FIXED rectangles that the texts cover.
 */
static void fl_draw_scope(tiku_surface_t *s, const fl_app_t *st,
                          const fl_layout_t *l, tiku_rgb_t accent,
                          tiku_rect_t *used)
{
    static const char *const source[] = {
        "adsb.lol", "adsb.fi", "Receiver", ""
    };
    const tiku_font_t *sf = wsdk_small_font();
    tiku_rgb_t disc = tiku_rgb_mix(TIKU_C_DOC, accent, 18u);
    tiku_rgb_t ring = tiku_rgb_mix(TIKU_C_DOC, accent, 96u);
    tiku_rgb_t cross = tiku_rgb_mix(TIKU_C_DOC, accent, 48u);
    int left = l->frame.card.x + 8;
    int right = l->frame.card.x + l->frame.card.w - 8;

    tiku_fill_circle(s, l->cx, l->cy, FL_RADIUS, disc);
    tiku_hline(s, l->cx - FL_RADIUS, l->cy, FL_SCOPE_D, cross);
    tiku_line(s, l->cx, l->cy - FL_RADIUS, l->cx, l->cy + FL_RADIUS, 1, cross);
    tiku_ring_arc(s, l->cx, l->cy, FL_RADIUS, FL_RADIUS - 1, 1000, ring);
    tiku_ring_arc(s, l->cx, l->cy, FL_RADIUS / 2, FL_RADIUS / 2 - 1, 1000,
                  ring);
    tiku_fill_circle(s, l->cx, l->cy, 2, accent);
    used[0] = fl_fixed(s, l->cx - tiku_text_width(sf, "N") / 2,
                       l->scope.y + 2, "N");
    used[1] = fl_fixed(s, l->cx + 3, l->cy + FL_RADIUS / 2 + 1,
                       fl_half_label[st->range]);
    used[2] = fl_fixed(s, left, l->scope.y, source[st->source]);
    for (int i = 0; i < 4; i++) {
        int w = tiku_text_width(sf, fl_band_label[i]);
        int x = i < 2 ? left : right - w - 11;
        int y = l->scope.y + l->scope.h - (i % 2 == 0 ? 2 : 1) * sf->height;

        tiku_fill_circle(s, x + 3, y + sf->height / 2, 3,
                         fl_band_colour((unsigned)i));
        used[3 + i] = fl_fixed(s, x + 11, y, fl_band_label[i]);
        used[3 + i].x -= 11;
        used[3 + i].w += 11;
    }
}

/**
 * @brief Name the chosen aircraft and then the nearest ones, leaving out a
 *        name that would cover a text of the scope or another name. The
 *        chosen aircraft's name may cover marks. @p used holds the FL_FIXED
 *        rectangles of the scope and has room for FL_NAMES more.
 */
static void fl_draw_names(tiku_surface_t *s, const fl_app_t *st,
                          const fl_layout_t *l, const fl_mark_t *marks,
                          unsigned count, tiku_rect_t *used)
{
    const tiku_font_t *sf = wsdk_small_font();
    unsigned full = FL_FIXED;

    for (int pass = 0; pass < 2; pass++) {
        for (unsigned i = 0u; i < count && full < FL_FIXED + FL_NAMES; i++) {
            const char *name = fl_name(marks[i].air);
            int chosen = strcmp(marks[i].air->hex, st->chosen) == 0;
            int w = tiku_text_width(sf, name);

            if (chosen != (pass == 0)) continue;
            for (int side = 0; side < 2; side++) {
                tiku_rect_t r = { side == 0 ? marks[i].x + 9
                                            : marks[i].x - 9 - w,
                                  marks[i].y - sf->height / 2, w, sf->height };
                int clear = r.x >= l->frame.card.x + 2 &&
                            r.x + w <= l->frame.card.x + l->frame.card.w - 2 &&
                            r.y >= l->scope.y && r.y + r.h <= l->scope.y +
                                                              l->scope.h;

                for (unsigned k = 0u; k < full && clear; k++) {
                    clear = !fl_overlap(r, used[k]);
                }
                for (unsigned k = 0u; k < count && clear && !chosen; k++) {
                    clear = k == i ||
                            !fl_overlap(r, (tiku_rect_t){ marks[k].x - 4,
                                                          marks[k].y - 4,
                                                          9, 9 });
                }
                if (!clear) continue;
                used[full++] = r;
                wsdk_text(s, sf, r.x, r.y, name,
                          chosen ? TIKU_C_TEXT
                                 : tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
                break;
            }
        }
    }
}

/** @brief Write one line of the description: a left and a right part. */
static void fl_line(tiku_surface_t *s, const fl_layout_t *l, int row,
                    const tiku_font_t *f, const char *left, tiku_rgb_t ink,
                    const char *right, tiku_rgb_t right_ink)
{
    const tiku_font_t *sf = wsdk_small_font();
    tiku_rect_t r = { l->detail.x, l->detail.y + row * FL_LINE_H, l->detail.w,
                      FL_LINE_H };
    char fitted[72];

    wsdk_text_right(s, sf, r, right, right_ink);
    wsdk_fit_text(f, left, r.w - tiku_text_width(sf, right) - 8, fitted,
                  sizeof fitted);
    wsdk_text(s, f, r.x, r.y + (r.h - f->height) / 2, fitted, ink);
}

/** @brief Describe an aircraft in three lines. */
static void fl_draw_detail(tiku_surface_t *s, const fl_app_t *st,
                           const fl_layout_t *l, const fl_mark_t *m)
{
    const fl_air_t *a = m->air;
    const tiku_font_t *sf = wsdk_small_font();
    tiku_rgb_t quiet = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    char left[64], right[40], num[16];
    float east, north;

    fl_where(a, fl_since(st), &east, &north);
    wnet_fmt_fixed(m->away, 1, num, sizeof num);
    snprintf(right, sizeof right, "%s nm %s", num, fl_compass(east, north));
    fl_line(s, l, 0, tiku_font_bold(), fl_name(a),
            tiku_theme_achromatic() ? TIKU_C_TEXT : fl_colour(st, a), right,
            TIKU_C_TEXT);

    snprintf(left, sizeof left, "%s%s%s",
             a->type[0] ? a->type : "Type unknown",
             a->reg[0] ? "  " : "", a->reg);
    if (a->squawk[0]) snprintf(right, sizeof right, "Squawk %s", a->squawk);
    else right[0] = '\0';
    fl_line(s, l, 1, sf, left, quiet, right,
            fl_emergency(a) ? wsdk_color(TIKU_RGB(0xdc, 0x26, 0x26)) : quiet);

    if (a->has & FL_HAS_ALT) {
        int ft = fl_round(a->alt_ft);
        const char *trend = !(a->has & FL_HAS_CLIMB) ? ""
                          : a->climb >= 250.0f ? ", climbing"
                          : a->climb <= -250.0f ? ", descending" : ", level";
        if (ft >= 1000) {
            snprintf(left, sizeof left, "%d,%03d ft%s", ft / 1000, ft % 1000,
                     trend);
        } else {
            snprintf(left, sizeof left, "%d ft%s", ft, trend);
        }
    } else {
        snprintf(left, sizeof left, "Altitude unknown");
    }
    if (a->has & FL_HAS_SPEED) {
        snprintf(right, sizeof right, "%d kt", fl_round(a->speed_kt));
    } else {
        right[0] = '\0';
    }
    fl_line(s, l, 2, sf, left, TIKU_C_TEXT, right, TIKU_C_TEXT);
}

/** @brief Draw the scope, the range control and the description. */
static void fl_paint(void *ctx, uint32_t id, tiku_surface_t *s)
{
    fl_app_t *st = ctx;
    fl_layout_t l = fl_layout(s->w);
    fl_mark_t marks[FL_ROWS];
    unsigned count = fl_marks(st, &l, marks);
    const fl_table_t *t = &st->table[st->live];
    const fl_air_t *chosen = fl_table_find(t, st->chosen);
    const fl_air_t *described = chosen ? chosen : count ? marks[0].air : NULL;
    tiku_rect_t used[FL_FIXED + FL_NAMES];
    tiku_rgb_t accent = wsdk_color(TIKU_RGB(0x0e, 0x74, 0x90));
    const char *caption = st->source == FL_SRC_BAD ? "Unknown source"
                        : st->not_found ? "Place not found"
                        : st->limited ? "Request limit reached"
                        : st->name[0] ? st->name : st->place;
    char badge[12];

    (void)id;
    snprintf(badge, sizeof badge, "%u%s", count,
             fl_table_short(t, count) ? "+" : "");
    wnet_paint_frame(s, &l.frame, (tiku_rect_t){ 0, 0, s->w, s->h }, "Flights",
                     st->have_air ? badge : NULL, accent, caption,
                     st->core.status, st->core.sync_pressed);
    fl_draw_scope(s, st, &l, accent, used);
    fl_draw_names(s, st, &l, marks, count, used);
    for (unsigned i = count; i-- > 0u;) {
        fl_draw_mark(s, &marks[i], fl_colour(st, marks[i].air));
        if (marks[i].air == described) {
            tiku_ring_arc(s, marks[i].x, marks[i].y, 9, 8, 1000,
                          chosen ? TIKU_C_TEXT
                                 : tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
        }
    }
    tiku_ui_segmented(s, l.ranges, fl_range_label, FL_RANGES, st->range,
                      st->pressed, 0u);

    if (described) {
        fl_mark_t m = fl_mark(st, &l, described);
        fl_draw_detail(s, st, &l, &m);
    } else {
        char text[48];

        if (st->have_air) {
            snprintf(text, sizeof text, "No aircraft within %s",
                     fl_range_label[st->range]);
        } else {
            snprintf(text, sizeof text, "No aircraft loaded");
        }
        tiku_text_centered(s, wsdk_small_font(), l.detail, text,
                           tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
    }
}

/*---------------------------------------------------------------------------*/
/* EVENTS AND LIFECYCLE                                                      */
/*---------------------------------------------------------------------------*/

/**
 * @brief Show another range, and request the aircraft it adds unless the
 *        service has refused.
 */
static void fl_set_range(fl_app_t *st, unsigned range)
{
    if (range == st->range) return;
    st->range = (uint8_t)range;
    fl_save(st);
    if (st->have_air && fl_need_nm(st) > st->loaded_nm && !st->limited &&
        st->source != FL_SRC_URL) {
        wnet_sched_now(&st->core.sched, st->core.last_poll_us);
    }
}

/** @brief Choose the aircraft nearest to a tap, or none if all are far. */
static void fl_choose(fl_app_t *st, const fl_layout_t *l, int x, int y)
{
    fl_mark_t marks[FL_ROWS];
    unsigned count = fl_marks(st, l, marks);
    long best = (long)FL_TAP_PX * FL_TAP_PX + 1;

    st->chosen[0] = '\0';
    for (unsigned i = 0u; i < count; i++) {
        long dx = marks[i].x - x, dy = marks[i].y - y;
        if (dx * dx + dy * dy < best) {
            best = dx * dx + dy * dy;
            memcpy(st->chosen, marks[i].air->hex, sizeof st->chosen);
        }
    }
}

/** @brief Act on a press released where it began. */
static int fl_event(void *state, const tiku_event_t *ev)
{
    fl_app_t *st = state;
    fl_layout_t l = fl_layout(st->core.win.w);

    if (wsdk_common_event(&st->core.win, ev)) return 1;
    if (wnet_sync_event(&l.frame, ev, &st->core.sync_pressed, &st->core.win)) {
        wnet_sched_now(&st->core.sched, st->core.last_poll_us);
    }
    if (ev->type == TIKU_EVENT_POINTER_DOWN && ev->button == 1u) {
        st->pressed = (int8_t)tiku_ui_segmented_hit(l.ranges, FL_RANGES, ev->x,
                                                    ev->y);
        st->scope_pressed = (uint8_t)wsdk_pt_in(l.scope, ev->x, ev->y);
        if (st->pressed >= 0) wsdk_redraw(&st->core.win);
    } else if (ev->type == TIKU_EVENT_POINTER_UP) {
        if (st->pressed >= 0) {
            if (tiku_ui_segmented_hit(l.ranges, FL_RANGES, ev->x, ev->y) ==
                st->pressed) {
                fl_set_range(st, (unsigned)st->pressed);
            }
            st->pressed = -1;
            wsdk_redraw(&st->core.win);
        }
        if (st->scope_pressed && wsdk_pt_in(l.scope, ev->x, ev->y)) {
            fl_choose(st, &l, ev->x, ev->y);
            wsdk_redraw(&st->core.win);
        }
        st->scope_pressed = 0u;
    } else if (ev->type == TIKU_EVENT_DEACTIVATED) {
        if (st->pressed >= 0) {
            st->pressed = -1;
            wsdk_redraw(&st->core.win);
        }
        st->scope_pressed = 0u;
    }
    return 0;
}

/** @brief Redraw if a mark has moved by a pixel since it was drawn. */
static void fl_follow(fl_app_t *st, int64_t now_us)
{
    uint32_t digest;

    if (now_us - st->checked_us < FL_CHECK_US && now_us >= st->checked_us) {
        return;
    }
    st->checked_us = now_us;
    digest = fl_digest(st);
    if (digest != st->drawn) {
        st->drawn = digest;
        wsdk_redraw(&st->core.win);
    }
}

/** @brief Follow the settings file, the open request and the schedule. */
static void fl_tick(void *state, int64_t now_us)
{
    fl_app_t *st = state;
    wnet_core_t *c = &st->core;

    if (!wnet_core_poll(c, now_us, FL_SLOT)) return;
    st->now_us = now_us;
    if (wsdk_file_stamp(FL_STORE_PATH) != c->cfg_stamp && fl_load(st)) {
        wnet_fetch_cancel(&c->fetch);
        wnet_sched_now(&c->sched, now_us);
        wsdk_redraw(&c->win);
    }
    if (c->fetch.id != 0u) {
        uint32_t id = c->fetch.id;
        wnet_result_t res = wnet_fetch_pump(&c->fetch, fl_sink, st);

        if (res == WNET_OK || res == WNET_FAILED) {
            tiku_app_http_status_t hs;
            tiku_app_http_poll(id, &hs);
            fl_done(st, res == WNET_OK, hs.status_code, now_us);
        } else if (res == WNET_LOST) {
            wnet_sched_lost(&c->sched, now_us);
        }
    } else if (st->source != FL_SRC_BAD && wnet_sched_due(&c->sched, now_us) &&
               WNET_UNITS(now_us) - st->started >= FL_GAP) {
        if (!fl_start(st, now_us)) {
            wnet_sched_failed(&c->sched, now_us, fl_refresh[st->source]);
        }
    }
    fl_follow(st, now_us);
    wnet_core_caption(c, now_us);
}

/** @brief End the open request and free the window state. */
static void fl_stop(void *state)
{
    fl_app_t *st = state;

    if (!st) return;
    wnet_core_stop(&st->core);
    free(st);
}

/** @brief Read the settings and open the window. */
static int fl_open(void **state, const tiku_app_services_t *services)
{
    fl_app_t *st = calloc(1u, sizeof *st);

    if (!st) return -1;
    st->pressed = -1;
    (void)fl_load(st);
    snprintf(st->core.status, sizeof st->core.status, "Saved");
    if (wsdk_open(&st->core.win, services, "Flights", FL_W, FL_H, 0, fl_paint,
                  st) != 0) {
        fl_stop(st);
        return -1;
    }
    *state = st;
    return 0;
}

/*---------------------------------------------------------------------------*/
/* APPLICATION DESCRIPTOR                                                    */
/*---------------------------------------------------------------------------*/

static const tiku_app_descriptor_t fl_desc = {
    .id    = "org.tikuos.widget.flights",
    .name  = "Flights",
    .start = fl_open,
    .stop  = fl_stop,
    .event = fl_event,
    .tick  = fl_tick
};

WSDK_EXPORT_APP(widget_flights_app, fl_desc);
