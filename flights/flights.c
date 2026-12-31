/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * flights.c - Flights widget
 *
 * Draws the airborne aircraft around one place on a map with north up, over
 * the rain radar of the area, and describes the tapped aircraft or the
 * nearest one. Positions come from adsb.lol, adsb.fi or a receiver on the
 * local network, and the rain from RainViewer.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*---------------------------------------------------------------------------*/
/* INCLUDES                                                                  */
/*---------------------------------------------------------------------------*/

#include "flights.h"
#include "tiku_crypto.h"
#include "tiku_iconpaint.h"
#include <time.h>

/*---------------------------------------------------------------------------*/
/* CONSTANTS                                                                 */
/*---------------------------------------------------------------------------*/

/*
 * Settings writes /data/ts/flights with "place": a name, "postcode, country"
 * or "latitude,longitude", then optionally ";" and a source, ";" and the
 * address of the postcode search, and ";" and the address of the map's tiles.
 * The widget adds the resolved coordinates and the range.
 *
 * Postcodes are searched with the public Nominatim service, whose policy
 * (https://operations.osmfoundation.org/policies/nominatim/) asks for kept
 * results, a credit and an address that can be changed. A postcode is
 * searched once: after a reply without a result, or a refusal, only Sync or
 * another setting searches again.
 *
 * adsb.lol allows 500 requests a day from one address without a key, and
 * its interval of 180 schedule units makes 457. adsb.fi allows one request
 * a second. A receiver has no limit; its interval leaves time for the
 * requests of other widgets, which a request of this one replaces.
 *
 * The tiles come from OpenStreetMap's server, whose policy
 * (https://operations.osmfoundation.org/policies/tiles/) asks for a credit
 * on the map and for tiles that are kept for at least 7 days. The credit
 * folds into a button after 5 s, which the guidelines allow
 * (https://osmfoundation.org/wiki/Licence/Attribution_Guidelines). A view
 * is requested once and kept packed: in memory while the window is open, and
 * the last ones in the settings store. It is requested again after 30 days.
 *
 * The routes are the standing data of Virtual Radar Server, CC0 1.0, which
 * adsb.lol serves as one file per callsign. They are kept for an hour.
 *
 * RainViewer adds a radar frame every 10 minutes. Its index is read every
 * 285 units, and an image is requested if the frame or the zoom is new.
 */

#define FL_W             672
#define FL_H             446
#define FL_WIDE_W        990     /**< Size of the expanded window */
#define FL_WIDE_H        500
#define FL_ROW_H         41      /**< Height of a row of the list */
#define FL_DRAG_PX       6       /**< Movement that makes a press a drag */
#define FL_RADIUS        174     /**< Pixels from the centre to the range */
#define FL_FLYING_KT     100.0f  /**< Least speed that tells a time left */
#define FL_CRUISE_KT     450.0f
#define FL_DESCENT_FT    1500.0f /**< Feet that a flight descends a minute */
#define FL_ZOOM_H        44
#define FL_ZOOM_W        52      /**< Width of a zoom button */
#define FL_LINE_H        19
#define FL_NOTE_H        15      /**< Line of the legends and the credits */
#define FL_RAIN_REFRESH  285u
#define FL_IMAGE_FILE    "/tmp/flights-image.png"
#define FL_STORE_PATH    "/data/ts/flights"
#define FL_DEFAULT       "Singapore"
#define FL_SLOT          7u
#define FL_GAP           2u      /**< Least units between request starts */
#define FL_ROUTE_GAP     20u     /**< Units from a route to the next one */
#define FL_LIST_GAP      2u      /**< The same while the list is shown */
#define FL_LIST_ROUTES   56      /**< Rows with a route, below FL_ROUTES */
#define FL_LIMITED_WAIT  900u    /**< Units to wait after status 429 */
#define FL_CHECK_US      1000000LL
#define FL_SETTLE_US     600000LL    /**< Time from a zoom to the requests */
#define FL_SAVE_US       2400000LL   /**< Time from then to a write */
#define FL_ROWS_US       5000000LL   /**< Time between updates of the list */
#define FL_REFUSED_US    3000000LL   /**< Time that a refusal shows */
#define FL_TAP_PX        16      /**< Farthest a tap may be from a mark */
#define FL_DOUBLE_PX     24      /**< The same for the second of two taps */
#define FL_DOUBLE_US     600000LL    /**< Most time from the first to it */
#define FL_PINCH_PX      32      /**< Least distance taken for two fingers */
#define FL_PINCH_LEAST   1.2f    /**< Least change that leads to a range */
#define FL_NAMES         24      /**< Most callsigns drawn on the map */
#define FL_FIXED         4       /**< Texts that are part of the map */
#define FL_LINES         9       /**< Most lines that describe an aircraft */
#define FL_INFO_PX       16      /**< Width and height of the button's mark */
#define FL_INFO_TAP      36      /**< Width and height that can be tapped */
#define FL_CREDIT_US     5000000LL   /**< Time that the map's source shows */
#define FL_LIST_US       15000000LL  /**< Time that the list shows */
#define FL_MAP_MAGIC     0x324d4c46u  /**< Start of a file with a view */
#define FL_MAP_PART      16000u  /**< Most bytes of a view in one file */
#define FL_MAP_FILES     3       /**< Most files of a view */
#define FL_MAP_STORE     49152u  /**< Most bytes of all views in the store */
#define FL_MAP_AGE       (30u * 86400u)  /**< Seconds that a view is used */
#define FL_RANGE_PLACE   5u      /**< Range at first: 50 nautical miles */
#define FL_RANGE_CODE    2u      /**< Range for a new postcode: 5 */

/** @brief Notice that the licence of the map's data asks for. */
#define FL_MAP_CREDIT    "\xc2\xa9 OpenStreetMap contributors"

/** @brief Schedule units between refreshes, by fl_source_t. */
static const uint16_t fl_refresh[] = { 180u, 30u, 10u, 180u };
static const uint16_t fl_range_nm[FL_RANGES] = {
    1u, 2u, 5u, 10u, 25u, 50u, 100u
};
static const char *const fl_ring_label[FL_RANGES][2] = {
    { "0.5", "1 nm" }, { "1", "2 nm" }, { "2.5", "5 nm" }, { "5", "10 nm" },
    { "12.5", "25 nm" }, { "25", "50 nm" }, { "50", "100 nm" }
};

/*---------------------------------------------------------------------------*/
/* LAYOUT                                                                    */
/*---------------------------------------------------------------------------*/

typedef struct {
    wnet_frame_t frame;
    tiku_rect_t  map;
    tiku_rect_t  detail;   /**< Description of one aircraft */
    tiku_rect_t  zoom[2];  /**< Buttons for a closer and a farther range */
    tiku_rect_t  range;    /**< The range, between them */
    tiku_rect_t  heights;  /**< Altitude colours */
    tiku_rect_t  rain;     /**< Rain colours and the age of the frame */
    tiku_rect_t  info;     /**< Part of the map that opens the credits */
    tiku_rect_t  grow;     /**< Button that expands the window and back */
    tiku_rect_t  list;     /**< The aircraft, in the expanded window */
    int          cx;       /**< Position of the place on the map */
    int          cy;
} fl_layout_t;

/**
 * @brief Place the map and, in a column on its right, the other parts. In the
 *        expanded window the list has that side, and they are below the map.
 */
static fl_layout_t fl_layout(const fl_app_t *st)
{
    fl_layout_t l;
    int x, w, y;

    l.frame = wnet_frame((tiku_rect_t){ 0, 0,
                                        st->wide ? st->core.win.w : FL_W,
                                        st->wide ? st->core.win.h : FL_H });
    l.map = (tiku_rect_t){ l.frame.sub.x, l.frame.body.y + 7, FL_MAP_W,
                           FL_MAP_H };
    l.cx = l.map.x + FL_MAP_W / 2;
    l.cy = l.map.y + FL_MAP_H / 2;
    x = l.map.x + l.map.w + 12;
    w = l.frame.sub.x + l.frame.sub.w - x;
    l.detail = (tiku_rect_t){ x, l.map.y, w, FL_LINES * FL_LINE_H };
    l.range = (tiku_rect_t){ x + FL_ZOOM_W, l.detail.y + l.detail.h + 8,
                             w - 2 * FL_ZOOM_W, FL_ZOOM_H };
    l.zoom[0] = (tiku_rect_t){ x + w - FL_ZOOM_W, l.range.y, FL_ZOOM_W,
                               FL_ZOOM_H };
    l.zoom[1] = (tiku_rect_t){ x, l.range.y, FL_ZOOM_W, FL_ZOOM_H };
    l.heights = (tiku_rect_t){ x, l.range.y + FL_ZOOM_H + 10, w,
                               3 * FL_NOTE_H };
    l.rain = (tiku_rect_t){ x, l.heights.y + l.heights.h + 8, w,
                            2 * FL_NOTE_H + 12 };
    l.info = (tiku_rect_t){ l.map.x + l.map.w - FL_INFO_TAP,
                            l.map.y + l.map.h - FL_INFO_TAP, FL_INFO_TAP,
                            FL_INFO_TAP };
    l.grow = (tiku_rect_t){ l.frame.sync_btn.x - 8 - WSDK_ICON_W,
                            l.frame.sync_btn.y, WSDK_ICON_W,
                            l.frame.sync_btn.h };
    l.list = (tiku_rect_t){ 0, 0, 0, 0 };
    if (!st->wide) return l;

    l.list = (tiku_rect_t){ x, l.map.y, w,
                            l.frame.card.y + l.frame.card.h - 9 - l.map.y };
    y = l.map.y + l.map.h + 8;
    l.zoom[1].x = l.map.x;
    l.range = (tiku_rect_t){ l.map.x + FL_ZOOM_W, y, 80, FL_ZOOM_H };
    l.zoom[0].x = l.range.x + l.range.w;
    l.zoom[0].y = l.zoom[1].y = y;
    x = l.zoom[0].x + FL_ZOOM_W + 14;
    l.heights = (tiku_rect_t){ x, y, 112, 3 * FL_NOTE_H };
    x += l.heights.w + 8;
    l.rain = (tiku_rect_t){ x, y, l.map.x + l.map.w - x, 2 * FL_NOTE_H + 12 };
    return l;
}

/** @brief Return the nautical miles that a pixel stands for in a range. */
static float fl_range_step(unsigned range)
{
    return (float)fl_range_nm[range] / (float)FL_RADIUS;
}

/** @brief Return the nautical miles that a pixel of the view stands for. */
static float fl_step(const fl_app_t *st)
{
    return fl_range_step(st->range);
}

/** @brief Return the same for the map as it is drawn, also in a pinch. */
static float fl_drawn_step(const fl_app_t *st)
{
    return st->pinch > 0.0f ? st->pinch : fl_step(st);
}

/** @brief Return the range that the rings and the zoom buttons name. */
static unsigned fl_named(const fl_app_t *st)
{
    return st->pinch > 0.0f ? st->pinch_to : st->range;
}

/** @brief Return the distance from the centre to a corner of the map. */
static float fl_reach(const fl_app_t *st)
{
    return fl_step(st) * fl_length(0.5f * FL_MAP_W, 0.5f * FL_MAP_H);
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
    st->range_unsaved = 0u;
}

/** @brief Return the digest of the tiles' address that a saved view has. */
static uint32_t fl_map_server(const fl_app_t *st)
{
    return tiku_crc32(0u, st->tiles, strlen(st->tiles));
}

/** @brief Free the views that are kept in memory. */
static void fl_map_forget(fl_app_t *st)
{
    for (unsigned i = 0u; i < FL_RANGES; i++) {
        free(st->packed[i].bytes);
        st->packed[i].bytes = NULL;
    }
    free(st->left);
    free(st->wider);
    st->left = st->wider = NULL;
    st->maps_unsaved = 0u;
}

/**
 * @brief Read the setting and the range, with the saved coordinates if they
 *        belong to the place. Return 1 if the setting changed.
 */
static int fl_load(fl_app_t *st)
{
    char setting[sizeof st->setting], code[12], country[40];
    uint32_t server = fl_map_server(st);
    float nm;

    if (!wsdk_kv_read(FL_STORE_PATH, "place", setting, sizeof setting) ||
        setting[0] == '\0') {
        snprintf(setting, sizeof setting, "%s", FL_DEFAULT);
    }
    st->range = FL_RANGE_PLACE;
    st->range_unsaved = 0u;
    if (fl_kv_float("range", &nm)) {
        for (unsigned i = 0u; i < FL_RANGES; i++) {
            if (nm == (float)fl_range_nm[i]) st->range = (uint8_t)i;
        }
    }
    st->core.cfg_stamp = wsdk_file_stamp(FL_STORE_PATH);
    if (strcmp(setting, st->setting) == 0) return 0;

    memcpy(st->setting, setting, sizeof st->setting);
    fl_split_setting(st);
    if (fl_map_server(st) != server) fl_map_forget(st);
    if (st->place[0] == '\0') {
        wsdk_copy(st->place, sizeof st->place, FL_DEFAULT);
    }
    st->have_geo = 0u;
    st->have_air = 0u;
    st->listed = 0u;
    st->scroll = 0;
    st->not_found = 0u;
    st->answered = 0u;
    st->limited = 0u;
    st->loaded_nm = 0;
    st->core.sched.synced = 0u;
    st->core.sched.failed = 0u;
    st->rain.zoom = 0;
    st->frame_shown[0] = '\0';
    st->rain_sched.armed = 0u;
    st->view_range = FL_RANGES;
    st->map_refused = 0u;
    st->chosen[0] = '\0';
    st->name[0] = '\0';
    st->kind = (uint8_t)fl_split_postcode(st->place, code, sizeof code, country,
                                          sizeof country);
    if (wnet_place_coords(st->place, &st->lat, &st->lon)) {
        st->kind = FL_PLACE_POINT;
        st->have_geo = 1u;
        memcpy(st->geo_for, st->place, sizeof st->geo_for);
        memcpy(st->name, st->place, sizeof st->name);
    } else if (wsdk_kv_read(FL_STORE_PATH, "geo_for", st->geo_for,
                            sizeof st->geo_for) &&
               strcmp(st->geo_for, st->place) == 0 &&
               fl_kv_float("lat", &st->lat) && fl_kv_float("lon", &st->lon)) {
        st->have_geo = 1u;
        (void)wsdk_kv_read(FL_STORE_PATH, "name", st->name, sizeof st->name);
    } else if (st->kind == FL_PLACE_CODE) {
        st->range = FL_RANGE_CODE;
    }
    return 1;
}

/*---------------------------------------------------------------------------*/
/* REQUESTS                                                                  */
/*---------------------------------------------------------------------------*/

/**
 * @brief Return the radius to request: the reach of the map and the distance
 *        that an aircraft at 480 knots covers before the next refresh.
 */
static int fl_need_nm(const fl_app_t *st)
{
    return (int)fl_reach(st) + (int)fl_refresh[st->source] * 2 / 15 + 3;
}

/** @brief Return the zoom of the rain image that covers the map. */
static int fl_need_zoom(const fl_app_t *st)
{
    return fl_rain_zoom(st->lat, 0.5f * FL_MAP_W * fl_step(st));
}

/**
 * @brief Take body bytes. The aircraft list is read as it arrives; the other
 *        replies are kept, and an image that is too large ends its request.
 */
static int fl_sink(void *ctx, const uint8_t *data, size_t len)
{
    fl_app_t *st = ctx;
    size_t room = (FL_BODY_CAP - 1u) - st->body_len;

    if (st->ask == FL_ASK_AIRCRAFT) return fl_reader_feed(&st->reader, data, len);
    if (st->ask == FL_ASK_RAIN || st->ask == FL_ASK_TILE) {
        if (!st->png || len > FL_PNG_CAP - st->png_len) {
            st->png_len = 0u;
            return 0;
        }
        memcpy(st->png + st->png_len, data, len);
        st->png_len += len;
        return 1;
    }
    if (len > room) len = room;
    memcpy(st->body + st->body_len, data, len);
    st->body_len += len;
    return 1;
}

/** @brief Write the search for the place. Return zero if it does not fit. */
static int fl_place_url(const fl_app_t *st, char *url, size_t cap)
{
    char code[12], country[40];

    if (st->kind != FL_PLACE_CODE) return wnet_place_url(url, cap, st->place);
    (void)fl_split_postcode(st->place, code, sizeof code, country,
                            sizeof country);
    return fl_search_url(url, cap, st->search, code, country);
}

/** @brief Take the reply of the search for the place. */
static int fl_place_result(fl_app_t *st)
{
    if (st->kind != FL_PLACE_CODE) {
        return wnet_place_result(st->body, st->place, &st->lat, &st->lon,
                                 st->name, sizeof st->name);
    }
    return fl_search_result(st->body, &st->lat, &st->lon, st->name,
                            sizeof st->name);
}

/**
 * @brief Start the place search or, once the place is known, the aircraft
 *        list. The services of the aircraft and the rain receive the place
 *        rounded to 0.01 degree. Return zero if the request cannot start.
 */
static int fl_start(fl_app_t *st, int64_t now_us)
{
    char url[320], lat[16], lon[16];

    st->started = WNET_UNITS(now_us);
    st->body_len = 0u;
    if (!st->have_geo) {
        st->ask = FL_ASK_PLACE;
        return fl_place_url(st, url, sizeof url) &&
               wnet_fetch_start(&st->core.fetch, url);
    }
    st->ask = FL_ASK_AIRCRAFT;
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

static void fl_list(fl_app_t *st);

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
    if (st->wide) fl_list(st);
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

    if (st->ask == FL_ASK_PLACE) {
        st->body[st->body_len] = '\0';
        if (ok && fl_place_result(st)) {
            st->have_geo = 1u;
            st->not_found = 0u;
            memcpy(st->geo_for, st->place, sizeof st->geo_for);
            fl_save(st);
            wnet_sched_now(&c->sched, now_us);
        } else if (st->kind == FL_PLACE_CODE) {
            /* A search without a result replies with an empty list. */
            st->not_found = (uint8_t)(ok && st->body[0] == '[');
            st->answered = (uint8_t)(st->not_found ||
                                     (status >= 400u && status < 500u));
            wnet_sched_failed(&c->sched, now_us, 900u);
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
/* IMAGES                                                                    */
/*---------------------------------------------------------------------------*/

/** @brief Free the body of the image request. */
static void fl_drop_png(fl_app_t *st)
{
    free(st->png);
    st->png = NULL;
    st->png_len = 0u;
}

/** @brief Request an image. Return zero if the request cannot start. */
static int fl_image_start(fl_app_t *st, fl_ask_t ask, const char *url)
{
    st->ask = (uint8_t)ask;
    fl_drop_png(st);
    st->png = malloc(FL_PNG_CAP);
    return st->png && wnet_fetch_start(&st->core.fetch, url);
}

/**
 * @brief Decode the image received, through a temporary file, and free its
 *        body. Return zero if it is not a PNG of 256 by 256 pixels, the size
 *        of the tiles and of the rain images.
 */
static int fl_image_read(fl_app_t *st, tiku_image_t *image)
{
    static const uint8_t head[] = {
        137u, 'P', 'N', 'G', 13u, 10u, 26u, 10u, 0u, 0u, 0u, 13u, 'I', 'H',
        'D', 'R', 0u, 0u, 1u, 0u, 0u, 0u, 1u, 0u
    };
    int ok = st->png && st->png_len >= sizeof head &&
             memcmp(st->png, head, sizeof head) == 0;

    _Static_assert(FL_RAIN_PX == 256 && FL_TILE_PX == 256, "size in head[]");
    if (ok) {
        ok = wsdk_write_file(FL_IMAGE_FILE, (const char *)st->png,
                             st->png_len) == 0;
        fl_drop_png(st);
        ok = ok && tiku_image_load(WSDK_MAP_PATH(FL_IMAGE_FILE), image) ==
                       TIKU_IMG_OK;
        (void)unlink(WSDK_MAP_PATH(FL_IMAGE_FILE));
    }
    fl_drop_png(st);
    return ok;
}

/*---------------------------------------------------------------------------*/
/* MAP                                                                       */
/*---------------------------------------------------------------------------*/

/** @brief Start of the first of the files that keep a packed view. */
typedef struct {
    uint32_t magic;
    int32_t  lat;    /**< Centre, in 1/10000 of a degree */
    int32_t  lon;
    uint32_t made;   /**< See fl_packed_t */
    uint32_t server; /**< CRC-32 of the address of the tiles */
    uint32_t len;    /**< Bytes after this start, in all files */
    uint32_t crc;    /**< CRC-32 of those bytes */
} fl_map_head_t;

/** @brief Write the path of one of the files of a range's view. */
static void fl_map_path(unsigned range, int file, char *out, size_t cap)
{
    snprintf(out, cap, FL_STORE_PATH "-map%u%c", (unsigned)fl_range_nm[range],
             'a' + file);
}

/** @brief Return how many of a view's last @p left bytes a file holds. */
static uint32_t fl_map_share(int file, uint32_t left)
{
    uint32_t most = FL_MAP_PART -
                    (file == 0 ? (uint32_t)sizeof(fl_map_head_t) : 0u);

    return left < most ? left : most;
}

/** @brief Remove the files of a range's view. */
static void fl_map_remove(unsigned range)
{
    char path[48];

    for (int file = 0; file < FL_MAP_FILES; file++) {
        fl_map_path(range, file, path, sizeof path);
        (void)unlink(WSDK_MAP_PATH(path));
    }
}

/** @brief Read @p len bytes from a file. Return zero if it has fewer. */
static int fl_read_all(int fd, void *out, size_t len)
{
    uint8_t *at = out;

    while (len > 0u) {
        ssize_t got = read(fd, at, len);
        if (got <= 0) return 0;
        at += got;
        len -= (size_t)got;
    }
    return 1;
}

/**
 * @brief Read the start of a range's saved view and, with @p bytes, the view
 *        itself into new memory. Return zero if there is none that is whole.
 */
static int fl_map_open(unsigned range, fl_map_head_t *head, uint8_t **bytes)
{
    uint8_t *all = NULL;
    char path[48];
    int fd, ok;

    fl_map_path(range, 0, path, sizeof path);
    fd = open(WSDK_MAP_PATH(path), O_RDONLY);
    if (fd < 0) return 0;
    ok = fl_read_all(fd, head, sizeof *head) && head->magic == FL_MAP_MAGIC &&
         head->len > 0u &&
         head->len <= FL_MAP_FILES * FL_MAP_PART - sizeof *head;
    if (ok && bytes) {
        uint32_t at = 0u;

        all = malloc(head->len);
        ok = all != NULL;
        for (int file = 0; ok && at < head->len; file++) {
            uint32_t share = fl_map_share(file, head->len - at);

            if (file > 0) {
                (void)close(fd);
                fl_map_path(range, file, path, sizeof path);
                fd = open(WSDK_MAP_PATH(path), O_RDONLY);
            }
            ok = fd >= 0 && fl_read_all(fd, all + at, share);
            at += share;
        }
        ok = ok && tiku_crc32(0u, all, head->len) == head->crc;
        if (ok) *bytes = all;
        else free(all);
    }
    if (fd >= 0) (void)close(fd);
    return ok;
}

/** @brief Return a coordinate in 1/10000 of a degree. */
static int32_t fl_units(float degrees)
{
    return (int32_t)(degrees * 10000.0f + (degrees < 0.0f ? -0.5f : 0.5f));
}

/**
 * @brief Save the packed view of a range. Files without a view that can be
 *        read are removed, and then the oldest of the other views until all
 *        fit in FL_MAP_STORE.
 */
static void fl_map_save(const fl_app_t *st, unsigned range)
{
    const fl_packed_t *p = &st->packed[range];
    fl_map_head_t head, other;
    uint32_t at = fl_map_share(0, p->len), total;
    uint8_t *part, *back = NULL;
    unsigned oldest;
    char path[48];
    int ok;

    fl_map_remove(range);
    if (p->len > FL_MAP_FILES * FL_MAP_PART - sizeof head) return;
    do {
        uint32_t made = UINT32_MAX;

        oldest = FL_RANGES;
        total = p->len;
        for (unsigned i = 0u; i < FL_RANGES; i++) {
            if (!fl_map_open(i, &other, NULL)) {
                fl_map_remove(i);
                continue;
            }
            total += other.len;
            if (other.made < made) {
                made = other.made;
                oldest = i;
            }
        }
        if (total > FL_MAP_STORE && oldest < FL_RANGES) fl_map_remove(oldest);
    } while (total > FL_MAP_STORE && oldest < FL_RANGES);

    head = (fl_map_head_t){ FL_MAP_MAGIC, fl_units(st->lat), fl_units(st->lon),
                            p->made, fl_map_server(st), p->len,
                            tiku_crc32(0u, p->bytes, p->len) };
    part = malloc(sizeof head + at);
    if (!part) return;
    memcpy(part, &head, sizeof head);
    memcpy(part + sizeof head, p->bytes, at);
    fl_map_path(range, 0, path, sizeof path);
    ok = wsdk_write_file(path, (const char *)part, sizeof head + at) == 0;
    free(part);
    for (int file = 1; ok && at < p->len; file++) {
        uint32_t share = fl_map_share(file, p->len - at);

        fl_map_path(range, file, path, sizeof path);
        ok = wsdk_write_file(path, (const char *)p->bytes + at, share) == 0;
        at += share;
    }
    if (!ok || !fl_map_open(range, &other, &back)) fl_map_remove(range);
    free(back);
}

/** @brief Keep a view of a range, packed, with the tiles in @p done. One that
 *         has them all is to be written to the store. */
static void fl_map_keep(fl_app_t *st, unsigned range, const uint8_t *map,
                        uint32_t done)
{
    fl_packed_t *p = &st->packed[range];
    uint8_t *room = malloc(sizeof st->map);
    size_t len = room ? fl_map_pack(map, room, sizeof st->map) : 0u;

    st->maps_unsaved &= (uint8_t)~(1u << range);
    free(p->bytes);
    p->bytes = len > 0u ? malloc(len) : NULL;
    if (p->bytes) {
        memcpy(p->bytes, room, len);
        p->len = (uint32_t)len;
        p->done = done;
        p->made = (uint32_t)time(NULL);
        if (done == FL_WHOLE) st->maps_unsaved |= (uint8_t)(1u << range);
    }
    free(room);
}

/** @brief Pack the view that was left before its last tile. */
static void fl_map_stow(fl_app_t *st)
{
    if (!st->left) return;
    fl_map_keep(st, st->left_range, st->left, st->left_done);
    free(st->left);
    st->left = NULL;
}

/**
 * @brief Take the range's view from memory or the store. Return zero if there
 *        is none for this place from the server that the setting names.
 */
static int fl_map_find(fl_app_t *st, unsigned range)
{
    fl_packed_t *p = &st->packed[range];
    fl_map_head_t head;
    int32_t up, right;

    if (p->bytes) return 1;
    if (!fl_map_open(range, &head, NULL)) return 0;
    up = head.lat - fl_units(st->lat);
    right = head.lon - fl_units(st->lon);
    if (up < -1 || up > 1 || right < -1 || right > 1 ||
        head.server != fl_map_server(st) ||
        !fl_map_open(range, &head, &p->bytes)) {
        return 0;
    }
    p->len = head.len;
    p->made = head.made;
    p->done = FL_WHOLE;
    return 1;
}

/**
 * @brief Fill what is not known of the view until its tiles arrive: from
 *        @p old, the view shown before of the range @p from, and then from
 *        the views kept of farther ranges. @p old may be NULL.
 */
static void fl_map_guess(fl_app_t *st, const uint8_t *old, unsigned from)
{
    float step = (float)fl_range_nm[st->range];
    int all = FL_MAP_W * FL_MAP_H, left = all;

    if (old) left = fl_view_scale(old, step / (float)fl_range_nm[from], st->map);
    for (unsigned i = st->range + 1u; left > 0 && i < FL_RANGES; i++) {
        const fl_packed_t *p = &st->packed[i];
        uint8_t *other;

        if (!fl_map_find(st, i) || p->done != FL_WHOLE) continue;
        other = malloc(sizeof st->map);
        if (!other) break;
        fl_map_unpack(p->bytes, p->len, other);
        left = fl_view_scale(other, step / (float)fl_range_nm[i], st->map);
        free(other);
    }
    if (left < all) st->map_some = 1u;
}

/**
 * @brief Return a copy of the view shown, or NULL if there is none. One that
 *        lacks tiles is also left for fl_map_stow().
 */
static uint8_t *fl_map_leave(fl_app_t *st)
{
    uint8_t *old;

    if (st->view_range >= FL_RANGES || !st->map_some) return NULL;
    old = malloc(sizeof st->map);
    if (!old) return NULL;
    memcpy(old, st->map, sizeof st->map);
    if (!st->map_ready && st->tiles_done != 0u &&
        (!st->packed[st->view_range].bytes ||
         st->packed[st->view_range].done != FL_WHOLE)) {
        st->left = old;
        st->left_done = st->tiles_done;
        st->left_range = st->view_range;
    }
    return old;
}

/**
 * @brief Set the view to the place and the range, with the map that is kept
 *        for them. Tiles are requested for what it lacks or if it is old.
 */
static void fl_map_show(fl_app_t *st, int64_t now_us)
{
    int moved = st->view.lat != st->lat || st->view_lon != st->lon;
    uint32_t now = (uint32_t)time(NULL);
    unsigned from = st->view_range;
    uint8_t *old = NULL;

    if (!st->have_geo || (st->view_range == st->range && !moved)) return;
    if (st->core.fetch.id != 0u && st->ask == FL_ASK_TILE) {
        wnet_fetch_cancel(&st->core.fetch);
        fl_drop_png(st);
    }
    if (moved) {
        fl_map_forget(st);
    } else {
        fl_map_stow(st);
        old = fl_map_leave(st);
    }
    memset(st->map, 0, sizeof st->map);
    st->rain_key = 0u;
    st->tiles_done = 0u;
    st->map_some = 0u;
    st->view_range = st->range;
    st->view_lon = st->lon;
    fl_view_init(&st->view, st->lat, st->lon, fl_step(st));
    st->map_ready = st->tiles[0] == '\0' || st->view.zoom == 0;
    if (!st->map_ready) {
        const fl_packed_t *p = &st->packed[st->range];
        int kept = fl_map_find(st, st->range);

        if (kept) {
            fl_map_unpack(p->bytes, p->len, st->map);
            st->map_some = 1u;
            if (p->done != FL_WHOLE) {
                st->tiles_done = p->done;
                fl_view_only(&st->view, p->done, st->map);
            } else {
                st->map_ready = now < p->made || now - p->made < FL_MAP_AGE;
            }
        }
        if (!kept || p->done != FL_WHOLE) fl_map_guess(st, old, from);
        wnet_sched_now(&st->map_sched, now_us);
    }
    if (old != st->left) free(old);
}

/** @brief Request the next tile. Return zero if the request cannot start. */
static int fl_map_start(fl_app_t *st)
{
    char url[192];

    st->tile = fl_view_next(&st->view, st->tiles_done);
    return st->tile >= 0 &&
           fl_tile_url(&st->view, st->tile, st->tiles, url, sizeof url) &&
           fl_image_start(st, FL_ASK_TILE, url);
}

/** @brief Take the finished tile, and keep the view after its last one. */
static void fl_map_done(fl_app_t *st, int ok, unsigned status, int64_t now_us)
{
    tiku_image_t image = { 0 };

    ok = ok && fl_image_read(st, &image);
    fl_drop_png(st);
    if (!ok) {
        st->map_refused = (uint8_t)(status >= 400u && status < 500u);
        wnet_sched_failed(&st->map_sched, now_us, 900u);
        return;
    }
    fl_view_take(&st->view, st->tile, image.px, st->map);
    tiku_image_free(&image);
    st->tiles_done |= 1u << st->tile;
    st->map_some = 1u;
    wnet_sched_ok(&st->map_sched, now_us, 0u);
    if (fl_view_next(&st->view, st->tiles_done) < 0) {
        st->map_ready = 1u;
        fl_map_keep(st, st->view_range, st->map, FL_WHOLE);
    }
    wsdk_redraw(&st->core.win);
}

/*---------------------------------------------------------------------------*/
/* RAIN REQUESTS                                                             */
/*---------------------------------------------------------------------------*/

/** @brief Return whether the newest frame at this zoom is not the one read. */
static int fl_rain_wanted(const fl_app_t *st)
{
    return st->frame[0] != '\0' && fl_need_zoom(st) != 0 &&
           (fl_need_zoom(st) != st->rain.zoom ||
            strcmp(st->frame, st->frame_shown) != 0);
}

/**
 * @brief Start the request for the frame index or, if the frame is known, for
 *        its image. Return zero if the request cannot start.
 */
static int fl_rain_start(fl_app_t *st)
{
    char url[224], lat[16], lon[16];

    if (!st->frame_known) {
        st->ask = FL_ASK_FRAME;
        st->body_len = 0u;
        return wnet_fetch_start(&st->core.fetch, FL_RAIN_INDEX);
    }
    st->rain_zoom = fl_need_zoom(st);
    wnet_fmt_fixed(st->lat, 2, lat, sizeof lat);
    wnet_fmt_fixed(st->lon, 2, lon, sizeof lon);
    snprintf(url, sizeof url, "%s/%d/%d/%s/%s/2/1_0.png", st->frame, FL_RAIN_PX,
             st->rain_zoom, lat, lon);
    return fl_image_start(st, FL_ASK_RAIN, url);
}

/**
 * @brief Turn the image received into levels. Return zero, with the levels
 *        unchanged, if it is no image of the size requested.
 */
static int fl_rain_read(fl_app_t *st)
{
    tiku_image_t image = { 0 };
    char text[16];

    if (!fl_image_read(st, &image)) return 0;
    fl_rain_convert(&st->rain, image.px);
    tiku_image_free(&image);
    /* The image is centred at the coordinates as they were sent. */
    wnet_fmt_fixed(st->lat, 2, text, sizeof text);
    (void)wnet_parse_float(text, &st->rain.lat, NULL);
    wnet_fmt_fixed(st->lon, 2, text, sizeof text);
    (void)wnet_parse_float(text, &st->rain.lon, NULL);
    st->rain.zoom = st->rain_zoom;
    st->rain_serial++;
    return 1;
}

/** @brief Take the finished index or image, and request what is still old. */
static void fl_rain_done(fl_app_t *st, int ok, int64_t now_us)
{
    uint32_t age;

    if (st->ask == FL_ASK_FRAME) {
        st->body[st->body_len] = '\0';
        ok = ok && fl_rain_frame(st->body, st->frame, sizeof st->frame, &age);
        if (ok) st->frame_made = WNET_UNITS(now_us) - (age - age / 21u);
    } else {
        ok = ok && fl_rain_read(st);
        fl_drop_png(st);
        if (ok) {
            memcpy(st->frame_shown, st->frame, sizeof st->frame);
            st->shown_made = st->frame_made;
        }
    }
    st->frame_known = (uint8_t)(ok && fl_rain_wanted(st));
    if (!ok) wnet_sched_failed(&st->rain_sched, now_us, FL_RAIN_REFRESH);
    else if (st->frame_known) wnet_sched_now(&st->rain_sched, now_us);
    else wnet_sched_ok(&st->rain_sched, now_us, FL_RAIN_REFRESH);
    wsdk_redraw(&st->core.win);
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

/** @brief Place one aircraft on the map of layout @p l. */
static fl_mark_t fl_mark(const fl_app_t *st, const fl_layout_t *l,
                         const fl_air_t *a)
{
    float scale = 1.0f / fl_drawn_step(st);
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
 * @brief Collect the aircraft on the map, nearest first. Return their count,
 *        at most FL_ROWS.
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

        if (!wsdk_pt_in(l->map, m.x, m.y)) continue;
        while (at > 0u && out[at - 1u].away > m.away) {
            out[at] = out[at - 1u];
            at--;
        }
        out[at] = m;
        n++;
    }
    return n;
}

/** @brief Return the tapped aircraft, or else the nearest on the map. */
static const fl_air_t *fl_described(const fl_app_t *st, const fl_mark_t *marks,
                                    unsigned count)
{
    const fl_air_t *chosen = fl_table_find(&st->table[st->live], st->chosen);

    return chosen ? chosen : count ? marks[0].air : NULL;
}

/*---------------------------------------------------------------------------*/
/* LIST                                                                      */
/*---------------------------------------------------------------------------*/

/** @brief Return the farthest that the list can be scrolled, in pixels. */
static int fl_scroll_most(const fl_app_t *st, const fl_layout_t *l)
{
    int most = st->listed * FL_ROW_H - l->list.h;

    return most > 0 ? most : 0;
}

/** @brief Scroll the list to a position within its ends. */
static void fl_scroll_to(fl_app_t *st, const fl_layout_t *l, int scroll)
{
    int most = fl_scroll_most(st, l);

    st->scroll = scroll > most ? most : scroll < 0 ? 0 : scroll;
}

/**
 * @brief List the aircraft on the map: those of the airlines and then the
 *        others, each nearest first. The order stays until the next table or
 *        range, so a row does not move under a finger.
 */
static void fl_list(fl_app_t *st)
{
    fl_layout_t l = fl_layout(st);
    fl_mark_t marks[FL_ROWS];
    unsigned count = fl_marks(st, &l, marks);

    st->listed = 0u;
    for (int others = 0; others < 2; others++) {
        for (unsigned i = 0u; i < count; i++) {
            if (fl_is_airline(marks[i].air->flight) == others) continue;
            st->order[st->listed++] =
                (uint8_t)(marks[i].air - st->table[st->live].row);
        }
    }
    fl_scroll_to(st, &l, st->scroll);
}

/** @brief Return the aircraft of a row of the list. */
static const fl_air_t *fl_listed(const fl_app_t *st, int row)
{
    return &st->table[st->live].row[st->order[row]];
}

/** @brief Scroll the chosen aircraft's row into the list's window. */
static void fl_reveal(fl_app_t *st, const fl_layout_t *l)
{
    for (int i = 0; i < st->listed; i++) {
        int top = i * FL_ROW_H;

        if (strcmp(fl_listed(st, i)->hex, st->chosen) != 0) continue;
        if (top < st->scroll) {
            fl_scroll_to(st, l, top);
        } else if (top + FL_ROW_H > st->scroll + l->list.h) {
            fl_scroll_to(st, l, top + FL_ROW_H - l->list.h);
        }
        return;
    }
}

/** @brief Return the digest of all that movement changes in the drawing. */
static uint32_t fl_digest(const fl_app_t *st)
{
    fl_layout_t l = fl_layout(st);
    const fl_table_t *t = &st->table[st->live];
    uint32_t h = 2166136261u;

    if (!st->have_air) return 0u;
    for (unsigned i = 0u; i < t->count; i++) {
        fl_mark_t m = fl_mark(st, &l, &t->row[i]);
        if (!wsdk_pt_in(l.map, m.x, m.y)) continue;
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

/**
 * @brief Draw an aircraft pointing along its track, or a dot without one,
 *        with each line @p grow pixels wider.
 */
static void fl_draw_mark(tiku_surface_t *s, const fl_mark_t *m, tiku_rgb_t c,
                         int grow)
{
    float turn = m->air->track * (WSDK_PI / 180.0f);
    float fx = sinf(turn), fy = -cosf(turn);
    int x = m->x, y = m->y;

    if (!(m->air->has & FL_HAS_TRACK)) {
        tiku_fill_circle(s, x, y, 3 + grow / 2, c);
        return;
    }
    tiku_line(s, x + fl_round(5.0f * fx), y + fl_round(5.0f * fy),
              x - fl_round(5.0f * fx), y - fl_round(5.0f * fy), 2 + grow, c);
    for (int side = -1; side <= 1; side += 2) {
        float wx = -fy * (float)side, wy = fx * (float)side;
        tiku_line(s, x + fl_round(fx), y + fl_round(fy),
                  x + fl_round(5.0f * wx - 2.0f * fx),
                  y + fl_round(5.0f * wy - 2.0f * fy), 2 + grow, c);
        tiku_line(s, x - fl_round(4.0f * fx), y - fl_round(4.0f * fy),
                  x + fl_round(2.0f * wx - 6.0f * fx),
                  y + fl_round(2.0f * wy - 6.0f * fy), 1 + grow, c);
    }
}

/** @brief Return whether two rectangles share a pixel. */
static int fl_overlap(tiku_rect_t a, tiku_rect_t b)
{
    return a.x < b.x + b.w && b.x < a.x + a.w &&
           a.y < b.y + b.h && b.y < a.y + a.h;
}

/** @brief Return the colour of the map where there is no rain. */
static tiku_rgb_t fl_dry(void)
{
    return tiku_rgb_mix(TIKU_C_DOC, wsdk_color(TIKU_RGB(0x0e, 0x74, 0x90)), 14u);
}

/**
 * @brief Return the colour of a rain strength, 1 to FL_RAIN_CLASSES, over the
 *        colour @p under.
 */
static tiku_rgb_t fl_rain_colour(unsigned strength, tiku_rgb_t under)
{
    static const tiku_rgb_t rgb[FL_RAIN_CLASSES] = {
        TIKU_RGB(0x38, 0xbd, 0xf8), TIKU_RGB(0x02, 0x84, 0xc7),
        TIKU_RGB(0xea, 0xb3, 0x08), TIKU_RGB(0xe1, 0x1d, 0x48)
    };
    static const uint8_t cover[FL_RAIN_CLASSES] = { 60u, 115u, 125u, 135u };
    static const uint8_t grey[FL_RAIN_CLASSES] = { 26u, 52u, 80u, 110u };

    if (tiku_theme_achromatic()) {
        return tiku_rgb_mix(under, TIKU_C_TEXT, grey[strength - 1u]);
    }
    return tiku_rgb_mix(under, rgb[strength - 1u], cover[strength - 1u]);
}

/**
 * @brief Return a colour of the map in the theme: as far from the card's
 *        colour as it is from white on the tiles, with half of its hue.
 */
static tiku_rgb_t fl_map_ink(unsigned colour)
{
    uint32_t c = fl_map_rgb(colour);
    int part[3] = { (int)(c >> 16), (int)(c >> 8 & 255u), (int)(c & 255u) };
    int light = (299 * part[0] + 587 * part[1] + 114 * part[2]) / 1000;
    tiku_rgb_t base = tiku_rgb_mix(TIKU_C_DOC, TIKU_C_TEXT,
                                   (uint8_t)((255 - light) * 5 / 8));

    if (tiku_theme_achromatic()) return base;
    for (int i = 0; i < 3; i++) {
        int v = (int)(base >> (16 - 8 * i) & 255u) + (part[i] - light) / 2;
        part[i] = v < 0 ? 0 : v > 255 ? 255 : v;
    }
    return TIKU_RGB(part[0], part[1], part[2]);
}

/** @brief Set the rain of each pixel of the view, unless it is set already. */
static void fl_rain_lay(fl_app_t *st)
{
    uint8_t row[FL_MAP_W];
    float step = fl_step(st);
    uint32_t key = 1u + st->range + st->rain_serial * FL_RANGES;

    if (key == st->rain_key) return;
    st->rain_key = key;
    st->wet = 0u;
    for (int y = 0; y < FL_MAP_H; y++) {
        uint8_t *out = st->map + (size_t)y * FL_MAP_W;
        fl_rain_row(&st->rain, st->lat, st->lon,
                    (float)(FL_MAP_H / 2 - y) * step,
                    (float)-(FL_MAP_W / 2) * step, step, FL_MAP_W, row);
        for (int x = 0; x < FL_MAP_W; x++) {
            unsigned strength = fl_rain_class(row[x]);
            st->wet += strength != 0u;
            out[x] = (uint8_t)((out[x] & (FL_MAP_COLOUR | FL_MAP_KNOWN)) |
                               strength << FL_MAP_RAIN);
        }
    }
}

/** @brief Set a row of the map as a pinch shows it, from the view and, where
 *         that ends, from the wider one. */
static void fl_pinch_row(const fl_app_t *st, int y, uint8_t *out)
{
    memset(out, 0, FL_MAP_W);
    if (fl_view_copy(st->map, st->pinch / fl_step(st), y, 255u, out) > 0 &&
        st->wider) {
        (void)fl_view_copy(st->wider,
                           st->pinch / fl_range_step(st->wider_range), y, 255u,
                           out);
    }
}

/** @brief Draw the map and the rain, or an even ground without them. */
static void fl_draw_ground(tiku_surface_t *s, fl_app_t *st, tiku_rect_t r)
{
    tiku_rgb_t ink[(FL_RAIN_CLASSES + 1) << FL_MAP_RAIN];
    uint32_t line[FL_MAP_W];
    uint8_t row[FL_MAP_W];
    tiku_image_t image = { .px = line, .w = FL_MAP_W, .h = 1 };
    int rain = fl_rain_drawn(st), map = fl_map_drawn(st);

    if (!rain && !map) {
        tiku_fill(s, r, fl_dry());
        return;
    }
    if (rain) fl_rain_lay(st);
    for (unsigned i = 0u; i < sizeof ink / sizeof ink[0]; i++) {
        unsigned strength = i >> FL_MAP_RAIN;
        tiku_rgb_t c = map && (i & FL_MAP_KNOWN) ? fl_map_ink(i) : fl_dry();
        if (rain && strength != 0u) c = fl_rain_colour(strength, c);
        ink[i] = 0xff000000u | c;
    }
    for (int y = 0; y < FL_MAP_H; y++) {
        const uint8_t *in = st->map + (size_t)y * FL_MAP_W;

        if (st->pinch > 0.0f) {
            fl_pinch_row(st, y, row);
            in = row;
        }
        for (int x = 0; x < FL_MAP_W; x++) line[x] = ink[in[x]];
        tiku_paint_image(s, &image, (tiku_rect_t){ r.x, r.y + y, r.w, 1 }, r);
    }
}

/** @brief Return whether marks and texts need an edge to stand out. */
static int fl_busy(const fl_app_t *st)
{
    return fl_map_drawn(st) || (fl_rain_drawn(st) && st->wet != 0u);
}

/** @brief Draw a text of the map, with an edge around it if it needs one. */
static void fl_label(tiku_surface_t *s, const fl_app_t *st, int x, int y,
                     const char *text, tiku_rgb_t ink)
{
    const tiku_font_t *sf = wsdk_small_font();

    if (fl_busy(st)) {
        for (int i = 0; i < 9; i++) {
            if (i != 4) wsdk_text(s, sf, x + i % 3 - 1, y + i / 3 - 1, text,
                                  fl_dry());
        }
    }
    wsdk_text(s, sf, x, y, text, ink);
}

/** @brief Draw the letter i in a circle, the button of the credits. */
static void fl_draw_info(tiku_surface_t *s, tiku_rect_t r, tiku_rgb_t edge)
{
    tiku_rgb_t ink = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2, half = r.w / 2;

    tiku_fill_circle(s, cx, cy, half, TIKU_C_DOC);
    tiku_ring_arc(s, cx, cy, half, half - 1, 1000, edge);
    tiku_fill(s, (tiku_rect_t){ cx - 1, cy - 4, 2, 2 }, ink);
    tiku_fill(s, (tiku_rect_t){ cx - 1, cy - 1, 2, 6 }, ink);
}

/**
 * @brief Draw the ground, the rings, their labels and, at the lower right,
 *        the map's credit or the button that it folds into.
 *        @p used receives the FL_FIXED rectangles that the labels cover.
 */
static void fl_draw_map(tiku_surface_t *s, fl_app_t *st, const fl_layout_t *l,
                        tiku_rgb_t accent, tiku_rect_t *used)
{
    const tiku_font_t *sf = wsdk_small_font();
    tiku_rgb_t ring = tiku_rgb_mix(TIKU_C_DOC, accent, 110u);
    tiku_rgb_t cross = tiku_rgb_mix(TIKU_C_DOC, accent, 60u);
    const tiku_rect_t info = { l->map.x + l->map.w - 3 - FL_INFO_PX,
                               l->map.y + l->map.h - 3 - FL_INFO_PX,
                               FL_INFO_PX, FL_INFO_PX };
    unsigned named = fl_named(st);
    float grown = fl_range_step(named) / fl_drawn_step(st);
    int ring_r[2] = { fl_round(0.5f * FL_RADIUS * grown),
                      fl_round((float)FL_RADIUS * grown) };
    const char *text[FL_FIXED] = {
        "N", fl_ring_label[named][0], fl_ring_label[named][1],
        st->credit == FL_CREDIT_LINE ? FL_MAP_CREDIT : ""
    };

    fl_draw_ground(s, st, l->map);
    tiku_hline(s, l->map.x, l->cy, l->map.w, cross);
    tiku_line(s, l->cx, l->map.y, l->cx, l->map.y + l->map.h - 1, 1, cross);
    for (int i = 0; i < 2; i++) {
        tiku_ring_arc(s, l->cx, l->cy, ring_r[i], ring_r[i] - 1, 1000, ring);
    }
    if (fl_map_drawn(st)) {
        tiku_fill_circle(s, l->cx, l->cy, 6, fl_dry());
        tiku_fill_circle(s, l->cx, l->cy, 4, TIKU_C_TEXT);
    } else {
        tiku_fill_circle(s, l->cx, l->cy, 2, TIKU_C_TEXT);
    }
    for (int i = 0; i < FL_FIXED; i++) {
        int w = tiku_text_width(sf, text[i]);
        used[i] = (tiku_rect_t){ i == 0 ? l->cx - w / 2 : l->cx - 3 - w,
                                 l->map.y + 3, w, sf->height };
        if (i == 1 || i == 2) {
            used[i].y = l->cy + ring_r[i - 1] - sf->height;
        } else if (i == FL_FIXED - 1) {
            used[i].x = l->map.x + l->map.w - 3 - w;
            used[i].y = l->map.y + l->map.h - 2 - sf->height;
        }
        fl_label(s, st, used[i].x, used[i].y, text[i],
                 tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
    }
    if (st->credit != FL_CREDIT_LINE) {
        used[FL_FIXED - 1] = info;
        fl_draw_info(s, info, ring);
    }
}

/**
 * @brief Name the chosen aircraft and then the nearest ones, leaving out a
 *        name that would cover a label of the map or another name. The
 *        chosen aircraft's name may cover marks. @p used holds the FL_FIXED
 *        rectangles of the map and has room for FL_NAMES more.
 *
 * Over a map, whose own names are grey, all have the ink of the chosen one.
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
                int clear = r.x >= l->map.x + 2 &&
                            r.x + w <= l->map.x + l->map.w - 2 &&
                            r.y >= l->map.y + 1 &&
                            r.y + r.h <= l->map.y + l->map.h - 1;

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
                fl_label(s, st, r.x, r.y, name,
                         chosen || fl_map_drawn(st)
                             ? TIKU_C_TEXT
                             : tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
                break;
            }
        }
    }
}

/** @brief Write a line of the description and move @p y below it. */
static void fl_line(tiku_surface_t *s, const fl_layout_t *l, int *y,
                    const tiku_font_t *f, const char *text, tiku_rgb_t ink)
{
    char fitted[72];

    wsdk_fit_text(f, text, l->detail.w, fitted, sizeof fitted);
    wsdk_text(s, f, l->detail.x, *y + (FL_LINE_H - f->height) / 2, fitted, ink);
    *y += FL_LINE_H;
}

/** @brief Write the airline of a flight, and the cities of its route. */
static void fl_draw_flight(tiku_surface_t *s, const fl_app_t *st,
                           const fl_layout_t *l, int *y, const char *flight)
{
    const tiku_font_t *sf = wsdk_small_font();
    const fl_route_t *route = fl_route_find(st->routes, flight);
    char text[64];

    if (fl_airline(flight, text, sizeof text)) {
        fl_line(s, l, y, sf, text, TIKU_C_TEXT);
    }
    if (route && route->from[0]) {
        snprintf(text, sizeof text, "From %s", route->from);
        fl_line(s, l, y, sf, text, TIKU_C_TEXT);
        snprintf(text, sizeof text, "To %s", route->to);
        fl_line(s, l, y, sf, text, TIKU_C_TEXT);
    } else {
        fl_line(s, l, y, sf, fl_route_text(st, route),
                tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
    }
}

/** @brief Write an aircraft's altitude. */
static void fl_height_text(const fl_air_t *a, char *out, size_t cap)
{
    int ft = fl_round(a->alt_ft);

    if (!(a->has & FL_HAS_ALT)) {
        snprintf(out, cap, "Altitude unknown");
    } else if (ft >= 1000) {
        snprintf(out, cap, "%d,%03d ft", ft / 1000, ft % 1000);
    } else {
        snprintf(out, cap, "%d ft", ft);
    }
}

/** @brief Write an aircraft's distance and direction from the place. */
static void fl_away_text(const fl_app_t *st, const fl_mark_t *m, char *out,
                         size_t cap)
{
    char num[16];
    float east, north;

    fl_where(m->air, fl_since(st), &east, &north);
    wnet_fmt_fixed(m->away, 1, num, sizeof num);
    snprintf(out, cap, "%s nm %s", num, fl_compass(east, north));
}

/**
 * @brief Return the minutes that an aircraft needs to the end of its route,
 *        or -1 if that cannot be told.
 *
 * It is taken to go straight there at its speed, and to need a minute for
 * each FL_DESCENT_FT of its altitude. One that is still low, with more than
 * 200 nautical miles to go, is taken to fly at FL_CRUISE_KT or more.
 */
static int fl_minutes_left(const fl_app_t *st, const fl_air_t *a,
                           const fl_route_t *route)
{
    float speed = a->speed_kt, left, min, east, north, wide;

    if (!route || !route->from[0] || !(a->has & FL_HAS_SPEED) ||
        speed < FL_FLYING_KT) {
        return -1;
    }
    fl_where(a, fl_since(st), &east, &north);
    north = st->lat + north / FL_NM_PER_DEG;
    wide = cosf(0.5f * (st->lat + north) * (WSDK_PI / 180.0f));
    east = st->lon + east / (FL_NM_PER_DEG * (wide > 0.01f ? wide : 0.01f));
    left = fl_between(fl_spot(north, east), route->end);
    if (left > 200.0f && speed < FL_CRUISE_KT && (a->has & FL_HAS_ALT) &&
        a->alt_ft < 28000.0f) {
        speed = FL_CRUISE_KT;
    }
    min = 60.0f * left / speed;
    if ((a->has & FL_HAS_ALT) && min < a->alt_ft / FL_DESCENT_FT) {
        min = a->alt_ft / FL_DESCENT_FT;
    }
    return fl_round(min);
}

/**
 * @brief Write what an aircraft is doing: an emergency, the start or the end
 *        of its flight, the time left to its destination, or its climb.
 */
static void fl_doing_text(const fl_app_t *st, const fl_air_t *a,
                          const fl_route_t *route, char *out, size_t cap)
{
    int min = fl_minutes_left(st, a, route);
    int known = (a->has & FL_HAS_CLIMB) != 0;
    int up = known && a->climb >= 250.0f, down = known && a->climb <= -250.0f;

    if (fl_emergency(a)) {
        snprintf(out, cap, "Emergency, squawk %s", a->squawk);
    } else if (min >= 0 && up &&
               fl_between(fl_spot(a->lat, a->lon), route->start) < 40.0f) {
        snprintf(out, cap, "Just took off");
    } else if (min >= 0 && down && min <= 12) {
        snprintf(out, cap, min > 0 ? "Landing in about %d min" : "Landing", min);
    } else if (min >= 60) {
        min = (min + 5) / 10 * 10;
        snprintf(out, cap, min % 60 ? "About %d h %d min left"
                                    : "About %d h left", min / 60, min % 60);
    } else if (min > 0) {
        if (min >= 15) min = (min + 2) / 5 * 5;
        snprintf(out, cap, "About %d min left", min);
    } else {
        snprintf(out, cap, "%s", up ? "Climbing" : down ? "Descending"
                                 : known ? "Level" : "");
    }
}

/** @brief Describe an aircraft in at most FL_LINES lines. */
static void fl_draw_detail(tiku_surface_t *s, const fl_app_t *st,
                           const fl_layout_t *l, const fl_mark_t *m)
{
    const fl_air_t *a = m->air;
    const tiku_font_t *sf = wsdk_small_font();
    tiku_rgb_t quiet = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    char text[64], num[32];
    int y = l->detail.y;

    fl_line(s, l, &y, tiku_font_bold(), fl_name(a),
            tiku_theme_achromatic() ? TIKU_C_TEXT : fl_colour(st, a));
    if (fl_is_airline(a->flight)) fl_draw_flight(s, st, l, &y, a->flight);
    snprintf(text, sizeof text, "%s%s%s",
             a->type[0] ? a->type : "Type unknown",
             a->reg[0] ? "  " : "", a->reg);
    fl_line(s, l, &y, sf, text, quiet);

    fl_away_text(st, m, text, sizeof text);
    fl_line(s, l, &y, sf, text, TIKU_C_TEXT);

    fl_height_text(a, num, sizeof num);
    snprintf(text, sizeof text, "%s%s", num,
             !(a->has & FL_HAS_ALT) || !(a->has & FL_HAS_CLIMB) ? ""
             : a->climb >= 250.0f ? ", climbing"
             : a->climb <= -250.0f ? ", descending" : ", level");
    fl_line(s, l, &y, sf, text, TIKU_C_TEXT);
    if (a->has & FL_HAS_SPEED) {
        snprintf(text, sizeof text, "%d kt", fl_round(a->speed_kt));
        fl_line(s, l, &y, sf, text, TIKU_C_TEXT);
    }
    if (a->squawk[0]) {
        snprintf(text, sizeof text, "Squawk %s", a->squawk);
        fl_line(s, l, &y, sf, text,
                fl_emergency(a) ? wsdk_color(TIKU_RGB(0xdc, 0x26, 0x26))
                                : quiet);
    }
}

/** @brief Write a row's line: @p left as far as @p right leaves room. */
static void fl_row_line(tiku_surface_t *s, tiku_rect_t r, const char *left,
                        tiku_rgb_t ink, const char *right, tiku_rgb_t right_ink)
{
    const tiku_font_t *sf = wsdk_small_font();
    int w = right[0] ? tiku_text_width(sf, right) + 10 : 0;
    char fitted[96];

    wsdk_fit_text(sf, left, r.w - w, fitted, sizeof fitted);
    wsdk_text(s, sf, r.x, r.y, fitted, ink);
    if (w > 0) wsdk_text_right(s, sf, r, right, right_ink);
}

/**
 * @brief Draw a row of the list: the flight, its airline and type, and what
 *        it is doing; below them its cities, altitude and distance.
 */
static void fl_draw_row(tiku_surface_t *s, const fl_app_t *st,
                        const fl_layout_t *l, tiku_rect_t r, const fl_air_t *a,
                        int marked, tiku_rgb_t accent)
{
    const tiku_font_t *bold = tiku_font_bold(), *sf = wsdk_small_font();
    const fl_route_t *route = fl_route_find(st->routes, a->flight);
    tiku_rgb_t quiet = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    fl_mark_t m = fl_mark(st, l, a);
    char name[48], text[96], right[96], away[32];
    int in = r.x + 18, x;

    if (marked) tiku_fill(s, r, tiku_rgb_mix(TIKU_C_DOC, accent, 40u));
    tiku_hline(s, r.x, r.y + r.h - 1, r.w, wnet_rule());
    tiku_fill_circle(s, r.x + 9, r.y + 11, 4, fl_colour(st, a));

    wsdk_text(s, bold, in, r.y + 11 - bold->height / 2, fl_name(a),
              TIKU_C_TEXT);
    x = in + tiku_text_width(bold, fl_name(a)) + 10;
    (void)fl_airline(a->flight, name, sizeof name);
    snprintf(text, sizeof text, "%s%s%s", name,
             name[0] && a->type[0] ? ", " : "", a->type);
    fl_doing_text(st, a, route, right, sizeof right);
    fl_row_line(s, (tiku_rect_t){ x, r.y + 11 - sf->height / 2,
                                  r.x + r.w - 6 - x, sf->height },
                text, TIKU_C_TEXT, right,
                fl_emergency(a) ? wsdk_color(TIKU_RGB(0xdc, 0x26, 0x26))
                                : TIKU_C_TEXT);

    if (!fl_is_airline(a->flight)) {
        snprintf(text, sizeof text, "%s", a->reg);
    } else if (route && route->from[0]) {
        snprintf(text, sizeof text, "%s to %s", route->from, route->to);
    } else {
        snprintf(text, sizeof text, "%s", fl_route_text(st, route));
    }
    fl_height_text(a, name, sizeof name);
    fl_away_text(st, &m, away, sizeof away);
    snprintf(right, sizeof right, "%s, %s", name, away);
    fl_row_line(s, (tiku_rect_t){ in, r.y + 29 - sf->height / 2,
                                  r.x + r.w - 6 - in, sf->height },
                text, route && route->from[0] ? TIKU_C_TEXT : quiet, right,
                quiet);
}

/** @brief Draw the rows of the list in its window, and where it is
 *         scrolled to if it has more. */
static void fl_draw_list(tiku_surface_t *s, const fl_app_t *st,
                         const fl_layout_t *l, const fl_air_t *described,
                         tiku_rgb_t accent)
{
    tiku_rect_t r = l->list;
    int all = st->listed * FL_ROW_H;

    tiku_clip_set(s, r);
    if (s->clip.w > 0 && s->clip.h > 0) {
        if (st->listed == 0u) {
            wsdk_text(s, wsdk_small_font(), r.x, r.y + 4,
                      st->have_air ? "No aircraft on the map"
                                   : "No aircraft loaded",
                      tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
        }
        for (int i = st->scroll / FL_ROW_H; i * FL_ROW_H < all; i++) {
            const fl_air_t *a = fl_listed(st, i);
            tiku_rect_t row = { r.x, r.y + i * FL_ROW_H - st->scroll,
                                r.w - 8, FL_ROW_H };

            if (row.y >= r.y + r.h) break;
            fl_draw_row(s, st, l, row, a, a == described, accent);
        }
        if (all > r.h) {
            int len = r.h * r.h / all;

            tiku_fill(s, (tiku_rect_t){ r.x + r.w - 4,
                                        r.y + st->scroll * r.h / all, 4, len },
                      tiku_rgb_mix(TIKU_C_DOC, accent, 110u));
        }
    }
    tiku_clip_reset(s);
}

/** @brief Draw the colours of altitude and rain. */
static void fl_draw_legend(tiku_surface_t *s, const fl_app_t *st,
                           const fl_layout_t *l)
{
    const tiku_font_t *sf = wsdk_small_font();
    tiku_rgb_t quiet = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    int y = l->rain.y + FL_NOTE_H + 2;
    char text[48];

    wsdk_text(s, sf, l->heights.x, l->heights.y, "Altitude", quiet);
    for (int i = 0; i < 4; i++) {
        int x = l->heights.x + i % 2 * (l->heights.w / 2);
        int top = l->heights.y + (1 + i / 2) * FL_NOTE_H;
        tiku_fill_circle(s, x + 3, top + sf->height / 2, 3,
                         fl_band_colour((unsigned)i));
        wsdk_text(s, sf, x + 11, top, fl_band_label[i], quiet);
    }
    fl_rain_text(st, text, sizeof text);
    wsdk_text(s, sf, l->rain.x, l->rain.y, text, quiet);
    for (int i = 0; i < FL_RAIN_CLASSES; i++) {
        int x = l->rain.x + i * l->rain.w / FL_RAIN_CLASSES;
        int end = l->rain.x + (i + 1) * l->rain.w / FL_RAIN_CLASSES;
        tiku_fill(s, (tiku_rect_t){ x, y, end - x, 9 },
                  fl_rain_colour((unsigned)i + 1u, fl_dry()));
    }
    wsdk_text(s, sf, l->rain.x, y + 10, "Light", quiet);
    wsdk_text_right(s, sf, (tiku_rect_t){ l->rain.x, y + 10, l->rain.w,
                                          sf->height }, "Heavy", quiet);
}

/** @brief List the sources over the lower part of the map. */
static void fl_draw_credits(tiku_surface_t *s, const fl_app_t *st,
                            const fl_layout_t *l, tiku_rgb_t edge)
{
    static const char *const source[] = {
        "Aircraft: adsb.lol", "Aircraft: adsb.fi", "Aircraft: receiver", ""
    };
    const tiku_font_t *sf = wsdk_small_font();
    const char *text[] = {
        st->tiles[0] ? "Map: " FL_MAP_CREDIT : "",
        st->tiles[0] ? "openstreetmap.org/copyright" : "",
        source[st->source], "Routes: adsb.lol", "Rain: RainViewer",
        fl_place_credit(st)
    };
    const int most = (int)(sizeof text / sizeof text[0]);
    int lines = 0, w = 0;
    tiku_rect_t r;

    for (int i = 0; i < most; i++) {
        int wide = tiku_text_width(sf, text[i]);
        lines += text[i][0] != '\0';
        if (wide > w) w = wide;
    }
    r = (tiku_rect_t){ l->map.x + l->map.w - w - 19,
                       l->map.y + l->map.h - lines * FL_NOTE_H - 13, w + 16,
                       lines * FL_NOTE_H + 10 };
    tiku_fill(s, r, TIKU_C_DOC);
    tiku_frame(s, r, edge);
    for (int i = 0, y = r.y + 5; i < most; i++) {
        if (text[i][0] == '\0') continue;
        wsdk_text(s, sf, r.x + 8, y + (FL_NOTE_H - sf->height) / 2, text[i],
                  TIKU_C_TEXT);
        y += FL_NOTE_H;
    }
}

/** @brief Return whether the desktop lets the widget change its size. */
static int fl_can_grow(const fl_app_t *st)
{
    return st->core.win.services->resize != NULL;
}

/** @brief Return whether a zoom button leads to another range: the first to
 *         a closer one, the second to a farther one. */
static int fl_can_zoom(const fl_app_t *st, int button)
{
    return button == 0 ? st->range > 0u : st->range + 1u < FL_RANGES;
}

/** @brief Draw the range between its two buttons. */
static void fl_draw_zoom(tiku_surface_t *s, const fl_app_t *st,
                         const fl_layout_t *l)
{
    const tiku_font_t *sf = wsdk_small_font();
    const tiku_font_t *bold = tiku_font_bold();
    const char *nm = fl_ring_label[fl_named(st)][1];
    int mid = l->range.x + l->range.w / 2;

    for (int i = 0; i < 2; i++) {
        tiku_rect_t r = l->zoom[i];
        int on = fl_can_zoom(st, i), cx = r.x + r.w / 2, cy = r.y + r.h / 2;
        tiku_rgb_t ink = on ? TIKU_C_TEXT : tiku_dim(TIKU_C_TEXT, TIKU_C_PANEL);

        tiku_ui_button(s, r, "", !on ? TIKU_S_DISABLED
                                 : st->pressed == i ? TIKU_S_PRESSED : 0u);
        tiku_fill(s, (tiku_rect_t){ cx - 6, cy - 1, 13, 2 }, ink);
        if (i == 0) tiku_fill(s, (tiku_rect_t){ cx - 1, cy - 7, 2, 13 }, ink);
    }
    wsdk_text(s, sf, mid - tiku_text_width(sf, "Zoom") / 2, l->range.y + 3,
              "Zoom", tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
    wsdk_text(s, bold, mid - tiku_text_width(bold, nm) / 2, l->range.y + 19, nm,
              TIKU_C_TEXT);
}

/** @brief Draw the map and the aircraft on it, unless the clip has no part
 *         of them. */
static void fl_draw_view(tiku_surface_t *s, fl_app_t *st, const fl_layout_t *l,
                         const fl_mark_t *marks, unsigned count,
                         tiku_rgb_t accent)
{
    const fl_air_t *described = fl_described(st, marks, count);
    tiku_rect_t used[FL_FIXED + FL_NAMES];
    tiku_rgb_t round = described && strcmp(described->hex, st->chosen) == 0
                           ? TIKU_C_TEXT
                           : tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);

    tiku_clip_set(s, l->map);
    if (s->clip.w > 0 && s->clip.h > 0) {
        fl_draw_map(s, st, l, accent, used);
        fl_draw_names(s, st, l, marks, count, used);
        for (unsigned i = count; i-- > 0u;) {
            if (fl_busy(st)) fl_draw_mark(s, &marks[i], fl_dry(), 2);
            fl_draw_mark(s, &marks[i], fl_colour(st, marks[i].air), 0);
            if (marks[i].air == described) {
                tiku_ring_arc(s, marks[i].x, marks[i].y, 9, 8, 1000, round);
            }
        }
        if (st->credit == FL_CREDIT_ALL) {
            fl_draw_credits(s, st, l, tiku_rgb_mix(TIKU_C_DOC, accent, 110u));
        }
    }
    tiku_clip_reset(s);
}

/** @brief Take the window's size, which the desktop may change too. */
static void fl_follow_size(fl_app_t *st, int w, int h)
{
    uint8_t wide = w >= FL_WIDE_W && h >= FL_WIDE_H;

    st->core.win.w = w;
    st->core.win.h = h;
    if (wide == st->wide) return;
    st->wide = wide;
    st->row_pressed = st->dragging = 0u;
    st->scroll = 0;
    if (wide) {
        fl_layout_t l = fl_layout(st);

        fl_list(st);
        fl_reveal(st, &l);
    }
}

/** @brief Draw the map and the parts beside and below it. */
static void fl_paint(void *ctx, uint32_t id, tiku_surface_t *s)
{
    fl_app_t *st = ctx;
    fl_layout_t l;
    fl_mark_t marks[FL_ROWS];
    unsigned count;
    const fl_table_t *t = &st->table[st->live];
    const fl_air_t *described;
    tiku_rgb_t accent = wsdk_color(TIKU_RGB(0x0e, 0x74, 0x90));
    char badge[12];

    (void)id;
    fl_follow_size(st, s->w, s->h);
    l = fl_layout(st);
    count = fl_marks(st, &l, marks);
    described = fl_described(st, marks, count);
    snprintf(badge, sizeof badge, "%u%s", count,
             fl_table_short(t, fl_reach(st)) ? "+" : "");
    wnet_paint_frame(s, &l.frame, (tiku_rect_t){ 0, 0, s->w, s->h }, "Flights",
                     st->have_air ? badge : NULL, accent, fl_caption(st),
                     st->core.status, st->core.sync_pressed);
    if (fl_can_grow(st)) {
        tiku_ui_symbol_button(s, l.grow, st->wide ? TIKU_SYMBOL_SHRINK
                                                  : TIKU_SYMBOL_EXPAND,
                              st->grow_pressed ? TIKU_S_PRESSED : 0u);
    }
    fl_draw_view(s, st, &l, marks, count, accent);
    tiku_frame(s, l.map, tiku_rgb_mix(TIKU_C_DOC, accent, 110u));
    fl_draw_legend(s, st, &l);
    fl_draw_zoom(s, st, &l);

    if (st->wide) {
        fl_draw_list(s, st, &l, described, accent);
    } else if (described) {
        fl_mark_t m = fl_mark(st, &l, described);
        fl_draw_detail(s, st, &l, &m);
    } else {
        int y = l.detail.y;
        fl_line(s, &l, &y, wsdk_small_font(),
                st->have_air ? "No aircraft on the map" : "No aircraft loaded",
                tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
    }
}

/*---------------------------------------------------------------------------*/
/* ROUTE REQUESTS                                                            */
/*---------------------------------------------------------------------------*/

/** @brief Return whether an aircraft's flight has a route to be read. */
static int fl_route_missing(const fl_app_t *st, const fl_air_t *a,
                            int64_t now_us)
{
    const fl_route_t *route;

    if (!fl_is_airline(a->flight)) return 0;
    route = fl_route_find(st->routes, a->flight);
    return !route || WNET_UNITS(now_us) - route->read >= FL_ROUTE_AGE;
}

/**
 * @brief Return the aircraft whose flight's route is to be requested now, or
 *        NULL: the one described, and with the list FL_LIST_ROUTES rows from
 *        the first one in sight, going on at the top after the last.
 */
static const fl_air_t *fl_route_wanted(fl_app_t *st, int64_t now_us)
{
    const fl_air_t *a;
    int rows = st->listed < FL_LIST_ROUTES ? st->listed : FL_LIST_ROUTES;

    if (!st->route_sched.armed) wnet_sched_now(&st->route_sched, now_us);
    if (!st->have_air || !wnet_sched_due(&st->route_sched, now_us)) return NULL;
    {
        fl_layout_t l = fl_layout(st);
        fl_mark_t marks[FL_ROWS];
        a = fl_described(st, marks, fl_marks(st, &l, marks));
    }
    if (a && fl_route_missing(st, a, now_us)) return a;
    for (int i = 0; st->wide && i < rows; i++) {
        a = fl_listed(st, (st->scroll / FL_ROW_H + i) % st->listed);
        if (fl_route_missing(st, a, now_us)) return a;
    }
    st->route_sched.due = WNET_UNITS(now_us) + 1u;
    return NULL;
}

/** @brief Request the route of an aircraft's flight. */
static void fl_route_start(fl_app_t *st, const fl_air_t *a, int64_t now_us)
{
    char url[96];

    st->ask = FL_ASK_ROUTE;
    st->body_len = 0u;
    memset(&st->route, 0, sizeof st->route);
    memcpy(st->route.flight, a->flight, sizeof st->route.flight);
    st->route_lat = a->lat;
    st->route_lon = a->lon;
    st->route_track = (a->has & FL_HAS_TRACK) ? a->track : -1.0f;
    fl_route_url(a->flight, url, sizeof url);
    if (!wnet_fetch_start(&st->core.fetch, url)) {
        wnet_sched_failed(&st->route_sched, now_us, 900u);
    }
}

/** @brief Redraw the list alone. */
static void fl_redraw_list(fl_app_t *st, int64_t now_us)
{
    fl_layout_t l = fl_layout(st);

    st->listed_us = now_us;
    wsdk_redraw_part(&st->core.win, l.list);
}

/**
 * @brief Keep the route received. The service has no file, status 404, for a
 *        flight that it does not know, which is kept as unknown.
 */
static void fl_route_done(fl_app_t *st, int ok, unsigned status,
                          int64_t now_us)
{
    st->body[st->body_len] = '\0';
    ok = ok && wnet_json_find(st->body, "_airports") != NULL;
    if (!ok && status != 404u) {
        wnet_sched_failed(&st->route_sched, now_us, 900u);
    } else {
        if (ok) {
            (void)fl_route_read(st->body, st->route_lat, st->route_lon,
                                st->route_track, &st->route);
        }
        st->route.read = WNET_UNITS(now_us);
        fl_route_keep(st->routes, &st->route);
        wnet_sched_ok(&st->route_sched, now_us,
                      st->wide ? FL_LIST_GAP : FL_ROUTE_GAP);
    }
    if (st->wide) fl_redraw_list(st, now_us);
    else wsdk_redraw(&st->core.win);
}

/*---------------------------------------------------------------------------*/
/* EVENTS AND LIFECYCLE                                                      */
/*---------------------------------------------------------------------------*/

/**
 * @brief Show another range, and request its map, the rain image that covers
 *        it and the aircraft it adds unless the service has refused those.
 */
static void fl_set_range(fl_app_t *st, unsigned range)
{
    st->range = (uint8_t)range;
    st->range_unsaved = 1u;
    st->settled_us = st->core.last_poll_us + FL_SETTLE_US;
    if (st->wide) fl_list(st);
    fl_map_show(st, st->core.last_poll_us);
    if (st->have_air && fl_need_nm(st) > st->loaded_nm && !st->limited &&
        st->source != FL_SRC_URL) {
        wnet_sched_now(&st->core.sched, st->core.last_poll_us);
    }
    if (fl_rain_wanted(st)) {
        st->frame_known = 1u;
        wnet_sched_now(&st->rain_sched, st->core.last_poll_us);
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

/**
 * @brief Act on a tap of the map: close the list of the sources if it is
 *        open, open it from its button, or else choose an aircraft.
 */
static void fl_tap(fl_app_t *st, const fl_layout_t *l, int x, int y)
{
    if (st->credit == FL_CREDIT_ALL) {
        st->credit = FL_CREDIT_NONE;
    } else if (wsdk_pt_in(l->info, x, y)) {
        st->credit = FL_CREDIT_ALL;
        st->credit_end = st->core.last_poll_us + FL_LIST_US;
    } else {
        fl_choose(st, l, x, y);
        if (st->wide) fl_reveal(st, l);
        if (!st->route_sched.failed) {
            wnet_sched_now(&st->route_sched, st->core.last_poll_us);
        }
    }
}

/** @brief Zoom one range closer and return 1 if a tap of the map follows
 *         another at the same place. */
static int fl_double_tap(fl_app_t *st, const tiku_event_t *ev)
{
    int64_t gap = ev->time_us - st->tap_us;
    long dx = ev->x - st->tap_x, dy = ev->y - st->tap_y;
    int second = st->tap_us != 0 && gap >= 0 && gap < FL_DOUBLE_US &&
                 dx * dx + dy * dy <= (long)FL_DOUBLE_PX * FL_DOUBLE_PX &&
                 st->credit != FL_CREDIT_ALL && fl_can_zoom(st, 0);

    st->tap_us = second ? 0 : ev->time_us;
    st->tap_x = ev->x;
    st->tap_y = ev->y;
    if (second) fl_set_range(st, st->range - 1u);
    return second;
}

/**
 * @brief Keep a view for the edges of a map that a pinch makes reach farther
 *        than the range does: of the closest range with a view that covers
 *        it, or else of the farthest one.
 */
static void fl_pinch_edges(fl_app_t *st)
{
    unsigned need = st->range, at = FL_RANGES;

    while (need + 1u < FL_RANGES && fl_range_step(need) < st->pinch) need++;
    if (need == st->wider_for) return;
    st->wider_for = (uint8_t)need;
    if (need == st->range || !fl_map_drawn(st)) return;
    for (unsigned i = need; i < FL_RANGES && at == FL_RANGES; i++) {
        if (fl_map_find(st, i) && st->packed[i].done == FL_WHOLE) at = i;
    }
    for (unsigned i = need - 1u; i > st->range && at == FL_RANGES; i--) {
        if (fl_map_find(st, i) && st->packed[i].done == FL_WHOLE) at = i;
    }
    if (at == FL_RANGES || (st->wider && at == st->wider_range)) return;
    if (!st->wider) st->wider = malloc(sizeof st->map);
    if (!st->wider) return;
    fl_map_unpack(st->packed[at].bytes, st->packed[at].len, st->wider);
    st->wider_range = (uint8_t)at;
}

/** @brief Return the range nearest to what a pinch shows, which is another
 *         one than before if the fingers have moved enough. */
static unsigned fl_pinch_range(const fl_app_t *st)
{
    float was = fl_step(st);
    unsigned to = 0u;

    while (to + 1u < FL_RANGES &&
           st->pinch * st->pinch > fl_range_step(to) * fl_range_step(to + 1u)) {
        to++;
    }
    if (to == st->range && st->pinch > was * FL_PINCH_LEAST &&
        fl_can_zoom(st, 1)) {
        to++;
    } else if (to == st->range && st->pinch * FL_PINCH_LEAST < was &&
               fl_can_zoom(st, 0)) {
        to--;
    }
    return to;
}

/** @brief End a pinch, with the range that it leads to if @p take is set. */
static void fl_pinch_end(fl_app_t *st, int take)
{
    if (st->pinch <= 0.0f) return;
    st->pinch = 0.0f;
    free(st->wider);
    st->wider = NULL;
    if (take && st->pinch_to != st->range) fl_set_range(st, st->pinch_to);
    wsdk_redraw(&st->core.win);
}

/** @brief Zoom the map with two fingers, the first of which pressed it. */
static void fl_pinch(fl_app_t *st, const fl_layout_t *l, const tiku_event_t *ev)
{
    int apart = ev->dx > FL_PINCH_PX ? ev->dx : FL_PINCH_PX;
    int landed = ev->dy > FL_PINCH_PX ? ev->dy : FL_PINCH_PX;
    float least = fl_range_step(0u), most = fl_range_step(FL_RANGES - 1u);
    unsigned named = fl_named(st);

    if (ev->button == 0u) {
        fl_pinch_end(st, 1);
        return;
    }
    if (!st->map_pressed) return;
    if (st->pinch <= 0.0f) st->wider_for = st->range;
    st->map_pressed = 2u;
    st->tap_us = 0;
    st->pinch = fl_step(st) * (float)landed / (float)apart;
    if (st->pinch < least) st->pinch = least;
    if (st->pinch > most) st->pinch = most;
    st->pinch_to = (uint8_t)fl_pinch_range(st);
    st->settled_us = st->core.last_poll_us + FL_SETTLE_US;
    fl_pinch_edges(st);
    wsdk_redraw_part(&st->core.win, l->map);
    if (fl_named(st) != named) wsdk_redraw_part(&st->core.win, l->range);
}

/** @brief Return the zoom button at a position that can be used, or -1. */
static int fl_zoom_hit(const fl_app_t *st, const fl_layout_t *l, int x, int y)
{
    for (int i = 0; i < 2; i++) {
        if (wsdk_pt_in(l->zoom[i], x, y) && fl_can_zoom(st, i)) return i;
    }
    return -1;
}

/** @brief Redraw a zoom button after a change of its press. */
static void fl_redraw_button(fl_app_t *st, const fl_layout_t *l, int button)
{
    wsdk_redraw_part(&st->core.win, l->zoom[button]);
}

/** @brief Expand the window, or give it its first size again. */
static void fl_grow(fl_app_t *st)
{
    const tiku_app_services_t *v = st->core.win.services;

    if (v->resize(v->ctx, st->core.win.win_id, st->wide ? FL_W : FL_WIDE_W,
                  st->wide ? FL_H : FL_WIDE_H) != 0) {
        st->refused_us = st->core.last_poll_us + FL_REFUSED_US;
    } else if (!st->route_sched.failed) {
        wnet_sched_now(&st->route_sched, st->core.last_poll_us);
    }
    wsdk_redraw(&st->core.win);
}

/** @brief Follow a press on the button that expands the window. */
static void fl_grow_event(fl_app_t *st, const fl_layout_t *l,
                          const tiku_event_t *ev)
{
    uint8_t held = st->grow_pressed;
    int in = wsdk_icon_hit(l->grow, ev->x, ev->y);

    if (ev->type == TIKU_EVENT_POINTER_DOWN && ev->button == 1u) {
        st->grow_pressed = (uint8_t)(in && fl_can_grow(st));
    } else if (ev->type == TIKU_EVENT_POINTER_UP ||
               ev->type == TIKU_EVENT_DEACTIVATED) {
        st->grow_pressed = 0u;
    }
    if (st->grow_pressed != held) wsdk_redraw_part(&st->core.win, l->grow);
    if (held && in && ev->type == TIKU_EVENT_POINTER_UP) fl_grow(st);
}

/** @brief Scroll the list with the pointer, or choose the row tapped. */
static void fl_list_event(fl_app_t *st, const fl_layout_t *l,
                          const tiku_event_t *ev)
{
    int moved = ev->y - st->press_y, was = st->scroll;

    if (ev->type == TIKU_EVENT_POINTER_DOWN && ev->button == 1u) {
        st->dragging = 0u;
        st->row_pressed = (uint8_t)wsdk_pt_in(l->list, ev->x, ev->y);
        st->press_y = ev->y;
        st->press_scroll = st->scroll;
    } else if (ev->type == TIKU_EVENT_POINTER_MOVE) {
        if (st->row_pressed && (moved > FL_DRAG_PX || moved < -FL_DRAG_PX)) {
            st->row_pressed = 0u;
            st->dragging = 1u;
        }
        if (st->dragging) fl_scroll_to(st, l, st->press_scroll - moved);
    } else if (ev->type == TIKU_EVENT_WHEEL &&
               wsdk_pt_in(l->list, ev->x, ev->y)) {
        fl_scroll_to(st, l, st->scroll - ev->dy * FL_ROW_H);
    } else if (ev->type == TIKU_EVENT_POINTER_UP) {
        int row = (ev->y - l->list.y + st->scroll) / FL_ROW_H;

        if (st->row_pressed && row < st->listed) {
            memcpy(st->chosen, fl_listed(st, row)->hex, sizeof st->chosen);
            wsdk_redraw(&st->core.win);
        }
        st->row_pressed = st->dragging = 0u;
    } else if (ev->type == TIKU_EVENT_DEACTIVATED) {
        st->row_pressed = st->dragging = 0u;
    }
    if (st->scroll != was) fl_redraw_list(st, st->core.last_poll_us);
}

/** @brief Act on a press released where it began. */
static int fl_event(void *state, const tiku_event_t *ev)
{
    fl_app_t *st = state;
    fl_layout_t l = fl_layout(st);
    uint8_t held = st->core.sync_pressed;
    int synced;

    if (wsdk_common_event(&st->core.win, ev)) return 1;
    synced = wnet_sync_event(&l.frame, ev, &st->core.sync_pressed, NULL);
    if (st->core.sync_pressed != held) {
        wsdk_redraw_part(&st->core.win, l.frame.sync_btn);
    }
    if (synced) {
        st->answered = 0u;
        st->map_refused = 0u;
        wnet_sched_now(&st->map_sched, st->core.last_poll_us);
        wnet_sched_now(&st->route_sched, st->core.last_poll_us);
        wnet_sched_now(&st->core.sched, st->core.last_poll_us);
    }
    if (st->wide) fl_list_event(st, &l, ev);
    if (ev->type == TIKU_EVENT_POINTER_DOWN && ev->button == 1u) {
        st->pressed = (int8_t)fl_zoom_hit(st, &l, ev->x, ev->y);
        st->map_pressed = (uint8_t)wsdk_pt_in(l.map, ev->x, ev->y);
        if (st->pressed >= 0) fl_redraw_button(st, &l, st->pressed);
    } else if (ev->type == TIKU_EVENT_POINTER_UP) {
        int button = st->pressed;

        st->pressed = -1;
        if (button >= 0 && fl_zoom_hit(st, &l, ev->x, ev->y) == button) {
            fl_set_range(st, button == 0 ? st->range - 1u : st->range + 1u);
            wsdk_redraw(&st->core.win);
        } else if (button >= 0) {
            fl_redraw_button(st, &l, button);
        }
        fl_pinch_end(st, 1);
        if (st->map_pressed == 1u && wsdk_pt_in(l.map, ev->x, ev->y)) {
            if (!fl_double_tap(st, ev)) fl_tap(st, &l, ev->x, ev->y);
            wsdk_redraw(&st->core.win);
        }
        st->map_pressed = 0u;
    } else if (ev->type == TIKU_EVENT_PINCH) {
        fl_pinch(st, &l, ev);
    } else if (ev->type == TIKU_EVENT_DEACTIVATED) {
        int button = st->pressed;

        st->pressed = -1;
        if (button >= 0) fl_redraw_button(st, &l, button);
        fl_pinch_end(st, 0);
        st->map_pressed = 0u;
    }
    fl_grow_event(st, &l, ev);
    return 0;
}

/** @brief Redraw if a mark has moved by a pixel since it was drawn: all, or
 *         in the expanded window the map, and the list at times. */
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
        if (st->wide) {
            fl_layout_t l = fl_layout(st);

            wsdk_redraw_part(&st->core.win, l.map);
            if (now_us - st->listed_us >= FL_ROWS_US) {
                fl_redraw_list(st, now_us);
            }
        } else {
            wsdk_redraw(&st->core.win);
        }
    }
}

/** @brief Pass on the open request's reply and act on its end. */
static void fl_pump(fl_app_t *st, int64_t now_us)
{
    wnet_core_t *c = &st->core;
    uint32_t id = c->fetch.id;
    int rain = st->ask == FL_ASK_FRAME || st->ask == FL_ASK_RAIN;
    int tile = st->ask == FL_ASK_TILE, route = st->ask == FL_ASK_ROUTE;
    wnet_result_t res = wnet_fetch_pump(&c->fetch, fl_sink, st);

    if (res == WNET_LOST) {
        wnet_sched_lost(rain ? &st->rain_sched
                             : tile ? &st->map_sched
                             : route ? &st->route_sched : &c->sched, now_us);
    } else if (res == WNET_OK || res == WNET_FAILED) {
        tiku_app_http_status_t hs;
        tiku_app_http_poll(id, &hs);
        if (rain) fl_rain_done(st, res == WNET_OK, now_us);
        else if (tile) fl_map_done(st, res == WNET_OK, hs.status_code, now_us);
        else if (route) {
            fl_route_done(st, res == WNET_OK, hs.status_code, now_us);
        }
        else fl_done(st, res == WNET_OK, hs.status_code, now_us);
    }
}

/**
 * @brief Start the request that is due, but none right after a zoom, which
 *        another one may follow. The aircraft come first whenever they are
 *        due. After their first attempt follow the route of the aircraft
 *        described, the map and the rain.
 */
static void fl_request(fl_app_t *st, int64_t now_us)
{
    wnet_core_t *c = &st->core;

    if (now_us < st->settled_us) return;
    if (!st->have_geo && (st->kind == FL_PLACE_BARE || st->answered)) return;
    if (st->source != FL_SRC_BAD && wnet_sched_due(&c->sched, now_us) &&
        WNET_UNITS(now_us) - st->started >= FL_GAP) {
        if (!fl_start(st, now_us)) {
            wnet_sched_failed(&c->sched, now_us, fl_refresh[st->source]);
        }
    } else if (st->have_geo && (c->sched.synced || c->sched.failed)) {
        const fl_air_t *flown = fl_route_wanted(st, now_us);

        if (flown) {
            fl_route_start(st, flown, now_us);
            return;
        }
        if (!st->map_ready && !st->map_refused &&
            wnet_sched_due(&st->map_sched, now_us)) {
            if (!fl_map_start(st)) {
                fl_drop_png(st);
                wnet_sched_failed(&st->map_sched, now_us, 900u);
            }
            return;
        }
        if (!st->rain_sched.armed) {
            wnet_sched_first(&st->rain_sched, now_us, FL_SLOT);
            wnet_sched_now(&st->rain_sched, now_us);
        }
        if (wnet_sched_due(&st->rain_sched, now_us) &&
            fl_need_zoom(st) != 0 && !fl_rain_start(st)) {
            st->frame_known = 0u;
            wnet_sched_failed(&st->rain_sched, now_us, FL_RAIN_REFRESH);
        }
    }
}

/**
 * @brief Show the source of the map for a while when the window has its first
 *        one, and fold what is shown when its time is over.
 */
static void fl_credit(fl_app_t *st, int64_t now_us)
{
    if (!st->credited && fl_map_drawn(st)) {
        st->credited = 1u;
        st->credit = FL_CREDIT_LINE;
        st->credit_end = now_us + FL_CREDIT_US;
        wsdk_redraw(&st->core.win);
    } else if (st->credit != FL_CREDIT_NONE && now_us >= st->credit_end) {
        st->credit = FL_CREDIT_NONE;
        wsdk_redraw(&st->core.win);
    }
}

/**
 * @brief Write the range or one finished view to the store, when no zoom has
 *        been made for a while: a write holds up the window's events.
 */
static void fl_put_away(fl_app_t *st, int64_t now_us)
{
    unsigned range = 0u;

    if (st->pressed >= 0 || st->pinch > 0.0f ||
        now_us < st->settled_us + FL_SAVE_US) {
        return;
    }
    if (st->range_unsaved) {
        fl_save(st);
    } else if (st->maps_unsaved != 0u) {
        while ((st->maps_unsaved >> range & 1u) == 0u) range++;
        st->maps_unsaved &= (uint8_t)~(1u << range);
        fl_map_save(st, range);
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
        fl_pinch_end(st, 0);
        wnet_fetch_cancel(&c->fetch);
        wnet_sched_now(&c->sched, now_us);
        wsdk_redraw(&c->win);
    }
    fl_map_show(st, now_us);
    fl_map_stow(st);
    if (c->fetch.id != 0u) fl_pump(st, now_us);
    if (c->fetch.id == 0u) fl_request(st, now_us);
    fl_put_away(st, now_us);
    fl_credit(st, now_us);
    if (st->refused_us != 0 && now_us >= st->refused_us) {
        st->refused_us = 0;
        wsdk_redraw(&c->win);
    }
    fl_follow(st, now_us);
    wnet_core_caption(c, now_us);
}

/** @brief End the open request, write what is not saved and free the state. */
static void fl_stop(void *state)
{
    fl_app_t *st = state;

    if (!st) return;
    wnet_core_stop(&st->core);
    if (st->range_unsaved &&
        wsdk_file_stamp(FL_STORE_PATH) == st->core.cfg_stamp) {
        fl_save(st);
    }
    for (unsigned i = 0u; i < FL_RANGES; i++) {
        if ((st->maps_unsaved >> i & 1u) != 0u) fl_map_save(st, i);
    }
    fl_drop_png(st);
    fl_map_forget(st);
    free(st);
}

/** @brief Read the settings and open the window. */
static int fl_open(void **state, const tiku_app_services_t *services)
{
    fl_app_t *st = calloc(1u, sizeof *st);

    if (!st) return -1;
    st->pressed = -1;
    st->view_range = FL_RANGES;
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
