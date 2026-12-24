/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * widget_feed.h - Streaming Atom and RSS reader for widgets
 *
 * Reads the leading entries of an Atom 1.0 or RSS 2.0 feed from body bytes
 * in the order they arrive. Each entry keeps its title, identifier, dates,
 * first author, category and the start of its text.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef SURFACE_WIDGET_FEED_H_
#define SURFACE_WIDGET_FEED_H_

/*---------------------------------------------------------------------------*/
/* INCLUDES                                                                  */
/*---------------------------------------------------------------------------*/

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/*---------------------------------------------------------------------------*/
/* CONSTANTS AND MACROS                                                      */
/*---------------------------------------------------------------------------*/

#define WFEED_TITLE_MAX   160u
#define WFEED_IDENT_MAX   96u
#define WFEED_DATE_MAX    36u
#define WFEED_AUTHOR_MAX  48u
#define WFEED_TAG_MAX     24u
#define WFEED_EXTRA_MAX   24u
#define WFEED_BODY_MAX    256u
#define WFEED_NAME_MAX    28u
#define WFEED_MARKUP_MAX  112u

/*---------------------------------------------------------------------------*/
/* TYPES                                                                     */
/*---------------------------------------------------------------------------*/

/**
 * @brief One entry of a feed. Text longer than a field is cut at the field
 *        size. Character references are decoded once, so markup that the
 *        feed carries as escaped text appears in @c body as markup.
 */
typedef struct {
    char    title[WFEED_TITLE_MAX];
    char    ident[WFEED_IDENT_MAX];      /**< Atom id or RSS guid */
    char    updated[WFEED_DATE_MAX];     /**< Atom updated or dc:date */
    char    published[WFEED_DATE_MAX];   /**< Atom published or RSS pubDate */
    char    author[WFEED_AUTHOR_MAX];    /**< First author */
    char    tag[WFEED_TAG_MAX];   /**< arXiv primary category, else the first */
    char    extra[WFEED_EXTRA_MAX];   /**< itunes:duration or georss:elev */
    char    body[WFEED_BODY_MAX];   /**< Start of content, summary or description */
    uint8_t authors;                /**< Author names seen, at most 255 */
} wfeed_entry_t;

/** @brief Reader state between calls to wfeed_feed(). */
typedef struct {
    wfeed_entry_t *entries;   /**< Caller storage for @c max entries */
    unsigned       max;
    unsigned       count;     /**< Entries stored */
    /** Return zero to leave an entry out. NULL stores each entry. */
    int          (*keep)(const wfeed_entry_t *e);
    /** Store an entry where its text starts, without the text or the
     *  elements after it. */
    uint8_t        head_only;
    char           feed_title[64];
    uint8_t        state;     /**< WFEED_S_* */
    uint8_t        in_entry;  /**< WFEED_IN_* */
    uint8_t        in_author;
    uint8_t        quote;     /**< Open quote inside markup, or zero */
    uint8_t        tail;      /**< Matched bytes of a comment or CDATA end */
    uint8_t        over;      /**< Markup longer than the buffer */
    uint8_t        capturing;
    uint8_t        gap;       /**< White space is pending in the captured text */
    char          *dst;       /**< Field that receives the captured text */
    size_t         dst_cap;
    size_t         dst_len;
    char           closer[WFEED_NAME_MAX];   /**< Element that ends the capture */
    char           markup[WFEED_MARKUP_MAX];
    size_t         markup_len;
    char           ref[12];   /**< Character reference in progress */
    size_t         ref_len;
    wfeed_entry_t  cur;       /**< Entry being read */
} wfeed_t;

enum {
    WFEED_IN_NONE = 0,   /**< Outside an entry */
    WFEED_IN_ENTRY,      /**< Reading the fields of an entry */
    WFEED_IN_REST        /**< In an entry that is stored or left out already */
};

enum {
    WFEED_S_TEXT = 0,
    WFEED_S_MARKUP,
    WFEED_S_COMMENT,
    WFEED_S_CDATA
};

/*---------------------------------------------------------------------------*/
/* CAPTURED TEXT                                                             */
/*---------------------------------------------------------------------------*/

/**
 * @brief Prepare the reader to store up to @p max entries. The caller sets
 *        @c keep and @c head_only after this call.
 */
static inline void wfeed_init(wfeed_t *f, wfeed_entry_t *entries, unsigned max)
{
    memset(f, 0, sizeof *f);
    f->entries = entries;
    f->max = max;
}

/**
 * @brief Append a byte to the captured field. A run of white space becomes
 *        one space, and leading white space is dropped.
 */
static inline void wfeed_emit(wfeed_t *f, char c)
{
    if (!f->capturing) return;
    if (c == ' ' || c == '\n' || c == '\r' || c == '\t') {
        if (f->dst_len > 0u) f->gap = 1u;
        return;
    }
    if (f->gap) {
        f->gap = 0u;
        if (f->dst_len + 1u < f->dst_cap) f->dst[f->dst_len++] = ' ';
    }
    if (f->dst_len + 1u < f->dst_cap) f->dst[f->dst_len++] = c;
    f->dst[f->dst_len] = '\0';
}

/** @brief Append a code point to the captured field as UTF-8. */
static inline void wfeed_emit_cp(wfeed_t *f, uint32_t cp)
{
    if (cp == 0u || cp > 0x10ffffu) return;
    if (cp < 0x80u) {
        wfeed_emit(f, (char)cp);
    } else if (cp == 0xa0u) {
        wfeed_emit(f, ' ');
    } else if (cp < 0x800u) {
        wfeed_emit(f, (char)(0xc0u | (cp >> 6)));
        wfeed_emit(f, (char)(0x80u | (cp & 0x3fu)));
    } else if (cp < 0x10000u) {
        wfeed_emit(f, (char)(0xe0u | (cp >> 12)));
        wfeed_emit(f, (char)(0x80u | ((cp >> 6) & 0x3fu)));
        wfeed_emit(f, (char)(0x80u | (cp & 0x3fu)));
    } else {
        wfeed_emit(f, (char)(0xf0u | (cp >> 18)));
        wfeed_emit(f, (char)(0x80u | ((cp >> 12) & 0x3fu)));
        wfeed_emit(f, (char)(0x80u | ((cp >> 6) & 0x3fu)));
        wfeed_emit(f, (char)(0x80u | (cp & 0x3fu)));
    }
}

/**
 * @brief Emit the character reference held in @c ref. A name outside the
 *        five XML names and nbsp is emitted as written.
 */
static inline void wfeed_flush_ref(wfeed_t *f, int complete)
{
    size_t n = f->ref_len;

    f->ref_len = 0u;
    if (n == 0u) return;
    f->ref[n] = '\0';
    if (complete) {
        const char *name = f->ref + 1;
        if (strcmp(name, "amp") == 0) { wfeed_emit(f, '&'); return; }
        if (strcmp(name, "lt") == 0) { wfeed_emit(f, '<'); return; }
        if (strcmp(name, "gt") == 0) { wfeed_emit(f, '>'); return; }
        if (strcmp(name, "quot") == 0) { wfeed_emit(f, '"'); return; }
        if (strcmp(name, "apos") == 0) { wfeed_emit(f, '\''); return; }
        if (strcmp(name, "nbsp") == 0) { wfeed_emit(f, ' '); return; }
        if (name[0] == '#') {
            uint32_t cp = 0u;
            const char *p = name + 1;
            int hex = (*p == 'x' || *p == 'X');
            int digits = 0;
            if (hex) p++;
            for (; *p != '\0'; p++, digits++) {
                unsigned d;
                if (*p >= '0' && *p <= '9') d = (unsigned)(*p - '0');
                else if (hex && *p >= 'a' && *p <= 'f') d = (unsigned)(*p - 'a') + 10u;
                else if (hex && *p >= 'A' && *p <= 'F') d = (unsigned)(*p - 'A') + 10u;
                else { digits = -1; break; }
                cp = cp * (hex ? 16u : 10u) + d;
                if (cp > 0x10ffffu) { digits = -1; break; }
            }
            if (digits > 0) {
                wfeed_emit_cp(f, cp);
                return;
            }
        }
    }
    for (size_t i = 0u; i < n; i++) wfeed_emit(f, f->ref[i]);
    if (complete) wfeed_emit(f, ';');
}

/** @brief Take a byte of character data outside a CDATA section. */
static inline void wfeed_text_byte(wfeed_t *f, char c)
{
    if (!f->capturing) return;
    if (f->ref_len > 0u) {
        if (c == ';') {
            wfeed_flush_ref(f, 1);
            return;
        }
        if (c == '&' || c == ' ' || c == '\n' || c == '\r' || c == '\t' ||
            f->ref_len + 2u > sizeof f->ref) {
            wfeed_flush_ref(f, 0);
        } else {
            f->ref[f->ref_len++] = c;
            return;
        }
    }
    if (c == '&') {
        f->ref[0] = '&';
        f->ref_len = 1u;
        return;
    }
    wfeed_emit(f, c);
}

/*---------------------------------------------------------------------------*/
/* ELEMENTS                                                                  */
/*---------------------------------------------------------------------------*/

/** @brief Start capturing into @p dst until the end tag of @p name. */
static inline void wfeed_capture(wfeed_t *f, const char *name, char *dst,
                                 size_t cap)
{
    f->capturing = 1u;
    f->gap = 0u;
    f->ref_len = 0u;
    f->dst = dst;
    f->dst_cap = cap;
    f->dst_len = 0u;
    dst[0] = '\0';
    {
        size_t n = strlen(name);
        if (n >= sizeof f->closer) n = sizeof f->closer - 1u;
        memcpy(f->closer, name, n);
        f->closer[n] = '\0';
    }
}

/**
 * @brief Copy the value of attribute @p attr from the markup of a start
 *        tag. Return zero if the tag does not carry it.
 */
static inline int wfeed_attr(const char *markup, const char *attr, char *out,
                             size_t cap)
{
    size_t alen = strlen(attr), n = 0u;
    const char *p = markup;

    while ((p = strstr(p, attr)) != NULL) {
        if (p > markup && (p[-1] == ' ' || p[-1] == '\t' || p[-1] == '\n') &&
            p[alen] == '=' && (p[alen + 1u] == '"' || p[alen + 1u] == '\'')) {
            char q = p[alen + 1u];
            p += alen + 2u;
            while (*p != '\0' && *p != q) {
                if (n + 1u < cap) out[n++] = *p;
                p++;
            }
            out[n] = '\0';
            return 1;
        }
        p += alen;
    }
    return 0;
}

/**
 * @brief Store the entry being read if room remains and the filter keeps
 *        it, and enter @p next.
 */
static inline void wfeed_close_entry(wfeed_t *f, uint8_t next)
{
    if (f->in_entry == WFEED_IN_ENTRY && f->count < f->max &&
        (f->keep == NULL || f->keep(&f->cur))) {
        f->entries[f->count++] = f->cur;
    }
    f->in_entry = next;
    f->in_author = 0u;
}

/** @brief Act on the tag whose markup has been read. */
static inline void wfeed_element(wfeed_t *f)
{
    char name[WFEED_NAME_MAX];
    const char *p = f->markup;
    size_t n = 0u;
    int closing, empty;
    wfeed_entry_t *e = &f->cur;

    if (*p == '?' || *p == '!') return;
    closing = (*p == '/');
    if (closing) p++;
    while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\n' &&
           *p != '\r' && *p != '/' && n + 1u < sizeof name) {
        name[n++] = *p++;
    }
    name[n] = '\0';
    empty = !f->over && f->markup_len > 0u &&
            f->markup[f->markup_len - 1u] == '/';

    if (f->capturing) {
        int entry_end = closing && (strcmp(name, "entry") == 0 ||
                                    strcmp(name, "item") == 0);
        if ((closing && strcmp(name, f->closer) == 0) || entry_end) {
            wfeed_flush_ref(f, 0);
            f->capturing = 0u;
            if (!entry_end) return;
        } else {
            if (f->dst_len > 0u) f->gap = 1u;
            return;
        }
    }

    if (strcmp(name, "entry") == 0 || strcmp(name, "item") == 0) {
        if (closing) {
            wfeed_close_entry(f, WFEED_IN_NONE);
        } else if (!empty) {
            memset(e, 0, sizeof *e);
            f->in_entry = WFEED_IN_ENTRY;
            f->in_author = 0u;
        }
        return;
    }
    if (closing) {
        if (strcmp(name, "author") == 0) f->in_author = 0u;
        return;
    }

    if (f->in_entry == WFEED_IN_NONE) {
        if (!empty && strcmp(name, "title") == 0 && f->feed_title[0] == '\0') {
            wfeed_capture(f, name, f->feed_title, sizeof f->feed_title);
        }
        return;
    }

    if (strcmp(name, "arxiv:primary_category") == 0) {
        (void)wfeed_attr(f->markup, "term", e->tag, sizeof e->tag);
        return;
    }
    if (strcmp(name, "category") == 0) {
        if (e->tag[0] == '\0' &&
            !wfeed_attr(f->markup, "term", e->tag, sizeof e->tag) && !empty) {
            wfeed_capture(f, name, e->tag, sizeof e->tag);
        }
        return;
    }
    if (empty) return;

    if (strcmp(name, "author") == 0) {
        f->in_author = 1u;
    } else if (strcmp(name, "name") == 0) {
        if (f->in_author) {
            if (e->authors == 0u) {
                wfeed_capture(f, name, e->author, sizeof e->author);
            }
            if (e->authors < 255u) e->authors++;
        }
    } else if (strcmp(name, "dc:creator") == 0 ||
               strcmp(name, "itunes:author") == 0) {
        if (e->author[0] == '\0') {
            wfeed_capture(f, name, e->author, sizeof e->author);
            if (e->authors == 0u) e->authors = 1u;
        }
    } else if (strcmp(name, "title") == 0) {
        if (e->title[0] == '\0') {
            wfeed_capture(f, name, e->title, sizeof e->title);
        }
    } else if (strcmp(name, "id") == 0 || strcmp(name, "guid") == 0) {
        if (e->ident[0] == '\0') {
            wfeed_capture(f, name, e->ident, sizeof e->ident);
        }
    } else if (strcmp(name, "updated") == 0 || strcmp(name, "dc:date") == 0) {
        if (e->updated[0] == '\0') {
            wfeed_capture(f, name, e->updated, sizeof e->updated);
        }
    } else if (strcmp(name, "published") == 0 ||
               strcmp(name, "pubDate") == 0) {
        if (e->published[0] == '\0') {
            wfeed_capture(f, name, e->published, sizeof e->published);
        }
    } else if (strcmp(name, "itunes:duration") == 0 ||
               strcmp(name, "georss:elev") == 0) {
        if (e->extra[0] == '\0') {
            wfeed_capture(f, name, e->extra, sizeof e->extra);
        }
    } else if (strcmp(name, "content") == 0 || strcmp(name, "summary") == 0 ||
               strcmp(name, "description") == 0) {
        if (f->head_only) {
            wfeed_close_entry(f, WFEED_IN_REST);
        } else if (e->body[0] == '\0') {
            wfeed_capture(f, name, e->body, sizeof e->body);
        }
    }
}

/*---------------------------------------------------------------------------*/
/* BYTE STREAM                                                               */
/*---------------------------------------------------------------------------*/

/**
 * @brief Read @p len body bytes. Return zero once @c max entries are
 *        stored, so the caller can end the request, and 1 otherwise.
 */
static inline int wfeed_feed(wfeed_t *f, const uint8_t *data, size_t len)
{
    for (size_t i = 0u; i < len; i++) {
        char c = (char)data[i];

        switch (f->state) {
        case WFEED_S_TEXT:
            if (c == '<') {
                wfeed_flush_ref(f, 0);
                f->state = WFEED_S_MARKUP;
                f->markup_len = 0u;
                f->over = 0u;
                f->quote = 0u;
            } else {
                wfeed_text_byte(f, c);
            }
            break;
        case WFEED_S_MARKUP:
            if (c == '>' && !f->quote) {
                f->markup[f->markup_len] = '\0';
                f->state = WFEED_S_TEXT;
                wfeed_element(f);
                break;
            }
            if (f->quote) {
                if (c == (char)f->quote) f->quote = 0u;
            } else if (c == '"' || c == '\'') {
                f->quote = (uint8_t)c;
            }
            if (f->markup_len + 1u < sizeof f->markup) {
                f->markup[f->markup_len++] = c;
            } else {
                f->over = 1u;
            }
            if (f->markup_len == 3u && memcmp(f->markup, "!--", 3u) == 0) {
                f->state = WFEED_S_COMMENT;
                f->tail = 0u;
            } else if (f->markup_len == 8u &&
                       memcmp(f->markup, "![CDATA[", 8u) == 0) {
                f->state = WFEED_S_CDATA;
                f->tail = 0u;
            }
            break;
        case WFEED_S_COMMENT:
            if (c == '-') {
                if (f->tail < 2u) f->tail++;
            } else if (c == '>' && f->tail == 2u) {
                f->state = WFEED_S_TEXT;
            } else {
                f->tail = 0u;
            }
            break;
        default:
            if (c == ']') {
                if (f->tail < 2u) f->tail++;
                else wfeed_emit(f, ']');
            } else if (c == '>' && f->tail == 2u) {
                f->state = WFEED_S_TEXT;
                f->tail = 0u;
            } else {
                while (f->tail > 0u) {
                    wfeed_emit(f, ']');
                    f->tail--;
                }
                wfeed_emit(f, c);
            }
            break;
        }
    }
    return f->count < f->max;
}

#endif /* SURFACE_WIDGET_FEED_H_ */
