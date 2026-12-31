# TikuSurface widgets

[TikuSurface](https://github.com/tikuos/tikuSurface) pins this repository
at `packages/widgets`. Each widget builds into its own `.tsp` package.
For example, [counter](counter/) contains `counter.c`, `counter.manifest`
and the `widget.prefs` resource that describes its settings.

## Build

Set `SDK` to the package SDK archive exported by the target firmware.
Use Python 3 with pyelftools and the matching Espressif RISC-V compiler.
From this directory, build one widget with

```sh
python3 package_widgets.py --sdk "$SDK" --widget counter --output-dir build
```

The output is `build/counter.tsp`. Repeat `--widget` to select several
widgets. Omit it to build every directory with a matching manifest.
To check each module against the linked firmware, set `FIRMWARE` to
the path of `native.elf` and run

```sh
python3 package_widgets.py --sdk "$SDK" --firmware "$FIRMWARE" --output-dir build
```

## Widget sources

| Directory | Widget |
| --- | --- |
| [airq](airq/) | Air & UV |
| [counter](counter/) | Counter |
| [dengue](dengue/) | Dengue |
| [flights](flights/) | Flights |
| [media](media/) | Media |
| [papers](papers/) | Papers |
| [podcast](podcast/) | Podcast |
| [pomodoro](pomodoro/) | Pomodoro |
| [quakes](quakes/) | Quakes |
| [rates](rates/) | Rates |
| [releases](releases/) | Releases |
| [sketch](sketch/) | Sketch |
| [slideshow](slideshow/) | Slideshow |
| [smarthome](smarthome/) | Smart Home |
| [status](status/) | Status |
| [stopwatch](stopwatch/) | Stopwatch |
| [telemetry](telemetry/) | Telemetry |
| [timer](timer/) | Timer |
| [todo](todo/) | To Do |
| [worldclock](worldclock/) | World Clock |

## Network widgets

Eight widgets read public services over HTTPS. Each keeps one setting in
its file under `/data/ts/`, which Settings edits.

| Widget | Setting | Service |
| --- | --- | --- |
| Air & UV | `place`: a name, or `latitude,longitude` in degrees | Open-Meteo geocoding, air quality and forecast |
| Flights | `place`: as for Air & UV, or a postcode and its country, then optionally `;` and a source | Open-Meteo geocoding or Nominatim, OpenStreetMap, RainViewer, adsb.lol for the routes, and adsb.lol, adsb.fi or a receiver |
| Papers | `cats`: up to four arXiv categories | arXiv query interface |
| Podcast | `url`: the address of an RSS feed | that feed |
| Quakes | `feed`: the name of a summary feed, such as `4.5_day` | US Geological Survey earthquake feeds |
| Rates | `pairs`: the base currency, then up to six to price in it | European Central Bank daily reference rates |
| Releases | `repos`: up to six `owner/name` repositories | GitHub release feeds |
| Status | `pages`: up to six hosts that serve `/history.atom` | incident history of pages hosted on Statuspage |

The button at the right of a widget's title, a circle that ends in an arrow, is
Sync: the widget requests its data at once.

[widget_net.h](widget_net.h) runs a widget's request and sets the time of
its next attempt. The firmware runs one widget request at a time, and a
request started later replaces the one in progress. A widget whose request
was replaced starts it again after 4 to 25 schedule units of 1.05 s, a wait
that differs per widget and doubles with each repeat up to four times.
[widget_feed.h](widget_feed.h) reads the leading entries of an Atom or RSS
feed as its bytes arrive, and the widget ends the request once it has its
rows. [widget_feedlist.h](widget_feedlist.h) is the list that Papers,
Podcast, Quakes, Releases and Status share: each supplies its feed
addresses and draws a row. Releases takes an entry where its release notes
start, so the notes are not downloaded. Status passes over maintenance that
is announced and has not started. The firmware asks each service for an
uncompressed reply and gives a request 20 s.

### Flights

Flights is a map of the airborne aircraft around a place, with north up. The
place is at the centre of the largest ring, whose radius is the chosen range:
1, 2, 5, 10, 25, 50 or 100 nautical miles. The buttons + and - choose a
closer and a farther one, as does a pinch of two fingers on the map: the map
follows them around the place, and takes the nearest range when they lift. If
they moved apart or together by a fifth, that is another range than before. A
double tap on the map is one range closer. The map is wider than the ring and
shows the aircraft out to its edges. Marks point along the reported track and move
between refreshes at the reported speed, for at most 300 s. A mark's colour
gives the altitude; the squawk codes 7500, 7600 and 7700 are red. The Mono
theme has four greys for the altitude, darkest below 5,000 feet, and does
not mark those codes. The lines at the right describe the aircraft that was
tapped, or the nearest one: its airline, the cities that it flies from and
to, its type and registration, and its position, altitude and speed.

The button at the lower right of the map, an i in a circle, lists the sources
of the map, the aircraft, the routes, the rain and the place. The list closes
at the next tap on the map, or after 15 seconds.

The button beside Sync, two arrows that point outward, gives the widget a window
of 990 by 500 pixels in the middle of the screen. Its arrows then point inward,
and it gives the widget its size and place back. A desktop without that
much room leaves it as it is, and the widget says so. The expanded window
lists the aircraft on the map: those with an airline's callsign and then the
others, each nearest first. A row has the callsign, the airline, the type, the
cities, the altitude, and the distance and direction from the place. A drag
scrolls the list, and a tap on a row or on the map chooses an aircraft in both.
The order changes when the aircraft are read again or the range changes.

A row also tells what the flight is doing: an emergency code, that it just
took off, the time left to its destination, or whether it climbs, descends or
is level. The time left is an estimate. It takes the straight line to the
destination at the reported speed, at 450 knots or more for a flight below
28,000 feet with over 200 nautical miles to go, and at least a minute for
each 1,500 feet of altitude. The sources have no timetables, so the list does
not say whether a flight is late.

The ground is a street map from
[OpenStreetMap](https://www.openstreetmap.org/copyright), in eight colours
that follow the theme. Over it lies the rain radar of
[RainViewer](https://www.rainviewer.com/), in four strengths from 15, 25, 35
and 45 dBZ. The line above their key gives the age of the frame; a frame is
drawn for an hour after its time. RainViewer needs no key and offers its
interface for personal and educational use. The widget requests no rain and
no map for a place more than 80 degrees north or south.

The place is one of

| `place` | Search | Range at first |
| --- | --- | --- |
| `Singapore` | the name, with [Open-Meteo](https://open-meteo.com/) | 50 nautical miles |
| `110037, India` | the postcode, with [Nominatim](https://nominatim.org/) | 5 nautical miles |
| `1.3521, 103.8198` | none | 50 nautical miles |

A postcode needs its country, as a name or a two-letter code: `TW6 1EW, UK`.
The text before the first comma is a postcode if it has a digit, at most ten
characters and no word of three letters. The search receives the postcode and
the country as they were entered, and the widget keeps the result in its
settings file.

The public Nominatim service runs on donated servers, and its
[usage policy](https://operations.osmfoundation.org/policies/nominatim/)
applies to every device that uses it. The widget searches once for a
postcode. After a reply without a result, or a refusal, it searches again
when Sync is pressed or the setting changes. After an error of the server or
the network it waits 1 to 16 minutes. The list of the sources
credits [OpenStreetMap](https://www.openstreetmap.org/copyright), whose data
is under the ODbL 1.0. A second `;` in the setting gives the address of
another Nominatim service: `110037, India;; https://192.0.2.10/search`.

The map comes in tiles of 256 by 256 pixels. One view of a place at one range
takes 2 to 12 of them, which the widget requests one after another, the
middle one first. The server's
[usage policy](https://operations.osmfoundation.org/policies/tiles/) asks
for a credit on the map and for tiles that are kept for at least 7 days. The
widget credits OpenStreetMap at the lower right of the map for five seconds
after a window has its first map, and then in the list of the sources, as the
[attribution guidelines](https://osmfoundation.org/wiki/Licence/Attribution_Guidelines)
allow.

After + or - the map shows at once what the widget has of the new view: the
view as it was kept, or the last one enlarged or reduced, with the kept view
of a farther range around it. The requests start 0.6 seconds after the last
press, and each tile replaces its part of the view as it arrives. A view
that is left before its last tile goes on from there when its range is
chosen again.

The widget keeps the views in memory while its window is open and the
finished ones in `/data/ts`, and requests them again after 30 days. It
writes a finished view and the chosen range no earlier than 3 seconds after
the last press, or when the window closes. [flights_map.h](flights/flights_map.h)
packs a view into 10 to 32 KB; the oldest views are removed from the store
when all of them exceed 48 KB. The numbers of the tiles tell the server which
area is shown. After a refusal the widget requests no tile until Sync is
pressed, the setting changes or the window opens again. A third `;` in the
setting gives the address of another tile server, or `off` for no map:
`Singapore;;; off`.

The part after the first `;` chooses the source of the aircraft:

| `place` | Source | Refresh |
| --- | --- | --- |
| `Singapore` or `Singapore; adsb.lol` | [adsb.lol](https://www.adsb.lol/), data under the ODbL 1.0 | 189 s |
| `Singapore; adsb.fi` | [adsb.fi](https://adsb.fi/), for personal, non-commercial use | 31 s |
| `Singapore; http://192.0.2.10/data/aircraft.json` | a readsb or dump1090-fa receiver at that address | 10 s |

adsb.lol accepts 500 requests a day from one address without a key; the
widget makes 457 a day, one more for each press of Sync and for each change
to a range that is not loaded. After a refusal with status 429 it waits
16 minutes. The request carries the place rounded to 0.01 degree and the
distance to the corners of the map, with a margin for the aircraft that
arrive before the next refresh. [flights.h](flights/flights.h) reads the
reply as it arrives and keeps the 256 nearest aircraft.

The airline is the one whose ICAO code begins the callsign, from a table of
the 600 airlines with the most routes. The cities come from the
[standing data](https://github.com/vradarserver/standing-data) of Virtual
Radar Server, CC0 1.0, which adsb.lol serves as one file for each callsign.
The widget requests the file of the aircraft that is described, with its
callsign and no place, and keeps the last 64 routes for an hour. While the
list is shown it also requests those of 56 rows, one after another, from the
first row in sight. A route with
more than two airports is shown as the part that fits the aircraft's
position and track. The line says "Route unknown" for a flight without a file
and for one whose position is too far from its route. A callsign without an
airline's code, as private aircraft have, has no route.
[flights_route.h](flights/flights_route.h) reads the file, and
[flights_airlines.h](flights/flights_airlines.h) holds the table.

The widget reads RainViewer's list of frames every 5 minutes. It requests an
image of 256 by 256 pixels for each new frame, every 10 minutes, and when a
range needs another scale; that request carries the same rounded place.
[flights_rain.h](flights/flights_rain.h) turns the image's colours back into
echo strengths and samples them at the scale of the map.

## Add a widget

1. Create a directory named after the widget. Give its main C file and
   manifest the same base name as the directory.
2. Give the manifest a unique ID. Keep helper C files in the same
   directory. The builder compiles them with the main file and adds
   `widget.prefs` to the package when present.
3. Add a host case to [the widget suite](tests/test_loadable_widgets.c).
   Run `make test` from the parent TikuSurface checkout.

[widget_sdk_util.h](widget_sdk_util.h) holds shared drawing and input
helpers. TikuSurface owns the widget host, settings UI, session storage
and bundled widgets. Installable applications live in
[TikuSurface-apps](https://github.com/tikuos/TikuSurface-apps).
