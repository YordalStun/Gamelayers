# Lobby Tapes logo concepts

Four concepts, none chosen yet: **mixtape**, **layers**, **play**, **player-two**.

| Folder / file | What it is |
|---|---|
| `svg/<name>.svg` | Full logo (text is outlined, no font needed) |
| `svg/<name>-icon.svg` | Small mark, drawn for 16 to 64 px |
| `svg/<name>-wordmark.svg` | Name only, takes the current text colour |
| `svg/<name>-label.svg` | Label artwork used as the Blender texture |
| `renders/` | Blender stills |
| `animations/<name>-loop.mp4` | Turning reels, seamless, silent, for the render screen |
| `animations/drop, bop, flip, mash-<style>.mp4` | The animations, in three sound styles |
| `animations/forest-<style>.mp4` | The tape flying into the forest scene of the welcome screen |
| `sounds/<style>-*.flac` | The sounds on their own. `reels-loop` and `bop-loop` repeat without a gap |
| `<name>.blend` | Blender scene with the label packed in |

## Rebuild

`logos.py` holds the sizes and colours. It writes the SVGs, and `tape3d.py` reads the same numbers to model the tape, so the flat logo and the 3D tape stay in step.

```bash
python3 logos.py <folder with the .woff2 fonts> svg
```

```bash
python3 tape3d.py mixtape label.png out.png
```

`label.png` is `svg/<name>-label.svg` exported at 2000 x 1280. Add `--frames 20 --shot screen` for the reel loop, or `--act drop` (also `bop`, `flip`, `mash`) for an animation. Needs Blender 5.x or `pip install bpy`.

## In the forest scene, or any other Blender file

`tape_into.py` puts a tape in an existing `.blend` and never changes the original. For the welcome screen, build `forest.blend` first (`docs/mockups/forest`, `dl.py` then `build.py`) and run this from that folder:

```bash
python3 tape_into.py forest.blend mixtape --forest --play --window --exposure 1 --frames out/f-
```

`--window` draws the forest once (`plate.png`) and then only the part around the tape: about 5 times faster. Put the frames over the plate afterwards. `--save new.blend` saves a copy with the tape in it, to open in Blender.

## Sounds

`sounds.py` makes three styles, none chosen yet:

- **deck:** real recordings of cassette decks and tapes, from [BigSoundBank](https://bigsoundbank.com) (CC0): 0565, 0566, 0568, 0570, 0571, 1797, 2690, as `<number>.wav` in 48 kHz.
- **glow:** same instruments (`synth.py`) and brightness as the start sound that was picked.
- **keys:** soft electric piano.

Lettering: Permanent Marker (Apache 2.0), Unbounded, Shrikhand and Rubik Mono One (SIL OFL).

## In the app (draft, not approved)

Board: https://claude.ai/artifact/EQGVtUtHbA5e5RBEx2kEv2

`app/mark.py` draws the tape in three sizes (`app/svg/`), `app/lobbytapes.ico` is the program icon. All plain shapes, so `draw_mark()` in `client/src/ui/gfx.cpp` can draw them.

| Place | Code | New |
|---|---|---|
| Top of the window | `library.cpp` `paint_header` | medium tape, name in marker lettering, reels turn while recording |
| Empty library | `library.cpp` `paint_home` | large tape |
| Play on a video, play under it | `library.cpp` | `play.svg`: a plain triangle, not a tape |
| Settings, Connect with your crew | `settings.cpp`, `crew_join.cpp` | medium tape |
| In-game badge | `overlay.cpp` | medium tape |
| Tray, title bar, taskbar, installer, server | `make_tray_icon`, `make_app_icon`, `lobbytapes.ico` | small tape |
| Splash of the app and the small setup | `splash.cpp` | the tape drops in and winds from reel to reel; tangled when it can't get online |

The splash cut from the film is `app/splash-film.mp4` (880x560, made by `drop/splash.py`). It needs video, so only the app itself can use it: the small setup program gets the drawn one.
The finished opening is put together by `drop/filmhd.py`. `drop/pc/` is the folder that renders it in 4K on a gaming PC.
