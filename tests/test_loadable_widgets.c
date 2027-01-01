/*
 * Tiku Operating System v0.06
 * Simple. Persistent. Intelligent.
 * http://tiku-os.org
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * test_loadable_widgets.c - Host tests for installable widgets
 *
 * Supplies window, file and HTTP services to the widget callbacks. Checks
 * their output and can save the rendered frames as PPM files.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*---------------------------------------------------------------------------*/
/* INCLUDES                                                                  */
/*---------------------------------------------------------------------------*/

#include "tiku_app.h"
#include "tiku_app_http.h"
#include "flights/flights.h"
#include "widget_feedlist.h"
#include "tiku_font.h"
#include "tiku_gfx.h"
#include "tiku_iconpaint.h"
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/*---------------------------------------------------------------------------*/
/* SURFACE AND FONT FIXTURES                                                 */
/*---------------------------------------------------------------------------*/

/** @brief Allocate a test surface and its pixel storage. */
tiku_surface_t *tiku_surface_new(int w, int h, tiku_rgb_t bg)
{
    tiku_surface_t *s = calloc(1u, sizeof *s);
    if (!s || w <= 0 || h <= 0) { free(s); return NULL; }
    s->px = calloc((size_t)w * (size_t)h, sizeof *s->px);
    if (!s->px) { free(s); return NULL; }
    s->w = w;
    s->h = h;
    s->stride = w;
    s->clip = (tiku_rect_t){ 0, 0, w, h };
    if (bg != 0u) tiku_fill(s, s->clip, bg);
    return s;
}

/** @brief Release a test surface and its backing pixels. */
void tiku_surface_free(tiku_surface_t *s)
{
    if (!s) return;
    free(s->px);
    free(s);
}

/** @brief Supply the test face for a requested style. */
const tiku_font_t *tiku_font_styled(const tiku_font_t *f, unsigned style)
{
    if (style & TIKU_FONT_BOLD) return tiku_font_bold();
    return f ? f : tiku_font_plain();
}

/** @brief Paint image pixels into the test surface. */
void tiku_paint_image(tiku_surface_t *s, const tiku_image_t *im,
                      tiku_rect_t dst, tiku_rect_t clip)
{
    if (!s || !im || !im->px || dst.w <= 0 || dst.h <= 0) return;
    for (int y = 0; y < dst.h && y < im->h; y++) {
        int dy = dst.y + y;
        if (dy < clip.y || dy >= clip.y + clip.h || dy < 0 || dy >= s->h) continue;
        for (int x = 0; x < dst.w && x < im->w; x++) {
            int dx = dst.x + x;
            if (dx < clip.x || dx >= clip.x + clip.w || dx < 0 || dx >= s->w) continue;
            s->px[dy * s->stride + dx] = im->px[y * im->w + x] & 0x00ffffffu;
        }
    }
}

extern const tiku_app_descriptor_t widget_sketch_app;
extern const tiku_app_descriptor_t widget_dengue_app;
extern const tiku_app_descriptor_t widget_slideshow_app;
extern const tiku_app_descriptor_t widget_worldclock_app;
extern const tiku_app_descriptor_t widget_pomodoro_app;
extern const tiku_app_descriptor_t widget_timer_app;
extern const tiku_app_descriptor_t widget_stopwatch_app;
extern const tiku_app_descriptor_t widget_todo_app;
extern const tiku_app_descriptor_t widget_counter_app;
extern const tiku_app_descriptor_t widget_smarthome_app;
extern const tiku_app_descriptor_t widget_media_app;
extern const tiku_app_descriptor_t widget_telemetry_app;
extern const tiku_app_descriptor_t widget_rates_app;
extern const tiku_app_descriptor_t widget_airq_app;
extern const tiku_app_descriptor_t widget_releases_app;
extern const tiku_app_descriptor_t widget_status_app;
extern const tiku_app_descriptor_t widget_papers_app;
extern const tiku_app_descriptor_t widget_quakes_app;
extern const tiku_app_descriptor_t widget_podcast_app;
extern const tiku_app_descriptor_t widget_flights_app;

static int checks;
static int fails;

#define CHECK(expr) do { \
    checks++; \
    if (!(expr)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
        fails++; \
    } \
} while (0)

/*---------------------------------------------------------------------------*/
/* TEMPORARY WIDGET STORAGE                                                  */
/*---------------------------------------------------------------------------*/

static char test_root[128];

/** @brief Redirect widget data files into the temporary test directory. */
const char *wsdk_test_map_path(const char *path)
{
    static char mapped[4][256];
    static unsigned slot;

    if (path != NULL && strncmp(path, "/data/ts/", 9u) == 0) {
        char *dst = mapped[slot++ & 3u];
        snprintf(dst, 256u, "%s/%s", test_root, path + 9u);
        return dst;
    }
    return path;
}

/** @brief Write a small bitmap for the slideshow directory scan. */
static void write_sample_bmp(const char *path)
{
    const int w = 64, h = 48;
    const int row = w * 3;
    const int img_sz = row * h;
    const int file_sz = 54 + img_sz;
    unsigned char hdr[54];
    FILE *f = fopen(path, "wb");

    if (!f) return;
    memset(hdr, 0, sizeof hdr);
    hdr[0] = 'B'; hdr[1] = 'M';
    hdr[2] = (unsigned char)(file_sz & 0xff);
    hdr[3] = (unsigned char)((file_sz >> 8) & 0xff);
    hdr[10] = 54;
    hdr[14] = 40;
    hdr[18] = (unsigned char)w;
    hdr[22] = (unsigned char)h;
    hdr[26] = 1;
    hdr[28] = 24;
    hdr[34] = (unsigned char)(img_sz & 0xff);
    hdr[35] = (unsigned char)((img_sz >> 8) & 0xff);
    fwrite(hdr, 1, sizeof hdr, f);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            unsigned char bgr[3] = {
                (unsigned char)(60 + y * 3),
                (unsigned char)(100 + x * 2),
                (unsigned char)(180 - y * 2)
            };
            fwrite(bgr, 1, 3, f);
        }
    }
    fclose(f);
}

/*---------------------------------------------------------------------------*/
/* DENGUE HTTP FIXTURE                                                       */
/*---------------------------------------------------------------------------*/

static const char mock_nominatim[] =
    "[{\"lat\":\"1.29450\",\"lon\":\"103.77600\","
    "\"display_name\":\"Kent Ridge, Queenstown, Singapore\"}]";

/* Replies of a Nominatim service for two postcodes of airports. */
static const char mock_code_in[] =
    "[{\"place_id\":382332404,\"licence\":\"Data \xc2\xa9 OpenStreetMap "
    "contributors, ODbL 1.0. http://osm.org/copyright\",\"lat\":\"28.5445012\","
    "\"lon\":\"77.1239183\",\"category\":\"place\",\"type\":\"postcode\","
    "\"name\":\"110037\",\"display_name\":\"110037, Najafgarh, Delhi, South "
    "West Delhi, Delhi, India\",\"boundingbox\":[\"28.4994982\"]}]";
static const char mock_code_gb[] =
    "[{\"lat\":\"51.4691673\",\"lon\":\"-0.4509485\",\"display_name\":"
    "\"TW6 1EW, London Borough of Hillingdon, Greater London, England, United "
    "Kingdom\"}]";

static const char mock_poll[] =
    "{\"code\":0,\"data\":{\"url\":"
    "\"https://s3.ap-southeast-1.amazonaws.com/datagovsg/dengue.geojson?sig=ok\"}}";

static const char mock_geojson[] =
    "{\"type\":\"FeatureCollection\",\"features\":["
    "{\"type\":\"Feature\",\"properties\":{"
    "\"LOCALITY\":\"Clementi Ave 2 (Blk 351-356)\",\"CASE_SIZE\":\"15\"},"
    "\"geometry\":{\"type\":\"Polygon\",\"coordinates\":[[[103.7695,1.3135],"
    "[103.7705,1.3135],[103.7705,1.3145],[103.7695,1.3145]]]}}"
    ","
    "{\"type\":\"Feature\",\"properties\":{"
    "\"LOCALITY\":\"West Coast Rd (Blk 502)\",\"CASE_SIZE\":\"4\"},"
    "\"geometry\":{\"type\":\"Polygon\",\"coordinates\":[[[103.7580,1.3070],"
    "[103.7590,1.3070],[103.7590,1.3080],[103.7580,1.3080]]]}}"
    "]}";

static const char mock_nea_html[] =
    "<html><body>"
    "<div>Weekly reported cases <span>E-Week 42: 12 Oct - 18 Oct</span>"
    "<span class=\"text-5xl font-bold\">92</span></div>"
    "<div>Total cases so far <span class=\"text-5xl font-bold\">4,215</span>"
    "<div>Based on the 2026 YTD total</div></div></div>"
    "<div><strong>Weekly dengue cases:</strong> 87 cases reported</div>"
    "</body></html>";

/*---------------------------------------------------------------------------*/
/* NETWORK WIDGET FIXTURES                                                   */
/*---------------------------------------------------------------------------*/

/** @brief Wall clock for the network widgets: 2026-12-23 18:00:00 UTC. */
#define TEST_NOW 1798048800u

uint32_t wsdk_test_now(void)
{
    return TEST_NOW;
}

static const char mock_ecb_day1[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<gesmes:Envelope xmlns:gesmes=\"http://www.gesmes.org/xml/2002-08-01\">\n"
    "<Cube>\n<Cube time='2026-12-22'>\n"
    "<Cube currency='USD' rate='1.0700'/>\n<Cube currency='JPY' rate='172.00'/>\n"
    "<Cube currency='GBP' rate='0.83600'/>\n<Cube currency='AUD' rate='1.6400'/>\n"
    "<Cube currency='CNY' rate='7.7100'/>\n<Cube currency='SGD' rate='1.4400'/>\n"
    "</Cube>\n</Cube>\n</gesmes:Envelope>";

static const char mock_ecb_day2[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<gesmes:Envelope xmlns:gesmes=\"http://www.gesmes.org/xml/2002-08-01\">\n"
    "<Cube>\n<Cube time='2026-12-23'>\n"
    "<Cube currency='USD' rate='1.0678'/>\n<Cube currency='JPY' rate='172.73'/>\n"
    "<Cube currency='GBP' rate='0.83670'/>\n<Cube currency='AUD' rate='1.6312'/>\n"
    "<Cube currency='CNY' rate='7.7100'/>\n<Cube currency='SGD' rate='1.4321'/>\n"
    "</Cube>\n</Cube>\n</gesmes:Envelope>";

static const char mock_geocode[] =
    "{\"results\":[{\"id\":1,\"name\":\"Harbour Town\",\"latitude\":12.3456,"
    "\"longitude\":-45.6789,\"country_code\":\"ZZ\",\"timezone\":\"UTC\"}],"
    "\"generationtime_ms\":0.29}";

static const char mock_air[] =
    "{\"latitude\":12.3,\"longitude\":-45.7,\"current_units\":{\"time\":"
    "\"iso8601\",\"us_aqi\":\"USAQI\",\"pm2_5\":\"ug/m3\",\"uv_index\":\"\"},"
    "\"current\":{\"time\":\"2026-12-23T18:00\",\"interval\":3600,\"us_aqi\":89,"
    "\"pm2_5\":14.8,\"pm10\":17.9,\"ozone\":10.0,\"nitrogen_dioxide\":32.9,"
    "\"uv_index\":6.40}}";

static const char mock_rain[] =
    "{\"latitude\":12.3,\"minutely_15_units\":{\"time\":\"iso8601\","
    "\"precipitation\":\"mm\"},\"minutely_15\":{\"time\":[\"2026-12-23T18:00\","
    "\"2026-12-23T18:15\"],\"precipitation\":[0.00,0.00,0.20,0.60,1.40,0.80,"
    "null,0.10]}}";

/* The first entry is followed by enough text that a reader which stops at
 * it leaves most of the reply unread. */
static const char mock_release_a[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<feed xmlns=\"http://www.w3.org/2005/Atom\">\n"
    "  <id>tag:github.com,2008:https://github.com/acme/kernel/releases</id>\n"
    "  <link type=\"text/html\" rel=\"alternate\" href=\"https://github.com/acme/kernel/releases\"/>\n"
    "  <title>Release notes from kernel</title>\n"
    "  <updated>2026-12-21T10:00:00Z</updated>\n"
    "  <entry>\n"
    "    <id>tag:github.com,2008:Repository/1001/v4.2.0</id>\n"
    "    <updated>2026-12-21T10:00:00Z</updated>\n"
    "    <link rel=\"alternate\" type=\"text/html\" href=\"https://github.com/acme/kernel/releases/tag/v4.2.0\"/>\n"
    "    <title>Kernel 4.2.0 &amp; tools</title>\n"
    "    <content type=\"html\">&lt;p&gt;Notes for &lt;b&gt;4.2.0&lt;/b&gt;&lt;/p&gt;</content>\n"
    "    <author><name>builder</name></author>\n"
    "  </entry>\n"
    "  <entry>\n"
    "    <id>tag:github.com,2008:Repository/1001/v4.1.9</id>\n"
    "    <updated>2026-11-02T08:30:00Z</updated>\n"
    "    <title>Kernel 4.1.9</title>\n"
    "    <content type=\"html\">&lt;p&gt;Older notes that a reader of the first entry never needs."
    " Older notes that a reader of the first entry never needs."
    " Older notes that a reader of the first entry never needs.&lt;/p&gt;</content>\n"
    "  </entry>\n"
    "</feed>\n";

static const char mock_release_b[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<feed xmlns=\"http://www.w3.org/2005/Atom\">\n"
    "  <title>Release notes from sdk</title>\n"
    "  <entry>\n"
    "    <id>tag:github.com,2008:Repository/1002/2026.10</id>\n"
    "    <updated>2026-10-05T12:00:00Z</updated>\n"
    "    <title>SDK 2026.10</title>\n"
    "    <content type=\"html\">&lt;p&gt;Notes&lt;/p&gt;</content>\n"
    "  </entry>\n"
    "</feed>\n";

static const char mock_release_none[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<feed xmlns=\"http://www.w3.org/2005/Atom\">\n"
    "  <title>Release notes from empty</title>\n"
    "</feed>\n";

static const char mock_status_open[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<feed xml:lang=\"en-US\" xmlns=\"http://www.w3.org/2005/Atom\">\n"
    "  <id>tag:status.alpha.example,2005:/history</id>\n"
    "  <title>Alpha Cloud Status - Incident History</title>\n"
    "  <updated>2026-12-23T17:19:12Z</updated>\n"
    "  <author>\n    <name>Alpha</name>\n  </author>\n"
    "  <entry>\n"
    "    <id>tag:status.alpha.example,2005:Incident/1</id>\n"
    "    <published>2026-12-23T17:10:00Z</published>\n"
    "    <updated>2026-12-23T17:19:12Z</updated>\n"
    "    <title>Elevated error rates on the API</title>\n"
    "    <content type=\"html\">&lt;p&gt; &lt;small&gt;Dec &lt;var data-var='date'&gt;23&lt;/var&gt;,"
    " &lt;var data-var='time'&gt;17:19&lt;/var&gt; UTC&lt;/small&gt;&lt;br&gt;"
    " &lt;strong&gt;Investigating&lt;/strong&gt; - We are looking into it. &lt;/p&gt;</content>\n"
    "  </entry>\n"
    "</feed>\n";

static const char mock_status_clear[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<feed xml:lang=\"en-US\" xmlns=\"http://www.w3.org/2005/Atom\">\n"
    "  <title>Beta Status - Incident History</title>\n"
    "  <entry>\n"
    "    <id>tag:status.beta.example,2005:Incident/9</id>\n"
    "    <published>2027-01-05T08:00:00Z</published>\n"
    "    <updated>2026-12-16T12:21:23Z</updated>\n"
    "    <title>Database maintenance on 2027-01-05</title>\n"
    "    <content type=\"html\">&lt;p&gt;&lt;small&gt;Dec 16, 12:21 UTC&lt;/small&gt;&lt;br&gt;"
    "&lt;strong&gt;Scheduled&lt;/strong&gt; - Planned work on the database.&lt;/p&gt;</content>\n"
    "  </entry>\n"
    "  <entry>\n"
    "    <id>tag:status.beta.example,2005:Incident/8</id>\n"
    "    <published>2026-12-30T02:00:00Z</published>\n"
    "    <updated>2026-12-15T09:00:00Z</updated>\n"
    "    <title>Network maintenance</title>\n"
    "    <content type=\"html\">&lt;p&gt;&lt;strong&gt;THIS IS A SCHEDULED EVENT Dec 30,"
    " 02:00 UTC&lt;/strong&gt;&lt;/p&gt;&lt;p&gt;&lt;strong&gt;Scheduled&lt;/strong&gt;"
    " - Planned work.&lt;/p&gt;</content>\n"
    "  </entry>\n"
    "  <entry>\n"
    "    <id>tag:status.beta.example,2005:Incident/7</id>\n"
    "    <published>2026-12-20T09:00:00Z</published>\n"
    "    <updated>2026-12-20T11:30:00Z</updated>\n"
    "    <title>Delayed webhook deliveries</title>\n"
    "    <content type=\"html\">&lt;p&gt; &lt;small&gt;Dec 20, 11:30 UTC&lt;/small&gt;&lt;br&gt;"
    " &lt;strong&gt;Resolved&lt;/strong&gt; - This incident has been resolved. &lt;/p&gt;</content>\n"
    "  </entry>\n"
    "</feed>\n";

static const char mock_status_planned[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<feed xml:lang=\"en-US\" xmlns=\"http://www.w3.org/2005/Atom\">\n"
    "  <title>Gamma Status - Incident History</title>\n"
    "  <entry>\n"
    "    <id>tag:status.beta.example,2005:Incident/9</id>\n"
    "    <published>2027-01-05T08:00:00Z</published>\n"
    "    <updated>2026-12-16T12:21:23Z</updated>\n"
    "    <title>Database maintenance on 2027-01-05</title>\n"
    "    <content type=\"html\">&lt;p&gt;&lt;small&gt;Dec 16, 12:21 UTC&lt;/small&gt;&lt;br&gt;"
    "&lt;strong&gt;Scheduled&lt;/strong&gt; - Planned work on the database.&lt;/p&gt;</content>\n"
    "  </entry>\n"
    "  <entry>\n"
    "    <id>tag:status.beta.example,2005:Incident/8</id>\n"
    "    <published>2026-12-30T02:00:00Z</published>\n"
    "    <updated>2026-12-15T09:00:00Z</updated>\n"
    "    <title>Network maintenance</title>\n"
    "    <content type=\"html\">&lt;p&gt;&lt;strong&gt;THIS IS A SCHEDULED EVENT Dec 30,"
    " 02:00 UTC&lt;/strong&gt;&lt;/p&gt;&lt;p&gt;&lt;strong&gt;Scheduled&lt;/strong&gt;"
    " - Planned work.&lt;/p&gt;</content>\n"
    "  </entry>\n"
    "</feed>\n";

static const char mock_arxiv[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<feed xmlns=\"http://www.w3.org/2005/Atom\" xmlns:arxiv=\"http://arxiv.org/schemas/atom\">\n"
    "  <id>https://arxiv.org/api/x</id>\n"
    "  <title>arXiv Query: search_query=cat:cs.OS</title>\n"
    "  <updated>2026-12-23T17:58:32Z</updated>\n"
    "  <entry>\n"
    "    <id>http://arxiv.org/abs/2612.00001v1</id>\n"
    "    <title>A File Store That Survives Power Loss on\n      Microwatt Sensor Nodes</title>\n"
    "    <updated>2026-12-22T13:55:54Z</updated>\n"
    "    <summary>We describe a store.</summary>\n"
    "    <category term=\"cs.DC\" scheme=\"http://arxiv.org/schemas/atom\"/>\n"
    "    <category term=\"cs.OS\" scheme=\"http://arxiv.org/schemas/atom\"/>\n"
    "    <published>2026-12-22T13:55:54Z</published>\n"
    "    <arxiv:primary_category term=\"cs.OS\"/>\n"
    "    <author>\n      <name>Ada Example</name>\n    </author>\n"
    "    <author>\n      <name>Ben Sample</name>\n    </author>\n"
    "    <author>\n      <name>Cy Test</name>\n    </author>\n"
    "  </entry>\n"
    "  <entry>\n"
    "    <id>http://arxiv.org/abs/2612.00002v2</id>\n"
    "    <title>Scheduling Without a Tick</title>\n"
    "    <updated>2026-12-21T05:41:17Z</updated>\n"
    "    <summary>Short.</summary>\n"
    "    <category term=\"cs.NI\" scheme=\"http://arxiv.org/schemas/atom\"/>\n"
    "    <published>2026-12-20T05:41:17Z</published>\n"
    "    <arxiv:primary_category term=\"cs.NI\"/>\n"
    "    <author>\n      <name>Dee Solo</name>\n    </author>\n"
    "  </entry>\n"
    "  <entry>\n"
    "    <id>http://arxiv.org/abs/2612.00003v1</id>\n"
    "    <title>Radio Duty Cycles Below One Percent: Measurements From a Year of Deployment in the Field</title>\n"
    "    <updated>2026-12-19T08:00:00Z</updated>\n"
    "    <summary>Short.</summary>\n"
    "    <category term=\"cs.NI\" scheme=\"http://arxiv.org/schemas/atom\"/>\n"
    "    <published>2026-12-19T08:00:00Z</published>\n"
    "    <arxiv:primary_category term=\"cs.NI\"/>\n"
    "    <author>\n      <name>Eve Field</name>\n    </author>\n"
    "    <author>\n      <name>Flo Second</name>\n    </author>\n"
    "  </entry>\n"
    "  <entry>\n"
    "    <id>http://arxiv.org/abs/2612.00004v1</id>\n"
    "    <title>Linker Scripts as Memory Contracts</title>\n"
    "    <updated>2026-12-18T08:00:00Z</updated>\n"
    "    <summary>Short.</summary>\n"
    "    <category term=\"cs.AR\" scheme=\"http://arxiv.org/schemas/atom\"/>\n"
    "    <published>2026-12-18T08:00:00Z</published>\n"
    "    <arxiv:primary_category term=\"cs.AR\"/>\n"
    "    <author>\n      <name>Gil Third</name>\n    </author>\n"
    "  </entry>\n"
    "  <entry>\n"
    "    <id>http://arxiv.org/abs/2612.00005v1</id>\n"
    "    <title>An Interpreter in Nine Kilobytes</title>\n"
    "    <updated>2026-12-17T08:00:00Z</updated>\n"
    "    <summary>Short.</summary>\n"
    "    <category term=\"cs.OS\" scheme=\"http://arxiv.org/schemas/atom\"/>\n"
    "    <published>2026-12-17T08:00:00Z</published>\n"
    "    <arxiv:primary_category term=\"cs.OS\"/>\n"
    "    <author>\n      <name>Hal Fourth</name>\n    </author>\n"
    "  </entry>\n"
    "  <entry>\n"
    "    <id>http://arxiv.org/abs/2612.00006v1</id>\n"
    "    <title>Entry Past the Row Limit</title>\n"
    "    <updated>2026-12-16T08:00:00Z</updated>\n"
    "    <summary>Short.</summary>\n"
    "    <category term=\"cs.OS\" scheme=\"http://arxiv.org/schemas/atom\"/>\n"
    "    <published>2026-12-16T08:00:00Z</published>\n"
    "    <arxiv:primary_category term=\"cs.OS\"/>\n"
    "    <author>\n      <name>Ivy Fifth</name>\n    </author>\n"
    "  </entry>\n"
    "</feed>\n";

static const char mock_quakes[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<feed xmlns=\"http://www.w3.org/2005/Atom\" xmlns:georss=\"http://www.georss.org/georss\">"
    "<title>USGS Magnitude 4.5+ Earthquakes, Past Day</title>"
    "<updated>2026-12-23T17:57:54Z</updated><author><name>U.S. Geological Survey</name></author>\n"
    "<entry><id>urn:earthquake-usgs-gov:us:1</id><title>M 6.3 - 40 km N of Testville</title>"
    "<updated>2026-12-23T16:42:18.040Z</updated>"
    "<link rel=\"alternate\" type=\"text/html\" href=\"https://earthquake.usgs.gov/earthquakes/eventpage/us1\"/>"
    "<summary type=\"html\"><![CDATA[<dl><dt>Time</dt><dd>2026-12-23 16:21:55 UTC</dd>"
    "<dd>2026-12-23 16:21:55 UTC at epicenter</dd><dt>Depth</dt><dd>35.00 km (21.75 mi)</dd></dl>]]></summary>"
    "<georss:point>-57.7781 -25.2217</georss:point><georss:elev>-35000</georss:elev>"
    "<category label=\"Age\" term=\"Past Day\"/></entry>\n"
    "<entry><id>urn:earthquake-usgs-gov:us:2</id><title>M 4.7 - Sample Ridge</title>"
    "<updated>2026-12-23T09:30:00.000Z</updated>"
    "<summary type=\"html\"><![CDATA[<dl><dt>Time</dt><dd>2026-12-23 09:00:00 UTC</dd></dl>]]></summary>"
    "<georss:elev>-10000</georss:elev></entry>\n"
    "<entry><id>urn:earthquake-usgs-gov:us:3</id><title>M 5.4 - 112 km SSE of Port Example, Longname Islands Region</title>"
    "<updated>2026-12-23T07:10:00.000Z</updated>"
    "<summary type=\"html\"><![CDATA[<dl><dt>Time</dt><dd>2026-12-23 07:00:00 UTC</dd></dl>]]></summary>"
    "<georss:elev>-62000</georss:elev></entry>\n"
    "<entry><id>urn:earthquake-usgs-gov:us:4</id><title>M 7.1 - Offshore Mock Trench</title>"
    "<updated>2026-12-23T03:10:00.000Z</updated>"
    "<summary type=\"html\"><![CDATA[<dl><dt>Time</dt><dd>2026-12-23 03:00:00 UTC</dd></dl>]]></summary>"
    "<georss:elev>-18500</georss:elev></entry>\n"
    "<entry><id>urn:earthquake-usgs-gov:us:5</id><title>M 4.5 - 8 km W of Placeholder</title>"
    "<updated>2026-12-22T22:10:00.000Z</updated>"
    "<summary type=\"html\"><![CDATA[<dl><dt>Time</dt><dd>2026-12-22 22:00:00 UTC</dd></dl>]]></summary>"
    "<georss:elev>-5000</georss:elev></entry>\n"
    "<entry><id>urn:earthquake-usgs-gov:us:6</id><title>M 5.0 - Central Demo Range</title>"
    "<updated>2026-12-22T20:10:00.000Z</updated>"
    "<summary type=\"html\"><![CDATA[<dl><dt>Time</dt><dd>2026-12-22 20:00:00 UTC</dd></dl>]]></summary>"
    "<georss:elev>-120000</georss:elev></entry>\n"
    "<entry><id>urn:earthquake-usgs-gov:us:7</id><title>M 4.6 - Past the Row Limit</title>"
    "<updated>2026-12-22T19:10:00.000Z</updated>"
    "<summary type=\"html\"><![CDATA[<dl><dt>Time</dt><dd>2026-12-22 19:00:00 UTC</dd></dl>]]></summary>"
    "<georss:elev>-9000</georss:elev></entry>\n"
    "</feed>";

static const char mock_podcast[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<rss xmlns:itunes=\"http://www.itunes.com/dtds/podcast-1.0.dtd\" version=\"2.0\">\n"
    "<channel>\n<title>The Daily Sample</title>\n<link>http://example.org</link>\n"
    "<image><url>http://example.org/a.jpg</url><title>The Daily Sample</title></image>\n"
    "<item>\n<title>Episode two: tides &#38; charts</title>\n"
    "<description><p>First paragraph.</p><p>Second.</p></description>\n"
    "<pubDate>Wed, 23 Dec 2026 15:03:00 +0000</pubDate>\n"
    "<itunes:duration>1670</itunes:duration>\n"
    "<enclosure url=\"http://example.org/2.mp3\" length=\"1\" type=\"audio/mpeg\"/>\n"
    "<guid isPermaLink=\"false\">urn:sample:2</guid>\n</item>\n"
    "<item>\n<title><![CDATA[Episode one <pilot>]]></title>\n"
    "<pubDate>Tue, 22 Dec 2026 06:00:00 +0100</pubDate>\n"
    "<itunes:duration>1:02:03</itunes:duration>\n"
    "<guid>urn:sample:1</guid>\n</item>\n"
    "<item>\n<title>A long episode title that runs past the width of the row it sits in</title>\n"
    "<pubDate>Mon, 21 Dec 2026 15:00:00 GMT</pubDate>\n"
    "<itunes:duration>45:10</itunes:duration>\n"
    "<guid>urn:sample:0</guid>\n</item>\n"
    "<item>\n<title>Short one</title>\n"
    "<pubDate>Sun, 20 Dec 2026 15:00:00 GMT</pubDate>\n"
    "<itunes:duration>310</itunes:duration>\n"
    "<guid>urn:sample:-1</guid>\n</item>\n"
    "<item>\n<title>Fifth episode</title>\n"
    "<pubDate>Sat, 19 Dec 2026 15:00:00 GMT</pubDate>\n"
    "<itunes:duration>2:00:00</itunes:duration>\n"
    "<guid>urn:sample:-2</guid>\n</item>\n"
    "<item>\n<title>Sixth episode, past the row limit</title>\n"
    "<pubDate>Fri, 18 Dec 2026 15:00:00 GMT</pubDate>\n"
    "<itunes:duration>600</itunes:duration>\n"
    "<guid>urn:sample:-3</guid>\n</item>\n"
    "<item>\n<title>Seventh episode</title>\n"
    "<pubDate>Thu, 17 Dec 2026 15:00:00 GMT</pubDate>\n"
    "<itunes:duration>600</itunes:duration>\n"
    "<guid>urn:sample:-4</guid>\n</item>\n"
    "</channel>\n</rss>\n";

/*
 * Aircraft around latitude 10, longitude 20. At that latitude 0.1 degree is
 * 6 nautical miles north and 5.91 east. The last five are left out: one on
 * the ground, one without a position, one with an old position only, one
 * outside the range of latitudes and one without an address.
 */
static const char mock_aircraft[] =
    "{\"ac\":[\n"
    "{\"hex\":\"aa0001\",\"type\":\"adsb_icao\",\"flight\":\"TEST01  \","
    "\"r\":\"X-ABCD\",\"t\":\"B38M\",\"alt_baro\":19450,\"alt_geom\":19900,"
    "\"gs\":360.0,\"track\":90.00,\"baro_rate\":2304,\"squawk\":\"6007\","
    "\"nav_modes\":[\"autopilot\",\"lnav\"],\"lat\":10.200000,"
    "\"lon\":20.000000,\"seen_pos\":0.0,\"mlat\":[\"lat\",\"lon\"],"
    "\"tisb\":[],\"seen\":0.1,\"dst\":12.0,\"dir\":0.0},\n"
    "{\"hex\":\"aa0002\",\"flight\":\"TEST02  \",\"t\":\"A320\","
    "\"alt_baro\":3300,\"gs\":0.0,\"track\":180.0,\"baro_rate\":-900,"
    "\"squawk\":\"7700\",\"lat\":9.900000,\"lon\":20.100000,"
    "\"seen_pos\":2.5},\n"
    "{\"hex\":\"~aa0003\",\"r\":\"X-EFGH\",\"alt_baro\":36000,"
    "\"lat\":10.0,\"lon\":19.5,\"baro_rate\":64},\n"
    "{\"hex\":\"aa0004\",\"flight\":\"TEST\\\"04\",\"alt_baro\":11000,"
    "\"gs\":120,\"track\":0,\"lat\":9.0,\"lon\":20.0},\n"
    "{\"hex\":\"aa0005\",\"alt_baro\":\"ground\",\"lat\":10.0,\"lon\":20.0},\n"
    "{\"hex\":\"aa0006\",\"alt_baro\":5000,\"mlat\":[]},\n"
    "{\"hex\":\"aa0007\",\"alt_baro\":5000,"
    "\"lastPosition\":{\"lat\":10.0,\"lon\":20.0,\"seen_pos\":70.0}},\n"
    "{\"hex\":\"aa0008\",\"lat\":95.0,\"lon\":20.0},\n"
    "{\"lat\":10.0,\"lon\":20.0}\n"
    "]\n,\"msg\":\"No error\",\"now\":1798363233000,\"total\":9}\n";

/* The aircraft.json of a receiver, whose list follows other members. */
static const char mock_receiver[] =
    "{ \"now\" : 1798363233.1,\n  \"messages\" : 1234,\n"
    "  \"other\" : {\"ac\":[{\"hex\":\"bb0009\",\"lat\":10.0,\"lon\":20.0}]},\n"
    "  \"aircraft\" : [\n"
    "    {\"hex\":\"bb0001\",\"flight\":\"LOCAL1  \",\"alt_baro\":2500,"
    "\"lat\":10.05,\"lon\":20.05}\n  ]\n}\n";

/* Aircraft TEST01 ten nautical miles further north, and no other. */
static const char mock_aircraft_later[] =
    "{\"ac\":[{\"hex\":\"aa0001\",\"flight\":\"TEST01  \","
    "\"alt_baro\":21000,\"lat\":10.366667,\"lon\":20.0}],\"total\":1}";

/* RainViewer's index, with frames in the order of their time. The newest
 * was made 480 s before the index. */
static const char mock_frames[] =
    "{\"version\":\"2.0\",\"generated\":1798366080,"
    "\"host\":\"https://tilecache.rainviewer.com\",\"radar\":{\"past\":["
    "{\"time\":1798365000,\"path\":\"/v2/radar/ec262e2c9024\"},"
    "{\"time\":1798365600,\"path\":\"/v2/radar/38153e241ee2\"}],"
    "\"nowcast\":[{\"time\":1798366200,\"path\":\"/v2/radar/nowcast_1\"}]},"
    "\"satellite\":{\"infrared\":[]}}";

/*
 * A radar image of 256 by 256 pixels with these squares, by their first and
 * last column and row: 20 dBZ at 20-80, 160-220 around 30 dBZ at 40-60,
 * 180-200; 45 dBZ at 168-180, 91-103; 39 dBZ at 200-220, 120-140; 5 dBZ at
 * 100-140, 60-80; and a colour that the service does not use at 190-200,
 * 60-70. The rest is transparent.
 */
static const unsigned char mock_rain_png[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
    0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00,
    0x08, 0x06, 0x00, 0x00, 0x00, 0x5c, 0x72, 0xa8, 0x66, 0x00, 0x00, 0x02,
    0x35, 0x49, 0x44, 0x41, 0x54, 0x78, 0xda, 0xed, 0xdc, 0x41, 0x0d, 0x80,
    0x30, 0x10, 0x45, 0xc1, 0xd5, 0x80, 0x16, 0x24, 0x60, 0x01, 0x14, 0x60,
    0x00, 0x17, 0x3d, 0x63, 0x01, 0x11, 0xd8, 0xc1, 0xc9, 0x62, 0x01, 0x92,
    0x1e, 0xa0, 0x9d, 0x49, 0xbe, 0x81, 0x4d, 0xf3, 0x8e, 0x8d, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xba, 0xb2,
    0x97, 0x6d, 0xfd, 0xfa, 0x5a, 0xb8, 0xf3, 0x30, 0x2e, 0xf9, 0x74, 0x5e,
    0x25, 0x02, 0x20, 0x00, 0x20, 0x00, 0x02, 0x00, 0x02, 0x20, 0x00, 0x20,
    0x00, 0x02, 0x00, 0x02, 0x20, 0x00, 0x20, 0x00, 0x02, 0x00, 0x02, 0x20,
    0x00, 0x20, 0x00, 0x02, 0x00, 0x02, 0x20, 0x00, 0x20, 0x00, 0x02, 0x00,
    0x02, 0x00, 0x08, 0x00, 0x20, 0x00, 0x80, 0x00, 0x00, 0x02, 0x00, 0x08,
    0x00, 0x08, 0x80, 0x00, 0x80, 0x00, 0x08, 0x00, 0x08, 0x80, 0x00, 0x80,
    0x00, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0xf0, 0x13, 0x39, 0x45, 0xbe, 0x9d, 0xab, 0x81, 0x00, 0x00, 0x02,
    0x00, 0x08, 0x00, 0x20, 0x00, 0x80, 0x00, 0x00, 0x02, 0x00, 0x08, 0x00,
    0x20, 0x00, 0x80, 0x00, 0x00, 0x02, 0x00, 0x08, 0x00, 0x20, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0xc0, 0x07, 0xe4, 0x19, 0x59, 0x7b, 0xae, 0x0a, 0x02,
    0x00, 0x08, 0x00, 0x20, 0x00, 0x80, 0x00, 0x00, 0x02, 0x00, 0x08, 0x00,
    0x20, 0x00, 0x80, 0x00, 0x00, 0x02, 0x00, 0x08, 0x00, 0x20, 0x00, 0x80,
    0x00, 0x00, 0x02, 0x00, 0x08, 0x00, 0x20, 0x00, 0x80, 0x00, 0x00, 0x02,
    0x00, 0x08, 0x00, 0x20, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x8d, 0x39, 0xae, 0xec, 0x6e, 0x80, 0x00, 0x00, 0x02, 0x00,
    0x02, 0x20, 0x00, 0x20, 0x00, 0x02, 0x00, 0x02, 0x20, 0x00, 0x20, 0x00,
    0x02, 0x00, 0x02, 0x20, 0x00, 0x20, 0x00, 0x02, 0x00, 0x02, 0x20, 0x00,
    0x20, 0x00, 0x02, 0x00, 0x02, 0x20, 0x00, 0x20, 0x00, 0x02, 0x00, 0x02,
    0x20, 0x00, 0x20, 0x00, 0x02, 0x00, 0x02, 0x20, 0x00, 0x20, 0x00, 0x02,
    0x00, 0x02, 0x20, 0x00, 0x20, 0x00, 0x02, 0x00, 0x02, 0x20, 0x00, 0xd0,
    0x62, 0x00, 0xe6, 0x52, 0x7f, 0x02, 0x00, 0x02, 0x20, 0x00, 0x20, 0x00,
    0x02, 0x00, 0x02, 0x20, 0x00, 0x20, 0x00, 0x02, 0x00, 0x02, 0x20, 0x00,
    0x20, 0x00, 0x02, 0x00, 0x02, 0x20, 0x00, 0x20, 0x00, 0x02, 0x00, 0x02,
    0x20, 0x00, 0x20, 0x00, 0x02, 0x00, 0x02, 0x20, 0x00, 0x20, 0x00, 0x80,
    0x00, 0x80, 0x00, 0x08, 0x00, 0x08, 0x80, 0x00, 0x80, 0x00, 0x08, 0x00,
    0x08, 0x80, 0x00, 0x80, 0x00, 0x08, 0x00, 0x08, 0x80, 0x00, 0x80, 0x00,
    0x08, 0x00, 0x08, 0x80, 0x5f, 0x81, 0x41, 0x00, 0x04, 0x00, 0x04, 0x40,
    0x00, 0x40, 0x00, 0x04, 0x00, 0x04, 0x40, 0x00, 0x40, 0x00, 0x04, 0x00,
    0x04, 0x40, 0x00, 0x40, 0x00, 0x04, 0x00, 0x04, 0x40, 0x00, 0x40, 0x00,
    0x04, 0x00, 0x04, 0x40, 0x00, 0x40, 0x00, 0x04, 0x00, 0x04, 0x40, 0x00,
    0x40, 0x00, 0x04, 0x00, 0x04, 0x40, 0x00, 0x40, 0x00, 0x04, 0x00, 0x04,
    0x40, 0x00, 0x40, 0x00, 0x04, 0x00, 0x04, 0x40, 0x00, 0x40, 0x00, 0x04,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xa0,
    0x6f, 0x37, 0x64, 0x4d, 0xc2, 0xe2, 0x2a, 0xde, 0x1e, 0x7e, 0x00, 0x00,
    0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82
};

typedef struct {
    uint32_t    id;
    const char *body;
    size_t      len;
    size_t      off;
    int         stream;
    int         active;
    int         reqs_seen;
    int         lose;        /**< Requests to replace as soon as they start */
    int         lose_at;     /**< Count of the one request to replace, or zero */
    int         status;      /**< Status code reported, 200 when zero */
    int         ecb_day2;    /**< Serve the second day's reference file */
    const char *aircraft;    /**< Aircraft reply served, or NULL for the first */
    const char *search;      /**< Reply of a postcode search, or NULL */
    int         searches;    /**< Postcode searches among reqs_seen */
    char        search_url[320];
    char        last_url[320];
    int         rain_seen;   /**< Requests to RainViewer, not in reqs_seen */
    int         rain_index_seen;
    int         rain_off;    /**< Refuse RainViewer's requests with 503 */
    int         rain_lose;   /**< RainViewer's requests to replace */
    const char *frames;      /**< Index served, or NULL for the first */
    const void *rain_body;   /**< Image served, or NULL for the first */
    size_t      rain_len;
    int         rain_now;    /**< The open request is RainViewer's */
    int         rain_early;  /**< RainViewer's request came before any other */
    char        rain_url[320];
    int         tiles;       /**< Serve map tiles, MOCK_TILE_* */
    int         tile_tries;  /**< Requests for a tile, served or not */
    int         tile_status; /**< Status code of a tile, 200 when zero */
    int         tile_lose;   /**< Tile requests to replace */
    int         tile_now;    /**< The open request is for a tile */
    int         tile_early;  /**< A tile came before any other request */
    char        tile_url[320];
    char        tile_first[320];
    int         routes;      /**< Serve the routes of mock_route() */
    int         route_tries; /**< Requests for a route, served or not */
    int         route_status; /**< Status code of a route, or zero */
    int         route_lose;  /**< Route requests to replace */
    int         route_now;   /**< The open request is for a route */
    int         route_code;  /**< Status code of the open request */
    const char *route_body;  /**< Reply served, or NULL for the flight's */
    int         route_after; /**< Rain and tile requests before the first */
    char        route_url[320];
} mock_http_t;

/** @brief Tiles that the mock server has. */
enum {
    MOCK_TILE_NONE,   /**< No request can start */
    MOCK_TILE_CELLS,  /**< Squares by longitude and latitude */
    MOCK_TILE_OTHER,  /**< The same squares in other colours */
    MOCK_TILE_NOISE,  /**< Colours without order */
    MOCK_TILE_BROKEN  /**< No image */
};

static mock_http_t mhttp;

/** @brief Colours of the map that are drawn, in the order of flights_map.h. */
static const uint32_t cell_rgb[8] = {
    0x888484u, 0xdd9993u, 0xadc7a4u, 0xabd1ddu,
    0xc9d4bdu, 0xecc7a6u, 0xdadcd4u, 0xefede5u
};

/**
 * @brief Return which of eight colours the mock world has at a position, in
 *        squares of 24 tile pixels of longitude. @p edge receives the
 *        distance to the nearest side, in parts of a square.
 */
static unsigned cell_at(double lon, double lat, int zoom, double *edge)
{
    double side = 360.0 / (256.0 * (double)(1 << zoom)) * 24.0;
    double x, y, dx, dy;

    while (lon >= 180.0) lon -= 360.0;
    while (lon < -180.0) lon += 360.0;
    x = (lon + 180.0) / side;
    y = (lat + 90.0) / side;
    dx = x - floor(x);
    dy = y - floor(y);
    dx = dx < 1.0 - dx ? dx : 1.0 - dx;
    dy = dy < 1.0 - dy ? dy : 1.0 - dy;
    if (edge) *edge = dx < dy ? dx : dy;
    if (edge && lon + 180.0 < side) *edge = 0.0;
    if (edge && 180.0 - lon < side) *edge = 0.0;
    return (unsigned)(((long long)floor(x) * 5 + (long long)floor(y) * 3) & 7);
}

/** @brief Draw the tile of the mock world with this number. */
static void mock_tile(int kind, int zoom, long tx, long ty, uint32_t *px)
{
    double size = 256.0 * (double)(1 << zoom);
    unsigned column[256];

    for (int x = 0; x < 256; x++) {
        double lon = ((double)(tx * 256 + x) + 0.5) / size * 360.0 - 180.0;
        column[x] = cell_at(lon, -90.0, zoom, NULL);
    }
    for (int y = 0; y < 256; y++) {
        double up = 1.0 - 2.0 * ((double)(ty * 256 + y) + 0.5) / size;
        double lat = atan(sinh(up * 3.14159265358979)) * 57.2957795130823;
        unsigned row = cell_at(-180.0, lat, zoom, NULL);

        for (int x = 0; x < 256; x++) {
            unsigned c = column[x] + row;

            if (kind == MOCK_TILE_OTHER) c += 3u;
            /* Blocks of 3 pixels, so that some colours outlast sampling. */
            if (kind == MOCK_TILE_NOISE) {
                uint32_t h = (uint32_t)(((ty * 86 + y / 3) * 73856093L) ^
                                        ((tx * 86 + x / 3) * 19349663L));
                h ^= h >> 13;
                h *= 0x5bd1e995u;
                c = h ^ h >> 15;
            }
            px[y * 256 + x] = 0xff000000u | cell_rgb[c & 7u];
        }
    }
}

/** @brief Encode a square image as a PNG and return the count of bytes. */
static size_t png_file(const uint32_t *px, int side, void *out, size_t cap)
{
    FILE *f = fmemopen(out, cap, "wb");
    long len;

    CHECK(f != NULL && tiku_png_write_stream(f, px, side, side, 0) == 0);
    len = ftell(f);
    CHECK(fclose(f) == 0 && len > 0 && (size_t)len < cap);
    return (size_t)len;
}

/**
 * @brief Return the PNG of the tile that an address names, or NULL if it
 *        names none.
 */
static const char *mock_tile_png(const char *url, size_t *len)
{
    static struct {
        char          url[96];
        int           kind;
        size_t        len;
        unsigned char png[FL_PNG_CAP];
    } kept[48];
    static uint32_t px[256 * 256];
    static unsigned turn;
    const char *at = strstr(url, "//");
    int zoom, end = 0;
    long x, y;

    at = at ? strchr(at + 2, '/') : NULL;
    if (at && strncmp(at, "/tiles/", 7u) == 0) at += 6;
    if (!at || sscanf(at, "/%d/%ld/%ld.png%n", &zoom, &x, &y, &end) != 3 ||
        end == 0 || at[end] != '\0') {
        return NULL;
    }
    CHECK(zoom >= 1 && zoom <= 19 && x >= 0 && x < 1L << zoom && y >= 0 &&
          y < 1L << zoom);
    if (mhttp.tiles == MOCK_TILE_BROKEN) {
        *len = 6u;
        return "<html>";
    }
    for (unsigned i = 0u; i < 48u; i++) {
        if (kept[i].kind == mhttp.tiles && strcmp(kept[i].url, at) == 0) {
            *len = kept[i].len;
            return (const char *)kept[i].png;
        }
    }
    turn = (turn + 1u) % 48u;
    kept[turn].kind = mhttp.tiles;
    snprintf(kept[turn].url, sizeof kept[turn].url, "%s", at);
    mock_tile(mhttp.tiles, zoom, x, y, px);
    kept[turn].len = png_file(px, 256, kept[turn].png, sizeof kept[turn].png);
    *len = kept[turn].len;
    return (const char *)kept[turn].png;
}

/* Files of adsb.lol's standing data, with the members that are not read left
 * out of the second and third. */
static const char mock_route_london[] =
    "{\n    \"callsign\": \"SIA322\",\n    \"number\": \"322\",\n"
    "    \"airline_code\": \"SIA\",\n    \"airport_codes\": \"WSSS-EGLL\",\n"
    "    \"_airport_codes_iata\": \"SIN-LHR\",\n    \"_airports\": [\n"
    "        {\n            \"name\": \"Singapore Changi International Airport\","
    "\n            \"icao\": \"WSSS\",\n            \"iata\": \"SIN\",\n"
    "            \"location\": \"Singapore\",\n"
    "            \"countryiso2\": \"SG\",\n            \"lat\": 1.35019,\n"
    "            \"lon\": 103.994003,\n            \"alt_feet\": 22.0,\n"
    "            \"alt_meters\": 6.71\n        },\n        {\n"
    "            \"name\": \"London Heathrow Airport\",\n"
    "            \"icao\": \"EGLL\",\n            \"iata\": \"LHR\",\n"
    "            \"location\": \"London\",\n"
    "            \"countryiso2\": \"GB\",\n            \"lat\": 51.4706,\n"
    "            \"lon\": -0.461941,\n            \"alt_feet\": 83.0,\n"
    "            \"alt_meters\": 25.3\n        }\n    ]\n}";
static const char mock_route_tokyo[] =
    "{\"callsign\":\"SIA11\",\"_airports\":["
    "{\"location\":\"Los Angeles\",\"lat\":33.942501,\"lon\":-118.407997},"
    "{\"location\":\"Tokyo\",\"lat\":35.764702,\"lon\":140.386002},"
    "{\"location\":\"Singapore\",\"lat\":1.35019,\"lon\":103.994003}]}";
static const char mock_route_malaga[] =
    "{\"callsign\":\"BAW2712\",\"_airports\":["
    "{\"location\":\"London\",\"lat\":51.148102,\"lon\":-0.190278},"
    "{\"location\":\"M\\u00e1laga\",\"lat\":36.6749,\"lon\":-4.49911},"
    "{\"location\":\"London\",\"lat\":51.148102,\"lon\":-0.190278}]}";

static const char mock_route_kuala[] =
    "{\"callsign\":\"SIA106\",\"_airports\":["
    "{\"location\":\"Singapore\",\"lat\":1.35019,\"lon\":103.994003},"
    "{\"location\":\"Kuala Lumpur\",\"lat\":2.74558,\"lon\":101.709999},"
    "{\"location\":\"Singapore\",\"lat\":1.35019,\"lon\":103.994003}]}";

/** @brief Return the reply for a route's address, and its status code. */
static const char *mock_route(const char *url, int *status)
{
    const char *at = strstr(url, "/routes/");

    *status = 200;
    if (mhttp.route_body) return mhttp.route_body;
    if (strcmp(at, "/routes/SI/SIA322.json") == 0) return mock_route_london;
    if (strcmp(at, "/routes/SI/SIA11.json") == 0) return mock_route_tokyo;
    if (strcmp(at, "/routes/SI/SIA106.json") == 0) return mock_route_kuala;
    *status = 404;
    return "<html>404</html>";
}

/** @brief Select the recorded response for a widget request. */
static uint32_t mock_http_begin(const char *url, int stream)
{
    const char *payload = NULL;
    size_t len = 0u;
    int rain = 0, tile = 0, route = 0;

    if (!url) return 0u;
    if (strstr(url, "https://vrs-standing-data.adsb.lol/routes/") == url) {
        mhttp.route_tries++;
        snprintf(mhttp.route_url, sizeof mhttp.route_url, "%s", url);
        if (!mhttp.routes) return 0u;
        if (mhttp.route_tries == 1) {
            mhttp.route_after = mhttp.rain_seen + mhttp.tile_tries;
        }
        payload = mock_route(url, &mhttp.route_code);
        if (mhttp.route_status) mhttp.route_code = mhttp.route_status;
        route = 1;
    } else if (strstr(url, "tile.") && strstr(url, ".png")) {
        mhttp.tile_tries++;
        tile = 1;
    }
    if (strstr(url, "/search?format=jsonv2&") && mhttp.search) {
        payload = mhttp.search;
        mhttp.searches++;
        snprintf(mhttp.search_url, sizeof mhttp.search_url, "%s", url);
    }
    else if (strstr(url, "nominatim.openstreetmap.org")) payload = mock_nominatim;
    else if (strstr(url, "api-open.data.gov.sg")) payload = mock_poll;
    else if (strstr(url, "s3.ap-southeast-1.amazonaws.com")) payload = mock_geojson;
    else if (strstr(url, "nea.gov.sg")) payload = mock_nea_html;
    else if (strstr(url, "ecb.europa.eu")) {
        payload = mhttp.ecb_day2 ? mock_ecb_day2 : mock_ecb_day1;
    }
    else if (strstr(url, "geocoding-api.open-meteo.com")) payload = mock_geocode;
    else if (strstr(url, "air-quality-api.open-meteo.com")) payload = mock_air;
    else if (strstr(url, "api.open-meteo.com")) payload = mock_rain;
    else if (strstr(url, "github.com/acme/kernel/")) payload = mock_release_a;
    else if (strstr(url, "github.com/acme/sdk/")) payload = mock_release_b;
    else if (strstr(url, "github.com/acme/empty/")) payload = mock_release_none;
    else if (strstr(url, "status.alpha.example")) payload = mock_status_open;
    else if (strstr(url, "status.beta.example")) payload = mock_status_clear;
    else if (strstr(url, "status.gamma.example")) payload = mock_status_planned;
    else if (strstr(url, "export.arxiv.org")) payload = mock_arxiv;
    else if (strstr(url, "earthquake.usgs.gov")) payload = mock_quakes;
    else if (strstr(url, "podcast.example")) payload = mock_podcast;
    else if (strstr(url, "api.adsb.lol/v2/point/") ||
             strstr(url, "opendata.adsb.fi/api/v3/")) {
        payload = mhttp.aircraft ? mhttp.aircraft : mock_aircraft;
    }
    else if (strstr(url, "/aircraft.json")) payload = mock_receiver;
    else if (strstr(url, "api.rainviewer.com/public/weather-maps.json")) {
        payload = mhttp.frames ? mhttp.frames : mock_frames;
        rain = 1;
        mhttp.rain_index_seen++;
    } else if (strstr(url, "tilecache.rainviewer.com/v2/radar/")) {
        payload = mhttp.rain_body ? mhttp.rain_body
                                  : (const char *)mock_rain_png;
        len = mhttp.rain_body ? mhttp.rain_len : sizeof mock_rain_png;
        rain = 1;
    }
    else if (tile && mhttp.tiles != MOCK_TILE_NONE) {
        payload = mock_tile_png(url, &len);
        CHECK(payload != NULL);
        if (!payload) return 0u;
        snprintf(mhttp.tile_url, sizeof mhttp.tile_url, "%s", url);
        if (mhttp.tile_first[0] == '\0') {
            snprintf(mhttp.tile_first, sizeof mhttp.tile_first, "%s", url);
        }
    }
    else if (!route) return 0u;
    if (rain) snprintf(mhttp.rain_url, sizeof mhttp.rain_url, "%s", url);
    else if (!tile && !route) {
        snprintf(mhttp.last_url, sizeof mhttp.last_url, "%s", url);
    }

    mhttp.id++;
    mhttp.body = payload;
    mhttp.len = len ? len : strlen(payload);
    mhttp.off = 0u;
    mhttp.stream = stream;
    mhttp.active = 1;
    mhttp.rain_now = rain;
    mhttp.tile_now = tile;
    mhttp.route_now = route;
    if (route) {
        if (mhttp.route_lose > 0) {
            mhttp.route_lose--;
            mhttp.active = 0;
        }
        return mhttp.id;
    }
    if (tile) {
        if (mhttp.reqs_seen == 0) mhttp.tile_early = 1;
        if (mhttp.tile_lose > 0) {
            mhttp.tile_lose--;
            mhttp.active = 0;
        }
        return mhttp.id;
    }
    if (rain) {
        mhttp.rain_seen++;
        if (mhttp.reqs_seen == 0) mhttp.rain_early = 1;
        if (mhttp.rain_lose > 0) {
            mhttp.rain_lose--;
            mhttp.active = 0;
        }
        return mhttp.id;
    }
    mhttp.reqs_seen++;
    if (mhttp.lose > 0 || mhttp.reqs_seen == mhttp.lose_at) {
        /* A later request has taken this one's place: its owner reads IDLE. */
        if (mhttp.lose > 0) mhttp.lose--;
        mhttp.active = 0;
    }
    return mhttp.id;
}

/** @brief Start a simulated HTTP request for the supplied URL. */
uint32_t tiku_app_http_start(const char *url)
{
    return mock_http_begin(url, 0);
}

/** @brief Open a recorded response for incremental reads. */
uint32_t tiku_app_http_start_stream(const char *url)
{
    return mock_http_begin(url, 1);
}

/** @brief Supply a small chunk so tokens can span consecutive reads. */
size_t tiku_app_http_read(uint32_t id, void *out, size_t max_len)
{
    if (!mhttp.active || id != mhttp.id || !out || max_len == 0u) return 0u;
    size_t rem = mhttp.len - mhttp.off;
    /* Feed streaming responses in small chunks to exercise incremental parsers. */
    size_t cap = mhttp.stream ? 47u : max_len;
    if (cap > max_len) cap = max_len;
    size_t take = rem < cap ? rem : cap;
    if (take > 0u) {
        memcpy(out, mhttp.body + mhttp.off, take);
        mhttp.off += take;
    }
    return take;
}

/** @brief Report the pending bytes and completion state of a test request. */
void tiku_app_http_poll(uint32_t id, tiku_app_http_status_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof *out);
    if (!mhttp.active || id != mhttp.id) {
        out->state = TIKU_APP_HTTP_IDLE;
        return;
    }
    out->req_id = id;
    out->status_code = mhttp.route_now ? (uint16_t)mhttp.route_code
                     : mhttp.rain_now ? (mhttp.rain_off ? 503u : 200u)
                     : mhttp.tile_now && mhttp.tile_status
                         ? (uint16_t)mhttp.tile_status
                     : mhttp.tile_now ? 200u
                     : mhttp.status ? (uint16_t)mhttp.status : 200u;
    out->body_len = (uint32_t)mhttp.len;
    out->avail_bytes = (uint32_t)(mhttp.len - mhttp.off);
    out->state = (mhttp.off >= mhttp.len)
                     ? TIKU_APP_HTTP_DONE
                     : TIKU_APP_HTTP_READING;
}

/** @brief Discard the simulated request for the supplied identifier. */
void tiku_app_http_cancel(uint32_t id)
{
    if (mhttp.active && id == mhttp.id) {
        mhttp.active = 0;
    }
}

/*---------------------------------------------------------------------------*/
/* HOST WINDOW HARNESS                                                       */
/*---------------------------------------------------------------------------*/

typedef void (*draw_cb_t)(void *app, uint32_t id, tiku_surface_t *s);

typedef struct {
    tiku_surface_t surf;
    tiku_rgb_t    *px;
    draw_cb_t      paint;
    void          *paint_ctx;
    int            redraws;
    int            place_hint;
    int            sizeable_called;
    tiku_rect_t    part;        /**< Part drawn last, empty after a whole one */
    int            resizes;
    int            no_room;     /**< Refuse to change the size */
    int            rings;
} w_host_t;

/** @brief Retain a widget's paint callback and create the test window. */
static uint32_t wh_open_drawn(void *ctx, const char *title, int w, int h,
                              draw_cb_t paint, void *paint_ctx)
{
    w_host_t *hc = ctx;
    (void)title;
    hc->px = calloc((size_t)w * (size_t)h, sizeof *hc->px);
    if (!hc->px) return 0u;
    hc->surf.w = w;
    hc->surf.h = h;
    hc->surf.stride = w;
    hc->surf.px = hc->px;
    hc->surf.clip = (tiku_rect_t){ 0, 0, w, h };
    hc->paint = paint;
    hc->paint_ctx = paint_ctx;
    return 1u;
}

/** @brief Invoke the recorded callback on the test surface. */
static void wh_redraw(void *ctx, uint32_t id)
{
    w_host_t *hc = ctx;
    hc->redraws++;
    hc->part = (tiku_rect_t){ 0, 0, 0, 0 };
    if (hc->px && hc->paint) hc->paint(hc->paint_ctx, id, &hc->surf);
}

/** @brief Draw a part of the window: the callback's clip stays inside it. */
static void wh_redraw_part(void *ctx, uint32_t id, tiku_rect_t part)
{
    w_host_t *hc = ctx;
    tiku_surface_t view = hc->surf;

    hc->redraws++;
    hc->part = part;
    view.damage = part;
    view.damage_active = 1;
    tiku_clip_reset(&view);
    if (hc->px && hc->paint) hc->paint(hc->paint_ctx, id, &view);
}

/** @brief Give the window another size, or refuse it. */
static int wh_resize(void *ctx, uint32_t id, int w, int h)
{
    w_host_t *hc = ctx;
    tiku_rgb_t *px;

    (void)id;
    hc->resizes++;
    if (hc->no_room) return -1;
    px = calloc((size_t)w * (size_t)h, sizeof *px);
    if (!px) return -1;
    free(hc->px);
    hc->px = hc->surf.px = px;
    hc->surf.w = hc->surf.stride = w;
    hc->surf.h = h;
    hc->surf.clip = (tiku_rect_t){ 0, 0, w, h };
    return 0;
}

/** @brief Make the next hosts take frames, as one in another process does. */
static int wh_framed;

/** @brief Create the test window of a widget that owns its frame. */
static uint32_t wh_open(void *ctx, const char *title, int w, int h)
{
    return wh_open_drawn(ctx, title, w, h, NULL, NULL);
}

/** @brief Take a frame of the widget. */
static int wh_frame(void *ctx, uint32_t id, const uint32_t *px, int w, int h)
{
    w_host_t *hc = ctx;

    (void)id;
    hc->redraws++;
    if (w != hc->surf.w || h != hc->surf.h) return -1;
    memcpy(hc->px, px, (size_t)w * (size_t)h * sizeof *px);
    return 0;
}

/** @brief Answer the placement request for the simulated window. */
static int wh_place(void *ctx, uint32_t id, int placement)
{
    w_host_t *hc = ctx;
    (void)id;
    hc->place_hint = placement;
    return 0;
}

/** @brief Answer a resize capability request from the widget. */
static int wh_sizeable(void *ctx, uint32_t id)
{
    w_host_t *hc = ctx;
    (void)id;
    hc->sizeable_called = 1;
    return 0;
}

/** @brief Return whether the widget drew more than one pixel colour. */
static int surface_has_variance(const tiku_surface_t *s)
{
    if (!s || !s->px || s->w <= 0 || s->h <= 0) return 0;
    tiku_rgb_t first = s->px[0];
    int n = s->w * s->h;
    for (int i = 1; i < n; i++) {
        if (s->px[i] != first) return 1;
    }
    return 0;
}

/** @brief Write the rendered pixels as a binary PPM preview. */
static void save_ppm(const tiku_surface_t *s, const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", s->w, s->h);
    for (int i = 0; i < s->w * s->h; i++) {
        tiku_rgb_t c = s->px[i];
        unsigned char rgb[3] = {
            (unsigned char)((c >> 16) & 0xffu),
            (unsigned char)((c >> 8) & 0xffu),
            (unsigned char)(c & 0xffu)
        };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

/** @brief Deliver a pointer press and release at a widget coordinate. */
static void send_click(const tiku_app_descriptor_t *app, void *state, int x, int y)
{
    tiku_event_t ev = { .type = TIKU_EVENT_POINTER_DOWN, .button = 1u, .x = x, .y = y };
    if (app->event) (void)app->event(state, &ev);
    ev.type = TIKU_EVENT_POINTER_UP;
    if (app->event) (void)app->event(state, &ev);
}

/** @brief Prepare the window state and service table for a test. */
static void init_host(w_host_t *hc, tiku_app_services_t *svcs)
{
    memset(hc, 0, sizeof *hc);
    memset(svcs, 0, sizeof *svcs);
    svcs->ctx = hc;
    if (wh_framed) {
        svcs->open = wh_open;
        svcs->frame = wh_frame;
    } else {
        svcs->open_drawn = wh_open_drawn;
        svcs->redraw = wh_redraw;
        svcs->redraw_part = wh_redraw_part;
        svcs->resize = wh_resize;
    }
    svcs->place = wh_place;
    svcs->sizeable = wh_sizeable;
}

/*---------------------------------------------------------------------------*/
/* WIDGET TESTS                                                              */
/*---------------------------------------------------------------------------*/

/** @brief Return 1 if a button of the window is drawn with this symbol, by
 *         its pixels but for the four at each edge. */
static int shows_symbol(const w_host_t *hc, tiku_rect_t r, tiku_symbol_t symbol,
                        unsigned state)
{
    static tiku_rgb_t px[64 * 64];
    tiku_surface_t own = hc->surf;
    int same = 1;

    own.w = r.w;
    own.h = r.h;
    own.stride = 64;
    own.px = px;
    own.clip = (tiku_rect_t){ 0, 0, r.w, r.h };
    tiku_ui_symbol_button(&own, (tiku_rect_t){ 0, 0, r.w, r.h }, symbol, state);
    for (int y = 4; y < r.h - 4; y++) {
        for (int x = 4; x < r.w - 4; x++) {
            same &= px[y * 64 + x] ==
                    hc->surf.px[(r.y + y) * hc->surf.stride + r.x + x];
        }
    }
    return same;
}

/** @brief Press Dengue at one place, release at another, and run its ticks
 *         from @p tick on. Return the requests that this starts. */
static int dengue_asks(void *state, tiku_event_t down, tiku_event_t up, int tick)
{
    int seen = mhttp.reqs_seen;

    down.type = TIKU_EVENT_POINTER_DOWN;
    down.button = up.button = 1u;
    up.type = TIKU_EVENT_POINTER_UP;
    CHECK(widget_dengue_app.event(state, &down) == 0);
    CHECK(widget_dengue_app.event(state, &up) == 0);
    for (int i = 0; i < 40; i++) {
        widget_dengue_app.tick(state, (int64_t)(tick + i) * 200000LL);
    }
    return mhttp.reqs_seen - seen;
}

/**
 * @brief Stream the reports, inspect saved totals and change the postal
 *        code.
 */
static void test_dengue(const char *preview_dir)
{
    w_host_t hc;
    tiku_app_services_t svcs;
    void *state = NULL;
    char store_buf[512];
    FILE *f;

    memset(&mhttp, 0, sizeof mhttp);
    init_host(&hc, &svcs);
    CHECK(widget_dengue_app.start(&state, &svcs) == 0);
    CHECK(state != NULL && hc.place_hint == TIKU_APP_PLACE_NOTE);

    /* Pump ticks until all 4 streaming HTTP steps complete. */
    for (int i = 1; i <= 40; i++) {
        widget_dengue_app.tick(state, (int64_t)i * 200000LL);
    }
    CHECK(mhttp.reqs_seen == 4);
    CHECK(surface_has_variance(&hc.surf));

    /* Verify parsed NEA counts persisted to mapped /data/ts/dengue. */
    memset(store_buf, 0, sizeof store_buf);
    f = fopen(wsdk_test_map_path("/data/ts/dengue"), "rb");
    CHECK(f != NULL);
    if (f) {
        size_t n = fread(store_buf, 1, sizeof store_buf - 1u, f);
        store_buf[n] = '\0';
        fclose(f);
    }
    CHECK(strstr(store_buf, "cases_now=92") != NULL);
    CHECK(strstr(store_buf, "cases_year=4215") != NULL);
    CHECK(strstr(store_buf, "cases_prev=87") != NULL);

    if (preview_dir) {
        char p[256];
        snprintf(p, sizeof p, "%s/widget_dengue_light.ppm", preview_dir);
        save_ppm(&hc.surf, p);
        tiku_theme_set(tiku_theme_dark());
        wh_redraw(&hc, 1u);
        snprintf(p, sizeof p, "%s/widget_dengue_dark.ppm", preview_dir);
        save_ppm(&hc.surf, p);
        tiku_theme_set(NULL);
    }

    /* Update /data/ts/dengue externally (as Settings -> Widgets does) and confirm reload. */
    f = fopen(wsdk_test_map_path("/data/ts/dengue"), "wb");
    CHECK(f != NULL);
    if (f) {
        fprintf(f, "postal=238801\n");
        fclose(f);
    }
    for (int i = 41; i <= 80; i++) {
        widget_dengue_app.tick(state, (int64_t)i * 200000LL);
    }
    CHECK(mhttp.reqs_seen == 8);

    /* The Sync button has a symbol and answers a little beside itself. */
    {
        const tiku_rect_t sync = { hc.surf.w - 50, 13, 36, 26 };
        const tiku_event_t in = { .x = sync.x + 9, .y = sync.y + 9 };
        const tiku_event_t beside = { .x = sync.x - 4, .y = sync.y - 6 };
        const tiku_event_t past = { .x = sync.x - 5, .y = sync.y + 9 };

        CHECK(shows_symbol(&hc, sync, TIKU_SYMBOL_REFRESH, 0u));
        CHECK(dengue_asks(state, in, past, 81) == 0);
        CHECK(dengue_asks(state, past, in, 121) == 0);
        /* The place of the postcode is known by now, which leaves three. */
        CHECK(dengue_asks(state, in, beside, 161) == 3);
        CHECK(dengue_asks(state, beside, in, 201) == 3);
    }

    widget_dengue_app.stop(state);
    free(hc.px);
}

/** @brief Open a widget, exercise its controls and check the close event. */
static void test_generic_widget(const tiku_app_descriptor_t *app,
                                const char *short_name,
                                int expect_sizeable,
                                const char *preview_dir)
{
    w_host_t hc;
    tiku_app_services_t svcs;
    void *state = NULL;

    init_host(&hc, &svcs);
    CHECK(app->start(&state, &svcs) == 0);
    CHECK(state != NULL && hc.px != NULL);
    CHECK(hc.place_hint == TIKU_APP_PLACE_NOTE);
    CHECK(hc.sizeable_called == expect_sizeable);
    CHECK(surface_has_variance(&hc.surf));

    /* Exercise touch interactions across top, middle and bottom controls. */
    send_click(app, state, 40, 20);
    send_click(app, state, hc.surf.w / 2, hc.surf.h / 2);
    send_click(app, state, 50, hc.surf.h - 20);
    send_click(app, state, hc.surf.w - 40, hc.surf.h - 20);

    /* Sketch drag stroke if applicable. */
    if (strcmp(short_name, "sketch") == 0) {
        tiku_event_t d = { .type = TIKU_EVENT_POINTER_DOWN, .button = 1u, .x = 60, .y = 90 };
        tiku_event_t m = { .type = TIKU_EVENT_POINTER_MOVE, .x = 180, .y = 160 };
        tiku_event_t u = { .type = TIKU_EVENT_POINTER_UP, .button = 1u, .x = 180, .y = 160 };
        app->event(state, &d);
        app->event(state, &m);
        app->event(state, &u);
    }

    if (app->tick) {
        for (int i = 1; i <= 6; i++) {
            app->tick(state, (int64_t)i * 600000LL);
        }
    }

    if (preview_dir) {
        char p[256];
        snprintf(p, sizeof p, "%s/widget_%s_light.ppm", preview_dir, short_name);
        save_ppm(&hc.surf, p);
    }

    /* Escape requests a close through the event callback. */
    {
        tiku_event_t esc = { .type = TIKU_EVENT_KEY_DOWN, .key = TIKU_KEY_ESCAPE };
        CHECK(app->event(state, &esc) == 1);
    }

    app->stop(state);
    free(hc.px);
}

/** @brief Count a ring in the window state of its context. */
static void wh_ring(void *ctx) { ((w_host_t *)ctx)->rings++; }

/** @brief Run a countdown of @p secs seconds, started at (@p x, @p y),
 *         from the right or the bottom when negative, to its end: one ring, in the tick that reaches it, and none from a
 *         host without ring(). */
static void test_ring(const tiku_app_descriptor_t *app, int x, int y, int secs)
{
    for (int with = 0; with < 2; with++) {
        w_host_t hc;
        tiku_app_services_t svcs;
        void *state = NULL;
        int64_t t = 1000000;

        init_host(&hc, &svcs);
        if (with) svcs.ring = wh_ring;
        CHECK(app->start(&state, &svcs) == 0);
        send_click(app, state, x < 0 ? hc.surf.w + x : x,
                   y < 0 ? hc.surf.h + y : y);
        app->tick(state, t);
        for (int i = 1; i < secs; i++) app->tick(state, t += 1000000);
        CHECK(hc.rings == 0);
        app->tick(state, t += 1000000);
        CHECK(hc.rings == with);
        for (int i = 0; i < 5; i++) app->tick(state, t += 1000000);
        CHECK(hc.rings == with);
        app->stop(state);
        free(hc.px);
    }
}

/*---------------------------------------------------------------------------*/
/* NETWORK WIDGET TESTS                                                      */
/*---------------------------------------------------------------------------*/

/** @brief Advance a widget by @p n ticks of 200 ms from tick count @p t. */
static void run_ticks(const tiku_app_descriptor_t *app, void *state, int *t,
                      int n)
{
    for (int i = 0; i < n; i++) {
        (*t)++;
        app->tick(state, (int64_t)*t * 200000LL);
    }
}

/** @brief Read a widget's settings file as text. */
static void read_store(const char *path, char *buf, size_t cap)
{
    FILE *f = fopen(wsdk_test_map_path(path), "rb");
    size_t n = 0u;

    if (f) {
        n = fread(buf, 1, cap - 1u, f);
        fclose(f);
    }
    buf[n] = '\0';
}

/** @brief Replace a widget's settings file, as Settings does. */
static void write_store(const char *path, const char *text)
{
    FILE *f = fopen(wsdk_test_map_path(path), "wb");

    CHECK(f != NULL);
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

/** @brief Save the window in the light and the dark theme. */
static void save_previews(w_host_t *hc, const char *preview_dir,
                          const char *name)
{
    char p[256];

    if (!preview_dir) return;
    snprintf(p, sizeof p, "%s/widget_%s_light.ppm", preview_dir, name);
    wh_redraw(hc, 1u);
    save_ppm(&hc->surf, p);
    tiku_theme_set(tiku_theme_dark());
    wh_redraw(hc, 1u);
    snprintf(p, sizeof p, "%s/widget_%s_dark.ppm", preview_dir, name);
    save_ppm(&hc->surf, p);
    tiku_theme_set(NULL);
    wh_redraw(hc, 1u);
}

/** @brief Press and release the refresh button of a network widget. */
static void click_sync(const tiku_app_descriptor_t *app, void *state,
                       const w_host_t *hc)
{
    send_click(app, state, hc->surf.w - WNET_PAD - 35, 7 + 19);
}

/** @brief Read a whole reply through the feed reader in @p step byte pieces. */
static size_t feed_all(wfeed_t *f, const char *text, size_t step)
{
    size_t len = strlen(text), off = 0u;

    while (off < len) {
        size_t n = len - off < step ? len - off : step;
        off += n;
        if (!wfeed_feed(f, (const uint8_t *)text + off - n, n)) break;
    }
    return off;
}

/** @brief Check the timestamp, number, JSON and text helpers. */
static void test_net_helpers(void)
{
    char out[64], l0[64], l1[64];
    float v = 0.0f;
    const char *end = NULL;

    CHECK(wnet_parse_time("2026-12-23T18:00:00Z") == TEST_NOW);
    CHECK(wnet_parse_time("2026-12-23T19:00:00+01:00") == TEST_NOW);
    CHECK(wnet_parse_time("2026-12-23 18:00:00 UTC") == TEST_NOW);
    CHECK(wnet_parse_time("2026-12-23T16:42:18.040Z") == TEST_NOW - 4662u);
    CHECK(wnet_parse_time("Wed, 23 Dec 2026 15:03:00 +0000") == TEST_NOW - 10620u);
    CHECK(wnet_parse_time("Tue, 22 Dec 2026 06:00:00 +0100") == TEST_NOW - 133200u);
    CHECK(wnet_parse_time("2026-12-23") == TEST_NOW - 64800u);
    CHECK(wnet_parse_time("2026-13-01T00:00:00Z") == 0u);
    CHECK(wnet_parse_time("soon") == 0u);
    CHECK(wnet_parse_time("") == 0u);

    wnet_age_text(TEST_NOW, TEST_NOW - 30u, out, sizeof out);
    CHECK(strcmp(out, "now") == 0);
    wnet_age_text(TEST_NOW, TEST_NOW - 600u, out, sizeof out);
    CHECK(strcmp(out, "10m") == 0);
    wnet_age_text(TEST_NOW, TEST_NOW - 7200u, out, sizeof out);
    CHECK(strcmp(out, "2h") == 0);
    wnet_age_text(TEST_NOW, TEST_NOW - 86399u, out, sizeof out);
    CHECK(strcmp(out, "23h") == 0);
    wnet_age_text(TEST_NOW, TEST_NOW - 86400u, out, sizeof out);
    CHECK(strcmp(out, "1d") == 0);
    wnet_age_text(TEST_NOW, TEST_NOW - 3u * 86400u, out, sizeof out);
    CHECK(strcmp(out, "3d") == 0);
    wnet_age_text(TEST_NOW, TEST_NOW - 90u * 86400u, out, sizeof out);
    CHECK(strcmp(out, "24 Sep") == 0);
    wnet_age_text(1000u, TEST_NOW, out, sizeof out);
    CHECK(strcmp(out, "23 Dec") == 0);
    wnet_age_text(TEST_NOW, 0u, out, sizeof out);
    CHECK(out[0] == '\0');
    wnet_date_text(wnet_parse_time("2024-02-29T12:00:00Z"), out, sizeof out);
    CHECK(strcmp(out, "29 Feb") == 0);

    wnet_fmt_fixed(1.3412f, 4, out, sizeof out);
    CHECK(strcmp(out, "1.3412") == 0);
    wnet_fmt_fixed(-0.346f, 2, out, sizeof out);
    CHECK(strcmp(out, "-0.35") == 0);
    wnet_fmt_fixed(-0.01f, 1, out, sizeof out);
    CHECK(strcmp(out, "0.0") == 0);
    wnet_fmt_fixed(0.999f, 2, out, sizeof out);
    CHECK(strcmp(out, "1.00") == 0);
    wnet_fmt_fixed(89.0f, 0, out, sizeof out);
    CHECK(strcmp(out, "89") == 0);
    wnet_fmt_fixed(7.05f, 3, out, sizeof out);
    CHECK(strcmp(out, "7.050") == 0);

    CHECK(wnet_parse_float("172.73'/>", &v, &end) && v > 172.72f && v < 172.74f);
    CHECK(end != NULL && *end == '\'');
    CHECK(wnet_parse_float("-45.6789", &v, NULL) && v < -45.678f && v > -45.68f);
    CHECK(wnet_parse_float("2.5e-3", &v, NULL) && v > 0.00249f && v < 0.00251f);
    CHECK(!wnet_parse_float("null", &v, NULL));
    CHECK(!wnet_parse_float("-", &v, NULL));

    CHECK(wnet_json_find(mock_air, "current") != NULL &&
          *wnet_json_find(mock_air, "current") == '{');
    CHECK(wnet_json_float(wnet_json_find(mock_air, "current"), "us_aqi", &v) &&
          v == 89.0f);
    CHECK(!wnet_json_float(mock_air, "us_aqi", &v));
    CHECK(wnet_json_str(mock_geocode, "name", out, sizeof out) &&
          strcmp(out, "Harbour Town") == 0);
    CHECK(!wnet_json_str(mock_geocode, "latitude", out, sizeof out));
    CHECK(wnet_json_find(mock_geocode, "absent") == NULL);

    snprintf(out, sizeof out, "q=");
    CHECK(wnet_url_escape(out, sizeof out, "New York/x") &&
          strcmp(out, "q=New%20York%2Fx") == 0);
    snprintf(out, 8u, "q=");
    CHECK(!wnet_url_escape(out, 8u, "too long a name"));

    CHECK(wnet_wrap2(tiku_font_plain(), "short", 200, l0, l1, sizeof l0) == 1 &&
          strcmp(l0, "short") == 0 && l1[0] == '\0');
    CHECK(wnet_wrap2(tiku_font_plain(), "alpha beta gamma delta epsilon zeta",
                     tiku_text_width(tiku_font_plain(), "alpha beta gamma") + 2,
                     l0, l1, sizeof l0) == 2);
    CHECK(strcmp(l0, "alpha beta gamma") == 0 && strncmp(l1, "delta", 5u) == 0);
}

/** @brief Check the feed reader on Atom and RSS replies split at every byte. */
/** @brief Entry filter that leaves out the newest release of the mock. */
static int keep_not_first(const wfeed_entry_t *e)
{
    return strcmp(e->title, "Kernel 4.2.0 & tools") != 0;
}

static void test_feed_reader(void)
{
    static wfeed_entry_t e[8];
    wfeed_t f;
    static const char commented[] =
        "<feed><!-- <entry><title>no</title></entry> -- --><entry>"
        "<title>a ]] b &unknown; &#x41;&#66; &amp</title><id>k</id></entry>"
        "<entry/></feed>";

    for (size_t step = 1u; step <= 47u; step += 46u) {
        wfeed_init(&f, e, 8u);
        CHECK(feed_all(&f, mock_arxiv, step) == strlen(mock_arxiv));
        CHECK(f.count == 6u);
        CHECK(e[2].authors == 2u && strcmp(e[2].author, "Eve Field") == 0);
        CHECK(strcmp(e[5].title, "Entry Past the Row Limit") == 0);
        CHECK(strcmp(e[0].title, "A File Store That Survives Power Loss on "
                                 "Microwatt Sensor Nodes") == 0);
        CHECK(strcmp(e[0].tag, "cs.OS") == 0);
        CHECK(e[0].authors == 3u && strcmp(e[0].author, "Ada Example") == 0);
        CHECK(strcmp(e[0].ident, "http://arxiv.org/abs/2612.00001v1") == 0);
        CHECK(strcmp(e[0].published, "2026-12-22T13:55:54Z") == 0);
        CHECK(strcmp(e[0].body, "We describe a store.") == 0);
        CHECK(e[1].authors == 1u && strcmp(e[1].tag, "cs.NI") == 0);
        CHECK(strcmp(e[1].updated, "2026-12-21T05:41:17Z") == 0);
        CHECK(strncmp(f.feed_title, "arXiv Query: search_query=cat:cs.OS", 35u) == 0);

        wfeed_init(&f, e, 4u);
        (void)feed_all(&f, mock_status_open, step);
        CHECK(f.count == 1u);
        CHECK(strstr(e[0].body, "<strong>Investigating</strong> - We are") != NULL);
        CHECK(strcmp(f.feed_title, "Alpha Cloud Status - Incident History") == 0);
        CHECK(e[0].authors == 0u && e[0].author[0] == '\0');

        wfeed_init(&f, e, 8u);
        (void)feed_all(&f, mock_podcast, step);
        CHECK(f.count == 7u);
        CHECK(strcmp(e[0].title, "Episode two: tides & charts") == 0);
        CHECK(strcmp(e[0].body, "First paragraph. Second.") == 0);
        CHECK(strcmp(e[0].extra, "1670") == 0);
        CHECK(strcmp(e[0].ident, "urn:sample:2") == 0);
        CHECK(strcmp(e[0].published, "Wed, 23 Dec 2026 15:03:00 +0000") == 0);
        CHECK(strcmp(e[1].title, "Episode one <pilot>") == 0);
        CHECK(strcmp(e[1].extra, "1:02:03") == 0);
        CHECK(strcmp(f.feed_title, "The Daily Sample") == 0);

        wfeed_init(&f, e, 8u);
        (void)feed_all(&f, mock_quakes, step);
        CHECK(f.count == 7u);
        CHECK(strcmp(e[0].title, "M 6.3 - 40 km N of Testville") == 0);
        CHECK(strcmp(e[0].extra, "-35000") == 0);
        CHECK(strncmp(e[0].body, "<dl><dt>Time</dt><dd>2026-12-23 16:21:55 UTC",
                      44u) == 0);
        CHECK(strcmp(e[0].tag, "Past Day") == 0 && e[1].tag[0] == '\0');

        /* The reader reports that it is full before the reply ends. */
        wfeed_init(&f, e, 1u);
        CHECK(feed_all(&f, mock_release_a, step) < strlen(mock_release_a));
        CHECK(f.count == 1u);
        CHECK(strcmp(e[0].title, "Kernel 4.2.0 & tools") == 0);
        CHECK(strcmp(e[0].body, "<p>Notes for <b>4.2.0</b></p>") == 0);

        wfeed_init(&f, e, 4u);
        (void)feed_all(&f, commented, step);
        CHECK(f.count == 1u && f.feed_title[0] == '\0');
        CHECK(strcmp(e[0].title, "a ]] b &unknown; AB &amp") == 0);
        CHECK(strcmp(e[0].ident, "k") == 0);
    }

    /* The filter leaves an entry out without using its place. */
    for (size_t step = 1u; step <= 47u; step += 46u) {
        wfeed_init(&f, e, 2u);
        f.keep = keep_not_first;
        (void)feed_all(&f, mock_release_a, step);
        CHECK(f.count == 1u && strcmp(e[0].title, "Kernel 4.1.9") == 0);
    }

    /* In head-only mode an entry is stored where its text starts, and the
     * elements after that point reach neither the entry nor the feed. */
    for (size_t step = 1u; step <= 47u; step += 46u) {
        static const char late[] =
            "<feed><entry><id>a</id><title>One</title><content>x</content>"
            "<title>Late</title><author><name>N</name></author></entry>"
            "<entry><title>Two</title><summary>y</summary></entry></feed>";
        size_t used;

        wfeed_init(&f, e, 1u);
        f.head_only = 1u;
        used = feed_all(&f, mock_release_a, step);
        CHECK(f.count == 1u && used <= (size_t)(strstr(mock_release_a,
              "<content") - mock_release_a) + 21u + step);
        CHECK(strcmp(e[0].title, "Kernel 4.2.0 & tools") == 0);
        CHECK(strcmp(e[0].updated, "2026-12-21T10:00:00Z") == 0);
        CHECK(e[0].body[0] == '\0' && e[0].author[0] == '\0');

        wfeed_init(&f, e, 4u);
        f.head_only = 1u;
        (void)feed_all(&f, late, step);
        CHECK(f.count == 2u && f.feed_title[0] == '\0');
        CHECK(strcmp(e[0].title, "One") == 0 && e[0].author[0] == '\0');
        CHECK(strcmp(e[1].title, "Two") == 0 && e[1].body[0] == '\0');
    }

    /* A field longer than its storage is cut and stays terminated. */
    {
        static char big[1200];
        size_t n = (size_t)snprintf(big, sizeof big, "<feed><entry><title>");
        memset(big + n, 'x', 600u);
        snprintf(big + n + 600u, sizeof big - n - 600u, "</title></entry></feed>");
        wfeed_init(&f, e, 4u);
        (void)feed_all(&f, big, 47u);
        CHECK(f.count == 1u && strlen(e[0].title) == WFEED_TITLE_MAX - 1u);
    }
}

/**
 * @brief Fetch two publications, change the currency list, then lose a
 *        request and fail one.
 */
static void test_rates(const char *preview_dir)
{
    const tiku_app_descriptor_t *app = &widget_rates_app;
    w_host_t hc;
    tiku_app_services_t svcs;
    void *state = NULL;
    char store[512];
    int t = 0;

    memset(&mhttp, 0, sizeof mhttp);
    init_host(&hc, &svcs);
    CHECK(app->start(&state, &svcs) == 0);
    CHECK(state != NULL && hc.surf.w == 296 && hc.surf.h == 259);
    CHECK(mhttp.reqs_seen == 0);

    run_ticks(app, state, &t, 30);
    CHECK(mhttp.reqs_seen == 1);
    read_store("/data/ts/rates", store, sizeof store);
    CHECK(strstr(store, "pairs=SGD USD EUR JPY GBP CNY AUD\n") != NULL);
    CHECK(strstr(store, "\ndate=2026-12-22\n") != NULL);
    CHECK(strstr(store, "\ncur=1.44000,1.07000,1.00000,172.00000,0.83600,"
                        "7.71000,1.64000\n") != NULL);
    CHECK(strstr(store, "\nprev_date=\n") != NULL);

    /* The next publication moves the first one to the previous set. */
    mhttp.ecb_day2 = 1;
    click_sync(app, state, &hc);
    run_ticks(app, state, &t, 10);
    CHECK(mhttp.reqs_seen == 2);
    read_store("/data/ts/rates", store, sizeof store);
    CHECK(strstr(store, "\ndate=2026-12-23\n") != NULL);
    CHECK(strstr(store, "\ncur=1.43210,1.06780,") != NULL);
    CHECK(strstr(store, "\nprev_date=2026-12-22\n") != NULL);
    CHECK(strstr(store, "\nprev=1.44000,1.07000,") != NULL);
    save_previews(&hc, preview_dir, "rates");

    /* The same publication again leaves the previous set alone. */
    click_sync(app, state, &hc);
    run_ticks(app, state, &t, 10);
    CHECK(mhttp.reqs_seen == 3);
    read_store("/data/ts/rates", store, sizeof store);
    CHECK(strstr(store, "\nprev_date=2026-12-22\n") != NULL);

    /* A replaced request is tried again four schedule units later. */
    mhttp.lose = 1;
    click_sync(app, state, &hc);
    run_ticks(app, state, &t, 10);
    CHECK(mhttp.reqs_seen == 4);
    run_ticks(app, state, &t, 5);
    CHECK(mhttp.reqs_seen == 4);
    run_ticks(app, state, &t, 15);
    CHECK(mhttp.reqs_seen == 5);

    /* A reply with an error status is not stored and waits 60 units. */
    mhttp.status = 500;
    mhttp.ecb_day2 = 0;
    click_sync(app, state, &hc);
    run_ticks(app, state, &t, 60);
    CHECK(mhttp.reqs_seen == 6);
    read_store("/data/ts/rates", store, sizeof store);
    CHECK(strstr(store, "\ndate=2026-12-23\n") != NULL);
    mhttp.status = 0;
    run_ticks(app, state, &t, 300);
    CHECK(mhttp.reqs_seen == 7);

    /* A new list from Settings drops the saved rates and fetches at once. */
    write_store("/data/ts/rates", "pairs=usd eur\n");
    run_ticks(app, state, &t, 10);
    CHECK(mhttp.reqs_seen == 8);
    read_store("/data/ts/rates", store, sizeof store);
    CHECK(strstr(store, "pairs=usd eur\nfor=usd eur\ndate=2026-12-22\n"
                        "cur=1.07000,1.00000\nprev_date=\n") != NULL);

    /* A list with a token that is not a code falls back to the default. */
    write_store("/data/ts/rates", "pairs=USD EURO\n");
    run_ticks(app, state, &t, 10);
    read_store("/data/ts/rates", store, sizeof store);
    CHECK(strstr(store, "pairs=SGD USD EUR JPY GBP CNY AUD\n") != NULL);

    {
        tiku_event_t esc = { .type = TIKU_EVENT_KEY_DOWN, .key = TIKU_KEY_ESCAPE };
        CHECK(app->event(state, &esc) == 1);
    }
    app->stop(state);
    free(hc.px);
}

/** @brief Resolve a place by name, then take coordinates from Settings. */
static void test_airq(const char *preview_dir)
{
    const tiku_app_descriptor_t *app = &widget_airq_app;
    w_host_t hc;
    tiku_app_services_t svcs;
    void *state = NULL;
    char store[512];
    int t = 0;

    memset(&mhttp, 0, sizeof mhttp);
    write_store("/data/ts/airq", "place=Harbour Town\n");
    init_host(&hc, &svcs);
    CHECK(app->start(&state, &svcs) == 0);
    CHECK(state != NULL && hc.surf.w == 296 && hc.surf.h == 271);

    run_ticks(app, state, &t, 40);
    CHECK(mhttp.reqs_seen == 3);
    CHECK(strstr(mhttp.last_url, "api.open-meteo.com/v1/forecast?"
                                 "latitude=12.3456&longitude=-45.6789&") != NULL);
    read_store("/data/ts/airq", store, sizeof store);
    CHECK(strstr(store, "place=Harbour Town\ngeo_for=Harbour Town\n"
                        "name=Harbour Town, ZZ\nlat=12.3456\nlon=-45.6789\n") != NULL);
    CHECK(strstr(store, "aqi=89\npm25=14.8\npm10=17.9\no3=10.0\nno2=32.9\n"
                        "uv=6.4\n") != NULL);
    save_previews(&hc, preview_dir, "airq");

    /* The coordinates are kept: a refresh skips the geocoding request. */
    click_sync(app, state, &hc);
    run_ticks(app, state, &t, 20);
    CHECK(mhttp.reqs_seen == 5);

    /* Coordinates from Settings need no geocoding request. */
    write_store("/data/ts/airq", "place=1.5, 2.5\n");
    run_ticks(app, state, &t, 20);
    CHECK(mhttp.reqs_seen == 7);
    CHECK(strstr(mhttp.last_url, "latitude=1.5000&longitude=2.5000&") != NULL);

    app->stop(state);
    free(hc.px);

    /* A second start shows the saved readings before any request. */
    memset(&mhttp, 0, sizeof mhttp);
    init_host(&hc, &svcs);
    CHECK(app->start(&state, &svcs) == 0);
    read_store("/data/ts/airq", store, sizeof store);
    CHECK(strstr(store, "aqi=89\n") != NULL && mhttp.reqs_seen == 0);
    app->stop(state);
    free(hc.px);
}

/** @brief Open a feed list widget and run its first refresh. */
static wfl_t *start_list(const tiku_app_descriptor_t *app, w_host_t *hc,
                         tiku_app_services_t *svcs, int *t)
{
    void *state = NULL;

    memset(&mhttp, 0, sizeof mhttp);
    init_host(hc, svcs);
    CHECK(app->start(&state, svcs) == 0);
    CHECK(state != NULL);
    *t = 0;
    run_ticks(app, state, t, 120);
    return state;
}

/** @brief Send Escape, expect a close request and free the widget. */
static void stop_list(const tiku_app_descriptor_t *app, wfl_t *w, w_host_t *hc)
{
    tiku_event_t esc = { .type = TIKU_EVENT_KEY_DOWN, .key = TIKU_KEY_ESCAPE };

    CHECK(app->event(w, &esc) == 1);
    app->stop(w);
    free(hc->px);
}

/** @brief One row per repository, with an empty feed and an early stop. */
static void test_releases(const char *preview_dir)
{
    const tiku_app_descriptor_t *app = &widget_releases_app;
    w_host_t hc;
    tiku_app_services_t svcs;
    wfl_t *w;
    int t;

    write_store("/data/ts/releases",
                "repos=acme/sdk acme/empty acme/kernel not-a-repo acme/sdk\n");
    w = start_list(app, &hc, &svcs, &t);
    CHECK(hc.surf.w == 296 && hc.surf.h == 7 + 38 + 1 + 22 + 3 * 40 + 11);
    CHECK(mhttp.reqs_seen == 3 && w->count == 3u);
    CHECK(w->rows[0].state == WFL_ROW_ENTRY &&
          strcmp(w->rows[0].label, "acme/sdk") == 0 &&
          strcmp(w->rows[0].entry.title, "SDK 2026.10") == 0);
    CHECK(w->rows[1].state == WFL_ROW_EMPTY);
    CHECK(w->rows[2].state == WFL_ROW_ENTRY &&
          strcmp(w->rows[2].entry.ident,
                 "tag:github.com,2008:Repository/1001/v4.2.0") == 0);
    CHECK(strstr(mhttp.last_url, "https://github.com/acme/kernel/releases.atom") != NULL);
    /* The request for the last repository ended where the notes of its
     * newest release start: at most one read past the end of that tag. */
    CHECK(!mhttp.active &&
          mhttp.off <= (size_t)(strstr(mock_release_a, "<content") -
                                mock_release_a) + 21u + 47u);
    CHECK(w->core.sched.synced && !w->core.sched.failed);
    save_previews(&hc, preview_dir, "releases");

    /* A replaced request resumes at its repository, not at the first. */
    mhttp.lose_at = 5;
    click_sync(app, w, &hc);
    run_ticks(app, w, &t, 12);
    CHECK(mhttp.reqs_seen == 5 && w->step == 1u && w->running);
    run_ticks(app, w, &t, 80);
    CHECK(mhttp.reqs_seen == 7 && !w->running);
    CHECK(w->rows[2].state == WFL_ROW_ENTRY && w->core.sched.synced);
    stop_list(app, w, &hc);
}

/** @brief One row per status page, with an open and an ended incident. */
static void test_status(const char *preview_dir)
{
    const tiku_app_descriptor_t *app = &widget_status_app;
    w_host_t hc;
    tiku_app_services_t svcs;
    wfl_t *w;
    char caption[72];
    int t;

    write_store("/data/ts/status",
                "pages=status.alpha.example status.beta.example down.example "
                "status.gamma.example nodots more.example\n");
    w = start_list(app, &hc, &svcs, &t);
    CHECK(mhttp.reqs_seen == 3 && w->count == 4u);
    CHECK(w->rows[0].state == WFL_ROW_ENTRY &&
          strcmp(w->rows[0].entry.title, "Elevated error rates on the API") == 0);
    CHECK(strcmp(w->rows[1].feed_title, "Beta Status - Incident History") == 0);
    CHECK(w->rows[2].state == WFL_ROW_ERROR);
    /* Maintenance that has not started is passed over: the row shows the
     * incident after it, and a feed with nothing else shows no incident. */
    CHECK(w->rows[1].state == WFL_ROW_ENTRY &&
          strcmp(w->rows[1].entry.title, "Delayed webhook deliveries") == 0);
    CHECK(w->rows[3].state == WFL_ROW_EMPTY &&
          strcmp(w->rows[3].feed_title, "Gamma Status - Incident History") == 0);
    w->spec->caption(w, caption, sizeof caption);
    CHECK(strcmp(caption, "1 with an open incident") == 0);
    /* The dot is red for an incident under investigation, green for one
     * that has ended and grey for a page that did not answer. */
    {
        const tiku_font_t *bold = tiku_font_bold();
        const tiku_font_t *sf = tiku_font_small();
        int cy = 68 + 2 + (40 - (bold->height + 2 + sf->height)) / 2 +
                 bold->height / 2;
        wh_redraw(&hc, 1u);
        CHECK(hc.surf.px[cy * hc.surf.stride + 23] ==
              tiku_theme_color(TIKU_RGB(0xdc, 0x26, 0x26)));
        CHECK(hc.surf.px[(cy + 40) * hc.surf.stride + 23] ==
              tiku_theme_color(TIKU_RGB(0x16, 0xa3, 0x4a)));
        CHECK(hc.surf.px[(cy + 80) * hc.surf.stride + 23] ==
              tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
    }
    save_previews(&hc, preview_dir, "status");
    stop_list(app, w, &hc);
}

/** @brief The newest submissions of the default categories. */
static void test_papers(const char *preview_dir)
{
    const tiku_app_descriptor_t *app = &widget_papers_app;
    w_host_t hc;
    tiku_app_services_t svcs;
    wfl_t *w;
    int t;

    w = start_list(app, &hc, &svcs, &t);
    CHECK(mhttp.reqs_seen == 1 && w->count == 5u);
    /* The request ended at the fifth entry of a reply that holds six. */
    CHECK(mhttp.off < mhttp.len && !mhttp.active);
    CHECK(strstr(mhttp.last_url, "search_query=cat:cs.OS+OR+cat:cs.NI+OR+cat:cs.AR"
                                 "&sortBy=submittedDate&sortOrder=descending"
                                 "&max_results=5") != NULL);
    CHECK(strcmp(w->rows[1].entry.title, "Scheduling Without a Tick") == 0);
    CHECK(wfl_entry_time(&w->rows[1].entry, 1) ==
          wnet_parse_time("2026-12-20T05:41:17Z"));
    save_previews(&hc, preview_dir, "papers");

    /* A category list from Settings replaces the rows at once. */
    write_store("/data/ts/papers", "cats=eess.SP bad/cat cs.AR\n");
    run_ticks(app, w, &t, 10);
    CHECK(mhttp.reqs_seen == 2);
    CHECK(strstr(mhttp.last_url, "search_query=cat:eess.SP&sortBy") != NULL);
    stop_list(app, w, &hc);
}

/** @brief The newest events of the default summary feed. */
static void test_quakes(const char *preview_dir)
{
    const tiku_app_descriptor_t *app = &widget_quakes_app;
    w_host_t hc;
    tiku_app_services_t svcs;
    wfl_t *w;
    char caption[72];
    int t;

    w = start_list(app, &hc, &svcs, &t);
    CHECK(mhttp.reqs_seen == 1 && w->count == 6u);
    CHECK(mhttp.off < mhttp.len && !mhttp.active);
    CHECK(strstr(mhttp.last_url, "/summary/4.5_day.atom") != NULL);
    CHECK(strcmp(w->rows[5].entry.title, "M 5.0 - Central Demo Range") == 0);
    w->spec->caption(w, caption, sizeof caption);
    CHECK(strcmp(caption, "Magnitude 4.5+, Past Day") == 0);
    save_previews(&hc, preview_dir, "quakes");
    stop_list(app, w, &hc);
}

/** @brief The newest episodes of the feed named in the settings. */
static void test_podcast(const char *preview_dir)
{
    const tiku_app_descriptor_t *app = &widget_podcast_app;
    w_host_t hc;
    tiku_app_services_t svcs;
    wfl_t *w;
    char caption[72];
    int t;

    write_store("/data/ts/podcast", "url=https://podcast.example/feed.rss\n");
    w = start_list(app, &hc, &svcs, &t);
    CHECK(mhttp.reqs_seen == 1 && w->count == 5u);
    CHECK(mhttp.off < mhttp.len && !mhttp.active);
    CHECK(strcmp(w->rows[4].entry.title, "Fifth episode") == 0);
    w->spec->caption(w, caption, sizeof caption);
    CHECK(strcmp(caption, "The Daily Sample") == 0);
    CHECK(strcmp(w->rows[0].entry.extra, "1670") == 0);
    save_previews(&hc, preview_dir, "podcast");

    /* An address that is not an http URL falls back to the default feed,
     * which this suite does not serve: the rows of the earlier feed are
     * dropped and the refresh fails. */
    write_store("/data/ts/podcast", "url=ftp://podcast.example/feed.rss\n");
    run_ticks(app, w, &t, 10);
    CHECK(mhttp.reqs_seen == 1 && w->core.sched.failed);
    CHECK(w->count == 0u && w->rows[0].state == WFL_ROW_WAITING);
    stop_list(app, w, &hc);
}

/** @brief Read an aircraft reply in pieces of @p step bytes. */
static void read_aircraft(fl_reader_t *r, fl_table_t *t, const char *text,
                          size_t len, size_t step)
{
    fl_reader_init(r, t, 10.0f, 20.0f);
    for (size_t off = 0u; off < len; off += step) {
        size_t n = len - off < step ? len - off : step;
        if (!fl_reader_feed(r, (const uint8_t *)text + off, n)) return;
    }
}

/** @brief Return whether two numbers differ by at most @p slack. */
static int near_to(float a, float b, float slack)
{
    return a - b <= slack && b - a <= slack;
}

/** @brief Read whole, divided, cut and malformed aircraft lists. */
static void test_flights_reader(void)
{
    static const size_t steps[] = { 1u, 2u, 7u, 47u, 512u, sizeof mock_aircraft };
    static fl_table_t t, first;
    static char deep[1024];
    fl_reader_t r;

    for (size_t i = 0u; i < sizeof steps / sizeof steps[0]; i++) {
        memset(&t, 0, sizeof t);
        read_aircraft(&r, &t, mock_aircraft, strlen(mock_aircraft), steps[i]);
        CHECK(fl_reader_whole(&r) && t.count == 4u && !t.more);
        if (i == 0u) first = t;
        CHECK(memcmp(&t, &first, sizeof t) == 0);
    }
    CHECK(strcmp(t.row[0].hex, "aa0001") == 0);
    CHECK(strcmp(t.row[0].flight, "TEST01") == 0);
    CHECK(strcmp(t.row[0].reg, "X-ABCD") == 0);
    CHECK(strcmp(t.row[0].type, "B38M") == 0);
    CHECK(strcmp(t.row[0].squawk, "6007") == 0);
    CHECK(near_to(t.row[0].alt_ft, 19450.0f, 0.1f));
    CHECK(near_to(t.row[0].climb, 2304.0f, 0.1f));
    CHECK(t.row[0].has == (FL_HAS_LAT | FL_HAS_LON | FL_HAS_ALT | FL_HAS_SPEED |
                           FL_HAS_TRACK | FL_HAS_CLIMB));
    CHECK(near_to(t.row[0].north, 12.0f, 0.01f));
    CHECK(near_to(t.row[0].east, 0.0f, 0.01f));
    CHECK(near_to(t.row[1].north, -6.0f, 0.01f));
    CHECK(near_to(t.row[1].east, 5.909f, 0.01f));
    CHECK(near_to(t.row[1].age_s, 2.5f, 0.01f));
    CHECK(strcmp(t.row[2].hex, "~aa0003") == 0 && t.row[2].flight[0] == '\0');
    CHECK(!(t.row[2].has & (FL_HAS_SPEED | FL_HAS_TRACK)));
    CHECK(strcmp(t.row[3].flight, "TEST\"04") == 0);

    /* The list of a receiver has another name; one deeper down is skipped. */
    read_aircraft(&r, &t, mock_receiver, strlen(mock_receiver), 5u);
    CHECK(fl_reader_whole(&r) && t.count == 1u);
    CHECK(strcmp(t.row[0].hex, "bb0001") == 0);

    /* A list cut at any byte before its end is not whole. */
    {
        const char *end = strstr(mock_aircraft, "]\n,\"msg\"");
        size_t cut = (size_t)(end - mock_aircraft);
        int whole = 0;
        for (size_t n = 0u; n <= cut; n++) {
            read_aircraft(&r, &t, mock_aircraft, n, 64u);
            whole += fl_reader_whole(&r);
        }
        CHECK(whole == 0);
        read_aircraft(&r, &t, mock_aircraft, cut + 1u, 64u);
        CHECK(fl_reader_whole(&r));
    }

    /* An empty list is whole; text without a list is not. */
    read_aircraft(&r, &t, "{\"ac\":[]}", 9u, 9u);
    CHECK(fl_reader_whole(&r) && t.count == 0u);
    read_aircraft(&r, &t, "<html>[no] list</html>", 22u, 22u);
    CHECK(!fl_reader_whole(&r));
    read_aircraft(&r, &t, "]", 1u, 1u);
    CHECK(r.bad && !fl_reader_whole(&r));
    memset(deep, '[', sizeof deep);
    read_aircraft(&r, &t, deep, sizeof deep, 100u);
    CHECK(r.bad && !fl_reader_whole(&r));

    /* Numbers out of range leave their fields unset, long text is cut and
     * bytes outside printable ASCII become question marks. */
    {
        static const char odd[] =
            "{\"ac\":[{\"hex\":\"cc0001\",\"flight\":\"\x01\xc3\xa9"
            "LONGCALLSIGN\",\"lat\":10,\"lon\":20,\"alt_baro\":1e39,"
            "\"gs\":-5,\"track\":720,\"baro_rate\":null,\"seen_pos\":-1,"
            "\"a_key_longer_than_the_buffer\":1,"
            "\"squawk\":\"123456789012345678901234567890\"}]}";
        read_aircraft(&r, &t, odd, sizeof odd - 1u, 3u);
        CHECK(fl_reader_whole(&r) && t.count == 1u);
        CHECK(t.row[0].has == (FL_HAS_LAT | FL_HAS_LON));
        CHECK(strcmp(t.row[0].flight, "???LONGC") == 0);
        CHECK(strcmp(t.row[0].squawk, "1234") == 0);
        CHECK(near_to(t.row[0].age_s, 0.0f, 0.0f));
    }

    /* A key longer than the reader is read past. */
    {
        static char text[4096];
        int n = snprintf(text, sizeof text, "{\"ac\":[{\"hex\":\"cc0002\",\"");
        memset(text + n, 'k', 3000u);
        snprintf(text + n + 3000, sizeof text - (size_t)n - 3000u,
                 "\":1,\"lat\":10,\"lon\":20}]}");
        read_aircraft(&r, &t, text, strlen(text), 100u);
        CHECK(fl_reader_whole(&r) && t.count == 1u);
    }

    /* A full table keeps the nearest aircraft whatever their order. */
    {
        static fl_table_t full;
        fl_air_t a;
        float sum = 0.0f;
        memset(&a, 0, sizeof a);
        memset(&full, 0, sizeof full);
        for (unsigned i = 0u; i < 2u * FL_ROWS; i++) {
            a.north = (float)((i * 37u) % (2u * FL_ROWS) + 1u);
            fl_table_add(&full, &a);
            CHECK(full.more == (i >= FL_ROWS));
        }
        for (unsigned i = 0u; i < FL_ROWS; i++) {
            CHECK(full.row[i].north <= (float)FL_ROWS);
            sum += full.row[i].north;
        }
        CHECK(near_to(sum, 0.5f * (float)FL_ROWS * (float)(FL_ROWS + 1u), 0.5f));
        CHECK(fl_table_short(&full, (float)FL_ROWS + 1.0f));
        CHECK(!fl_table_short(&full, (float)FL_ROWS - 1.0f));
        full.more = 0u;
        CHECK(!fl_table_short(&full, (float)FL_ROWS + 1.0f));
    }
}

static char split_tiles[128];   /**< Map of the last setting split */

/** @brief Split a setting, and copy the parts that a test compares. */
static fl_source_t split(const char *setting, char place[48], char url[128],
                         char search[128])
{
    static fl_app_t st;

    snprintf(st.setting, sizeof st.setting, "%s", setting);
    fl_split_setting(&st);
    memcpy(place, st.place, 48u);
    memcpy(url, st.url, 128u);
    memcpy(search, st.search, 128u);
    memcpy(split_tiles, st.tiles, sizeof split_tiles);
    return (fl_source_t)st.source;
}

/** @brief Distances, compass points, projection and movement. */
static void test_flights_geometry(void)
{
    static const char *const points[16] = {
        "N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
        "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"
    };
    char place[48], url[128], search[128];
    float east, north;
    fl_air_t a;

    for (int deg = 0; deg < 360; deg++) {
        float turn = (float)deg * WSDK_PI / 180.0f;
        float e = 73.0f * sinf(turn), n = 73.0f * cosf(turn);
        CHECK(near_to(fl_length(e, n), 73.0f, 0.0073f));
        CHECK(strcmp(fl_compass(e, n),
                     points[(int)(((float)deg + 11.25f) / 22.5f) & 15]) == 0);
    }
    CHECK(fl_length(0.0f, 0.0f) == 0.0f);

    /* One degree of longitude is half as long at 60 degrees north, and the
     * shorter way crosses the 180th meridian. */
    memset(&a, 0, sizeof a);
    a.lat = 60.0f;
    a.lon = -179.5f;
    fl_project(&a, 60.0f, 179.5f);
    CHECK(near_to(a.east, 30.0f, 0.01f) && near_to(a.north, 0.0f, 0.01f));
    a.lon = 179.5f;
    fl_project(&a, 60.0f, -179.5f);
    CHECK(near_to(a.east, -30.0f, 0.01f));

    /* 360 knots for 10 s is one mile, along the track; the age counts. */
    a.east = 1.0f;
    a.north = 2.0f;
    a.speed_kt = 360.0f;
    a.track = 90.0f;
    a.has = FL_HAS_SPEED | FL_HAS_TRACK;
    fl_where(&a, 10.0f, &east, &north);
    CHECK(near_to(east, 2.0f, 0.001f) && near_to(north, 2.0f, 0.001f));
    a.age_s = 10.0f;
    fl_where(&a, 10.0f, &east, &north);
    CHECK(near_to(east, 3.0f, 0.001f));
    fl_where(&a, 9000.0f, &east, &north);
    CHECK(near_to(east, 1.0f + FL_COAST_S / 10.0f, 0.01f));
    a.has = FL_HAS_SPEED;
    fl_where(&a, 10.0f, &east, &north);
    CHECK(near_to(east, 1.0f, 0.0f) && near_to(north, 2.0f, 0.0f));

    CHECK(split(" Harbour Town ", place, url, search) == FL_SRC_LOL);
    CHECK(strcmp(place, "Harbour Town") == 0 && strcmp(search, FL_SEARCH) == 0);
    CHECK(split("1,2 ;", place, url, search) == FL_SRC_LOL);
    CHECK(strcmp(place, "1,2") == 0);
    CHECK(split("1,2; adsb.lol", place, url, search) == FL_SRC_LOL);
    CHECK(split("1,2;adsb.fi ", place, url, search) == FL_SRC_FI);
    CHECK(split("1,2; http://h/aircraft.json", place, url, search) ==
          FL_SRC_URL);
    CHECK(strcmp(url, "http://h/aircraft.json") == 0);
    CHECK(split("1,2; ftp://h", place, url, search) == FL_SRC_BAD);
    CHECK(split("X1, Y ;; https://h/search ", place, url, search) == FL_SRC_LOL);
    CHECK(strcmp(place, "X1, Y") == 0 && strcmp(search, "https://h/search") == 0);
    CHECK(split("1,2; adsb.fi ;http://h/s", place, url, search) == FL_SRC_FI);
    CHECK(strcmp(search, "http://h/s") == 0);
    CHECK(split("1,2; adsb.fi; ", place, url, search) == FL_SRC_FI);
    CHECK(strcmp(search, FL_SEARCH) == 0);
    CHECK(split("1,2; adsb.fi; h/s", place, url, search) == FL_SRC_BAD);
    CHECK(strcmp(split_tiles, FL_TILES) == 0);
    CHECK(split("1,2;;; off", place, url, search) == FL_SRC_LOL);
    CHECK(split_tiles[0] == '\0' && strcmp(search, FL_SEARCH) == 0);
    CHECK(split("1,2; adsb.fi; http://h/s ; https://t/x ", place, url,
                search) == FL_SRC_FI);
    CHECK(strcmp(split_tiles, "https://t/x") == 0);
    CHECK(strcmp(search, "http://h/s") == 0);
    CHECK(split("1,2;;;on", place, url, search) == FL_SRC_BAD);
}

/** @brief Postcodes in the setting, their search and its reply. */
static void test_flights_postcodes(void)
{
    static const struct {
        const char *place, *code, *country;
        fl_place_t  kind;
    } cases[] = {
        { "110037, India", "110037", "India", FL_PLACE_CODE },
        { "110037 , New Delhi, India", "110037", "India", FL_PLACE_CODE },
        { "TW6 1EW, UK", "TW6 1EW", "UK", FL_PLACE_CODE },
        { "tw6 1ew, uk", "tw6 1ew", "uk", FL_PLACE_CODE },
        { "D02 X285,Ireland", "D02 X285", "Ireland", FL_PLACE_CODE },
        { "LV-1053, LV", "LV-1053", "LV", FL_PLACE_CODE },
        { "12345-6789, USA", "12345-6789", "USA", FL_PLACE_CODE },
        { "75001, \xc3\x89tats", "75001", "\xc3\x89tats", FL_PLACE_CODE },
        { "110037", "110037", "", FL_PLACE_BARE },
        { "TW6 1EW,", "TW6 1EW", "", FL_PLACE_BARE },
        { "Singapore", NULL, NULL, FL_PLACE_NAME },
        { "Delhi, India", NULL, NULL, FL_PLACE_NAME },
        { "Ab, Cd", NULL, NULL, FL_PLACE_NAME },
        { "Area 51, USA", NULL, NULL, FL_PLACE_NAME },
        { "Paris 15", NULL, NULL, FL_PLACE_NAME },
        { "B\xc3\xa9 1, France", NULL, NULL, FL_PLACE_NAME },
        { "95.5, 20", NULL, NULL, FL_PLACE_NAME },
        { "95, 200", NULL, NULL, FL_PLACE_NAME },
        { "12345678901, India", NULL, NULL, FL_PLACE_NAME },
        { "1.1, India", NULL, NULL, FL_PLACE_NAME },
        { "", NULL, NULL, FL_PLACE_NAME }
    };
    static const char *const none[] = {
        "[]", "", "<html>", "[{\"lat\":\"1.5\"}]", "[{\"lat\":1.5,\"lon\":2.5}]",
        "[{\"lat\":\"91\",\"lon\":\"2\"}]", "[{\"lat\":\"-91\",\"lon\":\"2\"}]",
        "[{\"lat\":\"1\",\"lon\":\"-181\"}]", "[{\"lat\":\"1\",\"lon\":\"181\"}]",
        "[{\"lat\":\"1x\",\"lon\":\"2\"}]", "[{\"lat\":\"\",\"lon\":\"2\"}]"
    };
    char code[12], country[40], url[320], name[48], tiny[13];
    float lat = 7.0f, lon = 8.0f;

    for (size_t i = 0u; i < sizeof cases / sizeof cases[0]; i++) {
        CHECK(fl_split_postcode(cases[i].place, code, sizeof code, country,
                                sizeof country) == cases[i].kind);
        CHECK(!cases[i].code || (strcmp(code, cases[i].code) == 0 &&
                                 strcmp(country, cases[i].country) == 0));
    }

    CHECK(fl_search_url(url, sizeof url, FL_SEARCH, "TW6 1EW", "United Kingdom"));
    CHECK(strcmp(url, "https://nominatim.openstreetmap.org/search?format=jsonv2"
                      "&limit=1&accept-language=en&postalcode=TW6%201EW"
                      "&country=United%20Kingdom") == 0);
    /* An address that does not fit whole is refused at each length. */
    for (size_t cap = 1u; cap <= strlen(url); cap++) {
        char part[320];
        CHECK(!fl_search_url(part, cap, FL_SEARCH, "TW6 1EW", "United Kingdom"));
    }

    CHECK(fl_search_result(mock_code_in, &lat, &lon, name, sizeof name));
    CHECK(near_to(lat, 28.5445f, 0.0001f) && near_to(lon, 77.1239f, 0.0001f));
    CHECK(strcmp(name, "110037, Najafgarh") == 0);
    CHECK(fl_search_result(mock_code_gb, &lat, &lon, name, sizeof name));
    CHECK(near_to(lat, 51.4692f, 0.0001f) && near_to(lon, -0.4509f, 0.0001f));
    CHECK(strcmp(name, "TW6 1EW, London Borough of Hillingdon") == 0);
    CHECK(fl_search_result(mock_code_gb, &lat, &lon, tiny, sizeof tiny));
    CHECK(strcmp(tiny, "TW6 1EW, Lon") == 0);
    CHECK(fl_search_result("[{\"lat\":\"1\",\"lon\":\"2\",\"display_name\":"
                           "\"12345678901\xc3\xa9\"}]", &lat, &lon, tiny,
                           sizeof tiny));
    CHECK(strcmp(tiny, "12345678901") == 0);
    CHECK(fl_search_result("[{\"lat\":\"-90\",\"lon\":\"-180\"}]", &lat, &lon,
                           name, sizeof name));
    CHECK(lat == -90.0f && lon == -180.0f && name[0] == '\0');
    CHECK(fl_search_result("[{\"lat\":\"90\",\"lon\":\"180\"}]", &lat, &lon,
                           name, sizeof name));
    CHECK(lat == 90.0f && lon == 180.0f);
    for (size_t i = 0u; i < sizeof none / sizeof none[0]; i++) {
        lat = 7.0f;
        lon = 8.0f;
        CHECK(!fl_search_result(none[i], &lat, &lon, name, sizeof name));
        CHECK(lat == 7.0f && lon == 8.0f);
    }
}

/** @brief Airlines, addresses, distances and texts of the routes. */
static void test_flights_route_data(void)
{
    static const struct {
        const char *flight;
        int         airline;
        const char *name;
    } calls[] = {
        { "SIA322", 1, "Singapore Airlines" }, { "TGW1", 1, "Scoot" },
        { "BAW12AB", 1, "British Airways" }, { "ZZZ1", 1, "" },
        { "SIA", 0, "" }, { "SIAX1", 0, "" }, { "SI", 0, "" }, { "", 0, "" },
        { "sia322", 0, "" }, { "9VSKA", 0, "" }, { "N123AB", 0, "" },
        { "SIA3/2", 0, "" }, { "SIA3 2", 0, "" }
    };
    static const struct {
        float a, b, c, d, nm;
    } ways[] = {
        { 1.35019f, 103.994003f, 51.4706f, -0.461941f, 5876.566f },
        { 33.942501f, -118.407997f, 35.764702f, 140.386002f, 4726.73f },
        { 51.148102f, -0.190278f, 36.6749f, -4.49911f, 888.349f },
        { 10.0f, 20.0f, 10.1f, 20.0f, 6.004f },
        { 0.0f, 0.0f, 0.0f, 180.0f, 10807.393f },
        { 89.0f, 0.0f, 89.0f, 180.0f, 120.082f },
        { -33.0f, 151.0f, 33.0f, -28.0f, 10757.038f },
        { 7.0f, 8.0f, 7.0f, 8.0f, 0.0f }
    };
    static const struct {
        const char *json, *text;
    } texts[] = {
        { "\"Delhi\",", "Delhi" }, { "\"M\\u00e1laga\"", "M\xc3\xa1laga" },
        { "\"\\u0141\\u00F3d\\u017a\"", "\xc5\x81\xc3\xb3" "d\xc5\xba" },
        { "\"\\u20ac\"", "\xe2\x82\xac" }, { "\"a\\\"b\\/c\"", "a\"b/c" },
        { "\"Z\xc3\xbcrich\"", "Z\xc3\xbcrich" }, { "\"\\ud83d\"", "?" },
        { "\"\\u000a\"", "?" }, { "\"open", "open" }, { "\"cut\\", "cut" },
        { "\"cut\\u00", "cut?" }, { "\"bad\xc3", "bad" }, { "null", "" },
        { "", "" }, { "\"12345678901\\u00e1\"", "12345678901" },
        { "\"12345678901\xc3\xa1\"", "12345678901" },
        { "\"1234567890123\"", "123456789012" }
    };
    char out[80], small[13];
    const char *line = fl_airlines;
    int lines = 0;

    for (size_t i = 0u; i < sizeof calls / sizeof calls[0]; i++) {
        CHECK(fl_is_airline(calls[i].flight) == calls[i].airline);
        CHECK(fl_airline(calls[i].flight, out, sizeof out) ==
              (calls[i].name[0] != '\0'));
        CHECK(strcmp(out, calls[i].name) == 0);
    }
    /* Every line of the table is found under its own code. */
    while (*line != '\0') {
        const char *end = strchr(line, '\n');
        char call[8];

        snprintf(call, sizeof call, "%.3s1", line);
        CHECK(end && end - line > 4 && end - line < 80);
        CHECK(fl_airline(call, out, sizeof out));
        CHECK(strlen(out) == (size_t)(end - line) - 3u &&
              memcmp(out, line + 3, strlen(out)) == 0);
        line = end + 1;
        lines++;
    }
    CHECK(lines == 600);

    fl_route_url("SIA322", out, sizeof out);
    CHECK(strcmp(out, "https://vrs-standing-data.adsb.lol/routes/SI/"
                      "SIA322.json") == 0);
    for (size_t i = 0u; i < sizeof ways / sizeof ways[0]; i++) {
        fl_spot_t a = fl_spot(ways[i].a, ways[i].b);
        fl_spot_t b = fl_spot(ways[i].c, ways[i].d);

        CHECK(near_to(fl_between(a, b), ways[i].nm, 0.5f + ways[i].nm * 3e-4f));
        CHECK(near_to(fl_between(b, a), ways[i].nm, 0.5f + ways[i].nm * 3e-4f));
    }
    for (size_t i = 0u; i < sizeof texts / sizeof texts[0]; i++) {
        fl_json_text(texts[i].json, small, sizeof small);
        CHECK(strcmp(small, texts[i].text) == 0);
    }
    fl_json_text(NULL, small, sizeof small);
    CHECK(small[0] == '\0');
}

/** @brief The leg chosen from a route, and the routes that are kept. */
static void test_flights_route_legs(void)
{
    static const struct {
        const char *body;
        float       lat, lon, track;
        const char *from, *to;
    } legs[] = {
        { mock_route_london, 1.5f, 103.8f, 320.0f, "Singapore", "London" },
        { mock_route_london, 28.5f, 77.0f, -1.0f, "Singapore", "London" },
        { mock_route_london, 51.4f, -0.3f, 270.0f, "Singapore", "London" },
        { mock_route_london, -33.9f, 151.2f, 0.0f, "", "" },
        { mock_route_london, 40.6f, -73.8f, 0.0f, "", "" },
        { mock_route_tokyo, 1.6f, 104.2f, 200.0f, "Tokyo", "Singapore" },
        { mock_route_tokyo, 20.0f, 125.0f, 220.0f, "Tokyo", "Singapore" },
        { mock_route_tokyo, 47.0f, -160.0f, 270.0f, "Los Angeles", "Tokyo" },
        { mock_route_malaga, 44.0f, -2.5f, 200.0f, "London",
          "M\xc3\xa1laga" },
        { mock_route_malaga, 44.0f, -2.5f, 15.0f, "M\xc3\xa1laga",
          "London" },
        { mock_route_malaga, 44.0f, -2.5f, -1.0f, "London",
          "M\xc3\xa1laga" }
    };
    static const char *const none[] = {
        "", "{}", "<html>404</html>", "{\"_airports\":[]}",
        "{\"_airports\":null}",
        "{\"_airports\":[{\"location\":\"A\",\"lat\":1,\"lon\":2}]}",
        "{\"_airports\":[{\"location\":\"\",\"lat\":1,\"lon\":2},"
        "{\"location\":\"B\",\"lat\":1,\"lon\":3}]}",
        "{\"_airports\":[{\"lat\":1,\"lon\":2},"
        "{\"location\":\"B\",\"lat\":1,\"lon\":3}]}",
        "{\"_airports\":[{\"location\":\"A\",\"lat\":1,\"lon\":2}],"
        "\"more\":[{\"location\":\"B\",\"lat\":1,\"lon\":3}]}"
    };
    static char part[sizeof mock_route_london];
    static fl_route_t kept[FL_ROUTES];
    fl_route_t route;

    memset(&route, 0, sizeof route);
    for (size_t i = 0u; i < sizeof legs / sizeof legs[0]; i++) {
        CHECK(fl_route_read(legs[i].body, legs[i].lat, legs[i].lon,
                            legs[i].track, &route) == (legs[i].from[0] != '\0'));
        CHECK(strcmp(route.from, legs[i].from) == 0);
        CHECK(strcmp(route.to, legs[i].to) == 0);
    }
    for (size_t i = 0u; i < sizeof none / sizeof none[0]; i++) {
        strcpy(route.from, "old");
        CHECK(!fl_route_read(none[i], 1.0f, 2.5f, 90.0f, &route));
        CHECK(route.from[0] == '\0' && route.to[0] == '\0');
    }
    /* A reply cut at any length has the whole route or none. */
    for (size_t n = 0u; n < sizeof mock_route_london; n++) {
        memcpy(part, mock_route_london, n);
        part[n] = '\0';
        if (fl_route_read(part, 1.5f, 103.8f, 320.0f, &route)) {
            CHECK(n > 700u && strcmp(route.to, "London") == 0);
        } else {
            CHECK(route.from[0] == '\0');
        }
    }

    /* The oldest makes room, also after the clock's units have wrapped. */
    CHECK(!fl_route_find(kept, "") && !fl_route_find(kept, "AAA0"));
    memset(&route, 0, sizeof route);
    for (unsigned i = 0u; i < FL_ROUTES + 3u; i++) {
        snprintf(route.flight, sizeof route.flight, "AAA%u", i);
        route.read = 0xfffffff0u + i;
        fl_route_keep(kept, &route);
    }
    for (unsigned i = 0u; i < FL_ROUTES + 3u; i++) {
        char call[9];

        snprintf(call, sizeof call, "AAA%u", i);
        CHECK((fl_route_find(kept, call) != NULL) == (i >= 3u));
    }
    strcpy(route.flight, "AAA9");
    strcpy(route.to, "There");
    fl_route_keep(kept, &route);
    CHECK(strcmp(fl_route_find(kept, "AAA9")->to, "There") == 0);
    CHECK(fl_route_find(kept, "AAA3") && !fl_route_find(kept, ""));
}

/** @brief Start the widget with a setting. */
static fl_app_t *open_flights(const char *store, w_host_t *hc,
                               tiku_app_services_t *svcs, int *t)
{
    void *state = NULL;

    int tiles = mhttp.tiles, routes = mhttp.routes;

    memset(&mhttp, 0, sizeof mhttp);
    mhttp.tiles = tiles;
    mhttp.routes = routes;
    write_store("/data/ts/flights", store);
    init_host(hc, svcs);
    CHECK(widget_flights_app.start(&state, svcs) == 0);
    CHECK(state != NULL);
    *t = 0;
    return state;
}

/** @brief Start the widget with a setting and run its first refresh. */
static fl_app_t *start_flights(const char *store, w_host_t *hc,
                               tiku_app_services_t *svcs, int *t)
{
    fl_app_t *w = open_flights(store, hc, svcs, t);

    run_ticks(&widget_flights_app, w, t, 200);
    return w;
}

/* Layout of the Flights window: the map, the centre and radius of its outer
 * ring, and the column at its right. AT_X and AT_Y take pixels from the
 * centre on a map whose outer ring has a radius of 144. */
enum {
    MAP_X = 18, MAP_Y = 75, MAP_W = 439, MAP_H = 355, MAP_CX = 237,
    MAP_CY = 252, MAP_R = 174, MAP_RIGHT = MAP_X + MAP_W,
    MAP_BOTTOM = MAP_Y + MAP_H, COL_X = 469, COL_W = 185, COL_LINE = 19,
    ZOOM_Y = 276, ZOOM_IN_X = 628, ZOOM_OUT_X = 495,
    FL_W_TEST = 672, FL_H_TEST = 446
};
#define AT_X(x) (MAP_CX + (x) * MAP_R / 144)
#define AT_Y(y) (MAP_CY + (y) * MAP_R / 144)

/** @brief Tap the map at a position given in nautical miles. */
static void tap_map(fl_app_t *w, float east, float north)
{
    static const float nm[FL_RANGES] = { 1.0f, 2.0f, 5.0f, 10.0f, 25.0f,
                                         50.0f, 100.0f };
    float scale = (float)MAP_R / nm[w->range];

    send_click(&widget_flights_app, w, MAP_CX + (int)(east * scale),
               MAP_CY - (int)(north * scale));
}

/** @brief Tap a zoom button: the one for a closer range is at the right. */
static void tap_zoom(fl_app_t *w, int closer)
{
    send_click(&widget_flights_app, w, closer ? ZOOM_IN_X : ZOOM_OUT_X,
               ZOOM_Y);
}

/** @brief Tap a zoom button until the range is the one of this index. */
static void tap_range(fl_app_t *w, unsigned index)
{
    for (int i = 0; i < FL_RANGES && w->range != index; i++) {
        tap_zoom(w, w->range > index);
    }
    CHECK(w->range == index);
}

/** @brief Return the ticks of 200 ms from tick @p t to the next attempt. */
static int ticks_to_due(const fl_app_t *w, int t)
{
    return (int)(((int64_t)w->core.sched.due << 20) / 200000LL) + 1 - t;
}

/** @brief Refresh, movement, taps, ranges and refusals of the service. */
static void test_flights(const char *preview_dir)
{
    const tiku_app_descriptor_t *app = &widget_flights_app;
    w_host_t hc;
    tiku_app_services_t svcs;
    fl_app_t *w;
    char store[512];
    int t, redraws;

    w = start_flights("place=10.004,20.004\n", &hc, &svcs, &t);
    CHECK(hc.surf.w == 672 && hc.surf.h == 446 && hc.place_hint == TIKU_APP_PLACE_NOTE);
    CHECK(mhttp.reqs_seen == 1 && w->have_air);
    CHECK(strcmp(mhttp.last_url,
                 "https://api.adsb.lol/v2/point/10.00/20.00/108") == 0);
    CHECK(w->table[w->live].count == 4u);
    save_previews(&hc, preview_dir, "flights");

    /* TEST01 flies east at one mile in 10 s, so the window is drawn again
     * between refreshes, and a position moves with the time. */
    redraws = hc.redraws;
    run_ticks(app, w, &t, 200);
    CHECK(mhttp.reqs_seen == 1 && hc.redraws > redraws + 10);
    {
        float since = (float)(w->now_us - w->loaded_us) * 1e-6f, east, north;
        fl_where(&w->table[w->live].row[0], since, &east, &north);
        CHECK(east > 5.0f && near_to(east, since / 10.0f, 0.3f));
        /* A tap where the aircraft is now chooses it, one where the reply
         * placed it does not, and one on an empty place clears the choice. */
        tap_map(w, east, north);
        CHECK(strcmp(w->chosen, "aa0001") == 0);
        tap_map(w, -20.0f, 30.0f);
        CHECK(w->chosen[0] == '\0');
    }
    tap_map(w, 5.9f, -6.0f);
    CHECK(strcmp(w->chosen, "aa0002") == 0);
    save_previews(&hc, preview_dir, "flights_chosen");

    /* The refresh is due 180 units after the last, and not before. A choice
     * that the new list lacks is dropped. */
    mhttp.aircraft = mock_aircraft_later;
    CHECK(w->core.sched.due - WNET_UNITS(w->loaded_us) == 180u);
    run_ticks(app, w, &t, ticks_to_due(w, t) - 2);
    CHECK(mhttp.reqs_seen == 1);
    run_ticks(app, w, &t, 10);
    CHECK(mhttp.reqs_seen == 2 && w->table[w->live].count == 1u);
    CHECK(w->chosen[0] == '\0');

    /* A smaller range is a part of the loaded one. A larger range is
     * requested at once, and the range is saved. */
    tap_range(w, 4u);
    run_ticks(app, w, &t, 60);
    CHECK(w->range == 4u && mhttp.reqs_seen == 2);
    read_store("/data/ts/flights", store, sizeof store);
    CHECK(strstr(store, "place=10.004,20.004\nrange=25\n") != NULL);
    tap_range(w, 6u);
    run_ticks(app, w, &t, 60);
    CHECK(w->range == 6u && mhttp.reqs_seen == 3);
    CHECK(strstr(mhttp.last_url, "/10.00/20.00/189") != NULL);

    /* A larger range tapped while a request is open is requested next. */
    tap_range(w, 3u);
    click_sync(app, w, &hc);
    run_ticks(app, w, &t, 12);
    CHECK(w->core.fetch.id == 0u && mhttp.reqs_seen == 4);
    run_ticks(app, w, &t, 12);
    mhttp.aircraft = mock_aircraft;
    click_sync(app, w, &hc);
    app->tick(w, (int64_t)++t * 200000LL);
    CHECK(w->core.fetch.id != 0u && mhttp.reqs_seen == 5);
    CHECK(strstr(mhttp.last_url, "/10.00/20.00/43") != NULL);
    tap_range(w, 5u);
    run_ticks(app, w, &t, 60);
    CHECK(mhttp.reqs_seen == 6 && w->loaded_nm == 108);

    /* A reply that is cut short leaves the table as it was. */
    mhttp.aircraft = "{\"ac\":[{\"hex\":\"aa0001\",\"lat\":10,\"lon\":20}";
    click_sync(app, w, &hc);
    run_ticks(app, w, &t, 20);
    CHECK(mhttp.reqs_seen == 7 && w->core.sched.failed);
    CHECK(w->table[w->live].count == 4u);

    /* Status 429 is answered with a wait of 900 units. */
    mhttp.aircraft = NULL;
    mhttp.status = 429;
    click_sync(app, w, &hc);
    run_ticks(app, w, &t, 20);
    CHECK(mhttp.reqs_seen == 8 && w->limited && w->table[w->live].count == 4u);
    mhttp.status = 0;
    CHECK(near_to((float)ticks_to_due(w, t), 4719.0f, 25.0f));
    tap_range(w, 6u);
    run_ticks(app, w, &t, 20);
    CHECK(w->range == 6u && mhttp.reqs_seen == 8);
    tap_range(w, 5u);
    run_ticks(app, w, &t, ticks_to_due(w, t) - 102);
    CHECK(mhttp.reqs_seen == 8);

    /* By then the positions have stopped and the window is not redrawn for
     * them; the caption changes once a minute. */
    redraws = hc.redraws;
    run_ticks(app, w, &t, 100);
    CHECK(mhttp.reqs_seen == 8 && hc.redraws <= redraws + 1);
    save_previews(&hc, preview_dir, "flights_stale");
    run_ticks(app, w, &t, 10);
    CHECK(mhttp.reqs_seen == 9 && !w->limited);

    /* A replaced request starts again after the slot's wait of 25 units. */
    mhttp.lose = 1;
    click_sync(app, w, &hc);
    run_ticks(app, w, &t, 123);
    CHECK(mhttp.reqs_seen == 10);
    run_ticks(app, w, &t, 27);
    CHECK(mhttp.reqs_seen == 11 && !w->core.sched.failed);

    app->stop(w);
    free(hc.px);
}

/** @brief Return whether two drawings agree within a rectangle. */
static int same_pixels(const tiku_surface_t *a, const tiku_surface_t *b,
                       tiku_rect_t r)
{
    for (int y = r.y; y < r.y + r.h; y++) {
        if (memcmp(a->px + y * a->stride + r.x, b->px + y * b->stride + r.x,
                   (size_t)r.w * sizeof *a->px) != 0) {
            return 0;
        }
    }
    return 1;
}

/** @brief Return the largest difference between two colours' channels. */
static int colour_gap(tiku_rgb_t a, tiku_rgb_t b)
{
    int gap = 0;

    for (int shift = 0; shift < 24; shift += 8) {
        int d = (int)((a >> shift) & 0xffu) - (int)((b >> shift) & 0xffu);
        if (d < 0) d = -d;
        if (d > gap) gap = d;
    }
    return gap;
}

/** @brief Save the window in the theme without colour. */
static void save_mono(w_host_t *hc, const char *preview_dir, const char *name)
{
    char p[256];

    if (!preview_dir) return;
    snprintf(p, sizeof p, "%s/widget_%s_mono.ppm", preview_dir, name);
    tiku_theme_set(tiku_theme_mono());
    wh_redraw(hc, 1u);
    save_ppm(&hc->surf, p);
}

/** @brief Return the pixel of a drawing at a position. */
static tiku_rgb_t pixel(const w_host_t *hc, int x, int y)
{
    return hc->surf.px[y * hc->surf.stride + x] & 0xffffffu;
}

/** @brief Return the colour of a rain strength, 1 to 4, in the legend. */
static tiku_rgb_t rain_swatch(const w_host_t *hc, int strength)
{
    return pixel(hc, COL_X + (strength - 1) * COL_W / 4 + 20, 382);
}

/**
 * @brief Compare the drawing with an empty map: a callsign stays off the
 *        ring's label, and a ring marks the aircraft that is described.
 */
static void test_flights_drawing(const char *preview_dir)
{
    /* CROWDED is 49 pixels left of the centre and 167 below it, beside the
     * label of the outer ring; SECOND is 60 right of it and 82 below;
     * OUTSIDE is 222 right of it, three past the last column of the map. */
    static const char corner[] =
        "{\"ac\":[{\"hex\":\"dd0001\",\"flight\":\"CROWDED\","
        "\"lat\":9.2002,\"lon\":19.7620},"
        "{\"hex\":\"dd0002\",\"flight\":\"SECOND\","
        "\"lat\":9.6073,\"lon\":20.2916},"
        "{\"hex\":\"dd0003\",\"flight\":\"OUTSIDE\","
        "\"lat\":10.0,\"lon\":21.0796}]}";
    static const tiku_rect_t crowded = { MAP_CX - 49, MAP_CY + 158, 1, 1 };
    static const tiku_rect_t second = { MAP_CX + 60, MAP_CY + 73, 1, 1 };
    const tiku_font_t *sf = wsdk_small_font();
    const tiku_app_descriptor_t *app = &widget_flights_app;
    w_host_t hc, blank;
    tiku_app_services_t svcs, blank_svcs;
    fl_app_t *w, *none;
    tiku_rect_t label;
    int t;

    label = (tiku_rect_t){ MAP_CX - 3 - tiku_text_width(sf, "50 nm"),
                           MAP_CY + MAP_R - sf->height,
                           tiku_text_width(sf, "50 nm"), sf->height };
    none = start_flights("place=10,20\n", &blank, &blank_svcs, &t);
    mhttp.aircraft = "{\"ac\":[]}";
    click_sync(app, none, &blank);
    run_ticks(app, none, &t, 20);
    CHECK(none->table[none->live].count == 0u);

    w = start_flights("place=10,20\n", &hc, &svcs, &t);
    mhttp.aircraft = corner;
    click_sync(app, w, &hc);
    run_ticks(app, w, &t, 20);
    CHECK(w->table[w->live].count == 3u);
    CHECK(!same_pixels(&hc.surf, &blank.surf, (tiku_rect_t){ MAP_CX - 53, MAP_CY + 163, 9, 9 }));
    CHECK(same_pixels(&hc.surf, &blank.surf, label));

    /* SECOND is nearer, so the ring is around it until CROWDED is tapped.
     * The top of a ring is nine pixels above its mark. */
    CHECK(same_pixels(&hc.surf, &blank.surf, crowded));
    CHECK(!same_pixels(&hc.surf, &blank.surf, second));
    send_click(app, w, MAP_CX - 47, MAP_CY + 169);
    CHECK(strcmp(w->chosen, "dd0001") == 0);
    CHECK(!same_pixels(&hc.surf, &blank.surf, crowded));
    CHECK(same_pixels(&hc.surf, &blank.surf, second));

    /* An aircraft outside the map is not drawn and cannot be tapped. */
    send_click(app, w, MAP_CX + 217, MAP_CY);
    CHECK(w->chosen[0] == '\0');
    CHECK(same_pixels(&hc.surf, &blank.surf, (tiku_rect_t){ MAP_RIGHT - 37, MAP_CY - 21, 37, 40 }));

    /* The four altitude colours differ from each other and from the card by
     * at least 32 levels, and the rain's from each other and from the dry
     * map by at least 20, in the theme without colour too. */
    for (int theme = 0; theme < 3; theme++) {
        tiku_rgb_t c[5], r[5];

        tiku_theme_set(theme == 0 ? NULL : theme == 1 ? tiku_theme_dark()
                                                      : tiku_theme_mono());
        wh_redraw(&blank, 1u);
        for (int i = 0; i < 4; i++) {
            c[i] = pixel(&blank, COL_X + 3 + i % 2 * (COL_W / 2),
                         323 + i / 2 * 15 + sf->height / 2);
            r[i] = rain_swatch(&blank, i + 1);
        }
        c[4] = TIKU_C_DOC & 0xffffffu;
        r[4] = pixel(&blank, AT_X(-107), AT_Y(-121));
        for (int i = 0; i < 5; i++) {
            for (int k = 0; k < i; k++) {
                CHECK(colour_gap(c[i], c[k]) >= 32);
                CHECK(colour_gap(r[i], r[k]) >= 20);
            }
        }
    }
    save_mono(&hc, preview_dir, "flights");
    tiku_theme_set(NULL);

    app->stop(w);
    app->stop(none);
    free(hc.px);
    free(blank.px);
}

/** @brief The frame index, the strengths and the scale of a radar image. */
static void test_flights_rain_data(void)
{
    static fl_rain_t r;
    static char text[sizeof mock_frames];
    static const struct { const char *from, *to; } bad[] = {
        { "https://tile", "http:///tile" },
        { "tilecache.rainviewer.com", "tilecacheerainviewer.com" },
        { "tilecache.rainviewer.com", "rainviewer.com.example.c" },
        { "tilecache.rainviewer.com", "x@tilecac.rainviewer.com" },
        { "/v2/radar/38153e241ee2", "/v2/radar/38153e24?ee2" },
        { "/v2/radar/38153e241ee2", "xv2/radar/38153e241ee2" }
    };
    char base[128];
    uint32_t age = 0u;
    size_t end = (size_t)(strstr(mock_frames, "}],\"nowcast") - mock_frames);

    CHECK(fl_rain_frame(mock_frames, base, sizeof base, &age));
    CHECK(strcmp(base, "https://tilecache.rainviewer.com"
                       "/v2/radar/38153e241ee2") == 0);
    CHECK(age == 480u);
    CHECK(!fl_rain_frame(mock_frames, base, 40u, &age));

    /* An index cut inside the list of past frames has no newest one. */
    for (size_t n = 0u; n <= end + 1u; n++) {
        memcpy(text, mock_frames, n);
        text[n] = '\0';
        CHECK(!fl_rain_frame(text, base, sizeof base, &age));
    }
    CHECK(!fl_rain_frame("{\"host\":\"https://a.rainviewer.com\","
                         "\"radar\":{\"past\":[]}}", base, sizeof base, &age));
    for (size_t i = 0u; i < sizeof bad / sizeof bad[0]; i++) {
        char *at;
        memcpy(text, mock_frames, sizeof text);
        at = strstr(text, bad[i].from);
        CHECK(at != NULL && strlen(bad[i].from) == strlen(bad[i].to));
        memcpy(at, bad[i].to, strlen(bad[i].to));
        CHECK(!fl_rain_frame(text, base, sizeof base, &age));
    }

    /* The first, the last and some colours between, and their strengths. */
    CHECK(fl_rain_level(0x636159u) == 1u && fl_rain_level(0xffffffu) == 76u);
    CHECK(fl_rain_level(0x88ddeeu) == 26u && fl_rain_level(0xff4400u) == 56u);
    CHECK(fl_rain_level(0x123456u) == 0u && fl_rain_level(0u) == 0u);
    for (int dbz = -10; dbz <= 65; dbz++) {
        unsigned want = dbz < 15 ? 0u : dbz < 25 ? 1u : dbz < 35 ? 2u
                      : dbz < 45 ? 3u : 4u;
        CHECK(fl_rain_class((unsigned)(dbz + 11)) == want);
    }
    CHECK(fl_rain_class(0u) == 0u);

    /* The image reaches past the sides of the map, and the next zoom would
     * not. The farthest north and south have none. */
    CHECK(fl_rain_zoom(10.0f, 65.8f) == 7 && fl_rain_zoom(10.0f, 131.6f) == 6);
    CHECK(fl_rain_zoom(60.0f, 131.6f) == 5 && fl_rain_zoom(0.0f, 1.0f) == 7);
    CHECK(fl_rain_zoom(80.5f, 65.8f) == 0 && fl_rain_zoom(-80.5f, 65.8f) == 0);

    /* A pixel that is transparent has no level, whatever its colour. */
    {
        static uint32_t px[FL_RAIN_PX * FL_RAIN_PX];
        px[0] = 0xffff4400u;
        px[1] = 0x00ff4400u;
        px[2] = 0xffff4400u;
        memset(r.wet, 1, sizeof r.wet);
        fl_rain_convert(&r, px);
        for (unsigned i = 0u; i < FL_RAIN_PX; i++) CHECK(!r.wet[i] == (i > 0u));
        CHECK(r.level[0] == 56u && r.level[1] == 0u && r.level[2] == 56u);
        CHECK(r.level[3] == 0u);
    }

    /* Levels that rise by one every column, and then row, give back the
     * position that a sample was taken at, to the nearest pixel. It is
     * compared with the projection computed without the approximations of
     * fl_rain_row(). */
    for (int down = 0; down < 2; down++) {
        memset(r.wet, 1, sizeof r.wet);
        for (unsigned i = 0u; i < sizeof r.level; i++) {
            r.level[i] = (uint8_t)(down ? i / FL_RAIN_PX : i % FL_RAIN_PX);
        }
        for (int lat = -78; lat <= 78; lat += 13) {
            for (int reach = 13; reach <= 132; reach += 17) {
                uint8_t row[11];
                double rad = 3.14159265358979 / 180.0, size;

                r.lat = (float)lat + 0.02f;
                r.lon = 20.02f;
                r.zoom = fl_rain_zoom((float)lat, (float)reach);
                size = 256.0 * (double)(1 << r.zoom);
                for (int north = -reach * 3 / 4; north <= reach * 3 / 4;
                     north += 7) {
                    double at = lat + north / 60.0;
                    double y = 128.0 - size / (2.0 * 180.0 * rad) *
                               (asinh(tan(at * rad)) -
                                asinh(tan((double)r.lat * rad)));
                    fl_rain_row(&r, (float)lat, 20.0f, (float)north,
                                (float)-reach, (float)reach / 5.0f, 11, row);
                    for (int i = 0; i < 11; i++) {
                        double east = reach * (i / 5.0 - 1.0);
                        double lon = east / 60.0 /
                                     cos(0.5 * (at + lat) * rad) - 0.02;
                        double x = 128.0 + lon / 360.0 * size;
                        double want = (down ? y : x) - 0.5;
                        CHECK(want < 1.0 || want > 254.0 ||
                              (row[i] > want - 0.85 && row[i] < want + 0.85));
                    }
                }
            }
        }
    }

    /* One pixel with rain gives each sample between it and its neighbours
     * its share, and no other sample a level. */
    memset(r.level, 0, sizeof r.level);
    memset(r.wet, 0, sizeof r.wet);
    r.level[100 * FL_RAIN_PX + 90] = 240u;
    r.wet[100] = 1u;
    r.lat = r.lon = 0.0f;
    r.zoom = 7;
    {
        double size = 256.0 * 128.0, step = 360.0 / size * 60.0;
        int sides = 0;

        for (int down = -12; down <= 12; down++) {
            double y = 100.0 + down / 8.0;
            double up = (127.5 - y) * 2.0 * 3.14159265358979 / size;
            double lat = atan(sinh(up)) * 57.2957795130823;
            double wide = 1.0 / cos(0.5 * lat / 57.2957795130823);
            uint8_t row[25];

            fl_rain_row(&r, 0.0f, 0.0f, (float)(lat * 60.0),
                        (float)((88.5 - 127.5) * step / wide),
                        (float)(step / wide / 8.0), 25, row);
            for (int i = 0; i < 25; i++) {
                double x = 88.5 + i / 8.0;
                double want = 240.0 * fmax(0.0, 1.0 - fabs(x - 90.0)) *
                              fmax(0.0, 1.0 - fabs(y - 100.0));

                CHECK(fabs(row[i] - want) < 4.0);
                sides += want > 8.0;
            }
        }
        CHECK(sides > 150);
    }

    /* Points off the image have no level. */
    memset(r.level, 40, sizeof r.level);
    memset(r.wet, 1, sizeof r.wet);
    r.lat = r.lon = 0.0f;
    r.zoom = 7;
    {
        uint8_t row[3];
        fl_rain_row(&r, 0.0f, 0.0f, 0.0f, -100.0f, 100.0f, 3, row);
        CHECK(row[0] == 0u && row[1] == 40u && row[2] == 0u);
        fl_rain_row(&r, 0.0f, 0.0f, 100.0f, -100.0f, 100.0f, 3, row);
        CHECK(row[1] == 0u);
        fl_rain_row(&r, 0.0f, 0.0f, -100.0f, -100.0f, 100.0f, 3, row);
        CHECK(row[1] == 0u);
    }
}

/** @brief Run until the next rain request, at most @p most ticks. */
static void run_to_rain(fl_app_t *w, int *t, int most)
{
    int seen = mhttp.rain_seen;

    while (mhttp.rain_seen == seen && most-- > 0) {
        run_ticks(&widget_flights_app, w, t, 1);
    }
}

/** @brief The rain under the aircraft: requests, positions and failures. */
static void test_flights_rain(const char *preview_dir)
{
    static const char later[] =
        "{\"generated\":1798366200,\"host\":\"https://tilecache.rainviewer.com\","
        "\"radar\":{\"past\":[{\"time\":1798366200,"
        "\"path\":\"/v2/radar/0bd0ced48593\"}],\"nowcast\":["
        "{\"time\":1798366800,\"path\":\"/v2/radar/nowcast_1f3a\"}]}}";
    static uint32_t plain[FL_RAIN_PX * FL_RAIN_PX];
    static unsigned char large[FL_PNG_CAP + 64u];
    const tiku_app_descriptor_t *app = &widget_flights_app;
    w_host_t hc;
    tiku_app_services_t svcs;
    fl_app_t *w;
    char text[48];
    tiku_rgb_t dry;
    int t, seen;

    /* The index and one image follow the first list of aircraft. */
    w = start_flights("place=10.004,20.004\n", &hc, &svcs, &t);
    CHECK(mhttp.reqs_seen == 1 && mhttp.rain_index_seen == 1);
    CHECK(!mhttp.rain_early);
    CHECK(mhttp.rain_seen == 2 && w->rain.zoom == 7 && w->png == NULL);
    CHECK(strcmp(mhttp.rain_url, "https://tilecache.rainviewer.com/v2/radar/"
                                 "38153e241ee2/256/7/10.00/20.00/2/1_0.png") == 0);
    CHECK(access("/tmp/flights-image.png", F_OK) != 0);
    fl_rain_text(w, text, sizeof text);
    CHECK(strcmp(text, "Rain, 8 min ago") == 0);
    save_previews(&hc, preview_dir, "flights_rain");
    tiku_theme_set(NULL);
    wh_redraw(&hc, 1u);

    /* Each square of the image is where its coordinates are on the map. An
     * image pixel is 0.649 miles wide here and a map pixel 0.347. */
    dry = pixel(&hc, AT_X(-107), AT_Y(-121));
    CHECK(pixel(&hc, AT_X(86), AT_Y(-58)) == rain_swatch(&hc, 4));
    CHECK(pixel(&hc, AT_X(154), AT_Y(5)) == rain_swatch(&hc, 3));
    CHECK(pixel(&hc, AT_X(-146), AT_Y(116)) == rain_swatch(&hc, 2));
    CHECK(pixel(&hc, AT_X(-179), AT_Y(79)) == rain_swatch(&hc, 1));
    CHECK(pixel(&hc, AT_X(86 - 18), AT_Y(-58)) == dry &&
          pixel(&hc, AT_X(86 + 18), AT_Y(-58)) == dry);
    CHECK(pixel(&hc, AT_X(86), AT_Y(-58 - 18)) == dry &&
          pixel(&hc, AT_X(86), AT_Y(-58 + 18)) == dry);
    /* Echoes below 15 dBZ and colours not of the service are not drawn. */
    CHECK(pixel(&hc, AT_X(-15), AT_Y(-109)) == dry &&
          pixel(&hc, AT_X(125), AT_Y(-118)) == dry);
    /* The next drawing has the colours of a new theme. */
    tiku_theme_set(tiku_theme_dark());
    wh_redraw(&hc, 1u);
    CHECK(pixel(&hc, AT_X(86), AT_Y(-58)) == rain_swatch(&hc, 4));
    CHECK(pixel(&hc, AT_X(-107), AT_Y(-121)) != dry);
    tiku_theme_set(NULL);
    wh_redraw(&hc, 1u);

    /* A smaller range uses the image; the squares move with the scale. The
     * larger range needs another zoom of the same frame. */
    tap_range(w, 4u);
    run_ticks(app, w, &t, 20);
    CHECK(mhttp.rain_seen == 2);
    CHECK(pixel(&hc, AT_X(172), AT_Y(-114)) == rain_swatch(&hc, 4));
    CHECK(pixel(&hc, AT_X(86), AT_Y(-58)) == dry);
    tap_range(w, 6u);
    CHECK(pixel(&hc, AT_X(43), AT_Y(-29)) == rain_swatch(&hc, 4));
    run_ticks(app, w, &t, 60);
    CHECK(mhttp.rain_seen == 3 && mhttp.rain_index_seen == 1);
    CHECK(w->rain.zoom == 6 && strstr(mhttp.rain_url, "/256/6/") != NULL);
    CHECK(pixel(&hc, AT_X(86), AT_Y(-58)) == rain_swatch(&hc, 4));
    tap_range(w, 5u);
    run_ticks(app, w, &t, 60);
    CHECK(mhttp.rain_seen == 4 && w->rain.zoom == 7);

    /* The index is read again after 285 units, and the image only if the
     * newest frame is another one. */
    CHECK(w->rain_sched.due - w->rain_sched.ok == 285u);
    run_to_rain(w, &t, 1600);
    run_ticks(app, w, &t, 60);
    CHECK(mhttp.rain_seen == 5 && mhttp.rain_index_seen == 2);
    mhttp.frames = later;
    run_to_rain(w, &t, 1600);
    run_ticks(app, w, &t, 60);
    CHECK(mhttp.rain_seen == 7 && mhttp.rain_index_seen == 3);
    CHECK(strstr(mhttp.rain_url, "/0bd0ced48593/256/7/") != NULL);
    fl_rain_text(w, text, sizeof text);
    CHECK(strcmp(text, "Rain, 0 min ago") == 0);

    /* Replies that are no image of this size leave the one that is drawn,
     * and the index is read again before the next attempt. */
    for (int i = 0; i < 5; i++) {
        memset(large, 0, sizeof large);
        memcpy(large, mock_rain_png, sizeof mock_rain_png);
        mhttp.rain_body = large;
        mhttp.rain_len = sizeof mock_rain_png;
        if (i == 0) memcpy(large, "<html>", 6u);
        if (i == 1) large[18] = 2u;
        if (i == 2) mhttp.rain_len = sizeof mock_rain_png / 2u;
        if (i == 3) mhttp.rain_len = sizeof large;
        if (i == 4) mhttp.rain_len = png_file(plain, 16, large, sizeof large);
        mhttp.frames = i % 2 == 0 ? mock_frames : later;
        w->frame_shown[0] = '\0';
        seen = mhttp.rain_index_seen;
        run_to_rain(w, &t, 1600);
        run_to_rain(w, &t, 60);
        run_ticks(app, w, &t, 1500);
        CHECK(mhttp.rain_index_seen > seen && w->rain_sched.failed);
        CHECK(w->png == NULL && w->rain.zoom == 7);
        CHECK(pixel(&hc, AT_X(86), AT_Y(-58)) == rain_swatch(&hc, 4));
        CHECK(access("/tmp/flights-image.png", F_OK) != 0);
    }
    mhttp.rain_body = NULL;

    /* A replaced request is made again after 25 units, and the aircraft go
     * on. */
    mhttp.frames = later;
    run_to_rain(w, &t, 1600);
    run_ticks(app, w, &t, 60);
    CHECK(!w->rain_sched.failed && w->frame_shown[0] != '\0');
    mhttp.rain_lose = 1;
    run_to_rain(w, &t, 1600);
    CHECK(mhttp.rain_lose == 0);
    seen = mhttp.rain_seen;
    run_ticks(app, w, &t, 120);
    CHECK(mhttp.rain_seen == seen);
    run_ticks(app, w, &t, 60);
    CHECK(mhttp.rain_seen > seen && !w->rain_sched.failed);
    CHECK(!w->core.sched.failed);

    /* Without a new frame the old one is drawn for an hour from its time. */
    mhttp.rain_off = 1;
    seen = mhttp.reqs_seen;
    for (int i = 0; i < 40 && fl_rain_drawn(w); i++) {
        CHECK((WNET_UNITS(w->now_us) - w->shown_made) < 3420u);
        run_ticks(app, w, &t, 500);
    }
    run_ticks(app, w, &t, 600);
    CHECK(!fl_rain_drawn(w) && pixel(&hc, AT_X(86), AT_Y(-58)) == dry);
    CHECK(WNET_UNITS(w->now_us) - w->shown_made < 3420u + 1100u);
    fl_rain_text(w, text, sizeof text);
    CHECK(strcmp(text, "Rain: no data") == 0);
    CHECK(mhttp.reqs_seen > seen + 10 && !w->core.sched.failed);
    mhttp.rain_off = 0;

    /* Another place has its own image, and the old one is not drawn. */
    write_store("/data/ts/flights", "place=-33,151\n");
    run_ticks(app, w, &t, 1);
    CHECK(w->rain.zoom == 0 && !fl_rain_drawn(w));
    run_ticks(app, w, &t, 100);
    CHECK(strstr(mhttp.rain_url, "/-33.00/151.00/2/1_0.png") != NULL);
    CHECK(fl_rain_drawn(w));

    /* An image without an echo is told apart from no image. */
    mhttp.rain_body = large;
    mhttp.rain_len = png_file(plain, FL_RAIN_PX, large, sizeof large);
    write_store("/data/ts/flights", "place=-34,150.5\n");
    run_ticks(app, w, &t, 100);
    CHECK(fl_rain_drawn(w) && pixel(&hc, AT_X(86), AT_Y(-58)) == dry);
    fl_rain_text(w, text, sizeof text);
    CHECK(strncmp(text, "No rain, ", 9u) == 0);
    mhttp.rain_body = NULL;

    /* There is no radar image at the poles. */
    write_store("/data/ts/flights", "place=85,20\n");
    seen = mhttp.rain_seen;
    run_ticks(app, w, &t, 400);
    CHECK(mhttp.rain_seen == seen && !fl_rain_drawn(w));
    app->stop(w);
    free(hc.px);

    /* The window may close while the image arrives. */
    w = start_flights("place=10,20\n", &hc, &svcs, &t);
    tap_range(w, 6u);
    for (int i = 0; i < 100 && w->png == NULL; i++) run_ticks(app, w, &t, 1);
    CHECK(w->png != NULL);
    app->stop(w);
    CHECK(!mhttp.active);
    free(hc.px);
}

/** @brief Named places, the other sources and settings that name none. */
static void test_flights_sources(const char *preview_dir)
{
    const tiku_app_descriptor_t *app = &widget_flights_app;
    w_host_t hc;
    tiku_app_services_t svcs;
    fl_app_t *w;
    char store[512];
    int t;

    /* The place is searched once and kept with its coordinates. */
    w = start_flights("place=Harbour Town; adsb.fi\nrange=100\n", &hc, &svcs,
                      &t);
    CHECK(strcmp(mhttp.last_url, "https://opendata.adsb.fi/api/v3/lat/12.35/"
                                 "lon/-45.68/dist/169") == 0);
    CHECK(w->range == 6u && strcmp(w->name, "Harbour Town, ZZ") == 0);
    CHECK(strcmp(fl_place_credit(w), "Place: Open-Meteo") == 0);
    read_store("/data/ts/flights", store, sizeof store);
    CHECK(strcmp(store, "place=Harbour Town; adsb.fi\nrange=100\n"
                        "geo_for=Harbour Town\nname=Harbour Town, ZZ\n"
                        "lat=12.3456\nlon=-45.6789\n") == 0);
    CHECK(mhttp.reqs_seen == 2);
    run_ticks(app, w, &t, 160);
    CHECK(mhttp.reqs_seen == 3);

    /* Settings replaces the source and leaves the other lines. */
    write_store("/data/ts/flights",
                "place=Harbour Town\nrange=100\ngeo_for=Harbour Town\n"
                "name=Harbour Town, ZZ\nlat=12.3456\nlon=-45.6789\n");
    run_ticks(app, w, &t, 40);
    CHECK(mhttp.reqs_seen == 4);
    CHECK(strcmp(mhttp.last_url,
                 "https://api.adsb.lol/v2/point/12.35/-45.68/189") == 0);

    /* A source that is none of the three is not requested. */
    write_store("/data/ts/flights", "place=Harbour Town; elsewhere\n");
    run_ticks(app, w, &t, 1200);
    CHECK(mhttp.reqs_seen == 4 && w->source == FL_SRC_BAD && !w->have_air);

    /* Coordinates saved for another place are not used for this one. */
    write_store("/data/ts/flights", "place=Harbour Town\ngeo_for=Elsewhere\n"
                                    "name=Elsewhere\nlat=1\nlon=2\n");
    run_ticks(app, w, &t, 40);
    CHECK(mhttp.reqs_seen == 6);
    CHECK(strstr(mhttp.last_url, "/v2/point/12.35/-45.68/") != NULL);
    app->stop(w);
    free(hc.px);

    /* A receiver is read as it is addressed, every 10 units. Its list does
     * not depend on the range, so a tap on a range requests nothing. */
    w = start_flights("place=10,20; http://receiver.example/data/aircraft.json\n"
                      "range=10\n", &hc, &svcs, &t);
    CHECK(strcmp(mhttp.last_url,
                 "http://receiver.example/data/aircraft.json") == 0);
    CHECK(mhttp.reqs_seen >= 2 && w->table[w->live].count == 1u);
    {
        int seen = mhttp.reqs_seen;
        while (mhttp.reqs_seen == seen && t < 1000) run_ticks(app, w, &t, 1);
        run_ticks(app, w, &t, 5);
        seen = mhttp.reqs_seen;
        CHECK(ticks_to_due(w, t) > 25);
        tap_range(w, 6u);
        run_ticks(app, w, &t, 20);
        CHECK(w->range == 6u && mhttp.reqs_seen == seen);
        run_ticks(app, w, &t, 510);
        CHECK(mhttp.reqs_seen >= seen + 9 && mhttp.reqs_seen <= seen + 11);
    }
    app->stop(w);
    free(hc.px);

    /* No aircraft in the list, and a window closed during a request. */
    memset(&mhttp, 0, sizeof mhttp);
    write_store("/data/ts/flights", "place=10,20\n");
    init_host(&hc, &svcs);
    {
        void *state = NULL;
        CHECK(app->start(&state, &svcs) == 0);
        w = state;
    }
    mhttp.aircraft = "{\"ac\":[],\"total\":0}";
    t = 0;
    run_ticks(app, w, &t, 100);
    CHECK(w->have_air && w->table[w->live].count == 0u);
    save_previews(&hc, preview_dir, "flights_empty");
    click_sync(app, w, &hc);
    mhttp.aircraft = NULL;
    app->tick(w, (int64_t)++t * 200000LL);
    app->tick(w, (int64_t)++t * 200000LL);
    app->stop(w);
    CHECK(!mhttp.active);
    free(hc.px);
}

/** @brief A postcode opens close by and is searched once. */
static void test_flights_locality(const char *preview_dir)
{
    const tiku_app_descriptor_t *app = &widget_flights_app;
    w_host_t hc, blank;
    tiku_app_services_t svcs;
    fl_app_t *w;
    char store[512];
    int t;

    /* The setting starts another place, and its search is the first request.
     * It opens at 5 miles, and only the map has the exact coordinates. */
    w = start_flights("place=10,20\nrange=100\n", &hc, &svcs, &t);
    CHECK(w->range == 6u && w->kind == FL_PLACE_POINT);
    mhttp.search = mock_code_in;
    write_store("/data/ts/flights", "place=110037, India\nrange=100\n");
    run_ticks(app, w, &t, 60);
    CHECK(mhttp.searches == 1 && mhttp.reqs_seen == 3);
    CHECK(strcmp(mhttp.search_url,
                 "https://nominatim.openstreetmap.org/search?format=jsonv2&limit=1"
                 "&accept-language=en&postalcode=110037&country=India") == 0);
    CHECK(strcmp(mhttp.last_url,
                 "https://api.adsb.lol/v2/point/28.54/77.12/35") == 0);
    CHECK(strstr(mhttp.rain_url, "/256/7/28.54/77.12/2/1_0.png") != NULL);
    CHECK(near_to(w->lat, 28.5445f, 0.0001f) && w->range == 2u);
    CHECK(strcmp(w->name, "110037, Najafgarh") == 0);
    read_store("/data/ts/flights", store, sizeof store);
    CHECK(strcmp(store, "place=110037, India\nrange=5\ngeo_for=110037, India\n"
                        "name=110037, Najafgarh\nlat=28.5445\nlon=77.1239\n") == 0);
    CHECK(strcmp(fl_caption(w), "110037, Najafgarh") == 0);
    CHECK(strcmp(fl_place_credit(w), "Place: \xc2\xa9 OpenStreetMap") == 0);
    save_previews(&hc, preview_dir, "flights_code");
    tiku_theme_set(NULL);

    /* Closer and farther by one step for each tap, as far as they go. A
     * button at its end does nothing, and one let go outside does nothing. */
    wh_redraw(&hc, 1u);
    tap_zoom(w, 1);
    CHECK(w->range == 1u);
    tap_zoom(w, 1);
    CHECK(w->range == 0u);
    tap_zoom(w, 1);
    CHECK(w->range == 0u && w->pressed == -1);
    run_ticks(app, w, &t, 60);
    CHECK(mhttp.reqs_seen == 3);
    for (int i = 1; i < FL_RANGES + 2; i++) {
        tap_zoom(w, 0);
        CHECK(w->range == (i < FL_RANGES ? i : FL_RANGES - 1));
    }
    {
        tiku_event_t ev = { .type = TIKU_EVENT_POINTER_DOWN, .button = 1u,
                            .x = ZOOM_IN_X, .y = ZOOM_Y };
        app->event(w, &ev);
        CHECK(w->pressed == 0);
        ev.type = TIKU_EVENT_POINTER_UP;
        ev.x = ZOOM_OUT_X;
        app->event(w, &ev);
        CHECK(w->range == FL_RANGES - 1 && w->pressed == -1);
    }
    app->stop(w);

    /* The saved coordinates and range are used after a restart, and another
     * source or search leaves them as they are. */
    w = start_flights("place=110037, India\nrange=2\ngeo_for=110037, India\n"
                      "name=110037, Najafgarh\nlat=28.5445\nlon=77.1239\n",
                      &blank, &svcs, &t);
    CHECK(mhttp.reqs_seen == 1 && w->range == 1u && w->have_geo);
    mhttp.search = mock_code_in;
    write_store("/data/ts/flights",
                "place=110037, India; adsb.fi; https://h.example/search\n"
                "range=2\ngeo_for=110037, India\nname=110037, Najafgarh\n"
                "lat=28.5445\nlon=77.1239\n");
    run_ticks(app, w, &t, 20);
    CHECK(mhttp.searches == 0 && w->source == FL_SRC_FI && w->range == 1u);
    CHECK(strcmp(mhttp.last_url, "https://opendata.adsb.fi/api/v3/lat/28.54/"
                                 "lon/77.12/dist/10") == 0);

    /* The search named in the setting is used for the next postcode. */
    mhttp.search = mock_code_gb;
    write_store("/data/ts/flights",
                "place=TW6 1EW, UK; adsb.fi; https://h.example/search\n");
    run_ticks(app, w, &t, 40);
    CHECK(mhttp.searches == 1);
    CHECK(strcmp(mhttp.search_url,
                 "https://h.example/search?format=jsonv2&limit=1"
                 "&accept-language=en&postalcode=TW6%201EW&country=UK") == 0);
    CHECK(strcmp(w->name, "TW6 1EW, London Borough of Hillingdon") == 0);

    /* A postcode that does not exist is not searched again by itself, and
     * nothing else is requested. Sync searches once more. */
    mhttp.search = "[]";
    write_store("/data/ts/flights", "place=999999, India\n");
    run_ticks(app, w, &t, 12000);
    CHECK(mhttp.searches == 2 && w->not_found && !w->have_geo);
    CHECK(strcmp(fl_caption(w), "Postcode or country not found") == 0);
    {
        int seen = mhttp.reqs_seen, rain = mhttp.rain_index_seen;
        run_ticks(app, w, &t, 2000);
        CHECK(mhttp.reqs_seen == seen && mhttp.rain_index_seen == rain);
    }
    click_sync(app, w, &blank);
    run_ticks(app, w, &t, 12000);
    CHECK(mhttp.searches == 3 && w->not_found);
    write_store("/data/ts/flights", "place=999998, India\n");
    run_ticks(app, w, &t, 1);
    CHECK(strcmp(fl_caption(w), "999998, India") == 0);
    run_ticks(app, w, &t, 200);
    CHECK(mhttp.searches == 4 && w->not_found);
    mhttp.search = mock_code_in;
    click_sync(app, w, &blank);
    run_ticks(app, w, &t, 40);
    CHECK(mhttp.searches == 5 && w->have_geo && !w->not_found);

    /* Nor is it after a refusal, but after an error of the server or a reply
     * that is not the service's. */
    for (int i = 0; i < 4; i++) {
        static const int status[] = { 403, 429, 503, 0 };
        int before = mhttp.searches;

        mhttp.status = status[i];
        mhttp.search = i == 3 ? "<html>" : "[]";
        write_store("/data/ts/flights", i % 2 == 0 ? "place=1001, Latvia\n"
                                                   : "place=1002, Latvia\n");
        run_ticks(app, w, &t, 4000);
        CHECK(!w->have_geo && !w->not_found);
        CHECK(w->answered == (i < 2));
        CHECK(strcmp(fl_caption(w), i < 2 ? "Postcode search refused"
                                    : i % 2 == 0 ? "1001, Latvia"
                                                 : "1002, Latvia") == 0);
        CHECK(i < 2 ? mhttp.searches == before + 1
                    : mhttp.searches > before + 1 && mhttp.searches < before + 6);
    }
    mhttp.status = 0;

    /* Without its country a postcode is not searched. The caption asks for
     * the country, and adding it starts the search. */
    mhttp.search = mock_code_in;
    {
        int seen = mhttp.reqs_seen;
        write_store("/data/ts/flights", "place=110037\n");
        run_ticks(app, w, &t, 2000);
        click_sync(app, w, &blank);
        run_ticks(app, w, &t, 200);
        CHECK(mhttp.reqs_seen == seen && w->kind == FL_PLACE_BARE);
        CHECK(strcmp(w->core.status, "Saved") == 0);
        CHECK(strcmp(fl_caption(w), "Add the country after the postcode") == 0);
        CHECK(fl_place_credit(w)[0] == '\0');
        fl_rain_text(w, store, sizeof store);
        CHECK(strcmp(store, "Rain") == 0);
        save_previews(&blank, preview_dir, "flights_bare");
        tiku_theme_set(NULL);
        write_store("/data/ts/flights", "place=110037, India\n");
        run_ticks(app, w, &t, 40);
        CHECK(mhttp.reqs_seen == seen + 2 && w->have_geo);
        CHECK(strcmp(fl_caption(w), "110037, Najafgarh") == 0);
        write_store("/data/ts/flights", "place=110037, India;; h/search\n");
        run_ticks(app, w, &t, 200);
        CHECK(mhttp.reqs_seen == seen + 2);
        CHECK(strcmp(fl_caption(w), "Unknown source, search or map") == 0);

        /* Coordinates saved for the postcode alone are used. */
        write_store("/data/ts/flights", "place=10115\ngeo_for=10115\n"
                                        "name=Berlin, DE\nlat=52.5\nlon=13.4\n");
        run_ticks(app, w, &t, 40);
        CHECK(strcmp(fl_caption(w), "Berlin, DE") == 0);
        CHECK(strstr(mhttp.last_url, "/v2/point/52.50/13.40/") != NULL);
    }
    app->stop(w);
    free(hc.px);
    free(blank.px);
}

/** @brief Ranges of the widget, in nautical miles. */
static const int map_nm[FL_RANGES] = { 1, 2, 5, 10, 25, 50, 100 };

/** @brief Write the path of a file with a saved view. */
static const char *map_file(int nm, char part)
{
    static char path[64];

    snprintf(path, sizeof path, "/data/ts/flights-map%d%c", nm, part);
    return wsdk_test_map_path(path);
}

/** @brief Return the size of a file with a saved view, or zero. */
static long map_size(int nm, char part)
{
    struct stat st;

    return stat(map_file(nm, part), &st) == 0 ? (long)st.st_size : 0;
}

/** @brief Remove all saved views. */
static void map_clear(void)
{
    for (int i = 0; i < FL_RANGES; i++) {
        (void)remove(map_file(map_nm[i], 'a'));
        (void)remove(map_file(map_nm[i], 'b'));
        (void)remove(map_file(map_nm[i], 'c'));
    }
}

/**
 * @brief Compare a view with the mock world, whose projection is computed
 *        here without the approximations of flights_map.h. Return the pixels
 *        compared, those at least a tenth of a square from its sides.
 */
static int map_matches(const uint8_t *map, double lat, double lon, double nm,
                       int zoom, unsigned turn)
{
    int seen = 0, wrong = 0;

    for (int y = 0; y < MAP_H; y++) {
        double at = lat + (MAP_H / 2 - y) * nm / MAP_R / 60.0;
        double wide = cos(0.5 * (at + lat) / 57.2957795130823);
        for (int x = 0; x < MAP_W; x++) {
            double east = lon + (x - MAP_W / 2) * nm / MAP_R / 60.0 / wide, edge;
            unsigned want = cell_at(east, at, zoom, &edge);

            if (edge < 0.1) continue;
            seen++;
            wrong += (map[y * MAP_W + x] & 15u) != (8u | ((want + turn) & 7u));
        }
    }
    CHECK(wrong == 0);
    return seen;
}

/** @brief Places on both sides of the equator and of both meridians. */
static const struct { float lat, lon; } map_places[] = {
    { 1.35f, 103.8f }, { 28.5f, 77.1f }, { 51.47f, -0.45f },
    { -33.9f, 151.2f }, { 69.6f, 18.9f }, { 0.01f, -179.99f },
    { -45.0f, 179.995f }, { 79.5f, -70.0f }, { 0.0f, 0.0f }
};

/** @brief The choice of tiles, where each pixel lies, and the packing. */
static void test_flights_map_data(void)
{
    static uint8_t map[FL_MAP_W * FL_MAP_H], back[FL_MAP_W * FL_MAP_H];
    static uint8_t packed[FL_MAP_W * FL_MAP_H];
    static uint32_t px[256 * 256];
    uint32_t seed = 1u;
    size_t len;
    fl_view_t v;

    for (size_t p = 0u; p < sizeof map_places / sizeof map_places[0]; p++) {
        double lat = map_places[p].lat, lon = map_places[p].lon;
        for (int k = 0; k < FL_RANGES; k++) {
            double size, per, away = -1.0;
            uint32_t done = 0u;
            fl_tiles_t t;
            int n, count = 0;

            fl_view_init(&v, (float)lat, (float)lon,
                         (float)map_nm[k] / MAP_R);
            t = fl_view_tiles(&v);
            size = 256.0 * (double)(1 << v.zoom);
            per = (double)map_nm[k] / MAP_R / 60.0 / cos(lat / 57.2957795130823) *
                  size / 360.0;
            CHECK(per > 0.68 && per < 1.39);
            CHECK(t.columns * t.rows <= 12);
            memset(map, 0, sizeof map);

            /* The tiles come from the middle outwards, each of them once. */
            while ((n = fl_view_next(&v, done)) >= 0 && count < 13) {
                char url[96], want[96];
                double cx = (t.left + n % t.columns) * 256 + 128 - v.x;
                double cy = (t.top + n / t.columns) * 256 + 128 - v.y;
                double d = cx * cx + cy * cy;
                int zoom;
                long x, y;

                CHECK((done >> n & 1u) == 0u && d >= away - 1.0);
                away = d;
                CHECK(fl_tile_url(&v, n, "https://t/x", url, sizeof url));
                CHECK(sscanf(url, "https://t/x/%d/%ld/%ld.png", &zoom, &x,
                             &y) == 3);
                snprintf(want, sizeof want, "https://t/x/%d/%ld/%ld.png",
                         zoom, x, y);
                CHECK(strcmp(url, want) == 0 && zoom == v.zoom);
                CHECK(x >= 0 && x < 1L << zoom && y >= 0 && y < 1L << zoom);
                /* At 0,0 four tiles are as near. */
                if (count == 0 && lat != 0.0) {
                    double m = asinh(tan(lat / 57.2957795130823));
                    CHECK(x == (long)floor((lon + 180.0) / 360.0 *
                                           (double)(1 << zoom)));
                    CHECK(y == (long)floor((0.5 - m / 6.28318530717959) *
                                           (double)(1 << zoom)));
                }
                mock_tile(MOCK_TILE_CELLS, zoom, x, y, px);
                fl_view_take(&v, n, px, map);
                done |= 1u << n;
                count++;
            }
            CHECK(count >= 1 && count <= 12);

            /* No pixel is left out, and all show the right place. */
            for (size_t i = 0u; i < sizeof map; i++) {
                if (!(map[i] & FL_MAP_KNOWN)) {
                    CHECK(!"a pixel without a tile");
                    break;
                }
            }
            CHECK(map_matches(map, lat, lon, map_nm[k], v.zoom, 0u) >
                  FL_MAP_W * FL_MAP_H / 3);

            len = fl_map_pack(map, packed, sizeof packed);
            CHECK(len > 4u && len < 20000u);
            memset(back, 0xff, sizeof back);
            fl_map_unpack(packed, len, back);
            CHECK(memcmp(map, back, sizeof map) == 0);
        }
    }

    /* The height on the map has the error of a float, and the tiles cover
     * every row, of which the one farther from the equator is the widest. */
    for (int k = -7999; k <= 7999; k += 7) {
        float lat = (float)k * 0.01f;
        double want = asinh(tan((double)lat / 57.2957795130823));
        CHECK(fabs((double)fl_mercator(lat) - want) <
              (fabs(want) < 0.2 ? 2e-7 : 1.5e-6));
    }
    for (int k = 0; k < 4000; k++) {
        fl_tiles_t t;
        int missed = 0;

        fl_view_init(&v, (float)(k % 159) - 79.0f, (float)k * 0.0913f - 180.0f,
                     (float)map_nm[4 + k % 3] / MAP_R);
        t = fl_view_tiles(&v);
        for (int row = 0; row < MAP_H; row += (MAP_H - 1) / 6) {
            float x, y, step;
            fl_view_row(&v, row, &x, &y, &step);
            missed += floor(x / 256.0f) < t.left;
            missed += floor((x + (float)(MAP_W - 1) * step) / 256.0f) >=
                      t.left + t.columns;
            missed += floor(y / 256.0f) < t.top;
            missed += floor(y / 256.0f) >= t.top + t.rows;
        }
        CHECK(missed == 0);
    }

    /* The rain of a pixel stays when its tile arrives and is not packed. */
    fl_view_init(&v, 1.35f, 103.8f, 5.0f / MAP_R);
    memset(map, 3 << FL_MAP_RAIN, sizeof map);
    fl_view_take(&v, fl_view_next(&v, 0u), px, map);
    CHECK(map[MAP_H / 2 * MAP_W + MAP_W / 2] >> FL_MAP_RAIN == 3);
    CHECK(map[MAP_H / 2 * MAP_W + MAP_W / 2] & FL_MAP_KNOWN);

    /* There is no map near the poles, and an address has to fit. */
    fl_view_init(&v, 80.5f, 10.0f, 0.1f);
    CHECK(v.zoom == 0);
    fl_view_init(&v, -80.5f, 10.0f, 0.1f);
    CHECK(v.zoom == 0);
    fl_view_init(&v, 10.0f, 10.0f, 0.1f);
    CHECK(!fl_tile_url(&v, 0, "https://tile.example", (char *)packed, 24u));

    /* The eight colours are their own nearest. */
    for (unsigned i = 0u; i < 8u; i++) {
        CHECK(fl_map_rgb(i) == cell_rgb[i]);
        CHECK(fl_map_nearest((int)(cell_rgb[i] >> 16),
                             (int)(cell_rgb[i] >> 8 & 255u),
                             (int)(cell_rgb[i] & 255u)) == i);
    }
    for (int c = 0; c < 4096; c++) {
        int part[3] = { (c >> 8) * 17, (c >> 4 & 15) * 17, (c & 15) * 17 };
        int got = fl_map_nearest(part[0], part[1], part[2]);
        int least = 1 << 30, is = 0;

        for (int i = 0; i < 8; i++) {
            int sum = 0;
            for (int j = 0; j < 3; j++) {
                int d = part[j] - (int)(cell_rgb[i] >> (16 - 8 * j) & 255u);
                sum += d * d;
            }
            if (sum < least) least = sum;
            if (i == got) is = sum;
        }
        CHECK(is == least);
    }

    /* Colours without order survive the packing, which grows by less than a
     * tenth. A buffer that is one byte short is refused. */
    for (size_t i = 0u; i < sizeof map; i++) {
        seed = seed * 1664525u + 1013904223u;
        map[i] = (uint8_t)(FL_MAP_KNOWN | seed >> 29);
    }
    len = fl_map_pack(map, packed, sizeof packed);
    CHECK(len > sizeof map * 3u / 8u && len < sizeof map * 33u / 80u);
    fl_map_unpack(packed, len, back);
    CHECK(memcmp(map, back, sizeof map) == 0);
    CHECK(fl_map_pack(map, packed, len) == len);
    CHECK(fl_map_pack(map, packed, len - 1u) == 0u);
    for (size_t cap = 0u; cap < 4u; cap++) {
        uint8_t *few = malloc(cap * 100u + 1u);
        CHECK(few != NULL && fl_map_pack(map, few, cap * 100u + 1u) == 0u);
        free(few);
    }

    /* Damaged and short data give some view and read nothing beyond. */
    for (size_t cut = 0u; cut < 6u; cut++) {
        uint8_t *few = malloc(cut + 1u);
        CHECK(few != NULL);
        if (!few) break;
        memset(few, 0x5a, cut + 1u);
        fl_map_unpack(few, cut, back);
        CHECK((back[sizeof back - 1u] & ~FL_MAP_COLOUR) == FL_MAP_KNOWN);
        free(few);
    }
}

/** @brief Run until no tile is missing, at most @p most ticks. */
static void run_to_map(fl_app_t *w, int *t, int most)
{
    while (!w->map_ready && most-- > 0) {
        run_ticks(&widget_flights_app, w, t, 1);
    }
    CHECK(w->map_ready);
}

/** @brief Count the pixels of a part of the window that have a colour. */
static int count_colour(const w_host_t *hc, tiku_rect_t r, tiku_rgb_t c)
{
    int n = 0;

    for (int y = r.y; y < r.y + r.h; y++) {
        for (int x = r.x; x < r.x + r.w; x++) n += pixel(hc, x, y) == c;
    }
    return n;
}

/** @brief Return whether a line of the panel shows a text, and only it. */
static int panel_line(const w_host_t *hc, int line, const char *text,
                      tiku_rgb_t ink)
{
    static tiku_rgb_t px[COL_LINE * COL_W];
    const tiku_font_t *sf = wsdk_small_font();
    tiku_surface_t s = hc->surf;
    char fitted[72];

    s.px = px;
    s.w = s.stride = COL_W;
    s.h = COL_LINE;
    s.clip = (tiku_rect_t){ 0, 0, COL_W, COL_LINE };
    tiku_fill(&s, (tiku_rect_t){ 0, 0, COL_W, COL_LINE },
              pixel(hc, COL_X + COL_W - 1, MAP_Y + line * COL_LINE));
    wsdk_fit_text(sf, text, COL_W, fitted, sizeof fitted);
    wsdk_text(&s, sf, 0, (COL_LINE - sf->height) / 2, fitted, ink);
    for (int y = 0; y < COL_LINE; y++) {
        for (int x = 0; x < COL_W; x++) {
            if ((px[y * COL_W + x] & 0xffffffu) !=
                pixel(hc, COL_X + x, MAP_Y + line * COL_LINE + y)) {
                return 0;
            }
        }
    }
    return 1;
}

/** @brief Requests for the routes, and the panel's lines for them. */
static void test_flights_routes(const char *preview_dir)
{
    static const char list[] =
        "{\"ac\":["
        "{\"hex\":\"ee0001\",\"flight\":\"SIA322  \",\"t\":\"B77W\","
        "\"r\":\"9V-SWA\",\"alt_baro\":9500,\"gs\":0,\"track\":320,"
        "\"baro_rate\":1800,\"squawk\":\"2041\",\"lat\":1.45,\"lon\":103.80},"
        "{\"hex\":\"ee0002\",\"flight\":\"SIA11   \",\"t\":\"B77W\","
        "\"gs\":0,\"track\":200,\"lat\":1.65,\"lon\":104.20},"
        "{\"hex\":\"ee0003\",\"flight\":\"ZZZ99   \",\"t\":\"A320\","
        "\"lat\":0.90,\"lon\":103.40},"
        "{\"hex\":\"ee0004\",\"flight\":\"N123AB  \",\"t\":\"C172\","
        "\"lat\":0.90,\"lon\":104.30},"
        "{\"hex\":\"ee0005\",\"flight\":\"SIA106  \",\"t\":\"B38M\","
        "\"gs\":0,\"track\":125,\"lat\":1.75,\"lon\":103.40}]}";
    const tiku_app_descriptor_t *app = &widget_flights_app;
    const fl_route_t *route;
    tiku_rgb_t quiet = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    w_host_t hc;
    tiku_app_services_t svcs;
    fl_app_t *w;
    int t, seen = 0;

    /* The nearest aircraft's route follows the list, before the map. */
    map_clear();
    mhttp.tiles = MOCK_TILE_CELLS;
    mhttp.routes = 1;
    w = open_flights("place=1.3521,103.8198\n", &hc, &svcs, &t);
    mhttp.aircraft = list;
    while (!mhttp.route_tries && t < 2000) run_ticks(app, w, &t, 1);
    CHECK(mhttp.route_tries == 1 && w->ask == FL_ASK_ROUTE);
    CHECK(mhttp.reqs_seen == 1 && mhttp.route_after == 0);
    CHECK(strcmp(mhttp.route_url, "https://vrs-standing-data.adsb.lol/routes/"
                                  "SI/SIA322.json") == 0);
    wh_redraw(&hc, 1u);
    CHECK(panel_line(&hc, 1, "Singapore Airlines", TIKU_C_TEXT));
    CHECK(panel_line(&hc, 2, "Route: loading", quiet));
    for (int i = 0; i < 40 && !w->routes[0].flight[0]; i++) {
        seen = hc.redraws;
        run_ticks(app, w, &t, 1);
    }
    CHECK(w->routes[0].flight[0] && hc.redraws == seen + 1);
    CHECK(panel_line(&hc, 1, "Singapore Airlines", TIKU_C_TEXT));
    CHECK(panel_line(&hc, 2, "From Singapore", TIKU_C_TEXT));
    CHECK(panel_line(&hc, 3, "To London", TIKU_C_TEXT));
    CHECK(panel_line(&hc, 4, "B77W  9V-SWA", quiet));
    CHECK(panel_line(&hc, 6, "9,500 ft, climbing", TIKU_C_TEXT));
    CHECK(panel_line(&hc, 7, "0 kt", TIKU_C_TEXT));
    CHECK(panel_line(&hc, 8, "Squawk 2041", quiet));
    run_to_map(w, &t, 600);
    run_ticks(app, w, &t, 200);
    CHECK(mhttp.rain_seen == 2);
    save_previews(&hc, preview_dir, "flights_route");

    /* It is asked for once, not again with each list of aircraft. */
    run_ticks(app, w, &t, 2500);
    CHECK(mhttp.route_tries == 1 && mhttp.reqs_seen >= 3);

    /* A tapped aircraft's route is requested at once. */
    tap_map(w, 22.8f, 17.9f);
    CHECK(strcmp(w->chosen, "ee0002") == 0);
    run_ticks(app, w, &t, 12);
    CHECK(mhttp.route_tries == 2 && strstr(mhttp.route_url, "/SI/SIA11.json"));
    CHECK(panel_line(&hc, 2, "From Tokyo", TIKU_C_TEXT));
    CHECK(panel_line(&hc, 3, "To Singapore", TIKU_C_TEXT));

    /* So is the next one's, which flies there and back: its track tells
     * which way it goes. */
    tap_map(w, -25.2f, 23.9f);
    CHECK(strcmp(w->chosen, "ee0005") == 0);
    run_ticks(app, w, &t, 12);
    CHECK(mhttp.route_tries == 3 && strstr(mhttp.route_url, "SIA106"));
    CHECK(panel_line(&hc, 2, "From Kuala Lumpur", TIKU_C_TEXT));
    CHECK(panel_line(&hc, 3, "To Singapore", TIKU_C_TEXT));

    /* While the sources are listed, a tap closes the list and no more. */
    send_click(app, w, MAP_RIGHT - 11, MAP_BOTTOM - 11);
    CHECK(w->credit == FL_CREDIT_ALL);
    tap_map(w, 22.8f, 17.9f);
    CHECK(w->credit == FL_CREDIT_NONE && strcmp(w->chosen, "ee0005") == 0);

    /* The service does not know a flight, nor the widget its airline. */
    tap_map(w, -25.2f, -27.1f);
    CHECK(strcmp(w->chosen, "ee0003") == 0);
    run_ticks(app, w, &t, 12);
    CHECK(mhttp.route_tries == 4 && !w->route_sched.failed);
    CHECK(panel_line(&hc, 1, "Route unknown", quiet));
    CHECK(panel_line(&hc, 2, "A320", quiet));
    run_ticks(app, w, &t, 600);
    CHECK(mhttp.route_tries == 4);

    /* An aircraft without an airline's callsign has no route. */
    tap_map(w, 28.8f, -27.1f);
    CHECK(strcmp(w->chosen, "ee0004") == 0);
    run_ticks(app, w, &t, 300);
    CHECK(mhttp.route_tries == 4 && panel_line(&hc, 1, "C172", quiet));

    /* A route is requested again after an hour's 3600 units. */
    tap_map(w, -1.2f, 5.9f);
    CHECK(strcmp(w->chosen, "ee0001") == 0);
    route = fl_route_find(w->routes, "SIA322");
    CHECK(route != NULL);
    seen = (int)(((int64_t)(route->read + 3600u) << 20) / 200000LL) - t;
    run_ticks(app, w, &t, seen - 10);
    CHECK(mhttp.route_tries == 4);
    run_ticks(app, w, &t, 60);
    CHECK(mhttp.route_tries == 5 && strstr(mhttp.route_url, "SIA322"));
    app->stop(w);
    free(hc.px);

    /* A refusal and a reply that is not a route are errors, asked for again
     * after 60 units and then 120. A tap does not hasten that; Sync does. */
    for (int turn = 0; turn < 2; turn++) {
        w = open_flights("place=1.3521,103.8198\n", &hc, &svcs, &t);
        mhttp.aircraft = list;
        if (turn == 0) mhttp.route_status = 503;
        else mhttp.route_body = "<html>busy</html>";
        while (!mhttp.route_tries && t < 2000) run_ticks(app, w, &t, 1);
        run_ticks(app, w, &t, 10);
        CHECK(mhttp.route_tries == 1 && w->route_sched.failed);
        CHECK(panel_line(&hc, 2, "Route: no data", quiet));
        tap_map(w, 22.8f, 17.9f);
        run_ticks(app, w, &t, 280);
        CHECK(mhttp.route_tries == 1);
        run_ticks(app, w, &t, 60);
        CHECK(mhttp.route_tries == 2);
        run_ticks(app, w, &t, 500);
        CHECK(mhttp.route_tries == 2);
        mhttp.route_status = 0;
        mhttp.route_body = NULL;
        click_sync(app, w, &hc);
        run_ticks(app, w, &t, 40);
        CHECK(mhttp.route_tries == 3 && !w->route_sched.failed);
        CHECK(panel_line(&hc, 2, "From Tokyo", TIKU_C_TEXT));
        app->stop(w);
        free(hc.px);
    }

    /* A replaced request is no error and is made again. */
    w = open_flights("place=1.3521,103.8198\n", &hc, &svcs, &t);
    mhttp.aircraft = list;
    mhttp.route_lose = 1;
    while (!mhttp.route_tries && t < 2000) run_ticks(app, w, &t, 1);
    run_ticks(app, w, &t, 10);
    CHECK(mhttp.route_tries == 1 && !w->route_sched.failed);
    CHECK(!fl_route_find(w->routes, "SIA322"));
    run_ticks(app, w, &t, 200);
    CHECK(mhttp.route_tries == 2 && fl_route_find(w->routes, "SIA322"));
    app->stop(w);
    free(hc.px);
    mhttp.tiles = 0;
    mhttp.routes = 0;
    map_clear();
}

/* Layout of the expanded window: its button, the list and a row of it. */
enum {
    WIDE_W = 990, WIDE_H = 500, GROW_X = 596, SHRINK_X = 914, GROW_Y = 26,
    LIST_X = 469, LIST_Y = 75, LIST_W = 503, LIST_H = 409, ROW_H = 41
};

/** @brief Return whether a line of a row of the list, as scrolled, shows a
 *         text at its left or right end. */
static int row_shows(const w_host_t *hc, const fl_app_t *w, int row, int line,
                     int right, const char *text, tiku_rgb_t ink)
{
    static tiku_rgb_t px[ROW_H * LIST_W];
    const tiku_font_t *sf = wsdk_small_font();
    int wide = tiku_text_width(sf, text), all = 1;
    int top = LIST_Y + row * ROW_H - w->scroll;
    int x = right ? LIST_X + LIST_W - 8 - 6 - wide : LIST_X + 18;
    int y = top + (line == 0 ? 11 : 29) - sf->height / 2;
    tiku_surface_t s = hc->surf;

    if (line == 0 && !right) {
        x += tiku_text_width(tiku_font_bold(),
                             w->table[w->live].row[w->order[row]].flight) + 10;
    }
    s.px = px;
    s.w = s.stride = LIST_W;
    s.h = ROW_H;
    s.clip = (tiku_rect_t){ 0, 0, LIST_W, ROW_H };
    tiku_fill(&s, s.clip, pixel(hc, LIST_X + 1, top + 1));
    wsdk_text(&s, sf, 0, 0, text, ink);
    for (int j = 0; j < sf->height; j++) {
        for (int i = 0; i < wide; i++) {
            all &= (px[j * LIST_W + i] & 0xffffffu) == pixel(hc, x + i, y + j);
        }
    }
    return all;
}

/** @brief Deliver one pointer event. */
static void send_pointer(void *state, tiku_event_type_t type, int x, int y)
{
    tiku_event_t ev = { .type = type, .x = x, .y = y,
                        .button = type == TIKU_EVENT_POINTER_MOVE ? 0u : 1u };

    (void)widget_flights_app.event(state, &ev);
}

/** @brief Return the callsign in a row of the list. */
static const char *row_flight(const fl_app_t *w, int row)
{
    return w->table[w->live].row[w->order[row]].flight;
}

/** @brief Report two fingers on the map, at these distances now and when the
 *         second landed, or with @p on zero the lift of one. */
static void send_pinch(fl_app_t *w, unsigned on, int apart, int landed)
{
    tiku_event_t ev = { .type = TIKU_EVENT_PINCH, .button = on, .x = MAP_CX,
                        .y = MAP_CY, .dx = apart, .dy = landed };

    CHECK(widget_flights_app.event(w, &ev) == 0);
}

/** @brief Tap a position at a time in milliseconds. */
static void tap_at(fl_app_t *w, int x, int y, int ms)
{
    tiku_event_t ev = { .type = TIKU_EVENT_POINTER_DOWN, .button = 1u, .x = x,
                        .y = y, .time_us = (int64_t)ms * 1000 };

    (void)widget_flights_app.event(w, &ev);
    ev.type = TIKU_EVENT_POINTER_UP;
    (void)widget_flights_app.event(w, &ev);
}

/** @brief Copy the map as it is drawn. */
static void keep_map(const w_host_t *hc, tiku_rgb_t *out)
{
    for (int y = 0; y < MAP_H; y++) {
        for (int x = 0; x < MAP_W; x++) {
            out[y * MAP_W + x] = pixel(hc, MAP_X + x, MAP_Y + y);
        }
    }
}

/** @brief Count the pixels that differ, but for those nearer to the middle
 *         than @p in parts of a thousand of the way to the edges. */
static int maps_differ(const tiku_rgb_t *a, const tiku_rgb_t *b, int in)
{
    int differ = 0;

    for (int y = 0; y < MAP_H; y++) {
        for (int x = 0; x < MAP_W; x++) {
            int far = abs(2 * x - MAP_W) * 1000 >= in * MAP_W ||
                      abs(2 * y - MAP_H) * 1000 >= in * MAP_H;

            differ += far && a[y * MAP_W + x] != b[y * MAP_W + x];
        }
    }
    return differ;
}

/** @brief Two fingers on the map zoom it, and so does a second tap. */
static void test_flights_pinch(void)
{
    static tiku_rgb_t held[MAP_W * MAP_H], after[MAP_W * MAP_H];
    static const tiku_rect_t map = { MAP_X, MAP_Y, MAP_W, MAP_H };
    /* Aircraft that stand still 2 miles north and 5 miles west. */
    static const char near[] =
        "{\"ac\":[{\"hex\":\"bb0001\",\"flight\":\"AIC1\",\"alt_baro\":9000,"
        "\"lat\":28.533333,\"lon\":77.100000,\"seen_pos\":0.1},\n"
        "{\"hex\":\"bb0002\",\"flight\":\"AIC2\",\"alt_baro\":9000,"
        "\"lat\":28.500000,\"lon\":77.005175,\"seen_pos\":0.1}],"
        "\"msg\":\"No error\"}\n";
    const tiku_app_descriptor_t *app = &widget_flights_app;
    w_host_t hc;
    tiku_app_services_t svcs;
    char store[512], text[512];
    char chosen[8];
    fl_app_t *w;
    int t, drawn, at;
    uint32_t asked;

    /* A view of 25 miles is kept, and one of 10 miles is shown. */
    map_clear();
    mhttp.tiles = MOCK_TILE_CELLS;
    w = open_flights("place=28.5,77.1\nrange=25\n", &hc, &svcs, &t);
    mhttp.aircraft = near;
    run_to_map(w, &t, 900);
    tap_zoom(w, 1);
    run_to_map(w, &t, 900);
    run_ticks(app, w, &t, 200);
    CHECK(w->range == 3u && w->map_ready && w->packed[4].done == FL_WHOLE);
    w->rain.zoom = 0;
    tap_map(w, 0.0f, 2.0f);
    CHECK(strcmp(w->chosen, "bb0001") == 0);
    wh_redraw(&hc, 1u);

    /* Fingers that did not press the map first do nothing. */
    drawn = hc.redraws;
    send_pinch(w, 1u, 200, 100);
    send_pinch(w, 0u, 200, 100);
    send_pointer(w, TIKU_EVENT_POINTER_DOWN, COL_X + 5, MAP_Y + 5);
    send_pinch(w, 1u, 200, 100);
    send_pointer(w, TIKU_EVENT_POINTER_UP, COL_X + 5, MAP_Y + 5);
    CHECK(w->pinch <= 0.0f && w->range == 3u && hc.redraws == drawn);

    /* The map follows the fingers, and only it is drawn, with the name of
     * the range if that changes. At twice the distance all of it is as it
     * is when they lift: the present map, enlarged. */
    send_pointer(w, TIKU_EVENT_POINTER_DOWN, MAP_CX - 50, MAP_CY);
    send_pinch(w, 1u, 100, 100);
    CHECK(hc.redraws == drawn + 1 && memcmp(&hc.part, &map, sizeof map) == 0);
    CHECK(w->pinch_to == 3u);
    send_pinch(w, 1u, 130, 100);
    CHECK(hc.redraws == drawn + 3 && hc.part.x > MAP_X + MAP_W);
    CHECK(w->pinch_to == 2u && w->range == 3u);
    send_pointer(w, TIKU_EVENT_POINTER_MOVE, MAP_CX - 87, MAP_CY);
    send_pinch(w, 1u, 200, 100);
    CHECK(hc.redraws == drawn + 4 && memcmp(&hc.part, &map, sizeof map) == 0);
    keep_map(&hc, held);
    wh_redraw(&hc, 1u);
    keep_map(&hc, after);
    CHECK(maps_differ(held, after, 0) == 0);
    memcpy(chosen, w->chosen, sizeof chosen);
    send_pinch(w, 0u, 200, 100);
    CHECK(w->range == 2u && w->pinch <= 0.0f && w->wider == NULL);
    CHECK(hc.part.w == 0);
    keep_map(&hc, after);
    CHECK(maps_differ(held, after, 0) == 0);

    /* The finger that stays taps nothing, though an aircraft is under it,
     * but can pinch again. */
    send_pinch(w, 1u, 50, 100);
    CHECK(w->pinch_to == 3u);
    send_pinch(w, 0u, 50, 100);
    CHECK(w->range == 3u);
    send_pointer(w, TIKU_EVENT_POINTER_UP, MAP_CX - 87, MAP_CY);
    CHECK(memcmp(chosen, w->chosen, sizeof chosen) == 0 && !w->map_pressed);

    /* Around a map that is made smaller is the kept view of a farther range,
     * which all of the map has when the fingers lift. */
    CHECK(w->map_ready);
    w->rain.zoom = 0;
    send_pointer(w, TIKU_EVENT_POINTER_DOWN, MAP_CX - 87, MAP_CY);
    send_pinch(w, 1u, 80, 200);
    CHECK(w->pinch_to == 4u && w->wider && w->wider_range == 4u);
    keep_map(&hc, held);
    send_pinch(w, 0u, 80, 200);
    CHECK(w->range == 4u && w->map_ready && w->wider == NULL);
    keep_map(&hc, after);
    CHECK(maps_differ(held, after, 420) == 0);
    CHECK(maps_differ(held, after, 0) > 1000);
    send_pointer(w, TIKU_EVENT_POINTER_UP, MAP_CX - 87, MAP_CY);
    tap_range(w, 3u);

    /* A small change goes back, as does a pinch that is broken off. */
    send_pointer(w, TIKU_EVENT_POINTER_DOWN, MAP_CX, MAP_CY);
    send_pinch(w, 1u, 118, 100);
    send_pinch(w, 0u, 118, 100);
    CHECK(w->range == 3u);
    send_pinch(w, 1u, 100, 118);
    send_pinch(w, 0u, 100, 118);
    CHECK(w->range == 3u);
    send_pinch(w, 1u, 100, 300);
    CHECK(w->pinch_to == 4u && w->wider != NULL);
    send_pointer(w, TIKU_EVENT_DEACTIVATED, 0, 0);
    CHECK(w->range == 3u && w->pinch <= 0.0f && w->wider == NULL);
    send_pinch(w, 1u, 300, 100);
    CHECK(w->pinch <= 0.0f);

    /* A wide one crosses several ranges and ends at the last. Fingers that
     * land close together count as a little apart. */
    send_pointer(w, TIKU_EVENT_POINTER_DOWN, MAP_CX, MAP_CY);
    send_pinch(w, 1u, 40, 180);
    CHECK(w->pinch_to == 5u);
    send_pinch(w, 1u, 40, 900);
    CHECK(w->pinch_to == 6u && fabsf(w->pinch * MAP_R - 100.0f) < 0.01f);
    send_pinch(w, 1u, 900, 40);
    CHECK(w->pinch_to == 0u && fabsf(w->pinch * MAP_R - 1.0f) < 0.01f);
    send_pinch(w, 1u, 64, 1);
    CHECK(fabsf(w->pinch * MAP_R - 5.0f) < 0.01f);
    /* The release ends a pinch whose own end was lost. */
    send_pointer(w, TIKU_EVENT_POINTER_UP, MAP_CX, MAP_CY);
    CHECK(w->range == 2u && w->pinch <= 0.0f);
    CHECK(memcmp(chosen, w->chosen, sizeof chosen) == 0);

    /* The settings file is not written while fingers are on the map. */
    read_store("/data/ts/flights", store, sizeof store);
    send_pointer(w, TIKU_EVENT_POINTER_DOWN, MAP_CX, MAP_CY);
    send_pinch(w, 1u, 100, 100);
    run_ticks(app, w, &t, 60);
    read_store("/data/ts/flights", text, sizeof text);
    CHECK(w->range_unsaved && strcmp(text, store) == 0);
    send_pinch(w, 0u, 100, 100);
    send_pointer(w, TIKU_EVENT_POINTER_UP, MAP_CX, MAP_CY);
    run_ticks(app, w, &t, 60);
    read_store("/data/ts/flights", text, sizeof text);
    CHECK(!w->range_unsaved && strstr(text, "range=5\n") != NULL);

    /* No request starts until the fingers have been still for a while. */
    send_pointer(w, TIKU_EVENT_POINTER_DOWN, MAP_CX, MAP_CY);
    wnet_sched_now(&w->core.sched, w->core.last_poll_us);
    asked = mhttp.id;
    for (int i = 0; i < 6; i++) {
        send_pinch(w, 1u, 100 + i % 2, 100);
        run_ticks(app, w, &t, 1);
    }
    CHECK(mhttp.id == asked);
    run_ticks(app, w, &t, 4);
    CHECK(mhttp.id > asked);
    send_pinch(w, 0u, 100, 100);
    send_pointer(w, TIKU_EVENT_POINTER_UP, MAP_CX, MAP_CY);

    /* A second tap at the place of the first zooms closer and leaves the
     * chosen aircraft; a third one is a first again. */
    tap_range(w, 3u);
    tap_at(w, MAP_CX, MAP_CY - 35, 20000);
    CHECK(w->range == 3u && strcmp(w->chosen, "bb0001") == 0);
    tap_at(w, MAP_CX + 14, MAP_CY - 19, 20400);
    CHECK(w->range == 2u && strcmp(w->chosen, "bb0001") == 0);
    tap_at(w, MAP_CX + 14, MAP_CY - 19, 20600);
    CHECK(w->range == 2u);
    /* One that is late, elsewhere, or after a pinch is none. */
    tap_at(w, MAP_CX + 14, MAP_CY - 19, 21200);
    CHECK(w->range == 2u);
    tap_at(w, MAP_CX + 14, MAP_CY - 44, 21300);
    CHECK(w->range == 2u);
    send_pointer(w, TIKU_EVENT_POINTER_DOWN, MAP_CX + 14, MAP_CY - 44);
    send_pinch(w, 1u, 100, 100);
    send_pinch(w, 0u, 100, 100);
    send_pointer(w, TIKU_EVENT_POINTER_UP, MAP_CX + 14, MAP_CY - 44);
    tap_at(w, MAP_CX + 14, MAP_CY - 44, 21400);
    CHECK(w->range == 2u);
    /* The button of the credits opens and closes them at any speed, and the
     * closest range has none beyond it. */
    tap_at(w, MAP_X + MAP_W - 10, MAP_Y + MAP_H - 10, 30000);
    CHECK(w->credit != FL_CREDIT_NONE);
    tap_at(w, MAP_X + MAP_W - 10, MAP_Y + MAP_H - 10, 30200);
    CHECK(w->credit == FL_CREDIT_NONE && w->range == 2u);
    tap_range(w, 0u);
    tap_at(w, MAP_CX, MAP_CY - 35, 40000);
    tap_at(w, MAP_CX, MAP_CY - 35, 40200);
    CHECK(w->range == 0u);

    /* Another place ends a pinch, and so does closing the window. */
    tap_range(w, 3u);
    send_pointer(w, TIKU_EVENT_POINTER_DOWN, MAP_CX, MAP_CY);
    send_pinch(w, 1u, 80, 200);
    CHECK(w->wider != NULL);
    write_store("/data/ts/flights", "place=10.004,20.004\nrange=25\n");
    run_ticks(app, w, &t, 2);
    CHECK(w->pinch <= 0.0f && w->wider == NULL && w->range == 4u);
    app->stop(w);
    free(hc.px);

    /* Without a kept view there is none around the map, and the ring of the
     * range that comes next is on plain ground. The expanded window has the
     * same map. */
    map_clear();
    w = start_flights("place=28.5,77.1\nrange=10\n", &hc, &svcs, &t);
    run_to_map(w, &t, 900);
    w->rain.zoom = 0;
    send_click(app, w, GROW_X, GROW_Y);
    CHECK(w->wide);
    send_pointer(w, TIKU_EVENT_POINTER_DOWN, MAP_CX, MAP_CY);
    send_pinch(w, 1u, 90, 200);
    CHECK(w->pinch_to == 4u && w->wider == NULL);
    for (at = 170; at > 0 && pixel(&hc, MAP_CX + at, MAP_CY + at) ==
                                 pixel(&hc, MAP_CX + 170, MAP_CY + 170); at--) {}
    CHECK(at >= 137 && at <= 139);  /* 45 degrees on a radius of 174 * 1.125 */

    /* It is looked for once for each range that the map reaches as far as,
     * and an unfinished one is not taken. */
    w->packed[4] = w->packed[3];
    w->packed[4].bytes = malloc(w->packed[3].len);
    CHECK(w->packed[4].bytes != NULL);
    memcpy(w->packed[4].bytes, w->packed[3].bytes, w->packed[3].len);
    send_pinch(w, 1u, 85, 200);
    CHECK(w->wider == NULL);
    send_pinch(w, 1u, 60, 200);
    CHECK(w->wider != NULL && w->wider_range == 4u);
    send_pointer(w, TIKU_EVENT_DEACTIVATED, 0, 0);
    w->packed[4].done = FL_WHOLE >> 1;
    send_pointer(w, TIKU_EVENT_POINTER_DOWN, MAP_CX, MAP_CY);
    send_pinch(w, 1u, 80, 200);
    CHECK(w->pinch > 0.0f && w->wider == NULL);
    send_pinch(w, 0u, 80, 200);
    CHECK(w->range == 4u && w->wide);

    /* A window that closes under the fingers gives the view back. */
    send_pinch(w, 1u, 250, 100);
    send_pinch(w, 0u, 250, 100);
    CHECK(w->range == 3u && w->map_ready);
    w->packed[4].done = FL_WHOLE;
    send_pointer(w, TIKU_EVENT_POINTER_DOWN, MAP_CX, MAP_CY);
    send_pinch(w, 1u, 80, 200);
    CHECK(w->wider != NULL);
    app->stop(w);
    free(hc.px);
    mhttp.tiles = 0;
    map_clear();
}

/** @brief The expanded window and its list of the aircraft on the map. */
static void test_flights_list(const char *preview_dir)
{
    static const char list[] =
        "{\"ac\":["
        "{\"hex\":\"ee0004\",\"flight\":\"N123AB  \",\"t\":\"C172\","
        "\"r\":\"N123AB\",\"alt_baro\":900,\"baro_rate\":0,"
        "\"gs\":0,\"track\":0,\"lat\":1.36,\"lon\":103.83},"
        "{\"hex\":\"ee0002\",\"flight\":\"SIA11   \",\"t\":\"B77W\","
        "\"alt_baro\":6000,\"gs\":200,\"track\":160,\"baro_rate\":-900,"
        "\"seen_pos\":0,\"lat\":1.55,\"lon\":103.93},"
        "{\"hex\":\"ee0001\",\"flight\":\"SIA322  \",\"t\":\"A359\","
        "\"alt_baro\":9500,\"gs\":300,\"track\":320,\"baro_rate\":1800,"
        "\"seen_pos\":0,\"lat\":1.45,\"lon\":103.80},"
        "{\"hex\":\"ee0003\",\"flight\":\"ZZZ99   \",\"t\":\"A320\","
        "\"alt_baro\":31000,\"baro_rate\":0,\"gs\":0,\"track\":0,"
        "\"lat\":1.05,\"lon\":103.60},"
        "{\"hex\":\"ee0005\",\"flight\":\"SIA106  \",\"t\":\"B38M\","
        "\"alt_baro\":20000,\"gs\":420,\"track\":315,\"baro_rate\":1500,"
        "\"seen_pos\":0,\"squawk\":\"7700\",\"lat\":1.9,\"lon\":103.2}]}";
    const tiku_app_descriptor_t *app = &widget_flights_app;
    tiku_rgb_t quiet = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    static char many[24000];
    w_host_t hc;
    tiku_app_services_t svcs;
    fl_app_t *w;
    int t, seen, n = 0, whole, maps;

    map_clear();
    mhttp.tiles = MOCK_TILE_CELLS;
    mhttp.routes = 1;
    w = open_flights("place=1.3521,103.8198\nrange=50\n", &hc, &svcs, &t);
    mhttp.aircraft = list;
    /* The nearest aircraft is no airline's, so no route is read. */
    run_ticks(app, w, &t, 200);
    CHECK(!w->wide && w->have_air && mhttp.route_tries == 0);

    /* The button shows its press, and acts when it is released on it or a
     * little beside it. */
    CHECK(shows_symbol(&hc, (tiku_rect_t){ GROW_X - 18, 13, 36, 26 },
                       TIKU_SYMBOL_EXPAND, 0u));
    send_pointer(w, TIKU_EVENT_POINTER_DOWN, GROW_X - 18 - 5, GROW_Y);
    CHECK(!w->grow_pressed);
    send_pointer(w, TIKU_EVENT_POINTER_UP, GROW_X, GROW_Y);
    send_pointer(w, TIKU_EVENT_POINTER_DOWN, GROW_X - 18 - 4, GROW_Y);
    CHECK(w->grow_pressed && hc.resizes == 0);
    send_pointer(w, TIKU_EVENT_POINTER_UP, 2, 2);
    send_pointer(w, TIKU_EVENT_POINTER_DOWN, GROW_X, GROW_Y);
    CHECK(w->grow_pressed && hc.part.w == 36 && hc.resizes == 0);
    send_pointer(w, TIKU_EVENT_POINTER_UP, GROW_X, GROW_Y + 60);
    CHECK(!w->grow_pressed && hc.resizes == 0 && !w->wide);

    /* A desktop without room says so for three seconds. */
    hc.no_room = 1;
    send_click(app, w, GROW_X, GROW_Y);
    CHECK(hc.resizes == 1 && !w->wide && hc.surf.w == FL_W_TEST);
    CHECK(strcmp(fl_caption(w), "No room here to expand") == 0);
    run_ticks(app, w, &t, 14);
    CHECK(w->refused_us != 0);
    run_ticks(app, w, &t, 3);
    CHECK(w->refused_us == 0 && strstr(fl_caption(w), "room") == NULL);
    hc.no_room = 0;

    /* The list has the airlines' flights and then the other aircraft, each
     * nearest first; the routes of its rows are read one after another. */
    send_click(app, w, GROW_X, GROW_Y);
    CHECK(w->wide && hc.surf.w == WIDE_W && hc.surf.h == WIDE_H);
    CHECK(w->listed == 5);
    CHECK(strcmp(row_flight(w, 0), "SIA322") == 0);
    CHECK(strcmp(row_flight(w, 1), "SIA11") == 0);
    CHECK(strcmp(row_flight(w, 2), "ZZZ99") == 0);
    CHECK(strcmp(row_flight(w, 3), "SIA106") == 0);
    CHECK(strcmp(row_flight(w, 4), "N123AB") == 0);
    CHECK(row_shows(&hc, w, 1, 1, 0, "Route: loading", quiet));
    seen = t;
    while (mhttp.route_tries < 4 && t < seen + 200) run_ticks(app, w, &t, 1);
    CHECK(mhttp.route_tries == 4 && t - seen < 60);
    run_ticks(app, w, &t, 100);
    CHECK(mhttp.route_tries == 4);
    wh_redraw(&hc, 1u);
    CHECK(row_shows(&hc, w, 0, 0, 0, "Singapore Airlines, A359", TIKU_C_TEXT));
    CHECK(row_shows(&hc, w, 0, 1, 0, "Singapore to London", TIKU_C_TEXT));
    CHECK(row_shows(&hc, w, 1, 1, 0, "Tokyo to Singapore", TIKU_C_TEXT));
    CHECK(row_shows(&hc, w, 2, 0, 0, "A320", TIKU_C_TEXT));
    CHECK(row_shows(&hc, w, 2, 1, 0, "Route unknown", quiet));
    CHECK(row_shows(&hc, w, 2, 0, 1, "Level", TIKU_C_TEXT));
    CHECK(row_shows(&hc, w, 3, 0, 1, "Emergency, squawk 7700",
                    wsdk_color(TIKU_RGB(0xdc, 0x26, 0x26))));
    CHECK(row_shows(&hc, w, 4, 1, 0, "N123AB", quiet));
    CHECK(row_shows(&hc, w, 4, 1, 1, "900 ft, 0.8 nm NE", quiet));
    save_previews(&hc, preview_dir, "flights_list");

    /* Between two updates of the list only the map follows the aircraft. */
    run_to_map(w, &t, 1500);
    run_ticks(app, w, &t, 100);
    n = whole = maps = 0;
    for (int i = 0; i < 100; i++) {
        int before = hc.redraws;

        run_ticks(app, w, &t, 1);
        if (hc.redraws == before) continue;
        n += hc.part.w == LIST_W;
        maps += hc.part.w == MAP_W && hc.redraws == before + 1;
        whole += hc.part.w == 0;
    }
    CHECK(n >= 3 && n <= 4 && maps >= 10 && whole <= 1);

    /* A tapped row chooses its aircraft, which the map then rings. A press
     * that leaves the row scrolls instead, if there is more to see. */
    send_click(app, w, LIST_X + 100, LIST_Y + ROW_H + 20);
    CHECK(strcmp(w->chosen, "ee0002") == 0);
    CHECK(pixel(&hc, LIST_X + 1, LIST_Y + ROW_H + 1) !=
          pixel(&hc, LIST_X + 1, LIST_Y + 1));
    send_click(app, w, LIST_X + 100, LIST_Y + 5 * ROW_H + 20);
    CHECK(strcmp(w->chosen, "ee0002") == 0);
    send_pointer(w, TIKU_EVENT_POINTER_DOWN, LIST_X + 50, LIST_Y + 100);
    send_pointer(w, TIKU_EVENT_POINTER_MOVE, LIST_X + 50, LIST_Y + 20);
    send_pointer(w, TIKU_EVENT_POINTER_UP, LIST_X + 50, LIST_Y + 20);
    CHECK(w->scroll == 0 && strcmp(w->chosen, "ee0002") == 0);

    /* The range changes the list, and the button gives the window back. */
    send_click(app, w, MAP_X + 52 + 80 + 26, MAP_BOTTOM + 30);
    CHECK(w->range == 4u && w->listed < 5);
    CHECK(shows_symbol(&hc, (tiku_rect_t){ SHRINK_X - 18, 13, 36, 26 },
                       TIKU_SYMBOL_SHRINK, 0u));
    send_click(app, w, SHRINK_X, GROW_Y);
    CHECK(!w->wide && hc.surf.w == FL_W_TEST && hc.surf.h == FL_H_TEST);
    CHECK(strcmp(w->chosen, "ee0002") == 0);
    CHECK(panel_line(&hc, 2, "From Tokyo", TIKU_C_TEXT));

    /* So does the desktop, which restores a window by itself. */
    send_click(app, w, GROW_X, GROW_Y);
    CHECK(w->wide);
    (void)wh_resize(&hc, 1u, FL_W_TEST, FL_H_TEST);
    wh_redraw(&hc, 1u);
    CHECK(!w->wide);
    app->stop(w);
    free(hc.px);

    /* Seventy flights: the list scrolls, stays within its ends, and brings the
     * aircraft tapped on the map into sight. */
    n = snprintf(many, sizeof many, "{\"ac\":[");
    for (int i = 0; i < 70; i++) {
        n += snprintf(many + n, sizeof many - (size_t)n,
                      "%s{\"hex\":\"ff%04d\",\"flight\":\"ZZZ%d\",\"gs\":0,"
                      "\"track\":0,\"lat\":%.4f,\"lon\":103.8198}",
                      i ? "," : "", i, i + 100, 1.3621 + 0.01 * i);
    }
    snprintf(many + n, sizeof many - (size_t)n, "]}");
    w = open_flights("place=1.3521,103.8198\nrange=50\n", &hc, &svcs, &t);
    mhttp.aircraft = many;
    run_ticks(app, w, &t, 200);
    send_click(app, w, GROW_X, GROW_Y);
    CHECK(w->listed == 70 && strcmp(row_flight(w, 9), "ZZZ109") == 0);
    send_pointer(w, TIKU_EVENT_POINTER_DOWN, LIST_X + 50, LIST_Y + 300);
    send_pointer(w, TIKU_EVENT_POINTER_MOVE, LIST_X + 50, LIST_Y + 296);
    CHECK(w->scroll == 0);
    send_pointer(w, TIKU_EVENT_POINTER_MOVE, LIST_X + 50, LIST_Y + 200);
    CHECK(w->scroll == 100 && hc.part.w == LIST_W && hc.part.h == LIST_H);
    send_pointer(w, TIKU_EVENT_POINTER_UP, LIST_X + 50, LIST_Y + 200);
    CHECK(w->chosen[0] == '\0');
    send_pointer(w, TIKU_EVENT_POINTER_MOVE, LIST_X + 50, LIST_Y + 100);
    CHECK(w->scroll == 100);
    send_click(app, w, LIST_X + 50, LIST_Y + 10);
    CHECK(strcmp(w->chosen, "ff0002") == 0);
    for (int i = 0; i < 100; i++) {
        tiku_event_t ev = { .type = TIKU_EVENT_WHEEL, .x = LIST_X + 5,
                            .y = LIST_Y + 5, .dy = i < 50 ? -3 : 3 };
        (void)app->event(w, &ev);
        if (i == 49) CHECK(w->scroll == 70 * ROW_H - LIST_H);
    }
    CHECK(w->scroll == 0);
    tap_map(w, 0.0f, 0.6f + 0.6f * 40.0f);
    CHECK(w->chosen[0] && w->scroll > 25 * ROW_H);
    for (int i = 0; i < 70; i++) {
        if (strcmp(w->table[w->live].row[w->order[i]].hex, w->chosen) == 0) {
            CHECK(i * ROW_H >= w->scroll &&
                  (i + 1) * ROW_H <= w->scroll + LIST_H);
        }
    }

    /* The rows in sight get their routes first, and then others up to 56
     * and the chosen aircraft's, each once an hour. */
    CHECK(fl_route_find(w->routes, row_flight(w, 69)) == NULL);
    for (int i = 0; i < 50; i++) {
        tiku_event_t ev = { .type = TIKU_EVENT_WHEEL, .x = LIST_X + 5,
                            .y = LIST_Y + 5, .dy = -3 };
        (void)app->event(w, &ev);
    }
    for (int i = 0; i < 12; i++) {
        seen = mhttp.route_tries;
        for (int k = 0; k < 100 && mhttp.route_tries == seen; k++) {
            run_ticks(app, w, &t, 1);
        }
    }
    CHECK(fl_route_find(w->routes, row_flight(w, 69)) != NULL);
    run_ticks(app, w, &t, 1500);
    seen = mhttp.route_tries;
    CHECK(seen >= 56 && seen <= 60);
    run_ticks(app, w, &t, 600);
    CHECK(mhttp.route_tries == seen);

    /* Another place empties the list until its aircraft are read. */
    CHECK(w->scroll > 0);
    mhttp.aircraft = "{\"ac\":[]}";
    write_store("/data/ts/flights", "place=35.5494,139.7798\n");
    for (int i = 0; i < 100 && w->have_air; i++) run_ticks(app, w, &t, 1);
    CHECK(!w->have_air && w->listed == 0u && w->scroll == 0);
    send_click(app, w, LIST_X + 50, LIST_Y + 10);
    CHECK(w->chosen[0] == '\0');
    app->stop(w);
    free(hc.px);

    /* A host that gives no other size shows no button. */
    w = open_flights("place=1.3521,103.8198\n", &hc, &svcs, &t);
    svcs.resize = NULL;
    wh_redraw(&hc, 1u);
    CHECK(pixel(&hc, GROW_X - 14, GROW_Y) == pixel(&hc, GROW_X - 60, GROW_Y));
    send_click(app, w, GROW_X, GROW_Y);
    CHECK(!w->wide && hc.resizes == 0);
    app->stop(w);
    free(hc.px);
    mhttp.tiles = 0;
    mhttp.routes = 0;
    map_clear();
}

/** @brief The time left that a row tells for a flight to Singapore. */
static void test_flights_time_left(void)
{
    static const struct {
        const char *air;
        const char *says;
    } cases[] = {
        /* 60 nm out at 240 kt: 15 minutes. */
        { "\"alt_baro\":9000,\"gs\":240,\"lat\":2.3502", "About 15 min left" },
        /* The same at 36,000 ft: 24 minutes to come down, told in fives. */
        { "\"alt_baro\":36000,\"gs\":240,\"lat\":2.3502", "About 25 min left" },
        /* 30 nm out at 300 kt: 6 minutes, and 3 to come down. */
        { "\"alt_baro\":4500,\"gs\":300,\"baro_rate\":-900,\"lat\":1.8502",
          "Landing in about 6 min" },
        { "\"alt_baro\":300,\"gs\":130,\"baro_rate\":-700,\"lat\":1.3602",
          "Landing" },
        { "\"alt_baro\":3000,\"gs\":60,\"baro_rate\":0,\"lat\":1.8502",
          "Level" },
        { "\"alt_baro\":3000,\"gs\":60,\"baro_rate\":-400,\"lat\":1.8502",
          "Descending" },
        { "\"alt_baro\":3000,\"lat\":1.8502", "" }
    };
    const tiku_app_descriptor_t *app = &widget_flights_app;
    char list[300];
    w_host_t hc;
    tiku_app_services_t svcs;
    fl_app_t *w;
    int t;

    mhttp.routes = 1;
    for (size_t i = 0u; i < sizeof cases / sizeof cases[0]; i++) {
        map_clear();
        w = open_flights("place=1.3502,103.9940\nrange=100\n", &hc, &svcs, &t);
        snprintf(list, sizeof list, "{\"ac\":[{\"hex\":\"ee0001\",\"flight\":"
                 "\"SIA11\",\"lon\":103.994,\"seen_pos\":0,%s}]}",
                 cases[i].air);
        mhttp.aircraft = list;
        send_click(app, w, GROW_X, GROW_Y);
        while (!w->routes[0].flight[0] && t < 2000) run_ticks(app, w, &t, 1);
        CHECK(row_shows(&hc, w, 0, 1, 0, "Tokyo to Singapore", TIKU_C_TEXT));
        CHECK(row_shows(&hc, w, 0, 0, 1, cases[i].says, TIKU_C_TEXT));
        app->stop(w);
        free(hc.px);
    }

    /* Hours are told in tens of minutes, and a flight that climbs out is
     * taken to speed up: 6,000 nm at 450 kt, not at its 280. */
    for (int up = 0; up < 2; up++) {
        map_clear();
        w = open_flights("place=1.3502,103.9940\nrange=100\n", &hc, &svcs, &t);
        snprintf(list, sizeof list, "{\"ac\":[{\"hex\":\"ee0001\",\"flight\":"
                 "\"SIA322\",\"lon\":103.994,\"lat\":%s,\"gs\":280,"
                 "\"baro_rate\":1800,\"alt_baro\":12000}]}",
                 up ? "1.6502" : "2.3502");
        mhttp.aircraft = list;
        send_click(app, w, GROW_X, GROW_Y);
        while (!w->routes[0].flight[0] && t < 2000) run_ticks(app, w, &t, 1);
        CHECK(row_shows(&hc, w, 0, 0, 1,
                        up ? "Just took off" : "About 13 h left",
                        TIKU_C_TEXT));
        app->stop(w);
        free(hc.px);
    }
    mhttp.routes = 0;
    map_clear();
}

/** @brief The map's credit, its button and the list of the sources. */
static void test_flights_credits(const char *preview_dir)
{
    static const tiku_rect_t text = { MAP_CX, MAP_BOTTOM - 18,
                                      MAP_RIGHT - 25 - MAP_CX, 17 };
    static const tiku_rect_t button = { MAP_RIGHT - 19, MAP_BOTTOM - 19,
                                        16, 16 };
    static const tiku_rect_t body = { MAP_RIGHT - 167, MAP_BOTTOM - 78,
                                      140, 40 };
    const tiku_app_descriptor_t *app = &widget_flights_app;
    w_host_t hc, other;
    tiku_app_services_t svcs, other_svcs;
    fl_app_t *w, *none;
    int t, t2, shown;

    /* The credit shows for 5 s from the first tile, and then the button. */
    map_clear();
    mhttp.tiles = MOCK_TILE_CELLS;
    w = open_flights("place=1.3521,103.8198\n", &hc, &svcs, &t);
    mhttp.aircraft = "{\"ac\":[]}";
    while (!fl_map_drawn(w) && t < 600) run_ticks(app, w, &t, 1);
    CHECK(w->credit == FL_CREDIT_LINE);
    for (shown = 0; w->credit == FL_CREDIT_LINE && shown < 100; shown++) {
        run_ticks(app, w, &t, 1);
    }
    CHECK(shown == 25);
    run_to_map(w, &t, 600);
    run_ticks(app, w, &t, 200);
    CHECK(w->credit == FL_CREDIT_NONE);

    none = open_flights("place=1.3521,103.8198\n", &other, &other_svcs, &t2);
    mhttp.aircraft = "{\"ac\":[]}";
    run_to_map(none, &t2, 600);
    run_ticks(app, none, &t2, 200);
    none->credit = FL_CREDIT_LINE;
    none->credit_end = INT64_MAX;
    wh_redraw(&other, 1u);
    wh_redraw(&hc, 1u);
    CHECK(!same_pixels(&hc.surf, &other.surf, text));
    CHECK(!same_pixels(&hc.surf, &other.surf, button));
    CHECK(count_colour(&hc, button,
                       tiku_dim(TIKU_C_TEXT, TIKU_C_DOC) & 0xffffffu) == 16);
    none->credit = FL_CREDIT_NONE;
    wh_redraw(&other, 1u);
    CHECK(same_pixels(&hc.surf, &other.surf, text));

    /* The button opens the list, a tap on the map closes it again without
     * choosing an aircraft, and it closes by itself after 15 s. */
    send_click(app, w, MAP_RIGHT - 11, MAP_BOTTOM - 11);
    CHECK(w->credit == FL_CREDIT_ALL);
    CHECK(!same_pixels(&hc.surf, &other.surf, body));
    save_previews(&hc, preview_dir, "flights_credits");
    send_click(app, w, MAP_CX, MAP_CY);
    CHECK(w->credit == FL_CREDIT_NONE);
    CHECK(same_pixels(&hc.surf, &other.surf, body));
    send_click(app, w, MAP_RIGHT - 42, MAP_BOTTOM - 11);
    CHECK(w->credit == FL_CREDIT_NONE);
    send_click(app, w, MAP_RIGHT - 32, MAP_BOTTOM - 32);
    CHECK(w->credit == FL_CREDIT_ALL);
    run_ticks(app, w, &t, 1);
    for (shown = 1; w->credit == FL_CREDIT_ALL && shown < 200; shown++) {
        run_ticks(app, w, &t, 1);
    }
    CHECK(shown >= 74 && shown <= 76);
    app->stop(w);
    app->stop(none);
    free(hc.px);
    free(other.px);

    /* Without a map there is no credit for one, and the button stays. */
    w = start_flights("place=1.3521,103.8198;;;off\n", &hc, &svcs, &t);
    CHECK(!w->credited && w->credit == FL_CREDIT_NONE);
    send_click(app, w, MAP_RIGHT - 11, MAP_BOTTOM - 11);
    CHECK(w->credit == FL_CREDIT_ALL);
    app->stop(w);
    free(hc.px);
    mhttp.tiles = 0;
    map_clear();
}

/** @brief Close the widget and open it again with the same settings. */
static fl_app_t *reopen_flights(fl_app_t *w, w_host_t *hc,
                                tiku_app_services_t *svcs, int *t)
{
    char store[512];

    widget_flights_app.stop(w);
    read_store("/data/ts/flights", store, sizeof store);
    free(hc->px);
    return start_flights(store, hc, svcs, t);
}

/** @brief The map under the aircraft: requests, storage and failures. */
static void test_flights_map(const char *preview_dir)
{
    static const tiku_rect_t corner = { MAP_CX, MAP_BOTTOM - 18,
                                        MAP_RIGHT - 25 - MAP_CX, 17 };
    static const tiku_rect_t outer = { MAP_CX - 47, MAP_CY + MAP_R - 15,
                                       45, 17 };   /* "10 nm" */
    static uint8_t first[FL_MAP_W * FL_MAP_H];
    const tiku_app_descriptor_t *app = &widget_flights_app;
    w_host_t hc;
    tiku_app_services_t svcs;
    fl_app_t *w;
    draw_cb_t paint;
    int t, seen, tiles, label;

    /* The aircraft come first, then the tile in the middle and the others.
     * The tile number is the one of the published formula for the place. */
    map_clear();
    mhttp.tiles = MOCK_TILE_CELLS;
    w = start_flights("place=1.3521,103.8198\nrange=10\n", &hc, &svcs, &t);
    CHECK(!mhttp.tile_early && mhttp.reqs_seen >= 1);
    CHECK(strcmp(mhttp.tile_first,
                 "https://tile.openstreetmap.org/10/807/508.png") == 0);
    run_to_map(w, &t, 600);
    tiles = mhttp.tile_tries;
    CHECK(tiles >= 2 && tiles <= 12 && w->png == NULL);
    CHECK(map_matches(w->map, 1.3521, 103.8198, 10.0, w->view.zoom, 0u) >
          30000);
    run_ticks(app, w, &t, 200);
    CHECK(mhttp.rain_seen == 2);
    CHECK(access("/tmp/flights-image.png", F_OK) != 0);
    memcpy(first, w->map, sizeof first);

    /* The colours of the map differ from each other in every theme, and the
     * credit is on it while it shows. */
    CHECK(w->credited && w->credit == FL_CREDIT_NONE);
    w->credit = FL_CREDIT_LINE;
    for (int theme = 0; theme < 3; theme++) {
        tiku_rgb_t c[8] = { 0 };
        int found = 0;

        tiku_theme_set(theme == 0 ? NULL : theme == 1 ? tiku_theme_dark()
                                                      : tiku_theme_mono());
        wh_redraw(&hc, 1u);
        for (int y = 20; y < 100; y++) {
            for (int x = 20; x < 170; x++) {
                uint8_t at = w->map[y * MAP_W + x];
                tiku_rgb_t is = pixel(&hc, MAP_X + x, MAP_Y + y);

                if (at >> FL_MAP_RAIN) continue;
                if (!(found >> (at & 7) & 1)) c[at & 7] = is;
                found |= 1 << (at & 7);
            }
        }
        CHECK(found == 255);
        /* Each pixel has its colour, in a corner that the ring leaves out. */
        seen = 0;
        for (int y = 1; y < 60; y++) {
            for (int x = 1; x < 60; x++) {
                uint8_t at = w->map[y * MAP_W + x];

                seen += pixel(&hc, MAP_X + x, MAP_Y + y) != c[at & 7] &&
                        at >> FL_MAP_RAIN == 0;
            }
        }
        CHECK(seen == 0);
        for (int i = 0; i < 8; i++) {
            for (int k = 0; k < i; k++) {
                CHECK(theme == 2 ? i - k < 3 || colour_gap(c[i], c[k]) >= 6
                                 : c[i] != c[k]);
            }
        }
        CHECK(count_colour(&hc, corner,
                           tiku_dim(TIKU_C_TEXT, TIKU_C_DOC) & 0xffffffu) >
              20);
    }
    tiku_theme_set(NULL);
    wh_redraw(&hc, 1u);
    w->credit = FL_CREDIT_NONE;
    wh_redraw(&hc, 1u);
    label = count_colour(&hc, outer,
                         tiku_dim(TIKU_C_TEXT, TIKU_C_DOC) & 0xffffffu);
    CHECK(label > 0);
    save_previews(&hc, preview_dir, "flights_map");
    tiku_theme_set(NULL);

    /* A finished view is not requested again: not later, not by Sync, not
     * after another range has been shown, and not by the next window. */
    run_ticks(app, w, &t, 6000);
    click_sync(app, w, &hc);
    run_ticks(app, w, &t, 300);
    CHECK(mhttp.tile_tries == tiles);
    tap_range(w, 4u);
    CHECK((w->map[0] & FL_MAP_KNOWN) == 0u);
    run_to_map(w, &t, 900);
    CHECK(map_matches(w->map, 1.3521, 103.8198, 25.0, w->view.zoom, 0u) >
          30000);
    seen = mhttp.tile_tries;
    CHECK(seen > tiles);
    tap_range(w, 3u);
    run_ticks(app, w, &t, 300);
    CHECK(mhttp.tile_tries == seen);
    for (size_t i = 0u; i < sizeof first; i++) first[i] &= 15u;
    for (size_t i = 0u; i < sizeof first; i++) {
        if ((w->map[i] & 15u) != first[i]) {
            CHECK(!"another view after a change of range");
            break;
        }
    }
    CHECK(map_size(10, 'a') > 1000 && map_size(10, 'a') <= 16384);
    w = reopen_flights(w, &hc, &svcs, &t);
    run_ticks(app, w, &t, 300);
    CHECK(mhttp.tile_tries == 0 && fl_map_drawn(w) && w->map_ready);
    CHECK(map_matches(w->map, 1.3521, 103.8198, 10.0, w->view.zoom, 0u) >
          30000);
    tap_range(w, 4u);
    run_ticks(app, w, &t, 300);
    CHECK(mhttp.tile_tries == 0 && fl_map_drawn(w));
    tap_range(w, 3u);

    /* After 30 days it is drawn and requested again. */
    {
        uint32_t made = (uint32_t)time(NULL) - 30u * 86400u + 600u;
        for (int late = 0; late < 2; late++) {
            FILE *f = fopen(map_file(10, 'a'), "r+b");
            CHECK(f != NULL && fseek(f, 12L, SEEK_SET) == 0 &&
                  fwrite(&made, 4u, 1u, f) == 1u && fclose(f) == 0);
            mhttp.tiles = MOCK_TILE_OTHER;
            w = reopen_flights(w, &hc, &svcs, &t);
            CHECK(fl_map_drawn(w));
            if (!late) {
                run_ticks(app, w, &t, 400);
                CHECK(mhttp.tile_tries == 0);
            }
            made -= 1200u;
        }
        run_to_map(w, &t, 900);
        CHECK(mhttp.tile_tries == tiles);
        CHECK(map_matches(w->map, 1.3521, 103.8198, 10.0, w->view.zoom, 3u) >
              30000);
        w = reopen_flights(w, &hc, &svcs, &t);
        run_ticks(app, w, &t, 300);
        CHECK(mhttp.tile_tries == 0);
    }

    /* A damaged file is not used, whichever byte is wrong. */
    for (int i = 0; i < 4; i++) {
        static const long at[] = { 0L, 16L, 24L, 400L };
        FILE *f = fopen(map_file(10, 'a'), "r+b");
        int c;

        CHECK(f != NULL && fseek(f, at[i], SEEK_SET) == 0);
        c = fgetc(f);
        CHECK(fseek(f, at[i], SEEK_SET) == 0 && fputc(c ^ 0x55, f) != EOF);
        CHECK(fclose(f) == 0);
        w = reopen_flights(w, &hc, &svcs, &t);
        run_to_map(w, &t, 900);
        CHECK(mhttp.tile_tries == tiles);
    }

    /* The view of one place is not used for another, to the east either. */
    for (int i = 0; i < 3; i++) {
        write_store("/data/ts/flights",
                    i == 1 ? "place=1.3541,103.8218\nrange=10\n"
                           : "place=1.3541,103.8198\nrange=10\n");
        seen = mhttp.tile_tries;
        run_ticks(app, w, &t, 2);
        CHECK(!fl_map_drawn(w));
        run_to_map(w, &t, 900);
        CHECK(mhttp.tile_tries > seen);
    }
    CHECK(map_matches(w->map, 1.3541, 103.8198, 10.0, w->view.zoom, 3u) >
          30000);

    /* Another server is asked at once, and "off" asks none. */
    mhttp.tiles = MOCK_TILE_CELLS;
    write_store("/data/ts/flights", "place=1.3541,103.8198;;; "
                                    "http://tile.example/tiles\nrange=10\n");
    run_ticks(app, w, &t, 2);
    CHECK(!fl_map_drawn(w));
    run_to_map(w, &t, 900);
    CHECK(strncmp(mhttp.tile_url, "http://tile.example/tiles/10/", 29u) == 0);
    CHECK(map_matches(w->map, 1.3541, 103.8198, 10.0, w->view.zoom, 0u) >
          30000);
    write_store("/data/ts/flights", "place=1.3541,103.8198;;;off\nrange=10\n");
    seen = mhttp.tile_tries;
    run_ticks(app, w, &t, 600);
    CHECK(mhttp.tile_tries == seen && !fl_map_drawn(w));
    wh_redraw(&hc, 1u);
    CHECK(count_colour(&hc, corner,
                       tiku_dim(TIKU_C_TEXT, TIKU_C_DOC) & 0xffffffu) == 0);
    CHECK(count_colour(&hc, outer,
                       tiku_dim(TIKU_C_TEXT, TIKU_C_DOC) & 0xffffffu) == label);

    /* A place found by its name is not drawn on the map of the last one. */
    write_store("/data/ts/flights", "place=1.3541,103.8198\nrange=10\n");
    run_ticks(app, w, &t, 2);
    run_to_map(w, &t, 900);
    CHECK(fl_map_drawn(w));
    write_store("/data/ts/flights", "place=Harbour Town\nrange=10\n");
    for (int i = 0; i < 100; i++) {
        run_ticks(app, w, &t, 1);
        CHECK(!fl_map_drawn(w) || w->view.lat == w->lat);
    }
    CHECK(w->have_geo && near_to(w->view.lat, 12.3456f, 0.0001f));

    /* No map near the poles. */
    seen = mhttp.tile_tries;
    write_store("/data/ts/flights", "place=85,20\n");
    run_ticks(app, w, &t, 400);
    CHECK(mhttp.tile_tries == seen && !fl_map_drawn(w));
    app->stop(w);
    free(hc.px);

    /* A replaced request is made again. So is one after an error of the
     * server or a reply that is no tile, with longer and longer waits. After
     * a refusal nothing is requested until Sync or a new setting. */
    map_clear();
    w = start_flights("place=28.5,77.1\nrange=5\n", &hc, &svcs, &t);
    run_to_map(w, &t, 900);
    tiles = mhttp.tile_tries;
    for (int i = 0; i < 5; i++) {
        static const int status[] = { 0, 503, 0, 403, 429 };

        app->stop(w);
        free(hc.px);
        map_clear();
        mhttp.tiles = MOCK_TILE_NONE;
        w = start_flights("place=28.5,77.1\nrange=5\n", &hc, &svcs, &t);
        run_ticks(app, w, &t, 1600);
        mhttp.tile_tries = 0;
        mhttp.tiles = i == 2 ? MOCK_TILE_BROKEN : MOCK_TILE_CELLS;
        mhttp.tile_status = status[i];
        mhttp.tile_lose = i == 0;
        seen = mhttp.reqs_seen;
        click_sync(app, w, &hc);
        if (i == 0) {
            for (int k = 0; k < 200 && mhttp.tile_lose; k++) {
                run_ticks(app, w, &t, 1);
            }
            run_ticks(app, w, &t, 18);
            CHECK(mhttp.tile_tries == 1);
        }
        run_ticks(app, w, &t, 6000);
        CHECK(mhttp.reqs_seen > seen + 3 && !w->core.sched.failed);
        CHECK(w->png == NULL);
        if (i == 0) {
            CHECK(w->map_ready && mhttp.tile_tries == tiles + 1);
        } else {
            CHECK(!w->map_ready && !fl_map_drawn(w));
            CHECK(i < 3 ? mhttp.tile_tries >= 3 && mhttp.tile_tries <= 8
                        : mhttp.tile_tries == 1);
            CHECK(map_size(5, 'a') == 0);
            mhttp.tile_status = 0;
            mhttp.tiles = MOCK_TILE_CELLS;
            if (i < 4) click_sync(app, w, &hc);
            else write_store("/data/ts/flights", "place=28.50,77.1\nrange=5\n");
            run_ticks(app, w, &t, 2);
            run_to_map(w, &t, 900);
        }
        CHECK(map_matches(w->map, 28.5, 77.1, 5.0, w->view.zoom, 0u) > 30000);
    }

    /* Another range ends the tile request of the last one. */
    app->stop(w);
    free(hc.px);
    map_clear();
    w = start_flights("place=28.5,77.1\nrange=5\n", &hc, &svcs, &t);
    run_to_map(w, &t, 900);
    run_ticks(app, w, &t, 200);
    tap_range(w, 3u);
    for (int i = 0; i < 200 && (w->core.fetch.id == 0u ||
                                w->ask != FL_ASK_TILE); i++) {
        run_ticks(app, w, &t, 1);
    }
    CHECK(w->ask == FL_ASK_TILE && w->core.fetch.id != 0u);
    tap_range(w, 5u);
    CHECK(w->core.fetch.id == 0u && !mhttp.active);
    run_to_map(w, &t, 900);
    CHECK(map_matches(w->map, 28.5, 77.1, 50.0, w->view.zoom, 0u) > 30000);

    /* Ranges that are passed quickly are not requested. */
    seen = mhttp.tile_tries;
    for (unsigned k = 6u; k > 0u; k--) {
        tap_range(w, k - 1u);
        run_ticks(app, w, &t, 2);
        CHECK(mhttp.tile_tries == seen);
    }
    run_ticks(app, w, &t, 1);
    CHECK(mhttp.tile_tries == seen + 1);
    app->stop(w);
    free(hc.px);

    /* Each tile is drawn when it arrives. */
    map_clear();
    w = open_flights("place=28.5,77.1\nrange=5\n", &hc, &svcs, &t);
    run_ticks(app, w, &t, 2);
    CHECK(!w->map_ready);
    while (!w->map_ready && t < 2000) {
        uint32_t done = w->tiles_done;
        int drawn = hc.redraws;
        run_ticks(app, w, &t, 1);
        CHECK(w->tiles_done == done || hc.redraws > drawn);
    }
    CHECK(w->map_ready);
    app->stop(w);
    free(hc.px);

    /* Over a map the place, the names and the rain stand out, and the rain
     * shows what is under it. */
    map_clear();
    w = start_flights("place=10.004,20.004\nrange=50\n", &hc, &svcs, &t);
    run_to_map(w, &t, 900);
    run_ticks(app, w, &t, 200);
    CHECK(fl_rain_drawn(w) && fl_map_drawn(w));
    wh_redraw(&hc, 1u);
    CHECK(pixel(&hc, MAP_CX + 3, MAP_CY) == (TIKU_C_TEXT & 0xffffffu));
    CHECK(count_colour(&hc, (tiku_rect_t){ MAP_CX + 9, MAP_CY - 50, 44, 16 },
                       TIKU_C_TEXT & 0xffffffu) > 10);
    {
        tiku_rgb_t kinds[64];
        int count = 0;

        for (int y = AT_Y(69); y < AT_Y(129); y++) {
            for (int x = AT_X(-180); x < AT_X(-123); x++) {
                tiku_rgb_t c = pixel(&hc, x, y);
                int i = 0;

                if (w->map[(y - MAP_Y) * MAP_W + x - MAP_X] >> FL_MAP_RAIN != 1) {
                    continue;
                }
                while (i < count && kinds[i] != c) i++;
                if (i == count && count < 64) kinds[count++] = c;
            }
        }
        CHECK(count >= 5);
    }

    /* The rain returns with a range that was left before the next drawing. */
    seen = (int)w->wet;
    CHECK(seen > 0);
    paint = hc.paint;
    hc.paint = NULL;
    tap_zoom(w, 1);
    tap_zoom(w, 0);
    hc.paint = paint;
    wh_redraw(&hc, 1u);
    CHECK(w->map[(AT_Y(116) - MAP_Y) * MAP_W + AT_X(-179) - MAP_X] >> FL_MAP_RAIN != 0);
    app->stop(w);
    free(hc.px);

    /* The window may close while a tile arrives. */
    map_clear();
    w = open_flights("place=28.5,77.1\nrange=5\n", &hc, &svcs, &t);
    for (int i = 0; i < 400 && w->png == NULL; i++) run_ticks(app, w, &t, 1);
    CHECK(w->png != NULL && w->ask == FL_ASK_TILE);
    app->stop(w);
    CHECK(!mhttp.active);
    free(hc.px);

    /* Views that pack badly take three files. The oldest are removed so that
     * all of them stay within 48 KB, and the last one is always kept. */
    map_clear();
    mhttp.tiles = MOCK_TILE_NOISE;
    w = start_flights("place=28.5,77.1\nrange=1\n", &hc, &svcs, &t);
    for (unsigned k = 0u; k < FL_RANGES; k++) {
        long total = 0, own;

        tap_range(w, k);
        run_to_map(w, &t, 1200);
        run_ticks(app, w, &t, 16);
        for (int i = 0; i < FL_RANGES; i++) {
            long a = map_size(map_nm[i], 'a'), b = map_size(map_nm[i], 'b');
            long c = map_size(map_nm[i], 'c');
            CHECK(a <= 16384 && b <= 16384 && c <= 16384);
            CHECK((a > 0 || b == 0) && (b > 0 || c == 0));
            total += a + b + c;
        }
        own = map_size(map_nm[k], 'a') + map_size(map_nm[k], 'b') +
              map_size(map_nm[k], 'c');
        CHECK(own > 20000 && map_size(map_nm[k], 'b') > 0);
        CHECK((own > 32000) == (map_size(map_nm[k], 'c') > 0));
        CHECK(total <= 49152 + FL_RANGES * 32);
        CHECK(k < 3u || map_size(1, 'a') == 0);
        /* Two of these views fit, so the one before stays. */
        CHECK((k != 3u && k != 4u) || map_size(map_nm[k - 1u], 'a') > 0);
    }
    seen = mhttp.tile_tries;
    for (unsigned k = 0u; k < FL_RANGES; k++) tap_range(w, k);
    run_ticks(app, w, &t, 200);
    CHECK(mhttp.tile_tries == seen);
    memcpy(first, w->map, sizeof first);
    w = reopen_flights(w, &hc, &svcs, &t);
    CHECK(mhttp.tile_tries == 0 && fl_map_drawn(w));
    {
        int same = 1;
        for (size_t i = 0u; i < sizeof first; i++) {
            same = same && (first[i] & 15u) == (w->map[i] & 15u);
        }
        CHECK(same);
    }

    /* Without its second file a view is requested again. */
    CHECK(remove(map_file(100, 'b')) == 0);
    w = reopen_flights(w, &hc, &svcs, &t);
    run_to_map(w, &t, 1200);
    CHECK(mhttp.tile_tries > 0 && map_size(100, 'b') > 0);
    app->stop(w);
    free(hc.px);

    /* So is one without its third, which is read back when it is there. A
     * file of the widget's earlier format and size is removed. */
    map_clear();
    w = start_flights("place=28.5,77.1\nrange=1\n", &hc, &svcs, &t);
    run_to_map(w, &t, 1200);
    CHECK(map_size(1, 'c') > 0);
    memcpy(first, w->map, sizeof first);
    w = reopen_flights(w, &hc, &svcs, &t);
    CHECK(mhttp.tile_tries == 0 && fl_map_drawn(w));
    seen = 0;
    for (size_t i = 0u; i < sizeof first; i++) {
        seen += (first[i] & 15u) != (w->map[i] & 15u);
    }
    CHECK(seen == 0);
    CHECK(remove(map_file(1, 'c')) == 0);
    {
        uint8_t head[28];
        FILE *f = fopen(map_file(1, 'a'), "r+b");

        CHECK(f && fread(head, 1u, sizeof head, f) == sizeof head &&
              memcmp(head, "FLM2", 4u) == 0);
        if (f) (void)fclose(f);
        memcpy(head, "FLM1", 4u);
        f = fopen(map_file(25, 'a'), "wb");
        CHECK(f && fwrite(head, 1u, sizeof head, f) == sizeof head);
        if (f) (void)fclose(f);
    }
    w = reopen_flights(w, &hc, &svcs, &t);
    run_to_map(w, &t, 1200);
    CHECK(mhttp.tile_tries > 0 && map_size(1, 'c') > 0);
    CHECK(access(map_file(25, 'a'), F_OK) != 0);
    app->stop(w);
    free(hc.px);

    /* A view that cannot be saved leaves no file and is shown. */
    map_clear();
    CHECK(mkdir(map_file(5, 'b'), 0755) == 0);
    w = start_flights("place=28.5,77.1\nrange=5\n", &hc, &svcs, &t);
    run_to_map(w, &t, 1200);
    CHECK(fl_map_drawn(w) && map_size(5, 'a') == 0);
    app->stop(w);
    CHECK(rmdir(map_file(5, 'b')) == 0);
    free(hc.px);
    map_clear();
    mhttp.tiles = MOCK_TILE_NONE;
}

/**
 * @brief Send one pointer event and check that it redraws the rectangle
 *        @p r of the widget's pixels, its own or the host's, as a full
 *        repaint does, and no pixel outside it.
 */
static void check_part(fl_app_t *w, w_host_t *hc, tiku_event_type_t type,
                       int x, int y, tiku_rect_t r)
{
    static tiku_rgb_t part[FL_W_TEST * FL_H_TEST];
    tiku_surface_t *frame = wh_framed ? w->core.win.frame : &hc->surf;
    tiku_event_t ev = { .type = type, .button = 1u, .x = x, .y = y };
    int outside = 0, inside = 0, before = hc->redraws;

    CHECK(frame && frame->w == FL_W_TEST && frame->h == FL_H_TEST);
    for (int i = 0; i < FL_W_TEST * FL_H_TEST; i++) frame->px[i] = 0x01020304u;
    (void)widget_flights_app.event(w, &ev);
    CHECK(hc->redraws == before + 1);
    memcpy(part, hc->px, sizeof part);
    wsdk_redraw(&w->core.win);
    for (int row = 0; row < FL_H_TEST; row++) {
        for (int col = 0; col < FL_W_TEST; col++) {
            tiku_rgb_t is = part[row * FL_W_TEST + col];

            if (wsdk_pt_in(r, col, row)) {
                inside += is != hc->px[row * FL_W_TEST + col];
            } else {
                outside += is != 0x01020304u;
            }
        }
    }
    CHECK(inside == 0 && outside == 0);
    CHECK(frame->clip.w == FL_W_TEST && frame->clip.h == FL_H_TEST);
}

/** @brief Press and leave each zoom button and the sync button. */
static void check_buttons(fl_app_t *w, w_host_t *hc, tiku_rect_t in,
                          tiku_rect_t out)
{
    tiku_rect_t sync = wnet_frame((tiku_rect_t){ 0, 0, hc->surf.w,
                                                 hc->surf.h }).sync_btn;

    check_part(w, hc, TIKU_EVENT_POINTER_DOWN, ZOOM_IN_X, ZOOM_Y, in);
    CHECK(w->pressed == 0);
    check_part(w, hc, TIKU_EVENT_POINTER_UP, ZOOM_IN_X, ZOOM_Y - 60, in);
    CHECK(w->pressed == -1 && w->range == 3u);
    check_part(w, hc, TIKU_EVENT_POINTER_DOWN, ZOOM_OUT_X, ZOOM_Y, out);
    check_part(w, hc, TIKU_EVENT_DEACTIVATED, 0, 0, out);
    CHECK(w->pressed == -1);
    CHECK(shows_symbol(hc, sync, TIKU_SYMBOL_REFRESH, 0u));
    check_part(w, hc, TIKU_EVENT_POINTER_DOWN, sync.x + 9, sync.y + 9, sync);
    CHECK(shows_symbol(hc, sync, TIKU_SYMBOL_REFRESH, TIKU_S_PRESSED));
    check_part(w, hc, TIKU_EVENT_POINTER_UP, 2, 2, sync);
    CHECK(!w->core.sync_pressed);

    /* It answers 4 pixels beside itself and 6 above and below. */
    for (int i = 0; i < 4; i++) {
        int off = i & 1, x = i < 2 ? sync.x - 4 - off : sync.x + 9;
        int y = i < 2 ? sync.y + 9 : sync.y + sync.h + 5 + off;

        send_pointer(w, TIKU_EVENT_POINTER_DOWN, x, y);
        CHECK(w->core.sync_pressed == !off);
        send_pointer(w, TIKU_EVENT_POINTER_UP, 2, 2);
    }
}

/**
 * @brief Compare a view with another of the same centre, whose pixels are
 *        @p ratio times closer. Count the pixels that differ from it where
 *        it is known, and in @p known those compared.
 */
static int guess_differs(const uint8_t *map, const uint8_t *from, double ratio,
                         int *known)
{
    int wrong = 0;

    *known = 0;
    for (int y = 0; y < MAP_H; y++) {
        int v = (int)floor((y - MAP_H / 2) * ratio + 0.5) + MAP_H / 2;
        for (int x = 0; x < MAP_W; x++) {
            int u = (int)floor((x - MAP_W / 2) * ratio + 0.5) + MAP_W / 2;

            if (u < 0 || v < 0 || u >= MAP_W || v >= MAP_H) continue;
            if (!(from[v * MAP_W + u] & FL_MAP_KNOWN)) continue;
            *known += 1;
            wrong += (map[y * MAP_W + x] & 15u) != (from[v * MAP_W + u] & 15u);
        }
    }
    return wrong;
}

/** @brief Load tiles of the view until @p most are done. */
static void run_to_tiles(fl_app_t *w, int *t, int most)
{
    for (int i = 0; i < 400 && __builtin_popcount(w->tiles_done) < most; i++) {
        run_ticks(&widget_flights_app, w, t, 1);
    }
    CHECK(__builtin_popcount(w->tiles_done) == most && !w->map_ready);
}

/** @brief Return whether two views have the same map, without the rain. */
static int same_view(const uint8_t *a, const uint8_t *b)
{
    int differ = 0;

    for (int i = 0; i < MAP_W * MAP_H; i++) {
        differ += (a[i] & 15u) != (b[i] & 15u);
    }
    return differ == 0;
}

/** @brief What a press redraws, what a zoom shows, and when it is saved. */
static void test_flights_zoom(void)
{
    static const tiku_rect_t in = { ZOOM_IN_X - 26, ZOOM_Y - 22, 52, 44 };
    static const tiku_rect_t out = { ZOOM_OUT_X - 26, ZOOM_Y - 22, 52, 44 };
    static uint8_t near[MAP_W * MAP_H], far[MAP_W * MAP_H];
    static uint8_t part[MAP_W * MAP_H];
    static const uint8_t empty[MAP_W * MAP_H];
    const tiku_app_descriptor_t *app = &widget_flights_app;
    w_host_t hc;
    tiku_app_services_t svcs;
    char store[512], text[512];
    fl_app_t *w;
    int t, known, total, drawn, tries;

    /* What is known stays, and the rest comes without rain from the pixel
     * at the same place. The count is that of the pixels without either. */
    for (int k = 0; k < 4; k++) {
        static const float ratio[] = { 0.4f, 1.0f, 2.0f, 2.5f };
        int none = 0;

        for (int i = 0; i < MAP_W * MAP_H; i++) {
            near[i] = (uint8_t)(i * 7 % 256) | FL_MAP_KNOWN;
            part[i] = i % 5 == 0 ? 0x5bu : 0u;
        }
        near[MAP_H / 2 * MAP_W + MAP_W / 2] = 0u;
        total = fl_view_scale(near, ratio[k], part);
        known = 0;
        for (int i = 0; i < MAP_W * MAP_H; i++) {
            int u = (int)floor((i % MAP_W - MAP_W / 2) * (double)ratio[k] +
                               0.5) + MAP_W / 2;
            int v = (int)floor((i / MAP_W - MAP_H / 2) * (double)ratio[k] +
                               0.5) + MAP_H / 2;
            int on = u >= 0 && v >= 0 && u < MAP_W && v < MAP_H;
            unsigned want = i % 5 == 0 ? 0x5bu
                                       : on ? near[v * MAP_W + u] & 15u : 0u;

            known += part[i] != want;
            none += (want & FL_MAP_KNOWN) == 0u;
        }
        CHECK(known == 0 && total == none && none > 0);
    }

    /* A press and its end redraw one button, in each theme, in the host's
     * window and in a frame of the widget's own. */
    for (int own = 0; own < 2; own++) {
        map_clear();
        mhttp.tiles = MOCK_TILE_CELLS;
        wh_framed = own;
        w = start_flights("place=28.5,77.1\nrange=10\n", &hc, &svcs, &t);
        run_to_map(w, &t, 900);
        run_ticks(app, w, &t, 200);
        CHECK(fl_rain_drawn(w) && w->table[w->live].count > 0u);
        CHECK((w->core.win.frame != NULL) == own);
        for (int theme = 0; theme < 3; theme++) {
            tiku_theme_set(theme == 0 ? NULL : theme == 1 ? tiku_theme_dark()
                                                          : tiku_theme_mono());
            check_buttons(w, &hc, in, out);
        }
        tiku_theme_set(NULL);
        if (own) break;

        /* A host without redraw_part() draws the window for a press. */
        svcs.redraw_part = NULL;
        hc.px[0] = 0x01020304u;
        drawn = hc.redraws;
        tap_zoom(w, 1);
        CHECK(hc.redraws == drawn + 2 && hc.px[0] != 0x01020304u);
        CHECK(w->range == 2u);
        app->stop(w);
        free(hc.px);
    }

    /* A closer range shows the present map, enlarged, in the first drawing.
     * The settings file has the range 3 s later, and not while a button is
     * held. */
    memcpy(near, w->map, sizeof near);
    read_store("/data/ts/flights", store, sizeof store);
    CHECK(strstr(store, "range=10\n") != NULL);
    drawn = hc.redraws;
    tap_zoom(w, 1);
    CHECK(hc.redraws == drawn + 2 && w->range == 2u && !w->map_ready);
    CHECK(fl_map_drawn(w) && guess_differs(w->map, near, 0.5, &known) == 0);
    CHECK(known == MAP_W * MAP_H);
    CHECK(memcmp(hc.px, w->core.win.frame->px,
                 (size_t)hc.surf.w * (size_t)hc.surf.h * sizeof *hc.px) == 0);
    run_ticks(app, w, &t, 14);
    read_store("/data/ts/flights", text, sizeof text);
    CHECK(strcmp(text, store) == 0);
    run_ticks(app, w, &t, 1);
    read_store("/data/ts/flights", text, sizeof text);
    CHECK(strstr(text, "range=5\n") != NULL);
    tap_zoom(w, 1);
    {
        tiku_event_t ev = { .type = TIKU_EVENT_POINTER_DOWN, .button = 1u,
                            .x = ZOOM_IN_X, .y = ZOOM_Y };
        (void)app->event(w, &ev);
        run_ticks(app, w, &t, 40);
        read_store("/data/ts/flights", store, sizeof store);
        CHECK(strcmp(text, store) == 0);
        ev.type = TIKU_EVENT_DEACTIVATED;
        (void)app->event(w, &ev);
        run_ticks(app, w, &t, 1);
        read_store("/data/ts/flights", store, sizeof store);
        CHECK(strstr(store, "range=2\n") != NULL);
    }

    /* Closing the window saves the range, but not over a newer setting. A
     * setting that arrives after a zoom is followed. */
    tap_zoom(w, 0);
    app->stop(w);
    free(hc.px);
    read_store("/data/ts/flights", store, sizeof store);
    CHECK(strstr(store, "range=5\n") != NULL);
    for (int i = 0; i < 2; i++) {
        w = start_flights("place=28.5,77.1\nrange=10\n", &hc, &svcs, &t);
        tap_zoom(w, 1);
        write_store("/data/ts/flights", "place=10.004,20.004\nrange=25\n");
        if (i == 1) run_ticks(app, w, &t, 2);
        CHECK(w->range == (i == 1 ? 4u : 2u) && w->range_unsaved == (i == 0));
        app->stop(w);
        free(hc.px);
        read_store("/data/ts/flights", store, sizeof store);
        CHECK(strstr(store, "place=10.004,20.004\n") != NULL &&
              strstr(store, "range=25\n") != NULL);
    }

    /* A farther range has the present map in its middle and nothing around
     * it. The tiles are requested one right after the other. */
    map_clear();
    w = open_flights("place=28.5,77.1\nrange=10\n", &hc, &svcs, &t);
    mhttp.aircraft = "{\"ac\":[]}";
    run_to_map(w, &t, 900);
    run_ticks(app, w, &t, 200);
    memcpy(near, w->map, sizeof near);
    tap_zoom(w, 0);
    CHECK(guess_differs(w->map, near, 2.5, &known) == 0);
    CHECK(known > MAP_W * MAP_H * 15 / 100 && known < MAP_W * MAP_H * 17 / 100);
    total = 0;
    for (int i = 0; i < MAP_W * MAP_H; i++) {
        total += (w->map[i] & FL_MAP_KNOWN) != 0u;
    }
    CHECK(total == known && fl_map_drawn(w));
    {
        fl_tiles_t all = fl_view_tiles(&w->view);

        total = all.columns * all.rows;
        CHECK(total >= 6);
    }
    tries = mhttp.tile_tries;
    for (int i = 0; i < 400 && !w->map_ready; i++) {
        uint32_t done = w->tiles_done;

        run_ticks(app, w, &t, 1);
        CHECK(w->tiles_done == done || w->map_ready ||
              (w->core.fetch.id != 0u && w->ask == FL_ASK_TILE));
    }
    CHECK(w->map_ready && mhttp.tile_tries == tries + total);
    CHECK(map_matches(w->map, 28.5, 77.1, 25.0, w->view.zoom, 0u) > 30000);
    run_ticks(app, w, &t, 200);

    /* A view that is left before its last tile goes on where it was, and
     * shows the same meanwhile, also when both zooms come together. */
    tap_range(w, 5u);
    CHECK(guess_differs(w->map, empty, 1.0, &known) == 0 && known == 0);
    for (int turn = 0; turn < 3; turn++) {
        int open;

        run_to_tiles(w, &t, 1 + turn);
        memcpy(part, w->map, sizeof part);
        open = w->core.fetch.id != 0u;
        tries = mhttp.tile_tries - open;
        known = (int)w->tiles_done;
        tap_range(w, 4u);
        CHECK(!mhttp.active && w->map_ready);
        if (turn > 0) run_ticks(app, w, &t, 2);
        CHECK((w->left == NULL) == (turn > 0));
        tap_range(w, 5u);
        CHECK((int)w->tiles_done == known && !w->map_ready);
        CHECK(same_view(w->map, part) && fl_map_drawn(w));
        CHECK(w->packed[5].bytes != NULL && w->packed[5].done == w->tiles_done);
        CHECK((w->maps_unsaved >> 5 & 1u) == 0u && w->png == NULL);
        mhttp.tile_tries = tries;
    }
    {
        fl_tiles_t all = fl_view_tiles(&w->view);
        int from = mhttp.tile_tries, done = __builtin_popcount(w->tiles_done);

        run_to_map(w, &t, 900);
        CHECK(mhttp.tile_tries == from + all.columns * all.rows - done);
    }
    CHECK(map_matches(w->map, 28.5, 77.1, 50.0, w->view.zoom, 0u) > 30000);
    CHECK(w->packed[5].done == FL_WHOLE);
    memcpy(far, w->map, sizeof far);

    /* An old view that lacks some of its new tiles stays whole when it is
     * left. */
    run_ticks(app, w, &t, 20);
    CHECK(w->maps_unsaved == 0u);
    w->packed[5].made -= 31u * 86400u;
    tap_range(w, 4u);
    mhttp.tiles = MOCK_TILE_OTHER;
    tap_range(w, 5u);
    run_to_tiles(w, &t, 2);
    CHECK(!same_view(w->map, far));
    tap_range(w, 4u);
    run_ticks(app, w, &t, 1);
    CHECK(w->left == NULL && w->packed[5].done == FL_WHOLE);
    w->packed[5].made += 31u * 86400u;
    tap_range(w, 5u);
    CHECK(w->map_ready && same_view(w->map, far));
    mhttp.tiles = MOCK_TILE_CELLS;

    /* A view with some tiles only is no source for a closer one. */
    tap_range(w, 6u);
    run_to_tiles(w, &t, 1);
    tap_range(w, 3u);
    run_ticks(app, w, &t, 1);
    CHECK(w->packed[6].bytes && w->packed[6].done != FL_WHOLE);
    CHECK(w->map_ready && same_view(w->map, near));
    for (int i = 4; i <= 5; i++) {
        free(w->packed[i].bytes);
        w->packed[i].bytes = NULL;
        (void)remove(map_file(map_nm[i], 'a'));
    }
    tap_zoom(w, 0);
    CHECK(guess_differs(w->map, near, 2.5, &known) == 0);
    total = 0;
    for (int i = 0; i < MAP_W * MAP_H; i++) {
        total += (w->map[i] & FL_MAP_KNOWN) != 0u;
    }
    CHECK(total == known);
    run_to_map(w, &t, 900);
    tap_zoom(w, 0);
    run_to_map(w, &t, 900);
    CHECK(same_view(w->map, far));

    /* Between two ranges that are kept, the middle comes from the closer one
     * and the rest from the farther one. */
    run_ticks(app, w, &t, 20);
    app->stop(w);
    free(hc.px);
    (void)remove(map_file(25, 'a'));
    w = open_flights("place=28.5,77.1\nrange=10\n", &hc, &svcs, &t);
    mhttp.aircraft = "{\"ac\":[]}";
    run_ticks(app, w, &t, 200);
    CHECK(w->map_ready && same_view(w->map, near) && mhttp.tile_tries == 0);
    tap_zoom(w, 0);
    CHECK(guess_differs(w->map, near, 2.5, &known) == 0);
    CHECK(known > MAP_W * MAP_H * 15 / 100);
    drawn = guess_differs(w->map, far, 0.5, &total);
    CHECK(total == MAP_W * MAP_H && drawn > 0 && drawn < known);

    /* A finished view is written when no zoom is recent, or at the end. */
    CHECK(map_size(25, 'a') == 0);
    w->settled_us = 0;
    run_ticks(app, w, &t, 1);
    w->settled_us = (int64_t)t * 200000LL;
    for (int i = 0; i < 400 && !w->map_ready; i++) {
        w->settled_us = (int64_t)t * 200000LL;
        run_ticks(app, w, &t, 1);
    }
    CHECK(w->map_ready && w->maps_unsaved == 1u << 4 && map_size(25, 'a') == 0);
    memcpy(part, w->map, sizeof part);
    app->stop(w);
    free(hc.px);
    CHECK(map_size(25, 'a') > 1000);
    w = open_flights("place=28.5,77.1\nrange=25\n", &hc, &svcs, &t);
    run_ticks(app, w, &t, 200);
    CHECK(w->map_ready && same_view(w->map, part) && mhttp.tile_tries == 0);
    CHECK(w->maps_unsaved == 0u && !w->range_unsaved);

    /* A place that changes leaves nothing of the views of the last one,
     * finished and not yet written, or left. */
    (void)remove(map_file(50, 'a'));
    tap_zoom(w, 0);
    for (int i = 0; i < 400 && !w->map_ready; i++) {
        w->settled_us = (int64_t)t * 200000LL;
        run_ticks(app, w, &t, 1);
    }
    CHECK(w->maps_unsaved == 1u << 5);
    tap_zoom(w, 0);
    run_to_tiles(w, &t, 1);
    tap_zoom(w, 1);
    CHECK(w->left != NULL && w->left_range == 6u);
    write_store("/data/ts/flights", "place=-33.9,151.2\nrange=10\n");
    run_ticks(app, w, &t, 1);
    CHECK(!fl_map_drawn(w) && w->left == NULL && w->maps_unsaved == 0u);
    for (int i = 0; i < FL_RANGES; i++) CHECK(w->packed[i].bytes == NULL);
    app->stop(w);
    free(hc.px);
    wh_framed = 0;
    map_clear();
    mhttp.tiles = MOCK_TILE_NONE;
}

/** @brief Give a settings file the time that the board's store reports. */
static void clear_time(const char *path)
{
    static const struct timespec none[2] = { { 0, 0 }, { 0, 0 } };

    CHECK(utimensat(AT_FDCWD, wsdk_test_map_path(path), none, 0) == 0);
}

/** @brief Show Telemetry's configured series, which does not move. */
static void select_custom(void *state, const w_host_t *hc)
{
    send_click(&widget_telemetry_app, state, hc->surf.w - 37, 18);
}

/**
 * @brief Every widget with a setting follows a new value of the same length,
 *        with another drawing or another request. The board's store reports
 *        the size of a file and no time.
 */
static void test_settings_followed(void)
{
    static const struct {
        const tiku_app_descriptor_t *app;
        const char *path, *before, *after;
    } cases[] = {
        { &widget_airq_app, "/data/ts/airq", "place=1.5,2.5\n",
          "place=3.5,2.5\n" },
        { &widget_counter_app, "/data/ts/counter", "slots=Tea:2:8\n",
          "slots=Tea:7:8\n" },
        { &widget_dengue_app, "/data/ts/dengue", "postal=119077\n",
          "postal=238801\n" },
        { &widget_flights_app, "/data/ts/flights", "place=10,20\n",
          "place=30,20\n" },
        { &widget_papers_app, "/data/ts/papers", "cats=cs.OS\n",
          "cats=cs.NI\n" },
        { &widget_podcast_app, "/data/ts/podcast",
          "url=https://podcast.example/a.rss\n",
          "url=ftp://a.podcast.example/a.rss\n" },
        { &widget_quakes_app, "/data/ts/quakes", "feed=4.5_day\n",
          "feed=2.5_day\n" },
        { &widget_rates_app, "/data/ts/rates", "pairs=USD EUR\n",
          "pairs=USD JPY\n" },
        { &widget_releases_app, "/data/ts/releases", "repos=acme/sdk\n",
          "repos=acme/abc\n" },
        { &widget_slideshow_app, "/data/ts/slideshow", NULL, NULL },
        { &widget_smarthome_app, "/data/ts/smarthome", "room=Studio\n",
          "room=Lounge\n" },
        { &widget_status_app, "/data/ts/status", "pages=status.beta.example\n",
          "pages=status.zeta.example\n" },
        { &widget_telemetry_app, "/data/ts/telemetry", "samples=1,2,3,4\n",
          "samples=4,3,2,1\n" },
        { &widget_todo_app, "/data/ts/todo", "items=[ ] Call; [ ] Mail\n",
          "items=[ ] Read; [ ] Mail\n" },
        { &widget_worldclock_app, "/data/ts/worldclock", "cities=Delhi:+5\n",
          "cities=Tokyo:+9\n" }
    };

    for (size_t i = 0u; i < sizeof cases / sizeof cases[0]; i++) {
        const tiku_app_descriptor_t *app = cases[i].app;
        char before[256], after[256], url[sizeof mhttp.last_url];
        w_host_t hc;
        tiku_app_services_t svcs;
        void *state = NULL;
        tiku_rgb_t *was;
        size_t bytes;
        int t = 0, follows;

        snprintf(before, sizeof before, "dir=%s/wallpapers\n", test_root);
        snprintf(after, sizeof after, "dir=%s/wallpaperz\n", test_root);
        if (cases[i].before) snprintf(before, sizeof before, "%s", cases[i].before);
        if (cases[i].after) snprintf(after, sizeof after, "%s", cases[i].after);
        CHECK(strlen(before) == strlen(after));
        memset(&mhttp, 0, sizeof mhttp);
        write_store(cases[i].path, before);
        init_host(&hc, &svcs);
        CHECK(app->start(&state, &svcs) == 0 && state != NULL);
        run_ticks(app, state, &t, 100);
        if (app == &widget_telemetry_app) select_custom(state, &hc);

        /* The widget has added nothing to the file but what it keeps, so the
         * new value is put in the place of the old one. */
        {
            char text[512], *at;
            read_store(cases[i].path, text, sizeof text);
            clear_time(cases[i].path);
            run_ticks(app, state, &t, 10);
            wh_redraw(&hc, 1u);
            bytes = (size_t)hc.surf.stride * (size_t)hc.surf.h * sizeof *was;
            was = malloc(bytes);
            CHECK(was != NULL);
            memcpy(was, hc.surf.px, bytes);
            memcpy(url, mhttp.last_url, sizeof url);
            at = strstr(text, before);
            CHECK(at != NULL);
            if (at) memcpy(at, after, strlen(after));
            write_store(cases[i].path, text);
            clear_time(cases[i].path);
        }
        run_ticks(app, state, &t, 10);
        wh_redraw(&hc, 1u);
        follows = memcmp(was, hc.surf.px, bytes) != 0 ||
                  strcmp(url, mhttp.last_url) != 0;
        if (!follows) printf("%s: not followed\n", cases[i].path);
        CHECK(follows);
        app->stop(state);
        free(was);
        free(hc.px);
        (void)remove(wsdk_test_map_path(cases[i].path));
    }
}

/*---------------------------------------------------------------------------*/
/* TEST CASES                                                                */
/*---------------------------------------------------------------------------*/

int main(int argc, char **argv)
{
    const char *preview_dir = (argc == 3 && strcmp(argv[1], "--preview") == 0)
                                  ? argv[2] : NULL;
    char wdir[192], bmp_path[224], cfg_path[224];
    FILE *f;

    snprintf(test_root, sizeof test_root, "/tmp/ts_widgets_XXXXXX");
    CHECK(mkdtemp(test_root) != NULL);

    /* Seed a sample BMP for Slideshow widget. */
    snprintf(wdir, sizeof wdir, "%s/wallpapers", test_root);
    (void)mkdir(wdir, 0755);
    snprintf(bmp_path, sizeof bmp_path, "%s/demo.bmp", wdir);
    write_sample_bmp(bmp_path);
    snprintf(cfg_path, sizeof cfg_path, "%s/slideshow", test_root);
    f = fopen(cfg_path, "wb");
    if (f) {
        fprintf(f, "dir=%s\n", wdir);
        fclose(f);
    }

    test_dengue(preview_dir);
    test_generic_widget(&widget_sketch_app,     "sketch",     0, preview_dir);
    test_generic_widget(&widget_slideshow_app,  "slideshow",  1, preview_dir);
    test_generic_widget(&widget_worldclock_app, "worldclock", 0, preview_dir);
    test_generic_widget(&widget_pomodoro_app,   "pomodoro",   0, preview_dir);
    test_generic_widget(&widget_timer_app,      "timer",      0, preview_dir);
    test_ring(&widget_pomodoro_app, 50, -25, 25 * 60);
    test_ring(&widget_timer_app, -90, 58, 180);
    test_generic_widget(&widget_stopwatch_app,  "stopwatch",  0, preview_dir);
    test_generic_widget(&widget_todo_app,       "todo",       0, preview_dir);
    test_generic_widget(&widget_counter_app,    "counter",    0, preview_dir);
    test_generic_widget(&widget_smarthome_app,  "smarthome",  0, preview_dir);
    test_generic_widget(&widget_media_app,      "media",      0, preview_dir);
    test_generic_widget(&widget_telemetry_app,  "telemetry",  0, preview_dir);
    test_net_helpers();
    test_feed_reader();
    test_rates(preview_dir);
    test_airq(preview_dir);
    test_releases(preview_dir);
    test_status(preview_dir);
    test_papers(preview_dir);
    test_quakes(preview_dir);
    test_podcast(preview_dir);
    test_flights_reader();
    test_flights_geometry();
    test_flights_postcodes();
    test_flights_route_data();
    test_flights_route_legs();
    test_flights(preview_dir);
    test_flights_drawing(preview_dir);
    test_flights_rain_data();
    test_flights_map_data();
    test_flights_rain(preview_dir);
    test_flights_sources(preview_dir);
    test_flights_locality(preview_dir);
    test_flights_map(preview_dir);
    test_flights_zoom();
    test_flights_pinch();
    test_flights_routes(preview_dir);
    test_flights_list(preview_dir);
    test_flights_time_left();
    test_flights_credits(preview_dir);
    test_settings_followed();

    printf("loadable_widgets (20 packages): %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
