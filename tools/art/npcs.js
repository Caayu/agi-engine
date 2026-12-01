// Writes specs/npc_<key>.json for the five village NPCs and specs/yard_<key>.json for the
// eight persons of the social yard. Run from the MakeHuman working folder (AGI_MH_ROOT).
// Colours with four numbers dye the cloth: [r, g, b, contrast of the weave].
const fs = require('fs');
const T = (process.env.AGI_ART_DL || '../ph/dl') + '/';
const pick = id => T + id + '/' + fs.readdirSync(T + id).find(f => f.endsWith('.jpg'));
const LINEN = pick('rough_linen'), LEATHER = pick('brown_leather'), LEATHER2 = pick('fabric_leather_01');
const WOOL = pick('poly_wool_herringbone'), BOUCLE = pick('wool_boucle'), CABAN = pick('caban');
const KNIT = pick('knitted_fleece'), WOOD = pick('rough_wood');

const fingers = (side, deg) => {
  const r = [];
  for (const f of ['index', 'middle', 'ring', 'pinky']) for (const k of ['01', '02', '03']) r.push([`${f}_${k}_${side}`, 'curl', deg]);
  return r;
};
const head = (yaw, pitch) => [['head', [0, 1, 0], yaw], ['neck_01', [1, 0, 0], pitch]];
const relaxedArm = side => {
  const s = side === 'l' ? 1 : -1;
  return [[`upperarm_${side}`, [0, 0, 1], -47 * s], [`upperarm_${side}`, [1, 0, 0], -3],
          [`lowerarm_${side}`, 'twist', 12 * s], [`lowerarm_${side}`, 'flex', 5], ...fingers(side, 30)];
};
const relaxed = (yaw = 0, pitch = 0) => [...relaxedArm('l'), ...relaxedArm('r'), ...head(yaw, pitch)];
const clasped = (yaw = 0, pitch = 0) => [
  ['upperarm_l', [0, 0, 1], -41], ['upperarm_r', [0, 0, 1], 41], ['upperarm_l', 'twist', 30], ['upperarm_r', 'twist', -30],
  ['upperarm_l', [1, 0, 0], -10], ['upperarm_r', [1, 0, 0], -10],
  ['lowerarm_l', 'twist', 40], ['lowerarm_r', 'twist', -40], ['lowerarm_l', 'flex', 55], ['lowerarm_r', 'flex', 55],
  ...fingers('l', 25), ...fingers('r', 25), ...head(yaw, pitch)];

const npcs = {
  eirik: { // ferreiro: big, fifties, dark wool tunic, heavy beard
    macro: { gender: 1, age: 0.64, muscle: 0.85, weight: 0.68, height: 0.55 },
    skin: 'skins/jartur69_middleage_slavic_male_with_genitals_and_beard/jartur69_middleage_slavic_male_with_genitals_and_beard.mhmat',
    eyes: 'brown', hair: 'hair/short03', hairColor: [0.55, 0.42, 0.32],
    clothes: [
      { path: 'clothes/toigo_wool_pants', texture: WOOL, uvScale: 3, color: [0.30, 0.25, 0.20, 0.35] },
      { path: 'clothes/elvs_male_boho_top1' },
      { path: 'clothes/toigo_ankle_boots_male', color: [0.5, 0.4, 0.32] },
      { kind: 'beard', path: 'clothes/elvs_scruffy_beard1', color: [0.30, 0.22, 0.16, 0.8] }],
    pose: relaxed(-10, 3),
  },
  ragnhild: { // estalajadeira: forties, linen blouse, leather bodice, wool skirt
    macro: { gender: 0, age: 0.58, muscle: 0.45, weight: 0.66, height: 0.45 },
    skin: 'skins/onlytheghosts_middle_aged_eurasian_female/onlytheghosts_middle_aged_eurasian_female.mhmat',
    eyes: 'bluegreen', hair: 'hair/ponytail01', hairColor: [0.42, 0.26, 0.16, 0.9],
    clothes: [
      { path: 'clothes/elvs_ruffle_sleeve_peasant_blouse_1', texture: LINEN, uvScale: 2, color: [0.80, 0.74, 0.62, 0.3] },
      { path: 'clothes/toigo_bodice-style_top', texture: LEATHER, uvScale: 1.5, color: [0.30, 0.20, 0.14, 0.5] },
      { path: 'clothes/toigo_long_full_skirt', texture: CABAN, uvScale: 3, color: [0.24, 0.28, 0.30, 0.25] },
      { path: 'clothes/toigo_ankle_boots_female', color: [0.55, 0.42, 0.33] }],
    pose: clasped(8, 2),
  },
  torvald: { // guarda: thirties, mail over a tunic, leather cap, spear
    macro: { gender: 1, age: 0.54, muscle: 0.72, weight: 0.52, height: 0.62 },
    skin: 'skins/toigo_light_skin_male_freckles/toigo_light_skin_male_freckles.mhmat',
    eyes: 'blue', hair: 'hair/short04', hairColor: [0.75, 0.55, 0.35],
    clothes: [
      'clothes/rehmanpolanski_viking_pants', 'clothes/rehmanpolanski_viking_tunic', 'clothes/rehmanpolanski_viking_boots',
      { kind: 'beard', path: 'clothes/rehmanpolanski_beard_viking', color: [0.9, 0.7, 0.5] }],
    pose: [
      ...relaxedArm('l'),
      ['upperarm_r', [0, 0, 1], 36], ['upperarm_r', [1, 0, 0], -8], ['lowerarm_r', 'twist', -75], ['lowerarm_r', 'flex', 80],
      ...fingers('r', 70), ...head(6, 0)],
    props: [{ type: 'spear', bone: 'hand_r', offset: [0.0, -0.06, 0], wood: WOOD }],
  },
  solveig: { // herbalista: old, knitted sweater, long skirt, grey braid
    macro: { gender: 0, age: 0.86, muscle: 0.35, weight: 0.5, height: 0.38 },
    skin: 'skins/onlytheghosts_old_eurasian_female/onlytheghosts_old_eurasian_female.mhmat',
    eyes: 'grey', hair: 'hair/braid01', hairColor: [0.68, 0.66, 0.62, 0.45],
    clothes: [
      { path: 'clothes/janexx_old_female_sweater', texture: KNIT, uvScale: 3, color: [0.34, 0.38, 0.27, 0.4] },
      { path: 'clothes/toigo_long_full_skirt', texture: BOUCLE, uvScale: 3, color: [0.30, 0.22, 0.18, 0.3] },
      { path: 'clothes/toigo_ankle_boots_female', color: [0.45, 0.35, 0.28] }],
    pose: clasped(-12, 6),
  },
  halvard: { // estudioso da magia: sixties, lean, dark robe, a book
    macro: { gender: 1, age: 0.8, muscle: 0.3, weight: 0.38, height: 0.66 },
    skin: 'skins/onlytheghosts_old_eurasian_male/onlytheghosts_old_eurasian_male.mhmat',
    eyes: 'grey', hair: 'hair/short04', hairColor: [0.70, 0.69, 0.66, 1.2],
    clothes: [
      { path: 'clothes/donitz_monk_robe', color: [0.36, 0.38, 0.52, 0.5] },
      { path: 'clothes/toigo_ankle_boots_male', color: [0.4, 0.32, 0.26] },
      { kind: 'beard', path: 'clothes/culturalibre_faun_beard', color: [0.72, 0.71, 0.68, 1.0] }],
    pose: [
      ...relaxedArm('r'),
      ['upperarm_l', [0, 0, 1], -40], ['upperarm_l', [1, 0, 0], -10], ['lowerarm_l', 'twist', 75], ['lowerarm_l', 'flex', 72],
      ...fingers('l', 12), ['head', [1, 0, 0], 16], ['head', [0, 1, 0], -12]],
    props: [{ type: 'book', bone: 'hand_l', palm: true, lift: 0.03, size: [0.24, 0.17, 0.045], leather: LEATHER2 }],
  },
};
// The eight persons of the social yard (v0.6.5), who were boxes with a nose:
// people/yard_<key>.glb. Only pieces already cleared in assets/LICENSES.md §6,
// and the CC0 system skins; told apart by build, age, dye and hair.
const guardPose = [
  ...relaxedArm('l'),
  ['upperarm_r', [0, 0, 1], 36], ['upperarm_r', [1, 0, 0], -8], ['lowerarm_r', 'twist', -75], ['lowerarm_r', 'flex', 80],
  ...fingers('r', 70), ...head(-4, 0)];
const yard = {
  ingrid: { // guarda
    macro: { gender: 0, age: 0.5, muscle: 0.7, weight: 0.5, height: 0.6 },
    skin: 'skins/young_caucasian_female/young_caucasian_female.mhmat', eyes: 'blue', hair: 'hair/braid01', hairColor: [0.78, 0.62, 0.40, 0.8],
    clothes: ['clothes/rehmanpolanski_viking_pants', { path: 'clothes/rehmanpolanski_viking_tunic', texture: WOOL, uvScale: 3, color: [0.36, 0.14, 0.12, 0.35] },
              'clothes/rehmanpolanski_viking_boots'],
    pose: guardPose, props: [{ type: 'spear', bone: 'hand_r', offset: [0.0, -0.06, 0], wood: WOOD }],
  },
  leif: { // aldeão
    macro: { gender: 1, age: 0.45, muscle: 0.55, weight: 0.45, height: 0.6 },
    skin: 'skins/young_caucasian_male/young_caucasian_male.mhmat', eyes: 'blue', hair: 'hair/short02', hairColor: [0.62, 0.46, 0.30],
    clothes: [{ path: 'clothes/toigo_wool_pants', texture: WOOL, uvScale: 3, color: [0.36, 0.30, 0.22, 0.35] },
              { path: 'clothes/elvs_male_boho_top1', texture: LINEN, uvScale: 2, color: [0.52, 0.55, 0.42, 0.35] },
              { path: 'clothes/toigo_ankle_boots_male', color: [0.45, 0.34, 0.25] }],
    pose: relaxed(6, 0),
  },
  astrid: { // aldeã, fala com todos
    macro: { gender: 0, age: 0.5, muscle: 0.4, weight: 0.55, height: 0.42 },
    skin: 'skins/onlytheghosts_young_eurasian_female/onlytheghosts_young_eurasian_female.mhmat', eyes: 'brown', hair: 'hair/ponytail01', hairColor: [0.72, 0.56, 0.36, 0.9],
    clothes: [{ path: 'clothes/elvs_ruffle_sleeve_peasant_blouse_1', texture: LINEN, uvScale: 2, color: [0.82, 0.78, 0.66, 0.3] },
              { path: 'clothes/toigo_bodice-style_top', texture: LEATHER, uvScale: 1.5, color: [0.22, 0.26, 0.18, 0.5] },
              { path: 'clothes/toigo_long_full_skirt', texture: CABAN, uvScale: 3, color: [0.42, 0.20, 0.14, 0.3] },
              { path: 'clothes/toigo_ankle_boots_female', color: [0.5, 0.38, 0.3] }],
    pose: clasped(14, -2),
  },
  ulf: { // fora da lei
    macro: { gender: 1, age: 0.6, muscle: 0.75, weight: 0.45, height: 0.58 },
    skin: 'skins/middleage_caucasian_male/middleage_caucasian_male.mhmat', eyes: 'brown', hair: 'hair/short04', hairColor: [0.18, 0.14, 0.12],
    clothes: ['clothes/rehmanpolanski_viking_pants', { path: 'clothes/rehmanpolanski_viking_tunic', texture: LEATHER2, uvScale: 2, color: [0.12, 0.11, 0.10, 0.5] },
              'clothes/rehmanpolanski_viking_boots', { kind: 'beard', path: 'clothes/elvs_scruffy_beard1', color: [0.16, 0.12, 0.10, 0.8] }],
    pose: relaxed(-14, 8),
  },
  bjorn: { // ferreiro, dono das mercadorias
    macro: { gender: 1, age: 0.78, muscle: 0.8, weight: 0.75, height: 0.5 },
    skin: 'skins/jartur69_old_slavic_male_with_genitals_and_beard/jartur69_old_slavic_male_with_genitals_and_beard.mhmat',
    eyes: 'grey', hair: 'hair/short01', hairColor: [0.6, 0.58, 0.55, 1.0],
    clothes: [{ path: 'clothes/toigo_wool_pants', texture: WOOL, uvScale: 3, color: [0.22, 0.20, 0.18, 0.35] },
              { path: 'clothes/elvs_male_boho_top1', texture: LEATHER, uvScale: 1.5, color: [0.32, 0.22, 0.15, 0.45] },
              { path: 'clothes/toigo_ankle_boots_male', color: [0.35, 0.28, 0.22] },
              { kind: 'beard', path: 'clothes/rehmanpolanski_beard_viking', color: [0.62, 0.60, 0.56] }],
    pose: relaxed(0, 2),
  },
  hilda: { // aldeã ferida
    macro: { gender: 0, age: 0.82, muscle: 0.3, weight: 0.6, height: 0.36 },
    skin: 'skins/old_caucasian_female/old_caucasian_female.mhmat', eyes: 'bluegreen', hair: 'hair/bob02', hairColor: [0.75, 0.74, 0.72, 0.5],
    clothes: [{ path: 'clothes/janexx_old_female_sweater', texture: KNIT, uvScale: 3, color: [0.46, 0.26, 0.18, 0.4] },
              { path: 'clothes/toigo_long_full_skirt', texture: WOOL, uvScale: 3, color: [0.26, 0.26, 0.30, 0.3] },
              { path: 'clothes/toigo_ankle_boots_female', color: [0.4, 0.32, 0.26] }],
    pose: clasped(-6, 14),
  },
  sigrid: { // aldeã
    macro: { gender: 0, age: 0.6, muscle: 0.45, weight: 0.5, height: 0.5 },
    skin: 'skins/middleage_caucasian_female/middleage_caucasian_female.mhmat', eyes: 'grey', hair: 'hair/braid01', hairColor: [0.36, 0.24, 0.16, 0.9],
    clothes: [{ path: 'clothes/elvs_ruffle_sleeve_peasant_blouse_1', texture: LINEN, uvScale: 2, color: [0.70, 0.66, 0.56, 0.3] },
              { path: 'clothes/toigo_long_full_skirt', texture: BOUCLE, uvScale: 3, color: [0.20, 0.27, 0.36, 0.3] },
              { path: 'clothes/toigo_ankle_boots_female', color: [0.45, 0.35, 0.28] }],
    pose: relaxed(-8, 2),
  },
  tove: { // aldeã
    macro: { gender: 0, age: 0.42, muscle: 0.4, weight: 0.42, height: 0.48 },
    skin: 'skins/young_caucasian_female2/young_caucasian_female2.mhmat', eyes: 'blue', hair: 'hair/ponytail01', hairColor: [0.85, 0.72, 0.48, 0.8],
    clothes: [{ path: 'clothes/elvs_ruffle_sleeve_peasant_blouse_1', texture: LINEN, uvScale: 2, color: [0.74, 0.70, 0.60, 0.3] },
              { path: 'clothes/toigo_long_full_skirt', texture: CABAN, uvScale: 3, color: [0.30, 0.34, 0.22, 0.3] },
              { path: 'clothes/toigo_ankle_boots_female', color: [0.5, 0.4, 0.32] }],
    pose: clasped(10, 0),
  },
};
const names = [];
for (const [prefix, set] of [['npc', npcs], ['yard', yard]]) {
  for (const [k, s] of Object.entries(set)) {
    s.name = k; s.previewView = s.previewView || [0.9, -3.4, 1.2];
    fs.writeFileSync(`specs/${prefix}_${k}.json`, JSON.stringify(s, null, 1));
    names.push(prefix + '_' + k);
  }
}
console.log(names.join(' '));
