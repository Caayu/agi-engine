// Writes job.json for ph_convert.py: which Poly Haven models become which game GLB.
const fs = require('fs');
const OUT = process.env.AGI_REPO ? process.env.AGI_REPO + '/assets/village/ph/' : '../../assets/village/ph/';
const J = [];
const add = (id, name, opt = {}) => J.push({ id, out: OUT + name + '.glb', objects: opt.objects || null, maxTris: opt.maxTris ?? 4000, tex: opt.tex ?? 512, recentre: true });
// nature
add('fern_02', 'fern_a', { objects: ['fern_02_b'], tex: 512 });
add('fern_02', 'fern_b', { objects: ['fern_02_c'], tex: 512 });
for (const k of ['a', 'b', 'c', 'd']) add('shrub_02', 'shrub_' + k, { objects: ['shrub_02_' + k], maxTris: 3000, tex: 512 });
add('grass_medium_02', 'grass_clump_a', { objects: ['grass_medium_02_d'], tex: 512 });
add('grass_medium_02', 'grass_clump_b', { objects: ['grass_medium_02_e'], tex: 512 });
for (const k of ['01', '02', '03', '04', '05', '06']) add('rock_moss_set_01', 'rock_moss_' + k, { objects: ['rock_moss_set_01_rock' + k], maxTris: 1500, tex: 1024 });
for (const k of ['07', '09', '11', '13']) add('rock_moss_set_02', 'rock_moss_' + k, { objects: ['rock_moss_set_02_rock' + k], maxTris: 1200, tex: 1024 });
add('boulder_01', 'boulder', { maxTris: 2500, tex: 1024 });
add('tree_stump_01', 'stump_a', { maxTris: 2000, tex: 1024 });
add('tree_stump_02', 'stump_b', { maxTris: 2000, tex: 1024 });
add('dead_tree_trunk', 'fallen_log', { maxTris: 2000, tex: 1024 });
add('dry_branches_medium_01', 'dry_branches', { maxTris: 3000 });
add('nettle_plant', 'nettle', { objects: ['nettle_plant_tall_a_LOD0'], maxTris: 2000 });
// containers and the inn's table
add('Barrel_01', 'barrel_a'); add('Barrel_02', 'barrel_b'); add('barrel_03', 'barrel_c');
add('wooden_barrels_01', 'barrel_d', { objects: ['wooden_barrels_01_barrel01'], maxTris: 4000 });
add('wooden_crate_02', 'crate'); add('wooden_bucket_02', 'bucket');
add('wooden_bowl_02', 'bowl', { tex: 256 }); add('wooden_spoon', 'spoon', { tex: 256 }); add('wooden_cutting_board', 'cutting_board', { tex: 256 });
add('carved_wooden_plate', 'plate', { tex: 256 }); add('jug_01', 'jug', { tex: 256 }); add('metal_jug', 'metal_jug', { tex: 256 });
add('brass_goblets', 'goblets', { tex: 256 }); add('brass_pot_01', 'pot', { tex: 512 }); add('brass_pan_01', 'pan', { tex: 256 });
add('brass_candleholders', 'candleholder', { objects: ['brass_candleholder_02'], tex: 256 });
add('wooden_candlestick', 'candlestick', { tex: 256 });
add('Lantern_01', 'lantern'); add('wooden_lantern_01', 'wooden_lantern'); add('lantern_chandelier_01', 'chandelier');
add('WoodenTable_01', 'table_long', { tex: 1024 }); add('WoodenTable_03', 'table_work', { tex: 1024 });
add('round_wooden_table_01', 'table_round', { tex: 1024 }); add('round_wooden_table_02', 'table_round_small');
add('small_wooden_table_01', 'table_small');
add('WoodenChair_01', 'chair'); add('wooden_stool_02', 'stool'); add('folding_wooden_stool', 'stool_folding');
add('painted_wooden_bench', 'bench'); add('painted_wooden_chair_01', 'chair_painted'); add('painted_wooden_stool', 'stool_painted');
add('painted_wooden_shelves', 'shelves_painted'); add('painted_wooden_cabinet', 'cabinet', { tex: 1024 });
add('wooden_bookshelf_worn', 'bookshelf', { maxTris: 5000, tex: 1024 }); add('Shelf_01', 'shelf');
add('wooden_display_shelves_01', 'display_shelves');
add('treasure_chest', 'chest', { maxTris: 5000, tex: 1024 }); add('spinning_wheel_01', 'spinning_wheel', { maxTris: 6000 });
add('wicker_basket_01', 'basket_a', { maxTris: 3000 }); add('wicker_basket_02', 'basket_b', { maxTris: 3000 });
add('CheeseBox_01', 'cheese_box', { tex: 256 }); add('wooden_broom', 'broom', { maxTris: 2000 }); add('wooden_ladder', 'ladder');
add('old_bed_frame', 'bed', { maxTris: 5000, tex: 1024 }); add('scandinavian_masonry_heater', 'masonry_heater', { tex: 1024 });
add('bull_head', 'bull_skull', { maxTris: 4000 }); add('ceramic_pot', 'ceramic_pot'); add('antique_ceramic_vase_01', 'vase');
add('planter_box_01', 'planter');
// tools, arms
add('wooden_axe', 'axe'); add('wooden_axe_02', 'axe_b'); add('hatchet', 'hatchet', { tex: 256 });
add('sledgehammer_01', 'sledgehammer'); add('cross_pein_hammer', 'hammer', { tex: 256 }); add('wooden_hammer_01', 'mallet', { tex: 256 });
add('handsaw_wood', 'handsaw', { tex: 256 }); add('hand_plane_no4', 'hand_plane', { tex: 256 });
add('rusted_spade_01', 'spade', { maxTris: 2000 });
add('kite_shield', 'shield'); add('ornate_medieval_mace', 'mace'); add('ornate_war_hammer', 'war_hammer'); add('antique_estoc', 'estoc');
add('magnifying_glass_01', 'lens', { tex: 256 });
// food
add('food_apple_01', 'apple', { tex: 256 }); add('yellow_onion', 'onion', { tex: 256 }); add('sweet_potato', 'turnip', { tex: 256 });
add('food_pears_asian_01', 'pears', { maxTris: 2000, tex: 256 });
fs.writeFileSync('job.json', JSON.stringify(J, null, 1));
console.log(J.length, 'jobs');
