/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * rates.c - Exchange rates widget
 *
 * Shows the price of up to six currencies in a base currency, from the
 * daily reference rates of the European Central Bank, with the change from
 * the previous publication.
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
 * Settings writes the currency list to /data/ts/rates as "pairs": the first
 * code is the base and the rest are priced in it. The bank publishes one
 * file per working day with each currency's rate against the euro.
 */

#define RATES_W           296
#define RATES_ROW_H       30
#define RATES_QUOTES_MAX  6
#define RATES_CODES_MAX   (RATES_QUOTES_MAX + 1)
#define RATES_STORE_PATH  "/data/ts/rates"
#define RATES_URL \
    "https://www.ecb.europa.eu/stats/eurofxref/eurofxref-daily.xml"
#define RATES_DEFAULT     "SGD USD EUR JPY GBP CNY AUD"
#define RATES_BODY_CAP    4096u
#define RATES_REFRESH     7200u
#define RATES_SLOT        0u

/*---------------------------------------------------------------------------*/
/* PRIVATE TYPES                                                             */
/*---------------------------------------------------------------------------*/

typedef struct {
    wnet_core_t core;
    char        pairs[64];   /**< Currency list as saved by Settings */
    char        code[RATES_CODES_MAX][4];   /**< Base first, then the quotes */
    float       cur[RATES_CODES_MAX];    /**< Units per euro, zero if unknown */
    float       prev[RATES_CODES_MAX];   /**< Units per euro one publication earlier */
    int         codes;
    char        date[12];        /**< Publication date of @c cur */
    char        prev_date[12];   /**< Publication date of @c prev */
    char        body[RATES_BODY_CAP];
    size_t      body_len;
} rates_app_t;

/*---------------------------------------------------------------------------*/
/* SETTINGS AND SAVED RATES                                                  */
/*---------------------------------------------------------------------------*/

/** @brief Height of the window for the number of quoted currencies. */
static int rates_height(const rates_app_t *st)
{
    int rows = st->codes > 1 ? st->codes - 1 : 1;
    return 7 + WNET_BANNER_H + 1 + WNET_SUB_H + rows * RATES_ROW_H + 4 + 7;
}

/**
 * @brief Split the currency list into codes of three letters. Return the
 *        number of codes, which is zero if a token is not a code.
 */
static int rates_parse_pairs(const char *spec, char code[][4])
{
    int n = 0;
    const char *p = spec;

    while (*p != '\0') {
        size_t len = 0u;
        while (*p == ' ' || *p == ',') p++;
        if (*p == '\0') break;
        while (p[len] != '\0' && p[len] != ' ' && p[len] != ',') len++;
        if (len != 3u) return 0;
        if (n < RATES_CODES_MAX) {
            for (size_t i = 0u; i < 3u; i++) {
                char c = p[i];
                if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
                if (c < 'A' || c > 'Z') return 0;
                code[n][i] = c;
            }
            code[n][3] = '\0';
            n++;
        }
        p += len;
    }
    return n >= 2 ? n : 0;
}

/** @brief Write the rates as a comma-separated list. */
static void rates_join(const float *v, int n, char *out, size_t cap)
{
    size_t pos = 0u;

    out[0] = '\0';
    for (int i = 0; i < n; i++) {
        char num[20];
        int w;
        wnet_fmt_fixed(v[i], v[i] >= 1000.0f ? 2 : 5, num, sizeof num);
        w = snprintf(out + pos, cap - pos, "%s%s", i ? "," : "", num);
        if (w <= 0 || (size_t)w >= cap - pos) break;
        pos += (size_t)w;
    }
}

/** @brief Read a comma-separated list of @p n rates. Missing ones are zero. */
static void rates_split(const char *text, float *v, int n)
{
    const char *p = text;

    for (int i = 0; i < n; i++) {
        v[i] = 0.0f;
        if (p && wnet_parse_float(p, &v[i], &p)) {
            if (*p == ',') p++;
        } else {
            p = NULL;
        }
    }
}

/** @brief Save the currency list and both sets of rates. */
static void rates_save(rates_app_t *st)
{
    char buf[448], cur[112], prev[112];
    int n;

    rates_join(st->cur, st->codes, cur, sizeof cur);
    rates_join(st->prev, st->codes, prev, sizeof prev);
    n = snprintf(buf, sizeof buf,
                 "pairs=%s\nfor=%s\ndate=%s\ncur=%s\nprev_date=%s\nprev=%s\n",
                 st->pairs, st->pairs, st->date, cur, st->prev_date, prev);
    if (n > 0 && (size_t)n < sizeof buf) {
        (void)wsdk_write_file(RATES_STORE_PATH, buf, (size_t)n);
        st->core.cfg_stamp = wsdk_file_stamp(RATES_STORE_PATH);
    }
}

/**
 * @brief Read the currency list, and the saved rates if they were stored
 *        for the same list. Return 1 if the list changed.
 */
static int rates_load(rates_app_t *st)
{
    char val[128], pairs[64];
    char code[RATES_CODES_MAX][4];
    int n, changed;

    if (!wsdk_kv_read(RATES_STORE_PATH, "pairs", pairs, sizeof pairs) ||
        (n = rates_parse_pairs(pairs, code)) == 0) {
        snprintf(pairs, sizeof pairs, "%s", RATES_DEFAULT);
        n = rates_parse_pairs(pairs, code);
    }
    changed = strcmp(pairs, st->pairs) != 0;
    if (changed) {
        memcpy(st->pairs, pairs, sizeof st->pairs);
        memcpy(st->code, code, sizeof st->code);
        st->codes = n;
        memset(st->cur, 0, sizeof st->cur);
        memset(st->prev, 0, sizeof st->prev);
        st->date[0] = '\0';
        st->prev_date[0] = '\0';
        if (wsdk_kv_read(RATES_STORE_PATH, "for", val, sizeof val) &&
            strcmp(val, st->pairs) == 0) {
            if (wsdk_kv_read(RATES_STORE_PATH, "cur", val, sizeof val)) {
                rates_split(val, st->cur, st->codes);
            }
            if (wsdk_kv_read(RATES_STORE_PATH, "prev", val, sizeof val)) {
                rates_split(val, st->prev, st->codes);
            }
            (void)wsdk_kv_read(RATES_STORE_PATH, "date", st->date,
                               sizeof st->date);
            (void)wsdk_kv_read(RATES_STORE_PATH, "prev_date", st->prev_date,
                               sizeof st->prev_date);
        }
    }
    st->core.cfg_stamp = wsdk_file_stamp(RATES_STORE_PATH);
    return changed;
}

/*---------------------------------------------------------------------------*/
/* REFERENCE FILE                                                            */
/*---------------------------------------------------------------------------*/

/** @brief Collect the reference file, which is under 2 KB. */
static int rates_sink(void *ctx, const uint8_t *data, size_t len)
{
    rates_app_t *st = ctx;
    size_t room = (RATES_BODY_CAP - 1u) - st->body_len;

    if (len > room) len = room;
    memcpy(st->body + st->body_len, data, len);
    st->body_len += len;
    return 1;
}

/**
 * @brief Copy the value of attribute @p name that follows @p from. Return
 *        the byte after the value, or NULL if the attribute is absent.
 */
static const char *rates_attr(const char *from, const char *name, char *out,
                              size_t cap)
{
    size_t nlen = strlen(name), n = 0u;
    const char *p = from;

    while ((p = strstr(p, name)) != NULL) {
        if (p[nlen] == '=' && (p[nlen + 1u] == '\'' || p[nlen + 1u] == '"')) {
            char q = p[nlen + 1u];
            p += nlen + 2u;
            while (*p != '\0' && *p != q) {
                if (n + 1u < cap) out[n++] = *p;
                p++;
            }
            out[n] = '\0';
            return p;
        }
        p += nlen;
    }
    return NULL;
}

/** @brief Find the euro rate of @p code in the reference file. */
static float rates_lookup(const char *xml, const char *code)
{
    char val[16];
    const char *p = xml;
    float rate = 0.0f;

    if (strcmp(code, "EUR") == 0) return 1.0f;
    while ((p = rates_attr(p, "currency", val, sizeof val)) != NULL) {
        if (strcmp(val, code) == 0) {
            if (rates_attr(p, "rate", val, sizeof val) &&
                wnet_parse_float(val, &rate, NULL) && rate > 0.0f) {
                return rate;
            }
            return 0.0f;
        }
    }
    return 0.0f;
}

/**
 * @brief Take the rates from the collected file. A new publication date
 *        moves the current rates to the previous set. Return zero if the
 *        file has no date or no rate for the base currency.
 */
static int rates_apply(rates_app_t *st)
{
    char date[12];
    float next[RATES_CODES_MAX];

    st->body[st->body_len] = '\0';
    if (!rates_attr(st->body, "time", date, sizeof date) || date[0] == '\0') {
        return 0;
    }
    for (int i = 0; i < st->codes; i++) {
        next[i] = rates_lookup(st->body, st->code[i]);
    }
    if (next[0] <= 0.0f) return 0;
    if (st->date[0] != '\0' && strcmp(st->date, date) != 0) {
        memcpy(st->prev, st->cur, sizeof st->prev);
        memcpy(st->prev_date, st->date, sizeof st->prev_date);
    }
    memcpy(st->cur, next, sizeof next);
    memcpy(st->date, date, sizeof st->date);
    return 1;
}

/*---------------------------------------------------------------------------*/
/* DRAWING                                                                   */
/*---------------------------------------------------------------------------*/

/** @brief Draw the price of each quoted currency and its change. */
static void rates_paint(void *ctx, uint32_t id, tiku_surface_t *s)
{
    rates_app_t *st = ctx;
    const tiku_font_t *sf = wsdk_small_font();
    const tiku_font_t *bold = tiku_font_bold();
    tiku_rect_t r = { 0, 0, s->w, s->h };
    wnet_frame_t l = wnet_frame(r);
    tiku_rgb_t accent = wsdk_color(TIKU_RGB(0x0f, 0x76, 0x6e));
    tiku_rgb_t up = wsdk_color(TIKU_RGB(0x16, 0xa3, 0x4a));
    tiku_rgb_t down = wsdk_color(TIKU_RGB(0xdc, 0x26, 0x26));
    tiku_rgb_t quiet = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    char caption[48], day[12];

    (void)id;
    wnet_date_text(wnet_parse_time(st->date), day, sizeof day);
    if (day[0] != '\0') {
        snprintf(caption, sizeof caption, "Price in %s, ECB %s", st->code[0],
                 day);
    } else {
        snprintf(caption, sizeof caption, "Price in %s", st->code[0]);
    }
    wnet_paint_frame(s, &l, r, "Rates", st->code[0], accent, caption,
                     st->core.status, st->core.sync_pressed);

    for (int i = 1; i < st->codes; i++) {
        tiku_rect_t row = { l.body.x + 10, l.body.y + 2 + (i - 1) * RATES_ROW_H,
                            l.body.w - 20, RATES_ROW_H };
        int base_y = row.y + (row.h - bold->height) / 2 + bold->ascent;
        tiku_rect_t pill = { row.x + row.w - 60, row.y + 5, 60, 20 };
        char label[16], num[20];
        float v = 0.0f, pv = 0.0f;
        int unit = 1;

        if (row.y + row.h > l.body.y + l.body.h) break;
        if (i > 1) tiku_hline(s, row.x, row.y, row.w, wnet_rule());
        if (st->cur[0] > 0.0f && st->cur[i] > 0.0f) {
            v = st->cur[0] / st->cur[i];
            if (v < 0.05f) unit = (v * 100.0f < 0.05f) ? 10000 : 100;
            v *= (float)unit;
        }
        if (st->prev[0] > 0.0f && st->prev[i] > 0.0f) {
            pv = st->prev[0] / st->prev[i] * (float)unit;
        }
        if (unit == 1) snprintf(label, sizeof label, "%s", st->code[i]);
        else snprintf(label, sizeof label, "%d %s", unit, st->code[i]);
        tiku_text(s, bold, row.x, base_y, label, TIKU_C_TEXT);

        if (v <= 0.0f) {
            wsdk_text_right(s, sf, (tiku_rect_t){ row.x, row.y, row.w, row.h },
                            "no rate", quiet);
            continue;
        }
        wnet_fmt_fixed(v, v < 100.0f ? 4 : 2, num, sizeof num);
        wsdk_text_right(s, bold,
                        (tiku_rect_t){ row.x, row.y, row.w - 68, row.h },
                        num, TIKU_C_TEXT);
        if (pv > 0.0f) {
            float pct = (v - pv) / pv * 100.0f;
            tiku_rgb_t ink = pct > 0.004f ? up : pct < -0.004f ? down : quiet;
            char chg[20], text[24];
            wnet_fmt_fixed(pct, 2, chg, sizeof chg);
            snprintf(text, sizeof text, "%s%s%%", pct > 0.004f ? "+" : "", chg);
            wnet_pill(s, pill, text, tiku_rgb_mix(TIKU_C_DOC, ink, 40u),
                      wnet_accent_ink(ink));
        }
    }
}

/*---------------------------------------------------------------------------*/
/* EVENTS AND LIFECYCLE                                                      */
/*---------------------------------------------------------------------------*/

/** @brief Start a refresh when the button is released. */
static int rates_event(void *state, const tiku_event_t *ev)
{
    rates_app_t *st = state;
    wnet_frame_t l = wnet_frame((tiku_rect_t){ 0, 0, st->core.win.w,
                                               st->core.win.h });

    if (wsdk_common_event(&st->core.win, ev)) return 1;
    if (wnet_sync_event(&l, ev, &st->core.sync_pressed, &st->core.win)) {
        wnet_sched_now(&st->core.sched, st->core.last_poll_us);
    }
    return 0;
}

/** @brief Follow the settings file, the open request and the schedule. */
static void rates_tick(void *state, int64_t now_us)
{
    rates_app_t *st = state;
    wnet_core_t *c = &st->core;

    if (!wnet_core_poll(c, now_us, RATES_SLOT)) return;
    if (wsdk_file_stamp(RATES_STORE_PATH) != c->cfg_stamp && rates_load(st)) {
        wnet_fetch_cancel(&c->fetch);
        wnet_sched_now(&c->sched, now_us);
        wsdk_redraw(&c->win);
    }
    if (c->fetch.id != 0u) {
        wnet_result_t res = wnet_fetch_pump(&c->fetch, rates_sink, st);
        if (res == WNET_OK && rates_apply(st)) {
            wnet_sched_ok(&c->sched, now_us, RATES_REFRESH);
            rates_save(st);
            wsdk_redraw(&c->win);
        } else if (res == WNET_OK || res == WNET_FAILED) {
            wnet_sched_failed(&c->sched, now_us, RATES_REFRESH);
        } else if (res == WNET_LOST) {
            wnet_sched_lost(&c->sched, now_us);
        }
    } else if (wnet_sched_due(&c->sched, now_us)) {
        st->body_len = 0u;
        if (!wnet_fetch_start(&c->fetch, RATES_URL)) {
            wnet_sched_failed(&c->sched, now_us, RATES_REFRESH);
        }
    }
    wnet_core_caption(c, now_us);
}

/** @brief End the open request and free the window state. */
static void rates_stop(void *state)
{
    rates_app_t *st = state;

    if (!st) return;
    wnet_core_stop(&st->core);
    free(st);
}

/** @brief Read the saved rates and open the window. */
static int rates_start(void **state, const tiku_app_services_t *services)
{
    rates_app_t *st = calloc(1u, sizeof *st);

    if (!st) return -1;
    (void)rates_load(st);
    snprintf(st->core.status, sizeof st->core.status, "Saved");
    if (wsdk_open(&st->core.win, services, "Rates", RATES_W, rates_height(st),
                  0, rates_paint, st) != 0) {
        rates_stop(st);
        return -1;
    }
    *state = st;
    return 0;
}

/*---------------------------------------------------------------------------*/
/* APPLICATION DESCRIPTOR                                                    */
/*---------------------------------------------------------------------------*/

static const tiku_app_descriptor_t rates_desc = {
    .id    = "org.tikuos.widget.rates",
    .name  = "Rates",
    .start = rates_start,
    .stop  = rates_stop,
    .event = rates_event,
    .tick  = rates_tick
};

WSDK_EXPORT_APP(widget_rates_app, rates_desc);
