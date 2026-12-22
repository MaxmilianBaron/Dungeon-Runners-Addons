static void OpenNameplateSettings() {
    draftNameplateOptions = nameplateOptions;
    nameplateMessage.clear();
    nameplatePage = 0;
}

static void DrawNameplateSettings(UiPoint origin,UiPoint scale) {
    auto point = [origin,scale](float x,float y) { return At(origin,scale,x,y); };
    auto* draw = Ui::GetWindowDrawList();
    const bool overview = nameplatePage == 0;
    const char* titles[] = {"Nameplates","Player","Players","Pets"};
    Heading(draw,titles[nameplatePage],point(34,20),scale,280);
    nameplateOptionRects = {}; nameplateCategoryRects = {};
    if (overview) {
        if (OptionRow("Nameplates:",draftNameplateOptions.enabled ? "On" : "Off",point(10,58),scale,"Enables these nameplate settings. Off restores the game's nameplate settings. Apply changes with Okay.",point(355,58),origin.x,&nameplateOptionRects[0])) draftNameplateOptions.enabled = !draftNameplateOptions.enabled;
        const char* descriptions[] = {"HP + Mana, Name and Posse above your own character.","HP + Mana, Name and Posse above other players.","Health bars above player-owned Bling Gnomes and Flaming Buddies."};
        for (unsigned i = 0; i < 3; ++i) {
            const float y = 104 + i * 48.0f;
            if (SkinControl(titles[i+1],titles[i+1],point(25,y),UiPoint(300*scale.x,39*scale.y),scale,&nameplateCategoryRects[i])) {
                nameplatePageOptions = draftNameplateOptions;
                nameplatePage = i + 1;
                nameplateMessage.clear();
            }
            if (Ui::IsItemHovered()) QueueHelp(descriptions[i],point(355,y),scale,origin.x);
        }
    } else {
        struct Option { const char* label; bool* value; const char* help; };
        const bool self = nameplatePage == 1;
        Option options[] = {
            {"HP + Mana:",self ? &draftNameplateOptions.selfBars : &draftNameplateOptions.playerBars,self ? "Shows health and mana above your own character. Does not change the portrait or target frame." : "Shows health and mana above other players. Does not change your own character, portraits or target frame."},
            {"Name:",self ? &draftNameplateOptions.selfName : &draftNameplateOptions.playerName,self ? "Shows your own character's name." : "Shows other players' character names."},
            {"Posse:",self ? &draftNameplateOptions.selfPosse : &draftNameplateOptions.playerPosse,self ? "Shows your Posse name above your character when you belong to a Posse." : "Shows other players' Posse names when they belong to a Posse."}
        };
        unsigned count = 3;
        if (nameplatePage == 3) {
            options[0] = {"Bling Gnome:",&draftNameplateOptions.blingBars,"On keeps native health bars for player-owned Bling Gnomes. Off hides these bars for all players' Bling Gnomes."};
            options[1] = {"Flaming Buddy:",&draftNameplateOptions.flamingBars,"On keeps native health bars for player-owned Flaming Buddies. Off hides these bars for all players' Flaming Buddies."};
            count = 2;
        }
        for (unsigned i = 0; i < count; ++i) {
            const float y = 58 + i * 38.0f;
            auto& option = options[i];
            if (OptionRow(option.label,*option.value ? "On" : "Off",point(10,y),scale,option.help,point(355,y),origin.x,&nameplateOptionRects[i])) *option.value = !*option.value;
        }
    }
    const float footer = overview ? 281.0f : 232.0f;
    if (!nameplateMessage.empty()) BodyText(draw,nameplateMessage.c_str(),point(34,footer-31),scale,GoldColor,282 * scale.x);
    if (DrawSkinControl("Okay",point(24,footer),scale,&okayRect)) {
        if (SaveNameplateSettings()) {
            nameplateOptions = draftNameplateOptions;
            if (overview) activeAddon = nullptr;
            else nameplatePage = 0;
            nameplateMessage.clear();
        }
        else nameplateMessage = "Settings could not be saved.";
    }
    if (Ui::IsItemHovered()) QueueHelp(overview ? "Applies and saves Nameplates settings, then returns to Addons." : "Applies and saves these settings, then returns to Nameplates.",point(355,footer),scale,origin.x);
    if (DrawSkinControl("Back",point(185,footer),scale,&cancelRect)) BackFromAddons();
    if (Ui::IsItemHovered()) QueueHelp(overview ? "Returns to Addons without applying changes." : "Returns to Nameplates without applying changes in this menu. Escape has the same effect.",point(355,footer),scale,origin.x);
}

static bool CooldownsVisible(uint64_t now) {
    if (!addonRegistry.Cooldowns() || !cooldownsEnabled) return false;
    for (unsigned i = 0; i < cooldownFrame.count; ++i)
        if (cooldownFrame.icons[i].ticks || (cooldownReady && cooldownHighlights.Strength(i,now) > 0)) return true;
    return effectTimers && effectFrame.count;
}

static void DrawTimerText(UiDrawList* draw,const TimerIcon& icon,const UiPoint& display,bool effect) {
    if (!icon.ticks) return;
    const UiPoint origin(icon.x * display.x,icon.y * display.y), size(icon.width * display.x,icon.height * display.y);
    const auto text = FormatCooldown(icon.ticks,effect ? false : cooldownTenths);
    const auto style = TimerStyle(icon.ticks);
    float fontSize = std::min(size.x,size.y) * style.scale;
    auto extent = meterFont->CalcTextSizeA(fontSize,FLT_MAX,0,text.c_str());
    if (extent.x > size.x * 0.9f) {
        fontSize *= size.x * 0.9f / extent.x;
        extent = meterFont->CalcTextSizeA(fontSize,FLT_MAX,0,text.c_str());
    }
    const UiPoint at(std::floor(origin.x + (size.x - extent.x) * 0.5f),std::floor(origin.y + (size.y - extent.y) * 0.5f));
    const unsigned alpha = static_cast<unsigned>(255 * icon.opacity);
    draw->PushClipRect(origin,UiPoint(origin.x + size.x,origin.y + size.y));
    draw->AddText(meterFont.get(),fontSize,at,UI_COLOR(style.red,style.green,style.blue,alpha),text.c_str());
    draw->PopClipRect();
}

static void DrawCooldowns(uint64_t now,AddonUiLayer layer) {
    if (!CooldownsVisible(now) || !nativeSkin.Ready() || !meterFont) return;
    const auto display = Ui::GetIO().DisplaySize;
    Ui::SetNextWindowPos(UiPoint());
    Ui::SetNextWindowSize(display);
    if (Ui::Begin(layer == AddonUiLayer::Hotbar ? "##CooldownTimers" : "##EffectTimers",nullptr,Ui::NoInputs | Ui::NoSavedSettings)) {
        auto* draw = Ui::GetWindowDrawList();
        if (layer == AddonUiLayer::Hotbar) for (unsigned i = 0; i < cooldownFrame.count; ++i) {
            const auto& icon = cooldownFrame.icons[i];
            const UiPoint origin(icon.x * display.x,icon.y * display.y), size(icon.width * display.x,icon.height * display.y);
            if (!icon.ticks) {
                if (cooldownReady) nativeSkin.IconReady(draw,origin,size,cooldownHighlights.Strength(i,now) * icon.opacity);
                continue;
            }
            DrawTimerText(draw,icon,display,false);
        }
        if (layer == AddonUiLayer::Effects && effectTimers) for (unsigned i = 0; i < effectFrame.count; ++i) {
            const auto& icon = effectFrame.icons[i];
            nativeSkin.IconEffect(draw,UiPoint(icon.x * display.x,icon.y * display.y),UiPoint(icon.width * display.x,icon.height * display.y),icon.opacity,icon.alignment);
            DrawTimerText(draw,icon,display,true);
        }
    }
    Ui::End();
}

static void DrawLootSettings(UiPoint origin,UiPoint scale) {
    auto point = [origin,scale](float x,float y) { return At(origin,scale,x,y); };
    UiDrawList* draw = Ui::GetWindowDrawList();
    Heading(draw,"Hide Gold Labels",point(34,20),scale,280);
    if (OptionRow("Hide Gold:",draftGoldHidden ? "On" : "Off",point(10,58),scale,"Hides gold nameplates in both own-loot and party-loot views. Uses your existing loot key bindings, including hold and toggle modes. Gold remains on the ground and can still be picked up.",point(355,58),origin.x,&goldOptionRect)) draftGoldHidden = !draftGoldHidden;
    BodyText(draw,"Applies to gold labels only. Item labels keep the game's quality filter and ownership rules.",point(34,106),scale,BodyColor,282 * scale.x);
    if (!lootMessage.empty()) BodyText(draw,lootMessage.c_str(),point(34,172),scale,GoldColor,282 * scale.x);
    if (DrawSkinControl("Okay",point(24,232),scale,&okayRect)) {
        if (SaveLootSettings()) { goldHidden = draftGoldHidden; activeAddon = nullptr; }
        else lootMessage = "Settings could not be saved.";
    }
    if (Ui::IsItemHovered()) QueueHelp("Saves Hide Gold for the next game launch and applies it to the next loot-label refresh.",point(355,232),scale,origin.x);
    if (DrawSkinControl("Back",point(185,232),scale,&cancelRect)) activeAddon = nullptr;
    if (Ui::IsItemHovered()) QueueHelp("Returns to Addons without applying changes.",point(355,232),scale,origin.x);
}
