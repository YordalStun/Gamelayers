# The walk, rendered on someone's own PC

A folder to unzip and open: `RENDER.bat` gets portable Blender and the textures (all CC0, from Poly Haven),
renders three test pictures and a tiny video, says how fast the PC is, lets you pick how fine it gets, renders
every picture of the walk and puts the video together. It carries on where it stopped. Nothing is installed.

- `run.py` is the program behind it. `pc.py` runs inside Blender (`fin.py`, on the graphics card). `look.py` checks the test picture.
- `film/` makes the clean video: `ground.py` is the part of `film4k/comp4.py` without screens, mouse and logo. `film.py`
  writes two videos: one to look at, and `keep`, 10 bit with every light level (`log2(1+50x)/log2(1+3000)`), for the finishing.
- `mkfilm.py`, `repack.py` and `urls.py` made the film part, the scene and the list of downloads. The scene, the
  flames and the light map aren't in here.
- `.github/workflows/render-folder.yml` opens it on a real Windows PC with a cube instead of the forest.
