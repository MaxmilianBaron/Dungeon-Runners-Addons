static void BackFromAddons() {
    hotkeyInput.recording=false;
    if (moveEditing) { moveEditing = false; moveSelected = -1; draftMoveOptions = moveOptions; }
    if (activeAddon && std::strcmp(activeAddon->id,"nameplates") == 0 && nameplatePage) {
        draftNameplateOptions = nameplatePageOptions;
        nameplatePage = 0;
        nameplateMessage.clear();
        return;
    }
    if (activeAddon) activeAddon = nullptr;
    else addonsOpen = false;
}

static void OpenAddons() {
    selectedCharacter = 0; selectedPet = 0;
    reportOpen = false;
    historyOpen = false;
    activeAddon = nullptr;
    addonsOpen = true;
}

static void OpenDamageSettings() {
    draftVisible = visible;
    draftEnabled = measurementEnabled;
    draftMode = mode;
    draftMeterScalePercent = meterScalePercent;
    draftVisibilityHotkey=visibilityHotkey;
    hotkeyInput.recording=false;
    hotkeyMessage.clear();
    draftReset = false;
}

static void ApplyAddons() {
    if (hotkeyInput.recording) { hotkeyMessage="Finish or cancel the shortcut first."; return; }
    if (!CheckHotkey(draftVisibilityHotkey)) return;
    if (!SaveHotkey()) { hotkeyMessage="Shortcut could not be saved."; return; }
    visibilityHotkey=draftVisibilityHotkey;
    visible = draftVisible;
    measurementEnabled = draftEnabled;
    mode = draftMode;
    meterScalePercent = draftMeterScalePercent;
    if (draftReset) InterlockedOr(&actions,1);
    activeAddon = nullptr;
    SavePreferences();
}

static int OptionRow(const char* label,const char* value,UiPoint position,UiPoint scale,const char* description,UiPoint tooltip, float left,RECT* bounds = nullptr,bool atlas=false) {
    UiDrawList* draw = Ui::GetWindowDrawList();
    const UiPoint size(330 * scale.x,30 * scale.y);
    draw->AddRectFilled(At(position,scale,14,0),At(position,scale,316,30),UI_COLOR(0,0,0,100));
    nativeSkin.AlignedText(draw,label,At(position,scale,25,0),UiPoint(143 * scale.x,30 * scale.y),scale);
    const UiPoint extent = (atlas ? meterFont.get() : valueFont)->CalcTextSizeA(14 * scale.y,FLT_MAX,0,value);
    const UiPoint textPosition(position.x+238 * scale.x-extent.x * 0.5f,position.y+(30*scale.y-extent.y)*.5f);
    if (atlas) MeterText(draw,value,textPosition,scale,UI_WHITE);
    else BodyText(draw,value,textPosition,scale,UI_WHITE);
    int clicked = 0;
    Ui::PushID(label);
    for (unsigned arrow=0;arrow<2;++arrow) {
        const UiPoint point = At(position,scale,arrow?278.0f:178.0f,5);
        Ui::SetCursorScreenPos(point);
        if (Ui::InvisibleButton(arrow?"next":"previous",UiPoint(20 * scale.x,20 * scale.y))) clicked = arrow ? 1 : -1;
        if (bounds && !arrow) *bounds = ItemRectangle();
        nativeSkin.Arrow(draw,point,scale,arrow!=0,Ui::IsItemActive());
    }
    Ui::PopID();
    if (HoverArea(position,size)) QueueHelp(description,tooltip,scale,left);
    return clicked;
}

static void DrawDamageSettings(UiPoint origin,UiPoint scale) {
    auto point = [origin,scale](float x,float y) { return At(origin,scale,x,y); };
    Heading(Ui::GetWindowDrawList(),"Damage Meter",point(34,20),scale,280);
    if (OptionRow("Measurement:",draftEnabled?"On":"Off",point(10,58),scale,"Records damage, combat time and weapon accuracy. Off pauses collection and keeps existing totals. Apply with Okay.",point(355,58),origin.x)) draftEnabled = !draftEnabled;
    if (OptionRow("Damage Meter:",draftVisible?"On":"Off",point(10,96),scale,"Shows or hides the damage panel. Hiding it does not pause enabled measurement. The Show / hide shortcut toggles visibility too.",point(355,96),origin.x,&meterCheckboxRect)) draftVisible = !draftVisible;
    if (OptionRow("View:",draftMode?"Overall":"Current",point(10,134),scale,"Done and Taken share one party fight. The first outgoing or incoming hit starts it; 10 seconds without either ends it. Timeout waiting is excluded from DPS. Minimum time: 1 second.",point(355,134),origin.x)) draftMode ^= 1;
    char zoom[16]; std::snprintf(zoom,sizeof(zoom),"%u%%",draftMeterScalePercent);
    const int step = OptionRow("UI scale:",zoom,point(10,172),scale,"Resizes the meter, details, history and reports. 100% follows the game's UI size. Apply with Okay. You can also drag the meter edges to change its width and bar height.",point(355,172),origin.x,&meterScaleRect);
    if (step) draftMeterScalePercent = static_cast<unsigned>(std::clamp(static_cast<int>(draftMeterScalePercent)+step*10,50,200));
    auto* draw=Ui::GetWindowDrawList();
    draw->AddRectFilled(point(24,210),point(326,240),UI_COLOR(0,0,0,100));
    nativeSkin.AlignedText(draw,"Show / hide:",point(35,210),UiPoint(135*scale.x,30*scale.y),scale);
    const auto keyName=hotkeyInput.recording ? std::string("Press a key...") : draftVisibilityHotkey.Name();
    Ui::SetCursorScreenPos(point(180,212));
    const bool keyClicked=Ui::InvisibleButton("meter-hotkey",UiPoint(136*scale.x,26*scale.y));
    meterHotkeyRect=ItemRectangle();
    nativeSkin.CompactButton(draw,point(180,212),UiPoint(136*scale.x,26*scale.y),scale,Ui::IsItemHovered(),Ui::IsItemActive(),keyName.c_str());
    if (keyClicked) { hotkeyInput.recording=!hotkeyInput.recording; hotkeyMessage.clear(); }
    if (HoverArea(point(10,210),UiPoint(330*scale.x,30*scale.y))) QueueHelp("Click, then press any key or combination unused by the game. Modifiers are optional. Game bindings and text input take priority. Escape cancels; Backspace clears. Default: F8. Save with Okay.",point(355,210),scale,origin.x);
    if (!hotkeyMessage.empty()) {
        const auto extent=valueFont->CalcTextSizeA(14*scale.y,FLT_MAX,296*scale.x,hotkeyMessage.c_str());
        BodyText(draw,hotkeyMessage.c_str(),point(175-extent.x/(2*scale.x),248),scale,GoldColor,296*scale.x);
    }
    if (DrawSkinControl(draftReset?"Reset pending":"Reset damage",point(104.5f,282),scale)) draftReset = !draftReset;
    if (Ui::IsItemHovered()) QueueHelp("Clears Current and Overall totals when you press Okay. Click again to cancel the pending reset. Back or Escape discards it.",point(355,282),scale,origin.x);
    if (DrawSkinControl("Okay",point(24,333),scale,&okayRect)) ApplyAddons();
    if (Ui::IsItemHovered()) QueueHelp("Applies and saves these settings, then returns to the Addons library.",point(355,333),scale,origin.x);
    if (DrawSkinControl("Back",point(185,333),scale,&cancelRect)) BackFromAddons();
    if (Ui::IsItemHovered()) QueueHelp("Returns to the Addons library and discards unapplied changes. Escape has the same effect.",point(355,333),scale,origin.x);
}

static void OpenLootSettings() { draftGoldHidden = goldHidden; lootMessage.clear(); }

static void OpenCooldownSettings() {
    draftCooldownsEnabled = cooldownsEnabled;
    draftCooldownTenths = cooldownTenths;
    draftCooldownReady = cooldownReady;
    draftEffectTimers = effectTimers;
    cooldownMessage.clear();
}

static void DrawCooldownSettings(UiPoint origin,UiPoint scale) {
    auto point = [origin,scale](float x,float y) { return At(origin,scale,x,y); };
    auto* draw = Ui::GetWindowDrawList();
    Heading(draw,"Cooldown Timers",point(34,20),scale,280);
    if (OptionRow("Timers:",draftCooldownsEnabled ? "On" : "Off",point(10,58),scale,"Enables skill cooldowns, ready flashes and Buff / Curse timers. Uses the game's current timers, including refreshed effects and cooldown resets.",point(355,58),origin.x)) draftCooldownsEnabled = !draftCooldownsEnabled;
    if (OptionRow("Decimals:",draftCooldownTenths ? "On" : "Off",point(10,96),scale,"Shows tenths on skill cooldowns below 10 seconds. Buff and Curse timers use whole seconds. From 100 seconds, all timers show whole minutes rounded up. Ready skills have no timer.",point(355,96),origin.x)) draftCooldownTenths = !draftCooldownTenths;
    if (OptionRow("Ready flash:",draftCooldownReady ? "On" : "Off",point(10,134),scale,"Flashes a rainbow border three times when a skill cooldown ends. Does not indicate whether you have enough mana or a valid target.",point(355,134),origin.x)) draftCooldownReady = !draftCooldownReady;
    if (OptionRow("Buff / Curse:",draftEffectTimers ? "On" : "Off",point(10,172),scale,"Buff: green border. Curse: red border. Timer numbers turn gold below 10 seconds and red below 3 seconds. Permanent effects keep their border without a timer.",point(355,172),origin.x)) draftEffectTimers = !draftEffectTimers;
    if (!cooldownMessage.empty()) BodyText(draw,cooldownMessage.c_str(),point(34,208),scale,GoldColor,282 * scale.x);
    if (DrawSkinControl("Okay",point(24,232),scale,&okayRect)) {
        if (SaveCooldownSettings()) {
            cooldownsEnabled = draftCooldownsEnabled;
            cooldownTenths = draftCooldownTenths;
            cooldownReady = draftCooldownReady;
            effectTimers = draftEffectTimers;
            cooldownFrame = {};
            effectFrame = {};
            cooldownHighlights.Reset();
            activeAddon = nullptr;
        } else cooldownMessage = "Settings could not be saved.";
    }
    if (Ui::IsItemHovered()) QueueHelp("Applies and saves Cooldown Timers settings.",point(355,232),scale,origin.x);
    if (DrawSkinControl("Back",point(185,232),scale,&cancelRect)) activeAddon = nullptr;
    if (Ui::IsItemHovered()) QueueHelp("Returns to Addons without applying changes.",point(355,232),scale,origin.x);
}

static void OpenCharacterSheetSettings() { draftCharacterSheetEnabled = characterSheetEnabled; characterSheetMessage.clear(); }

static void OpenMythicSettings() { draftMythicOptions = mythicOptions; mythicMessage.clear(); }

static void OpenWellSettings() { draftWellOptions = wellOptions; wellMessage.clear(); wellPage = 0; wellAction = {}; }

static void DrawWellSettings(UiPoint origin,UiPoint scale) {
    auto point = [origin,scale](float x,float y) { return At(origin,scale,x,y); };
    auto* draw = Ui::GetWindowDrawList();
    Heading(draw,"Wishing Well Tracker",point(34,20),scale,282);
    if (OptionRow("Tracker:",draftWellOptions.enabled ? "On" : "Off",point(10,58),scale,
        "Enables Wishing Well reminders. Confirmed uses are remembered for this character.",point(355,58),origin.x)) draftWellOptions.enabled = !draftWellOptions.enabled;
    if (OptionRow("Tracker timer:",draftWellOptions.timerVisible ? "On" : "Off",point(10,96),scale,
        "Shows a compact countdown or Ready! in the game. Drag the timer to move it. A dash means no cooldown is tracked.",point(355,96),origin.x)) draftWellOptions.timerVisible = !draftWellOptions.timerVisible;
    constexpr const char* pages[] = {"Cooldown","Login","Reminders"};
    const int pageStep = OptionRow("Settings for:",pages[wellPage],point(10,134),scale,
        "Choose Cooldown or Login sounds, or configure up to six reminders before the cooldown ends.",point(355,134),origin.x);
    if (pageStep) wellPage = unsigned((int(wellPage)+pageStep+3)%3);
    if (wellPage == 2) {
        if (OptionRow("Reminders:",draftWellOptions.remindersEnabled ? "On" : "Off",point(10,172),scale,
            "Enables reminders before the cooldown ends. Ready and login alerts keep their own settings.",point(355,172),origin.x)) draftWellOptions.remindersEnabled = !draftWellOptions.remindersEnabled;
        for (unsigned i = 0; i < draftWellOptions.reminderMinutes.size(); ++i) {
            auto& minutes = draftWellOptions.reminderMinutes[i];
            const auto label = "Reminder " + std::to_string(i+1) + ":";
            const auto value = minutes ? std::to_string(minutes)+" min" : "Off";
            const float y = 210.f+i*31;
            const int step = OptionRow(label.c_str(),value.c_str(),point(10,y),scale,
                "Minutes before ready: Off or 1-29. Each time can be used once. Uses the Cooldown sound and announcements settings.",point(355,y),origin.x);
            if (step) {
                auto candidate = draftWellOptions;
                auto& next = candidate.reminderMinutes[i];
                do { next = unsigned((int(next)+step+30)%30); } while (!candidate.ValidReminders());
                minutes = next;
            }
        }
        BodyText(draw,wellMessage.empty() ? "Times are before ready. Uses Cooldown alerts." : wellMessage.c_str(),point(24,401),UiPoint(scale.x*.85f,scale.y*.85f),GoldColor,302*scale.x);
    } else {
        auto& alert = draftWellOptions.alerts[wellPage];
        if (OptionRow("Sound:",alert.sound ? "On" : "Off",point(10,172),scale,
            wellPage ? "Login sound only when there is no known active cooldown." : "Sound when ready and at the times enabled on the Reminders page.",point(355,172),origin.x)) alert.sound = !alert.sound;
        if (OptionRow("Announcements:",alert.announcements ? "On" : "Off",point(10,210),scale,
            "Shows a white reminder with a red exclamation mark in your chat.",point(355,210),origin.x)) alert.announcements = !alert.announcements;
        Heading(draw,"Sound:",point(35,251),scale,200,0.85f);
        draw->AddRectFilled(point(24,271),point(326,303),UI_COLOR(0,0,0,100));
        for (unsigned side = 0; side < 2; ++side) {
            const auto at = point(side ? 305.f : 25.f,277);
            Ui::SetCursorScreenPos(at);
            if (Ui::InvisibleButton(side ? "well-next" : "well-previous",UiPoint(20*scale.x,20*scale.y)))
                alert.choice = (alert.choice+(side ? 1 : unsigned(std::size(WellSounds)-1)))%std::size(WellSounds);
            nativeSkin.Arrow(draw,at,scale,side != 0,Ui::IsItemActive());
        }
        const auto name = WellSounds[alert.choice].name;
        const auto extent = valueFont->CalcTextSizeA(14*scale.y,FLT_MAX,0,name);
        BodyText(draw,name,UiPoint(origin.x+175*scale.x-extent.x/2,origin.y+287*scale.y-extent.y/2),scale,BodyColor);
        const bool custom = alert.choice == WellCustomSound;
        char volume[16]; std::snprintf(volume,sizeof(volume),"%u",alert.volume/10);
        const int step = OptionRow("Volume:",volume,point(10,316),scale,
            custom ? "Volume for this reminder." : "Volume for this reminder. Also follows the game's sound volume.",point(355,316),origin.x);
        if (step) alert.volume = unsigned(std::clamp(int(alert.volume)+step*10,0,100));
        if (custom && DrawSkinControl("Browse",point(24,354),scale)) wellAction.browse = int(wellPage);
        if (DrawSkinControl("Play",point(custom ? 185.f : 105.f,354),scale)) {
            wellAction.preview = int(wellPage); wellAction.choice = alert.choice; wellAction.volume = alert.volume;
        }
        const char* status = !wellMessage.empty() ? wellMessage.c_str() : wellState.saveFailed ? "Cooldown could not be saved." : custom ? CustomSoundMessage(wellState.custom[wellPage]) :
            wellState.failed[wellPage] ? "Sound unavailable. Restart the game." : wellPage ? "Login reminder only when no cooldown is known." : "Ready alert and your enabled reminders.";
        BodyText(draw,status,point(24,395),UiPoint(scale.x*.85f,scale.y*.85f),GoldColor,302*scale.x);
    }
    BodyText(draw,WellTimerText(wellState).c_str(),point(34,428),scale,BodyColor,282*scale.x);
    if (DrawSkinControl("Okay",point(24,461),scale,&okayRect)) {
        if (SaveWellSettings()) { wellOptions = draftWellOptions; activeAddon = nullptr; }
        else wellMessage = "Settings could not be saved.";
    }
    if (DrawSkinControl("Back",point(185,461),scale,&cancelRect)) { activeAddon = nullptr; wellAction = {}; }
}

static void DrawMythicSettings(UiPoint origin,UiPoint scale) {
    auto point = [origin,scale](float x,float y) { return At(origin,scale,x,y); };
    auto* draw = Ui::GetWindowDrawList();
    Heading(draw,"Mythic Drop Sounds",point(34,20),scale,280);
    if (OptionRow("Drop sound:",draftMythicOptions.enabled ? "On" : "Off",point(10,58),scale,
        "Plays a sound for your and your party's Mythic drops in this zone.",point(355,58),origin.x)) draftMythicOptions.enabled = !draftMythicOptions.enabled;
    if (OptionRow("Announcements:",draftMythicOptions.announcements ? "On" : "Off",point(10,96),scale,
        "Shows Mythic drop messages in your chat.",point(355,96),origin.x)) draftMythicOptions.announcements = !draftMythicOptions.announcements;
    if (OptionRow("Boss chest info:",draftMythicOptions.bossChestInfo ? "On" : "Off",point(10,134),scale,
        "Reports boss chests detected by the game in boss instances. May update if a chest appears later.",point(355,134),origin.x)) draftMythicOptions.bossChestInfo = !draftMythicOptions.bossChestInfo;
    Heading(draw,"Sound:",point(35,175),scale,200,0.85f);
    draw->AddRectFilled(point(24,195),point(326,227),UI_COLOR(0,0,0,100));
    for (unsigned side=0;side<2;++side) {
        const UiPoint at = point(side ? 305.0f : 25.0f,201);
        Ui::SetCursorScreenPos(at);
        if (Ui::InvisibleButton(side ? "sound-next" : "sound-previous",UiPoint(20*scale.x,20*scale.y))) {
            draftMythicOptions.sound = (draftMythicOptions.sound + (side ? 1 : unsigned(std::size(MythicSounds)-1))) % std::size(MythicSounds);
        }
        nativeSkin.Arrow(draw,at,scale,side!=0,Ui::IsItemActive());
    }
    const char* name = MythicSounds[draftMythicOptions.sound].name;
    const auto extent = valueFont->CalcTextSizeA(14*scale.y,FLT_MAX,0,name);
    BodyText(draw,name,UiPoint(origin.x+175*scale.x-extent.x/2,origin.y+211*scale.y-extent.y/2),scale,BodyColor);
    char volume[16];
    std::snprintf(volume,sizeof(volume),"%u",draftMythicOptions.volume/10);
    const bool custom = draftMythicOptions.sound == MythicCustomSound;
    const int volumeStep = OptionRow("Volume:",volume,point(10,240),scale,custom ? "Mythic sound volume." : "Mythic sound volume. Uses the game's sound volume.",point(355,240),origin.x);
    if (volumeStep) draftMythicOptions.volume = static_cast<unsigned>(std::clamp(static_cast<int>(draftMythicOptions.volume)+volumeStep*10,0,100));
    if (custom && DrawSkinControl("Browse",point(24,278),scale)) mythicBrowse = true;
    if (DrawSkinControl("Play",point(custom ? 185.f : 105.f,278),scale)) {
        mythicPreview = static_cast<int>(draftMythicOptions.sound);
        mythicPreviewVolume = draftMythicOptions.volume;
    }
    if (Ui::IsItemHovered()) QueueHelp("Previews the selected sound and volume.",point(355,278),scale,origin.x);
    if (!mythicMessage.empty()) BodyText(draw,mythicMessage.c_str(),point(34,321),scale,GoldColor,282*scale.x);
    else if (custom) BodyText(draw,CustomSoundMessage(mythicCustomStatus),point(24,321),UiPoint(scale.x*.85f,scale.y*.85f),GoldColor,302*scale.x);
    else if (mythicFailed) BodyText(draw,"Sound unavailable. Restart the game.",point(34,321),scale,GoldColor,282*scale.x);
    if (DrawSkinControl("Okay",point(24,346),scale,&okayRect)) {
        if (SaveMythicSettings()) { mythicOptions=draftMythicOptions; activeAddon=nullptr; }
        else mythicMessage="Settings could not be saved.";
    }
    if (DrawSkinControl("Back",point(185,346),scale,&cancelRect)) activeAddon=nullptr;
}

static void DrawCharacterSheetSettings(UiPoint origin,UiPoint scale) {
    auto point = [origin,scale](float x,float y) { return At(origin,scale,x,y); };
    auto* draw = Ui::GetWindowDrawList();
    Heading(draw,"Better Character Sheet",point(34,20),scale,280);
    if (OptionRow("Character Sheet:",draftCharacterSheetEnabled ? "On" : "Off",point(10,58),scale,"Shows Weapon Crit, Magic Crit, Stun Resist and Movement.",point(355,58),origin.x)) draftCharacterSheetEnabled = !draftCharacterSheetEnabled;
    BodyText(draw,"Shows Weapon Crit, Magic Crit, Stun Resist and Movement.",point(34,106),scale,BodyColor,282 * scale.x);
    if (!characterSheetMessage.empty()) BodyText(draw,characterSheetMessage.c_str(),point(34,195),scale,GoldColor,282 * scale.x);
    if (DrawSkinControl("Okay",point(24,232),scale,&okayRect)) {
        if (SaveCharacterSheetSettings()) { characterSheetEnabled = draftCharacterSheetEnabled; characterSheetFrame = {}; activeAddon = nullptr; }
        else characterSheetMessage = "Settings could not be saved.";
    }
    if (DrawSkinControl("Back",point(185,232),scale,&cancelRect)) activeAddon = nullptr;
}

static void OpenCursorSettings() { draftCursorOptions = cursorOptions; cursorMessage.clear(); }

static void OpenBankSettings() { draftBankEnabled = bankEnabled; bankMessage.clear(); }

static void OpenMoveSettings() { draftMoveOptions = moveOptions; moveMessage.clear(); moveEditing = true; moveSelected = -1; }

static void DrawMoveSettings(UiPoint,UiPoint) {}
