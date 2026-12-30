# nsmb2-switch

An unofficial native Nintendo Switch port of *New Super Mario Bros. 2*, built with [starboard-recomp](https://github.com/starboard-nx/starboard-recomp) and [starboard-ctr](https://github.com/starboard-nx/starboard-ctr).

> [!IMPORTANT]
> **No game files are included.** You must supply a decrypted copy of your own legally dumped game:
> - **Europe** v0 (`CTR-P-ABEP`, `000400000007AF00`) / **Special Edition** v0.1.0 (`CTR-P-BMAP`, `0004000000137F00`)
> - **North America** v0 (`CTR-P-ABEE`, `000400000007AE00`) / **Gold Edition** v0 (`CTR-P-BMAE`, `0004000000137E00`)
> - **Japan** v0 (`CTR-P-ABEJ`, `000400000007AD00`) / **Gold Edition** v0 (`CTR-P-BMAJ`, `0004000000137D00`)
> - **Korea** v0 (`CTR-P-ABEK`, `00040000000B8900`) / **Gold Edition** v0 (`CTR-P-BMAK`, `0004000000143300`)
> - **Taiwan** v0 (`CTR-P-ABEW`, `00040000000B8A00`) / **Gold Edition** v0 (`CTR-P-BMAW`, `0004000000143400`)
>
> Accepted formats: `.3ds`, `.cci`, `.cia`, `.cxi`, or an extracted folder. Encrypted dumps are rejected.

## Features

| | |
| --- | --- |
| **Performance** | Locked native 60 FPS at 1080p docked (`4.5x`) and 720p handheld (`3x`) on stock clocks via `deko3d`, low input latency, and fast loading |
| **Visuals** | True full-bleed 16:9 widescreen across 2.5D courses and 3D World Maps, 2x MSAA, 8x anisotropic filtering, 4x texture and UI upscaling, and Hide HUD |
| **2-Player Co-op** | Local 2-player Mario & Luigi couch co-op on one Switch (Pro Controllers, Dual Joy-Con, or sideways Joy-Con), with Dynamic zoom-out / Classic camera and toggleable Player Collision |
| **Single-Screen UI** | Compact *New Super Mario Bros. U Deluxe*-style single-screen HUD, floating World Map strip (`-` or tap it for the full map), native Pause menus, and full Coin Rush support |
| **Controls** | Joy-Con and Pro Controller with custom button mapping, handheld touchscreen, tuned HD Rumble, and Hold `+` intro cutscene skip |
| **Extras** | Instant save states (`L3 + L` / `L3 + R`), NSO-style Rewind, optional QoL toggles (Always Return to Map, Always Save on World Map, Autosave), [Azahar](https://github.com/azahar-emu/azahar)/Citra HD texture packs (`textures/`), LayeredFS mods (`mods/`), cheats (`cheats/`), and in-game settings & updater (**Hold L3 + R3**) |

## What you need

- A modded Nintendo Switch running **[Atmosphère](https://github.com/Atmosphere-NX/Atmosphere)** and the **[Homebrew Menu](https://github.com/switchbrew/nx-hbmenu)**
- A **decrypted** dump of your own copy of *New Super Mario Bros. 2* ([dumping guide](https://3ds.hacks.guide/dumping-titles-and-game-cartridges.html))
- A Windows, macOS, or Linux computer

## Installation

1. **Download and extract**
   - Grab the latest archive for your OS from [Releases](https://github.com/starboard-nx/nsmb2-switch/releases/latest) and extract it to a folder.

2. **Run `nsmb2-switch-setup`**
   - Place your decrypted `.3ds`, `.cci`, `.cia`, or `.cxi` file in that folder and run `nsmb2-switch-setup` (or drag your dump onto it).

3. **Copy to your SD card**
   - Copy the generated `sd/switch` folder to the root of your Switch SD card and merge it with your existing `switch` folder.

4. **Launch with title override**
   - Hold **R** while starting any installed Switch game to open the Homebrew Menu with full RAM, then launch **New Super Mario Bros. 2**.
   - Do not launch from the **Album** (applet mode), as the port requires full memory.

> [!NOTE]
> On first run, your OS may warn that `nsmb2-switch-setup` is unsigned:
> - **Windows:** click **More info**, then **Run anyway**.
> - **macOS:** open **System Settings > Privacy & Security** and click **Open Anyway**.

## Controls

| Input | Action |
| --- | --- |
| **A / B** | Jump |
| **X / Y** | Run / Fire |
| **L / R / ZL / ZR** | Spin / Ground Pound / Shoulders |
| **Plus (`+`)** | Pause menu (or hold **+** to skip the opening cutscene) |
| **Minus (`-`)** or tap map strip | Open the full World Map overlay (or drop your Reserve Item inside a course) |
| **L3 + L / L3 + R** | Quick Save / Quick Load (when enabled in **Save States**) |
| **Hold L3 + R3** | Open the Starboard Settings menu (Display, Controls, Co-op, Gameplay, Audio, Cheats, Save States, and System) |

## SD card layout

When installation is done, your SD card should look like this:

```text
sdmc:/
└── switch/
    └── nsmb2/
        ├── nsmb2.nro
        ├── resources.o2r
        ├── version.txt
        ├── boot-status.txt
        ├── config/
        ├── cheats/
        ├── mods/
        ├── textures/
        ├── game/
        │   ├── nsmb2_native_process_manifest.json
        │   ├── nsmb2_title_aot.so
        │   ├── code.bin
        │   ├── exheader.bin
        │   ├── icon.jpg
        │   └── romfs.bin
        ├── savedata/
        ├── savestates/
        ├── shadercache/
        └── logs/
```

## Updating

Hold **L3 + R3** in-game and select **Update game** to download and install the latest `nsmb2.nro` directly on the Switch. Your saves, settings, shader cache, and compiled game module are kept.

## Troubleshooting

- **Exits right after launching:** open the Homebrew Menu using title override (hold **R** while starting a game), not the Album.
- **Setup says the dump is encrypted:** decrypt your dump with [GodMode9](https://github.com/d0k3/GodMode9) following the [3DS dumping guide](https://3ds.hacks.guide/dumping-titles-and-game-cartridges.html).
- **First launch takes a moment:** PC setup precompiles Switch shaders into `shadercache/` automatically (keep the `tools/` folder next to `nsmb2-switch-setup`). If that step was skipped or the cache was cleared, the Switch compiles them once on first launch and resumes if you close early.
- **Black screen or graphics issues:** create `sdmc:/switch/nsmb2/config/renderer` containing `opengl` to fall back from [`deko3d`](https://github.com/devkitPro/deko3d), and open an issue with `sdmc:/switch/nsmb2/logs/` and `sdmc:/switch/nsmb2/boot-status.txt`.

<details>
<summary>Building from source</summary>

Needs [Podman](https://podman.io) or [Docker](https://www.docker.com), and [Rust](https://rustup.rs). See the [starboard-ctr kit README](https://github.com/starboard-nx/starboard-ctr/blob/main/kit/README.md) for options.

```bash
git clone --recursive https://github.com/starboard-nx/nsmb2-switch.git
cd nsmb2-switch
kit/build.sh "/path/to/your-game.3ds"
```

On Windows with Docker Desktop, run `kit\build.cmd "C:\path\to\your-game.3ds"` or drag your dump onto `kit\build.cmd`.

</details>

---

> [!NOTE]
> Developed with assistance from Claude and Gemini.

Licensed under [GPL-3.0-or-later](LICENSE). See [LICENSES/README.md](LICENSES/README.md) for third-party notices and [SOURCE_OFFER.md](SOURCE_OFFER.md) for corresponding source. Not affiliated with Nintendo.
