# Themes and screen changes

Based on the client at build 71 (`claude/hopeful-galileo-z2ffu9`). Nothing here is built in the client yet.

## Themes (decided)

- Settings gets a **Themes** page.
- **Forest** is the default theme.
- The switch that turns animations off is on the same page.
- The current splash stays as the default. Forest gets its own version of it, and of the in-game badge.

## Every screen change

"Both ways" means there is a way back that needs its own, shorter version.

### Main pages (one window, shared header)

| # | From | To | How you get there | Way back |
|---|---|---|---|---|
| 1 | Library | Settings | Header button, tray menu | Close settings, Esc. **Draft approved** |
| 2 | Library | Game (its list of matches) | Click a game | Back, Esc |
| 3 | Game | Match (the player) | Click a match | Back, Esc |
| 4 | Library | Crew | Header button, tray menu | Back, Esc |
| 5 | Game | Crew | Header button | Back goes to the Library, not the game |
| 6 | Match | Crew | Header button | Back goes to the Library, not the match |
| 7 | Crew | Match | Watch a friend's video of a match you also recorded | Back goes to the Game page |
| 8 | Game | Settings | Header button | Returns to the game |
| 9 | Match | Settings | Header button | Returns to the match |
| 10 | Crew | Settings | Header button, or Set up Crew Clips | Returns to Crew |

### Drafts (approved, together with the splash)

Every page has its own spot in one forest (`spots.py`), and every change is hidden in a different way (`pages.py`).

| Change | What hides it | In | Back |
|---|---|---|---|
| Library to Game | Walking in through leaves; the clicked game becomes the banner | 1.25 s | 0.85 s |
| Game to Match | A cloud covers the sun, fireflies come out; the clicked match becomes the player | 1.35 s | 0.9 s |
| Library to Crew | Three trees pass close by as evening falls | 1.5 s | 1.05 s |
| Game to Crew | Mist | 1.6 s | Uses Library to Crew |
| Match to Crew | Fireflies light the campfire | 1.6 s | Uses Library to Crew |
| Crew to Match | The campfire burns the page away | 1.6 s | Uses Game to Match |
| Game to Settings | Turning into the sun | 1.2 s | 0.9 s |
| Match to Settings | Rising up out of the ferns | 1.45 s | 1.0 s |
| Crew to Settings | A gust of leaves | 1.3 s | 1.0 s |

The splash and badge drafts are in `extras.py` (`extras.py splash`, or `extras.py movie badge <seconds> <file>`). The quadra kill, pentakill and ace drafts are in `hype.py` (`hype.py movie quad|penta|ace <seconds> <file>`); the flower versions still in `extras.py` were turned down as too cute. Their letters use Barlow Condensed (SIL Open Font Licence, in `assets/font/`). All of them are approved.

To make them again: `build3.py`, `render2.py plate 760 12 ...` for the still pictures, `render2.py move 600 8 <move> 24 0 24 mv` for each camera move (and `lib_crew 96 16 84 mv2` for the fast part), `pages.py run <name> 0/1`, then `clip.sh <name>`. The approval page is `review/index.html`.

### Starting the app

| # | From | To |
|---|---|---|
| 11 | Splash | Library |
| 12 | Splash | Welcome guide (first run only) |
| 13 | Welcome step | Next or previous step (3 steps, both ways) |
| 14 | Welcome guide | Library |

### Changes inside a page

| # | Where | Change |
|---|---|---|
| 15 | Settings | No camera move: they all stay at the same spot. Between its pages: Recording, Audio, Hotkeys & markers, Games, Storage, Crew Clips, About, and the new Themes |
| 16 | Settings | Advanced encoding opens and closes |
| 17 | Match | Markers tab and Highlights & clips tab |
| 18 | Match | Clip editor opens and closes |
| 19 | Match | Your view and a friend's view |

### Left alone

Windows pop-ups (sign-in, delete, errors), the tray menu, and the in-game marker badge.

## Sound

`sound.py` mixes one 28 second loop per screen and the sound for each transition. `ambvid.py` makes the longer listening clips. The badges are silent on purpose: no sound in a game. While any video plays in the app, every theme sound is muted.

The mixes are approved and saved in `sound/`: `bed_*` are the screen loops, the rest are the transitions and the splash.

All recordings are marked public domain on the Internet Archive (radio aporee maps). No credit is required, but these are the people who made them:

| Used for | Recording | By |
| --- | --- | --- |
| Library | aporee_72289_84417, birdsong in the woods, France | kaoss012 |
| Game | aporee_32095_36863, stream with woodland birds, UK | arcminute |
| Match | aporee_43984_50047, tawny owl, France | jeff42 |
| Match | aporee_27288_31439, wind in forest, Estonia | Veljo Runnel |
| Match, Crew | aporee_25828_29895, crickets by a fading campfire, Poland | maciej janasik |
| Crew | aporee_27776_32009, crackling fire, UK | TonyW |
| Crew | aporee_40321_46050, campfire by Marley Lagoon, Australia | Jeremy Hegge |
| Settings | aporee_51715_59066, pine forest in the wind, Slovenia | Bojan Marusic |
| Settings | aporee_16307_18909, forest ambience, Poland | maciej janasik |
| Leaves in transitions | aporee_18579_21581, trees in the wind, Poland | maciej janasik |

Before release: check each recording's page once more and keep a copy of its licence line.
