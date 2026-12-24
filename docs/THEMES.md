# Theme packs

A theme is a folder in `themes/`. The app reads the list from GitHub, so a new or better theme shows up without an app update.

## What's in a folder

| File | What it is |
| --- | --- |
| `theme.json` | Name, one short line, version, the oldest build that can show it, and its colours |
| `library.jpg` | The picture on its card, and the background of the Library until the video is there. **The one file every theme needs** |
| `library.mp4` | The Library's moving background |
| `game`, `match`, `crew`, `settings` (`.jpg` and `.mp4`) | The other pages. A page without its own files shows the Library's |

Pictures: 1280 x 720 JPG. Videos: 1600 x 900, HEVC, 24 or 30 pictures a second, no sound, ends where it begins. Try to stay under about 20 MB for a whole theme: everything stays in the project's history for good.

Colours (`"#rrggbb"`): `night` (behind everything), `panel` and `panel2` (boxes), `text`, `muted`, `accent` and `accent2`, `from` and `to` (the big buttons), `edge`, `well` (sunken parts), `notch`. One that's left out is the app's own.

## Adding or changing one

1. Put the files in `themes/<name>/`. The name is small letters, numbers and dashes.
2. Raise `version` in its `theme.json`.
3. Run `tools/make-theme-index.py`. It checks everything and writes `themes/index.json`, with the size and fingerprint of every file.
4. Push. Apps see it within six hours, or when they're started again. Only files that changed are fetched.

Forest stays first in the list: that's the one picked from the start.

## In the app

- `client/src/theme_store.*` fetches the list, one picture of each theme, and the rest of the one you pick. A file only counts when its fingerprint is right.
- `client/src/ui/backdrop.*` plays the background. It stands still when the window isn't in use, during a game, and with "Moving pictures" off.
- `client/src/ui/look.*` holds the colours, `common/src/look_change.cpp` makes the change from one theme to the next: the light in the old picture swells into beams, and the new one comes in through them. It's worked out live, so it works with any pack.
- **Low performance** is the app's own look. It has no folder.

To see every page in a theme: `LobbyTapes.exe --screenshots <folder>` with `LOBBYTAPES_LOOK` set to the theme's folder.
