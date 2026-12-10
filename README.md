# Melodee Sample Engines

Synth and drum engines from the FM-1, Ableton Move (Schwung) and MPC open-source communities, built as MPC VST2
plug-ins for [Melodee Sample](https://github.com/keremimo/melodee-sample). Each engine has its own page in Melodee:
the preset's name, a sculpture that moves with what the engine plays, and the three parameters **K1**–**K3** turn.

Who made each engine: [NOTICE.md](NOTICE.md).

## Engines

27 plug-ins: Amino, Aphex, Braids, Chordism, CS-1, Dexed, DRUM-X, Elixir Kit, FM-106, FMini-1, Fizzik, Guru-600,
Hera, Hortator Kit, HUSH ONE, K-WASUB, K-WASUB Kit, KrautDrums, MONO2K, OberVave, Plaits, Prophet, S1Vave, Simian,
Sophie, Tenebrae, Weird Dreams. The drum engines (DRUM-X, Elixir Kit, Hortator Kit, K-WASUB Kit, Sophie) carry their
voice map, so a PLUGIN track on them plays its pads as Drums.

Not built yet: Frodhes (made with inMusic's MPC SDK, not the Open MPC wrapper: its page needs its own glue).

## The page

| Control | Does |
|---------|------|
| Encoder | the preset before or after (engines with presets) |
| **−** / **+** | the three parameters before or after |
| Encoder push | the next three parameters |

A host without plug-in screens (the stock MPC app) runs the engines as ordinary plug-ins, without the page.

## Install

Copy the folders in `build/mpc/Plugins/` to `Melodee/Plugins/` on the card.

## Build

macOS or Linux, Python 3 and [zig](https://ziglang.org) (the cross compiler; no Docker):

```sh
git clone --recursive https://github.com/keremimo/melodee-sample-engines.git
cd melodee-sample-engines
tools/build.py                # every engine, for the MPC Sample: build/mpc/Plugins/
tools/build.py obervave dexed # some engines
```

The engine sources and their build steps come from the pinned `upstream/rhythmer-os` submodule. They are copied
to `build/` and run there; the submodule stays as it is. Move engines are the authors' own release archives,
fetched once and checked against their pinned SHA-256.

## See a page without an MPC

```sh
tools/build.py --host obervave
make -C third_party/sample-plugin-sdk build/libsample_host.a
c++ -std=c++17 -O2 -Ithird_party/sample-plugin-sdk/include -Ithird_party/sample-plugin-sdk/host/include \
    -Ithird_party/sample-plugin-sdk/tools/preview tools/engine_preview.cpp \
    third_party/sample-plugin-sdk/build/libsample_host.a -o build/engine-preview
build/engine-preview "$PWD/build/host/Plugins/OberVave/obervave.so" out 0 48 55 60 64
```

`out/` then holds one PNG every 100 ms while the chord plays and after it is let go. Aphex, Braids, Dexed, Hera and
Plaits ship as their authors' Linux libraries, so `--host` does not build those five.

Every sculpture on its own, without an engine:

```sh
cc -O2 -Isrc tools/sculpt_sheet.c -lz -lm -o build/sculpt-sheet && mkdir -p out && build/sculpt-sheet out
```

## Licence

AGPL-3.0-only ([LICENSE](LICENSE)). Each engine keeps its own licence (GPL-3.0 or MIT), in its plug-in folder.

## Release zip

    python3 tools/build.py && python3 tools/package.py v0.1.0

`dist/melodee-sample-engines-v0.1.0-mpc-sample.zip` holds one folder, `Melodee Sample Engines`, with all 27
plug-ins. Upload it on Melodee's web page (http://melodee.local, Plug-ins), or unzip it into `Melodee/Plugins` on
the card.
