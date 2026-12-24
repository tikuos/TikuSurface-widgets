/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * quakes.c - Earthquakes widget
 *
 * Shows the six newest earthquakes of a US Geological Survey summary feed
 * with their magnitude, place, depth and age.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*---------------------------------------------------------------------------*/
/* INCLUDES                                                                  */
/*---------------------------------------------------------------------------*/

#include "widget_feedlist.h"

/*---------------------------------------------------------------------------*/
/* CONSTANTS                                                                 */
/*---------------------------------------------------------------------------*/

/*
 * Settings writes the summary feed to /data/ts/quakes as "feed": a name of
 * the form "<magnitude>_<period>", such as "4.5_day", "2.5_day",
 * "significant_week" or "4.5_week". An entry's title is "M <magnitude> -
 * <place>", its text holds the time of the event and georss:elev holds the
 * depth in metres below the surface as a negative number.
 */

#define QUAKES_BADGE_W  42

/*---------------------------------------------------------------------------*/
/* SOURCES                                                                   */
/*---------------------------------------------------------------------------*/

/** @brief Write the address of the summary feed named in the settings. */
static int quakes_source(const char *setting, unsigned i, char *url,
                         size_t url_cap, char *label, size_t label_cap)
{
    char tok[32];

    if (i != 0u || !wfl_token(setting, 0u, tok, sizeof tok)) return 0;
    for (const char *p = tok; *p != '\0'; p++) {
        if (!wfl_safe_char(*p) || *p == '-') return 0;
    }
    snprintf(url, url_cap,
             "https://earthquake.usgs.gov/earthquakes/feed/v1.0/summary/"
             "%s.atom", tok);
    if (label_cap > 0u) label[0] = '\0';
    return 1;
}

/*---------------------------------------------------------------------------*/
/* DRAWING                                                                   */
/*---------------------------------------------------------------------------*/

/**
 * @brief Write the feed title as the caption, without the agency prefix
 *        and the word "Earthquakes".
 */
static void quakes_caption(const wfl_t *w, char *out, size_t cap)
{
    const char *t = w->rows[0].feed_title;
    const char *word = strstr(t, " Earthquakes");

    if (strncmp(t, "USGS ", 5u) == 0) t += 5;
    if (word && word >= t) {
        snprintf(out, cap, "%.*s%s", (int)(word - t), t, word + 12);
    } else {
        snprintf(out, cap, "%s", t);
    }
}

/** @brief Colour for a magnitude: stronger events take a warmer colour. */
static tiku_rgb_t quakes_colour(float mag)
{
    if (mag < 5.0f) return TIKU_RGB(0xca, 0x8a, 0x04);
    if (mag < 6.0f) return TIKU_RGB(0xea, 0x58, 0x0c);
    if (mag < 7.0f) return TIKU_RGB(0xdc, 0x26, 0x26);
    return TIKU_RGB(0x93, 0x33, 0xea);
}

/**
 * @brief Draw the magnitude in a coloured box, then the place, the depth
 *        and the time since the event.
 */
static void quakes_row(tiku_surface_t *s, tiku_rect_t r, const wfl_row_t *row,
                       uint32_t now)
{
    const tiku_font_t *bold = tiku_font_bold();
    const wfeed_entry_t *e = &row->entry;
    const char *place = strstr(e->title, " - ");
    const char *stamp = strstr(e->body, "<dd>");
    tiku_rect_t badge = { r.x, r.y + (r.h - 24) / 2, QUAKES_BADGE_W, 24 };
    char mag_s[12], depth_s[28], age[16];
    float mag = 0.0f, elev = 0.0f;
    uint32_t when = stamp ? wnet_parse_time(stamp + 4) : 0u;
    int have_mag = e->title[0] == 'M' && e->title[1] == ' ' &&
                   wnet_parse_float(e->title + 2, &mag, NULL);

    if (when == 0u) when = wfl_entry_time(e, 0);
    wnet_age_text(now, when, age, sizeof age);
    if (have_mag) wnet_fmt_fixed(mag, 1, mag_s, sizeof mag_s);
    else snprintf(mag_s, sizeof mag_s, "?");
    depth_s[0] = '\0';
    if (wnet_parse_float(e->extra, &elev, NULL)) {
        char km[12];
        wnet_fmt_fixed(elev < 0.0f ? -elev / 1000.0f : 0.0f, 0, km, sizeof km);
        snprintf(depth_s, sizeof depth_s, "Depth %s km", km);
    }
    tiku_fill_round(s, badge, 5, TIKU_CORNER_ALL,
                    have_mag ? wsdk_color(quakes_colour(mag))
                             : tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
    tiku_text_centered(s, bold, badge, mag_s, TIKU_C_SELTEXT);
    wfl_two_lines(s, r, QUAKES_BADGE_W + 8, place ? place + 3 : e->title,
                  depth_s, age, 0);
}

static const wfl_spec_t quakes_spec = {
    .title      = "Quakes",
    .store_path = "/data/ts/quakes",
    .key        = "feed",
    .def        = "4.5_day",
    .accent     = TIKU_RGB(0xea, 0x58, 0x0c),
    .width      = 296,
    .row_h      = 38,
    .rows       = 6u,
    .slot       = 5u,
    .refresh    = 900u,
    .per_source = 0u,
    .source     = quakes_source,
    .row        = quakes_row,
    .caption    = quakes_caption
};

/*---------------------------------------------------------------------------*/
/* APPLICATION DESCRIPTOR                                                    */
/*---------------------------------------------------------------------------*/

/** @brief Open the list with this widget's sources and row. */
static int quakes_start(void **state, const tiku_app_services_t *services)
{
    return wfl_start(state, services, &quakes_spec);
}

static const tiku_app_descriptor_t quakes_desc = {
    .id    = "org.tikuos.widget.quakes",
    .name  = "Quakes",
    .start = quakes_start,
    .stop  = wfl_stop,
    .event = wfl_event,
    .tick  = wfl_tick
};

WSDK_EXPORT_APP(widget_quakes_app, quakes_desc);
