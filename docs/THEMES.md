# Theme packs

A theme is a folder in `themes/`. The app reads the list from GitHub, so a new or better theme shows up without an app update.

## What's in a folder

| File | What it is |
| --- | --- |
| `theme.json` | Name, one short line, version, the oldest build that can show it, and its colours |
| `library.jpg` | The picture on its card, and the background of the Library until the video is there. **The one file every theme needs** |
| `library.mp4` | The Library's moving background |
| `game`, `match`, `crew`, `settings` (`.jpg` and `.mp4`) | The other pages. A page without its own files shows the Library's |

| `library-game.mp4` and `library-game.json` | The way from one page to another, see below. Any two pages, in either direction, as many or as few as the theme likes. Without one, the picture fades |
| `library.m4a`, `game.m4a`, ... | What a page sounds like, round and round. The app melts the last second into the first |
| `library-game.m4a` | What you hear on that way. Only together with its video |

Pictures: 1280 x 720 JPG. Videos: 1600 x 900, HEVC, 24 or 30 pictures a second, no sound, ends where it begins. Try to stay under about 40 MB for a whole theme: everything stays in the project's history for good.

Colours (`"#rrggbb"`): `night` (behind everything), `panel` and `panel2` (boxes), `text`, `muted`, `accent` and `accent2`, `from` and `to` (the big buttons), `edge`, `well` (sunken parts), `notch`. One that's left out is the app's own.

## The ways between pages

Every theme brings its own: the app only plays what's in the folder. A tree can pass in front of the page in one theme, a shoal of fish in the next.

`<from>-<to>.mp4` is one video with two things in it, 60 pictures a second:

- **On top (1600 x 900): the theme on its way, as if the pages were empty.** Where a page will show, the picture is already as calm and dark as it is behind a page (the app mixes in 45% of a very soft copy, then lays `night` over it: 50% at the top, 58% at 45% of the height, 88% at the bottom). It ends as the first picture of the new page's own background.
- **Below it (each 800 x 450): two masks in black and white.** On the left where the page you leave shows, on the right where the new one does. Something passing in front of the pages is a black shape in the mask.

`<from>-<to>.json` says how the pages themselves move. Everything in it can be left out:

| Name | What it is |
| --- | --- |
| `leaving`, `coming` | The pose of each page, spread evenly over the video: `[size, around x, around y, moved x, moved y]`, in parts of the window. `[1, 0.5, 0.5, 0, 0]` is at rest |
| `grows` | `true`: what was clicked (a game, a recording) flies over and becomes the top of the new page, and back on the way back |
| `covered` | How much of the picture has a page over it, 0 to 1, spread evenly |

The app draws its real pages into the masks, so this works at any window size and with everything that's on them. A click or a key ends it at once. It never plays with "Moving pictures" off, in low performance, or during a game.

How Forest's were made: `docs/mockups/forest/moves`. `movedump.py` takes the finished moves apart into the empty forest and the masks, `moveenc.py` makes the two files.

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
- `LibraryWindow::go` sets out on a way when the theme has one, `Canvas::draw_way` puts the two pages into it.
- `client/src/ui/ambience.*` plays the sounds: only while the window is in use, never during a game or a video. How they were made: `docs/mockups/sounds/make.py`.
- **Low performance** is the app's own look. It has no folder.

To see every page in a theme: `LobbyTapes.exe --screenshots <folder>` with `LOBBYTAPES_LOOK` set to the theme's folder.
