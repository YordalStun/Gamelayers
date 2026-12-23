# The hut (draft)

A cosy log hut in the glade at the end of the setup's forest path. The user walks in when they say yes to joining a crew.

- `get.py`: fetches the free models and textures (Poly Haven, CC0).
- `hut.py`: builds the hut and puts it in the glade. `forest2.blend` becomes `forest3.blend`.
- `path2.py`: the camera's way along the path, up to the hut, through the door and to the fire.
- `hutr.py`: renders pictures along that way. `SHADOW=1` makes the sun's shadow map.
- `look.py`: quick look at a rendered picture.

All of them run from the forest's working folder, next to the scripts in `docs/mockups/forest`.

Inside: a circle of seats (sofa, two armchairs, rocking chair, two stools) around a tree-stump table, with the fire at the back.

`mkfilms.sh` puts the two draft films together once the pictures are there. The 4K version is in `../film4k`.
What joining a crew needs from the app and server: `docs/CREW_JOIN.md`.

Making the film:
- `run.sh a|b`, `run2.sh`: the walk's pictures, the stops, the door opening and the look up into the light. At most two Blender renders at once (memory).
- `firesim.py`, `firelook.py`: a small flame simulation, 10 seconds that repeat.
- `hc.py`: mist, sunbeams, firelight and flames at any point of the way. No mist inside the hut.
- `panels.html`, `pn2.js`, `cap.js`: the new screens, and the app's empty main screen.
- `film2.py yes|no`: puts a film together. `snd2.py yes|no`: its sound.
