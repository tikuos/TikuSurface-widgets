/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * releases.c - Software releases widget
 *
 * Shows the latest release of each GitHub repository named in the settings,
 * one row per repository, from the repository's release feed.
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
 * Settings writes the repositories to /data/ts/releases as "repos": up to
 * six "owner/name" tokens separated by spaces. Each repository costs one
 * request, which ends after the first entry of its feed.
 */

#define RELEASES_FRESH_SECS  (7 * 86400)

/*---------------------------------------------------------------------------*/
/* SOURCES                                                                   */
/*---------------------------------------------------------------------------*/

/**
 * @brief Write the release feed address of repository @p i. The list ends
 *        at the first token that is not "owner/name".
 */
static int releases_source(const char *setting, unsigned i, char *url,
                           size_t url_cap, char *label, size_t label_cap)
{
    char tok[WFL_LABEL_MAX];
    int slashes = 0;

    if (!wfl_token(setting, i, tok, sizeof tok)) return 0;
    for (const char *p = tok; *p != '\0'; p++) {
        if (*p == '/') {
            if (p == tok || p[1] == '\0') return 0;
            slashes++;
        } else if (!wfl_safe_char(*p)) {
            return 0;
        }
    }
    if (slashes != 1) return 0;
    snprintf(url, url_cap, "https://github.com/%s/releases.atom", tok);
    snprintf(label, label_cap, "%s", tok);
    return 1;
}

/*---------------------------------------------------------------------------*/
/* DRAWING                                                                   */
/*---------------------------------------------------------------------------*/

/** @brief Write the caption line. */
static void releases_caption(const wfl_t *w, char *out, size_t cap)
{
    (void)w;
    snprintf(out, cap, "Latest on GitHub");
}

/**
 * @brief Draw the repository name with its newest tag, and the release
 *        title with its age. The tag is highlighted for seven days.
 */
static void releases_row(tiku_surface_t *s, tiku_rect_t r, const wfl_row_t *row,
                         uint32_t now)
{
    const tiku_font_t *sf = wsdk_small_font();
    const tiku_font_t *bold = tiku_font_bold();
    const char *repo = strchr(row->label, '/');
    const wfeed_entry_t *e = &row->entry;
    tiku_rgb_t accent = wsdk_color(TIKU_RGB(0x7c, 0x3a, 0xed));
    tiku_rgb_t border = tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2);
    int top = r.y + (r.h - (bold->height + 2 + sf->height)) / 2;
    const char *tag;
    uint32_t when;
    char version[28], age[16];
    int pw, fresh;

    repo = repo ? repo + 1 : row->label;
    if (row->state != WFL_ROW_ENTRY) {
        wfl_two_lines(s, r, 0, repo,
                      row->state == WFL_ROW_EMPTY ? "No releases"
                      : row->state == WFL_ROW_ERROR ? "No reply"
                                                    : "Waiting for the feed",
                      NULL, 0);
        return;
    }
    tag = strrchr(e->ident, '/');
    wsdk_fit_text(sf, tag ? tag + 1 : e->title, 104, version, sizeof version);
    when = wfl_entry_time(e, 0);
    wnet_age_text(now, when, age, sizeof age);
    fresh = now >= WNET_CLOCK_VALID && when != 0u &&
            (int32_t)(now - when) < RELEASES_FRESH_SECS;
    pw = tiku_text_width(sf, version) + 12;
    wfl_two_lines(s, r, 0, repo, e->title, age, pw + 8);
    wnet_pill(s, (tiku_rect_t){ r.x + r.w - pw, top + (bold->height - 18) / 2,
                                pw, 18 },
              version,
              fresh ? accent : tiku_rgb_mix(TIKU_C_DOC, border, 150u),
              fresh ? TIKU_C_SELTEXT : TIKU_C_TEXT);
}

static const wfl_spec_t releases_spec = {
    .title      = "Releases",
    .store_path = "/data/ts/releases",
    .key        = "repos",
    .def        = "espressif/esp-idf zephyrproject-rtos/zephyr "
                  "micropython/micropython raspberrypi/pico-sdk",
    .accent     = TIKU_RGB(0x7c, 0x3a, 0xed),
    .width      = 296,
    .row_h      = 40,
    .rows       = 6u,
    .slot       = 2u,
    .refresh    = 3600u,
    .per_source = 1u,
    .head_only  = 1u,
    .source     = releases_source,
    .row        = releases_row,
    .caption    = releases_caption
};

/*---------------------------------------------------------------------------*/
/* APPLICATION DESCRIPTOR                                                    */
/*---------------------------------------------------------------------------*/

/** @brief Open the list with this widget's sources and row. */
static int releases_start(void **state, const tiku_app_services_t *services)
{
    return wfl_start(state, services, &releases_spec);
}

static const tiku_app_descriptor_t releases_desc = {
    .id    = "org.tikuos.widget.releases",
    .name  = "Releases",
    .start = releases_start,
    .stop  = wfl_stop,
    .event = wfl_event,
    .tick  = wfl_tick
};

WSDK_EXPORT_APP(widget_releases_app, releases_desc);
