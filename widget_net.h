/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * widget_net.h - Fetch, schedule and layout helpers for network widgets
 *
 * Runs one streamed HTTP request for a widget, spaces its attempts, reads
 * numbers, JSON values, timestamps and places from the reply and draws the
 * card that the network widgets share.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef SURFACE_WIDGET_NET_H_
#define SURFACE_WIDGET_NET_H_

/*---------------------------------------------------------------------------*/
/* INCLUDES                                                                  */
/*---------------------------------------------------------------------------*/

#include "tiku_app_http.h"
#include "widget_sdk_util.h"
#include <time.h>

/*---------------------------------------------------------------------------*/
/* CONSTANTS AND MACROS                                                      */
/*---------------------------------------------------------------------------*/

/** @brief Seconds since 1970 below which the board clock counts as unset. */
#define WNET_CLOCK_VALID  1700000000u

#define WNET_PAD          8
#define WNET_BANNER_H     38
#define WNET_SUB_H        22
#define WNET_POLL_US      120000LL

/** @brief Wall clock in seconds since 1970. */
#ifdef WSDK_HOST_TEST
extern uint32_t wsdk_test_now(void);
#define WNET_NOW() wsdk_test_now()
#else
#define WNET_NOW() ((uint32_t)time(NULL))
#endif

/**
 * @brief Tick time in schedule units of 2^20 microseconds (1.05 s). The
 *        schedule counts in these units, so its intervals run 5 % long.
 */
#define WNET_UNITS(now_us) ((uint32_t)((now_us) >> 20))

/*---------------------------------------------------------------------------*/
/* TYPES                                                                     */
/*---------------------------------------------------------------------------*/

typedef enum {
    WNET_NONE = 0,   /**< No request is open */
    WNET_BUSY,       /**< The reply is still arriving */
    WNET_OK,         /**< Status 200 and the body was delivered */
    WNET_FAILED,     /**< Transport error or a status other than 200 */
    WNET_LOST        /**< Another request replaced this one before it ended */
} wnet_result_t;

/** @brief Receive body bytes. Return zero to end the request early. */
typedef int (*wnet_sink_t)(void *ctx, const uint8_t *data, size_t len);

/** @brief One HTTP request owned by a widget. */
typedef struct {
    uint32_t id;       /**< Zero between requests */
} wnet_fetch_t;

/** @brief Time of a widget's next attempt and its count of unfinished ones. */
typedef struct {
    uint32_t due;      /**< Schedule units; meaningful once armed is set */
    uint32_t ok;       /**< Units at the last completed refresh */
    uint8_t  armed;    /**< An attempt time has been set */
    uint8_t  synced;   /**< A refresh has completed since the widget opened */
    uint8_t tries;     /**< Consecutive attempts that did not complete */
    uint8_t slot;      /**< Offset that separates this widget's attempts */
    uint8_t failed;    /**< The last attempt ended in an error */
} wnet_sched_t;

/** @brief Window, request and schedule state common to a network widget. */
typedef struct {
    wsdk_win_t   win;
    wnet_fetch_t fetch;
    wnet_sched_t sched;
    int64_t      last_poll_us;   /**< Tick time of the last poll */
    uint32_t     cfg_stamp;      /**< Stamp of the settings file last read */
    uint8_t      sync_pressed;
    char         status[24];     /**< Refresh caption last drawn */
} wnet_core_t;

/** @brief Rectangles of the card shared by the network widgets. */
typedef struct {
    tiku_rect_t card;
    tiku_rect_t banner;
    tiku_rect_t sync_btn;
    tiku_rect_t sub;     /**< Caption line under the banner */
    tiku_rect_t body;    /**< Area below the caption line */
} wnet_frame_t;

/*---------------------------------------------------------------------------*/
/* REQUESTS                                                                  */
/*---------------------------------------------------------------------------*/

/** @brief End the widget's request, if one is open. */
static inline void wnet_fetch_cancel(wnet_fetch_t *f)
{
    if (f->id != 0u) {
        tiku_app_http_cancel(f->id);
        f->id = 0u;
    }
}

/**
 * @brief Start a streamed GET, ending the widget's earlier request. Return
 *        zero if the host refuses the URL.
 */
static inline int wnet_fetch_start(wnet_fetch_t *f, const char *url)
{
    wnet_fetch_cancel(f);
    f->id = tiku_app_http_start_stream(url);
    return f->id != 0u;
}

/**
 * @brief Pass the body bytes that have arrived to the sink and report the
 *        request's state.
 *
 * The host runs one request at a time and a later start replaces the open
 * one; the replaced request reports WNET_LOST. The sink also receives the
 * body of a reply whose status is not 200, which then ends as WNET_FAILED
 * unless the sink ends it first.
 */
static inline wnet_result_t wnet_fetch_pump(wnet_fetch_t *f, wnet_sink_t sink,
                                            void *ctx)
{
    tiku_app_http_status_t hs;
    uint8_t chunk[512];
    size_t got;

    if (f->id == 0u) return WNET_NONE;
    tiku_app_http_poll(f->id, &hs);
    while ((got = tiku_app_http_read(f->id, chunk, sizeof chunk)) > 0u) {
        if (!sink(ctx, chunk, got)) {
            wnet_fetch_cancel(f);
            return WNET_OK;
        }
    }
    if (hs.state == TIKU_APP_HTTP_DONE) {
        f->id = 0u;
        return hs.status_code == 200u ? WNET_OK : WNET_FAILED;
    }
    if (hs.state == TIKU_APP_HTTP_ERROR) {
        f->id = 0u;
        return WNET_FAILED;
    }
    if (hs.state == TIKU_APP_HTTP_IDLE) {
        f->id = 0u;
        return WNET_LOST;
    }
    return WNET_BUSY;
}

/*---------------------------------------------------------------------------*/
/* ATTEMPT SCHEDULE                                                          */
/*---------------------------------------------------------------------------*/

/**
 * @brief Set the first attempt. Widgets with different slots start at
 *        different times after a session restore opens them together.
 */
static inline void wnet_sched_first(wnet_sched_t *s, int64_t now_us,
                                    unsigned slot)
{
    s->slot = (uint8_t)slot;
    s->tries = 0u;
    s->failed = 0u;
    s->armed = 1u;
    s->due = WNET_UNITS(now_us) + 1u + 2u * (uint32_t)slot;
}

/** @brief Make the next attempt due at once. */
static inline void wnet_sched_now(wnet_sched_t *s, int64_t now_us)
{
    s->tries = 0u;
    s->armed = 1u;
    s->due = WNET_UNITS(now_us);
}

/** @brief Record a completed refresh and set the next one. */
static inline void wnet_sched_ok(wnet_sched_t *s, int64_t now_us,
                                 uint32_t refresh)
{
    s->tries = 0u;
    s->failed = 0u;
    s->synced = 1u;
    s->ok = WNET_UNITS(now_us);
    s->due = s->ok + refresh;
}

/**
 * @brief Set the attempt after a replaced request: 4 units plus 3 per slot,
 *        doubled per consecutive loss up to four times.
 */
static inline void wnet_sched_lost(wnet_sched_t *s, int64_t now_us)
{
    uint32_t wait = 4u + 3u * (uint32_t)s->slot;
    unsigned shift = s->tries < 4u ? s->tries : 4u;

    s->due = WNET_UNITS(now_us) + (wait << shift);
    if (s->tries < 255u) s->tries++;
}

/**
 * @brief Set the attempt after an error: 60 units doubled per consecutive
 *        error up to four times, and no later than the refresh interval.
 */
static inline void wnet_sched_failed(wnet_sched_t *s, int64_t now_us,
                                     uint32_t refresh)
{
    unsigned shift = s->tries < 4u ? s->tries : 4u;
    uint32_t wait = 60u << shift;

    if (wait > refresh) wait = refresh;
    s->failed = 1u;
    s->due = WNET_UNITS(now_us) + wait;
    if (s->tries < 255u) s->tries++;
}

/** @brief Return whether the next attempt may start. */
static inline int wnet_sched_due(const wnet_sched_t *s, int64_t now_us)
{
    return s->armed && (int32_t)(WNET_UNITS(now_us) - s->due) >= 0;
}

/**
 * @brief Write the caption for the refresh state: the transfer in progress,
 *        the minutes since the last refresh, or the lack of one.
 */
static inline void wnet_status_text(const wnet_sched_t *s, int syncing,
                                    int64_t now_us, char *out, size_t cap)
{
    if (syncing) {
        snprintf(out, cap, "Syncing...");
    } else if (s->synced) {
        unsigned long mins = (unsigned long)((WNET_UNITS(now_us) - s->ok) / 57u);
        if (mins < 1u) snprintf(out, cap, "Updated now");
        else if (mins < 60u) snprintf(out, cap, "Updated %lum ago", mins);
        else snprintf(out, cap, "Updated %luh ago", mins / 60u);
    } else if (s->failed) {
        snprintf(out, cap, "Offline");
    } else {
        snprintf(out, cap, "Saved");
    }
}

/**
 * @brief Return 1 if WNET_POLL_US has passed since the last poll, and arm
 *        the schedule on the first one.
 */
static inline int wnet_core_poll(wnet_core_t *c, int64_t now_us, unsigned slot)
{
    if (now_us - c->last_poll_us < WNET_POLL_US && now_us >= c->last_poll_us) {
        return 0;
    }
    c->last_poll_us = now_us;
    if (!c->sched.armed) wnet_sched_first(&c->sched, now_us, slot);
    return 1;
}

/** @brief Redraw the window if the refresh caption has changed. */
static inline void wnet_core_caption(wnet_core_t *c, int64_t now_us)
{
    char next[sizeof c->status];

    wnet_status_text(&c->sched, c->fetch.id != 0u, now_us, next, sizeof next);
    if (strcmp(next, c->status) != 0) {
        memcpy(c->status, next, sizeof next);
        wsdk_redraw(&c->win);
    }
}

/** @brief End the open request and close the window. */
static inline void wnet_core_stop(wnet_core_t *c)
{
    wnet_fetch_cancel(&c->fetch);
    wsdk_close(&c->win);
}

/*---------------------------------------------------------------------------*/
/* NUMBERS                                                                   */
/*---------------------------------------------------------------------------*/

/**
 * @brief Read a decimal number with an optional sign, fraction and exponent.
 *        Return zero if @p p does not start one. @p end, if given, receives
 *        the first byte after the number.
 */
static inline int wnet_parse_float(const char *p, float *out, const char **end)
{
    float v = 0.0f, scale = 1.0f;
    int neg = 0, digits = 0;

    if (!p) return 0;
    if (*p == '-' || *p == '+') {
        neg = (*p == '-');
        p++;
    }
    while (*p >= '0' && *p <= '9') {
        v = v * 10.0f + (float)(*p - '0');
        digits++;
        p++;
    }
    if (*p == '.') {
        p++;
        while (*p >= '0' && *p <= '9') {
            scale *= 0.1f;
            v += (float)(*p - '0') * scale;
            digits++;
            p++;
        }
    }
    if (digits == 0) return 0;
    if (*p == 'e' || *p == 'E') {
        const char *q = p + 1;
        int eneg = 0, ex = 0, edigits = 0;
        if (*q == '-' || *q == '+') {
            eneg = (*q == '-');
            q++;
        }
        while (*q >= '0' && *q <= '9' && ex < 40) {
            ex = ex * 10 + (*q - '0');
            edigits++;
            q++;
        }
        if (edigits > 0) {
            while (ex-- > 0) v = eneg ? v * 0.1f : v * 10.0f;
            p = q;
        }
    }
    if (out) *out = neg ? -v : v;
    if (end) *end = p;
    return 1;
}

/**
 * @brief Format @p v with @p decimals digits after the point (zero to six),
 *        rounding half away from zero.
 */
static inline void wnet_fmt_fixed(float v, int decimals, char *out, size_t cap)
{
    static const long pow10[7] = { 1L, 10L, 100L, 1000L, 10000L, 100000L,
                                   1000000L };
    long scale, whole, frac;
    int neg = v < 0.0f;
    float mag = neg ? -v : v;

    if (decimals < 0) decimals = 0;
    if (decimals > 6) decimals = 6;
    scale = pow10[decimals];
    if (mag > 2000000000.0f / (float)scale) {
        snprintf(out, cap, "%s", neg ? "-inf" : "inf");
        return;
    }
    whole = (long)mag;
    frac = (long)((mag - (float)whole) * (float)scale + 0.5f);
    if (frac >= scale) {
        whole++;
        frac -= scale;
    }
    if (whole == 0 && frac == 0) neg = 0;
    if (decimals == 0) {
        snprintf(out, cap, "%s%ld", neg ? "-" : "", whole);
    } else {
        char digits[8];
        for (int i = decimals - 1; i >= 0; i--) {
            digits[i] = (char)('0' + frac % 10L);
            frac /= 10L;
        }
        digits[decimals] = '\0';
        snprintf(out, cap, "%s%ld.%s", neg ? "-" : "", whole, digits);
    }
}

/*---------------------------------------------------------------------------*/
/* JSON VALUES                                                               */
/*---------------------------------------------------------------------------*/

/**
 * @brief Return the value that follows the first "key": in @p s, or NULL.
 *        The search does not track nesting: pass the text of the object that
 *        holds the key.
 */
static inline const char *wnet_json_find(const char *s, const char *key)
{
    char pat[40];
    const char *p;
    int n;

    if (!s || !key) return NULL;
    n = snprintf(pat, sizeof pat, "\"%s\"", key);
    if (n <= 0 || (size_t)n >= sizeof pat) return NULL;
    p = s;
    while ((p = strstr(p, pat)) != NULL) {
        p += n;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (*p == ':') {
            p++;
            while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
            return p;
        }
    }
    return NULL;
}

/** @brief Read the number stored under @p key. Return zero for null or text. */
static inline int wnet_json_float(const char *s, const char *key, float *out)
{
    return wnet_parse_float(wnet_json_find(s, key), out, NULL);
}

/**
 * @brief Copy the string stored under @p key. A backslash escape keeps the
 *        escaped byte, and a \u escape becomes a question mark. Return zero
 *        if the value is not a string.
 */
static inline int wnet_json_str(const char *s, const char *key, char *out,
                                size_t cap)
{
    const char *p = wnet_json_find(s, key);
    size_t n = 0u;

    if (!out || cap == 0u) return 0;
    out[0] = '\0';
    if (!p || *p != '"') return 0;
    p++;
    while (*p != '\0' && *p != '"') {
        char c = *p++;
        if (c == '\\' && *p != '\0') {
            c = *p++;
            if (c == 'u') {
                for (int i = 0; i < 4 && *p != '\0' && *p != '"'; i++) p++;
                c = '?';
            } else if (c == 'n' || c == 't' || c == 'r') {
                c = ' ';
            }
        }
        if (n + 1u < cap) out[n++] = c;
    }
    out[n] = '\0';
    return *p == '"';
}

/*---------------------------------------------------------------------------*/
/* TIMESTAMPS                                                                */
/*---------------------------------------------------------------------------*/

/** @brief Days from 1970-01-01 to a date of the Gregorian calendar. */
static inline int32_t wnet_days_from_civil(int y, int m, int d)
{
    int32_t era, yoe, doy, doe;

    y -= (m <= 2);
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = y - era * 400;
    doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

/** @brief Month and day of the date @p days after 1970-01-01. */
static inline void wnet_civil_from_days(int32_t days, int *m, int *d)
{
    int32_t z = days + 719468;
    int32_t era = (z >= 0 ? z : z - 146096) / 146097;
    int32_t doe = z - era * 146097;
    int32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int32_t mp = (5 * doy + 2) / 153;

    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
}

/** @brief Read up to @p max decimal digits at @p *p and advance past them. */
static inline int wnet_digits(const char **p, int max, int *out)
{
    int v = 0, n = 0;

    while (n < max && **p >= '0' && **p <= '9') {
        v = v * 10 + (**p - '0');
        (*p)++;
        n++;
    }
    *out = v;
    return n;
}

/** @brief Month number for an English three-letter name, or zero. */
static inline int wnet_month(const char *p)
{
    static const char names[] = "JanFebMarAprMayJunJulAugSepOctNovDec";

    for (int i = 0; i < 12; i++) {
        if (strncmp(p, names + i * 3, 3u) == 0) return i + 1;
    }
    return 0;
}

/**
 * @brief Seconds since 1970 for an ISO 8601 stamp ("2026-12-23T16:42:18Z",
 *        with a space for the T and a numeric offset also read) or an RFC 822
 *        stamp ("Wed, 23 Dec 2026 15:03:00 +0000"). A zone name counts as
 *        UTC. Return zero for other text and for years outside 1971 to
 *        2105.
 */
static inline uint32_t wnet_parse_time(const char *s)
{
    const char *p = s;
    int y = 0, mo = 0, d = 0, hh = 0, mi = 0, ss = 0, off = 0;

    if (!p) return 0;
    while (*p == ' ') p++;
    if (p[0] >= '0' && p[0] <= '9' && p[4] == '-') {
        if (wnet_digits(&p, 4, &y) != 4 || *p++ != '-') return 0;
        if (wnet_digits(&p, 2, &mo) != 2 || *p++ != '-') return 0;
        if (wnet_digits(&p, 2, &d) != 2) return 0;
        if (*p == 'T' || *p == ' ') {
            p++;
            if (wnet_digits(&p, 2, &hh) != 2 || *p++ != ':') return 0;
            if (wnet_digits(&p, 2, &mi) != 2) return 0;
            if (*p == ':') {
                p++;
                (void)wnet_digits(&p, 2, &ss);
            }
            if (*p == '.') {
                p++;
                while (*p >= '0' && *p <= '9') p++;
            }
        }
    } else {
        const char *comma = strchr(p, ',');
        if (comma) p = comma + 1;
        while (*p == ' ') p++;
        if (wnet_digits(&p, 2, &d) == 0) return 0;
        while (*p == ' ') p++;
        mo = wnet_month(p);
        if (mo == 0) return 0;
        p += 3;
        while (*p == ' ') p++;
        if (wnet_digits(&p, 4, &y) != 4) return 0;
        while (*p == ' ') p++;
        if (wnet_digits(&p, 2, &hh) != 2 || *p++ != ':') return 0;
        if (wnet_digits(&p, 2, &mi) != 2) return 0;
        if (*p == ':') {
            p++;
            (void)wnet_digits(&p, 2, &ss);
        }
    }
    while (*p == ' ') p++;
    if (*p == '+' || *p == '-') {
        int sign = (*p == '-') ? -1 : 1;
        int oh = 0, om = 0;
        p++;
        if (wnet_digits(&p, 2, &oh) == 2) {
            if (*p == ':') p++;
            (void)wnet_digits(&p, 2, &om);
            off = sign * (oh * 3600 + om * 60);
        }
    }
    if (mo < 1 || mo > 12 || d < 1 || d > 31 || hh > 23 || mi > 59 ||
        ss > 60 || y < 1971 || y > 2105) {
        return 0u;
    }
    return (uint32_t)wnet_days_from_civil(y, mo, d) * 86400u +
           (uint32_t)(hh * 3600 + mi * 60 + ss) - (uint32_t)off;
}

/** @brief Write the day and month of @p then, such as "23 Dec". */
static inline void wnet_date_text(uint32_t then, char *out, size_t cap)
{
    static const char names[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    int m = 1, d = 1;

    if (then == 0u) {
        if (cap > 0u) out[0] = '\0';
        return;
    }
    wnet_civil_from_days((int32_t)(then / 86400u), &m, &d);
    snprintf(out, cap, "%d %.3s", d, names + (m - 1) * 3);
}

/**
 * @brief Write the time elapsed from @p then to @p now as minutes, hours or
 *        days. The date is written instead past 60 days, for a stamp ahead
 *        of the clock by more than five minutes and with the clock unset.
 */
static inline void wnet_age_text(uint32_t now, uint32_t then, char *out,
                                 size_t cap)
{
    int32_t age = (int32_t)(now - then);

    if (then == 0u) {
        if (cap > 0u) out[0] = '\0';
        return;
    }
    if (now < WNET_CLOCK_VALID || age < -300 || age >= 60 * 86400) {
        wnet_date_text(then, out, cap);
    } else if (age < 60) {
        snprintf(out, cap, "now");
    } else if (age < 3600) {
        snprintf(out, cap, "%ldm", (long)(age / 60));
    } else if (age < 86400) {
        snprintf(out, cap, "%ldh", (long)(age / 3600));
    } else {
        snprintf(out, cap, "%ldd", (long)(age / 86400));
    }
}

/*---------------------------------------------------------------------------*/
/* TEXT                                                                      */
/*---------------------------------------------------------------------------*/

/**
 * @brief Break @p src at spaces into at most two lines of @p max_w pixels.
 *        The last line is shortened with dots if text remains. Return the
 *        number of lines written.
 */
static inline int wnet_wrap2(const tiku_font_t *f, const char *src, int max_w,
                             char *l0, char *l1, size_t cap)
{
    size_t len, cut = 0u, i;

    l0[0] = '\0';
    l1[0] = '\0';
    if (!src || src[0] == '\0' || cap < 8u) return 0;
    if (tiku_text_width(f, src) <= max_w) {
        snprintf(l0, cap, "%s", src);
        return 1;
    }
    len = strlen(src);
    for (i = 1u; i < len && i + 1u < cap; i++) {
        if (src[i] != ' ') continue;
        memcpy(l0, src, i);
        l0[i] = '\0';
        if (tiku_text_width(f, l0) > max_w) break;
        cut = i;
    }
    if (cut == 0u) {
        wsdk_fit_text(f, src, max_w, l0, cap);
        return 1;
    }
    memcpy(l0, src, cut);
    l0[cut] = '\0';
    wsdk_fit_text(f, src + cut + 1u, max_w, l1, cap);
    return l1[0] != '\0' ? 2 : 1;
}

/**
 * @brief Append @p src to a URL with bytes outside the unreserved set
 *        written as percent escapes. Return zero if the result does not fit.
 */
static inline int wnet_url_escape(char *dst, size_t cap, const char *src)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t n = strlen(dst);

    for (; *src != '\0'; src++) {
        unsigned char c = (unsigned char)*src;
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
            (c >= 'A' && c <= 'Z') || c == '-' || c == '_' || c == '.' ||
            c == '~') {
            if (n + 2u > cap) return 0;
            dst[n++] = (char)c;
        } else {
            if (n + 4u > cap) return 0;
            dst[n++] = '%';
            dst[n++] = hex[c >> 4];
            dst[n++] = hex[c & 15u];
        }
    }
    dst[n] = '\0';
    return 1;
}

/*---------------------------------------------------------------------------*/
/* PLACES                                                                    */
/*---------------------------------------------------------------------------*/

/**
 * @brief Take coordinates written as "latitude,longitude". Return zero if
 *        the place is not written that way.
 */
static inline int wnet_place_coords(const char *place, float *lat, float *lon)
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
 * @brief Write the address of the Open-Meteo search for a place by name.
 *        Return zero if it does not fit.
 */
static inline int wnet_place_url(char *url, size_t cap, const char *place)
{
    int n = snprintf(url, cap,
                     "https://geocoding-api.open-meteo.com/v1/search"
                     "?count=1&language=en&format=json&name=");

    return n > 0 && (size_t)n < cap && wnet_url_escape(url, cap, place);
}

/**
 * @brief Take the coordinates and the name, with its country code, of the
 *        first search result. Return zero if there is none. @p place names
 *        a result that carries no name.
 */
static inline int wnet_place_result(const char *body, const char *place,
                                    float *lat, float *lon, char *name,
                                    size_t cap)
{
    const char *res = wnet_json_find(body, "results");
    char found[32], cc[8];

    if (!res || !wnet_json_float(res, "latitude", lat) ||
        !wnet_json_float(res, "longitude", lon)) {
        return 0;
    }
    if (!wnet_json_str(res, "name", found, sizeof found)) {
        wsdk_copy(found, sizeof found, place);
    }
    if (wnet_json_str(res, "country_code", cc, sizeof cc) && cc[0] != '\0') {
        snprintf(name, cap, "%s, %s", found, cc);
    } else {
        snprintf(name, cap, "%s", found);
    }
    return 1;
}

/*---------------------------------------------------------------------------*/
/* CARD                                                                      */
/*---------------------------------------------------------------------------*/

/** @brief Place the banner, refresh button, caption line and body. */
static inline wnet_frame_t wnet_frame(tiku_rect_t r)
{
    wnet_frame_t l;

    l.card = (tiku_rect_t){ r.x + WNET_PAD, r.y + 7, r.w - 2 * WNET_PAD,
                            r.h - 14 };
    l.banner = (tiku_rect_t){ l.card.x, l.card.y, l.card.w, WNET_BANNER_H };
    l.sync_btn = (tiku_rect_t){ l.banner.x + l.banner.w - 6 - WSDK_ICON_W,
                                l.banner.y + 6, WSDK_ICON_W, 26 };
    l.sub = (tiku_rect_t){ l.card.x + 10, l.banner.y + l.banner.h + 1,
                           l.card.w - 20, WNET_SUB_H };
    l.body = (tiku_rect_t){ l.card.x, l.sub.y + l.sub.h, l.card.w,
                            l.card.y + l.card.h - (l.sub.y + l.sub.h) };
    return l;
}

/** @brief Return the ink for accent-coloured text on the card. */
static inline tiku_rgb_t wnet_accent_ink(tiku_rgb_t accent)
{
    return wsdk_is_dark() ? tiku_rgb_mix(accent, 0xffffff, 110u) : accent;
}

/** @brief Return the colour of the rules that separate rows of the card. */
static inline tiku_rgb_t wnet_rule(void)
{
    return tiku_rgb_mix(TIKU_C_DOC, tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2),
                        130u);
}

/**
 * @brief Draw the panel, the card, the banner with its title, an optional
 *        badge and the refresh button, and the caption line with @p caption
 *        on the left and @p status on the right.
 */
static inline void wnet_paint_frame(tiku_surface_t *s, const wnet_frame_t *l,
                                    tiku_rect_t bounds, const char *title,
                                    const char *badge, tiku_rgb_t accent,
                                    const char *caption, const char *status,
                                    int sync_pressed)
{
    const tiku_font_t *sf = wsdk_small_font();
    const tiku_font_t *bold = tiku_font_bold();
    tiku_rgb_t border = tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2);
    tiku_rgb_t card_bg = TIKU_C_DOC;
    tiku_rgb_t quiet = tiku_dim(TIKU_C_TEXT, card_bg);
    int title_w = tiku_text_width(bold, title);
    int status_w = status ? tiku_text_width(sf, status) : 0;
    int sub_y = l->sub.y + (l->sub.h - sf->height) / 2 + sf->ascent;
    char fitted[72];

    tiku_ui_panel(s, bounds);
    tiku_fill_round(s, l->card, 6, TIKU_CORNER_ALL, card_bg);
    tiku_fill_round(s, l->banner, 6, TIKU_CORNER_TOP,
                    tiku_rgb_mix(card_bg, accent, 48u));
    tiku_hline(s, l->card.x + 1, l->banner.y + l->banner.h, l->card.w - 2,
               tiku_rgb_mix(border, accent, 60u));
    tiku_frame_round(s, l->card, 6, TIKU_CORNER_ALL, border);

    tiku_text(s, bold, l->banner.x + 10,
              l->banner.y + (l->banner.h - bold->height) / 2 + bold->ascent,
              title, TIKU_C_TEXT);
    if (badge && badge[0] != '\0') {
        int bw = tiku_text_width(sf, badge) + 12;
        tiku_rect_t pill = { l->banner.x + 16 + title_w,
                             l->banner.y + (l->banner.h - 18) / 2, bw, 18 };
        if (pill.x + pill.w < l->sync_btn.x - 6) {
            tiku_fill_round(s, pill, 4, TIKU_CORNER_ALL, accent);
            tiku_text_centered(s, sf, pill, badge, TIKU_C_SELTEXT);
        }
    }
    tiku_ui_symbol_button(s, l->sync_btn, TIKU_SYMBOL_REFRESH,
                          sync_pressed ? TIKU_S_PRESSED : 0u);

    if (status && status[0] != '\0') {
        tiku_text(s, sf, l->sub.x + l->sub.w - status_w, sub_y, status, quiet);
    }
    if (caption && caption[0] != '\0') {
        wsdk_fit_text(sf, caption, l->sub.w - status_w - 8, fitted,
                      sizeof fitted);
        tiku_text(s, sf, l->sub.x, sub_y, fitted, TIKU_C_TEXT);
    }
    tiku_hline(s, l->sub.x, l->sub.y + l->sub.h - 1, l->sub.w, wnet_rule());
}

/**
 * @brief Track a press on the refresh button. Return 1 when a press is
 *        released on the button.
 */
static inline int wnet_sync_event(const wnet_frame_t *l, const tiku_event_t *ev,
                                  uint8_t *pressed, wsdk_win_t *win)
{
    if (ev->type == TIKU_EVENT_POINTER_DOWN && ev->button == 1u &&
        wsdk_icon_hit(l->sync_btn, ev->x, ev->y)) {
        *pressed = 1u;
        wsdk_redraw(win);
        return 0;
    }
    if (ev->type == TIKU_EVENT_POINTER_UP && *pressed) {
        *pressed = 0u;
        wsdk_redraw(win);
        return wsdk_icon_hit(l->sync_btn, ev->x, ev->y);
    }
    if (ev->type == TIKU_EVENT_DEACTIVATED && *pressed) {
        *pressed = 0u;
        wsdk_redraw(win);
    }
    return 0;
}

/** @brief Draw a rounded label with ink @p fg on ground @p bg. */
static inline void wnet_pill(tiku_surface_t *s, tiku_rect_t r,
                             const char *label, tiku_rgb_t bg, tiku_rgb_t fg)
{
    tiku_fill_round(s, r, 4, TIKU_CORNER_ALL, bg);
    tiku_text_centered(s, wsdk_small_font(), r, label, fg);
}

#endif /* SURFACE_WIDGET_NET_H_ */
