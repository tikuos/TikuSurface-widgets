/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * airq.c - Air quality, UV index and rain widget
 *
 * Shows the US air quality index with four pollutant readings, the UV
 * index and the rain expected over the next two hours for one place, from
 * the Open-Meteo services.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*---------------------------------------------------------------------------*/
/* INCLUDES                                                                  */
/*---------------------------------------------------------------------------*/

#include "widget_net.h"

/*---------------------------------------------------------------------------*/
/* CONSTANTS                                                                 */
/*---------------------------------------------------------------------------*/

/*
 * Settings writes the place to /data/ts/airq as "place": a name, which the
 * geocoding service resolves once, or "latitude,longitude" in degrees. A
 * refresh reads the air quality reply and then the rain forecast.
 */

#define AIRQ_W           296
#define AIRQ_HERO_H      166
#define AIRQ_CARD_H      84
#define AIRQ_H           (7 + AIRQ_HERO_H + 7 + AIRQ_CARD_H + 7)
#define AIRQ_STORE_PATH  "/data/ts/airq"
#define AIRQ_DEFAULT     "Singapore"
#define AIRQ_BODY_CAP    2048u
#define AIRQ_RAIN_SLOTS  8
#define AIRQ_REFRESH     900u
#define AIRQ_SLOT        1u

/*---------------------------------------------------------------------------*/
/* PRIVATE TYPES                                                             */
/*---------------------------------------------------------------------------*/

typedef enum {
    AIRQ_STEP_GEO = 0,
    AIRQ_STEP_AIR,
    AIRQ_STEP_RAIN
} airq_step_t;

typedef struct {
    wnet_core_t core;
    char        place[48];     /**< Place as saved by Settings */
    char        geo_for[48];   /**< Place the coordinates were resolved for */
    char        name[48];      /**< Name shown for the coordinates */
    float       lat;
    float       lon;
    uint8_t     have_geo;
    uint8_t     have_air;
    uint8_t     have_rain;
    uint8_t     not_found;     /**< The geocoding service has no such place */
    uint8_t     step;          /**< airq_step_t of the refresh in progress */
    float       aqi;
    float       pm25;
    float       pm10;
    float       o3;
    float       no2;
    float       uv;
    float       rain[AIRQ_RAIN_SLOTS];   /**< Millimetres per 15 minutes */
    char        body[AIRQ_BODY_CAP];
    size_t      body_len;
} airq_app_t;

typedef struct {
    const char *label;
    tiku_rgb_t  colour;
} airq_band_t;

/*---------------------------------------------------------------------------*/
/* BANDS                                                                     */
/*---------------------------------------------------------------------------*/

/** @brief Name and colour of the US air quality index category. */
static airq_band_t airq_aqi_band(float aqi)
{
    if (aqi <= 50.0f) return (airq_band_t){ "Good", TIKU_RGB(0x16, 0xa3, 0x4a) };
    if (aqi <= 100.0f) return (airq_band_t){ "Moderate", TIKU_RGB(0xca, 0x8a, 0x04) };
    if (aqi <= 150.0f) return (airq_band_t){ "Sensitive", TIKU_RGB(0xea, 0x58, 0x0c) };
    if (aqi <= 200.0f) return (airq_band_t){ "Unhealthy", TIKU_RGB(0xdc, 0x26, 0x26) };
    if (aqi <= 300.0f) return (airq_band_t){ "Very unhealthy", TIKU_RGB(0x93, 0x33, 0xea) };
    return (airq_band_t){ "Hazardous", TIKU_RGB(0x7f, 0x1d, 0x1d) };
}

/** @brief Name and colour of the UV index exposure category. */
static airq_band_t airq_uv_band(float uv)
{
    int v = (int)(uv + 0.5f);

    if (v <= 2) return (airq_band_t){ "Low", TIKU_RGB(0x16, 0xa3, 0x4a) };
    if (v <= 5) return (airq_band_t){ "Moderate", TIKU_RGB(0xca, 0x8a, 0x04) };
    if (v <= 7) return (airq_band_t){ "High", TIKU_RGB(0xea, 0x58, 0x0c) };
    if (v <= 10) return (airq_band_t){ "Very high", TIKU_RGB(0xdc, 0x26, 0x26) };
    return (airq_band_t){ "Extreme", TIKU_RGB(0x93, 0x33, 0xea) };
}

/*---------------------------------------------------------------------------*/
/* SETTINGS AND SAVED READINGS                                               */
/*---------------------------------------------------------------------------*/

/** @brief Read a saved number. Return zero if the key is absent. */
static int airq_kv_float(const char *key, float *out)
{
    char val[24];

    return wsdk_kv_read(AIRQ_STORE_PATH, key, val, sizeof val) &&
           wnet_parse_float(val, out, NULL);
}

/** @brief Save the place, its coordinates and the air readings. */
static void airq_save(airq_app_t *st)
{
    char buf[448], lat[16], lon[16], num[6][16];
    int n;

    wnet_fmt_fixed(st->lat, 4, lat, sizeof lat);
    wnet_fmt_fixed(st->lon, 4, lon, sizeof lon);
    wnet_fmt_fixed(st->aqi, 0, num[0], sizeof num[0]);
    wnet_fmt_fixed(st->pm25, 1, num[1], sizeof num[1]);
    wnet_fmt_fixed(st->pm10, 1, num[2], sizeof num[2]);
    wnet_fmt_fixed(st->o3, 1, num[3], sizeof num[3]);
    wnet_fmt_fixed(st->no2, 1, num[4], sizeof num[4]);
    wnet_fmt_fixed(st->uv, 1, num[5], sizeof num[5]);
    n = snprintf(buf, sizeof buf, "place=%s\n", st->place);
    if (st->have_geo && n > 0 && (size_t)n < sizeof buf) {
        n += snprintf(buf + n, sizeof buf - (size_t)n,
                      "geo_for=%s\nname=%s\nlat=%s\nlon=%s\n",
                      st->geo_for, st->name, lat, lon);
    }
    if (st->have_air && n > 0 && (size_t)n < sizeof buf) {
        n += snprintf(buf + n, sizeof buf - (size_t)n,
                      "aqi=%s\npm25=%s\npm10=%s\no3=%s\nno2=%s\nuv=%s\n",
                      num[0], num[1], num[2], num[3], num[4], num[5]);
    }
    if (n > 0 && (size_t)n < sizeof buf) {
        (void)wsdk_write_file(AIRQ_STORE_PATH, buf, (size_t)n);
        st->core.cfg_stamp = wsdk_file_stamp(AIRQ_STORE_PATH);
    }
}

/**
 * @brief Take coordinates written as "latitude,longitude". Return zero if
 *        the place is not written that way.
 */
static int airq_place_coords(const char *place, float *lat, float *lon)
{
    const char *p = place;

    if (!wnet_parse_float(p, lat, &p)) return 0;
    while (*p == ' ') p++;
    if (*p++ != ',') return 0;
    while (*p == ' ') p++;
    if (!wnet_parse_float(p, lon, &p)) return 0;
    while (*p == ' ') p++;
    return *p == '\0' && *lat >= -90.0f && *lat <= 90.0f &&
           *lon >= -180.0f && *lon <= 180.0f;
}

/**
 * @brief Read the place, with the saved coordinates and readings if they
 *        belong to it. Return 1 if the place changed.
 */
static int airq_load(airq_app_t *st)
{
    char place[48];

    if (!wsdk_kv_read(AIRQ_STORE_PATH, "place", place, sizeof place) ||
        place[0] == '\0') {
        snprintf(place, sizeof place, "%s", AIRQ_DEFAULT);
    }
    st->core.cfg_stamp = wsdk_file_stamp(AIRQ_STORE_PATH);
    if (strcmp(place, st->place) == 0) return 0;

    memcpy(st->place, place, sizeof st->place);
    st->have_geo = 0u;
    st->have_air = 0u;
    st->have_rain = 0u;
    st->not_found = 0u;
    st->name[0] = '\0';
    if (airq_place_coords(st->place, &st->lat, &st->lon)) {
        st->have_geo = 1u;
        snprintf(st->geo_for, sizeof st->geo_for, "%s", st->place);
        wsdk_copy(st->name, sizeof st->name, st->place);
    } else if (wsdk_kv_read(AIRQ_STORE_PATH, "geo_for", st->geo_for,
                            sizeof st->geo_for) &&
               strcmp(st->geo_for, st->place) == 0 &&
               airq_kv_float("lat", &st->lat) &&
               airq_kv_float("lon", &st->lon)) {
        st->have_geo = 1u;
        (void)wsdk_kv_read(AIRQ_STORE_PATH, "name", st->name, sizeof st->name);
    }
    if (st->have_geo && airq_kv_float("aqi", &st->aqi)) {
        st->have_air = 1u;
        (void)airq_kv_float("pm25", &st->pm25);
        (void)airq_kv_float("pm10", &st->pm10);
        (void)airq_kv_float("o3", &st->o3);
        (void)airq_kv_float("no2", &st->no2);
        (void)airq_kv_float("uv", &st->uv);
    }
    return 1;
}

/*---------------------------------------------------------------------------*/
/* REQUESTS                                                                  */
/*---------------------------------------------------------------------------*/

/** @brief Collect a reply, each of which is under 1 KB. */
static int airq_sink(void *ctx, const uint8_t *data, size_t len)
{
    airq_app_t *st = ctx;
    size_t room = (AIRQ_BODY_CAP - 1u) - st->body_len;

    if (len > room) len = room;
    memcpy(st->body + st->body_len, data, len);
    st->body_len += len;
    return 1;
}

/** @brief Start the request of @p step. Return zero if it cannot start. */
static int airq_start_step(airq_app_t *st, airq_step_t step)
{
    char url[320], lat[16], lon[16];

    st->step = (uint8_t)step;
    st->body_len = 0u;
    wnet_fmt_fixed(st->lat, 4, lat, sizeof lat);
    wnet_fmt_fixed(st->lon, 4, lon, sizeof lon);
    if (step == AIRQ_STEP_GEO) {
        snprintf(url, sizeof url,
                 "https://geocoding-api.open-meteo.com/v1/search"
                 "?count=1&language=en&format=json&name=");
        if (!wnet_url_escape(url, sizeof url, st->place)) return 0;
    } else if (step == AIRQ_STEP_AIR) {
        snprintf(url, sizeof url,
                 "https://air-quality-api.open-meteo.com/v1/air-quality"
                 "?latitude=%s&longitude=%s&current=us_aqi,pm2_5,pm10,ozone,"
                 "nitrogen_dioxide,uv_index", lat, lon);
    } else {
        snprintf(url, sizeof url,
                 "https://api.open-meteo.com/v1/forecast"
                 "?latitude=%s&longitude=%s&minutely_15=precipitation"
                 "&forecast_minutely_15=%d", lat, lon, AIRQ_RAIN_SLOTS);
    }
    return wnet_fetch_start(&st->core.fetch, url);
}

/** @brief Take the first geocoding result. Return zero if there is none. */
static int airq_apply_geo(airq_app_t *st)
{
    const char *res = wnet_json_find(st->body, "results");
    char name[32], cc[8];

    if (!res || !wnet_json_float(res, "latitude", &st->lat) ||
        !wnet_json_float(res, "longitude", &st->lon)) {
        return 0;
    }
    if (!wnet_json_str(res, "name", name, sizeof name)) {
        wsdk_copy(name, sizeof name, st->place);
    }
    if (wnet_json_str(res, "country_code", cc, sizeof cc) && cc[0] != '\0') {
        snprintf(st->name, sizeof st->name, "%s, %s", name, cc);
    } else {
        snprintf(st->name, sizeof st->name, "%s", name);
    }
    snprintf(st->geo_for, sizeof st->geo_for, "%s", st->place);
    st->have_geo = 1u;
    return 1;
}

/** @brief Take the current air readings. Return zero without an index. */
static int airq_apply_air(airq_app_t *st)
{
    const char *cur = wnet_json_find(st->body, "current");

    if (!cur || !wnet_json_float(cur, "us_aqi", &st->aqi)) return 0;
    if (!wnet_json_float(cur, "pm2_5", &st->pm25)) st->pm25 = 0.0f;
    if (!wnet_json_float(cur, "pm10", &st->pm10)) st->pm10 = 0.0f;
    if (!wnet_json_float(cur, "ozone", &st->o3)) st->o3 = 0.0f;
    if (!wnet_json_float(cur, "nitrogen_dioxide", &st->no2)) st->no2 = 0.0f;
    if (!wnet_json_float(cur, "uv_index", &st->uv)) st->uv = 0.0f;
    st->have_air = 1u;
    return 1;
}

/** @brief Take the rain amounts of the next eight quarter hours. */
static int airq_apply_rain(airq_app_t *st)
{
    const char *p = wnet_json_find(wnet_json_find(st->body, "minutely_15"),
                                   "precipitation");

    if (!p || *p != '[') return 0;
    p++;
    for (int i = 0; i < AIRQ_RAIN_SLOTS; i++) {
        st->rain[i] = 0.0f;
        while (*p == ' ') p++;
        if (!wnet_parse_float(p, &st->rain[i], &p)) {
            while (*p != '\0' && *p != ',' && *p != ']') p++;
        }
        if (*p == ',') p++;
    }
    st->have_rain = 1u;
    return 1;
}

/**
 * @brief Take the reply of the current step and start the next. A refresh
 *        counts as complete once the air readings are in; the rain forecast
 *        keeps its last values if its request fails.
 */
static void airq_step_done(airq_app_t *st, int ok, int64_t now_us)
{
    wnet_core_t *c = &st->core;

    st->body[st->body_len] = '\0';
    if (st->step == AIRQ_STEP_GEO) {
        if (ok && airq_apply_geo(st)) {
            st->not_found = 0u;
            if (airq_start_step(st, AIRQ_STEP_AIR)) return;
        } else if (ok) {
            st->not_found = 1u;
        }
        wnet_sched_failed(&c->sched, now_us, AIRQ_REFRESH);
    } else if (st->step == AIRQ_STEP_AIR) {
        if (ok && airq_apply_air(st) && airq_start_step(st, AIRQ_STEP_RAIN)) {
            return;
        }
        wnet_sched_failed(&c->sched, now_us, AIRQ_REFRESH);
    } else {
        if (ok) (void)airq_apply_rain(st);
        wnet_sched_ok(&c->sched, now_us, AIRQ_REFRESH);
        airq_save(st);
    }
    wsdk_redraw(&c->win);
}

/*---------------------------------------------------------------------------*/
/* DRAWING                                                                   */
/*---------------------------------------------------------------------------*/

/** @brief Draw a pollutant label with its reading beneath. */
static void airq_stat(tiku_surface_t *s, tiku_rect_t cell, const char *label,
                      float value, int known)
{
    const tiku_font_t *sf = wsdk_small_font();
    const tiku_font_t *bold = tiku_font_bold();
    char num[16];

    tiku_text_centered(s, sf,
                       (tiku_rect_t){ cell.x, cell.y + 2, cell.w, sf->height },
                       label, tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
    if (known) wnet_fmt_fixed(value, value < 100.0f ? 1 : 0, num, sizeof num);
    else snprintf(num, sizeof num, "--");
    tiku_text_centered(s, bold,
                       (tiku_rect_t){ cell.x, cell.y + 4 + sf->height, cell.w,
                                      bold->height },
                       num, TIKU_C_TEXT);
}

/** @brief Draw the index, the pollutant readings, the UV index and the rain. */
static void airq_paint(void *ctx, uint32_t id, tiku_surface_t *s)
{
    airq_app_t *st = ctx;
    const tiku_font_t *sf = wsdk_small_font();
    const tiku_font_t *big = wsdk_big_font();
    tiku_rect_t r = { 0, 0, s->w, s->h };
    wnet_frame_t l = wnet_frame((tiku_rect_t){ 0, 0, s->w, AIRQ_HERO_H + 14 });
    tiku_rgb_t border = tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2);
    tiku_rgb_t quiet = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    airq_band_t band = airq_aqi_band(st->aqi);
    airq_band_t uvb = airq_uv_band(st->uv);
    tiku_rgb_t accent = wsdk_color(st->have_air ? band.colour
                                                : TIKU_RGB(0x25, 0x63, 0xeb));
    int half = (l.card.w - 6) / 2;
    tiku_rect_t uv_card = { l.card.x, l.card.y + l.card.h + 7, half,
                            AIRQ_CARD_H };
    tiku_rect_t rain_card = { uv_card.x + half + 6, uv_card.y,
                              l.card.w - half - 6, AIRQ_CARD_H };
    const char *caption = st->not_found ? "Place not found"
                        : st->name[0] ? st->name : st->place;
    char num[16];

    (void)id;
    wnet_paint_frame(s, &l, r, "Air & UV", st->have_air ? band.label : NULL,
                     accent, caption, st->core.status, st->core.sync_pressed);

    /* Index with its position on a scale of 0 to 300. */
    if (st->have_air) wnet_fmt_fixed(st->aqi, 0, num, sizeof num);
    else snprintf(num, sizeof num, "--");
    tiku_text(s, big, l.body.x + 10, l.body.y + 6 + big->ascent, num,
              st->have_air ? wnet_accent_ink(accent) : quiet);
    tiku_text(s, sf, l.body.x + 14 + tiku_text_width(big, num),
              l.body.y + 6 + big->ascent, "US AQI", quiet);
    wsdk_bar(s, (tiku_rect_t){ l.body.x + 10, l.body.y + 38, l.body.w - 20, 6 },
             st->have_air ? (st->aqi > 300.0f ? 1.0f : st->aqi / 300.0f) : 0.0f,
             tiku_rgb_mix(TIKU_C_DOC, border, 130u),
             st->have_air ? band.colour : TIKU_RGB(0x25, 0x63, 0xeb));
    tiku_hline(s, l.body.x + 10, l.body.y + 52, l.body.w - 20, wnet_rule());
    {
        int cw = (l.body.w - 20) / 4;
        tiku_rect_t cell = { l.body.x + 10, l.body.y + 54, cw, 40 };
        airq_stat(s, cell, "PM2.5", st->pm25, st->have_air);
        cell.x += cw;
        airq_stat(s, cell, "PM10", st->pm10, st->have_air);
        cell.x += cw;
        airq_stat(s, cell, "O3", st->o3, st->have_air);
        cell.x += cw;
        airq_stat(s, cell, "NO2", st->no2, st->have_air);
    }

    /* UV index card. */
    tiku_fill_round(s, uv_card, 5, TIKU_CORNER_ALL, TIKU_C_DOC);
    tiku_frame_round(s, uv_card, 5, TIKU_CORNER_ALL, border);
    tiku_text_centered(s, sf,
                       (tiku_rect_t){ uv_card.x + 4, uv_card.y + 6,
                                      uv_card.w - 8, sf->height },
                       "UV index", quiet);
    if (st->have_air) wnet_fmt_fixed(st->uv, 1, num, sizeof num);
    else snprintf(num, sizeof num, "--");
    tiku_text_centered(s, big,
                       (tiku_rect_t){ uv_card.x + 4, uv_card.y + 23,
                                      uv_card.w - 8, big->height },
                       num, st->have_air
                                ? wnet_accent_ink(wsdk_color(uvb.colour))
                                : quiet);
    if (st->have_air) {
        tiku_rgb_t c = wsdk_color(uvb.colour);
        int pw = tiku_text_width(sf, uvb.label) + 14;
        wnet_pill(s, (tiku_rect_t){ uv_card.x + (uv_card.w - pw) / 2,
                                    uv_card.y + 57, pw, 20 },
                  uvb.label, tiku_rgb_mix(TIKU_C_DOC, c, 40u),
                  wnet_accent_ink(c));
    }

    /* Rain card: one bar per quarter hour, full height at 1 mm or more. */
    tiku_fill_round(s, rain_card, 5, TIKU_CORNER_ALL, TIKU_C_DOC);
    tiku_frame_round(s, rain_card, 5, TIKU_CORNER_ALL, border);
    tiku_text_centered(s, sf,
                       (tiku_rect_t){ rain_card.x + 4, rain_card.y + 6,
                                      rain_card.w - 8, sf->height },
                       "Rain, next 2 h", quiet);
    {
        tiku_rgb_t wet = wsdk_color(TIKU_RGB(0x25, 0x63, 0xeb));
        tiku_rgb_t track = tiku_rgb_mix(TIKU_C_DOC, border, 130u);
        int bw = 9, gap = 4;
        int x0 = rain_card.x + (rain_card.w - (AIRQ_RAIN_SLOTS * (bw + gap) - gap)) / 2;
        int base = rain_card.y + 56;
        float peak = 1.0f, total = 0.0f;
        int first = -1;
        char text[32];

        for (int i = 0; i < AIRQ_RAIN_SLOTS; i++) {
            if (st->rain[i] > peak) peak = st->rain[i];
            total += st->rain[i];
            if (first < 0 && st->rain[i] >= 0.05f) first = i;
        }
        for (int i = 0; i < AIRQ_RAIN_SLOTS; i++) {
            int h = st->have_rain ? (int)(st->rain[i] / peak * 28.0f + 0.5f) : 0;
            tiku_rect_t slot = { x0 + i * (bw + gap), base - 28, bw, 28 };
            tiku_fill_round(s, slot, 2, TIKU_CORNER_ALL, track);
            if (h < 2 && st->have_rain && st->rain[i] >= 0.05f) h = 2;
            if (h > 0) {
                tiku_fill_round(s, (tiku_rect_t){ slot.x, base - h, bw, h }, 2,
                                TIKU_CORNER_ALL, wet);
            }
        }
        if (!st->have_rain) {
            snprintf(text, sizeof text, "--");
        } else if (first < 0) {
            snprintf(text, sizeof text, "No rain");
        } else {
            char mm[12];
            wnet_fmt_fixed(total, 1, mm, sizeof mm);
            if (first == 0) snprintf(text, sizeof text, "Now, %s mm", mm);
            else snprintf(text, sizeof text, "In %d min, %s mm", first * 15, mm);
        }
        tiku_text_centered(s, sf,
                           (tiku_rect_t){ rain_card.x + 4, rain_card.y + 62,
                                          rain_card.w - 8, sf->height },
                           text, first >= 0 ? wnet_accent_ink(wet)
                                            : TIKU_C_TEXT);
    }
}

/*---------------------------------------------------------------------------*/
/* EVENTS AND LIFECYCLE                                                      */
/*---------------------------------------------------------------------------*/

/** @brief Start a refresh when the button is released. */
static int airq_event(void *state, const tiku_event_t *ev)
{
    airq_app_t *st = state;
    wnet_frame_t l = wnet_frame((tiku_rect_t){ 0, 0, st->core.win.w,
                                               AIRQ_HERO_H + 14 });

    if (wsdk_common_event(&st->core.win, ev)) return 1;
    if (wnet_sync_event(&l, ev, &st->core.sync_pressed, &st->core.win)) {
        wnet_sched_now(&st->core.sched, st->core.last_poll_us);
    }
    return 0;
}

/** @brief Follow the settings file, the open request and the schedule. */
static void airq_tick(void *state, int64_t now_us)
{
    airq_app_t *st = state;
    wnet_core_t *c = &st->core;

    if (!wnet_core_poll(c, now_us, AIRQ_SLOT)) return;
    if (wsdk_file_stamp(AIRQ_STORE_PATH) != c->cfg_stamp && airq_load(st)) {
        wnet_fetch_cancel(&c->fetch);
        wnet_sched_now(&c->sched, now_us);
        wsdk_redraw(&c->win);
    }
    if (c->fetch.id != 0u) {
        wnet_result_t res = wnet_fetch_pump(&c->fetch, airq_sink, st);
        if (res == WNET_OK || res == WNET_FAILED) {
            airq_step_done(st, res == WNET_OK, now_us);
        } else if (res == WNET_LOST) {
            wnet_sched_lost(&c->sched, now_us);
        }
    } else if (wnet_sched_due(&c->sched, now_us)) {
        if (!airq_start_step(st, st->have_geo ? AIRQ_STEP_AIR
                                              : AIRQ_STEP_GEO)) {
            wnet_sched_failed(&c->sched, now_us, AIRQ_REFRESH);
        }
    }
    wnet_core_caption(c, now_us);
}

/** @brief End the open request and free the window state. */
static void airq_stop(void *state)
{
    airq_app_t *st = state;

    if (!st) return;
    wnet_core_stop(&st->core);
    free(st);
}

/** @brief Read the saved readings and open the window. */
static int airq_start(void **state, const tiku_app_services_t *services)
{
    airq_app_t *st = calloc(1u, sizeof *st);

    if (!st) return -1;
    (void)airq_load(st);
    snprintf(st->core.status, sizeof st->core.status, "Saved");
    if (wsdk_open(&st->core.win, services, "Air & UV", AIRQ_W, AIRQ_H, 0,
                  airq_paint, st) != 0) {
        airq_stop(st);
        return -1;
    }
    *state = st;
    return 0;
}

/*---------------------------------------------------------------------------*/
/* APPLICATION DESCRIPTOR                                                    */
/*---------------------------------------------------------------------------*/

static const tiku_app_descriptor_t airq_desc = {
    .id    = "org.tikuos.widget.airq",
    .name  = "Air & UV",
    .start = airq_start,
    .stop  = airq_stop,
    .event = airq_event,
    .tick  = airq_tick
};

WSDK_EXPORT_APP(widget_airq_app, airq_desc);
