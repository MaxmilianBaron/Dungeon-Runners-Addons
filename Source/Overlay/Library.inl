static void OpenExtensionSettings() {
    extensionMessage.clear();
    extensionPage=0; extensionReadable=true;
    const auto* extension=activeAddon->extension;
    const auto* advanced=activeAddon->advanced;
    for (unsigned i=0;i<(advanced ? advanced->optionCount : extension->optionCount);++i) {
        extensionDraft[i]=advanced ? AddonRegistry::ReadSetting(*advanced,i) : AddonRegistry::Read(*extension,i);
        if (extensionDraft[i]<0) { extensionReadable=false; extensionMessage="This addon could not read its settings."; }
    }
}

static void DrawAdvancedSettings(UiPoint origin,UiPoint scale) {
    auto point=[origin,scale](float x,float y) { return At(origin,scale,x,y); };
    const auto& settings=*activeAddon->advanced;
    const int pageStep=OptionRow("Settings:",settings.pages[extensionPage],point(10,54),scale,"Choose a settings page. Okay saves and applies all pages. Back or Escape discards changes.",point(355,54),origin.x);
    if (pageStep) extensionPage=(extensionPage+settings.pageCount+pageStep)%settings.pageCount;
    unsigned row=0;
    for (unsigned i=0;i<settings.optionCount;++i) {
        const auto& option=settings.options[i];
        if (option.page!=extensionPage) continue;
        char text[32];
        const int value=extensionDraft[i];
        if (value<0) strcpy_s(text,"Unavailable");
        else if (option.format==ExtensionValueFormat::Toggle) strcpy_s(text,value ? "On" : "Off");
        else if (option.format==ExtensionValueFormat::Percent) sprintf_s(text,"%d%%",value);
        else if (option.format==ExtensionValueFormat::TenthsSeconds) sprintf_s(text,"%d.%d s",value/10,value%10);
        else sprintf_s(text,"%d",value);
        const float y=94+34.0f*row++;
        Ui::PushID(static_cast<int>(i));
        const int step=OptionRow(option.label,text,point(10,y),scale,option.help,point(355,y),origin.x);
        if (step && extensionReadable) {
            extensionDraft[i]=option.format==ExtensionValueFormat::Toggle ? value^1 : std::clamp(value+step*option.step,option.minimum,option.maximum);
            extensionMessage.clear();
        }
        Ui::PopID();
    }
    if (row<7) {
        Ui::GetWindowDrawList()->PushClipRect(point(34,100+34.0f*row),point(316,368));
        BodyText(Ui::GetWindowDrawList(),activeAddon->description,point(34,100+34.0f*row),scale,BodyColor,282*scale.x);
        Ui::GetWindowDrawList()->PopClipRect();
    }
    if (DrawSkinControl("Defaults",point(105,374),scale) && extensionReadable) {
        for (unsigned i=0;i<settings.optionCount;++i) extensionDraft[i]=settings.options[i].initial;
        extensionMessage.clear();
    }
    char status[192]{};
    const bool hasStatus=activeAddon->extension && addonRegistry.Status(*activeAddon->extension,status,sizeof(status));
    const char* message=extensionMessage.empty() ? (hasStatus ? status : "Okay saves and applies all pages immediately.") : extensionMessage.c_str();
    Ui::GetWindowDrawList()->PushClipRect(point(24,415),point(326,447));
    BodyText(Ui::GetWindowDrawList(),message,point(24,415),scale,extensionMessage.empty() ? BodyColor : GoldColor,302*scale.x);
    Ui::GetWindowDrawList()->PopClipRect();
    if (HoverArea(point(24,415),UiPoint(302*scale.x,32*scale.y))) QueueHelp(message,point(355,415),scale,origin.x);
    if (DrawSkinControl("Okay",point(24,452),scale) && extensionReadable) {
        char error[192]{};
        if (AddonRegistry::ApplySettings(settings,extensionDraft,error,sizeof(error))) activeAddon=nullptr;
        else extensionMessage=error[0] ? error : "Could not save settings. Please try again.";
    }
    if (DrawSkinControl("Back",point(185,452),scale)) activeAddon=nullptr;
}

static void DrawExtensionSettings(UiPoint origin,UiPoint scale) {
    auto point=[origin,scale](float x,float y) { return At(origin,scale,x,y); };
    const auto& extension=*activeAddon->extension;
    Heading(Ui::GetWindowDrawList(),extension.name,point(34,20),scale,280);
    if (activeAddon->advanced) { DrawAdvancedSettings(origin,scale); return; }
    for (unsigned i=0;i<extension.optionCount;++i) {
        const float y=58+38.0f*i;
        if (OptionRow(extension.options[i].label,extensionDraft[i]>0 ? "On" : "Off",point(10,y),scale,extension.options[i].help,point(355,y),origin.x) && extensionReadable) { extensionDraft[i]^=1; extensionMessage.clear(); }
    }
    if (!extension.optionCount) BodyText(Ui::GetWindowDrawList(),extension.description,point(34,58),scale,BodyColor,280*scale.x);
    if (!extensionMessage.empty()) BodyText(Ui::GetWindowDrawList(),extensionMessage.c_str(),point(34,211),scale,GoldColor,282*scale.x);
    if (DrawSkinControl("Okay",point(24,232),scale) && extensionReadable) {
        if (!extension.optionCount || AddonRegistry::Apply(extension,extensionDraft)) activeAddon=nullptr;
        else extensionMessage="This addon could not save its settings.";
    }
    if (DrawSkinControl("Back",point(185,232),scale)) activeAddon=nullptr;
}

#include "mythic_collection_ui.h"

static void DiscoverAddons(const std::filesystem::path& root) {
    addonRegistry.Discover(root);
    registeredAddons.clear();
    libraryPage=0;
    if (addonRegistry.Damage()) registeredAddons.push_back({"damage-meter","Damage Meter","Combat damage, DPS, weapon accuracy and party reports.",OpenDamageSettings,DrawDamageSettings,nullptr});
    if (addonRegistry.Money()) registeredAddons.push_back({"hide-gold-labels","Hide Gold Labels","Hide gold labels in own and party loot.",OpenLootSettings,DrawLootSettings,nullptr});
    if (addonRegistry.Cooldowns()) registeredAddons.push_back({"cooldown-timers","Cooldown Timers","Skill cooldowns and Buff / Curse durations.",OpenCooldownSettings,DrawCooldownSettings,nullptr});
    if (addonRegistry.Nameplates()) registeredAddons.push_back({"nameplates","Nameplates","Player names, HP / Mana and Posse; pet HP bars.",OpenNameplateSettings,DrawNameplateSettings,nullptr});
    if (addonRegistry.CharacterSheet()) registeredAddons.push_back({"better-character-sheet","Better Character Sheet","Shows Weapon Crit, Magic Crit, Stun Resist and Movement.",OpenCharacterSheetSettings,DrawCharacterSheetSettings,nullptr});
    if (addonRegistry.MythicSounds()) registeredAddons.push_back({"mythic-drop-sounds","Mythic Drop Sounds","Drop alerts and boss chest info.",OpenMythicSettings,DrawMythicSettings,nullptr});
    if (addonRegistry.WishingWell()) registeredAddons.push_back({"wishing-well-tracker","Wishing Well Tracker","Cooldown and login reminders with separate sounds.",OpenWellSettings,DrawWellSettings,nullptr});
    if (addonRegistry.CombatCursor()) registeredAddons.push_back({"cursor-circle","Cursor Circle","Combat cursor ring with solid or rainbow colors.",OpenCursorSettings,DrawCursorSettings,nullptr});
    if (addonRegistry.MoveEverything()) registeredAddons.push_back({"moveeverything","Moveeverything","Move player, party, target, chat, minimap and buff/curse panels.",OpenMoveSettings,DrawMoveSettings,nullptr});
    if (addonRegistry.Loadouts()) registeredAddons.push_back({"loadouts","Loadouts & Sorting","Gear and hotbar loadouts, Inventory and selected bank page sorting.",OpenLoadoutSettings,DrawLoadoutSettings,nullptr});
    if (addonRegistry.ControllerEnabled()) registeredAddons.push_back({"controller","Controller","Gamepad movement, combat, consumables and menus.",OpenControllerSettings,DrawControllerSettings,nullptr});
    if (addonRegistry.Enhanced() || addonRegistry.TradeAuction() || addonRegistry.MythicCollection() || !addonRegistry.EnhancedToggles().empty()) registeredAddons.push_back({"enhanced-settings","Enhanced Settings","Camera, combat, chat and addon options.",OpenEnhancedSettings,DrawEnhancedSettings,nullptr});
    for (const auto& extension:addonRegistry.Extensions()) registeredAddons.push_back({extension.id,extension.name,extension.description,OpenExtensionSettings,DrawExtensionSettings,&extension,addonRegistry.Settings(extension)});
}

static void DrawLibrary(UiPoint origin,UiPoint scale,float listHeight) {
    auto point = [origin,scale](float x,float y) { return At(origin,scale,x,y); };
    UiDrawList* draw = Ui::GetWindowDrawList();
    const size_t pages=std::max<size_t>(1,(registeredAddons.size()+3)/4);
    libraryPage=std::min(libraryPage,pages-1);
    if (Ui::IsWindowHovered() && Ui::IsMouseHoveringRect(point(20,58),point(330,58+listHeight))) {
        if (Ui::MouseWheel()<0 && libraryPage+1<pages) ++libraryPage;
        else if (Ui::MouseWheel()>0 && libraryPage) --libraryPage;
    }
    Heading(draw,"Addons",point(34,20),scale,280);
    const auto pageLabel=std::to_string(libraryPage+1)+" / "+std::to_string(pages);
    nativeSkin.AlignedText(draw,pageLabel.c_str(),point(235,24),{80*scale.x,20*scale.y},{scale.x*.7f,scale.y*.7f},false,BodyColor);
    libraryEntryRect=lootEntryRect=libraryPreviousRect=libraryNextRect={};
    Ui::SetCursorScreenPos(point(20,58));
    if (Ui::BeginChild("addon-list",UiPoint(310 * scale.x,listHeight * scale.y),0,0)) {
        const size_t end=std::min(registeredAddons.size(),(libraryPage+1)*4);
        for (size_t index=libraryPage*4;index<end;++index) {
            const auto& addon=registeredAddons[index];
            const UiPoint cursor = Ui::GetCursorScreenPos();
            const UiPoint row(cursor.x+5*scale.x,cursor.y);
            if (SkinControl(addon.id,addon.name,row,UiPoint(300 * scale.x,39 * scale.y),scale,addon.open == OpenDamageSettings ? &libraryEntryRect : addon.open == OpenLootSettings ? &lootEntryRect : nullptr)) {
                activeAddon = &addon;
                addon.open();
            }
            if (Ui::IsItemHovered()) QueueHelp(addon.description,UiPoint(origin.x+355 * scale.x,row.y),scale,origin.x);
            Ui::SetCursorScreenPos(At(cursor,scale,0,47));
            Ui::Dummy(UiPoint(300 * scale.x,scale.y));
        }
    }
    Ui::EndChild();
    if (pages>1) for (unsigned side=0;side<2;++side) {
        const auto at=point(side ? 276.0f : 38.0f,68+listHeight);
        const UiPoint size(36*scale.x,36*scale.y);
        const bool enabled=side ? libraryPage+1<pages : libraryPage>0;
        Ui::SetCursorScreenPos(at); Ui::BeginDisabled(!enabled);
        if (Ui::InvisibleButton(side ? "next-addons" : "previous-addons",size)) { if (side) ++libraryPage; else --libraryPage; }
        (side ? libraryNextRect : libraryPreviousRect)=Rectangle(at,size);
        nativeSkin.Arrow(draw,{at.x+6*scale.x,at.y+6*scale.y},{scale.x*1.2f,scale.y*1.2f},side!=0,Ui::IsItemActive());
        if (!enabled) draw->AddRectFilled(at,{at.x+size.x,at.y+size.y},UI_COLOR(0,0,0,135));
        if (Ui::IsItemHovered()) QueueHelp(side ? "Next addons." : "Previous addons.",point(355,68+listHeight),scale,origin.x);
        Ui::EndDisabled();
    }
    if (DrawSkinControl("Back",point(104.5f,68+listHeight),scale,&libraryBackRect)) addonsOpen = false;
    if (Ui::IsItemHovered()) QueueHelp("Returns to the game's Escape menu.",point(355,68+listHeight),scale,origin.x);
}

#include "leaderboard_ui.h"
#include "trade_auction_ui.h"

static void DrawAddons() {
    if (moveEditing || tradeOpen) return;
    const UiPoint display = Ui::GetIO().DisplaySize;
    if (menuBounds[2]<=0 || menuBounds[3]<=0 || !nativeSkin.Ready()) return;
    const UiPoint position(menuBounds[0]*display.x,menuBounds[1]*display.y);
    const UiPoint size(menuBounds[2]*display.x,menuBounds[3]*display.y);
    const UiPoint buttonScale(size.x/141,size.y/39);
    const int flags = SurfaceFlags | Ui::NoSavedSettings;
    if (!addonsOpen && !leaderboardOpen) {
        Ui::SetNextWindowPos(position);
        Ui::SetNextWindowSize(size);
        if (Ui::Begin("##EscapeAddons",nullptr,flags)) {
            if (DrawSkinControl("Addons",position,buttonScale,&addonsButtonRect)) OpenAddons();
            RegisterHitArea();
        }
        Ui::End();
        leaderboardButtonRect={};
        if (addonRegistry.Leaderboard()) {
            const UiPoint next(position.x,position.y+size.y);
            Ui::SetNextWindowPos(next); Ui::SetNextWindowSize(size);
            if (Ui::Begin("##EscapeLeaderboard",nullptr,flags)) {
                if (DrawSkinControl("Leaderboard",next,buttonScale,&leaderboardButtonRect)) OpenLeaderboard();
                RegisterHitArea();
            }
            Ui::End();
        }
    }
    if (addonsOpen) {
        const float listHeight = std::clamp(static_cast<float>(registeredAddons.size())*48,48.0f,192.0f);
        const float height = activeAddon ? (activeAddon->advanced || activeAddon->open == OpenControllerSettings ? 506.0f : activeAddon->open == OpenWellSettings ? 518.0f : activeAddon->open == OpenEnhancedSettings ? 533.0f+EnhancedExtraHeight() : activeAddon->open == OpenDamageSettings ? 390.0f : activeAddon->open == OpenNameplateSettings && !nameplatePage ? 340.0f : activeAddon->open == OpenMythicSettings ? 403.0f : activeAddon->open == OpenLoadoutSettings ? 342.0f : activeAddon->open == OpenCursorSettings ? 347.0f : 289.0f) : 125+listHeight;
        const bool controllerPanel=activeAddon && activeAddon->open==OpenControllerSettings;
        const auto preferred=controllerPanel ? UiPoint(std::max(buttonScale.x,1.5f),std::max(buttonScale.y,1.5f)) : buttonScale;
        const auto scale=FitScale(preferred,UiPoint(350,height));
        const UiPoint panelSize(350*scale.x,height*scale.y);
        const UiPoint origin(std::floor((display.x-panelSize.x)*0.5f),std::floor((display.y-panelSize.y)*0.5f));
        Ui::SetNextWindowPos(origin);
        Ui::SetNextWindowSize(panelSize);
        if (Ui::Begin("##NativeAddonsOptions",nullptr,flags)) {
            nativeSkin.Frame(Ui::GetWindowDrawList(),origin,panelSize,scale);
            if (activeAddon) activeAddon->settings(origin,scale);
            else DrawLibrary(origin,scale,listHeight);
            RegisterHitArea();
        }
        Ui::End();
    }
}
