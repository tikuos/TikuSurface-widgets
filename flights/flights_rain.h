/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * flights_rain.h - Rain radar image under the map of the Flights widget
 *
 * Finds RainViewer's newest radar frame, turns the colours of its image back
 * into echo strengths and samples them at the scale of the map.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef SURFACE_WIDGET_FLIGHTS_RAIN_H_
#define SURFACE_WIDGET_FLIGHTS_RAIN_H_

/*---------------------------------------------------------------------------*/
/* INCLUDES                                                                  */
/*---------------------------------------------------------------------------*/

#include "widget_net.h"

/*---------------------------------------------------------------------------*/
/* CONSTANTS AND MACROS                                                      */
/*---------------------------------------------------------------------------*/

#define FL_RAIN_INDEX     "https://api.rainviewer.com/public/weather-maps.json"
#define FL_RAIN_PX        256       /**< Width and height of the image */
#define FL_RAIN_ZOOM_MAX  7         /**< Largest zoom that the service has */
#define FL_RAIN_LAT_MAX   80.0f     /**< Farthest latitude that is requested */
#define FL_RAIN_CLASSES   4         /**< Strengths drawn */
#define FL_RAIN_LOWEST    (-10)     /**< dBZ of the first colour */

/*---------------------------------------------------------------------------*/
/* TYPES                                                                     */
/*---------------------------------------------------------------------------*/

/** @brief Echo strengths of an image in Web Mercator projection. */
typedef struct {
    float   lat;      /**< Centre of the image */
    float   lon;
    int     zoom;     /**< Zero if there is no image */
    uint8_t level[FL_RAIN_PX * FL_RAIN_PX];   /**< See fl_rain_level() */
    uint8_t wet[FL_RAIN_PX];                  /**< Rows with a level above 0 */
} fl_rain_t;

/*---------------------------------------------------------------------------*/
/* ECHO STRENGTH                                                             */
/*---------------------------------------------------------------------------*/

/**
 * @brief Return the level of a colour: one for -10 dBZ, one more per dBZ up
 *        to 65 dBZ, or zero for a colour that the service does not use.
 *
 * The colours are the service's scheme 2, "Universal Blue", from -10 dBZ.
 */
static inline uint8_t fl_rain_level(uint32_t rgb)
{
    static const uint32_t scheme[] = {
        0x636159, 0x66635a, 0x69665c, 0x6c685d, 0x6f6b5f, 0x726e61,
        0x757062, 0x787364, 0x7c7565, 0x7f7867, 0x827b69, 0x857d6a,
        0x88806c, 0x8b826d, 0x8e856f, 0x928871, 0x9e9375, 0xaa9e79,
        0xb6a97e, 0xc2b482, 0xcec087, 0xd2c48b, 0xd6c88f, 0xdacc93,
        0xded097, 0x88ddee, 0x6cd1eb, 0x51c5e8, 0x36bae5, 0x1baee2,
        0x00a3e0, 0x009ad5, 0x0091ca, 0x0088bf, 0x007fb4, 0x0077aa,
        0x0070a3, 0x00699c, 0x006295, 0x005b8e, 0x005588, 0x005180,
        0x004e78, 0x004a70, 0x004768, 0xffee00, 0xffe000, 0xffd200,
        0xffc500, 0xffb700, 0xffaa00, 0xff9f00, 0xff9500, 0xff8b00,
        0xff8100, 0xff4400, 0xf23600, 0xe62800, 0xd91b00, 0xcd0d00,
        0xc10000, 0xa80000, 0x8f0000, 0x760000, 0x5d0000, 0xffaaff,
        0xff9fff, 0xff95ff, 0xff8bff, 0xff81ff, 0xff77ff, 0xff6cff,
        0xff62ff, 0xff58ff, 0xff4eff, 0xffffff
    };

    for (unsigned i = 0u; i < sizeof scheme / sizeof scheme[0]; i++) {
        if (scheme[i] == rgb) return (uint8_t)(i + 1u);
    }
    return 0u;
}

/**
 * @brief Return the strength drawn for a level: 1 from 15 dBZ, 2 from 25,
 *        3 from 35 and 4 from 45, or zero below 15 dBZ.
 */
static inline unsigned fl_rain_class(unsigned level)
{
    unsigned first = 15u - FL_RAIN_LOWEST + 1u;

    if (level < first) return 0u;
    level = (level - first) / 10u + 1u;
    return level < FL_RAIN_CLASSES ? level : FL_RAIN_CLASSES;
}

/** @brief Convert the pixels of an image, 0xAARRGGBB, into levels. */
static inline void fl_rain_convert(fl_rain_t *r, const uint32_t *px)
{
    uint32_t last = 0u;
    uint8_t level = 0u;

    memset(r->wet, 0, sizeof r->wet);
    for (unsigned i = 0u; i < FL_RAIN_PX * FL_RAIN_PX; i++) {
        if (px[i] != last) {
            last = px[i];
            level = (last >> 24) == 0u ? 0u : fl_rain_level(last & 0xffffffu);
        }
        r->level[i] = level;
        r->wet[i / FL_RAIN_PX] |= level;
    }
}

/*---------------------------------------------------------------------------*/
/* FRAME INDEX                                                               */
/*---------------------------------------------------------------------------*/

/** @brief Return the whole number that starts at @p p, or zero. */
static inline uint32_t fl_rain_seconds(const char *p)
{
    uint32_t v = 0u;

    while (p && *p >= '0' && *p <= '9') v = v * 10u + (uint32_t)(*p++ - '0');
    return v;
}

/** @brief Return whether @p s has only letters, digits and bytes of @p more. */
static inline int fl_rain_plain(const char *s, const char *more)
{
    for (; *s != '\0'; s++) {
        int known = (*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') ||
                    (*s >= '0' && *s <= '9') || strchr(more, *s) != NULL;
        if (!known) return 0;
    }
    return 1;
}

/**
 * @brief Read the address of the newest past frame, without the image size
 *        that follows it, and the frame's age in seconds when the index was
 *        made. Return zero for an index that is cut short or names a host
 *        outside rainviewer.com.
 */
static inline int fl_rain_frame(const char *body, char *base, size_t cap,
                                uint32_t *age_s)
{
    static const char owner[] = ".rainviewer.com";
    char host[64], path[64];
    const char *past = wnet_json_find(body, "past");
    const char *end = past && *past == '[' ? strchr(past, ']') : NULL;
    const char *last = NULL;
    uint32_t made = fl_rain_seconds(wnet_json_find(body, "generated"));
    uint32_t time;
    size_t n;

    if (!end || !wnet_json_str(body, "host", host, sizeof host)) return 0;
    for (const char *p = past; (p = strchr(p, '{')) != NULL && p < end; p++) {
        last = p;
    }
    if (!last || !wnet_json_str(last, "path", path, sizeof path)) return 0;
    n = strlen(host);
    if (strncmp(host, "https://", 8u) != 0 || n < 8u + sizeof owner ||
        strcmp(host + n - (sizeof owner - 1u), owner) != 0 ||
        !fl_rain_plain(host + 8, ".-") || path[0] != '/' ||
        !fl_rain_plain(path, "/_-")) {
        return 0;
    }
    time = fl_rain_seconds(wnet_json_find(last, "time"));
    *age_s = made > time ? made - time : 0u;
    return snprintf(base, cap, "%s%s", host, path) < (int)cap;
}

/*---------------------------------------------------------------------------*/
/* PROJECTION                                                                */
/*---------------------------------------------------------------------------*/

/**
 * @brief Return the largest zoom whose image covers a map that reaches
 *        @p reach_nm to each side of its centre and no farther north or
 *        south, or zero if the latitude has no image.
 */
static inline int fl_rain_zoom(float lat, float reach_nm)
{
    /* The equator is 21600 nautical miles long. The map takes the scale of
     * longitude half way to the row, and the row nearest to a pole reaches
     * farthest. */
    float mean = (lat < 0.0f ? -lat : lat) + reach_nm / 120.0f;
    float half = 10800.0f * cosf(mean * (WSDK_PI / 180.0f));
    int zoom = 0;

    if (lat > FL_RAIN_LAT_MAX || lat < -FL_RAIN_LAT_MAX) return 0;
    while (zoom < FL_RAIN_ZOOM_MAX && half * 0.5f >= reach_nm * 1.03f) {
        half *= 0.5f;
        zoom++;
    }
    return zoom;
}

/**
 * @brief Return the level between four pixels, of which @p p is the first.
 *        @p fx and @p fy are the place between them, in 1/256.
 */
static inline uint8_t fl_rain_between(const uint8_t *p, int32_t fx, int32_t fy)
{
    int32_t top = p[0] * (256 - fx) + p[1] * fx;
    int32_t low = p[FL_RAIN_PX] * (256 - fx) + p[FL_RAIN_PX + 1] * fx;

    return (uint8_t)((top * (256 - fy) + low * fy + 32768) >> 16);
}

/**
 * @brief Sample the levels along one row of a map centred at @p lat,
 *        @p lon: @p count points from @p west to the east, @p step apart, at
 *        @p north of the centre, all in nautical miles.
 *
 * The map is flat, with the scale of longitude taken at the mean of the
 * row's latitude and the centre's. The image's scale of latitude is expanded
 * to the second order around the centre of the image.
 */
static inline void fl_rain_row(const fl_rain_t *r, float lat, float lon,
                               float north, float west, float step, int count,
                               uint8_t *out)
{
    float rad = WSDK_PI / 180.0f;
    float row = lat + north / 60.0f;
    float per_deg = (float)(FL_RAIN_PX << r->zoom) / 360.0f;
    float per_nm = per_deg / (60.0f * cosf(0.5f * (row + lat) * rad));
    float c = cosf(r->lat * rad), t = sinf(r->lat * rad) / c;
    float d = (row - r->lat) * rad;
    float up = d * (1.0f + d * 0.5f * t);
    float x = 0.5f * FL_RAIN_PX - 0.5f + (lon - r->lon) * per_deg + west * per_nm;
    float y = 0.5f * FL_RAIN_PX - 0.5f - up / (c * rad) * per_deg;
    int line = y >= 0.0f && y < (float)(FL_RAIN_PX - 1) ? (int)y : -1;
    int32_t u = (int32_t)(x * 65536.0f);
    int32_t by = (int32_t)(step * per_nm * 65536.0f + 0.5f);
    int32_t fy = (int32_t)((y - (float)line) * 256.0f);

    memset(out, 0, (size_t)count);
    if (line < 0 || (r->wet[line] | r->wet[line + 1]) == 0u) return;
    for (int i = 0; i < count; i++, u += by) {
        const uint8_t *p;

        if (u < 0 || u >> 16 >= FL_RAIN_PX - 1) continue;
        p = r->level + line * FL_RAIN_PX + (u >> 16);
        if ((p[0] | p[1] | p[FL_RAIN_PX] | p[FL_RAIN_PX + 1]) != 0u) {
            out[i] = fl_rain_between(p, (u >> 8) & 255, fy);
        }
    }
}

#endif /* SURFACE_WIDGET_FLIGHTS_RAIN_H_ */
