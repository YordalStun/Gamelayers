# The walk, rendered on someone's own PC

A folder to unzip and open: `RENDER.bat` gets portable Blender and the textures (all CC0, from Poly Haven),
renders two test pictures, says how fast the PC is, and then renders every picture of the walk. It carries on
where it stopped. Nothing is installed.

- `run.py` is the program behind it, `pc.py` runs inside Blender (`fin.py`, on the graphics card), `look.py` checks the test picture.
- `repack.py` and `urls.py` made the scene and the list of downloads. The scene itself isn't in here.
- `.github/workflows/render-folder.yml` opens it on a real Windows PC with a cube instead of the forest.
