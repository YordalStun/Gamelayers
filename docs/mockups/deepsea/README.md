# Deep Sea theme pack (drafts, not approved)

The second theme pack. Every page is a place under water, each deeper than the last. It uses the same rules as Forest: the in-game badge keeps its size and place, sound plays only while the window is in use, and never in a game.

| Page | Place | Sound |
|---|---|---|
| Library | Sunlit shallows | Gentle water, a few bubbles |
| Game | Coral reef | Reef crackle, bubbles |
| Match | Shipwreck | Low hum, creaking hull. Silent while a match video plays |
| Crew | Volcanic vent | Rumble, boiling bubbles, muffled fire |
| Settings | Open water with kelp | Quiet water, a far-off whale |

| Page change | How it hides the switch |
|---|---|
| Library / Settings | A rush of bubbles |
| Library / Game | A shoal of silver fish |
| Game / Match | The light goes, the wreck appears |
| Library / Crew | One long fall |
| Game / Crew | A huge jellyfish |
| Match to Crew | A silt cloud that starts to glow |
| Crew to Match | Vent smoke |
| Game / Settings | Sunbeams |
| Match / Settings | One giant bubble |
| Crew / Settings | A manta ray |

In game: coral and a small fish on the normal badge. Shark teeth count the kills for Quadra, Pentakill and Ace.

The app's purple-black panels become deep navy in this theme.

## How the drafts are made

1. `get.py` fetches the models, `build.py` builds the world, `render.py` renders one still picture per place.
2. `sprites.py`, `big_jelly.py` and `cuts.py` render the fish, jellyfish and coral cut-outs.
3. `water.py` adds the water, moving light and sunbeams. `life.py` adds fish, bubbles and smoke. `loops.py` saves 10 seconds of each place.
4. `ui.py` lays the real client screens on top. `screens.py`, `moves.py` and `extras_sea.py` make the clips. `sound.py` makes the sound.
5. `all.sh` runs step 4, `mux.sh` joins picture and sound. `review/index.html` is the approval page.

`extras_sea.py` and `sound.py` reuse files from `../forest`.

## Sources

- Ship, cannon, chest, barrel, rock and sand models: Poly Haven, CC0.
- Coral, kelp, fish, jellyfish, vent and manta ray: made from scratch.
- Sound: made from scratch, except the fire under the vent. That is the public-domain campfire recording listed in `../forest/SCREENS.md`.
