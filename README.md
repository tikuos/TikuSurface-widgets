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
| [counter](counter/) | Counter |
| [dengue](dengue/) | Dengue |
| [media](media/) | Media |
| [pomodoro](pomodoro/) | Pomodoro |
| [sketch](sketch/) | Sketch |
| [slideshow](slideshow/) | Slideshow |
| [smarthome](smarthome/) | Smart Home |
| [stopwatch](stopwatch/) | Stopwatch |
| [telemetry](telemetry/) | Telemetry |
| [timer](timer/) | Timer |
| [todo](todo/) | To Do |
| [worldclock](worldclock/) | World Clock |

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
