/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * flights_route.h - Airline and route of a flight for the Flights widget
 *
 * Names the airline of a callsign, and reads the airports of its route from
 * the standing data that adsb.lol serves, one file per callsign.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef SURFACE_WIDGET_FLIGHTS_ROUTE_H_
#define SURFACE_WIDGET_FLIGHTS_ROUTE_H_

/*---------------------------------------------------------------------------*/
/* INCLUDES                                                                  */
/*---------------------------------------------------------------------------*/

#include "flights_airlines.h"
#include "widget_net.h"

/*---------------------------------------------------------------------------*/
/* CONSTANTS AND MACROS                                                      */
/*---------------------------------------------------------------------------*/

#define FL_ROUTE_URL      "https://vrs-standing-data.adsb.lol/routes"
#define FL_ROUTES         64       /**< Routes kept */
#define FL_ROUTE_AGE      3600u    /**< Schedule units that a route is used */
#define FL_ROUTE_STOPS    12       /**< Most airports read of one route */
#define FL_EARTH_NM       3440.1f  /**< Mean radius of the Earth */

/*---------------------------------------------------------------------------*/
/* TYPES                                                                     */
/*---------------------------------------------------------------------------*/

/** @brief A position on the Earth, as a vector of length one. */
typedef struct {
    float x, y, z;
} fl_spot_t;

/** @brief Where a flight comes from and goes to. */
typedef struct {
    char      flight[9];   /**< Callsign, empty in an unused entry */
    char      from[40];    /**< City, empty if the route is not known */
    char      to[40];
    uint32_t  read;        /**< Schedule units when the reply came */
    fl_spot_t start;       /**< Airports of the two cities */
    fl_spot_t end;
} fl_route_t;

/*---------------------------------------------------------------------------*/
/* CALLSIGNS                                                                 */
/*---------------------------------------------------------------------------*/

/**
 * @brief Return whether a callsign is an airline's: its code of three
 *        letters, a digit, and then digits and letters.
 */
static inline int fl_is_airline(const char *flight)
{
    for (int i = 0; i < 3; i++) {
        if (flight[i] < 'A' || flight[i] > 'Z') return 0;
    }
    if (flight[3] < '0' || flight[3] > '9') return 0;
    for (const char *p = flight + 4; *p != '\0'; p++) {
        if (!((*p >= '0' && *p <= '9') || (*p >= 'A' && *p <= 'Z'))) return 0;
    }
    return 1;
}

/** @brief Write the airline of a callsign. Return zero if it is not listed. */
static inline int fl_airline(const char *flight, char *out, size_t cap)
{
    const char *p = fl_airlines;

    out[0] = '\0';
    if (!fl_is_airline(flight)) return 0;
    while (*p != '\0') {
        const char *end = strchr(p, '\n');

        if (memcmp(p, flight, 3u) == 0) {
            snprintf(out, cap, "%.*s", (int)(end - p - 3), p + 3);
            return 1;
        }
        p = end + 1;
    }
    return 0;
}

/** @brief Write the address of a callsign's route. */
static inline void fl_route_url(const char *flight, char *url, size_t cap)
{
    snprintf(url, cap, FL_ROUTE_URL "/%.2s/%s.json", flight, flight);
}

/*---------------------------------------------------------------------------*/
/* DISTANCE                                                                  */
/*---------------------------------------------------------------------------*/

/** @brief Return the position of a latitude and longitude in degrees. */
static inline fl_spot_t fl_spot(float lat, float lon)
{
    float up = lat * (WSDK_PI / 180.0f), turn = lon * (WSDK_PI / 180.0f);
    float c = cosf(up);

    return (fl_spot_t){ c * cosf(turn), c * sinf(turn), sinf(up) };
}

/** @brief Return the square root of a number from 0 to 4. */
static inline float fl_root(float v)
{
    float r = v > 1.0f ? v : 1.0f;

    if (v <= 0.0f) return 0.0f;
    for (int i = 0; i < 24; i++) {
        float next = 0.5f * (r + v / r);
        if (next >= r) break;
        r = next;
    }
    return r;
}

/** @brief Return the nautical miles between two positions on the ground. */
static inline float fl_between(fl_spot_t a, fl_spot_t b)
{
    float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    float half = 0.5f * fl_root(x * x + y * y + z * z), t2, sum;
    float turns = 2.0f;

    if (half > 1.0f) half = 1.0f;
    /* The arc sine of half the chord: halve the angle until the series of
     * the arc sine is exact enough. */
    while (half > 0.2f) {
        half = half / fl_root(2.0f + 2.0f * fl_root(1.0f - half * half));
        turns *= 2.0f;
    }
    t2 = half * half;
    sum = half * (1.0f + t2 * (1.0f / 6.0f + t2 * (0.075f + t2 * 0.0446f)));
    return FL_EARTH_NM * turns * sum;
}

/*---------------------------------------------------------------------------*/
/* ROUTE                                                                     */
/*---------------------------------------------------------------------------*/

/** @brief Return the value of a hexadecimal digit, or -1. */
static inline int fl_hex(char c)
{
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/**
 * @brief Copy a JSON string as UTF-8, with its \\u escapes as letters. A text
 *        that is too long is cut between two letters.
 */
static inline void fl_json_text(const char *p, char *out, size_t cap)
{
    size_t n = 0u;

    out[0] = '\0';
    if (!p || *p++ != '"') return;
    while (*p != '\0' && *p != '"') {
        unsigned code = (unsigned char)*p++, len = 1u;
        char put[3];

        if (code == '\\' && *p == 'u') {
            code = 0u;
            p++;
            for (int i = 0; i < 4 && fl_hex(*p) >= 0; i++) {
                code = code << 4 | (unsigned)fl_hex(*p++);
            }
            if (code < 32u || (code >= 0xd800u && code < 0xe000u)) code = '?';
        } else if (code == '\\') {
            if (*p == '\0') return;
            code = (unsigned char)*p++;
        } else if (code >= 0xc0u) {
            len = code >= 0xf0u ? 4u : code >= 0xe0u ? 3u : 2u;
            for (unsigned i = 1u; i < len; i++) {
                if (((unsigned char)p[i - 1u] & 0xc0u) != 0x80u) return;
            }
            if (n + len >= cap) return;
            memcpy(out + n, p - 1, len);
            p += len - 1u;
            n += len;
            out[n] = '\0';
            continue;
        }
        if (code < 0x80u) {
            put[0] = (char)code;
        } else if (code < 0x800u) {
            len = 2u;
            put[0] = (char)(0xc0u | code >> 6);
            put[1] = (char)(0x80u | (code & 63u));
        } else {
            len = 3u;
            put[0] = (char)(0xe0u | code >> 12);
            put[1] = (char)(0x80u | (code >> 6 & 63u));
            put[2] = (char)(0x80u | (code & 63u));
        }
        if (n + len >= cap) return;
        memcpy(out + n, put, len);
        n += len;
        out[n] = '\0';
    }
}

/** @brief Read one airport's city and position from its JSON object. */
static inline int fl_airport(const char *at, const char *end, char *city,
                             size_t cap, fl_spot_t *spot)
{
    const char *name = wnet_json_find(at, "location");
    const char *up = wnet_json_find(at, "lat");
    const char *right = wnet_json_find(at, "lon");
    float lat, lon;

    if (!name || !up || !right || name > end || up > end || right > end ||
        !wnet_parse_float(up, &lat, NULL) ||
        !wnet_parse_float(right, &lon, NULL)) {
        return 0;
    }
    fl_json_text(name, city, cap);
    *spot = fl_spot(lat, lon);
    return city[0] != '\0';
}

/**
 * @brief Read the leg of a route that an aircraft at @p lat, @p lon is on:
 *        the one with the least detour, and of two alike the one whose end
 *        lies ahead on @p track, if that is not negative.
 *
 * Return zero, with both cities empty, if there is no leg, or if going by the
 * aircraft adds more than 100 nautical miles and three tenths to the best one:
 * the callsign then flies another route than the file has.
 */
static inline int fl_route_read(const char *body, float lat, float lon,
                                float track, fl_route_t *route)
{
    const char *p = wnet_json_find(body, "_airports");
    fl_spot_t here = fl_spot(lat, lon), ahead = here, last = here;
    char city[2][sizeof route->from] = { "", "" };
    float best = 0.0f;
    int found = 0;

    route->from[0] = route->to[0] = '\0';
    if (track >= 0.0f) {
        float turn = track * (WSDK_PI / 180.0f);
        float wide = cosf(lat * (WSDK_PI / 180.0f));

        if (wide < 0.01f) wide = 0.01f;
        ahead = fl_spot(lat + 0.1f * cosf(turn),
                        lon + 0.1f * sinf(turn) / wide);
    }
    for (int i = 0; p && i < FL_ROUTE_STOPS; i++) {
        const char *end;
        fl_spot_t spot;

        while (*p != '\0' && *p != '{' && *p != ']') p++;
        end = *p == '{' ? strchr(p, '}') : NULL;
        if (!end || !fl_airport(p, end, city[i & 1], sizeof city[0], &spot)) {
            break;
        }
        p = end;
        if (i > 0) {
            float leg = fl_between(last, spot);
            float left = fl_between(here, spot);
            float more = fl_between(last, here) + left - leg;

            /* Away from the end counts as one more mile. */
            if (fl_between(ahead, spot) > left) more += 1.0f;
            if (more <= 101.0f + 0.3f * leg && (!found || more < best)) {
                best = more;
                found = 1;
                memcpy(route->from, city[(i - 1) & 1], sizeof route->from);
                memcpy(route->to, city[i & 1], sizeof route->to);
                route->start = last;
                route->end = spot;
            }
        }
        last = spot;
    }
    return found;
}

/** @brief Return the kept route of a callsign, or NULL. */
static inline const fl_route_t *fl_route_find(const fl_route_t *routes,
                                              const char *flight)
{
    for (int i = 0; i < FL_ROUTES; i++) {
        if (routes[i].flight[0] && strcmp(routes[i].flight, flight) == 0) {
            return &routes[i];
        }
    }
    return NULL;
}

/** @brief Keep a route in place of its callsign's last one or the oldest. */
static inline void fl_route_keep(fl_route_t *routes, const fl_route_t *route)
{
    int at = 0;

    for (int i = 0; i < FL_ROUTES; i++) {
        if (strcmp(routes[i].flight, route->flight) == 0) {
            at = i;
            break;
        }
        if (routes[at].flight[0] &&
            (!routes[i].flight[0] ||
             (int32_t)(routes[i].read - routes[at].read) < 0)) {
            at = i;
        }
    }
    routes[at] = *route;
}

#endif /* SURFACE_WIDGET_FLIGHTS_ROUTE_H_ */
