#include "PlayerUi.hpp"
#include "../social/SocialText.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace agi::sandbox {
namespace {
using ui::Rect; using math::Vec4;
constexpr Vec4 ink{.91f,.9f,.84f,1}, muted{.64f,.69f,.70f,1}, gold{.76f,.64f,.41f,1}, panel{.025f,.039f,.05f,.94f};
constexpr Vec4 red{.65f,.19f,.18f,1};
// The three resources, in rpg::Resource order: health, mana, stamina.
constexpr Vec4 barColors[3]{{.70f,.17f,.16f,1},{.21f,.42f,.72f,1},{.31f,.57f,.31f,1}};
constexpr f32 kBarHold = 1.6f;   // seconds a full, untouched bar stays before it starts to fade
constexpr f32 kBarFade = 0.7f;   // seconds the fade takes
constexpr f32 kBarRate = 14.0f;  // 1/s: how fast the drawn fill follows the resource
constexpr f32 kStatusSeconds = 4.5f, kMessageSeconds = 5.0f, kNoticeSeconds = 7.0f;

constexpr SelectionId magic(u32 id, u8 variant = 0) { return {SelectionDomain::Magic,id,variant}; }
constexpr MagicOption options[] = {
    {magic(100),Ability::Telekinesis,"Telecinese","Segure e mova um objeto com a mente.\nRoda: distância. Setas: rotação. E: arremessar.",1},
    {magic(101,0),Ability::GravityField,"Gravidade leve","Alivia o peso de tudo dentro do campo.",2},
    {magic(101,1),Ability::GravityField,"Gravidade intensa","Aumenta o peso de corpos dentro do campo.",2},
    {magic(101,2),Ability::GravityField,"Ausência de peso","Suspende a gravidade dentro do campo.",2},
    {magic(101,3),Ability::GravityField,"Gravidade invertida","Ergue os corpos ao inverter a gravidade.",2},
    {magic(101,4),Ability::GravityField,"Gravidade lateral","Redireciona a queda para o lado.",2},
    {magic(101,5),Ability::GravityField,"Atração","Puxa os corpos em direção ao centro.",2},
    {magic(101,6),Ability::GravityField,"Repulsão","Afasta os corpos do centro do campo.",2},
    {magic(102),Ability::EnergySlash,"Corte de energia","Projeta um corte com a lâmina.\nA manifestação viaja até atingir um obstáculo.",1},
    {magic(103),Ability::Enhancement,"Aprimoramento","Fortalece temporariamente o corpo.\nMelhora movimento, salto e força.",4},
    {magic(104),Ability::Fire,"Fogo","Aquece a matéria e pode iniciar uma chama.",3},
    {magic(105),Ability::Frost,"Gelo","Retira calor e pode congelar a água.",3},
    {magic(106),Ability::Lightning,"Raio","Descarrega energia em matéria condutora.",3},
    {magic(107),Ability::Water,"Água","Molha corpos e deixa água sobre o chão.",3},
    {magic(108),Ability::Wind,"Vento","Empurra os corpos numa coluna de vento.",3},
    {magic(109),Ability::Singularity,"Singularidade","Uma atração intensa, ampla e breve.\nExige controle e uma grande reserva de mana.",2},
    {magic(110,0),Ability::AnchoredZone,"Zona ancorada: fogo","Mantém uma fonte de calor no ponto escolhido.",3},
    {magic(110,1),Ability::AnchoredZone,"Zona ancorada: frio","Mantém uma fonte de frio no ponto escolhido.",3},
    {magic(111),Ability::Reorientation,"Reorientação gravitacional","Sua gravidade passa a apontar para a superfície na mira:\nvocê cai até ela e anda nela. Custa mana enquanto durar.",2}
};
constexpr std::string_view categories[]{"Todas","Manipulação","Gravidade","Elementos","Aprimoramentos","Favoritos"};
struct LabItem { std::string_view label; LabAction action; };
// The list shows eleven rows at a time: what a delivery adds for a person to
// try goes at the top, where opening the page shows it. (v0.6.6 first put the
// collision bench last, five screens down, and the owner could not find it.)
constexpr LabItem labs[]{
    {"Bancada de gravidade (v0.6.7B): ir até lá",LabAction::GravityBench},
    {"Gravidade: próxima estação (sete)",LabAction::GravityStation},
    {"Gravidade: para a superfície na mira (G)",LabAction::GravityAim},
    {"Gravidade: voltar à do mundo (H)",LabAction::GravityRelease},
    {"Gravidade: próxima intensidade (N)",LabAction::GravityStrength},
    {"Gravidade: seguir o chão liga/desliga (J)",LabAction::GravitySurface},
    {"Gravidade: mudar sozinha a cada 2,5 s",LabAction::GravitySequence},
    {"Gravidade: repor alvos e caixotes",LabAction::GravityReset},
    {"Bancada da lâmina (v0.6.7A): ir até lá",LabAction::BladeBench},
    {"Lâmina: próxima estação (sete)",LabAction::BladeStation},
    {"Lâmina: repor portas, alvos e objetos",LabAction::BladeReset},
    {"Lâmina: espada sólida liga/desliga",LabAction::BladeSolid},
    {"Bancada de colisão (v0.6.6): ir até lá",LabAction::CollisionBench},
    {"Bancada: tiro varrido (para na placa)",LabAction::BenchShotSwept},
    {"Bancada: tiro com subpassos (atravessa)",LabAction::BenchShotSubsteps},
    {"Bancada: trancar ou destrancar a porta 3",LabAction::BenchLock},
    {"Bancada: virar a alavanca da grade",LabAction::BenchLever},
    {"Entrada do vilarejo",LabAction::Gate},{"Praça central",LabAction::Square},{"Salão nórdico",LabAction::Longhouse},
    {"Arena de combate",LabAction::Arena},{"Círculo Rúnico",LabAction::Circle},{"Área de Elementos",LabAction::Elements},{"Bancada de Progressão",LabAction::Progression},
    {"Forja: armas e armaduras",LabAction::Forge},{"Mercado: consumíveis",LabAction::Market},
    {"Estação de ensinamentos",LabAction::Teach},{"Estação de treinamento",LabAction::Train},{"Estação de ressonância",LabAction::Resonance},{"Estação do vestígio",LabAction::Vestige},
    {"Receber golpe físico de teste",LabAction::Blow},{"Recuperar vida",LabAction::Heal},{"Restaurar recursos",LabAction::Restore},{"Esvaziar mana e stamina",LabAction::Drain},{"Reiniciar experimentos / reviver",LabAction::Reset},
    {"Perfil: bancada",LabAction::Bench},{"Perfil: iniciante",LabAction::Novice},{"Perfil: experiente",LabAction::Veteran},
    {"Próximo conjunto de atributos",LabAction::Build},{"Aplicar efeito temporário",LabAction::Effect},{"Próximo projétil dos emissores",LabAction::Emitter},
    {"Receber kit de itens (bancada)",LabAction::ItemKit},{"Legados: estudar um objeto (bancada)",LabAction::Study},
    {"Pátio social: testemunhas e reputação",LabAction::SocialYard},{"Estado social: quem sabe o quê",LabAction::SocialPage},
    {"Social: uma rodada de conversas (boatos)",LabAction::Gossip},{"Social: Ulf culpa outro pelo que você fez",LabAction::FalseRumour},
    {"Social: Ulf ataca Hilda",LabAction::OutlawHilda},{"Social: Ulf ataca você",LabAction::OutlawYou},{"Social: apagar o estado social",LabAction::ClearSocial},
    {"Recarregar cenário",LabAction::Reload},{"Salvar progressão, inventário e estado social",LabAction::Save},{"Carregar progressão, inventário e estado social",LabAction::Load},
    {"Criar barril na mira",LabAction::Barrel},{"Criar caixote na mira",LabAction::Crate},{"Criar banco na mira",LabAction::Stool},
    {"Alternar gravidade global",LabAction::Gravity},{"Impulso vertical",LabAction::Launch},{"Alternar câmera lenta",LabAction::Slow},
    {"Campo de visão",LabAction::Fov},{"Sensibilidade do mouse",LabAction::Sensitivity},{"Inverter câmera Y",LabAction::Invert},
    {"Oscilação ao caminhar",LabAction::Bob},{"Trocar ombro da câmera",LabAction::Shoulder},{"Limite de FPS",LabAction::FrameCap},
    {"VSync",LabAction::Vsync},{"Frustum culling",LabAction::Culling},{"Colisores físicos",LabAction::Colliders}
};

const MagicOption* equipped(const ArcanaGame& game) {
    for (const auto& o : options) if (o.ability == game.ability() &&
        (o.ability != Ability::GravityField || o.id.variant == static_cast<u8>(game.fieldVariant())) &&
        (o.ability != Ability::AnchoredZone || o.id.variant == (game.zoneElement() == arcana::Element::Fire ? 0 : 1))) return &o;
    return nullptr;
}
constexpr Vec4 fade(Vec4 color, f32 alpha) noexcept { color.w *= alpha; return color; }
constexpr std::string_view itemTabs[]{"Tudo","Armas","Armaduras","Consumíveis","Diversos"};
constexpr std::string_view kindLabels[]{"Arma","Armadura","Consumível","Diversos"};
constexpr std::string_view resourceLabels[]{"vida","mana","stamina"};
// One property of an item as the player reads it: "defesa física  +22",
// "velocidade  -6%", "resistência a frio  +40%". The number is the definition's.
void modifierLine(char* out, usize size, const inventory::Modifier& m) {
    const auto name=rpg::statName(m.stat);
    const bool share=m.op==rpg::ModifierOp::Percent || m.stat>=rpg::Stat::ResistSlashing || m.stat==rpg::Stat::PhysicalPower || m.stat==rpg::Stat::ArcanePower;
    if (share) std::snprintf(out,size,"%.*s  %+.0f%%",static_cast<int>(name.size()),name.data(),m.magnitude*100);
    else std::snprintf(out,size,"%.*s  %+.0f",static_cast<int>(name.size()),name.data(),m.magnitude);
}
// "1".."8" for the digit row, "N0".."N9" for the numeric keypad.
const char* keyLabel(Key key, char* out, usize size) {
    const u32 code = static_cast<u32>(key);
    if (code >= 96) std::snprintf(out, size, "N%u", code - 96u);
    else std::snprintf(out, size, "%c", static_cast<char>(code));
    return out;
}
// Text on the world: a dark copy one pixel down and right keeps it legible on
// snow, sky and night alike without a panel behind it.
void label(ui::Canvas& c, f32 x, f32 y, std::string_view text, f32 size, Vec4 color) {
    c.text(x+1, y+1, text, size, {0,0,0,.72f*color.w});
    c.text(x, y, text, size, color);
}
constexpr f32 kChipHeight = 20, kChipText = 13;
f32 chipWidth(const ui::Canvas& c, std::string_view key) { return std::max(kChipHeight, c.textWidth(key, kChipText) + 12); }
// A key as the player finds it on the keyboard. Returns the width drawn.
f32 chip(ui::Canvas& c, f32 x, f32 y, std::string_view key, f32 alpha = 1) {
    const f32 width = chipWidth(c, key);
    c.rect({x, y, width, kChipHeight}, {.02f,.03f,.04f,.72f*alpha});
    c.frame({x, y, width, kChipHeight}, 1, fade(gold, .62f*alpha));
    c.text(x + (width - c.textWidth(key, kChipText))*.5f, y + 1.2f, key, kChipText, fade(ink, alpha));
    return width;
}
// Key and what it does, centred on cx. Up to three pairs on one line.
struct Hint { std::string_view key, text; };
void prompt(ui::Canvas& c, f32 cx, f32 y, std::span<const Hint> hints, f32 size = 16) {
    constexpr f32 gap = 20, pad = 8;
    f32 total = -gap;
    for (const auto& hint : hints) total += chipWidth(c, hint.key) + pad + c.textWidth(hint.text, size) + gap;
    f32 x = cx - total*.5f;
    for (const auto& hint : hints) {
        x += chip(c, x, y, hint.key) + pad;
        label(c, x, y + kChipHeight*.5f - size*.68f, hint.text, size, ink);
        x += c.textWidth(hint.text, size) + gap;
    }
}
void centred(ui::Canvas& c, f32 cx, f32 y, std::string_view text, f32 size, Vec4 color) {
    label(c, cx - c.textWidth(text, size)*.5f, y, text, size, color);
}
// One resource: a thin bar on the world, no number and no name. `anchor` says
// which end the fill keeps: -1 left, 0 both (it shrinks to the middle), 1 right.
void bar(ui::Canvas& c, Rect r, f32 fill, int anchor, Vec4 color, f32 alpha, f32 refusalAge) {
    if (!(alpha > 0)) return;
    c.rect({r.x-2, r.y-2, r.w+4, r.h+4}, {0,0,0,.26f*alpha});       // soft dark halo: legible on a bright ground
    c.rect(r, {.02f,.026f,.032f,.60f*alpha});                       // the empty track
    const f32 width = r.w * std::clamp(fill, 0.f, 1.f);
    const f32 x = anchor < 0 ? r.x : anchor > 0 ? r.x + r.w - width : r.x + (r.w - width)*.5f;
    c.rect({x, r.y, width, r.h}, fade(color, alpha));
    c.rect({x, r.y, width, 1}, {1,1,1,.16f*alpha});                 // a light edge on top of the fill
    const f32 flash = std::clamp(1.f - refusalAge, 0.f, 1.f);       // an action was refused for want of this
    const Vec4 outline{.86f + (gold.x-.86f)*flash, .84f + (gold.y-.84f)*flash, .78f + (gold.z-.78f)*flash, (.30f + .65f*flash)*alpha};
    c.frame({r.x-1, r.y-1, r.w+2, r.h+2}, 1, outline);
}
// Small original geometric sigils: consistent strokes, no imported assets.
void icon(ui::Canvas& c, f32 x, f32 y, u32 kind, f32 size, Vec4 color) {
    c.rect({x+size*.45f,y,size*.1f,size},color);
    c.rect({x,y+size*.45f,size,size*.1f},color);
    if (kind%3 != 0) { c.rect({x+size*.15f,y+size*.15f,size*.7f,2},color); c.rect({x+size*.15f,y+size*.8f,size*.7f,2},color); }
    if (kind%3 != 1) { c.rect({x+size*.15f,y+size*.15f,2,size*.7f},color); c.rect({x+size*.8f,y+size*.15f,2,size*.7f},color); }
}
} // namespace

std::span<const MagicOption> magicOptions() noexcept { return options; }
bool UiInputGate::update(const InputSystem& input,const GamepadState& pad,bool consumed,bool paused) noexcept {
    if (consumed || paused) { m_waitNeutral=true; return true; }
    if (!m_waitNeutral) return false;
    bool held=pad.buttons!=0;
    for (usize i=0;i<InputSystem::kKeyCount;++i) held |= input.isKeyDown(static_cast<Key>(i));
    for (usize i=0;i<InputSystem::kButtonCount;++i) held |= input.isMouseButtonDown(static_cast<MouseButton>(i));
    for (f32 axis:pad.axes) held |= std::abs(axis)>.15f;
    // The neutral frame is still flushed: a down+up click in this frame is
    // not a new gameplay click simply because the final device level is up.
    m_waitNeutral=held;
    return true;
}
const MagicOption* findMagic(SelectionId id) noexcept { for (const auto& o : options) if (o.id == id) return &o; return nullptr; }
PlayerUi::PlayerUi() { configureInput(); }
void PlayerUi::configureInput() {
    m_input = InputMap{Count,0};
    auto key = [&](Action a, Key k) { m_input.bindAction(a, ButtonBinding::key(k)); };
    auto pad = [&](Action a, GamepadButton b) { m_input.bindAction(a, ButtonBinding::pad(b)); };
    key(Magic,Key::M); key(Favorites,Key::Q); key(Equipment,Key::X); key(Laboratory,Key::F10); key(Back,Key::Escape);
    key(Up,Key::Up); key(Down,Key::Down); key(Left,Key::Left); key(Right,Key::Right); key(Accept,Key::Enter); key(Favorite,Key::F);
    key(ScaleUp,Key::Equals); key(ScaleDown,Key::Minus); key(Quiet,Key::H);
    key(Inventory,Key::I); key(Drop,Key::R); key(Accept,Key::E); pad(Drop,GamepadButton::Y);
    pad(Magic,GamepadButton::Back); pad(Favorites,GamepadButton::LeftShoulder); pad(Back,GamepadButton::Start);
    pad(Up,GamepadButton::DpadUp); pad(Down,GamepadButton::DpadDown); pad(Left,GamepadButton::DpadLeft); pad(Right,GamepadButton::DpadRight);
    pad(Accept,GamepadButton::A); pad(Favorite,GamepadButton::X);
    for (u16 i=0; i<8; ++i) key(static_cast<Action>(Slot0+i),m_keys[i]);
}
void PlayerUi::open(UiPage page) noexcept { m_page=page; m_focus=0; m_scroll=0; m_notice={}; }
void PlayerUi::setScale(f32 s) noexcept { if (std::isfinite(s)) { m_scale=std::clamp(s,.85f,1.25f); m_dirty=true; } }
bool PlayerUi::favorite(SelectionId id) const noexcept { return id.definition && std::find(m_favorites.begin(),m_favorites.end(),id)!=m_favorites.end(); }
bool PlayerUi::toggleFavorite(SelectionId id) noexcept {
    if (!findMagic(id)) return false;
    for (auto& f : m_favorites) if (f==id) { f={}; for (auto& s : m_slots) if (s==id) s={}; m_dirty=true; return true; }
    for (auto& f : m_favorites) if (!f.definition) { f=id; m_dirty=true; return true; }
    return false;
}
bool PlayerUi::assign(usize slot,SelectionId id) noexcept {
    if (slot>=m_slots.size() || !findMagic(id)) return false;
    if (!favorite(id)) toggleFavorite(id);
    for (auto& s : m_slots) if (s==id) s={};
    m_slots[slot]=id; m_dirty=true; return true;
}
bool PlayerUi::activate(usize slot, ArcanaGame& game) {
    if (slot>=m_slots.size()) return false;
    const auto* option = findMagic(m_slots[slot]);
    return option && game.equipAbility(option->ability,option->id.variant);
}
LabAction PlayerUi::takeLabAction() noexcept { const auto result=m_lab; m_lab=LabAction::None; return result; }
void PlayerUi::setStatus(std::string_view text) noexcept {
    usize length = std::min(text.size(), m_status.size());
    // Never cut a UTF-8 sequence in two.
    while (length > 0 && length < text.size() && (static_cast<u8>(text[length]) & 0xC0u) == 0x80u) --length;
    std::memcpy(m_status.data(), text.data(), length);
    m_statusLength = length;
    m_statusAge = 0;
}
void PlayerUi::setContext(std::string_view text) noexcept {
    usize length = std::min(text.size(), m_context.size());
    while (length > 0 && length < text.size() && (static_cast<u8>(text[length]) & 0xC0u) == 0x80u) --length;
    std::memcpy(m_context.data(), text.data(), length);
    m_contextLength = length;
}
void PlayerUi::rebuild(const ArcanaGame& game) noexcept {
    m_count=0;
    if (m_page==UiPage::Equipment || m_page==UiPage::Inventory) {
        // What is carried, in the order it was acquired: weapons only on the quick page, one category on the full one.
        const u8 want=m_page==UiPage::Equipment ? u8{1} : m_itemCategory;
        for (const auto& entry : game.inventory().items(kPlayerHolder)) {
            const auto* def=game.inventory().catalog().find(entry.def);
            if (!def || (want && static_cast<u8>(def->kind)+1!=want)) continue;
            if (m_count<static_cast<i32>(m_items.size())) m_items[static_cast<usize>(m_count++)]=entry.id;
        }
    }
    else if (m_page==UiPage::Laboratory) m_count=static_cast<i32>(std::size(labs));
    else if (m_page==UiPage::Social) m_count=static_cast<i32>(game.society().people().size());
    else if (m_page==UiPage::Pause) m_count=m_gameMode ? 6 : 7; // the game's pause has no laboratory
    else for (const auto& o : options) {
        if (!game.abilityEntry(o.ability,o.id.variant).known) continue;
        if ((m_page==UiPage::Favorites || m_category==5) && !favorite(o.id)) continue;
        if (m_page!=UiPage::Favorites && m_category>0 && m_category<5 && o.category!=m_category) continue;
        m_rows[static_cast<usize>(m_count++)]=&o;
    }
    m_focus=std::clamp(m_focus,0,std::max(0,m_count-1));
    m_scroll=std::clamp(m_scroll,0,std::max(0,m_count-m_visible));
}
void PlayerUi::select(ArcanaGame& game) {
    if (!m_count || m_page==UiPage::Social) return; // the social page is read, not acted on
    if (m_page==UiPage::Equipment || m_page==UiPage::Inventory) {
        // The item's own action: equipment goes on (or comes off), a consumable is used. The game decides and says.
        m_notice=game.activateItem(m_items[static_cast<usize>(m_focus)]).note; rebuild(game); return;
    }
    if (m_page==UiPage::Laboratory) { m_lab=labs[m_focus].action; open(UiPage::None); return; }
    if (m_page==UiPage::Pause) {
        constexpr UiPage pages[]{UiPage::None,UiPage::Magic,UiPage::Favorites,UiPage::Equipment,UiPage::Inventory,UiPage::Laboratory,UiPage::None};
        const i32 entry=(m_gameMode && m_focus>=5) ? m_focus+1 : m_focus;
        if (entry==6) m_lab=LabAction::Quit;
        open(pages[entry]); return;
    }
    const auto& o=*m_rows[m_focus];
    m_notice=game.equipAbility(o.ability,o.id.variant) ? "Magia equipada. Feche o menu e use F para conjurar." : "Técnica desconhecida.";
}
bool PlayerUi::update(const InputSystem& input,const GamepadState& pad,f32 dt,ArcanaGame& game,bool enabled) {
    const bool was=paused();
    m_input.update(input,pad,dt,enabled);
    auto press=[&](Action a) { return m_input.wasPressed(a); };
    if (enabled && m_rebind>=0) {
        for (const auto& event:input.frameEvents()) if (!event.mouse && event.down) {
            if (event.code==static_cast<u16>(Key::Escape)) { m_rebind=-1; m_notice={}; return true; }
            if (!((event.code>=49 && event.code<=56) || (event.code>=96 && event.code<=105))) continue;
            const usize slot=static_cast<usize>(m_rebind); const Key replacement=static_cast<Key>(event.code);
            for (usize i=0;i<8;++i) if (i!=slot && m_keys[i]==replacement) m_keys[i]=m_keys[slot];
            m_keys[slot]=replacement; m_rebind=-1; m_dirty=true; configureInput(); m_notice="Tecla do atalho atualizada.";
            return true;
        }
        return true;
    }
    if (m_page==UiPage::Dialogue) return updateDialogue(input,game,enabled);
    if (press(Back)) open(was ? UiPage::None : UiPage::Pause);
    else if (press(Magic)) open(m_page==UiPage::Magic ? UiPage::None : UiPage::Magic);
    else if (press(Favorites)) open(m_page==UiPage::Favorites ? UiPage::None : UiPage::Favorites);
    else if (press(Equipment)) open(m_page==UiPage::Equipment ? UiPage::None : UiPage::Equipment);
    else if (press(Inventory)) open(m_page==UiPage::Inventory ? UiPage::None : UiPage::Inventory);
    else if (!m_gameMode && press(Laboratory)) open(m_page==UiPage::Laboratory ? UiPage::None : UiPage::Laboratory);
    if (!paused()) {
        if (!was) for (u16 i=0;i<8;++i) if (press(static_cast<Action>(Slot0+i))) activate(i,game);
        return was;
    }
    rebuild(game);
    if (press(ScaleUp)) setScale(m_scale+.05f);
    if (press(ScaleDown)) setScale(m_scale-.05f);
    if (press(Quiet)) { m_quiet=!m_quiet; m_dirty=true; }
    if (m_page==UiPage::Magic && (press(Left)||press(Right))) { m_category=static_cast<u8>((m_category+(press(Right)?1:5))%6); m_focus=m_scroll=0; rebuild(game); }
    if (m_page==UiPage::Inventory && (press(Left)||press(Right))) { m_itemCategory=static_cast<u8>((m_itemCategory+(press(Right)?1:4))%5); m_focus=m_scroll=0; rebuild(game); }
    if (press(Up)) m_focus=std::max(0,m_focus-1);
    if (press(Down)) m_focus=std::min(std::max(0,m_count-1),m_focus+1);
    const auto mouse=input.mousePosition(); const f32 mx=mouse.x/m_drawScale,my=mouse.y/m_drawScale;
    m_mouseX=mx; m_mouseY=my;
    const bool click=enabled && input.wasMouseButtonPressed(MouseButton::Left);
    if (enabled && input.wasMouseButtonPressed(MouseButton::Right)) for (usize i=0;i<8;++i) {
        if (m_slotButtons[i].contains(mx,my)) { m_rebind=static_cast<i32>(i); m_notice="Nova tecla: 1 a 8 ou teclado numérico. Esc cancela."; return true; }
    }
    if (enabled && m_page==UiPage::Magic && my>=102 && my<142 && mx>=32 && mx<32+m_tabWidth*6 && click) {
        m_category=static_cast<u8>((mx-32)/m_tabWidth); m_focus=m_scroll=0; rebuild(game);
    }
    if (enabled && m_page==UiPage::Inventory && my>=102 && my<142 && mx>=32 && mx<32+m_tabWidth*5 && click) {
        m_itemCategory=static_cast<u8>((mx-32)/m_tabWidth); m_focus=m_scroll=0; rebuild(game);
    }
    if (enabled && m_list.contains(mx,my)) {
        if (input.scrollDelta()!=0) m_scroll=std::clamp(m_scroll-static_cast<i32>(input.scrollDelta()*3),0,std::max(0,m_count-m_visible));
        if (input.mouseDelta().lengthSquared()>0 || click) m_focus=std::clamp(m_scroll+static_cast<i32>((my-m_list.y)/m_rowHeight),0,std::max(0,m_count-1));
        if (click) select(game);
    }
    if (press(Up)||press(Down)) m_scroll=std::clamp(m_scroll,std::max(0,m_focus-m_visible+1),m_focus);
    if (press(Accept)) select(game);
    if (click && m_equipButton.contains(mx,my)) select(game);
    if (click && m_backButton.contains(mx,my)) { open(UiPage::None); return true; }
    if ((m_page==UiPage::Equipment || m_page==UiPage::Inventory) && m_count && (press(Drop) || (click && m_favoriteButton.contains(mx,my)))) {
        // One of it on the ground in front of the player; with Shift, the whole stack.
        const auto id=m_items[static_cast<usize>(m_focus)]; const auto* entry=game.inventory().item(kPlayerHolder,id);
        m_notice=game.dropItem(id,entry && input.isKeyDown(Key::Shift) ? entry->count : 1u).note; rebuild(game);
    }
    if (m_page==UiPage::Magic || m_page==UiPage::Favorites) {
        if (m_count && (press(Favorite) || (click && m_favoriteButton.contains(mx,my)))) { toggleFavorite(m_rows[m_focus]->id); rebuild(game); }
        if (m_count) for (u16 i=0;i<8;++i) if (press(static_cast<Action>(Slot0+i))) { assign(i,m_rows[m_focus]->id); m_notice="Favorito associado ao atalho."; }
        if (m_count && click) for (usize i=0;i<8;++i) if (m_slotButtons[i].contains(mx,my)) { assign(i,m_rows[m_focus]->id); m_notice="Favorito associado ao atalho."; }
    }
    return true;
}

// ---- HUD ------------------------------------------------------------------------------
Rect PlayerUi::barRect(rpg::Resource resource, f32 width, f32 height) noexcept {
    // Same size, same line; mana left, health centre, stamina right. Proportional
    // to the canvas, so the three keep their places at any resolution and aspect.
    const f32 length = std::clamp(width*.2f, 170.f, 300.f);
    const f32 side   = std::max(36.f, width*.05f);
    const f32 x = resource==rpg::Resource::Mana ? side : resource==rpg::Resource::Stamina ? width-side-length : (width-length)*.5f;
    return {x, height-36, length, 7};
}
void PlayerUi::advance(f32 dt, const ArcanaGame& game) noexcept {
    dt = std::isfinite(dt) ? std::clamp(dt, 0.f, .25f) : 0.f;
    for (usize i=0; i<3; ++i) {
        const auto resource = static_cast<rpg::Resource>(i);
        const f32 current = game.rpg().resource(game.player(),resource), maximum = game.rpg().resourceMax(game.player(),resource);
        const f32 fill = maximum>0 ? std::clamp(current/maximum,0.f,1.f) : 0.f;
        if (!m_barInit) { m_barShown[i]=fill; m_barLast[i]=current; }
        // Spent, hurt, recovering or refused: the bar is there at once, whole.
        const bool changed = std::abs(current-m_barLast[i]) > 1e-4f*std::max(1.f,maximum);
        if (fill<.999f || changed || game.refusalAge(resource)<1) { m_barIdle[i]=0; m_barAlpha[i]=1; }
        else if ((m_barIdle[i]+=dt) > kBarHold) m_barAlpha[i]=std::max(0.f,m_barAlpha[i]-dt/kBarFade);
        m_barShown[i] += (fill-m_barShown[i])*(1-std::exp(-dt*kBarRate));
        if (std::abs(fill-m_barShown[i])<.0005f) m_barShown[i]=fill;
        m_barLast[i]=current;
    }
    // What was just equipped is lit for a moment (what the game starts with is not news).
    const auto* now=equipped(game);
    m_magicAge = !m_barInit ? 1000 : now==m_lastMagic ? m_magicAge+dt : 0; m_lastMagic=now;
    const auto weaponNow=game.inventory().equipped(kPlayerHolder,inventory::EquipSlot::MainHand);
    m_swordAge = !m_barInit ? 1000 : weaponNow==m_lastWeapon ? m_swordAge+dt : 0; m_lastWeapon=weaponNow;
    m_barInit=true;
    m_statusAge += dt;
    m_playTime  += dt;
}
void PlayerUi::drawHud(ui::Canvas& c,const ArcanaGame& game,const PhysicsWorld& world) {
    const f32 w=c.width(),h=c.height();
    char buf[320]{};
    constexpr int anchors[3]{0,-1,1};
    for (usize i=0;i<3;++i) {
        const auto resource=static_cast<rpg::Resource>(i);
        bar(c,barRect(resource,w,h),m_barShown[i],anchors[i],barColors[i],m_barAlpha[i],game.refusalAge(resource));
    }
    // What is in the hands, beside the key that changes it.
    // The game shows its keys while the player starts out; after that the HUD is the bars and
    // what just changed (the laboratory keeps everything on screen).
    const bool starting=m_playTime<45.f;
    // In the game the loadout's keys are never on screen (the pause menu lists them); the four
    // corner keys are, while the player starts out.
    const bool hints=m_keyHints && !m_quiet && !m_gameMode;
    const bool cornerHints=m_keyHints && !m_quiet && (!m_gameMode || starting);
    const f32 left=28; f32 y=22;
    auto loadout=[&](std::string_view key,std::string_view name,f32 age) {
        if (m_gameMode && age>=6.f) return; // the game shows what is in the hands when it changes
        const f32 x=hints ? left+chip(c,left,y,key)+9 : left;
        label(c,x,y+kChipHeight*.5f-17*.68f,name,17,age<1.4f ? gold : ink);
        y+=27;
    };
    const auto* eq=equipped(game);
    loadout("M",eq ? eq->name : std::string_view{"Sem magia"},m_magicAge);
    if (hints) {
        // Under its name, the two keys that act on it: equipping is not casting,
        // and nothing else on the screen says which key does.
        f32 x=left+kChipHeight+9;
        for (const Hint hint : {Hint{"F","conjurar"},Hint{"R","encerrar"}}) {
            x+=chip(c,x,y-3,hint.key)+6;
            label(c,x,y-3+kChipHeight*.5f-14*.68f,hint.text,14,muted);
            x+=c.textWidth(hint.text,14)+14;
        }
        y+=27;
    }
    // What is in the hand, as the character knows it (an item of the inventory since v0.6.4).
    const auto hand=game.inventory().present(kPlayerHolder,game.inventory().equipped(kPlayerHolder,inventory::EquipSlot::MainHand));
    const std::string_view sword=hand.valid ? hand.name : std::string_view{"Mãos vazias"};
    if (game.sword()==Sword::Absorber) {
        std::snprintf(buf,sizeof(buf),"%.*s  ·  energia %.0f / %.0f",static_cast<int>(sword.size()),sword.data(),game.charge(),game.absorberCapacity());
        loadout("X",buf,m_swordAge);
    } else loadout("X",sword,m_swordAge);
    if (hints) {
        const f32 x=left+chip(c,left,y,"Q")+9;
        label(c,x,y+kChipHeight*.5f-14*.68f,"Favoritos  ·  1 a 8 equipam",14,muted);
        y+=27;
    }
    if (cornerHints) {
        f32 right=w-28;
        auto corner=[&](std::string_view key,std::string_view text) {
            right-=c.textWidth(text,14); label(c,right,22+kChipHeight*.5f-14*.68f,text,14,muted);
            right-=7+chipWidth(c,key); chip(c,right,22,key); right-=20;
        };
        if (!m_gameMode) corner("F10","Laboratório");
        corner("Esc","Pausa"); corner("I","Inventário"); corner("Alt","Esquiva"); // v0.6.7D
    }
    // Carrying more than the body takes: said for as long as it lasts.
    if (game.inventory().burdened(kPlayerHolder)) {
        std::snprintf(buf,sizeof(buf),"Sobrecarregado  ·  %.1f / %.1f kg",game.inventory().weight(kPlayerHolder),game.inventory().capacity(kPlayerHolder));
        label(c,left,y+4,buf,15,{.87f,.42f,.30f,1}); y+=25;
    }
    // What is being sustained or is running out, under the loadout.
    y+=6;
    if (m_contextLength) { label(c,left,y,std::string_view{m_context.data(),m_contextLength},15,gold); y+=23; }
    if (game.isHolding()) {
        const auto* held=game.arcana().get(game.hold());
        std::snprintf(buf,sizeof(buf),"Telecinese  ·  %.1f mana/s",game.holdManaPerSecond(held?held->load:0));
        label(c,left,y,buf,15,gold); y+=23;
    }
    for (const auto& effect:game.rpg().effects()) if (effect.desc.target==game.player() && !(effect.desc.flags&rpg::kEffectWorn) && y<h*.45f) { // what is worn is not news
        const auto name=rpg::statName(effect.desc.stat);
        std::snprintf(buf,sizeof(buf),"%.*s  ·  %.1f s",static_cast<int>(name.size()),name.data(),effect.remaining);
        label(c,left,y,buf,15,gold); y+=23;
    }
    for (const auto& manifestation:game.arcana().manifestations()) {
        if (manifestation.owner!=game.playerCaster() || manifestation.duration<=0 || y>=h*.45f) continue;
        const char* name=manifestation.kind==arcana::ManifestationKind::GravityField?"Campo gravitacional":
            manifestation.kind==arcana::ManifestationKind::Enhancement?"Aprimoramento":
            manifestation.kind==arcana::ManifestationKind::GravityShift?"Reorientação":"Manifestação";
        std::snprintf(buf,sizeof(buf),"%s  ·  %.1f s",name,std::max(0.f,manifestation.duration-manifestation.age));
        label(c,left,y,buf,15,gold); y+=23;
    }
    // The crosshair, and what the thing under it answers to.
    const f32 cx=std::floor(w*.5f),cy=std::floor(h*.5f);
    c.rect({cx-6,cy-1,13,3},{0,0,0,.34f}); c.rect({cx-1,cy-6,3,13},{0,0,0,.34f});
    c.rect({cx-5,cy,11,1},{1,1,1,.82f}); c.rect({cx,cy-5,1,11},{1,1,1,.82f});
    const f32 below=cy+34;
    if (game.isDefeated()) {
        centred(c,cx,h*.34f,"Derrotado",30,{.87f,.30f,.27f,1});
        if (m_gameMode) { const Hint revive[]{{"Enter","Despertar"}}; prompt(c,cx,h*.34f+52,revive); }
        else if (m_keyHints) { const Hint revive[]{{"F10","Laboratório: reiniciar experimentos"}}; prompt(c,cx,h*.34f+52,revive); }
    } else if (game.aimedStation()) {
        if (m_keyHints) { const Hint use[]{{"E","Usar estação"}}; prompt(c,cx,below,use); }
    } else if (const auto talker=game.aimedPerson(); talker!=identity::kNoCharacter && game.dialogue().available(talker)) {
        // An inhabitant (First Playable): a name and a trade, as one sees a person; E talks.
        const auto* speaker=game.dialogue().book().find(talker);
        std::snprintf(buf,sizeof(buf),"%.*s  ·  %.*s",static_cast<int>(speaker->name.size()),speaker->name.data(),
                      static_cast<int>(speaker->occupation.size()),speaker->occupation.data());
        centred(c,cx,below,buf,17,ink);
        if (m_keyHints) { const Hint talk[]{{"E","Conversar"}}; prompt(c,cx,below+26,talk); }
    } else if (const auto who=game.aimedPerson(); who!=identity::kNoCharacter) {
        // A person of the social yard (v0.6.5): who, how they are, and what E would do. Asked, never decided here.
        const auto& society=game.society();
        const auto* info=findPerson(who);
        const auto combatant=society.combatantOf(who);
        const auto name=society.registry().nameOf(who);
        const std::string_view role=info ? info->role : std::string_view{};
        std::snprintf(buf,sizeof(buf),"%.*s  ·  %.*s  ·  %.0f / %.0f",static_cast<int>(name.size()),name.data(),static_cast<int>(role.size()),role.data(),
                      game.rpg().resource(combatant,rpg::Resource::Health),game.rpg().resourceMax(combatant,rpg::Resource::Health));
        centred(c,cx,below,buf,16,ink);
        if (m_keyHints) {
            const SocialAction offer=society.offerFor(who);
            const std::string_view what=offer==SocialAction::Returned?"Devolver o que é dele":offer==SocialAction::Helped?"Dar algo que cura":offer==SocialAction::Talked?"Conversar":"Caído";
            const Hint talk[]{{"E",what}}; if (offer!=SocialAction::Refused) prompt(c,cx,below+26,talk);
        }
    } else if (const auto* target=game.aimedTarget(world)) {
        const auto* actor=game.rpg().get(target->combatant);
        if (actor) std::snprintf(buf,sizeof(buf),"%s  ·  %.0f / %.0f",target->label.c_str(),actor->resource(rpg::Resource::Health),actor->resourceMax(rpg::Resource::Health));
        else std::snprintf(buf,sizeof(buf),"%s",target->label.c_str());
        centred(c,cx,below,buf,16,ink);
    } else if (game.isHolding()) {
        if (m_keyHints) {
            const Hint held[]{{"E","Arremessar"},{"F","Soltar"}}; prompt(c,cx,below,held);
            centred(c,cx,below+28,"Roda: distância    Setas: girar",14,muted);
        }
    } else if (const auto seen=game.inventory().present(kPlayerHolder,game.aimedItem()); seen.valid) {
        // An item within reach: what the character takes it for, and how many lie there.
        const auto* lying=game.inventory().loose(game.aimedItem());
        if (lying && lying->count>1) std::snprintf(buf,sizeof(buf),"%.*s (%u)",static_cast<int>(seen.name.size()),seen.name.data(),lying->count);
        else std::snprintf(buf,sizeof(buf),"%.*s",static_cast<int>(seen.name.size()),seen.name.data());
        centred(c,cx,below,buf,16,ink);
        if (m_keyHints) {
            if (game.aimedBody()) { const Hint both[]{{"E","Pegar"},{"F","Segurar"}}; prompt(c,cx,below+26,both); }
            else { const Hint take[]{{"E","Pegar"}}; prompt(c,cx,below+26,take); }
        }
    } else if (game.aimedBody()) {
        if (m_keyHints) { const Hint take[]{{"F","Segurar"}}; prompt(c,cx,below,take); }
    }
    // The last thing said, above the bars: the application's line while it is
    // the newer of the two, else the game's.
    const bool noticeUp=game.progressNoticeAge()<kNoticeSeconds;
    std::string_view said; f32 age=0,life=0;
    if (m_statusLength && m_statusAge<kStatusSeconds && m_statusAge<=game.messageAge()) { said={m_status.data(),m_statusLength}; age=m_statusAge; life=kStatusSeconds; }
    else if (game.messageAge()<kMessageSeconds) { said=game.message(); age=game.messageAge(); life=kMessageSeconds; }
    // A gain is told once: while its notice is up, the same words are not repeated below.
    if (!said.empty() && !(noticeUp && said==std::string_view{game.progressNotice()})) {
        const f32 alpha=std::clamp((life-age)/.5f,0.f,1.f),size=16;
        const f32 width=std::min(std::min(w*.56f,760.f),c.textWidth(said,size))+1;
        const f32 height=c.wrappedHeight(width,said,size,size*1.35f*3+1);
        const f32 x=(w-width)*.5f,top=h-92-height; // clear of the bars: what is said is not a caption of theirs
        c.rect({x-14,top-7,width+28,height+11},{.01f,.015f,.02f,.48f*alpha});
        c.wrappedText({x,top,width,height+1},said,size,fade(ink,alpha));
    }
    // Learning and progression: its own place and a longer stay.
    if (noticeUp) {
        const std::string_view notice=game.progressNotice();
        const f32 alpha=std::clamp((kNoticeSeconds-game.progressNoticeAge())/.6f,0.f,1.f),size=17;
        const f32 room=std::clamp(std::min(w*.6f,w-600),260.f,720.f);
        const f32 width=std::min(room,c.textWidth(notice,size))+1;
        const f32 height=c.wrappedHeight(width,notice,size,size*1.35f*3+1);
        const f32 x=(w-width)*.5f,top=std::max(118.f,h*.165f);
        c.rect({x-18,top-12,width+36,height+20},{.01f,.015f,.02f,.55f*alpha});
        c.rect({cx-46,top-12,92,2},fade(gold,alpha));
        c.wrappedText({x,top,width,height+1},notice,size,fade(gold,alpha));
    }
}

// ---- Menus ----------------------------------------------------------------------------
void PlayerUi::drawButton(ui::Canvas& c,Rect r,std::string_view text) {
    c.rect(r,r.contains(m_mouseX,m_mouseY)?Vec4{.22f,.27f,.29f,1}:Vec4{.12f,.16f,.18f,1});
    c.text(r.x+(r.w-c.textWidth(text,16))*.5f,r.y+r.h*.5f-16*.68f,text,16,ink);
}
void PlayerUi::drawSlots(ui::Canvas& c,f32 x,f32 y,SelectionId focused) {
    char key[8]{};
    for (usize i=0;i<8;++i) {
        auto& r=m_slotButtons[i]; r={x+static_cast<f32>(i)*40,y,34,30};
        const bool mine=focused.definition && m_slots[i]==focused, used=m_slots[i].definition!=0;
        const bool waiting=m_rebind==static_cast<i32>(i);
        c.rect(r,r.contains(m_mouseX,m_mouseY)?Vec4{.22f,.27f,.29f,1}:Vec4{.12f,.16f,.18f,1});
        if (mine || waiting) c.frame(r,1,gold);
        else if (used) c.rect({r.x,r.y+r.h-2,r.w,2},fade(gold,.55f)); // holds another favourite
        const std::string_view text=waiting ? std::string_view{"?"} : std::string_view{keyLabel(m_keys[i],key,sizeof(key))};
        c.text(r.x+(r.w-c.textWidth(text,16))*.5f,r.y+r.h*.5f-16*.68f,text,16,mine||waiting?gold:ink);
    }
}
void PlayerUi::drawFavorites(ui::Canvas& c,const ArcanaGame& game) {
    const f32 w=c.width(),h=c.height();
    char buf[96]{},key[8]{};
    const auto* eq=equipped(game);
    c.rect({0,0,w,h},{.008f,.014f,.02f,.42f});
    // As tall as what it lists: three rows at least, eight at most.
    m_visible=std::clamp(m_count,3,std::max(3,std::min(8,static_cast<i32>((h-330)/40))));
    const f32 width=std::min(780.f,w-40),height=static_cast<f32>(m_visible)*40+272;
    const f32 x=(w-width)*.5f,y=std::max(20.f,(h-height)*.5f);
    c.rect({x,y,width,height},panel); c.rect({x,y,width,2},gold);
    c.text(x+26,y+16,"FAVORITOS",25,ink);
    c.text(x+width-26-c.textWidth("TEMPO PAUSADO",14),y+26,"TEMPO PAUSADO",14,gold);
    m_list={x+20,y+64,width-40,static_cast<f32>(m_visible)*40};
    c.clip(m_list);
    for (i32 row=m_scroll;row<std::min(m_count,m_scroll+m_visible);++row) {
        const auto& o=*m_rows[row]; const f32 ry=m_list.y+static_cast<f32>(row-m_scroll)*40;
        const bool focused=row==m_focus;
        if (focused) { c.rect({m_list.x,ry,m_list.w,38},{.16f,.20f,.23f,1}); c.rect({m_list.x,ry,3,38},gold); }
        icon(c,m_list.x+14,ry+12,o.id.definition,15,focused?gold:muted);
        c.text(m_list.x+44,ry+6,o.name,20,focused?ink:muted);
        f32 right=m_list.x+m_list.w-16;
        std::snprintf(buf,sizeof(buf),"%.1f mana",game.abilityEntry(o.ability,o.id.variant).cost);
        right-=c.textWidth(buf,17); c.text(right,ry+8,buf,17,muted); right-=22;
        for (usize i=0;i<8;++i) if (m_slots[i]==o.id) { const auto text=keyLabel(m_keys[i],key,sizeof(key)); right-=chipWidth(c,text); chip(c,right,ry+9,text); right-=14; }
        if (eq && eq->id==o.id) { right-=c.textWidth("EQUIPADA",12); c.text(right,ry+11,"EQUIPADA",12,gold); }
    }
    c.resetClip();
    if (m_count>m_visible) {
        const f32 track=m_list.h,sx=m_list.x+m_list.w+4;
        c.rect({sx,m_list.y,2,track},{.2f,.25f,.28f,1});
        c.rect({sx,m_list.y+track*static_cast<f32>(m_scroll)/static_cast<f32>(m_count),2,track*static_cast<f32>(m_visible)/static_cast<f32>(m_count)},gold);
    }
    const f32 by=m_list.y+m_list.h+12;
    if (m_count) c.wrappedText({x+28,by,width-56,46},m_rows[m_focus]->description,16,muted);
    else c.text(x+28,m_list.y+14,"Nenhum favorito ainda.\nAbra a Magia (M) e marque uma técnica com F.",17,muted);
    m_equipButton={x+26,by+56,112,32}; drawButton(c,m_equipButton,"Equipar");
    m_favoriteButton={x+148,by+56,160,32}; drawButton(c,m_favoriteButton,"Remover favorito");
    m_backButton={x+width-26-100,by+56,100,32}; drawButton(c,m_backButton,"Fechar");
    c.text(x+26,by+104,"Atalho",15,muted); drawSlots(c,x+92,by+98,m_count ? m_rows[m_focus]->id : SelectionId{});
    c.text(x+26,by+138,m_notice,15,gold);
    c.rect({x+20,by+164,width-40,1},{.24f,.27f,.27f,1});
    c.text(x+26,by+172,"Setas / roda: navegar    Enter: equipar    F: remover    1 a 8: associar atalho    Q ou Esc: fechar",14,muted);
}
void PlayerUi::drawPage(ui::Canvas& c,const ArcanaGame& game) {
    const f32 w=c.width(),h=c.height();
    char buf[512]{},key[8]{};
    const auto* eq=equipped(game);
    c.rect({0,0,w,h},{.008f,.014f,.02f,.73f});
    c.rect({20,18,w-40,h-36},panel);
    c.rect({32,87,w-64,1},gold);
    constexpr std::string_view titles[]{"","MAGIA","FAVORITOS","ARMAS & ARTEFATOS","LABORATÓRIO","PAUSA"};
    c.text(40,31,titles[static_cast<u8>(m_page)],30,ink);
    constexpr std::string_view pausedText="TEMPO PAUSADO  /  Esc voltar";
    c.text(w-44-c.textWidth(pausedText,15),43,pausedText,15,gold);
    m_backButton={w-44-c.textWidth(pausedText,15),36,c.textWidth(pausedText,15),30}; // the title line is the way back
    m_tabWidth=(w-64)/6;
    if (m_page==UiPage::Magic) for (u8 i=0;i<6;++i) {
        const f32 x=32+m_tabWidth*i;
        const bool hover=m_mouseY>=102 && m_mouseY<142 && m_mouseX>=x && m_mouseX<x+m_tabWidth;
        if (i==m_category) { c.rect({x,102,m_tabWidth-5,37},{.16f,.19f,.20f,1}); c.rect({x,139,m_tabWidth-5,2},gold); }
        else if (hover) c.rect({x,102,m_tabWidth-5,37},{.10f,.13f,.14f,1});
        c.text(x+10,108,categories[i],17,i==m_category||hover?ink:muted);
    }
    const f32 top=m_page==UiPage::Magic?158.f:114.f;
    m_visible=std::max(1,static_cast<i32>((h-top-142)/40));
    const f32 listWidth=std::min(420.f,w*.42f);
    m_list={32,top,listWidth,static_cast<f32>(m_visible)*40};
    c.clip(m_list);
    for (i32 row=m_scroll; row<std::min(m_count,m_scroll+m_visible); ++row) {
        const f32 y=top+static_cast<f32>(row-m_scroll)*40;
        const bool focused=row==m_focus;
        if (focused) { c.rect({32,y,listWidth,38},{.16f,.20f,.23f,1}); c.rect({32,y,3,38},gold); }
        std::string_view name;
        bool isEquipped=false, fav=false;
        SelectionId id{};
        if (m_page==UiPage::Laboratory) name=labs[row].label;
        else if (m_page==UiPage::Pause) { constexpr std::string_view labels[]{"Retomar","Magia","Favoritos","Armas e artefatos","Inventário","Laboratório","Sair do jogo"}; name=labels[(m_gameMode && row>=5) ? row+1 : row]; }
        else { const auto& o=*m_rows[row]; name=o.name; id=o.id; isEquipped=eq && eq->id==o.id; fav=favorite(o.id); }
        const u32 sigil=(m_page==UiPage::Magic)?m_rows[row]->id.definition:static_cast<u32>(row);
        icon(c,48,y+12,sigil,15,focused?gold:muted);
        c.text(78,y+7,name,19,focused?ink:muted);
        // Right of the name: the shortcut that equips it (or a mark for a favourite without one), then its state.
        f32 right=32+listWidth-12;
        if (isEquipped) { right-=c.textWidth("EQUIPADA",12); c.text(right,y+11,"EQUIPADA",12,gold); right-=12; }
        if (fav) {
            bool keyed=false;
            for (usize i=0;i<8;++i) if (m_slots[i]==id) { const auto text=keyLabel(m_keys[i],key,sizeof(key)); right-=chipWidth(c,text); chip(c,right,y+9,text); keyed=true; }
            if (!keyed) c.rect({right-7,y+16,7,7},gold);
        }
    }
    c.resetClip();
    if (!m_count) c.text(48,top+20,m_category==5 ? "Nenhum favorito ainda.\nMarque uma técnica com F." : "Nenhuma técnica conhecida\nnesta categoria.",18,muted);
    if (m_count>m_visible) {
        c.rect({36+listWidth,top,2,m_list.h},{.2f,.25f,.28f,1});
        c.rect({36+listWidth,top+m_list.h*static_cast<f32>(m_scroll)/static_cast<f32>(m_count),2,m_list.h*static_cast<f32>(m_visible)/static_cast<f32>(m_count)},gold);
    }
    const f32 dx=listWidth+86;
    // The shortcut row sits beside the buttons where it fits and above them
    // where it does not (a larger scale, a narrower window).
    const bool stacked=m_page==UiPage::Magic && dx+366+8*40>w-40;
    const f32 buttonsY=h-169, slotsY=stacked ? buttonsY-40 : buttonsY+1;
    const f32 detailBottom=(stacked ? slotsY : buttonsY)-9;
    const f32 detailStep=std::min(1.f,(detailBottom-top-21)/365);
    c.clip({dx,top,w-dx-50,detailBottom-top});
    if (m_count && m_page==UiPage::Magic) {
        const auto& o=*m_rows[m_focus]; const auto a=game.abilityEntry(o.ability,o.id.variant);
        icon(c,dx,top+6*detailStep,o.id.definition,42,gold);
        c.text(dx+62,top+5*detailStep,o.name,26,ink);
        c.text(dx+62,top+42*detailStep,eq && eq->id==o.id ? "EQUIPADA" : "Enter / clique para equipar",14,gold);
        c.text(dx,top+77*detailStep,o.description,19,muted);
        std::snprintf(buf,sizeof(buf),"%.1f MANA",a.cost); c.text(dx,top+154*detailStep,buf,30,gold);
        std::string_view skillName=""; for (const auto& sk:game.progression().catalog().skills()) if (sk.id==a.skill) skillName=sk.name;
        std::snprintf(buf,sizeof(buf),"%.*s  /  Grau %u   (requer %u)",static_cast<int>(skillName.size()),skillName.data(),a.level,a.minLevel);
        c.text(dx,top+202*detailStep,buf,18,ink);
        std::string_view reason=!a.unlocked?"Requer capacidade: Ancoragem":!a.controlled?"Controle insuficiente: pratique a perícia":!a.withinCapacity?"Capacidade de mana insuficiente":!a.affordable?"Mana atual insuficiente":game.isDefeated()?"Personagem derrotado":"Conhecida e disponível";
        c.text(dx,top+236*detailStep,reason,18,a.usable()&&a.affordable?muted:red);
        // One fact per line, in a fixed order; a line that does not apply leaves no gap.
        f32 fact=274;
        auto line=[&] { c.text(dx,top+fact*detailStep,buf,18,muted); fact+=30; };
        const f32 duration=game.abilityDuration(o.ability),reach=game.abilityReach(o.ability);
        if (o.ability==Ability::Telekinesis) { std::snprintf(buf,sizeof(buf),"Sustentação  %.1f a %.1f mana/s (esforço)",game.holdManaPerSecond(0),game.holdManaPerSecond(1)); line(); }
        if (duration>0) { std::snprintf(buf,sizeof(buf),"Duração  %.1f s",duration); line(); }
        if (reach>0) { std::snprintf(buf,sizeof(buf),"Alcance  %.1f m",reach); line(); }
        std::snprintf(buf,sizeof(buf),"%s",favorite(o.id)?"Favorito":"F  Adicionar aos favoritos");
        for (usize i=0;i<8;++i) if (m_slots[i]==o.id) std::snprintf(buf,sizeof(buf),"Favorito  ·  atalho %s",keyLabel(m_keys[i],key,sizeof(key)));
        c.text(dx,top+344*detailStep,buf,18,gold);
    } else if (m_page==UiPage::Laboratory) {
        c.text(dx,top+15*detailStep,"ÁREA EXPERIMENTAL",26,gold);
        c.text(dx,top+80*detailStep,"Teleportes, recursos, perfis e ajustes de bancada.\nFerramentas de experimentação, não do jogador.\n\nOs perfis substituem a progressão atual.\nSalve antes de trocar de perfil.\n\nO estado social mostra o que cada pessoa sabe:\nisso é bancada, o jogador não saberia.\n\nEnter / clique executa e retoma o jogo.\nF1 abre o diagnóstico sem pausar.",18,muted);
    } else if (m_page==UiPage::Pause) {
        c.text(dx,top+20*detailStep,"THE NORTHERN VALLEY",25,gold);
        c.text(dx,top+85*detailStep,std::string("WASD  Movimento       Mouse  Câmera\nEspaço  Salto       Shift  Corrida       Alt  Esquiva\nCtrl  Agachar       V  Primeira / terceira pessoa\n\nE  Interagir, conversar / arremessar objeto seguro\nF  Conjurar       R  Encerrar manifestação\nMouse esquerdo  Ataque       Direito  Defesa\nMouse do meio  Ataque forte\n\nM  Magia       Q  Favoritos       X  Armas\nI  Inventário       E  Pegar item na mira")+std::string(m_gameMode ? "" : "\nF10  Laboratório       F1  Diagnóstico"),18,muted);
    }
    c.resetClip();
    constexpr std::string_view accept[]{"","Equipar","Equipar","Equipar","Executar","Abrir"};
    m_equipButton={dx,buttonsY,115,32}; drawButton(c,m_equipButton,accept[static_cast<u8>(m_page)]);
    if (m_page==UiPage::Magic) {
        const bool fav=m_count && favorite(m_rows[m_focus]->id);
        m_favoriteButton={dx+125,buttonsY,170,32}; drawButton(c,m_favoriteButton,fav?"Remover favorito":"Marcar favorito");
        const f32 slotsX=stacked ? dx : dx+311;
        c.text(slotsX,slotsY+6,"Atalho",15,muted);
        drawSlots(c,slotsX+55,slotsY,m_count ? m_rows[m_focus]->id : SelectionId{});
    }
    c.rect({32,h-121,w-64,1},{.24f,.27f,.27f,1});
    c.text(42,h-110,m_notice,17,gold);
    constexpr std::string_view help[]{"",
        "Enter / clique: equipar    F: favorito    1 a 8: associar atalho    Clique direito no atalho: trocar a tecla",
        "",
        "Enter / clique: equipar    Setas / roda: navegar    X ou Esc: voltar",
        "Enter / clique: executar e retomar    Setas / roda: navegar    F10 ou Esc: voltar",
        "Enter / clique: abrir    Setas: navegar    Esc: retomar"};
    c.text(42,h-79,help[static_cast<u8>(m_page)],16,ink);
    std::snprintf(buf,sizeof(buf),"+ / -: escala %.0f%%    H: HUD %s    Controle: direcional navega, A seleciona%s",m_scale*100,m_quiet?"discreto":"completo",m_page==UiPage::Magic?", X favorita":"");
    c.text(42,h-50,buf,15,muted);
}
// The two item pages: the quick weapons page (X) and everything carried (I).
// Same list, same detail, same actions; the quick page shows weapons only and
// has no tabs. Everything on it is asked of the inventory and of the game:
// the name and the facts are what the character knows of the object
// (InventoryWorld::present), never the definition's whole truth.
void PlayerUi::drawInventory(ui::Canvas& c,const ArcanaGame& game) {
    const f32 w=c.width(),h=c.height();
    char buf[256]{};
    const auto& bag=game.inventory();
    const bool full=m_page==UiPage::Inventory;
    c.rect({0,0,w,h},{.008f,.014f,.02f,.73f});
    c.rect({20,18,w-40,h-36},panel);
    c.rect({32,87,w-64,1},gold);
    c.text(40,31,full ? "INVENTÁRIO" : "ARMAS & ARTEFATOS",30,ink);
    constexpr std::string_view pausedText="TEMPO PAUSADO  /  Esc voltar";
    c.text(w-44-c.textWidth(pausedText,15),43,pausedText,15,gold);
    m_backButton={w-44-c.textWidth(pausedText,15),36,c.textWidth(pausedText,15),30};
    m_tabWidth=(w-64)/6;
    // What is carried against what can be: on the tab line, right. Red while it is too much.
    const bool heavy=bag.burdened(kPlayerHolder);
    std::snprintf(buf,sizeof(buf),"Peso  %.1f / %.1f kg%s",bag.weight(kPlayerHolder),bag.capacity(kPlayerHolder),heavy?"  ·  sobrecarregado":"");
    // On a narrow canvas the words give way to the tabs: the colour already says it.
    const f32 tabsEnd=32+m_tabWidth*4+c.textWidth(itemTabs[4],17)+34;
    if (full && w-44-c.textWidth(buf,16) < tabsEnd) std::snprintf(buf,sizeof(buf),"Peso  %.1f / %.1f kg",bag.weight(kPlayerHolder),bag.capacity(kPlayerHolder));
    c.text(w-44-c.textWidth(buf,16),full?103.f:96.f,buf,16,heavy?red:muted);
    // What all that is worn adds up to, and what it is good against: armour is physical
    // defence, and the RPG core says what share of a physical blow it stops. Asked, never computed here.
    const f32 stopped=100*(1-game.rpg().physicalFactor(game.player()));
    std::snprintf(buf,sizeof(buf),"Defesa física  %.0f  ·  dano físico −%.0f%%",game.rpg().stat(game.player(),rpg::Stat::Armor),stopped);
    if (full && w-44-c.textWidth(buf,16) < tabsEnd) std::snprintf(buf,sizeof(buf),"Defesa  %.0f  (−%.0f%%)",game.rpg().stat(game.player(),rpg::Stat::Armor),stopped);
    if (stopped<.5f) std::snprintf(buf,sizeof(buf),"Defesa física  0"); // nothing worn that stops a blow: no share to speak of
    if (full) c.text(w-44-c.textWidth(buf,16),123,buf,16,muted);
    else { const f32 weightWidth=c.textWidth("Peso  000.0 / 000.0 kg",16)+40; c.text(w-44-weightWidth-c.textWidth(buf,16),96,buf,16,muted); }
    if (full) for (u8 i=0;i<5;++i) {
        const f32 x=32+m_tabWidth*i;
        const bool hover=m_mouseY>=102 && m_mouseY<142 && m_mouseX>=x && m_mouseX<x+m_tabWidth;
        if (i==m_itemCategory) { c.rect({x,102,m_tabWidth-5,37},{.16f,.19f,.20f,1}); c.rect({x,139,m_tabWidth-5,2},gold); }
        else if (hover) c.rect({x,102,m_tabWidth-5,37},{.10f,.13f,.14f,1});
        c.text(x+10,108,itemTabs[i],17,i==m_itemCategory||hover?ink:muted);
    }
    const f32 top=full?158.f:122.f;
    m_visible=std::max(1,static_cast<i32>((h-top-142)/40));
    m_focus=std::clamp(m_focus,0,std::max(0,m_count-1));
    m_scroll=std::clamp(m_scroll,std::max(0,m_focus-m_visible+1),std::max(0,std::min(m_focus,m_count-m_visible)));
    const f32 listWidth=std::min(440.f,w*.42f);
    m_list={32,top,listWidth,static_cast<f32>(m_visible)*40};
    c.clip(m_list);
    for (i32 row=m_scroll; row<std::min(m_count,m_scroll+m_visible); ++row) {
        const auto id=m_items[static_cast<usize>(row)];
        const auto* entry=bag.item(kPlayerHolder,id);
        const auto shown=bag.present(kPlayerHolder,id);
        if (!entry || !shown.valid) continue;
        const f32 y=top+static_cast<f32>(row-m_scroll)*40;
        const bool focused=row==m_focus, worn=entry->slot!=inventory::EquipSlot::None;
        if (focused) { c.rect({32,y,listWidth,38},{.16f,.20f,.23f,1}); c.rect({32,y,3,38},gold); }
        icon(c,48,y+12,static_cast<u32>(shown.def->kind),15,focused||worn?gold:muted);
        // Right of the name: how many, then whether it is on.
        f32 right=32+listWidth-12;
        if (worn) { right-=c.textWidth("EQUIPADO",12); c.text(right,y+11,"EQUIPADO",12,gold); right-=12; }
        if (entry->count>1) { std::snprintf(buf,sizeof(buf),"%u",entry->count); right-=c.textWidth(buf,17); c.text(right,y+8,buf,17,focused?ink:muted); right-=12; }
        c.clip({78,y,std::max(0.f,right-78),38});
        c.text(78,y+7,shown.name,19,focused?ink:muted);
        c.clip(m_list);
    }
    c.resetClip();
    if (!m_count) c.text(48,top+20,full && m_itemCategory ? "Nada desta categoria\nno que você carrega." : full ? "Você não carrega nada.\nItens do cenário: mire e aperte E." : "Nenhuma arma no que você carrega.\nSem arma, os golpes são de punho.",18,muted);
    if (m_count>m_visible) {
        c.rect({36+listWidth,top,2,m_list.h},{.2f,.25f,.28f,1});
        c.rect({36+listWidth,top+m_list.h*static_cast<f32>(m_scroll)/static_cast<f32>(m_count),2,m_list.h*static_cast<f32>(m_visible)/static_cast<f32>(m_count)},gold);
    }
    const f32 dx=listWidth+86, buttonsY=h-169, detailWidth=w-dx-50;
    const auto focusedId=m_count ? m_items[static_cast<usize>(m_focus)] : inventory::kNoItem;
    const auto* entry=bag.item(kPlayerHolder,focusedId);
    const auto shown=bag.present(kPlayerHolder,focusedId);
    std::string_view primary="Equipar";
    if (entry && shown.valid) {
        const auto& def=*shown.def;
        const bool worn=entry->slot!=inventory::EquipSlot::None, gear=def.slot!=inventory::EquipSlot::None;
        primary=def.kind==inventory::ItemKind::Consumable ? "Usar" : worn ? "Desequipar" : gear ? "Equipar" : "—";
        c.clip({dx,top,detailWidth,buttonsY-9-top});
        // A cursor: every line that can be missing leaves no gap behind it.
        f32 y=top+4;
        icon(c,dx,y+2,static_cast<u32>(def.kind),42,gold);
        c.text(dx+62,y,shown.name,26,ink);
        const auto kind=kindLabels[static_cast<usize>(def.kind)];
        if (gear) { const auto slot=inventory::equipSlotName(def.slot); std::snprintf(buf,sizeof(buf),"%.*s  ·  %.*s%s",static_cast<int>(kind.size()),kind.data(),static_cast<int>(slot.size()),slot.data(),worn?"  ·  EQUIPADO":""); }
        else std::snprintf(buf,sizeof(buf),"%.*s",static_cast<int>(kind.size()),kind.data());
        c.text(dx+62,y+37,buf,14,gold);
        y+=74;
        const auto paragraph=[&](std::string_view text,f32 size,Vec4 color) {
            const f32 height=c.wrappedHeight(detailWidth,text,size,400);
            c.wrappedText({dx,y,detailWidth,height+1},text,size,color); y+=height+8;
        };
        paragraph(shown.description,18,muted);
        // What the character has found out about it, and nothing it has not.
        for (u32 i=0;i<shown.factCount;++i) paragraph(shown.facts[i]->text,17,ink);
        if (shown.undiscovered) paragraph("Parece haver mais nesta peça do que se vê.",16,gold);
        y+=4;
        const auto line=[&](Vec4 color) { c.text(dx,y,buf,18,color); y+=27; };
        if (def.kind==inventory::ItemKind::Weapon) {
            const auto type=rpg::damageTypeName(def.weapon.damage);
            std::snprintf(buf,sizeof(buf),"Dano  %.0f leve  /  %.0f forte  (%.*s)",game.blowDamage(def.weapon,false),game.blowDamage(def.weapon,true),static_cast<int>(type.size()),type.data()); line(ink);
            std::snprintf(buf,sizeof(buf),"Stamina  %.1f leve  /  %.1f forte",game.blowStamina(def.weapon,false),game.blowStamina(def.weapon,true)); line(ink);
            if (worn && game.sword()==Sword::Absorber) { std::snprintf(buf,sizeof(buf),"Energia armazenada  %.1f / %.1f",game.charge(),game.absorberCapacity()); line(gold); }
        }
        for (u32 i=0;i<shown.modifierCount;++i) { modifierLine(buf,sizeof(buf),shown.modifiers[i]); line(ink); }
        if (def.kind==inventory::ItemKind::Consumable) {
            for (usize r=0;r<rpg::kResourceCount;++r) if (def.consumable.restore[r]>0) {
                std::snprintf(buf,sizeof(buf),"Recupera  %.0f de %.*s",def.consumable.restore[r],static_cast<int>(resourceLabels[r].size()),resourceLabels[r].data()); line(ink);
            }
            if (def.consumable.magnitude!=0) {
                const auto stat=rpg::statName(def.consumable.stat);
                std::snprintf(buf,sizeof(buf),"%.*s  %+.0f  por %.0f s",static_cast<int>(stat.size()),stat.data(),def.consumable.magnitude,def.consumable.duration); line(ink);
            }
        }
        if (entry->count>1) std::snprintf(buf,sizeof(buf),"Peso  %.1f kg cada  ·  %.1f kg ao todo",def.weight,def.weight*static_cast<f32>(entry->count));
        else std::snprintf(buf,sizeof(buf),"Peso  %.1f kg",def.weight);
        line(muted);
        if (def.flags&inventory::kItemBound) { std::snprintf(buf,sizeof(buf),"Artefato: não pode ser largado."); line(muted); }
        c.resetClip();
    }
    m_equipButton={dx,buttonsY,125,32}; drawButton(c,m_equipButton,primary);
    m_favoriteButton={dx+135,buttonsY,110,32}; drawButton(c,m_favoriteButton,"Largar");
    c.rect({32,h-121,w-64,1},{.24f,.27f,.27f,1});
    c.text(42,h-110,m_notice,17,gold);
    c.text(42,h-79,full ? "Enter / E / clique: equipar, desequipar ou usar    R: largar um (Shift+R: todos)    Setas: navegar e trocar de categoria    I ou Esc: voltar"
                        : "Enter / E / clique: equipar ou desequipar    R: largar    Setas / roda: navegar    I: inventário completo    X ou Esc: voltar",16,ink);
    std::snprintf(buf,sizeof(buf),"+ / -: escala %.0f%%    H: HUD %s    Controle: direcional navega, A seleciona, Y larga",m_scale*100,m_quiet?"discreto":"completo");
    c.text(42,h-50,buf,15,muted);
}
// The laboratory's view of the society (v0.6.5): who knows what, believes
// what, thinks what of the player, and what the law of the village knows.
// The player would know none of this; the page is the bench's. Everything is
// asked of the social world and put into words by SocialText; nothing is
// computed here, nothing allocated.
void PlayerUi::drawSocial(ui::Canvas& c,const ArcanaGame& game) {
    const f32 w=c.width(),h=c.height();
    char buf[640]{};
    const auto& society=game.society();
    const auto& world=society.world();
    const auto& registry=society.registry();
    const auto people=society.people();
    const auto you=society.player();
    c.rect({0,0,w,h},{.008f,.014f,.02f,.73f});
    c.rect({20,18,w-40,h-36},panel);
    c.rect({32,87,w-64,1},gold);
    c.text(40,31,"ESTADO SOCIAL",30,ink);
    constexpr std::string_view pausedText="TEMPO PAUSADO  /  Esc voltar";
    c.text(w-44-c.textWidth(pausedText,15),43,pausedText,15,gold);
    m_backButton={w-44-c.textWidth(pausedText,15),36,c.textWidth(pausedText,15),30};
    c.text(40,96,"Bancada: o que cada pessoa sabe, acredita e pensa de você. Jogando, você não saberia disto.",15,muted);
    const f32 top=128;
    m_visible=std::max(1,static_cast<i32>((h-top-142)/40));
    m_focus=std::clamp(m_focus,0,std::max(0,m_count-1));
    m_scroll=std::clamp(m_scroll,std::max(0,m_focus-m_visible+1),std::max(0,std::min(m_focus,m_count-m_visible)));
    const f32 listWidth=std::min(360.f,w*.34f);
    m_list={32,top,listWidth,static_cast<f32>(m_visible)*40};
    const auto tone=[](f32 standing) { return standing<=-10 ? red : standing>=10 ? gold : muted; };
    c.clip(m_list);
    for (i32 row=m_scroll; row<std::min(m_count,m_scroll+m_visible); ++row) {
        const auto& person=people[static_cast<usize>(row)];
        const f32 y=top+static_cast<f32>(row-m_scroll)*40;
        const bool focused=row==m_focus;
        if (focused) { c.rect({32,y,listWidth,38},{.16f,.20f,.23f,1}); c.rect({32,y,3,38},gold); }
        const f32 standing=world.opinion(person.id,you);
        const bool standingUp=registry.isActive(person.id) && game.rpg().isAlive(person.combatant);
        const std::string_view state=standingUp ? attitudeWord(standing) : std::string_view{"caído"};
        const f32 right=32+listWidth-12-c.textWidth(state,13);
        c.text(right,y+11,state,13,standingUp ? tone(standing) : red);
        c.text(52,y+7,registry.nameOf(person.id),19,focused?ink:muted);
    }
    c.resetClip();
    if (!m_count) c.text(48,top+20,"Ninguém no cenário.\nO pátio social fica a sudeste do santuário.",18,muted);
    const f32 dx=listWidth+86, detailWidth=w-dx-50, bottom=h-130;
    if (m_count) {
        const auto& person=people[static_cast<usize>(m_focus)];
        const auto* info=findPerson(person.id);
        const auto* character=registry.find(person.id);
        c.clip({dx,top,detailWidth,bottom-top});
        f32 y=top+2;
        c.text(dx,y,registry.nameOf(person.id),26,ink);
        usize n=0;
        if (info) n+=static_cast<usize>(std::snprintf(buf,sizeof(buf),"%.*s",static_cast<int>(info->role.size()),info->role.data()));
        if (character) for (const auto g:character->groups) if (const auto* group=registry.group(g); group && n+1<sizeof(buf))
            n+=static_cast<usize>(std::snprintf(buf+n,sizeof(buf)-n,"  ·  %s",group->name.c_str()));
        c.text(dx,y+36,buf,14,gold);
        y+=66;
        const f32 standing=world.opinion(person.id,you);
        std::snprintf(buf,sizeof(buf),"Vida %.0f / %.0f    Opinião sobre você  %+.0f  (%.*s)",game.rpg().resource(person.combatant,rpg::Resource::Health),
                      game.rpg().resourceMax(person.combatant,rpg::Resource::Health),standing,static_cast<int>(attitudeWord(standing).size()),attitudeWord(standing).data());
        c.text(dx,y,buf,18,ink); y+=28;
        if (character && character->inGroup(group::Guard)) {
            const auto law=world.lawStanding(kVillageRegion,you);
            std::snprintf(buf,sizeof(buf),"Lei do vilarejo: a guarda sabe de %u crime(s) seu(s), %.0f de multa",law.crimes,law.fines);
            c.text(dx,y,buf,17,law.crimes?red:muted); y+=26;
        }
        const auto known=world.knowledge(person.id);
        std::snprintf(buf,sizeof(buf),"O que sabe (%u)",static_cast<u32>(known.size()));
        c.text(dx,y+4,buf,17,gold); y+=32;
        if (known.empty()) { c.text(dx,y,"Nada: não viu, não sofreu e ninguém lhe contou.",16,muted); y+=24; }
        // The latest first, as many as fit.
        for (usize i=known.size(); i-- > 0 && y+22<bottom-74;) {
            knowledgeLine(society,known[i],buf,sizeof(buf));
            c.text(dx,y,buf,16,muted); y+=23;
        }
        c.resetClip();
    }
    // What the bench did last, and the designer's measure no one in the world knows.
    lastRecordLine(society,buf,sizeof(buf));
    const f32 lineHeight=c.wrappedHeight(w-84,buf,15,15*1.35f*2+1);
    c.wrappedText({42,bottom-62,w-84,lineHeight+1},buf,15,muted);
    const auto karma=social::tallyKarma(world,you);
    std::snprintf(buf,sizeof(buf),"Karma experimental (só bancada; ninguém no mundo o conhece):  dano %+.1f  ·  propriedade %+.1f  ·  cuidado %+.1f  ·  atos %u  ·  crimes %u",
                  karma.harm,karma.property,karma.care,karma.deeds,karma.crimes);
    c.text(42,bottom-20,buf,14,muted);
    c.rect({32,h-121+30,w-64,1},{.24f,.27f,.27f,1});
    c.text(42,h-79,"Setas / roda: escolher a pessoa    F10: laboratório (conversas, boatos, ataques de Ulf)    Esc: voltar",16,ink);
    std::snprintf(buf,sizeof(buf),"+ / -: escala %.0f%%    No jogo: E na pessoa conversa, devolve o que é dela ou dá algo que cura",m_scale*100);
    c.text(42,h-50,buf,15,muted);
}

void PlayerUi::draw(ui::Canvas& c,const ArcanaGame& game,const PhysicsWorld& world) {
    m_drawScale=c.scale();
    m_equipButton=m_favoriteButton=m_backButton={}; m_slotButtons={};
    // A menu is the whole screen's business: the HUD is not drawn under it.
    if (!paused()) { drawHud(c,game,world); return; }
    rebuild(game);
    if (m_page==UiPage::Favorites) drawFavorites(c,game);
    else if (m_page==UiPage::Equipment || m_page==UiPage::Inventory) drawInventory(c,game);
    else if (m_page==UiPage::Social) drawSocial(c,game);
    else if (m_page==UiPage::Dialogue) drawDialogue(c,game);
    else drawPage(c,game);
}

// ---- Conversation (First Playable) ------------------------------------------------------
bool PlayerUi::openDialogue(ArcanaGame& game, identity::CharacterId who) {
    if (!game.openDialogue(who)) return false;
    open(UiPage::Dialogue);
    return true;
}
bool PlayerUi::updateDialogue(const InputSystem& input,ArcanaGame& game,bool enabled) {
    auto press=[&](Action a) { return m_input.wasPressed(a); };
    const DialogueSession& session=game.dialogue().session();
    if (!session.isOpen()) { open(UiPage::None); return true; }
    // Leaving is always one key away, whatever the choices say.
    if (press(Back)) { game.dialogue().close(); open(UiPage::None); return true; }
    const i32 count=static_cast<i32>(session.choiceCount());
    if (count>0 && press(Up)) m_focus=(m_focus+count-1)%count;
    if (count>0 && press(Down)) m_focus=(m_focus+1)%count;
    m_focus=std::clamp(m_focus,0,std::max(0,count-1));
    i32 pick=-1;
    for (u16 i=0;i<8;++i) if (press(static_cast<Action>(Slot0+i)) && i<count) pick=i;
    if (press(Accept) && count>0) pick=m_focus;
    const auto mouse=input.mousePosition(); const f32 mx=mouse.x/m_drawScale,my=mouse.y/m_drawScale;
    const bool moved=input.mouseDelta().lengthSquared()>0;
    for (usize i=0;i<m_dialogueCount && enabled;++i) if (m_dialogueRows[i].contains(mx,my)) {
        if (moved) m_focus=static_cast<i32>(i);
        if (input.wasMouseButtonPressed(MouseButton::Left)) pick=static_cast<i32>(i);
    }
    if (pick>=0 && game.chooseDialogue(static_cast<usize>(pick))) {
        m_focus=0;
        if (!game.dialogue().session().isOpen()) open(UiPage::None);
    }
    return true;
}
void PlayerUi::drawDialogue(ui::Canvas& c,const ArcanaGame& game) {
    m_dialogueCount=0;
    const DialogueSession& session=game.dialogue().session();
    if (!session.isOpen()) return;
    const f32 w=c.width(),h=c.height();
    const DialogueSpeaker& who=*session.speaker();
    // The world stays in view: only the lower part darkens under the panel.
    for (int i=0;i<12;++i) c.rect({0,h*.52f+i*h*.04f,w,h*.04f},{.004f,.008f,.012f,.05f*static_cast<f32>(i)});
    const f32 pw=std::min(980.f,w-80), px=(w-pw)*.5f;
    const f32 textW=pw-72;
    const f32 lineH=c.wrappedHeight(textW,session.line(),19,h*.45f);
    const usize count=session.choiceCount();
    constexpr f32 rowH=30;
    const f32 ph=std::min(h-60,96+lineH+22+static_cast<f32>(count)*rowH+44);
    const f32 py=h-ph-28;
    c.rect({px,py,pw,ph},{.02f,.03f,.038f,.93f});
    c.frame({px,py,pw,ph},1,fade(gold,.55f));
    c.rect({px+1,py+1,pw-2,3},fade(gold,.35f));
    // Who: the name, what they do.
    label(c,px+34,py+20,who.name,28,gold);
    const f32 nameW=c.textWidth(who.name,28);
    label(c,px+34+nameW+14,py+31,who.occupation,16,muted);
    c.rect({px+34,py+62,pw-68,1},fade(gold,.4f));
    // What they say now.
    c.wrappedText({px+36,py+78,textW,lineH+4},session.line(),19,ink);
    // What can be answered.
    f32 y=py+78+lineH+22;
    char num[4]{};
    for (usize i=0;i<count;++i) {
        const bool focused=static_cast<i32>(i)==m_focus;
        const Rect row{px+26,y,pw-52,rowH-2};
        if (focused) { c.rect(row,{.15f,.18f,.20f,.95f}); c.rect({row.x,row.y,3,row.h},gold); }
        std::snprintf(num,sizeof(num),"%u",static_cast<unsigned>(i+1));
        chip(c,row.x+12,row.y+4,num,focused?1.f:.75f);
        const auto& option=session.choice(i);
        const Vec4 tone=option.target=="fim" ? (focused?ink:muted) : (focused?ink:Vec4{.80f,.80f,.75f,1});
        label(c,row.x+46,row.y+4,option.text,18,tone);
        if (option.hand) label(c,row.x+row.w-12-c.textWidth("entregar",13),row.y+7,"entregar",13,gold);
        if (m_dialogueCount<m_dialogueRows.size()) m_dialogueRows[m_dialogueCount++]=row;
        y+=rowH;
    }
    // How to leave and answer, in the keys that work.
    if (m_keyHints) {
        const Hint keys[]{{"1-8","Responder"},{"Enter","Confirmar"},{"Esc","Encerrar conversa"}};
        prompt(c,w*.5f,py+ph-34,keys,14);
    }
}
bool PlayerUi::save(const std::filesystem::path& file) const {
    std::error_code ec; std::filesystem::create_directories(file.parent_path(),ec);
    std::ofstream out(file); if (!out) return false;
    out<<"AGI_UI 1\n"<<m_scale<<' '<<m_quiet<<'\n';
    for (const auto id:m_favorites) out<<id.definition<<' '<<static_cast<u32>(id.variant)<<'\n';
    for (usize i=0;i<8;++i) out<<m_slots[i].definition<<' '<<static_cast<u32>(m_slots[i].variant)<<' '<<static_cast<u32>(m_keys[i])<<'\n';
    return static_cast<bool>(out);
}
bool PlayerUi::load(const std::filesystem::path& file) {
    std::ifstream in(file); std::string tag; u32 version{}; f32 scale{}; bool quiet{};
    if (!(in>>tag>>version>>scale>>quiet) || tag!="AGI_UI" || version!=1 || !std::isfinite(scale)||scale<.85f||scale>1.25f) return false;
    auto fav=m_favorites; auto slots=m_slots; auto keys=m_keys;
    auto readId=[&](SelectionId& id) { u32 def{},variant{}; if (!(in>>def>>variant)||variant>255) return false; id=magic(def,static_cast<u8>(variant)); return def==0 || findMagic(id)!=nullptr; };
    for (auto& id:fav) if (!readId(id)) return false;
    for (usize i=0;i<8;++i) { u32 key{}; if (!readId(slots[i]) || !(in>>key) || !((key>=49&&key<=56)||(key>=96&&key<=105))) return false; keys[i]=static_cast<Key>(key); }
    for (usize i=0;i<8;++i) {
        for (usize j=0;j<i;++j) if (keys[i]==keys[j]) return false;
        if (slots[i].definition && std::find(fav.begin(),fav.end(),slots[i])==fav.end()) return false;
    }
    std::string extra; if (in>>extra) return false;
    m_favorites=fav; m_slots=slots; m_keys=keys; m_scale=scale; m_quiet=quiet; configureInput(); return true;
}
} // namespace agi::sandbox
