# Notices

Each engine is the work of the people below. Its source files keep their own copyright and licence notices, and
each plug-in folder carries its licence texts.

| Engine | By | Source | Licence |
|--------|----|--------|---------|
| CS-1 | twochannels | https://github.com/twochannels/CS-1 | GPL-3.0-only |
| Elixir Kit | dmajka | https://github.com/dmajka/elixir | GPL-3.0-only |
| FM-106 | PatttF | https://github.com/PatttF/fm-106 | GPL-3.0-only |
| FMini-1 | Guilherme Ruppert | https://github.com/ruppert/fmini-1 | GPL-3.0-only |
| Frodhes | Leonardo Mirabal | https://github.com/leonardoMirabal/frodhes | GPL-3.0-only |
| Guru-600 | MarcGoudy | https://github.com/MarcGoudy/guru-600 | GPL-3.0-only |
| Hortator Kit | DEADACTIVE | https://github.com/deadactive/hortator | GPL-3.0-only |
| K-WASUB | Guizmoh | https://github.com/Guizmoh/K-WASUB_Firmware_for_FM1 | GPL-3.0-only |
| K-WASUB Kit | Guizmoh | https://github.com/Guizmoh/K-WASUB_Firmware_for_FM1 | GPL-3.0-only |
| MONO2K | InigoHernandez | https://github.com/InigoHernandez/mono2k | GPL-3.0-only |
| OberVave | zvenson | https://github.com/zvenson/obervave | GPL-3.0-only |
| Prophet | Ellic Studio | https://github.com/keremimo/melodee | GPL-3.0-only |
| S1Vave | AndrewGG88 | https://github.com/AndrewGG88/S1Vave | GPL-3.0-only |
| Aphex | Filliformes | https://github.com/filliformes/aphex-move | MIT |
| Braids | Emilie Gillet, charlesvestal | https://github.com/charlesvestal/schwung-braids | MIT |
| Dexed | Pascal Gauthier, charlesvestal | https://github.com/charlesvestal/schwung-dx7 | GPL-3.0 |
| Hera | jpcima, charlesvestal | https://github.com/charlesvestal/schwung-hera | GPL-3.0 |
| Plaits | Emilie Gillet, Justin Joe | https://github.com/j3threejay/move-anything-plaits | MIT |
| Tenebrae | legsmechanical | https://github.com/legsmechanical/schwung-tenebrae | MIT |
| DRUM-X | Juan Ignacio Antonucci | https://github.com/juanjiant-bit/JIANT | GPL-3.0-only |
| Sophie | Matt Estela | https://github.com/mattestela/sophie | MIT |
| Amino | klaine | https://github.com/klaine/amino | MIT |
| Fizzik | Vincent Fillion | https://github.com/filliformes/fizzik-move | MIT |
| KrautDrums | Vincent Fillion | https://github.com/filliformes/krautdrums-move | MIT |
| Weird Dreams | Vincent Fillion | https://github.com/filliformes/weird-dreams-move | MIT |
| Chordism | charlesvestal | https://github.com/charlesvestal/schwung-chordism | MIT |
| HUSH ONE | charlesvestal | https://github.com/charlesvestal/schwung-hush1 | MIT |
| Simian | legsmechanical | https://github.com/legsmechanical/schwung-simian | MIT |

The FM-1 engines also carry code by Leo Kuroshita (Hügelton Instruments) and Kerem Kilic (Ellic Studio), named in
their files.

## Parts this repository builds with

- Open MPC VST2 wrapper and Schwung adapter: open-mpc/mpc-vst-plugins contributors, MIT
  (`Open-MPC-MIT-LICENSE.txt` in each plug-in folder).
- Schwung plug-in API headers: MIT (`Schwung-API-MIT-LICENSE.txt`).
- sample-plugin-sdk (`third_party/sample-plugin-sdk`): Kerem Kilic, MIT.
- The FM-1 engine adapters (`ports/common`), the per-engine build steps (`tools/compile_*.py`) and the sculpture
  designs that `src/sculptures.h` ports to C come from `upstream/rhythmer-os`, AGPL-3.0-only; their files keep
  their notices.

## This repository

`src/`, `tools/` and `config/` here: Kerem Kilic (Ellic Studio), AGPL-3.0-only (`LICENSE`).
