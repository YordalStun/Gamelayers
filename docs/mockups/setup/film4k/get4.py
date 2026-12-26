# sharper versions of the hut's furniture for 4K (Poly Haven, CC0) -> assets/<name>_4k
import sys; src=open('dl.py').read(); exec(src[:src.index('M=[(')].replace("d=f'assets/{k}'","d=f'assets/{k}_4k'"))
M=[(k,r) for r,l in(('4k','sofa_03 ArmChair_01 modern_arm_chair_01 Rockingchair_01'),('2k','wooden_stool_02 wooden_stool_01 wooden_lantern_01 throw_pillows_01 wooden_bookshelf_worn tea_set_01 mantel_clock_01 wooden_candlestick book_encyclopedia_set_01 wicker_basket_01 Ukulele_01 potted_plant_02')) for k in l.split()]
with ThreadPoolExecutor(8) as ex:
    for r in ex.map(model,M): print(r)
