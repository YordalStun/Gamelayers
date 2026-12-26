# Lobby Tapes logo concepts

Four concepts, none chosen yet: **mixtape**, **layers**, **play**, **player-two**.

| Folder / file | What it is |
|---|---|
| `svg/<name>.svg` | Full logo (text is outlined, no font needed) |
| `svg/<name>-icon.svg` | Small mark, drawn for 16 to 64 px |
| `svg/<name>-wordmark.svg` | Name only, takes the current text colour |
| `svg/<name>-label.svg` | Label artwork used as the Blender texture |
| `renders/` | Blender stills |
| `animations/<name>-loop.mp4` | Turning reels, seamless, for the render screen |
| `animations/drop, bop, flip, mash.mp4` | Animations with sound |
| `sounds/` | Sound effects, synthesised by `sounds.py` |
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

Lettering: Permanent Marker (Apache 2.0), Unbounded, Shrikhand and Rubik Mono One (SIL OFL).
