/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * papers.c - arXiv papers widget
 *
 * Shows the five newest arXiv submissions in the categories named in the
 * settings, from the arXiv query interface.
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
 * Settings writes the categories to /data/ts/papers as "cats": up to four
 * arXiv category names, such as "cs.OS", separated by spaces. One request
 * asks for the newest five submissions in any of them.
 */

#define PAPERS_CATS_MAX  4u
#define PAPERS_ROWS      5u

/*---------------------------------------------------------------------------*/
/* SOURCES                                                                   */
/*---------------------------------------------------------------------------*/

/**
 * @brief Write the query address for the categories. The list ends at the
 *        first token that is not a category name.
 */
static int papers_source(const char *setting, unsigned i, char *url,
                         size_t url_cap, char *label, size_t label_cap)
{
    char tok[24];
    int n;
    unsigned cats = 0u;

    if (i != 0u) return 0;
    n = snprintf(url, url_cap,
                 "https://export.arxiv.org/api/query?search_query=");
    while (cats < PAPERS_CATS_MAX && wfl_token(setting, cats, tok, sizeof tok)) {
        int valid = 1;
        for (const char *p = tok; *p != '\0'; p++) {
            if (!wfl_safe_char(*p) || *p == '_') valid = 0;
        }
        if (!valid) break;
        n += snprintf(url + n, url_cap - (size_t)n, "%scat:%s",
                      cats ? "+OR+" : "", tok);
        if ((size_t)n >= url_cap) return 0;
        cats++;
    }
    if (cats == 0u) return 0;
    n += snprintf(url + n, url_cap - (size_t)n,
                  "&sortBy=submittedDate&sortOrder=descending&max_results=%u",
                  PAPERS_ROWS);
    if ((size_t)n >= url_cap) return 0;
    if (label_cap > 0u) label[0] = '\0';
    return 1;
}

/*---------------------------------------------------------------------------*/
/* DRAWING                                                                   */
/*---------------------------------------------------------------------------*/

/** @brief Write the categories as the caption line. */
static void papers_caption(const wfl_t *w, char *out, size_t cap)
{
    snprintf(out, cap, "%s", w->setting);
}

/**
 * @brief Draw the title on up to two lines, then the first author, the
 *        primary category and the age of the submission.
 */
static void papers_row(tiku_surface_t *s, tiku_rect_t r, const wfl_row_t *row,
                       uint32_t now)
{
    const tiku_font_t *sf = wsdk_small_font();
    const tiku_font_t *plain = tiku_font_plain();
    const wfeed_entry_t *e = &row->entry;
    tiku_rgb_t quiet = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    tiku_rgb_t accent = wnet_accent_ink(wsdk_color(TIKU_RGB(0xb9, 0x1c, 0x1c)));
    char l0[WFEED_TITLE_MAX], l1[WFEED_TITLE_MAX];
    char who[WFEED_AUTHOR_MAX + 8], fitted[WFEED_AUTHOR_MAX + 8], age[16];
    int lines = wnet_wrap2(plain, e->title, r.w, l0, l1, sizeof l0);
    int block = lines * plain->height + (lines - 1) * 1 + 3 + sf->height;
    int y = r.y + (r.h - block) / 2;
    int right_w, age_w;

    tiku_text(s, plain, r.x, y + plain->ascent, l0, TIKU_C_TEXT);
    y += plain->height + 1;
    if (lines > 1) {
        tiku_text(s, plain, r.x, y + plain->ascent, l1, TIKU_C_TEXT);
        y += plain->height + 1;
    }
    y += 2;
    wnet_age_text(now, wfl_entry_time(e, 1), age, sizeof age);
    age_w = tiku_text_width(sf, age);
    right_w = age_w + (e->tag[0] ? tiku_text_width(sf, e->tag) + 8 : 0);
    snprintf(who, sizeof who, "%s%s", e->author,
             e->authors > 1u ? " et al." : "");
    wsdk_fit_text(sf, who, r.w - right_w - 8, fitted, sizeof fitted);
    tiku_text(s, sf, r.x, y + sf->ascent, fitted, quiet);
    tiku_text(s, sf, r.x + r.w - age_w, y + sf->ascent, age, quiet);
    if (e->tag[0] != '\0') {
        tiku_text(s, sf, r.x + r.w - right_w, y + sf->ascent, e->tag, accent);
    }
}

static const wfl_spec_t papers_spec = {
    .title      = "Papers",
    .store_path = "/data/ts/papers",
    .key        = "cats",
    .def        = "cs.OS cs.NI cs.AR",
    .accent     = TIKU_RGB(0xb9, 0x1c, 0x1c),
    .width      = 328,
    .row_h      = 56,
    .rows       = PAPERS_ROWS,
    .slot       = 4u,
    .refresh    = 10800u,
    .per_source = 0u,
    .source     = papers_source,
    .row        = papers_row,
    .caption    = papers_caption
};

/*---------------------------------------------------------------------------*/
/* APPLICATION DESCRIPTOR                                                    */
/*---------------------------------------------------------------------------*/

/** @brief Open the list with this widget's sources and row. */
static int papers_start(void **state, const tiku_app_services_t *services)
{
    return wfl_start(state, services, &papers_spec);
}

static const tiku_app_descriptor_t papers_desc = {
    .id    = "org.tikuos.widget.papers",
    .name  = "Papers",
    .start = papers_start,
    .stop  = wfl_stop,
    .event = wfl_event,
    .tick  = wfl_tick
};

WSDK_EXPORT_APP(widget_papers_app, papers_desc);
