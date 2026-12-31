/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * flights.h - Aircraft table, reply reader and state of the Flights widget
 *
 * Reads the aircraft list of an ADS-B service as its bytes arrive, keeps the
 * airborne aircraft nearest to one place and advances each position along
 * its reported track. The state also holds the rain radar image of the map.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef SURFACE_WIDGET_FLIGHTS_H_
#define SURFACE_WIDGET_FLIGHTS_H_

/*---------------------------------------------------------------------------*/
/* INCLUDES                                                                  */
/*---------------------------------------------------------------------------*/

#include "flights_map.h"
#include "flights_rain.h"
#include "flights_route.h"
#include "tiku_image.h"
#include "widget_net.h"

/*---------------------------------------------------------------------------*/
/* CONSTANTS AND MACROS                                                      */
/*---------------------------------------------------------------------------*/

#define FL_ROWS          256u     /**< Aircraft kept from one reply */
#define FL_RANGES        7
#define FL_BODY_CAP      4096u    /**< Bytes kept of a place search reply */
#define FL_NM_PER_DEG    60.0f    /**< Nautical miles per degree of latitude */
#define FL_PNG_CAP       131072u  /**< Largest image accepted, in bytes */
#define FL_RAIN_OLD      3420u    /**< Units after which a frame is not drawn */

/** @brief Longest time, in seconds, that a position is advanced. */
#define FL_COAST_S       300.0f
/** @brief Search for postcodes, if the setting names no other. */
#define FL_SEARCH        "https://nominatim.openstreetmap.org/search"
/** @brief Server of the map's tiles, if the setting names no other. */
#define FL_TILES         "https://tile.openstreetmap.org"

/** @brief Fields that an aircraft's report carried. */
#define FL_HAS_LAT       0x01u
#define FL_HAS_LON       0x02u
#define FL_HAS_ALT       0x04u    /**< Barometric altitude */
#define FL_HAS_SPEED     0x08u
#define FL_HAS_TRACK     0x10u
#define FL_HAS_CLIMB     0x20u    /**< Barometric rate */
#define FL_ON_GROUND     0x40u

/*---------------------------------------------------------------------------*/
/* TYPES                                                                     */
/*---------------------------------------------------------------------------*/

typedef enum {
    FL_SRC_LOL = 0,   /**< api.adsb.lol */
    FL_SRC_FI,        /**< opendata.adsb.fi */
    FL_SRC_URL,       /**< The aircraft.json of a receiver */
    FL_SRC_BAD        /**< The setting names none of these */
} fl_source_t;

/** @brief How the setting names the place. */
typedef enum {
    FL_PLACE_NAME = 0,
    FL_PLACE_CODE,    /**< A postcode and its country */
    FL_PLACE_BARE,    /**< A postcode without a country */
    FL_PLACE_POINT    /**< Coordinates */
} fl_place_t;

/** @brief What the open request asks for. */
typedef enum {
    FL_ASK_PLACE = 0,
    FL_ASK_AIRCRAFT,
    FL_ASK_FRAME,     /**< The index of the rain radar */
    FL_ASK_RAIN,      /**< The image of one radar frame */
    FL_ASK_TILE,      /**< One tile of the map */
    FL_ASK_ROUTE      /**< The airports of one flight */
} fl_ask_t;

/** @brief What the map shows of the sources that it is made from. */
typedef enum {
    FL_CREDIT_NONE = 0,   /**< A button */
    FL_CREDIT_LINE,       /**< The source of the map */
    FL_CREDIT_ALL         /**< A list of all */
} fl_credit_t;

/** @brief One aircraft, placed in nautical miles from the centre. */
typedef struct {
    char    hex[8];       /**< ICAO address, after "~" if it is not one */
    char    flight[9];    /**< Callsign, empty if unknown */
    char    reg[12];
    char    type[6];      /**< ICAO type designator */
    char    squawk[5];
    uint8_t has;          /**< FL_HAS_* */
    float   lat;
    float   lon;
    float   east;         /**< At the time of the position report */
    float   north;
    float   alt_ft;
    float   speed_kt;
    float   track;        /**< Degrees clockwise from north */
    float   climb;        /**< Feet per minute */
    float   age_s;        /**< Age of the position when the reply was sent */
} fl_air_t;

typedef struct {
    fl_air_t row[FL_ROWS];
    uint16_t count;
    uint8_t  more;        /**< Farther aircraft were left out */
} fl_table_t;

/** @brief Reader of the reply. Values outside the known fields are skipped. */
typedef struct {
    fl_table_t *out;
    float       lat;          /**< Centre of the table */
    float       lon;
    fl_air_t    air;          /**< Aircraft being read */
    char        key[14];
    char        val[24];
    uint8_t     key_len;
    uint8_t     val_len;
    uint8_t     depth;        /**< Open objects and arrays */
    uint8_t     list;         /**< Depth inside the aircraft list, or zero */
    uint8_t     in_value;     /**< A key's scalar value is being read */
    uint8_t     in_text;
    uint8_t     escaped;
    uint8_t     closed;       /**< The aircraft list has ended */
    uint8_t     bad;          /**< The nesting is not that of JSON */
} fl_reader_t;

#define FL_WHOLE UINT32_MAX   /**< Mark of a view that lacks no tile */

/** @brief A view, packed by fl_map_pack(). */
typedef struct {
    uint8_t *bytes;       /**< NULL if there is none */
    uint32_t len;
    uint32_t done;        /**< Bits of its tiles, or FL_WHOLE */
    uint32_t made;        /**< Time of its last tile, in seconds since 1970 */
} fl_packed_t;

/** @brief State of the widget's window. */
typedef struct {
    wnet_core_t core;
    char        setting[128];  /**< Place and source as saved by Settings */
    char        place[48];
    char        geo_for[48];   /**< Place the coordinates were resolved for */
    char        name[48];      /**< Name shown for the coordinates */
    char        url[128];      /**< Address of the receiver, for FL_SRC_URL */
    char        search[128];   /**< Address of the postcode search */
    char        tiles[128];    /**< Address of the tiles, empty for no map */
    uint8_t     source;        /**< fl_source_t */
    uint8_t     kind;          /**< fl_place_t */
    uint8_t     have_geo;
    uint8_t     have_air;
    uint8_t     not_found;     /**< The place search has no such place */
    uint8_t     answered;      /**< The postcode search is not asked again */
    uint8_t     limited;       /**< The service refused with status 429 */
    uint8_t     ask;           /**< fl_ask_t */
    uint8_t     range;         /**< Index of the range shown */
    uint8_t     live;          /**< Table shown; the other is read into */
    int8_t      pressed;       /**< Zoom button pressed, or -1 */
    uint8_t     map_pressed;   /**< 1, or 2 once two fingers were on it */
    float       pinch;         /**< Nautical miles that a pixel stands for while
                                *   two fingers set them, or zero */
    uint8_t     pinch_to;      /**< Range to show when the fingers lift */
    uint8_t     wider_for;     /**< Range that reaches as far as the pinch */
    uint8_t     wider_range;
    uint8_t    *wider;         /**< View of that range or another farther one,
                                *   for the edges of the map, or NULL */
    int64_t     tap_us;        /**< Time of the last tap of the map, or zero */
    int         tap_x;
    int         tap_y;
    int         asked_nm;      /**< Radius of the open request */
    int         loaded_nm;     /**< Radius of the table shown */
    float       lat;
    float       lon;
    uint32_t    started;       /**< Schedule units when a request last began */
    int64_t     now_us;        /**< Tick time that the drawing stands for */
    int64_t     loaded_us;     /**< Tick time when the table was loaded */
    int64_t     checked_us;    /**< Tick time of the last look for movement */
    uint32_t    drawn;         /**< Digest of the marks last drawn */
    char        chosen[8];     /**< Address of the tapped aircraft, or empty */
    size_t      body_len;
    char        body[FL_BODY_CAP];
    fl_reader_t reader;
    fl_table_t  table[2];

    wnet_sched_t rain_sched;
    char        frame[128];    /**< Address of the newest radar frame, or empty */
    char        frame_shown[128];  /**< Frame that the levels were read from */
    uint32_t    frame_made;    /**< Schedule units when the frame was made */
    uint32_t    shown_made;
    uint8_t     frame_known;   /**< Request the image, not the index, next */
    int         rain_zoom;     /**< Zoom of the open image request */
    uint8_t    *png;           /**< Body of the image request, or NULL */
    size_t      png_len;
    fl_rain_t   rain;
    uint32_t    rain_serial;   /**< Images converted since the window opened */
    uint32_t    rain_key;      /**< Digest of the image and range in the view */
    uint32_t    wet;           /**< Pixels of the view that show rain */

    wnet_sched_t map_sched;
    fl_view_t   view;
    float       view_lon;
    uint8_t     view_range;    /**< Range of the view, FL_RANGES for none */
    uint8_t     map_some;      /**< Part of the view has a map */
    uint8_t     map_ready;     /**< No tile is to be requested */
    uint8_t     map_refused;   /**< The server refused; Sync asks again */
    uint32_t    tiles_done;    /**< Bits of the tiles sampled */
    int         tile;          /**< Number of the tile requested */
    fl_packed_t packed[FL_RANGES];
    uint8_t    *left;          /**< View left before its last tile, or NULL */
    uint32_t    left_done;     /**< Bits of the tiles that it has */
    uint8_t     left_range;

    uint8_t     range_unsaved; /**< The settings file has another range */
    uint8_t     maps_unsaved;  /**< Bits of the ranges to write to the store */
    int64_t     settled_us;    /**< Tick time when requests go on after a zoom */

    wnet_sched_t route_sched;
    fl_route_t  route;         /**< Flight of the open route request */
    float       route_lat;     /**< Position of its aircraft */
    float       route_lon;
    float       route_track;   /**< Its track, or -1 if unknown */
    fl_route_t  routes[FL_ROUTES];

    uint8_t     wide;          /**< The window was last drawn expanded */
    uint8_t     grow_pressed;  /**< The button that expands it is pressed */
    uint16_t    listed;        /**< Aircraft in the list */
    uint8_t     order[FL_ROWS];  /**< Their rows in the table shown */
    uint8_t     row_pressed;   /**< The list is pressed, and not yet moved */
    uint8_t     dragging;      /**< The list follows the pointer */
    int         press_y;       /**< Where the press began */
    int         press_scroll;  /**< Scroll at that time */
    int         scroll;        /**< Pixels of the list above its window */
    int64_t     refused_us;    /**< Tick time until which "no room" shows */
    int64_t     listed_us;     /**< Tick time when the list was last drawn */

    uint8_t     credit;        /**< fl_credit_t */
    uint8_t     credited;      /**< The map's source has been shown */
    int64_t     credit_end;    /**< Tick time when the credit is folded */
    uint8_t     map[FL_MAP_W * FL_MAP_H];  /**< FL_MAP_* of each pixel */
} fl_app_t;

/*---------------------------------------------------------------------------*/
/* GEOMETRY                                                                  */
/*---------------------------------------------------------------------------*/

/** @brief Return the length of a vector, within 0.01 % of its value. */
static inline float fl_length(float east, float north)
{
    float a = east < 0.0f ? -east : east;
    float b = north < 0.0f ? -north : north;
    float big = a > b ? a : b;
    float sum = a * a + b * b;
    float r = big + 0.5f * (a > b ? b : a);

    if (big <= 0.0f) return 0.0f;
    r = 0.5f * (r + sum / r);
    return 0.5f * (r + sum / r);
}

/** @brief Return the nearest of the 16 compass points for a direction. */
static inline const char *fl_compass(float east, float north)
{
    static const char *const names[16] = {
        "N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
        "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"
    };
    float a = east < 0.0f ? -east : east;
    float b = north < 0.0f ? -north : north;
    float big = a > b ? a : b, small = a > b ? b : a;
    /* The bounds are the tangents of 11.25 and 33.75 degrees. */
    unsigned step = small < 0.1989f * big ? 0u
                  : small < 0.6682f * big ? 1u : 2u;
    unsigned at = a > b ? 4u - step : step;

    if (north < 0.0f) at = 8u - at;
    if (east < 0.0f) at = (16u - at) & 15u;
    return names[at];
}

/**
 * @brief Place an aircraft relative to the centre. The projection is flat,
 *        with the scale of longitude taken at the mean of both latitudes.
 */
static inline void fl_project(fl_air_t *a, float lat, float lon)
{
    float turn = a->lon - lon;
    float mean = 0.5f * (a->lat + lat) * (WSDK_PI / 180.0f);

    if (turn > 180.0f) turn -= 360.0f;
    if (turn < -180.0f) turn += 360.0f;
    a->east = turn * cosf(mean) * FL_NM_PER_DEG;
    a->north = (a->lat - lat) * FL_NM_PER_DEG;
}

/**
 * @brief Return the position @p since_s seconds after the reply, advanced
 *        from the report at the reported speed and track. A position older
 *        than FL_COAST_S stays where that time left it.
 */
static inline void fl_where(const fl_air_t *a, float since_s, float *east,
                            float *north)
{
    float t = a->age_s + since_s;

    *east = a->east;
    *north = a->north;
    if ((a->has & FL_HAS_SPEED) && (a->has & FL_HAS_TRACK)) {
        float turn = a->track * (WSDK_PI / 180.0f), run;
        if (t < 0.0f) t = 0.0f;
        if (t > FL_COAST_S) t = FL_COAST_S;
        run = a->speed_kt * t / 3600.0f;
        *east += run * sinf(turn);
        *north += run * cosf(turn);
    }
}

/*---------------------------------------------------------------------------*/
/* AIRCRAFT TABLE                                                            */
/*---------------------------------------------------------------------------*/

/** @brief Add an aircraft; in a full table it replaces the farthest one. */
static inline void fl_table_add(fl_table_t *t, const fl_air_t *a)
{
    float far = a->east * a->east + a->north * a->north;
    unsigned at = FL_ROWS;

    if (t->count < FL_ROWS) {
        t->row[t->count++] = *a;
        return;
    }
    t->more = 1u;
    for (unsigned i = 0u; i < FL_ROWS; i++) {
        const fl_air_t *b = &t->row[i];
        float d = b->east * b->east + b->north * b->north;
        if (d > far) {
            far = d;
            at = i;
        }
    }
    if (at < FL_ROWS) t->row[at] = *a;
}

/**
 * @brief Return whether an area that reaches @p reach_nm from the centre may
 *        hold more aircraft than the table has. The aircraft left out are
 *        farther than each one kept, so one kept beyond the reach rules that
 *        out.
 */
static inline int fl_table_short(const fl_table_t *t, float reach_nm)
{
    if (!t->more) return 0;
    for (unsigned i = 0u; i < t->count; i++) {
        if (fl_length(t->row[i].east, t->row[i].north) > reach_nm) return 0;
    }
    return 1;
}

/** @brief Return the aircraft with address @p hex, or NULL. */
static inline const fl_air_t *fl_table_find(const fl_table_t *t,
                                            const char *hex)
{
    if (hex[0] == '\0') return NULL;
    for (unsigned i = 0u; i < t->count; i++) {
        if (strcmp(t->row[i].hex, hex) == 0) return &t->row[i];
    }
    return NULL;
}

/*---------------------------------------------------------------------------*/
/* REPLY READER                                                              */
/*---------------------------------------------------------------------------*/

/** @brief Begin a reply whose aircraft go to @p out. */
static inline void fl_reader_init(fl_reader_t *r, fl_table_t *out, float lat,
                                  float lon)
{
    memset(r, 0, sizeof *r);
    out->count = 0u;
    out->more = 0u;
    r->out = out;
    r->lat = lat;
    r->lon = lon;
}

/** @brief Copy printable ASCII without trailing spaces. */
static inline void fl_copy_text(char *dst, size_t cap, const char *src)
{
    size_t n = 0u;

    while (*src != '\0' && n + 1u < cap) {
        dst[n++] = (*src >= ' ' && *src <= '~') ? *src : '?';
        src++;
    }
    while (n > 0u && dst[n - 1u] == ' ') n--;
    dst[n] = '\0';
}

/** @brief Store a number from @p low to @p high and mark its field. */
static inline void fl_take_number(fl_reader_t *r, float *field, uint8_t mark,
                                  float low, float high)
{
    float v;

    if (wnet_parse_float(r->val, &v, NULL) && v >= low && v <= high) {
        *field = v;
        r->air.has |= mark;
    }
}

/** @brief Take the value just read into the aircraft's record. */
static inline void fl_take_value(fl_reader_t *r)
{
    fl_air_t *a = &r->air;
    const char *k = r->key;

    r->val[r->val_len] = '\0';
    if (strcmp(k, "hex") == 0) fl_copy_text(a->hex, sizeof a->hex, r->val);
    else if (strcmp(k, "flight") == 0) {
        fl_copy_text(a->flight, sizeof a->flight, r->val);
    } else if (strcmp(k, "r") == 0) {
        fl_copy_text(a->reg, sizeof a->reg, r->val);
    } else if (strcmp(k, "t") == 0) {
        fl_copy_text(a->type, sizeof a->type, r->val);
    } else if (strcmp(k, "squawk") == 0) {
        fl_copy_text(a->squawk, sizeof a->squawk, r->val);
    } else if (strcmp(k, "lat") == 0) {
        fl_take_number(r, &a->lat, FL_HAS_LAT, -90.0f, 90.0f);
    } else if (strcmp(k, "lon") == 0) {
        fl_take_number(r, &a->lon, FL_HAS_LON, -180.0f, 180.0f);
    } else if (strcmp(k, "alt_baro") == 0) {
        if (strcmp(r->val, "ground") == 0) a->has |= FL_ON_GROUND;
        else fl_take_number(r, &a->alt_ft, FL_HAS_ALT, -9999.0f, 199999.0f);
    } else if (strcmp(k, "gs") == 0) {
        fl_take_number(r, &a->speed_kt, FL_HAS_SPEED, 0.0f, 4000.0f);
    } else if (strcmp(k, "track") == 0) {
        fl_take_number(r, &a->track, FL_HAS_TRACK, 0.0f, 360.0f);
    } else if (strcmp(k, "baro_rate") == 0) {
        fl_take_number(r, &a->climb, FL_HAS_CLIMB, -60000.0f, 60000.0f);
    } else if (strcmp(k, "seen_pos") == 0) {
        fl_take_number(r, &a->age_s, 0u, 0.0f, 86400.0f);
    }
}

/** @brief Add the aircraft just read if it is airborne and has a position. */
static inline void fl_take_aircraft(fl_reader_t *r)
{
    fl_air_t *a = &r->air;

    if (a->hex[0] == '\0' || !(a->has & FL_HAS_LAT) ||
        !(a->has & FL_HAS_LON) || (a->has & FL_ON_GROUND)) {
        return;
    }
    fl_project(a, r->lat, r->lon);
    fl_table_add(r->out, a);
}

/** @brief Read one byte outside a string. */
static inline void fl_read_mark(fl_reader_t *r, char c)
{
    int own = r->list != 0u && r->depth == r->list + 1u;

    if (c == '"') {
        r->in_text = 1u;
        if (r->in_value) r->val_len = 0u;
        else r->key_len = 0u;
    } else if (c == ':') {
        r->in_value = 1u;
        r->val_len = 0u;
    } else if (c == ',' || c == '}' || c == ']') {
        if (r->in_value && own) fl_take_value(r);
        r->in_value = 0u;
        if (c == ',') return;
        if (r->depth == 0u) {
            r->bad = 1u;
            return;
        }
        if (own) fl_take_aircraft(r);
        if (r->list != 0u && r->depth == r->list) {
            r->list = 0u;
            r->closed = 1u;
        }
        r->depth--;
    } else if (c == '{' || c == '[') {
        r->key[r->key_len] = '\0';
        if (c == '[' && r->depth == 1u && r->in_value && !r->closed &&
            (strcmp(r->key, "ac") == 0 || strcmp(r->key, "aircraft") == 0)) {
            r->list = 2u;
        }
        r->in_value = 0u;
        if (r->depth == 255u) {
            r->bad = 1u;
            return;
        }
        r->depth++;
        if (r->list != 0u && r->depth == r->list + 1u) {
            memset(&r->air, 0, sizeof r->air);
        }
    } else if (r->in_value && c > ' ' && r->val_len + 1u < sizeof r->val) {
        r->val[r->val_len++] = c;
    }
}

/**
 * @brief Read the next bytes of the reply, which may end at any place in
 *        the text. Return zero once the text is not JSON.
 *
 * Text that exceeds the key buffer matches no field, and a value is cut at
 * the size of the value buffer.
 */
static inline int fl_reader_feed(fl_reader_t *r, const uint8_t *data,
                                 size_t len)
{
    for (size_t i = 0u; i < len && !r->bad; i++) {
        char c = (char)data[i];

        if (!r->in_text) {
            fl_read_mark(r, c);
        } else if (!r->escaped && c == '\\') {
            r->escaped = 1u;
        } else if (!r->escaped && c == '"') {
            r->in_text = 0u;
            if (!r->in_value) r->key[r->key_len] = '\0';
        } else {
            r->escaped = 0u;
            if (!r->in_value) {
                if (r->key_len + 1u < sizeof r->key) r->key[r->key_len++] = c;
            } else if (r->val_len + 1u < sizeof r->val) {
                r->val[r->val_len++] = c;
            }
        }
    }
    return !r->bad;
}

/** @brief Return whether a whole aircraft list has been read. */
static inline int fl_reader_whole(const fl_reader_t *r)
{
    return r->closed && !r->bad;
}

/*---------------------------------------------------------------------------*/
/* SETTING                                                                   */
/*---------------------------------------------------------------------------*/

/** @brief Copy the text between @p from and @p to without outer spaces. */
static inline void fl_trim(char *dst, size_t cap, const char *from,
                           const char *to)
{
    size_t n;

    while (from < to && *from == ' ') from++;
    while (to > from && to[-1] == ' ') to--;
    n = (size_t)(to - from);
    if (n >= cap) n = cap - 1u;
    memcpy(dst, from, n);
    dst[n] = '\0';
}

/** @brief Return whether the text is an address that can be requested. */
static inline int fl_is_url(const char *s)
{
    return strncmp(s, "http://", 7u) == 0 || strncmp(s, "https://", 8u) == 0;
}

/** @brief Copy one of the parts between semicolons, empty if there is none. */
static inline void fl_part(const char *setting, int number, char *out,
                           size_t cap)
{
    const char *end = strchr(setting, ';');

    for (; number > 0 && end; number--) {
        setting = end + 1;
        end = strchr(setting, ';');
    }
    out[0] = '\0';
    if (number == 0) {
        fl_trim(out, cap, setting, end ? end : setting + strlen(setting));
    }
}

/**
 * @brief Split "place; source; search; map" into the state's fields. The last
 *        three may be left out.
 *
 * The source is "adsb.lol", "adsb.fi" or the address of an aircraft.json, the
 * search the address of a Nominatim service and the map that of a tile server
 * or "off". A part that is none of these makes the source FL_SRC_BAD.
 */
static inline void fl_split_setting(fl_app_t *st)
{
    fl_part(st->setting, 0, st->place, sizeof st->place);
    fl_part(st->setting, 1, st->url, sizeof st->url);
    fl_part(st->setting, 2, st->search, sizeof st->search);
    fl_part(st->setting, 3, st->tiles, sizeof st->tiles);
    if (!st->search[0]) wsdk_copy(st->search, sizeof st->search, FL_SEARCH);
    if (!st->tiles[0]) wsdk_copy(st->tiles, sizeof st->tiles, FL_TILES);
    if (strcmp(st->tiles, "off") == 0) st->tiles[0] = '\0';
    if (!st->url[0] || strcmp(st->url, "adsb.lol") == 0) {
        st->source = FL_SRC_LOL;
    } else if (strcmp(st->url, "adsb.fi") == 0) {
        st->source = FL_SRC_FI;
    } else {
        st->source = fl_is_url(st->url) ? FL_SRC_URL : FL_SRC_BAD;
    }
    if (!fl_is_url(st->search) || (st->tiles[0] && !fl_is_url(st->tiles))) {
        st->source = FL_SRC_BAD;
    }
}

/*---------------------------------------------------------------------------*/
/* POSTCODES                                                                 */
/*---------------------------------------------------------------------------*/

/** @brief Return whether the byte is a letter, or part of one beyond ASCII. */
static inline int fl_is_letter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           ((unsigned char)c & 0x80u) != 0u;
}

/**
 * @brief Split "postcode, country" into its parts.
 *
 * The text before the first comma is a postcode if it has a digit, no more
 * than ten letters, digits, spaces and hyphens, and no word of three letters.
 * The country is the text after the last comma.
 *
 * @return FL_PLACE_CODE, FL_PLACE_BARE without a country, or FL_PLACE_NAME
 */
static inline fl_place_t fl_split_postcode(const char *place, char *code,
                                           size_t code_cap, char *country,
                                           size_t country_cap)
{
    const char *end = place + strlen(place);
    const char *first = strchr(place, ',');
    const char *last = strrchr(place, ',');
    int digits = 0, letters = 0;

    fl_trim(code, code_cap, place, first ? first : end);
    country[0] = '\0';
    if (last) fl_trim(country, country_cap, last + 1, end);
    if (strlen(code) > 10u) return FL_PLACE_NAME;
    for (const char *p = code; *p != '\0'; p++) {
        letters = fl_is_letter(*p) ? letters + 1 : 0;
        if (*p >= '0' && *p <= '9') digits++;
        else if (letters == 0 && *p != ' ' && *p != '-') return FL_PLACE_NAME;
        if (letters >= 3) return FL_PLACE_NAME;
    }
    if (digits == 0) return FL_PLACE_NAME;
    if (country[0] == '\0') return FL_PLACE_BARE;
    return fl_is_letter(country[0]) ? FL_PLACE_CODE : FL_PLACE_NAME;
}

/** @brief Write the search for a postcode. Return zero if it does not fit. */
static inline int fl_search_url(char *url, size_t cap, const char *search,
                                const char *code, const char *country)
{
    int n = snprintf(url, cap, "%s?format=jsonv2&limit=1&accept-language=en"
                               "&postalcode=", search);

    if (n < 0 || (size_t)n >= cap || !wnet_url_escape(url, cap, code)) return 0;
    n = (int)strlen(url);
    if ((size_t)snprintf(url + n, cap - (size_t)n, "&country=") >=
        cap - (size_t)n) {
        return 0;
    }
    return wnet_url_escape(url, cap, country);
}

/**
 * @brief Take the coordinates of the first result, and as its name the
 *        postcode and the area it is in. Return zero if there is none.
 */
static inline int fl_search_result(const char *body, float *lat, float *lon,
                                   char *name, size_t cap)
{
    char text[24], full[160];
    const char *end;
    float at[2];

    for (int i = 0; i < 2; i++) {
        if (!wnet_json_str(body, i == 0 ? "lat" : "lon", text, sizeof text) ||
            !wnet_parse_float(text, &at[i], &end) || *end != '\0' ||
            !(at[i] >= -90.0f * (float)(i + 1) &&
              at[i] <= 90.0f * (float)(i + 1))) {
            return 0;
        }
    }
    *lat = at[0];
    *lon = at[1];
    (void)wnet_json_str(body, "display_name", full, sizeof full);
    end = strchr(full, ',');
    if (end) end = strchr(end + 1, ',');
    if (!end) end = full + strlen(full);
    /* A letter of several bytes is kept whole or left out. */
    while ((size_t)(end - full) >= cap ||
           ((unsigned char)*end & 0xc0u) == 0x80u) {
        end--;
    }
    fl_trim(name, cap, full, end);
    return 1;
}

/*---------------------------------------------------------------------------*/
/* RAIN STATE                                                                */
/*---------------------------------------------------------------------------*/

/** @brief Return whether the view shown has a map, or a part of one. */
static inline int fl_map_drawn(const fl_app_t *st)
{
    return st->have_geo && st->map_some && st->view_range == st->range;
}

/** @brief Return whether the levels read belong to a frame that is drawn. */
static inline int fl_rain_drawn(const fl_app_t *st)
{
    return st->rain.zoom != 0 &&
           (int32_t)(WNET_UNITS(st->now_us) - st->shown_made) <
               (int32_t)FL_RAIN_OLD;
}

/** @brief Return the place's name, or why it has no aircraft. */
static inline const char *fl_caption(const fl_app_t *st)
{
    if (st->refused_us != 0) return "No room here to expand";
    if (st->source == FL_SRC_BAD) return "Unknown source, search or map";
    if (!st->have_geo) {
        if (st->kind == FL_PLACE_BARE) {
            return "Add the country after the postcode";
        }
        if (st->not_found) {
            return st->kind == FL_PLACE_CODE ? "Postcode or country not found"
                                             : "Place not found";
        }
        if (st->answered) return "Postcode search refused";
    }
    if (st->limited) return "Request limit reached";
    return st->name[0] ? st->name : st->place;
}

/** @brief Return the state of a flight's route while it has no cities. */
static inline const char *fl_route_text(const fl_app_t *st,
                                        const fl_route_t *route)
{
    return route                    ? "Route unknown"
           : st->route_sched.failed ? "Route: no data"
                                    : "Route: loading";
}

/** @brief Return the credit for the coordinates of the place. */
static inline const char *fl_place_credit(const fl_app_t *st)
{
    return st->kind == FL_PLACE_NAME   ? "Place: Open-Meteo"
           : st->kind == FL_PLACE_CODE ? "Place: \xc2\xa9 OpenStreetMap"
                                       : "";
}

/** @brief Write the state of the rain radar: its frame's age, or its lack. */
static inline void fl_rain_text(const fl_app_t *st, char *out, size_t cap)
{
    if (fl_rain_drawn(st)) {
        uint32_t made = WNET_UNITS(st->now_us) - st->shown_made;
        snprintf(out, cap, "%s, %u min ago", st->wet ? "Rain" : "No rain",
                 (unsigned)(made / 57u));
    } else {
        snprintf(out, cap, "%s", !st->have_geo           ? "Rain"
                                 : st->rain_sched.failed ? "Rain: no data"
                                                         : "Rain: loading");
    }
}

#endif /* SURFACE_WIDGET_FLIGHTS_H_ */
