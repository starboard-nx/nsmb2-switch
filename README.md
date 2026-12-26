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
| **Performance** | Locked native 60 FPS at 1080p docked (`4.5x`) and 720p handheld (`3x`) via `deko3d`, low input latency, and fast loading |
| **Visuals** | True full-bleed 16:9 widescreen across both 2.5D courses and 3D World Maps, optional 3D-only FXAA, and Hide HUD |
| **Single-Screen UI** | Compact Switch-proportioned *NSMBUD*-style single-screen HUD (Lives, Coins, Star Coins, Reserve Item, Timer, and World Map overview card), cropped Pause modal, and automatic interactive overlays for File Select and menus |
| **Controls** | Joy-Con and Pro Controller with custom button mapping (`ZL`/`ZR` mapped to shoulders), handheld touchscreen, and Switch Mii integration |
| **Extras** | Instant save states (`L3 + L` / `L3 + R`), [Azahar](https://github.com/azahar-emu/azahar)/Citra HD texture packs (`textures/`), LayeredFS mods (`mods/`), cheats (`cheats/`), and in-game settings (**Hold L3 + R3**) |

## Controls

| Input | Action |
| --- | --- |
| **A / B** | Jump |
| **X / Y** | Run / Fire |
| **L / R / ZL / ZR** | Spin / Ground Pound / Shoulders |
| **Plus (`+`) / Minus (`-`)** | Pause / Course & World Map overlay |
| **L3 + L / L3 + R** | Quick Save / Quick Load (when enabled in **Save States**) |
| **Hold L3 + R3** | Open the Starboard Settings menu |

## Building from source

Needs [Podman](https://podman.io) or [Docker](https://www.docker.com), and [Rust](https://rustup.rs). See the [starboard-ctr kit README](https://github.com/starboard-nx/starboard-ctr/blob/main/kit/README.md) for options.

```bash
git clone --recursive https://github.com/starboard-nx/nsmb2-switch.git
cd nsmb2-switch
kit/build.sh "/path/to/your-game.3ds"
```

---

> [!NOTE]
> Developed with assistance from Claude and Gemini.

Licensed under [GPL-3.0-or-later](LICENSE). See [LICENSES/README.md](LICENSES/README.md) for third-party notices and [SOURCE_OFFER.md](SOURCE_OFFER.md) for corresponding source. Not affiliated with Nintendo.
