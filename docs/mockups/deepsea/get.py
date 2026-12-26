import sys; src=open('dl.py').read().split('M=[(k')[0]; exec(src)
from concurrent.futures import ThreadPoolExecutor
MO=[('dutch_ship_large_01','1k'),('cannon_01','1k'),('treasure_chest','1k'),('wine_barrel_01','1k'),('namaqualand_boulder_02','1k'),('namaqualand_boulder_05','1k'),('namaqualand_boulders_01','1k'),('rock_07','1k'),('rock_09','1k'),('lambis_shell','1k'),('rock_moss_set_02','1k')]
TX=['coast_sand_02','aerial_beach_01','coral_ground_02','coral_gravel','volcanic_rock_tiles','rock_pitted_mossy']
with ThreadPoolExecutor(6) as p:
    a=p.map(model,MO); b=p.map(tex,TX)
    for r in list(a)+list(b): print(r)
