/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * status.c - Service status widget
 *
 * Shows the newest incident of each service named in the settings, one row
 * per service, from the incident history feed of its status page.
 * Maintenance that has not started is left out.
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
 * Settings writes the status pages to /data/ts/status as "pages": up to six
 * host names separated by spaces. Each host must serve an Atom incident
 * history at /history.atom, as pages hosted on Statuspage do. An entry of
 * that feed starts its text with the newest update of the incident, whose
 * state is the first emphasised word.
 */

typedef enum {
    STATUS_CLEAR = 0,   /**< No incident, or the newest one has ended */
    STATUS_WATCH,       /**< The newest incident is being handled */
    STATUS_OPEN         /**< The newest incident is under investigation */
} status_level_t;

/*---------------------------------------------------------------------------*/
/* SOURCES                                                                   */
/*---------------------------------------------------------------------------*/

/**
 * @brief Write the incident feed address of page @p i. The list ends at the
 *        first token that is not a host name.
 */
static int status_source(const char *setting, unsigned i, char *url,
                         size_t url_cap, char *label, size_t label_cap)
{
    char tok[WFL_LABEL_MAX];
    int dots = 0;

    if (!wfl_token(setting, i, tok, sizeof tok)) return 0;
    for (const char *p = tok; *p != '\0'; p++) {
        if (*p == '.') dots++;
        else if (!wfl_safe_char(*p) || *p == '_') return 0;
    }
    if (dots == 0 || tok[0] == '.' || tok[0] == '-') return 0;
    snprintf(url, url_cap, "https://%s/history.atom", tok);
    snprintf(label, label_cap, "%s", tok);
    return 1;
}

/*---------------------------------------------------------------------------*/
/* INCIDENT STATE                                                            */
/*---------------------------------------------------------------------------*/

/** @brief Compare the start of @p text with @p word, ignoring case. */
static int status_starts(const char *text, const char *word)
{
    for (; *word != '\0'; text++, word++) {
        char c = *text;
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != *word) return 0;
    }
    return 1;
}

/** @brief Copy the state word of the incident's newest update, if any. */
static void status_word(const wfeed_entry_t *e, char *word, size_t cap)
{
    const char *p = strstr(e->body, "<strong>");
    size_t n = 0u;

    if (p) {
        p += 8;
        while (*p != '\0' && *p != '<' && n + 1u < cap) word[n++] = *p++;
    }
    word[n] = '\0';
}

/**
 * @brief Leave out maintenance that is announced and has not started: its
 *        text starts with the word Scheduled or with a line that names it
 *        a scheduled event.
 */
static int status_keep(const wfeed_entry_t *e)
{
    char word[24];

    status_word(e, word, sizeof word);
    return !status_starts(word, "scheduled") &&
           !status_starts(word, "this is a scheduled");
}

/**
 * @brief Copy the state word of the incident's newest update and return
 *        its level. An entry without the word counts as being handled.
 */
static status_level_t status_level(const wfl_row_t *row, char *word, size_t cap)
{
    word[0] = '\0';
    if (row->state != WFL_ROW_ENTRY) return STATUS_CLEAR;
    status_word(&row->entry, word, cap);
    if (word[0] == '\0') {
        snprintf(word, cap, "Update");
        return STATUS_WATCH;
    }
    if (status_starts(word, "resolved") || status_starts(word, "completed") ||
        status_starts(word, "postmortem")) {
        return STATUS_CLEAR;
    }
    if (status_starts(word, "investigating")) return STATUS_OPEN;
    return STATUS_WATCH;
}

/** @brief Write the service name: the feed title without its suffixes. */
static void status_name(const wfl_row_t *row, char *out, size_t cap)
{
    char *cut;

    snprintf(out, cap, "%s", row->feed_title[0] ? row->feed_title : row->label);
    cut = strstr(out, " - Incident History");
    if (cut) *cut = '\0';
    cut = strstr(out, " Status");
    if (cut && cut != out && cut[7] == '\0') *cut = '\0';
}

/*---------------------------------------------------------------------------*/
/* DRAWING                                                                   */
/*---------------------------------------------------------------------------*/

/** @brief Write the number of services whose newest incident is open. */
static void status_caption(const wfl_t *w, char *out, size_t cap)
{
    unsigned open = 0u, known = 0u;
    char word[24];

    for (unsigned i = 0u; i < w->count; i++) {
        if (w->rows[i].state == WFL_ROW_ENTRY ||
            w->rows[i].state == WFL_ROW_EMPTY) {
            known++;
        }
        if (status_level(&w->rows[i], word, sizeof word) != STATUS_CLEAR) {
            open++;
        }
    }
    if (known == 0u) out[0] = '\0';
    else if (open == 0u) snprintf(out, cap, "No open incidents");
    else snprintf(out, cap, "%u with an open incident", open);
}

/**
 * @brief Draw the service with a dot and a label for the level, and the
 *        newest incident with the age of its last update.
 */
static void status_row(tiku_surface_t *s, tiku_rect_t r, const wfl_row_t *row,
                       uint32_t now)
{
    static const tiku_rgb_t colours[3] = {
        TIKU_RGB(0x16, 0xa3, 0x4a), TIKU_RGB(0xd9, 0x77, 0x06),
        TIKU_RGB(0xdc, 0x26, 0x26)
    };
    const tiku_font_t *sf = wsdk_small_font();
    const tiku_font_t *bold = tiku_font_bold();
    int top = r.y + (r.h - (bold->height + 2 + sf->height)) / 2;
    char name[64], word[24], sub[WFEED_TITLE_MAX + 8], age[16];
    status_level_t level = status_level(row, word, sizeof word);
    tiku_rgb_t c = wsdk_color(colours[level]);
    const char *pill_text = level == STATUS_CLEAR ? "OK" : word;
    int pw;

    status_name(row, name, sizeof name);
    if (row->state == WFL_ROW_WAITING || row->state == WFL_ROW_ERROR) {
        tiku_fill_circle(s, r.x + 5, top + bold->height / 2, 4,
                         tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
        wfl_two_lines(s, r, 16, name,
                      row->state == WFL_ROW_ERROR ? "No reply"
                                                  : "Waiting for the feed",
                      NULL, 0);
        return;
    }
    age[0] = '\0';
    if (row->state == WFL_ROW_EMPTY) {
        snprintf(sub, sizeof sub, "No incidents listed");
    } else {
        wnet_age_text(now, wfl_entry_time(&row->entry, 0), age, sizeof age);
        snprintf(sub, sizeof sub, "%s%s", level == STATUS_CLEAR ? "Last: " : "",
                 row->entry.title);
    }
    pw = tiku_text_width(sf, pill_text) + 12;
    tiku_fill_circle(s, r.x + 5, top + bold->height / 2, 4, c);
    wfl_two_lines(s, r, 16, name, sub, age, pw + 8);
    wnet_pill(s, (tiku_rect_t){ r.x + r.w - pw, top + (bold->height - 18) / 2,
                                pw, 18 },
              pill_text, tiku_rgb_mix(TIKU_C_DOC, c, 40u), wnet_accent_ink(c));
}

static const wfl_spec_t status_spec = {
    .title      = "Status",
    .store_path = "/data/ts/status",
    .key        = "pages",
    .def        = "www.githubstatus.com www.cloudflarestatus.com "
                  "status.python.org",
    .accent     = TIKU_RGB(0x16, 0xa3, 0x4a),
    .width      = 296,
    .row_h      = 40,
    .rows       = 6u,
    .slot       = 3u,
    .refresh    = 600u,
    .per_source = 1u,
    .keep       = status_keep,
    .source     = status_source,
    .row        = status_row,
    .caption    = status_caption
};

/*---------------------------------------------------------------------------*/
/* APPLICATION DESCRIPTOR                                                    */
/*---------------------------------------------------------------------------*/

/** @brief Open the list with this widget's sources and row. */
static int status_start(void **state, const tiku_app_services_t *services)
{
    return wfl_start(state, services, &status_spec);
}

static const tiku_app_descriptor_t status_desc = {
    .id    = "org.tikuos.widget.status",
    .name  = "Status",
    .start = status_start,
    .stop  = wfl_stop,
    .event = wfl_event,
    .tick  = wfl_tick
};

WSDK_EXPORT_APP(widget_status_app, status_desc);
