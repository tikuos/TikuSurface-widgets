/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * flights_map.h - Street map under the aircraft of the Flights widget
 *
 * Chooses the OpenStreetMap tiles that cover the view, samples them at its
 * scale in eight colours, and packs a finished view for the settings store.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef SURFACE_WIDGET_FLIGHTS_MAP_H_
#define SURFACE_WIDGET_FLIGHTS_MAP_H_

/*---------------------------------------------------------------------------*/
/* INCLUDES                                                                  */
/*---------------------------------------------------------------------------*/

#include "widget_net.h"

/*---------------------------------------------------------------------------*/
/* CONSTANTS AND MACROS                                                      */
/*---------------------------------------------------------------------------*/

#define FL_MAP_W         439      /**< Size of the view, in pixels */
#define FL_MAP_H         355
#define FL_TILE_PX       256      /**< Width and height of a tile */
#define FL_TILE_LEAST    0.69f    /**< Least tile pixels per view pixel */
#define FL_TILE_ZOOM_MAX 16
#define FL_MAP_LAT_MAX   80.0f    /**< Farthest latitude that has a map */
#define FL_MAP_COLOURS   8

/** @brief A pixel of the view: a colour, whether it is known, and rain. */
#define FL_MAP_COLOUR    0x07u
#define FL_MAP_KNOWN     0x08u
#define FL_MAP_RAIN      4        /**< Shift of the rain strength */

/*---------------------------------------------------------------------------*/
/* TYPES                                                                     */
/*---------------------------------------------------------------------------*/

/** @brief A view on the tiles of one zoom, in pixels of those tiles. */
typedef struct {
    float   lat;       /**< Centre of the view */
    float   step;      /**< Nautical miles per pixel of the view */
    int     zoom;      /**< Zero if the view has no map */
    int32_t tile_x;    /**< Tile that holds the centre */
    int32_t tile_y;
    float   x;         /**< Position of the centre in that tile */
    float   y;
} fl_view_t;

/** @brief Tiles that a view touches, counted from the centre's tile. */
typedef struct {
    int left, top, columns, rows;
} fl_tiles_t;

/*---------------------------------------------------------------------------*/
/* GEOMETRY                                                                  */
/*---------------------------------------------------------------------------*/

/** @brief Return the Web Mercator height of a latitude, in radians. */
static inline float fl_mercator(float lat)
{
    float s = sinf(lat * (WSDK_PI / 180.0f));
    float q = (1.0f + s) / (1.0f - s), t, t2;
    int halves = 0;

    /* Half the natural logarithm of q, from its powers of two and the
     * series of the area tangent. */
    while (q > 1.4142136f) {
        q *= 0.5f;
        halves++;
    }
    while (q < 0.7071068f) {
        q *= 2.0f;
        halves--;
    }
    t = (q - 1.0f) / (q + 1.0f);
    t2 = t * t;
    t *= 1.0f + t2 * (1.0f / 3.0f + t2 * (0.2f + t2 * (1.0f / 7.0f)));
    return t + (float)halves * 0.34657359f;
}

/** @brief Return the largest whole number that is not above @p v. */
static inline int32_t fl_floor(float v)
{
    int32_t n = (int32_t)v;

    return (float)n > v ? n - 1 : n;
}

/**
 * @brief Set the view centred at @p lat, @p lon. Its zoom is the one with
 *        0.69 to 1.38 tile pixels per pixel of the view.
 */
static inline void fl_view_init(fl_view_t *v, float lat, float lon, float step)
{
    float per = step * (float)FL_TILE_PX /
                (360.0f * 60.0f * cosf(lat * (WSDK_PI / 180.0f)));
    float world = 1.0f, x, y;

    memset(v, 0, sizeof *v);
    v->lat = lat;
    v->step = step;
    if (!(lat >= -FL_MAP_LAT_MAX && lat <= FL_MAP_LAT_MAX)) return;
    do {
        v->zoom++;
        world *= 2.0f;
    } while (per * world < FL_TILE_LEAST && v->zoom < FL_TILE_ZOOM_MAX);
    x = (lon + 180.0f) / 360.0f * world;
    y = (0.5f - fl_mercator(lat) / (2.0f * WSDK_PI)) * world;
    v->tile_x = fl_floor(x);
    v->tile_y = fl_floor(y);
    v->x = (x - (float)v->tile_x) * FL_TILE_PX;
    v->y = (y - (float)v->tile_y) * FL_TILE_PX;
}

/**
 * @brief Find where a row of the view lies on the tiles: the position of its
 *        first pixel from the corner of the centre's tile, and the distance
 *        of its pixels. As for the rain, the view is flat, with the scale of
 *        longitude at the mean of the row's latitude and the centre's.
 */
static inline void fl_view_row(const fl_view_t *v, int row, float *x, float *y,
                               float *step)
{
    float world = (float)((uint32_t)FL_TILE_PX << v->zoom);
    float lat = v->lat + (float)(FL_MAP_H / 2 - row) * v->step / 60.0f;
    float mean = 0.5f * (lat + v->lat) * (WSDK_PI / 180.0f);

    *step = v->step * world / (360.0f * 60.0f * cosf(mean));
    *x = v->x - (float)(FL_MAP_W / 2) * *step;
    *y = v->y + (fl_mercator(v->lat) - fl_mercator(lat)) *
                    (world / (2.0f * WSDK_PI));
}

/** @brief Return the tiles that the view touches. */
static inline fl_tiles_t fl_view_tiles(const fl_view_t *v)
{
    float low = 0.0f, high = 0.0f, top = 0.0f, bottom = 0.0f;
    fl_tiles_t t;

    for (int row = 0; row < FL_MAP_H; row += FL_MAP_H - 1) {
        float x, y, step, end;

        fl_view_row(v, row, &x, &y, &step);
        end = x + (float)(FL_MAP_W - 1) * step;
        if (row == 0 || x < low) low = x;
        if (row == 0 || end > high) high = end;
        if (row == 0) top = y;
        bottom = y;
    }
    t.left = fl_floor(low / FL_TILE_PX);
    t.top = fl_floor(top / FL_TILE_PX);
    t.columns = fl_floor(high / FL_TILE_PX) - t.left + 1;
    t.rows = fl_floor(bottom / FL_TILE_PX) - t.top + 1;
    return t;
}

/**
 * @brief Return the number, from the top left, of the tile nearest to the
 *        centre whose bit in @p done is clear, or -1 if there is none.
 */
static inline int fl_view_next(const fl_view_t *v, uint32_t done)
{
    fl_tiles_t t = fl_view_tiles(v);
    float best = 0.0f;
    int next = -1;

    for (int i = 0; i < t.columns * t.rows && i < 32; i++) {
        int down = t.top + i / t.columns;
        float dx = ((float)(t.left + i % t.columns) + 0.5f) * FL_TILE_PX - v->x;
        float dy = ((float)down + 0.5f) * FL_TILE_PX - v->y;
        float away = dx * dx + dy * dy;

        if ((done >> i & 1u) != 0u || v->tile_y + down < 0 ||
            v->tile_y + down >= (int32_t)1 << v->zoom) {
            continue;
        }
        if (next < 0 || away < best) {
            best = away;
            next = i;
        }
    }
    return next;
}

/** @brief Write the address of a tile. Return zero if it does not fit. */
static inline int fl_tile_url(const fl_view_t *v, int number, const char *base,
                              char *url, size_t cap)
{
    fl_tiles_t t = fl_view_tiles(v);
    int32_t side = (int32_t)1 << v->zoom;
    int32_t x = v->tile_x + t.left + number % t.columns;
    int32_t y = v->tile_y + t.top + number / t.columns;
    int n = snprintf(url, cap, "%s/%d/%ld/%ld.png", base, v->zoom,
                     (long)((x + side) & (side - 1)), (long)y);

    return n > 0 && (size_t)n < cap;
}

/*---------------------------------------------------------------------------*/
/* COLOURS                                                                   */
/*---------------------------------------------------------------------------*/

/** @brief The colours of a view, as they are on the tiles. */
static inline uint32_t fl_map_rgb(unsigned colour)
{
    static const uint32_t rgb[FL_MAP_COLOURS] = {
        0x888484u,   /* names and lines */
        0xdd9993u,   /* main roads */
        0xadc7a4u,   /* woods */
        0xabd1ddu,   /* water */
        0xc9d4bdu,   /* grass */
        0xecc7a6u,   /* roads */
        0xdadcd4u,   /* built-up areas */
        0xefede5u    /* land */
    };

    return rgb[colour & FL_MAP_COLOUR];
}

/** @brief Return the colour of a view nearest to red, green and blue. */
static inline uint8_t fl_map_nearest(int r, int g, int b)
{
    int best = 1 << 30;
    uint8_t found = 0u;

    for (unsigned i = 0u; i < FL_MAP_COLOURS; i++) {
        uint32_t c = fl_map_rgb(i);
        int dr = r - (int)(c >> 16), dg = g - (int)(c >> 8 & 255u);
        int db = b - (int)(c & 255u);
        int away = dr * dr + dg * dg + db * db;

        if (away < best) {
            best = away;
            found = (uint8_t)i;
        }
    }
    return found;
}

/**
 * @brief Add a tile's colours, between its pixels, to @p sum. The position
 *        is in 1/256 of a pixel; one past the edge has the edge's colour.
 */
static inline void fl_tile_add(const uint32_t *px, int32_t u, int32_t v,
                               int32_t sum[3])
{
    int32_t last = (FL_TILE_PX - 1) * 256;
    int32_t x, y, fx, fy;

    u = u < 0 ? 0 : u > last - 1 ? last - 1 : u;
    v = v < 0 ? 0 : v > last - 1 ? last - 1 : v;
    x = u >> 8;
    y = v >> 8;
    fx = u & 255;
    fy = v & 255;
    px += y * FL_TILE_PX + x;
    for (int i = 0; i < 3; i++) {
        int shift = 16 - 8 * i;
        int32_t a = (int32_t)(px[0] >> shift & 255u);
        int32_t b = (int32_t)(px[1] >> shift & 255u);
        int32_t c = (int32_t)(px[FL_TILE_PX] >> shift & 255u);
        int32_t d = (int32_t)(px[FL_TILE_PX + 1] >> shift & 255u);

        sum[i] += ((a * (256 - fx) + b * fx) * (256 - fy) +
                   (c * (256 - fx) + d * fx) * fy) >> 16;
    }
}

/**
 * @brief Sample one tile of @p px into the pixels of @p map that lie on it,
 *        each as the mean of four points.
 */
static inline void fl_view_take(const fl_view_t *v, int number,
                                const uint32_t *px, uint8_t *map)
{
    fl_tiles_t t = fl_view_tiles(v);
    float left = (float)((t.left + number % t.columns) * FL_TILE_PX);
    float top = (float)((t.top + number / t.columns) * FL_TILE_PX);

    for (int row = 0; row < FL_MAP_H; row++, map += FL_MAP_W) {
        float x, y, step;
        int32_t quarter;

        fl_view_row(v, row, &x, &y, &step);
        x -= left;
        y -= top;
        if (y < 0.0f || y >= (float)FL_TILE_PX) continue;
        quarter = (int32_t)(step * 64.0f);
        for (int i = 0; i < FL_MAP_W; i++) {
            float at = x + (float)i * step;
            int32_t u, w, sum[3] = { 0, 0, 0 };

            if (at < 0.0f || at >= (float)FL_TILE_PX) continue;
            u = (int32_t)(at * 256.0f) - 128;
            w = (int32_t)(y * 256.0f) - 128;
            fl_tile_add(px, u - quarter, w - quarter, sum);
            fl_tile_add(px, u + quarter, w - quarter, sum);
            fl_tile_add(px, u - quarter, w + quarter, sum);
            fl_tile_add(px, u + quarter, w + quarter, sum);
            map[i] = (uint8_t)((map[i] & ~(FL_MAP_COLOUR | FL_MAP_KNOWN)) |
                               FL_MAP_KNOWN |
                               fl_map_nearest((sum[0] + 2) / 4, (sum[1] + 2) / 4,
                                              (sum[2] + 2) / 4));
        }
    }
}

/** @brief Clear the pixels of @p map outside the tiles set in @p done. */
static inline void fl_view_only(const fl_view_t *v, uint32_t done, uint8_t *map)
{
    fl_tiles_t t = fl_view_tiles(v);

    for (int row = 0; row < FL_MAP_H; row++, map += FL_MAP_W) {
        float x, y, step;
        int first;

        fl_view_row(v, row, &x, &y, &step);
        first = (fl_floor(y / FL_TILE_PX) - t.top) * t.columns - t.left;
        for (int i = 0; i < FL_MAP_W; i++) {
            float at = (x + (float)i * step) / FL_TILE_PX;
            int number = first + (int)fl_floor(at);

            if (number < 0 || number > 31 || (done >> number & 1u) == 0u) {
                map[i] = 0u;
            }
        }
    }
}

/**
 * @brief Add the bits @p keep of another view of the same centre to the
 *        pixels of @p out, row @p row of a view, that are not known. @p ratio
 *        is the distance of the pixels of @p out divided by that of @p from.
 *        Return the count of pixels that are still not known.
 */
static inline int fl_view_copy(const uint8_t *from, float ratio, int row,
                               uint8_t keep, uint8_t *out)
{
    int32_t by = (int32_t)(ratio * 65536.0f + 0.5f);
    int32_t y = FL_MAP_H / 2 + (((row - FL_MAP_H / 2) * by + 32768) >> 16);
    int32_t x = -(FL_MAP_W / 2) * by + 32768;
    int on = y >= 0 && y < FL_MAP_H, left = 0;

    for (int i = 0; i < FL_MAP_W; i++, x += by) {
        int32_t at = FL_MAP_W / 2 + (x >> 16);

        if ((out[i] & FL_MAP_KNOWN) != 0u) continue;
        if (on && at >= 0 && at < FL_MAP_W) {
            out[i] |= from[y * FL_MAP_W + at] & keep;
        }
        left += (out[i] & FL_MAP_KNOWN) == 0u;
    }
    return left;
}

/** @brief Fill what is not known of a view, without rain, from another one
 *         as fl_view_copy() does. Return the count of pixels still not known. */
static inline int fl_view_scale(const uint8_t *from, float ratio, uint8_t *map)
{
    int left = 0;

    for (int row = 0; row < FL_MAP_H; row++, map += FL_MAP_W) {
        left += fl_view_copy(from, ratio, row, FL_MAP_COLOUR | FL_MAP_KNOWN,
                             map);
    }
    return left;
}

/*---------------------------------------------------------------------------*/
/* PACKING                                                                   */
/*---------------------------------------------------------------------------*/

/**
 * @brief State of an arithmetic coder of the three bits of each colour. The
 *        chance of a bit is kept, in 1/4096, for the colours to the left and
 *        above and the bits before it.
 */
typedef struct {
    uint32_t low, high;
    uint16_t chance[FL_MAP_COLOURS * FL_MAP_COLOURS][FL_MAP_COLOURS];
} fl_coder_t;

/** @brief Start a coder with even chances. */
static inline void fl_coder_init(fl_coder_t *c)
{
    c->low = 0u;
    c->high = UINT32_MAX;
    for (unsigned i = 0u; i < FL_MAP_COLOURS * FL_MAP_COLOURS; i++) {
        for (unsigned k = 0u; k < FL_MAP_COLOURS; k++) c->chance[i][k] = 2048u;
    }
}

/** @brief Return the chances that apply to a pixel of the view. */
static inline uint16_t *fl_coder_at(fl_coder_t *c, const uint8_t *map, int at)
{
    unsigned west = at % FL_MAP_W != 0 ? map[at - 1] & FL_MAP_COLOUR : 0u;
    unsigned north = at >= FL_MAP_W ? map[at - FL_MAP_W] & FL_MAP_COLOUR : 0u;

    return c->chance[west + north * FL_MAP_COLOURS];
}

/** @brief Return the end of the part of the interval that stands for 1. */
static inline uint32_t fl_coder_split(const fl_coder_t *c, uint16_t chance)
{
    return c->low + ((c->high - c->low) >> 12) * chance;
}

/** @brief Take the part for @p bit and move its chance by a sixteenth. */
static inline void fl_coder_step(fl_coder_t *c, uint32_t split, unsigned bit,
                                 uint16_t *chance)
{
    if (bit) {
        c->high = split;
        *chance = (uint16_t)(*chance + ((4096u - *chance) >> 4));
    } else {
        c->low = split + 1u;
        *chance = (uint16_t)(*chance - (*chance >> 4));
    }
}

/**
 * @brief Pack the colours of a whole view into @p out. Return the count of
 *        bytes, or zero if they do not fit.
 */
static inline size_t fl_map_pack(const uint8_t *map, uint8_t *out, size_t cap)
{
    fl_coder_t c;
    size_t n = 0u;

    fl_coder_init(&c);
    for (int at = 0; at < FL_MAP_W * FL_MAP_H; at++) {
        uint16_t *chance = fl_coder_at(&c, map, at);
        unsigned node = 1u;

        for (int k = 2; k >= 0; k--) {
            unsigned bit = map[at] >> k & 1u;

            fl_coder_step(&c, fl_coder_split(&c, chance[node]), bit,
                          &chance[node]);
            node = node * 2u + bit;
            for (; ((c.low ^ c.high) >> 24) == 0u; c.low <<= 8) {
                if (n >= cap) return 0u;
                out[n++] = (uint8_t)(c.high >> 24);
                c.high = c.high << 8 | 255u;
            }
        }
    }
    for (int i = 0; i < 4; i++, c.low <<= 8) {
        if (n >= cap) return 0u;
        out[n++] = (uint8_t)(c.low >> 24);
    }
    return n;
}

/** @brief Unpack a view that fl_map_pack() has packed, without rain. Each
 *         pixel is known afterwards. */
static inline void fl_map_unpack(const uint8_t *in, size_t len, uint8_t *map)
{
    fl_coder_t c;
    uint32_t code = 0u;
    size_t n = 0u;

    fl_coder_init(&c);
    for (; n < 4u; n++) code = code << 8 | (n < len ? in[n] : 0u);
    for (int at = 0; at < FL_MAP_W * FL_MAP_H; at++) {
        uint16_t *chance = fl_coder_at(&c, map, at);
        unsigned node = 1u;

        while (node < FL_MAP_COLOURS) {
            uint32_t split = fl_coder_split(&c, chance[node]);
            unsigned bit = code <= split;

            fl_coder_step(&c, split, bit, &chance[node]);
            node = node * 2u + bit;
            for (; ((c.low ^ c.high) >> 24) == 0u; c.low <<= 8, n++) {
                code = code << 8 | (n < len ? in[n] : 0u);
                c.high = c.high << 8 | 255u;
            }
        }
        map[at] = (uint8_t)(FL_MAP_KNOWN | (node & FL_MAP_COLOUR));
    }
}

#endif /* SURFACE_WIDGET_FLIGHTS_MAP_H_ */
