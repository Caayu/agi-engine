// The Northern Valley: what people keep around them. Every object has a place it belongs to (a
// building's yard, its interior, a table, a path), given in that place's own coordinates; the world
// generator turns it into the scene, resting each object on what is under it (ground or surface).
'use strict';

// Model files (relative to assets/valley) and how they collide: 'box' fitted to the model (the
// default), 'none' (decor), or 'hull8' (the model's own hull in eight parts: rocks).
const ART = {
  // Poly Haven CC0 (converted in the First Playable, tools/art)
  axe: '../village/ph/axe.glb', barrel_a: '../village/ph/barrel_a.glb', barrel_c: '../village/ph/barrel_c.glb', barrel_d: '../village/ph/barrel_d.glb',
  barrel_b: 'props/barrel_b.glb', bucket: 'props/bucket.glb', basket_a: '../village/ph/basket_a.glb', basket_b: '../village/ph/basket_b.glb',
  bench: '../village/ph/bench.glb', bowl: '../village/ph/bowl.glb', broom: '../village/ph/broom.glb', bull_skull: '../village/ph/bull_skull.glb',
  cabinet: '../village/ph/cabinet.glb', candlestick: '../village/ph/candlestick.glb', candleholder: '../village/ph/candleholder.glb',
  ceramic_pot: '../village/ph/ceramic_pot.glb', chandelier: '../village/ph/chandelier.glb', cheese_box: '../village/ph/cheese_box.glb',
  chest: '../village/ph/chest.glb', crate: '../village/ph/crate.glb', cutting_board: '../village/ph/cutting_board.glb',
  dry_branches: '../village/ph/dry_branches.glb', fallen_log: '../village/ph/fallen_log.glb', fern_a: '../village/ph/fern_a.glb', fern_b: '../village/ph/fern_b.glb',
  goblets: '../village/ph/goblets.glb', hammer: '../village/ph/hammer.glb', handsaw: '../village/ph/handsaw.glb', hatchet: '../village/ph/hatchet.glb',
  jug: '../village/ph/jug.glb', ladder: '../village/ph/ladder.glb', lens: '../village/ph/lens.glb', mallet: '../village/ph/mallet.glb',
  metal_jug: '../village/ph/metal_jug.glb', onion: '../village/ph/onion.glb', pears: '../village/ph/pears.glb', planter: '../village/ph/planter.glb',
  plate: '../village/ph/plate.glb', pot: '../village/ph/pot.glb', apple: '../village/ph/apple.glb', turnip: '../village/ph/turnip.glb',
  rock_02: '../village/ph/rock_moss_02.glb', rock_03: '../village/ph/rock_moss_03.glb', rock_05: '../village/ph/rock_moss_05.glb',
  rock_07: '../village/ph/rock_moss_07.glb', rock_09: '../village/ph/rock_moss_09.glb', rock_11: '../village/ph/rock_moss_11.glb',
  shield: '../village/ph/shield.glb', shrub_a: '../village/ph/shrub_a.glb', shrub_b: '../village/ph/shrub_b.glb', shrub_c: '../village/ph/shrub_c.glb', shrub_d: '../village/ph/shrub_d.glb',
  sledgehammer: '../village/ph/sledgehammer.glb', spade: '../village/ph/spade.glb', spinning_wheel: '../village/ph/spinning_wheel.glb',
  stool_folding: '../village/ph/stool_folding.glb', stool_painted: '../village/ph/stool_painted.glb', stump_a: '../village/ph/stump_a.glb', stump_b: '../village/ph/stump_b.glb',
  vase: '../village/ph/vase.glb', table_long: 'props/table_long.glb', table_work: 'props/table_work.glb', table_round_small: 'props/table_round_small.glb',
  lantern: 'props/lantern.glb', spoon: 'props/spoon.glb',
  // First Playable kit (tools/art/kit.py): CC0 textures on own geometry
  woodpile: '../village/art/woodpile.gltf', grindstone: '../village/art/grindstone.gltf', trough: '../village/art/trough.gltf', sacks: '../village/art/sacks.gltf',
  herb_rack: '../village/art/herb_rack.gltf', cart: '../village/art/cart.gltf', well: '../village/art/well.gltf', lantern_post: '../village/art/lantern_post.gltf',
  fire: '../village/art/fire.gltf', anvil: '../village/art/item_anvil.gltf',
  // items of the inventory (dynamic: they can be taken)
  item_axe: '../village/art/item_axe.gltf', item_mace: '../village/art/item_mace.gltf', item_helm: '../village/art/item_helm.gltf',
  item_cuirass: '../village/art/item_cuirass.gltf', item_gauntlets: '../village/art/item_gauntlets.gltf', item_sword_old: '../village/art/item_sword_old.gltf',
  item_bread: '../village/art/item_bread.gltf', item_cloak: '../village/art/item_cloak.gltf', item_potion_red: '../village/art/item_potion_red.gltf',
  item_potion_blue: '../village/art/item_potion_blue.gltf', item_potion_green: '../village/art/item_potion_green.gltf', item_potion_amber: '../village/art/item_potion_amber.gltf',
  item_ingot: '../village/art/item_ingot.gltf', item_pouch: '../village/art/item_pouch.gltf', item_dagger: '../village/art/item_dagger.gltf',
  // the valley's own (tools/valley): stones, fence, pier, rack, the fire's logs and flames, runes
  stone_a: 'gen/bld_stone_a.gltf', stone_b: 'gen/bld_stone_b.gltf', stone_c: 'gen/bld_stone_c.gltf', skigard: 'gen/bld_skigard.gltf',
  pier: 'gen/bld_pier.gltf', fish_rack: 'gen/bld_fish_rack.gltf', fire_logs: 'gen/bld_fire_logs.gltf', flames: 'gen/flames.gltf',
  runes_lit: 'gen/runes_lit.gltf', runes_dark: 'gen/runes_dark.gltf',
  // people (static; one fitted box)
  npc_eirik: '../village/people/npc_eirik.glb', npc_ragnhild: '../village/people/npc_ragnhild.glb', npc_torvald: '../village/people/npc_torvald.glb',
  npc_solveig: '../village/people/npc_solveig.glb', npc_halvard: '../village/people/npc_halvard.glb',
};
const DECOR = new Set(['bowl', 'plate', 'goblets', 'jug', 'metal_jug', 'cheese_box', 'candlestick', 'candleholder', 'onion', 'pears', 'apple', 'turnip',
  'cutting_board', 'lens', 'hammer', 'mallet', 'handsaw', 'hatchet', 'spoon', 'pan', 'lantern', 'chandelier', 'fire', 'axe', 'fern_a', 'fern_b', 'dry_branches',
  'shrub_a', 'shrub_b', 'shrub_c', 'shrub_d', 'pot', 'vase', 'bull_skull', 'broom', 'spade', 'sledgehammer', 'flames', 'runes_lit', 'runes_dark', 'fire_logs']);
const HULLS = new Set(['stone_a', 'stone_b', 'stone_c']); // their own hull, one part
const ROCKS = new Set(['rock_02', 'rock_03', 'rock_05', 'rock_07', 'rock_09', 'rock_11']);
// From buildings.json (their colliders are the boxes listed there)
const BUILT = new Set(['skigard', 'pier', 'fish_rack']);

// The places of the village (PLACES ids of valley_world.js) and what each keeps.
//   [art, localX, localZ, yaw, opts]   opts: s (scale), on (surface height, building-local, or 'ground'),
//   pitch/roll (degrees), name (scene object name: items and people keep theirs), role, material,
//   light ([r,g,b,intensity,range] at +lightY), shading ('unlit' + emissive)
function dressing(ctx) {
  const T = ctx.tavern; // building-local heights from buildings.json
  const floor = 0.26, tableTop = 0.55 * 1.35;
  const P = [];
  const at = (place, list) => { for (const e of list) P.push({ place, art: e[0], x: e[1], z: e[2], yaw: e[3] || 0, ...(e[4] || {}) }); };

  // ------------------------------------------------------------- the tavern, inside
  at('tavern', [
    ['table_long', -4.6, -1.7, 0, { s: 1.35, on: floor }],
    ['table_long', -4.6, 1.6, 0, { s: 1.35, on: floor }],
    ['table_round_small', 3.4, -2.6, 0, { on: floor }],
    ['stool_folding', -5.9, -0.9, 20, { on: floor }], ['stool_folding', -3.4, -0.9, -15, { on: floor }],
    ['stool_folding', -5.6, 0.8, 190, { on: floor }], ['stool_folding', -3.1, 0.8, 160, { on: floor }],
    ['stool_folding', 2.6, -2.2, 60, { on: floor }], ['stool_folding', 4.2, -3.1, -120, { on: floor }],
    // on the first table: a meal half eaten
    ['plate', -5.4, -1.75, 10, { on: floor + tableTop }], ['bowl', -5.0, -1.55, 0, { on: floor + tableTop }],
    ['goblets', -4.3, -1.8, 30, { on: floor + tableTop }], ['jug', -3.8, -1.6, 70, { on: floor + tableTop }],
    ['cheese_box', -5.8, -1.6, 15, { on: floor + tableTop }], ['spoon', -5.25, -1.95, 80, { on: floor + tableTop + 0.012 }],
    ['item_bread', -4.75, -1.95, 20, { on: floor + tableTop, name: 'item_bread_x2_2', dyn: true, s: 1.3 }],
    // on the second: the old sword somebody left, and a candle
    ['item_sword_old', -4.4, 1.62, 82, { on: floor + tableTop, name: 'item_old_sword_1', dyn: true, s: 1.3, material: 'metal' }],
    ['candlestick', -5.6, 1.5, 0, { on: floor + tableTop, light: [1.0, 0.66, 0.34, 1.4, 4.5], lightY: 0.3 }],
    ['metal_jug', -3.5, 1.45, 0, { on: floor + tableTop }], ['plate', -3.9, 1.75, 40, { on: floor + tableTop }],
    // round table by the fire
    ['pears', 3.35, -2.6, 0, { on: floor + 0.75 }], ['goblets', 3.55, -2.45, 120, { on: floor + 0.75 }],
    // the counter and what is behind it
    ['metal_jug', 4.6, 2.3, 0, { on: T.counterTop }], ['goblets', 5.3, 2.25, 0, { on: T.counterTop }], ['bowl', 6.2, 2.35, 0, { on: T.counterTop }],
    ['candleholder', 6.9, 2.25, 0, { on: T.counterTop, light: [1.0, 0.66, 0.34, 1.2, 4.0], lightY: 0.35 }],
    ['barrel_b', 7.1, 3.6, 0, { on: floor }], ['barrel_b', 6.55, 4.05, 40, { on: floor }], ['barrel_a', 4.2, 4.1, 10, { on: floor }],
    ['jug', 4.6, 4.62, 0, { on: T.shelf1 }], ['jug', 5.1, 4.6, 40, { on: T.shelf1 }], ['pot', 5.9, 4.62, 0, { on: T.shelf1 }], ['vase', 6.6, 4.6, 0, { on: T.shelf1 }],
    ['ceramic_pot', 4.9, 4.6, 0, { on: T.shelf2, s: 0.55 }], ['metal_jug', 5.8, 4.62, 0, { on: T.shelf2 }], ['bowl', 6.5, 4.6, 0, { on: T.shelf2 }],
    // the hall
    ['chest', -7.0, 3.9, 180, { on: floor }],
    ['item_cloak', -7.0, 3.9, 10, { on: floor + 0.62, name: 'item_rune_cloak_1', dyn: true, s: 1.3 }],
    ['spinning_wheel', -0.6, 3.7, 200, { on: floor }],
    ['basket_b', 0.3, 4.1, 0, { on: floor }],
    ['shield', -7.8, -0.2, 90, { on: floor + 1.25 }],
    ['bull_skull', 0.0, 4.72, 180, { on: 2.3 }],
    ['chandelier', -4.0, 0.0, 0, { on: T.beamBottom - 0.88, light: [1.0, 0.64, 0.30, 1.8, 7.5], lightY: 0.15 }],
    ['fire_logs', 1.0, 0.6, 15, { on: T.hearthTop - 0.03, s: 1.2 }],
    ['flames', 1.0, 0.6, 0, { on: T.hearthTop + 0.02, s: 0.75, shading: 'unlit', emissive: 2.4, wind: 0.05 }],
    ['stool_painted', 2.9, 1.4, 30, { on: floor }],
    ['npc_ragnhild', 5.6, 3.45, 180, { on: floor, name: 'social_person_ragnhild', material: 'flesh' }],
  ]);
  // ------------------------------------------------------------- outside the tavern
  at('tavern', [
    ['lantern_post', -4.4, -6.9, 180, { on: 'ground', light: [1.0, 0.70, 0.40, 1.6, 6.0], lightY: 2.45 }],
    ['table_long', 2.0, -6.0, 180, { on: 'ground', s: 0.8 }],
    ['barrel_c', 6.6, -5.7, 0, { on: 'ground' }], ['barrel_a', 7.3, -5.4, 30, { on: 'ground' }],
    ['woodpile', -9.2, 1.0, 90, { on: 'ground', s: 1.2 }],
    ['woodpile', -9.2, -1.8, 90, { on: 'ground', s: 1.1 }],
    ['stump_a', -10.6, -3.5, 0, { on: 'ground', s: 0.55 }],
    ['hatchet', -10.55, -3.45, 0, { on: 'surface', roll: 28 }],
  ]);

  // ------------------------------------------------------------- the smithy (local: open front at -z)
  const anvilTop = 0.12 + 0.52 * 0.62 + 0.31 * 1.6;
  at('smithy', [
    ['stump_b', 0.6, 0.0, 10, { on: 0.12, s: 0.62 }],
    ['anvil', 0.6, 0.0, 85, { on: 0.12 + 0.52 * 0.62, s: 1.6 }],
    ['hammer', 0.5, 0.05, 80, { on: anvilTop, roll: 90 }],
    ['trough', -0.3, 1.45, 0, { on: 0.12 }],
    ['grindstone', 2.6, -1.5, 30, { on: 0.12 }],
    ['table_work', 2.3, 1.85, 180, { on: 0.12 }],
    ['mallet', 2.0, 1.9, 30, { on: 0.12 + 0.83, roll: 90 }], ['handsaw', 2.6, 1.8, 0, { on: 0.12 + 0.83, roll: 90 }],
    ['sledgehammer', -0.5, 2.25, 0, { on: 0.12, pitch: 14 }],
    ['sacks', -2.9, -0.4, 80, { on: 0.12 }],
    ['bucket', 0.6, 1.4, 0, { on: 0.12 }],
    ['barrel_d', 3.05, 0.2, 0, { on: 0.12 }],
    ['fire_logs', -1.6, 1.55, 40, { on: 0.95, s: 0.75 }],
    ['flames', -1.6, 1.55, 0, { on: 0.99, s: 0.42, shading: 'unlit', emissive: 2.6, wind: 0.05 }],
    // the goods for sale, laid on a table at the open front (Eirik's: taking them is theft)
    ['table_long', 1.2, -2.0, 0, { on: 0.12, s: 1.35 }],
    ['item_axe', 0.25, -2.0, 4, { on: 0.12 + tableTop, name: 'item_iron_axe_1', dyn: true, s: 1.3, material: 'metal' }],
    ['item_mace', 0.8, -2.0, -6, { on: 0.12 + tableTop, name: 'item_iron_mace_1', dyn: true, s: 1.3, material: 'metal' }],
    ['item_helm', 1.45, -2.0, 120, { on: 0.12 + tableTop, name: 'item_iron_helm_1', dyn: true, s: 1.3, material: 'metal' }],
    ['item_gauntlets', 2.05, -2.0, 70, { on: 0.12 + tableTop, name: 'item_iron_gauntlets_1', dyn: true, s: 1.3, material: 'metal' }],
    ['item_cuirass', -2.4, -1.7, 90, { on: 0.12, name: 'item_iron_cuirass_1', dyn: true, s: 1.3, material: 'metal' }],
    ['npc_eirik', -0.4, -0.7, 200, { on: 0.12, name: 'social_person_eirik', material: 'flesh' }],
    ['woodpile', 4.6, 1.2, 90, { on: 'ground', s: 1.15 }],
  ]);

  // ------------------------------------------------------------- the houses (local: door at -z)
  at('house_family_a', [
    ['woodpile', -5.2, 0.6, 90, { on: 'ground', s: 1.25 }], ['stump_a', -5.6, -2.6, 20, { on: 'ground', s: 0.5 }],
    ['hatchet', -5.55, -2.6, 10, { on: 'surface', roll: 30 }],
    ['table_long', -2.2, -3.9, 180, { on: 'ground', s: 0.8 }], ['barrel_a', 3.6, -3.9, 0, { on: 'ground' }], ['bucket', 3.0, -4.2, 0, { on: 'ground' }],
    ['ladder', 4.9, 1.0, 90, { on: 'ground', roll: -16 }],
    ['broom', 2.0, -3.6, 0, { on: 'ground', pitch: -12 }],
  ]);
  at('house_family_b', [
    ['woodpile', 4.6, 1.5, -90, { on: 'ground', s: 1.2 }], ['cart', -6.0, -2.0, 160, { on: 'ground' }],
    ['barrel_c', -3.0, -3.8, 0, { on: 'ground' }], ['crate', -3.8, -3.6, 90, { on: 'ground' }],
    ['table_long', 2.2, -3.7, 180, { on: 'ground', s: 0.8 }],
    ['spade', 3.8, -3.3, 0, { on: 'ground', pitch: -14 }],
  ]);
  at('house_solveig', [
    ['herb_rack', 5.6, -0.8, 90, { on: 'ground' }],
    ['planter', 2.5, -5.6, 0, { on: 'ground' }], ['planter', 0.9, -5.8, 0, { on: 'ground' }], ['planter', 2.5, -6.8, 0, { on: 'ground' }],
    ['basket_a', 4.0, -5.0, 30, { on: 'ground' }], ['basket_b', 4.4, -5.6, 0, { on: 'ground' }],
    ['table_round_small', -2.4, -4.6, 0, { on: 'ground', id: 'solveig_table' }],
    ['item_potion_red', -2.55, -4.55, 0, { on: 'top:solveig_table', name: 'item_health_potion_x2_2', dyn: true, s: 1.3 }],
    ['item_potion_blue', -2.25, -4.7, 0, { on: 'top:solveig_table', name: 'item_mana_potion_x2_1', dyn: true, s: 1.3 }],
    ['item_potion_green', -2.35, -4.35, 0, { on: 'top:solveig_table', name: 'item_stamina_draught_1', dyn: true, s: 1.3 }],
    ['bowl', -2.6, -4.85, 0, { on: 'top:solveig_table' }],
    ['npc_solveig', 2.0, -4.6, 160, { on: 'ground', name: 'social_person_solveig', material: 'flesh' }],
    ['barrel_b', -4.6, 1.4, 0, { on: 'ground' }],
  ]);
  at('house_halvard', [
    ['table_round_small', 2.4, -4.4, 0, { on: 'ground', id: 'halvard_table' }],
    ['lens', 2.3, -4.35, 20, { on: 'top:halvard_table' }], ['candlestick', 2.6, -4.55, 0, { on: 'top:halvard_table' }],
    ['stool_painted', 1.5, -4.0, 60, { on: 'ground' }],
    ['chest', -2.4, -3.8, 170, { on: 'ground' }],
    ['npc_halvard', 3.3, -5.4, 165, { on: 'ground', name: 'social_person_halvard', material: 'flesh' }],
    ['woodpile', -4.6, 0.4, 90, { on: 'ground' }],
  ]);
  at('barn', [
    ['cart', 3.4, -5.0, 200, { on: 'ground' }], ['sacks', 0.6, -3.9, 0, { on: 'ground' }],
    ['barrel_d', -4.6, -3.9, 0, { on: 'ground' }], ['trough', -6.6, -4.4, 90, { on: 'ground' }],
  ]);
  at('storehouse', [
    ['barrel_a', 2.6, -2.2, 0, { on: 'ground' }], ['sacks', -2.4, -2.6, 20, { on: 'ground' }],
  ]);
  at('boathouse', [
    ['barrel_c', -3.6, -2.6, 0, { on: 'ground' }], ['crate', -3.4, -1.0, 0, { on: 'ground' }],
  ]);
  // ------------------------------------------------------------- the yard, the gate, the shrine (world coordinates)
  // the watchstones: the one at the gate still holds its runes alight; the one on the forest trail is dead
  at('world', [
    ['stone_b', 7.0, -21.2, 20, { on: 'ground' }],
    ['runes_lit', 7.0, -21.2, 20, { on: 'ground+0.55', faceOf: 'stone_b', shading: 'unlit', emissive: 1.8, tint: [0.95, 0.80, 0.55] }],
    ['stone_b', 10.6, -101.5, -20, { on: 'ground' }],
    ['runes_dark', 10.6, -101.5, -20, { on: 'ground+0.55', faceOf: 'stone_b' }],
    ['bowl', 10.45, -102.3, 0, { on: 'ground' }],
  ]);
  // the old shrine on the ridge: a ring of stones, the tallest cracked and its runes burning blue;
  // what the two woodcutters left behind
  const sx = -24, sz = 146;
  const ring = ['stone_a', 'stone_b', 'stone_a', 'stone_b', 'stone_a', 'stone_b', 'stone_a'];
  ring.forEach((k, i) => {
    const a = (i / ring.length) * Math.PI * 2 + 0.3;
    const x = sx + Math.sin(a) * 6.2, z = sz + Math.cos(a) * 6.2;
    const yaw = (Math.atan2(sx - x, sz - z) * 180) / Math.PI + 180; // its face (-z) towards the middle
    P.push({ place: 'world', art: k, x, z, yaw, on: 'ground', pitch: i === 4 ? 9 : 0 });
    P.push({ place: 'world', art: 'runes_dark', x, z, yaw, on: 'ground+0.55', faceOf: k, pitch: i === 4 ? 9 : 0 });
  });
  at('world', [
    ['stone_c', sx, sz, 20, { on: 'ground', roll: 4 }],
    ['runes_lit', sx, sz, 20, { on: 'ground+0.6', faceOf: 'stone_c', roll: 4, shading: 'unlit', emissive: 4.0, tint: [0.45, 0.78, 1.0],
      light: [0.40, 0.68, 1.0, 4.0, 13.0], lightY: 1.2 }],
    ['axe', sx + 3.2, sz - 2.0, 70, { on: 'ground', roll: 88 }],
    ['lantern', sx - 2.6, sz - 3.3, 0, { on: 'ground', roll: 90 }],
    ['sacks', sx + 1.6, sz - 4.6, 140, { on: 'ground' }],
    ['dry_branches', sx - 4.4, sz + 1.0, 30, { on: 'ground' }],
  ]);
  // the lake: the landing, the drying rack
  at('world', [
    ['pier', 55.3, 18.2, 90, { on: -3.33 }], // its posts reach 2.5 m under the deck: the deck stands 0.45 m over the water
    ['fish_rack', 50.5, 31.5, 75, { on: 'ground' }],
  ]);
  at('world', [
    ['well', -2.4, 12.8, 30, { on: 'ground' }],
    ['table_long', 9.3, 17.0, 240, { on: 'ground', s: 0.8 }],
    ['npc_torvald', 4.6, -19.0, 175, { on: 'ground', name: 'social_person_torvald', material: 'flesh' }],
    ['lantern_post', -1.2, -17.5, 90, { on: 'ground', light: [1.0, 0.70, 0.40, 1.4, 6.0], lightY: 2.45 }],
  ]);
  return P;
}

// Rocks, stumps, fallen trunks, dead branches and ferns where the forest is, thicker near the trail
// (what a walker sees); fences of split rails round the paddock and the garden.
function nature(ctx) {
  const { rng, forestDensity, pathInfo, groundAt, slopeAt, insideNear } = ctx;
  const r = rng(4242);
  const P = [];
  const kinds = [
    ['rock_07', 0.22], ['rock_09', 0.18], ['rock_03', 0.12], ['rock_11', 0.08], ['rock_02', 0.06], ['rock_05', 0.06],
    ['stump_a', 0.08], ['stump_b', 0.06], ['fallen_log', 0.06], ['dry_branches', 0.05], ['fern_a', 0.02], ['fern_b', 0.01]];
  const pick = () => { let u = r(); for (const [k, w] of kinds) { if ((u -= w) <= 0) return k; } return 'rock_07'; };
  const scales = [0.7, 1.0, 1.35];
  for (let i = 0; i < 9000 && P.length < 420; ++i) {
    const x = -195 + r() * 390, z = -255 + r() * 470;
    if (!insideNear(x, z, 6)) continue;
    const d = forestDensity(x, z);
    const [e] = pathInfo(x, z);
    if (e < 1.2) continue;               // never on a path
    const nearTrail = e < 9 ? 1.0 : 0.25;
    if (r() > d * nearTrail * 0.9) continue;
    if (slopeAt(x, z) > 32) continue;
    const k = pick();
    const s = k.startsWith('rock') ? scales[Math.floor(r() * 3)] : 0.8 + 0.4 * r();
    P.push({ place: 'world', art: k, x, z, yaw: r() * 360, on: 'ground', s, sink: k.startsWith('rock') ? 0.18 * s : 0.03 });
  }
  // ferns in drifts along the trail's edges (3D models up close)
  for (let i = 0; i < 6000 && P.length < 700; ++i) {
    const x = -195 + r() * 390, z = -255 + r() * 470;
    if (!insideNear(x, z, 6)) continue;
    const [e, which] = pathInfo(x, z);
    if (which !== 'trail' && which !== 'ridge') continue;
    if (e < 0.4 || e > 5) continue;
    if (forestDensity(x, z) < 0.3 || r() > 0.5) continue;
    P.push({ place: 'world', art: r() < 0.6 ? 'fern_a' : 'fern_b', x, z, yaw: r() * 360, on: 'ground', s: 0.8 + 0.6 * r(), sink: 0.02 });
  }
  // fences: polylines in the world
  const lines = [
    [[-27, 18.5], [-27, 30], [-30, 37], [-42, 39], [-48, 33]],     // the paddock behind the barn
    [[12.5, 14.5], [16.5, 12.0], [21.5, 13.5], [24.0, 17.5]],      // Solveig's garden
    [[-4.5, -24], [-4.5, -12]], [[8.5, -24], [8.5, -11]],          // the lane in from the gate
  ];
  for (const line of lines) {
    for (let i = 0; i < line.length - 1; ++i) {
      const [x0, z0] = line[i], [x1, z1] = line[i + 1];
      const len = Math.hypot(x1 - x0, z1 - z0), n = Math.max(1, Math.round(len / 2.4));
      const yaw = (Math.atan2(z0 - z1, x1 - x0) * 180) / Math.PI; // local +x along the line
      for (let k = 0; k < n; ++k) {
        const t = (k + 0.5) / n;
        P.push({ place: 'world', art: 'skigard', x: x0 + (x1 - x0) * t, z: z0 + (z1 - z0) * t, yaw, on: 'ground', s: (len / n) / 2.4, sScaleX: true, sink: 0.05 });
      }
    }
  }
  return P;
}

module.exports = { ART, DECOR, ROCKS, HULLS, BUILT, dressing, nature };
