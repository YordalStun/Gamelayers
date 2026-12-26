import sys; src=open('dl.py').read().split('M=[(k')[0]; exec(src)
from concurrent.futures import ThreadPoolExecutor
with ThreadPoolExecutor(5) as p:
    a=p.map(model,[(n,'1k') for n in('coast_rocks_01','coast_rocks_02','coast_rocks_03','coast_rocks_05','coast_land_rocks_02','coast_land_rocks_04')]); b=p.map(tex,['coral_mud_01','lichen_rock','coast_sand_01'])
    for r in list(a)+list(b): print(r)
