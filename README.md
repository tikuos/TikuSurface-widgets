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

Seven widgets read public services over HTTPS. Each keeps one setting in
its file under `/data/ts/`, which Settings edits.

| Widget | Setting | Service |
| --- | --- | --- |
| Air & UV | `place`: a name, or `latitude,longitude` in degrees | Open-Meteo geocoding, air quality and forecast |
| Papers | `cats`: up to four arXiv categories | arXiv query interface |
| Podcast | `url`: the address of an RSS feed | that feed |
| Quakes | `feed`: the name of a summary feed, such as `4.5_day` | US Geological Survey earthquake feeds |
| Rates | `pairs`: the base currency, then up to six to price in it | European Central Bank daily reference rates |
| Releases | `repos`: up to six `owner/name` repositories | GitHub release feeds |
| Status | `pages`: up to six hosts that serve `/history.atom` | incident history of pages hosted on Statuspage |

[widget_net.h](widget_net.h) runs a widget's request and sets the time of
its next attempt. The firmware runs one widget request at a time, and a
request started later replaces the one in progress. A widget whose request
was replaced starts it again after 4 to 22 schedule units of 1.05 s, a wait
that differs per widget and doubles with each repeat up to four times.
[widget_feed.h](widget_feed.h) reads the leading entries of an Atom or RSS
feed as its bytes arrive, and the widget ends the request once it has its
rows. [widget_feedlist.h](widget_feedlist.h) is the list that Papers,
Podcast, Quakes, Releases and Status share: each supplies its feed
addresses and draws a row. Releases takes an entry where its release notes
start, so the notes are not downloaded. Status passes over maintenance that
is announced and has not started. The firmware asks each service for an
uncompressed reply and gives a request 20 s.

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
