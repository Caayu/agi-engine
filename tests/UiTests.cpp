// Real PlayerUi, InputMap, ArcanaGame and D3D12 UI pass. --bench measures
// retained CPU geometry; GPU path runs Debug Layer/GBV (not a performance run).
#include "VillageYardHarness.hpp"
#include "../sandbox/src/ui/PlayerUi.hpp"
#include "../sandbox/src/social/SocialBench.hpp"
#include <chrono>
#include <fstream>

int main(int argc, char** argv) {
    const bool bench=argc>1 && std::string_view(argv[1])=="--bench";
    Yard yard;
    PlayerUi menu;
    InputSystem input;
    GamepadState pad{};
    ui::Canvas canvas;
    // All stable definitions and variants select directly without casting.
    yard.game.setProfile(Profile::Veteran);
    const auto mana=yard.game.rpg().resource(yard.game.player(),rpg::Resource::Mana);
    for (const auto& option:magicOptions()) {
        const auto entry=yard.game.abilityEntry(option.ability,option.id.variant);
        if (!entry.known) continue;
        AGI_EXPECT(yard.game.equipAbility(option.ability,option.id.variant));
        AGI_EXPECT(yard.game.ability()==option.ability);
        if (option.ability==Ability::GravityField) AGI_EXPECT(static_cast<u8>(yard.game.fieldVariant())==option.id.variant);
        AGI_EXPECT(yard.game.rpg().resource(yard.game.player(),rpg::Resource::Mana)==mana);
    }
    AGI_EXPECT(!yard.game.equipAbility(Ability::GravityField,7));
    AGI_EXPECT(yard.game.abilityEntry(Ability::Fire).cost<yard.game.config().rules.fireMana);
    for (u8 i=0;i<4;++i) { AGI_EXPECT(yard.game.equipSword(static_cast<Sword>(i))); AGI_EXPECT(yard.game.sword()==static_cast<Sword>(i)); }
    const auto id=magicOptions()[4].id;
    AGI_EXPECT(menu.assign(2,id)); AGI_EXPECT(menu.favorite(id)); AGI_EXPECT(menu.activate(2,yard.game));
    AGI_EXPECT(yard.game.fieldVariant()==FieldVariant::Inverted);
    const auto file=std::filesystem::temp_directory_path()/"agi-ui-test.cfg";
    AGI_EXPECT(menu.save(file)); PlayerUi restored; AGI_EXPECT(restored.load(file)); AGI_EXPECT(restored.slots()[2]==id);
    { std::ofstream bad(file); bad<<"AGI_UI 1\nNaN 0\n"; }
    AGI_EXPECT(!restored.load(file)); AGI_EXPECT(restored.slots()[2]==id);
    std::error_code ec; std::filesystem::remove(file,ec);
    AGI_EXPECT(menu.toggleFavorite(id)); AGI_EXPECT(!menu.activate(2,yard.game));
    yard.game.setProfile(Profile::Novice);
    AGI_EXPECT(!yard.game.equipAbility(Ability::Singularity));
    AGI_EXPECT(yard.game.progression().teach(kPlayerCharacter,knowledge::Singularity));
    const auto unavailable=yard.game.abilityEntry(Ability::Singularity);
    AGI_EXPECT(unavailable.known && !unavailable.controlled && !unavailable.usable());
    AGI_EXPECT(yard.game.equipAbility(Ability::Singularity));
    const auto beforeRefusal=yard.game.rpg().resource(yard.game.player(),rpg::Resource::Mana);
    yard.press(&PlayerCommands::cast);
    AGI_EXPECT(yard.game.rpg().resource(yard.game.player(),rpg::Resource::Mana)==beforeRefusal);
    // Short taps (down+up in one frame), mouse focus and pad navigation use
    // the production event path, not direct calls to private menu operations.
    auto tap=[&](Key key) {
        input.beginFrame(); input.onKeyStateChanged(static_cast<u16>(key),true); input.onKeyStateChanged(static_cast<u16>(key),false);
        return menu.update(input,pad,1.f/30,yard.game,true);
    };
    AGI_EXPECT(tap(Key::M)); AGI_EXPECT(menu.paused());
    const auto frozen=yard.game.rpg().resource(yard.game.player(),rpg::Resource::Mana);
    for (int i=0;i<100;++i) { input.beginFrame(); menu.update(input,pad,.1f,yard.game,true); }
    AGI_EXPECT(frozen==yard.game.rpg().resource(yard.game.player(),rpg::Resource::Mana));
    AGI_EXPECT(tap(Key::Enter)); AGI_EXPECT(menu.paused());
    AGI_EXPECT(tap(Key::Escape)); AGI_EXPECT(!menu.paused());
    // v0.6.4: the inventory by the same event path. The game decides every action; the menu only asks.
    {
        const auto& bag=yard.game.inventory();
        const auto armour=[&] { return yard.game.rpg().stat(yard.game.player(),rpg::Stat::Armor); };
        yard.game.giveBenchKit();
        AGI_EXPECT(tap(Key::I)); AGI_EXPECT(menu.page()==UiPage::Inventory);
        const auto frozenTime=yard.game.messageAge();
        tap(Key::Down); tap(Key::Enter);                                   // the second thing carried: the nullifying sword
        AGI_EXPECT(yard.game.sword()==Sword::Nullifier && yard.game.armed());
        tap(Key::Enter); AGI_EXPECT(!yard.game.armed());                   // the same action takes it off
        tap(Key::E); AGI_EXPECT(yard.game.sword()==Sword::Nullifier);      // E is Enter in a menu
        const auto records=bag.items(kPlayerHolder).size();
        tap(Key::R); AGI_EXPECT(bag.items(kPlayerHolder).size()==records); // an artifact is its bearer's: not dropped
        tap(Key::Right); tap(Key::Right);                                  // two categories on: armour
        AGI_EXPECT(armour()==0); tap(Key::Enter); AGI_EXPECT(armour()>0);  // the first piece of it goes on
        tap(Key::R);                                                       // dropped while worn: it comes off, and lies in the world
        AGI_EXPECT(bag.items(kPlayerHolder).size()==records-1 && armour()==0 && bag.looseItems().size()>0);
        tap(Key::Left); tap(Key::Left); tap(Key::Left);                    // round to the last category
        AGI_EXPECT(yard.game.messageAge()==frozenTime || yard.game.messageAge()==0); // no tick ran: only what an action said is new
        AGI_EXPECT(tap(Key::X)); AGI_EXPECT(menu.page()==UiPage::Equipment);
        tap(Key::Enter); AGI_EXPECT(yard.game.sword()==Sword::Steel);      // the quick page lists weapons only, the steel one first
        AGI_EXPECT(tap(Key::I)); AGI_EXPECT(menu.page()==UiPage::Inventory);
        AGI_EXPECT(tap(Key::I)); AGI_EXPECT(!menu.paused());               // the key that opens it closes it
        for (int i=0;i<7;++i) (void)yard.game.studyLegacy();               // the longest description there is, for the layout checks below
    }
    UiInputGate gate;
    InputMap combat(2,1);
    combat.bindAction(0,ButtonBinding::key(Key::F));
    combat.bindAction(1,ButtonBinding::mouse(MouseButton::Left));
    combat.bindAxis(0,AxisBinding::keys(Key::S,Key::W));
    input.beginFrame(); input.onKeyStateChanged(static_cast<u16>(Key::W),true);
    input.onMouseButtonChanged(MouseButton::Left,true);
    bool blocked=gate.update(input,pad,true,true);
    combat.update(input,pad,.1f,!blocked);
    AGI_EXPECT(!combat.isDown(1) && combat.axis(0)==0);
    input.beginFrame();
    blocked=gate.update(input,pad,true,false); combat.update(input,pad,.1f,!blocked);
    AGI_EXPECT(!combat.consumePress(1,1));
    input.beginFrame(); input.onKeyStateChanged(static_cast<u16>(Key::W),false); input.onMouseButtonChanged(MouseButton::Left,false);
    input.onKeyStateChanged(static_cast<u16>(Key::F),true); input.onKeyStateChanged(static_cast<u16>(Key::F),false);
    blocked=gate.update(input,pad,false,false); combat.update(input,pad,.1f,!blocked);
    AGI_EXPECT(blocked && !combat.consumePress(0,1));
    input.beginFrame(); blocked=gate.update(input,pad,false,false); AGI_EXPECT(!blocked);
    input.onKeyStateChanged(static_cast<u16>(Key::F),true); input.onKeyStateChanged(static_cast<u16>(Key::F),false);
    combat.update(input,pad,.1f,!blocked); AGI_EXPECT(combat.consumePress(0,1)); AGI_EXPECT(!combat.consumePress(0,1));
    pad.setButton(GamepadButton::Back,true); input.beginFrame(); menu.update(input,pad,.016f,yard.game,true);
    AGI_EXPECT(menu.page()==UiPage::Magic); pad={};
    // Clip never writes vertices outside the rectangle, including partial UVs.
    canvas.begin(1280,720); canvas.clip({10,20,50,60}); canvas.image({0,0,100,100},{0,0,1,1},{1,1,1,1});
    AGI_EXPECT(canvas.vertices().size()==6);
    for (const auto& v:canvas.vertices()) { AGI_EXPECT(v.x>=10&&v.x<=60&&v.y>=20&&v.y<=80); AGI_EXPECT(near(v.u,v.x/100,.0001f)); }
    // Canvas helpers the HUD stands on. A headless canvas has no atlas: every glyph advances 16/32 of the size.
    canvas.begin(1280,720); canvas.frame({100,100,40,20},1,{1,1,1,1});
    AGI_EXPECT(canvas.vertices().size()==24);
    for (const auto& v:canvas.vertices()) AGI_EXPECT(v.x>=100&&v.x<=140&&v.y>=100&&v.y<=120);
    canvas.begin(1280,720); canvas.rect({0,0,10,10},{1,1,1,0}); AGI_EXPECT(canvas.vertices().empty()); // nothing to blend, nothing sent
    canvas.begin(1280,720); canvas.text(0,0,"a\tb\r",16,{1,1,1,1}); AGI_EXPECT(canvas.vertices().size()==12); // control codes: no glyph, no white box
    AGI_EXPECT(near(canvas.textWidth("ab\ncdef",32),64,.001f)); // the widest line
    AGI_EXPECT(near(canvas.textWidth("a\xE2\x80\x94" "b",32),48,.001f)); // an em dash folds onto one Latin-1 glyph
    const std::string_view paragraph="uma frase longa o bastante para quebrar em mais de uma linha dentro da caixa";
    canvas.begin(1280,720);
    const f32 measured=canvas.wrappedHeight(200,paragraph,16,1000);
    AGI_EXPECT(measured>16*1.35f*2); AGI_EXPECT(near(canvas.wrappedText({0,0,200,1000},paragraph,16,{1,1,1,1}),measured,.001f));
    for (const auto& v:canvas.vertices()) AGI_EXPECT(v.x<=200+16*1.5f);
    AGI_EXPECT(near(canvas.wrappedHeight(200,paragraph,16,16*1.35f*2+1),16*1.35f*2,.001f)); // stops at the height given
    // Every screen at every validated resolution stays on the canvas, HUD included.
    // The scale is the executable's: the window against 1280x720, times the player's 85% to 125%,
    // never leaving less than 660 logical pixels of height. What can be clicked is whole on the screen.
    // v0.6.5: something for the social page to say (the bench's outlaw, then a round of conversation).
    (void)benchOutlawStrikes(yard.game.society(),person::Hilda);
    (void)benchConversationRound(yard.game.society());
    const auto vertices=canvas.vertices().capacity();
    menu.setStatus("uma linha do aplicativo");
    for (const auto page : {UiPage::None,UiPage::Magic,UiPage::Favorites,UiPage::Equipment,UiPage::Laboratory,UiPage::Pause,UiPage::Inventory,UiPage::Social}) {
        menu.open(page);
        if (page==UiPage::Inventory) { menu.setItemCategory(1); menu.setFocus(7); } // weapons, on the object with a history
        if (page==UiPage::Social) menu.setFocus(0);                                // Ingrid: the longest detail (the law)
        for (const auto& size : std::array<math::Vec2,6>{{{1280,720},{1920,1080},{2560,1440},{3840,2160},{1024,768},{2560,1080}}}) {
            for (const f32 player : {.85f,1.f,1.25f}) {
                const f32 scale=std::min(std::min(size.x/1280,size.y/720)*player,size.y/660);
                canvas.begin(size.x,size.y,scale); menu.advance(1.f/60,yard.game); menu.draw(canvas,yard.game,yard.world);
                AGI_EXPECT(!canvas.vertices().empty());
                for (const auto& v:canvas.vertices()) AGI_EXPECT(v.x>=0 && v.x<=canvas.width() && v.y>=0 && v.y<=canvas.height());
                auto whole=[&](const ui::Rect& r) { return r.w==0 || (r.x>=0 && r.y>=0 && r.x+r.w<=canvas.width() && r.y+r.h<=canvas.height()); };
                for (const auto& r:menu.slotRects()) AGI_EXPECT(whole(r));
                for (const auto& r:menu.controlRects()) AGI_EXPECT(whole(r));
                const bool shortcuts=page==UiPage::Magic || page==UiPage::Favorites;
                AGI_EXPECT((menu.slotRects()[7].w>0)==shortcuts); // eight shortcuts where a technique can be given one
                // Nothing clickable under anything else clickable.
                const auto controls=menu.controlRects();
                auto apart=[](const ui::Rect& a,const ui::Rect& b) { return a.w==0 || b.w==0 || a.x+a.w<=b.x || b.x+b.w<=a.x || a.y+a.h<=b.y || b.y+b.h<=a.y; };
                for (const auto& slot:menu.slotRects()) for (const auto& control:controls) AGI_EXPECT(apart(slot,control));
                for (usize i=0;i<controls.size();++i) for (usize j=i+1;j<controls.size();++j) AGI_EXPECT(apart(controls[i],controls[j]));
            }
        }
    }
    AGI_EXPECT(canvas.vertices().capacity()==vertices);
    // The three bars: one size, one line, mana left of health left of stamina, well apart, at any size.
    using rpg::Resource;
    for (const auto& size : std::array<math::Vec2,5>{{{1280,720},{880,660},{1707,720},{2560,1080},{1024,768}}}) {
        const auto manaBar=PlayerUi::barRect(Resource::Mana,size.x,size.y),healthBar=PlayerUi::barRect(Resource::Health,size.x,size.y),staminaBar=PlayerUi::barRect(Resource::Stamina,size.x,size.y);
        AGI_EXPECT(manaBar.w==healthBar.w && healthBar.w==staminaBar.w && manaBar.h==healthBar.h && healthBar.h==staminaBar.h);
        AGI_EXPECT(manaBar.y==healthBar.y && healthBar.y==staminaBar.y && manaBar.h<=8 && manaBar.y+manaBar.h<size.y);
        AGI_EXPECT(manaBar.x>0 && staminaBar.x+staminaBar.w<size.x);
        AGI_EXPECT(healthBar.x-(manaBar.x+manaBar.w)>=manaBar.w*.4f && staminaBar.x-(healthBar.x+healthBar.w)>=manaBar.w*.4f);
        AGI_EXPECT(near(healthBar.x+healthBar.w*.5f,size.x*.5f,.01f));
        AGI_EXPECT(near(manaBar.x,size.x-(staminaBar.x+staminaBar.w),.01f)); // mirrored about the centre
    }
    // Full and untouched, a bar fades away; spending, damage or recovery brings it back at once.
    {
        PlayerUi hud; auto& rules=yard.game.rpg(); const auto who=yard.game.player();
        for (const auto r:{Resource::Health,Resource::Mana,Resource::Stamina}) rules.restore(who,r,1.e9f);
        hud.advance(1.f/60,yard.game);
        for (const auto r:{Resource::Health,Resource::Mana,Resource::Stamina}) { AGI_EXPECT(hud.barOpacity(r)==1); AGI_EXPECT(hud.barFill(r)==1); }
        for (int i=0;i<60;++i) hud.advance(1.f/60,yard.game);
        AGI_EXPECT(hud.barOpacity(Resource::Mana)==1); // one second: still there
        for (int i=0;i<120;++i) hud.advance(1.f/60,yard.game);
        for (const auto r:{Resource::Health,Resource::Mana,Resource::Stamina}) AGI_EXPECT(hud.barOpacity(r)==0);
        canvas.begin(1280,720); hud.setKeyHints(false); hud.draw(canvas,yard.game,yard.world);
        const auto hidden=canvas.vertices().size();
        const f32 maximum=rules.resourceMax(who,Resource::Mana);
        AGI_EXPECT(rules.drain(who,Resource::Mana,maximum*.4f)>0);
        hud.advance(1.f/60,yard.game);
        AGI_EXPECT(hud.barOpacity(Resource::Mana)==1); // the frame it was spent in
        AGI_EXPECT(hud.barOpacity(Resource::Health)==0 && hud.barOpacity(Resource::Stamina)==0);
        AGI_EXPECT(hud.barFill(Resource::Mana)<1 && hud.barFill(Resource::Mana)>.6f); // on its way down, not there yet
        canvas.begin(1280,720); hud.draw(canvas,yard.game,yard.world);
        AGI_EXPECT(canvas.vertices().size()==hidden+6*8); // one bar: halo, track, fill, edge and a frame of four
        for (int i=0;i<60;++i) hud.advance(1.f/60,yard.game);
        AGI_EXPECT(near(hud.barFill(Resource::Mana),rules.resource(who,Resource::Mana)/maximum,.001f)); // what is drawn is the resource
        AGI_EXPECT(hud.barOpacity(Resource::Mana)==1); // not full: it stays
        rules.restore(who,Resource::Mana,1.e9f); hud.advance(1.f/60,yard.game);
        AGI_EXPECT(hud.barOpacity(Resource::Mana)==1); // recovery shows too
        for (int i=0;i<200;++i) hud.advance(1.f/60,yard.game);
        AGI_EXPECT(hud.barOpacity(Resource::Mana)==0);
        AGI_EXPECT(rules.drain(who,Resource::Stamina,5)>0); hud.advance(1.f/60,yard.game);
        AGI_EXPECT(hud.barOpacity(Resource::Stamina)==1 && hud.barOpacity(Resource::Mana)==0);
        for (const auto r:{Resource::Health,Resource::Mana,Resource::Stamina}) rules.restore(who,r,1.e9f);
        // A status longer than its buffer is cut at a character, never inside one.
        std::string longStatus; for (int i=0;i<150;++i) longStatus+="\xC3\xA7";
        hud.setStatus(longStatus); canvas.begin(1280,720); hud.draw(canvas,yard.game,yard.world);
        for (const auto& v:canvas.vertices()) AGI_EXPECT(v.x>=0 && v.x<=1280 && v.y>=0 && v.y<=720);
    }
    yard.game.setProfile(Profile::Bench); yard.load(); AGI_EXPECT(restored.activate(2,yard.game));
    // No heap growth while drawing/navigating the already warmed menu.
    menu.open(UiPage::Magic); canvas.begin(1280,720); menu.draw(canvas,yard.game,yard.world);
    const auto before=MemoryTracker::captureSnapshot();
    const auto start=std::chrono::steady_clock::now();
    for (int i=0;i<2000;++i) {
        tap(i%2?Key::Down:Key::Up); canvas.begin(1280,720); menu.draw(canvas,yard.game,yard.world);
    }
    const auto us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/2000;
    const auto delta=MemoryTracker::diff(before,MemoryTracker::captureSnapshot());
    if (MemoryTracker::isEnabled()) AGI_EXPECT(delta.allocations==0);
    // The same for the inventory: every row and the whole detail asked of the game each frame, nothing allocated.
    menu.open(UiPage::Inventory); canvas.begin(1280,720); menu.draw(canvas,yard.game,yard.world);
    const auto bagBefore=MemoryTracker::captureSnapshot();
    for (int i=0;i<2000;++i) {
        tap(i%7==0?Key::Right:i%2?Key::Down:Key::Up); canvas.begin(1280,720); menu.draw(canvas,yard.game,yard.world);
    }
    const auto bagDelta=MemoryTracker::diff(bagBefore,MemoryTracker::captureSnapshot());
    if (MemoryTracker::isEnabled()) AGI_EXPECT(bagDelta.allocations==0);
    AGI_EXPECT(menu.page()==UiPage::Inventory);
    std::printf("UI inventory: %llu allocations in 2000 navigations\n",static_cast<unsigned long long>(bagDelta.allocations));
    // And the social page: every line asked of the social world and written into buffers.
    menu.open(UiPage::Social); canvas.begin(1280,720); menu.draw(canvas,yard.game,yard.world);
    const auto socialBefore=MemoryTracker::captureSnapshot();
    for (int i=0;i<2000;++i) {
        tap(i%2?Key::Down:Key::Up); canvas.begin(1280,720); menu.draw(canvas,yard.game,yard.world);
    }
    const auto socialDelta=MemoryTracker::diff(socialBefore,MemoryTracker::captureSnapshot());
    if (MemoryTracker::isEnabled()) AGI_EXPECT(socialDelta.allocations==0);
    AGI_EXPECT(menu.page()==UiPage::Social);
    std::printf("UI social: %llu allocations in 2000 navigations\n",static_cast<unsigned long long>(socialDelta.allocations));
    std::printf("UI update+geometry: %.2f us/frame, %llu allocations in 2000 navigations, %zu bytes retained vertices\n",us,static_cast<unsigned long long>(delta.allocations),vertices*sizeof(ui::Vertex));
    // The HUD the player looks at while playing: status line up, bars animating, nothing allocated.
    tap(Key::Escape); AGI_EXPECT(!menu.paused());
    menu.setStatus("uma linha do aplicativo, longa o bastante para ser medida e quebrada em duas linhas na largura do HUD");
    canvas.begin(1280,720); menu.advance(1.f/60,yard.game); menu.draw(canvas,yard.game,yard.world);
    const auto hudBefore=MemoryTracker::captureSnapshot();
    const auto hudStart=std::chrono::steady_clock::now();
    for (int i=0;i<2000;++i) {
        if (i%400==0) menu.setStatus("outra linha do aplicativo");
        if (i%300==0) yard.game.rpg().drain(yard.game.player(),rpg::Resource::Stamina,3);
        input.beginFrame(); menu.update(input,pad,1.f/60,yard.game,true);
        canvas.begin(1280,720); menu.advance(1.f/60,yard.game); menu.draw(canvas,yard.game,yard.world);
    }
    const auto hudUs=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-hudStart).count()/2000;
    const auto hudDelta=MemoryTracker::diff(hudBefore,MemoryTracker::captureSnapshot());
    if (MemoryTracker::isEnabled()) AGI_EXPECT(hudDelta.allocations==0);
    std::printf("HUD update+geometry: %.2f us/frame, %llu allocations in 2000 frames, %zu vertices in the last\n",hudUs,static_cast<unsigned long long>(hudDelta.allocations),canvas.vertices().size());
    menu.open(UiPage::Magic);
    if (bench) return g_failures?1:0;
    GraphicsDevice device;
    GraphicsDeviceDesc desc{}; desc.width=1280; desc.height=720; desc.enableDebugLayer=true; desc.enableGpuValidation=true;
    AGI_EXPECT(device.initialize(desc));
    const bool diagnostics=device.diagnostics().debugLayer && device.diagnostics().gpuValidation;
    {
        ui::Renderer renderer; AGI_EXPECT(renderer.initialize(device,canvas));
        // Alpha and clipping are verified against pixels from the real pass.
        canvas.begin(1280,720); canvas.rect({10,10,100,100},{1,0,0,.5f}); canvas.clip({20,20,10,10}); canvas.rect({0,0,100,100},{0,1,0,1});
        AGI_EXPECT(device.beginFrame({0,0,0,1})); AGI_EXPECT(renderer.render(device,canvas)); AGI_EXPECT(device.endFrame());
        std::vector<u32> pixels; u32 width{},height{}; AGI_EXPECT(device.readBackbufferRGBA8(pixels,width,height));
        if (pixels.size()>1280*31) {
            AGI_EXPECT((pixels[15*width+15]&255u)>=126 && (pixels[15*width+15]&255u)<=129);
            AGI_EXPECT(((pixels[25*width+25]>>8)&255u)==255);
            AGI_EXPECT(pixels[5*width+5]==0xff000000u);
        }
        AGI_EXPECT(device.resize(1920,1080));
        canvas.begin(1920,1080,1.5f); menu.draw(canvas,yard.game,yard.world);
        AGI_EXPECT(device.beginFrame({0,0,0,1})); AGI_EXPECT(renderer.render(device,canvas)); AGI_EXPECT(device.endFrame());
        // Shut down with submitted work pending: retired by fence, and nothing is drawn afterwards.
        renderer.shutdown();
        AGI_EXPECT(device.beginFrame({0,0,0,1})); AGI_EXPECT(!renderer.render(device,canvas)); AGI_EXPECT(device.endFrame());
    }
    AGI_EXPECT(device.waitIdle());
    for (const auto& message:device.diagnosticMessages()) std::cout<<message<<'\n';
    AGI_EXPECT(device.diagnostics().errors==0);
    AGI_EXPECT(device.shutdown());
    if (g_failures) return 1;
    if (!diagnostics) return 77;
    std::puts("All UI tests passed (real D3D12 alpha, clipping, resize and retirement)."); return 0;
}
