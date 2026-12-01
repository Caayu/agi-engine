#include "InventoryContent.hpp"

#include <array>
#include <charconv>

namespace agi::sandbox {

namespace {

using inventory::DefId;
using inventory::EquipSlot;
using inventory::FactDef;
using inventory::FactKind;
using inventory::ItemDef;
using inventory::ItemKind;
using inventory::kNoFact;
using inventory::Modifier;
using inventory::VisualId;
using rpg::DamageType;
using rpg::ModifierOp;
using rpg::Resource;
using rpg::Stat;

// Visual ids. For ever, as definition ids are.
namespace visual {
constexpr VisualId Sword       = 1;
constexpr VisualId SwordOld    = 2;
constexpr VisualId Axe         = 3;
constexpr VisualId Mace        = 4;
constexpr VisualId Dagger      = 5;
constexpr VisualId Helm        = 6;
constexpr VisualId Cap         = 7;
constexpr VisualId Cuirass     = 8;
constexpr VisualId Jerkin      = 9;
constexpr VisualId Cloak       = 10;
constexpr VisualId Gauntlets   = 11;
constexpr VisualId Boots       = 12;
constexpr VisualId PotionRed   = 13;
constexpr VisualId PotionBlue  = 14;
constexpr VisualId PotionGreen = 15;
constexpr VisualId PotionAmber = 16;
constexpr VisualId Bread       = 17;
constexpr VisualId Ingot       = 18;
constexpr VisualId Pouch       = 19;
constexpr VisualId Anvil       = 20;
} // namespace visual

// Half extents are those of the model at kItemModelScale, for a world with no models.
constexpr ItemVisual kVisuals[] = {
    {visual::Sword, "item_sword", {0.07f, 0.026f, 0.66f}},
    {visual::SwordOld, "item_sword_old", {0.07f, 0.026f, 0.66f}},
    {visual::Axe, "item_axe", {0.136f, 0.03f, 0.403f}},
    {visual::Mace, "item_mace", {0.074f, 0.069f, 0.454f}},
    {visual::Dagger, "item_dagger", {0.08f, 0.017f, 0.234f}},
    {visual::Helm, "item_helm", {0.171f, 0.118f, 0.199f}},
    {visual::Cap, "item_cap", {0.172f, 0.095f, 0.195f}},
    {visual::Cuirass, "item_cuirass", {0.311f, 0.101f, 0.325f}},
    {visual::Jerkin, "item_jerkin", {0.273f, 0.034f, 0.334f}},
    {visual::Cloak, "item_cloak", {0.288f, 0.045f, 0.394f}},
    {visual::Gauntlets, "item_gauntlets", {0.164f, 0.034f, 0.161f}},
    {visual::Boots, "item_boots", {0.166f, 0.155f, 0.165f}},
    {visual::PotionRed, "item_potion_red", {0.071f, 0.127f, 0.071f}},
    {visual::PotionBlue, "item_potion_blue", {0.071f, 0.127f, 0.071f}},
    {visual::PotionGreen, "item_potion_green", {0.071f, 0.127f, 0.071f}},
    {visual::PotionAmber, "item_potion_amber", {0.071f, 0.127f, 0.071f}},
    {visual::Bread, "item_bread", {0.104f, 0.042f, 0.188f}},
    {visual::Ingot, "item_ingot", {0.151f, 0.036f, 0.169f}},
    {visual::Pouch, "item_pouch", {0.093f, 0.099f, 0.088f}},
    {visual::Anvil, "item_anvil", {0.393f, 0.205f, 0.151f}},
};

struct SceneKey {
    DefId            def;
    std::string_view key;
};
constexpr SceneKey kSceneKeys[] = {
    {item::SteelSword, "steel_sword"},       {item::NullifierSword, "nullifier_sword"}, {item::ReflectorSword, "reflector_sword"},
    {item::AbsorberSword, "absorber_sword"}, {item::IronAxe, "iron_axe"},               {item::IronMace, "iron_mace"},
    {item::Dagger, "dagger"},                {item::OldSword, "old_sword"},             {item::LeatherCap, "leather_cap"},
    {item::IronHelm, "iron_helm"},           {item::LeatherJerkin, "leather_jerkin"},   {item::IronCuirass, "iron_cuirass"},
    {item::RuneCloak, "rune_cloak"},         {item::IronGauntlets, "iron_gauntlets"},   {item::LeatherBoots, "leather_boots"},
    {item::HealthPotion, "health_potion"},   {item::ManaPotion, "mana_potion"},         {item::StaminaDraught, "stamina_draught"},
    {item::Bread, "bread"},                  {item::StrengthElixir, "strength_elixir"}, {item::IronIngot, "iron_ingot"},
    {item::CoinPouch, "coin_pouch"},         {item::Anvil, "anvil"},
};

constexpr DefId kStartingKit[] = {item::SteelSword, item::NullifierSword, item::ReflectorSword, item::AbsorberSword};

[[nodiscard]] ItemDef weapon(DefId id, VisualId visual, const char* name, const char* description, f32 weight, DamageType damage,
                             f32 damageScale, f32 staminaScale, u32 value) {
    ItemDef d{};
    d.id                  = id;
    d.kind                = ItemKind::Weapon;
    d.slot                = EquipSlot::MainHand;
    d.weight              = weight;
    d.value               = value;
    d.visual              = visual;
    d.name                = name;
    d.description         = description;
    d.weapon.damage       = damage;
    d.weapon.damageScale  = damageScale;
    d.weapon.staminaScale = staminaScale;
    return d;
}

[[nodiscard]] ItemDef artifact(DefId id, const char* name, const char* description, u32 kind) {
    ItemDef d          = weapon(id, visual::Sword, name, description, 3.0f, DamageType::Slashing, 1.0f, 1.0f, 0u);
    d.flags            = inventory::kItemBound; // an artifact is its bearer's: never a thing to be left on the ground
    d.weapon.technique = kind;
    return d;
}

[[nodiscard]] ItemDef armour(DefId id, VisualId visual, const char* name, const char* description, EquipSlot slot, f32 weight, f32 points,
                             u32 value) {
    ItemDef d{};
    d.id          = id;
    d.kind        = ItemKind::Armor;
    d.slot        = slot;
    d.weight      = weight;
    d.value       = value;
    d.visual      = visual;
    d.name        = name;
    d.description = description;
    d.modifiers.push_back({Stat::Armor, ModifierOp::Flat, points});
    return d;
}

[[nodiscard]] ItemDef consumable(DefId id, VisualId visual, const char* name, const char* description, f32 weight, u16 stack, f32 health,
                                 f32 mana, f32 stamina, u32 value) {
    ItemDef d{};
    d.id          = id;
    d.kind        = ItemKind::Consumable;
    d.maxStack    = stack;
    d.weight      = weight;
    d.value       = value;
    d.visual      = visual;
    d.name        = name;
    d.description = description;
    d.consumable.restore[static_cast<usize>(Resource::Health)]  = health;
    d.consumable.restore[static_cast<usize>(Resource::Mana)]    = mana;
    d.consumable.restore[static_cast<usize>(Resource::Stamina)] = stamina;
    return d;
}

[[nodiscard]] ItemDef thing(DefId id, VisualId visual, const char* name, const char* description, f32 weight, u16 stack, u32 value) {
    ItemDef d{};
    d.id          = id;
    d.kind        = ItemKind::Misc;
    d.maxStack    = stack;
    d.weight      = weight;
    d.value       = value;
    d.visual      = visual;
    d.name        = name;
    d.description = description;
    return d;
}

} // namespace

bool registerInventoryContent(inventory::Catalog& catalog) {
    bool ok = true;

    // ---- Weapons. The scales multiply CombatRules' damage and stamina: the
    // steel sword is exactly the blade of v0.6.
    ok &= catalog.define(weapon(item::SteelSword, visual::Sword, "Lâmina de aço",
                                "Aço comum, sem propriedade de antimagia. Corta: ataques físicos e defesa.", 3.0f, DamageType::Slashing, 1.0f,
                                1.0f, 40u));
    ok &= catalog.define(artifact(item::NullifierSword, "Espada de anulação",
                                  "Encerra manifestações elegíveis e dissipa proteções mágicas ao tocar com a lâmina.", technique::Nullifier));
    ok &= catalog.define(artifact(item::ReflectorSword, "Espada de reflexão",
                                  "Devolve manifestações refletíveis. A direção da defesa orienta o retorno.", technique::Reflector));
    ok &= catalog.define(artifact(item::AbsorberSword, "Espada de absorção",
                                  "Armazena energia de manifestações absorvíveis. Ataque forte descarrega a energia armazenada.",
                                  technique::Absorber));
    ok &= catalog.define(weapon(item::IronAxe, visual::Axe, "Machado de ferro", "Pesado e lento de erguer. Corta fundo quando acerta.", 4.5f,
                                DamageType::Slashing, 1.30f, 1.35f, 30u));
    ok &= catalog.define(weapon(item::IronMace, visual::Mace, "Maça de ferro", "Uma cabeça de ferro num cabo curto. Esmaga em vez de cortar.",
                                5.0f, DamageType::Blunt, 1.20f, 1.25f, 28u));
    ok &= catalog.define(weapon(item::Dagger, visual::Dagger, "Adaga", "Leve e curta. Cada golpe custa pouco e tira pouco: perfura.", 0.8f,
                                DamageType::Piercing, 0.65f, 0.55f, 15u));

    // ---- An object with a history. What is written here is the truth of
    // the object; what the player reads is what the character has found out.
    {
        ItemDef old  = weapon(item::OldSword, visual::SwordOld, "Espada antiga", "Aço escurecido pelo tempo. Há uma marca gasta sob a guarda.",
                              3.2f, DamageType::Slashing, 1.10f, 1.0f, 0u);
        old.trueName = "Lâmina da Vigília";
        old.facts.push_back(
            {oldsword::Craft, FactKind::Craft, kNoFact, "O aço foi dobrado muitas vezes: trabalho de oficina, não de forja de aldeia."});
        old.facts.push_back(
            {oldsword::Maker, FactKind::Author, kNoFact, "A marca sob a guarda é de uma família de ferreiros que já não assina lâminas."});
        old.facts.push_back({oldsword::CoastGuess, FactKind::Origin, kNoFact, "Pelo sal na bainha, parece ter vindo do litoral."});
        old.facts.push_back({oldsword::Highlands, FactKind::Origin, oldsword::CoastGuess,
                             "O sal engana: a lâmina foi feita nas terras altas e só depois levada ao mar."});
        old.facts.push_back({oldsword::Name, FactKind::Name, kNoFact, "Quem a empunhou chamava-a Lâmina da Vigília."});
        old.facts.push_back({oldsword::Edge, FactKind::Property, kNoFact, "O fio quase não perde o corte."});
        old.facts.push_back({oldsword::Resolve, FactKind::Property, kNoFact, "Empunhada com intenção, firma a vontade de quem a porta."});
        old.modifiers.push_back({Stat::PhysicalPower, ModifierOp::Percent, 0.08f, oldsword::Edge, false}); // acts unseen
        old.modifiers.push_back({Stat::Will, ModifierOp::Flat, 4.0f, oldsword::Resolve, true});           // sleeps until known
        ok &= catalog.define(std::move(old));
    }

    // ---- Armour. Armor is the RPG core's physical defence: damage x 100 / (100 + Armor).
    ok &= catalog.define(armour(item::LeatherCap, visual::Cap, "Gorro de couro", "Couro curtido e forrado.", EquipSlot::Head, 0.6f, 8.0f, 8u));
    ok &= catalog.define(armour(item::IronHelm, visual::Helm, "Elmo de ferro", "Ferro batido, com protetor de nariz.", EquipSlot::Head, 2.5f,
                                22.0f, 35u));
    ok &= catalog.define(armour(item::LeatherJerkin, visual::Jerkin, "Gibão de couro", "Leve. Protege o tronco sem pesar nos ombros.",
                                EquipSlot::Chest, 3.5f, 28.0f, 25u));
    {
        ItemDef cuirass = armour(item::IronCuirass, visual::Cuirass, "Couraça de ferro",
                                 "Placas de ferro sobre couro. Protege muito e pesa nos passos.", EquipSlot::Chest, 14.0f, 70.0f, 90u);
        cuirass.modifiers.push_back({Stat::MoveSpeed, ModifierOp::Percent, -0.06f});
        ok &= catalog.define(std::move(cuirass));
    }
    {
        ItemDef cloak = armour(item::RuneCloak, visual::Cloak, "Manto de lã rúnica",
                               "Lã grossa com runas bordadas na barra. Guarda o calor do corpo.", EquipSlot::Chest, 2.0f, 6.0f, 60u);
        cloak.modifiers.push_back({Stat::ResistFrost, ModifierOp::Flat, 0.40f});
        cloak.modifiers.push_back({Stat::ResistArcane, ModifierOp::Flat, 0.15f});
        ok &= catalog.define(std::move(cloak));
    }
    ok &= catalog.define(armour(item::IronGauntlets, visual::Gauntlets, "Manoplas de ferro", "Ferro articulado sobre luvas de couro.",
                                EquipSlot::Hands, 1.8f, 12.0f, 30u));
    {
        ItemDef boots = armour(item::LeatherBoots, visual::Boots, "Botas de couro", "Solado firme, cano alto. Boas para andar muito.",
                               EquipSlot::Feet, 1.2f, 6.0f, 18u);
        boots.modifiers.push_back({Stat::MoveSpeed, ModifierOp::Percent, 0.04f});
        ok &= catalog.define(std::move(boots));
    }

    // ---- Consumables.
    ok &= catalog.define(consumable(item::HealthPotion, visual::PotionRed, "Poção de vida", "Um frasco vermelho e espesso. Fecha feridas.",
                                    0.4f, 10, 50.0f, 0.0f, 0.0f, 20u));
    ok &= catalog.define(consumable(item::ManaPotion, visual::PotionBlue, "Poção de mana",
                                    "Um frasco azul, frio ao toque. Repõe a reserva de mana.", 0.4f, 10, 0.0f, 60.0f, 0.0f, 22u));
    ok &= catalog.define(consumable(item::StaminaDraught, visual::PotionGreen, "Tônico de fôlego", "Ervas amargas em infusão. Devolve o fôlego.",
                                    0.4f, 10, 0.0f, 0.0f, 70.0f, 12u));
    ok &= catalog.define(consumable(item::Bread, visual::Bread, "Pão de centeio", "Denso e escuro. Sustenta: um pouco de vida e de fôlego.", 0.3f,
                                    10, 12.0f, 0.0f, 25.0f, 2u));
    {
        ItemDef elixir = consumable(item::StrengthElixir, visual::PotionAmber, "Elixir de força",
                                    "Âmbar e quente na garganta. Por um tempo, os braços aguentam mais.", 0.4f, 5, 0.0f, 0.0f, 0.0f, 45u);
        elixir.consumable.stat      = Stat::Strength;
        elixir.consumable.op        = ModifierOp::Flat;
        elixir.consumable.magnitude = 6.0f;
        elixir.consumable.duration  = 60.0f;
        ok &= catalog.define(std::move(elixir));
    }

    // ---- Other things: weight to carry, value for an economy that does not exist yet.
    ok &= catalog.define(thing(item::IronIngot, visual::Ingot, "Lingote de ferro", "Ferro em barra, pronto para a forja.", 6.0f, 10, 12u));
    ok &= catalog.define(thing(item::CoinPouch, visual::Pouch, "Bolsa de moedas", "Couro amarrado com um cordão. Tilinta.", 0.3f, 20, 25u));
    ok &= catalog.define(
        thing(item::Anvil, visual::Anvil, "Bigorna de ferreiro", "Ferro maciço. Ninguém a leva longe sem sentir.", 45.0f, 1, 120u));
    return ok;
}

const ItemVisual* itemVisual(inventory::VisualId id) noexcept {
    for (const ItemVisual& v : kVisuals) {
        if (v.id == id) {
            return &v;
        }
    }
    return nullptr;
}

std::string_view itemSceneKey(inventory::DefId def) noexcept {
    for (const SceneKey& entry : kSceneKeys) {
        if (entry.def == def) {
            return entry.key;
        }
    }
    return {};
}

inventory::DefId itemOfSceneName(std::string_view objectName, u32& count) noexcept {
    constexpr std::string_view prefix = "item_";
    count                             = 1;
    if (objectName.substr(0, prefix.size()) != prefix) {
        return inventory::kNoDef;
    }
    const std::string_view rest = objectName.substr(prefix.size());
    // The longest key that is the whole name or is followed by '_'.
    const SceneKey* found = nullptr;
    for (const SceneKey& entry : kSceneKeys) {
        if (rest.substr(0, entry.key.size()) == entry.key && (rest.size() == entry.key.size() || rest[entry.key.size()] == '_') &&
            (found == nullptr || entry.key.size() > found->key.size())) {
            found = &entry;
        }
    }
    if (found == nullptr) {
        return inventory::kNoDef;
    }
    // `_x<count>` right after the key: a stack placed as one object.
    std::string_view tail = rest.substr(found->key.size());
    if (tail.size() > 2u && tail[0] == '_' && tail[1] == 'x') {
        tail.remove_prefix(2);
        u32 parsed        = 0;
        const auto result = std::from_chars(tail.data(), tail.data() + tail.size(), parsed);
        if (result.ec == std::errc{} && parsed > 0u && (result.ptr == tail.data() + tail.size() || *result.ptr == '_')) {
            count = parsed;
        }
    }
    return found->def;
}

std::span<const inventory::DefId> startingKit() noexcept { return kStartingKit; }

} // namespace agi::sandbox
