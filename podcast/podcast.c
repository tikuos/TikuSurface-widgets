/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * podcast.c - Podcast episodes widget
 *
 * Shows the five newest episodes of the podcast feed named in the settings
 * with their date and length.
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
 * Settings writes the feed address to /data/ts/podcast as "url". Podcast
 * feeds list every episode and can run to megabytes, so the request ends
 * after the fifth entry. itunes:duration holds the length as seconds or as
 * "H:MM:SS".
 */

/*---------------------------------------------------------------------------*/
/* SOURCES                                                                   */
/*---------------------------------------------------------------------------*/

/** @brief Take the feed address if it is an http or https URL. */
static int podcast_source(const char *setting, unsigned i, char *url,
                          size_t url_cap, char *label, size_t label_cap)
{
    size_t len = strlen(setting);

    if (i != 0u || len + 1u > url_cap) return 0;
    if (strncmp(setting, "https://", 8u) != 0 &&
        strncmp(setting, "http://", 7u) != 0) {
        return 0;
    }
    for (const char *p = setting; *p != '\0'; p++) {
        if ((unsigned char)*p <= ' ' || (unsigned char)*p >= 0x7fu) return 0;
    }
    memcpy(url, setting, len + 1u);
    if (label_cap > 0u) label[0] = '\0';
    return 1;
}

/*---------------------------------------------------------------------------*/
/* DRAWING                                                                   */
/*---------------------------------------------------------------------------*/

/** @brief Write the podcast's title as the caption line. */
static void podcast_caption(const wfl_t *w, char *out, size_t cap)
{
    snprintf(out, cap, "%s", w->rows[0].feed_title);
}

/**
 * @brief Write a length given as seconds or as colon-separated fields in
 *        minutes, or in hours and minutes from one hour up.
 */
static void podcast_length(const char *text, char *out, size_t cap)
{
    unsigned long part[3] = { 0u, 0u, 0u }, secs, mins;
    int parts = 0;
    const char *p = text;

    out[0] = '\0';
    while (parts < 3 && *p >= '0' && *p <= '9') {
        char *end;
        part[parts++] = strtoul(p, &end, 10);
        p = end;
        if (*p != ':') break;
        p++;
    }
    if (parts == 0) return;
    secs = parts == 1 ? part[0]
         : parts == 2 ? part[0] * 60u + part[1]
                      : part[0] * 3600u + part[1] * 60u + part[2];
    mins = (secs + 30u) / 60u;
    if (mins < 60u) snprintf(out, cap, "%lu min", mins);
    else snprintf(out, cap, "%lu h %02lu min", mins / 60u, mins % 60u);
}

/** @brief Draw the episode title, then its date and length. */
static void podcast_row(tiku_surface_t *s, tiku_rect_t r, const wfl_row_t *row,
                        uint32_t now)
{
    const wfeed_entry_t *e = &row->entry;
    uint32_t when = wfl_entry_time(e, 1);
    char day[16], age[16], sub[40], len[48];

    wnet_date_text(when, day, sizeof day);
    wnet_age_text(now, when, age, sizeof age);
    if (strcmp(day, age) == 0 || age[0] == '\0') {
        snprintf(sub, sizeof sub, "%s", day);
    } else {
        snprintf(sub, sizeof sub, "%s, %s ago", day, age);
    }
    podcast_length(e->extra, len, sizeof len);
    wfl_two_lines(s, r, 0, e->title, sub, len, 0);
}

static const wfl_spec_t podcast_spec = {
    .title      = "Podcast",
    .store_path = "/data/ts/podcast",
    .key        = "url",
    .def        = "https://podcasts.files.bbci.co.uk/p02nq0gn.rss",
    .accent     = TIKU_RGB(0x25, 0x63, 0xeb),
    .width      = 328,
    .row_h      = 42,
    .rows       = 5u,
    .slot       = 6u,
    .refresh    = 3600u,
    .per_source = 0u,
    .source     = podcast_source,
    .row        = podcast_row,
    .caption    = podcast_caption
};

/*---------------------------------------------------------------------------*/
/* APPLICATION DESCRIPTOR                                                    */
/*---------------------------------------------------------------------------*/

/** @brief Open the list with this widget's sources and row. */
static int podcast_start(void **state, const tiku_app_services_t *services)
{
    return wfl_start(state, services, &podcast_spec);
}

static const tiku_app_descriptor_t podcast_desc = {
    .id    = "org.tikuos.widget.podcast",
    .name  = "Podcast",
    .start = podcast_start,
    .stop  = wfl_stop,
    .event = wfl_event,
    .tick  = wfl_tick
};

WSDK_EXPORT_APP(widget_podcast_app, podcast_desc);
