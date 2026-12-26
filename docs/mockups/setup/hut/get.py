# free models and textures (Poly Haven, CC0) for the hut
import sys; src=open('dl.py').read(); exec(src[:src.index('M=[(')])
M=[(k,'1k') for k in 'sofa_03 modern_arm_chair_01 wooden_stool_02 ArmChair_01 Rockingchair_01 wooden_stool_01 wooden_lantern_01 vintage_oil_lamp throw_pillows_01 wooden_bookshelf_worn decorative_book_set_01 book_encyclopedia_set_01 wicker_basket_01 wooden_axe tea_set_01 brass_candleholders Ukulele_01 coffee_table_round_01 potted_plant_02 hanging_picture_frame_01 wooden_candlestick mantel_clock_01 wooden_bucket_01 WoodenTable_01 wooden_barrels_01 sofa_02 brass_pot_01 Lantern_01 painted_wooden_bench'.split()]
if __name__=='__main__':
    with ThreadPoolExecutor(8) as ex:
        for r in ex.map(model,M): print(r)
        for r in ex.map(tex,'japanese_wooden_wall wood_trunk_wall weathered_brown_planks brown_planks_03 dark_wooden_planks old_wood_floor old_stone_wall mossy_stone_wall rustic_stone_wall roof_slates_03 thatch_roof_angled medieval_wood rough_wood moss_wood knitted_fleece wool_boucle fabric_pattern_07 stone_floor'.split()): print(r)
