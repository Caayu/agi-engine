#pragma once
#include "../arcana/ArcanaGame.hpp"
#include "agi/ui/Ui.hpp"
#include <filesystem>

namespace agi::sandbox {
// Persistent quick-selection identity. The Equipment and Consumable domains
// stay reserved (item favourites and shortcuts are not part of v0.6.4: an item
// is named by inventory::DefId, which fits `definition` when they come).
// Definitions never depend on visual list order.
enum class SelectionDomain : u8 { Magic = 1, Equipment = 2, Consumable = 3 };
struct SelectionId {
    SelectionDomain domain{SelectionDomain::Magic};
    u32 definition{};
    u8 variant{};
    bool operator==(const SelectionId&) const = default;
};
struct MagicOption { SelectionId id; Ability ability; std::string_view name, description; u8 category; };
[[nodiscard]] std::span<const MagicOption> magicOptions() noexcept;
[[nodiscard]] const MagicOption* findMagic(SelectionId id) noexcept;
// Equipment is the quick weapons page (X); Inventory is everything carried (I).
// Both list items of the inventory and are drawn by the same code. Social
// (v0.6.5) is the laboratory's view of who knows what.
// Dialogue (First Playable) is a conversation with a person of the village: the
// world stays drawn behind it and no tick runs while it is open, like every menu.
enum class UiPage : u8 { None, Magic, Favorites, Equipment, Laboratory, Pause, Inventory, Social, Dialogue };
enum class LabAction : u8 {
    None, Gate, Square, Longhouse, Arena, Circle, Elements, Progression,
    Teach, Train, Resonance, Vestige, Heal, Restore, Drain, Reset,
    Bench, Novice, Veteran, Build, Effect, Emitter, Reload, Save, Load,
    Barrel, Crate, Stool, Gravity, Launch, Slow, Fov, Sensitivity, Invert, Bob, Shoulder, FrameCap, Vsync, Culling, Colliders,
    Forge, Market, ItemKit, Study, Blow, // v0.6.4: where the items are, a bench kit, a bench discovery about an object, a physical blow to try armour against
    SocialYard, SocialPage, Gossip, FalseRumour, OutlawHilda, OutlawYou, ClearSocial, // v0.6.5: the social yard and its bench
    CollisionBench, BenchShotSwept, BenchShotSubsteps, BenchLock, BenchLever, // v0.6.6: the Collision Integrity Lab and what a visitor does there
    BladeBench, BladeStation, BladeReset, BladeSolid, // v0.6.7A: the blade bench, its next station, its things put back, the solid sword on or off
    // v0.6.7B: the gravity bench and the visitor's own gravity: go there, the
    // next station, towards the surface aimed at, the world's back, the next
    // strength, following the ground, changing by itself, things put back.
    GravityBench, GravityStation, GravityAim, GravityRelease, GravityStrength, GravitySurface, GravitySequence, GravityReset,
    Quit
};
// Shared by the executable and adversarial tests. Flush gameplay on every UI
// frame, then require neutral devices before accepting new gameplay edges.
class UiInputGate {
public:
    bool update(const InputSystem& input, const GamepadState& pad, bool consumed, bool paused) noexcept;
private:
    bool m_waitNeutral{};
};
class PlayerUi {
public:
    PlayerUi();
    // Every frame, before gameplay input. UI has its own event-fed InputMap.
    // Returns true for every opening/closing/menu frame (caller flushes gameplay).
    bool update(const InputSystem& input, const GamepadState& pad, f32 dt, ArcanaGame& game, bool enabled);
    // Every frame, with the frame's time: presentation only (bar fill and
    // opacity, how long a notice has been up). Reads the game, changes nothing in it.
    void advance(f32 dt, const ArcanaGame& game) noexcept;
    void draw(ui::Canvas& canvas, const ArcanaGame& game, const PhysicsWorld& world);
    void open(UiPage page) noexcept;
    // E on a person with a conversation (VillageApp): opens it in the game and shows it. False: nothing to say.
    bool openDialogue(ArcanaGame& game, identity::CharacterId who);
    // Where the last draw put the choices of the conversation (tests of layout and of the mouse).
    [[nodiscard]] std::span<const ui::Rect> dialogueRects() const noexcept { return {m_dialogueRows.data(), m_dialogueCount}; }
    [[nodiscard]] UiPage page() const noexcept { return m_page; }
    [[nodiscard]] bool paused() const noexcept { return m_page != UiPage::None; }
    [[nodiscard]] LabAction takeLabAction() noexcept;
    [[nodiscard]] bool favorite(SelectionId id) const noexcept;
    bool toggleFavorite(SelectionId id) noexcept;
    bool assign(usize slot, SelectionId id) noexcept;
    bool activate(usize slot, ArcanaGame& game);
    bool save(const std::filesystem::path& file) const;
    bool load(const std::filesystem::path& file);
    [[nodiscard]] f32 scale() const noexcept { return m_scale; }
    void setScale(f32 scale) noexcept;
    void setCategory(u8 category) noexcept { m_category = category; m_focus = 0; m_scroll = 0; }
    // Inventory page: 0 everything, 1 weapons, 2 armour, 3 consumables, 4 other things.
    void setItemCategory(u8 category) noexcept { m_itemCategory = category < 5 ? category : u8{0}; m_focus = 0; m_scroll = 0; }
    void setFocus(i32 row) noexcept { m_focus = row; }
    [[nodiscard]] bool dirty() const noexcept { return m_dirty; }
    void clearDirty() noexcept { m_dirty = false; }
    [[nodiscard]] std::span<const SelectionId> slots() const noexcept { return m_slots; }

    // One line from the application (a laboratory command, a save): shown where
    // the game's own messages are, for a few seconds. Copied, never allocated.
    void setStatus(std::string_view text) noexcept;
    // One line the application keeps on the HUD for as long as it lasts
    // (v0.6.7B: whose gravity the player has). Empty: nothing. Copied.
    void setContext(std::string_view text) noexcept;
    // False where the keys on screen would be wrong (the historical --arcana-demo bindings).
    void setKeyHints(bool shown) noexcept { m_keyHints = shown; }
    // The Northern Valley: the game, not the laboratory. No F10, no laboratory in the pause menu,
    // and the keys and the loadout are shown while the player starts and when something changes,
    // not for ever (the world is what is seen).
    void setGameMode(bool on) noexcept { m_gameMode = on; }
    [[nodiscard]] bool gameMode() const noexcept { return m_gameMode; }

    // The HUD's three bars. Where one is drawn on a canvas of this logical
    // size, how full it is drawn and how opaque: read by tests, never by rules.
    [[nodiscard]] static ui::Rect barRect(rpg::Resource resource, f32 width, f32 height) noexcept;
    [[nodiscard]] f32 barFill(rpg::Resource resource) const noexcept { return m_barShown[static_cast<usize>(resource)]; }
    [[nodiscard]] f32 barOpacity(rpg::Resource resource) const noexcept { return m_barAlpha[static_cast<usize>(resource)]; }
    // Where the last draw put what can be clicked (empty: not on this screen). For tests of layout.
    [[nodiscard]] std::span<const ui::Rect> slotRects() const noexcept { return m_slotButtons; }
    [[nodiscard]] std::array<ui::Rect,4> controlRects() const noexcept { return {m_list, m_equipButton, m_favoriteButton, m_backButton}; }

private:
    void rebuild(const ArcanaGame& game) noexcept;
    void select(ArcanaGame& game);
    void configureInput();
    void drawHud(ui::Canvas& canvas, const ArcanaGame& game, const PhysicsWorld& world);
    void drawFavorites(ui::Canvas& canvas, const ArcanaGame& game);
    void drawPage(ui::Canvas& canvas, const ArcanaGame& game);
    void drawInventory(ui::Canvas& canvas, const ArcanaGame& game);
    void drawSocial(ui::Canvas& canvas, const ArcanaGame& game);
    void drawDialogue(ui::Canvas& canvas, const ArcanaGame& game);
    bool updateDialogue(const InputSystem& input, ArcanaGame& game, bool enabled);
    void drawSlots(ui::Canvas& canvas, f32 x, f32 y, SelectionId focused);
    void drawButton(ui::Canvas& canvas, ui::Rect rect, std::string_view label);
    enum Action : u16 { Magic, Favorites, Equipment, Laboratory, Back, Up, Down, Left, Right, Accept, Favorite, ScaleUp, ScaleDown, Quiet, Inventory, Drop,
                       Slot0, Slot1, Slot2, Slot3, Slot4, Slot5, Slot6, Slot7, Count };
    InputMap m_input{Count,0};
    UiPage m_page{UiPage::None};
    u8 m_category{};
    i32 m_focus{}, m_scroll{}, m_visible{9};
    std::array<const MagicOption*, 24> m_rows{};
    // The rows of the two item pages: what is carried, by identity (never a position kept across frames).
    std::array<inventory::ItemId, inventory::InventoryWorld::kMaxEntries> m_items{};
    u8 m_itemCategory{};
    i32 m_count{};
    std::array<SelectionId,18> m_favorites{}; // 18 is the saved format (AGI_UI 1): not grown with the list of techniques
    std::array<SelectionId,8> m_slots{};
    std::array<Key,8> m_keys{Key::Num1,Key::Num2,Key::Num3,Key::Num4,Key::Num5,Key::Num6,Key::Num7,Key::Num8};
    LabAction m_lab{LabAction::None};
    f32 m_scale{1};
    bool m_quiet{}, m_dirty{}, m_keyHints{true};
    bool m_gameMode{false};
    f32  m_playTime{0};
    ui::Rect m_list{};
    f32 m_drawScale{1}, m_tabWidth{180}, m_rowHeight{40};
    ui::Rect m_equipButton{}, m_favoriteButton{}, m_backButton{};
    std::array<ui::Rect,8> m_slotButtons{};
    f32 m_mouseX{}, m_mouseY{};
    i32 m_rebind{-1};
    std::string_view m_notice{};
    std::array<ui::Rect, DialogueSession::kMaxChoices> m_dialogueRows{};
    usize m_dialogueCount{};

    // HUD presentation state (advance): what is drawn of each resource, never the resource.
    std::array<f32,3> m_barShown{1,1,1}, m_barAlpha{1,1,1}, m_barIdle{}, m_barLast{};
    bool m_barInit{};
    const MagicOption* m_lastMagic{};
    inventory::ItemId m_lastWeapon{inventory::kNoItem};
    f32 m_magicAge{1000}, m_swordAge{1000};
    std::array<char,220> m_status{};
    std::array<char,160> m_context{};
    usize m_contextLength{};
    usize m_statusLength{};
    f32 m_statusAge{1000};
};
} // namespace agi::sandbox
