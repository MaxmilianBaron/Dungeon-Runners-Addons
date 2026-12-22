static void RefreshUi(const NativeReader& reader) {
    const uint64_t now = WindowsCompat::Milliseconds();
    Controller::Settings controllerSettings;
    HWND controllerWindow=nullptr;
    bool controllerBlocked=false;
    const auto controllerGraphics=reader.Pointer(image+0x533a44);
    const auto controllerDevice=reinterpret_cast<IDirect3DDevice9*>(reader.Pointer(controllerGraphics+0x1c));
    if (MeterOverlayController(&controllerSettings,nullptr,&controllerWindow,&controllerBlocked,controllerDevice)) {
        controller.Service(reader,image,controllerSettings,controllerWindow,controllerBlocked,now);
        MeterOverlayController(nullptr,&controller.Status(),nullptr,nullptr,nullptr);
    } else controller.Release();
    const uintptr_t ui = reader.Pointer(image + 0x5314b0);
    uint32_t localCharacter = 0;
    const bool shown = reader.InWorld(&localCharacter);
    if (shown) ObserveMythicCollection(reader,now);
    const bool questEnabled=shown && questLogTitleAvailable && MeterOverlayMythicCollectionEnabled();
    const auto questFrame=questLogTitleAvailable ? questLog.Read(reader,image,ui,questEnabled) : QuestLogFrame{};
    const bool collection=MeterOverlayQuestLog(questEnabled ? questFrame : QuestLogFrame{});
    if (!questLog.SyncTitle(reader,image,collection,SetQuestLogTitle)) MeterOverlayQuestLog({});
    enhancedZoom.Service(reader,image,MeterOverlayEnhancedZoomEnabled());
    MoveLayoutSettings layoutSettings;
    const bool moveInstalled = MeterOverlayMoveSettings(&layoutSettings,nullptr);
    moveLayout.Prepare(reader,image,layoutSettings,moveInstalled,shown);
    MoveUiFrameTarget = ui;
    static_assert(MoveControlTargetCount == NativeMoveLayout::DrawTargetCount);
    for (unsigned i = 0; i < MoveControlTargetCount; ++i) MoveControlTargets[i] = moveLayout.DrawTarget(i);
    const unsigned actions = MeterOverlayStatus();
    const bool enabled = MeterOverlayEnabled();
    const bool cursorEnabled = MeterOverlayCursorEnabled();
    BankSortCommand bankAction;
    bool bankFocused = false;
    const bool bankEnabled = MeterOverlayBankSettings(nullptr,&bankAction,&bankFocused);
    if ((loadouts.Frame().busy || inventorySort.Frame().busy) && bankAction.action!=3) bankAction.action=0;
    bankSort.Service(reader,image,bankEnabled,bankAction.action,bankFocused,now,bankAction.pages);
    MeterOverlayBankSettings(&bankSort.Frame(),nullptr,nullptr);
    unsigned inventoryAction=0;
    bool inventoryFocused=false;
    const bool inventoryEnabled=MeterOverlayInventorySort(nullptr,&inventoryAction,&inventoryFocused);
    if ((loadouts.Frame().busy || bankSort.Frame().busy) && inventoryAction!=3) inventoryAction=0;
    inventorySort.Service(reader,image,inventoryEnabled,inventoryAction,inventoryFocused,now);
    MeterOverlayInventorySort(&inventorySort.Frame(),nullptr,nullptr);
    LoadoutCommand loadoutAction;
    bool loadoutFocused=false;
    const bool loadoutEnabled=MeterOverlayLoadouts(nullptr,&loadoutAction,&loadoutFocused);
    loadouts.Service(reader,image,loadoutEnabled,loadoutAction,loadoutFocused,bankSort.Frame().busy || inventorySort.Frame().busy,now);
    if (loadouts.TakeBankSortRequest() && bankEnabled && bankFocused && loadoutFocused && !inventorySort.Frame().busy && !bankAction.pages.empty()) {
        bankSort.Service(reader,image,true,2,true,now,bankAction.pages);
        MeterOverlayBankSettings(&bankSort.Frame(),nullptr,nullptr);
    }
    MeterOverlayLoadouts(&loadouts.Frame(),nullptr,nullptr);
    TradeAuction::Capture tradeRequest;
    if (shown && MeterOverlayTradeRequest(&tradeRequest)) {
        if (tradeRequest.kind!=TradeAuction::Capture::Kind::None) {
            std::string character;
            uint32_t characterId=0;
            std::vector<TradeAuction::Choice> choices;
            TradeAuction::Item item;
            const bool captured=tradeNativeAvailable && !bankSort.Frame().busy && !inventorySort.Frame().busy &&
                !loadouts.Frame().busy && TradeAuction::CapturePage(reader,image,tradeRequest,character,characterId,choices,item);
            MeterOverlayTradeSelection(tradeRequest,captured,std::move(character),characterId,std::move(choices),std::move(item));
        }
    }
    MythicSettings soundSettings;
    unsigned previewVolume = 100;
    HWND browse = nullptr;
    bool soundFailed = false, soundImported = false;
    CustomSoundStatus soundStatus;
    {
        std::lock_guard<std::recursive_mutex> lock(stateGate);
        soundFailed = mythicSounds.Failed(); soundImported = mythicSounds.TakeCustomImport(); soundStatus = mythicSounds.CustomStatus();
    }
    const int preview = MeterOverlayMythicSettings(&soundSettings,soundFailed,&previewVolume,&browse,soundStatus,soundImported);
    WellSettings wellSettings;
    WellUiAction wellAction;
    WellUiState wellState;
    const uint64_t utc = NativeWishingWell::UtcNow();
    { std::lock_guard<std::recursive_mutex> lock(stateGate); wellState = wishingWell.State(utc); }
    const bool wellInstalled = MeterOverlayWellSettings(&wellSettings,&wellAction,&wellState);
    auto wanted=shown && tradeNativeAvailable ? MeterOverlayTradeWanted(now) : nullptr;
    auto local=shown && tradeLocalAvailable ? MeterOverlayTradeLocalWatches() : nullptr;
    {
        std::lock_guard<std::recursive_mutex> lock(stateGate);
        const auto zone=wanted || local ? reader.Pointer(reader.Pointer(image+0x5314b0)+0x1b4) : 0;
        if (zone!=tradeZone) {
            tradeDrops.Clear();
            tradeNotices.Clear();
            tradeZone=zone;
        }
        tradeWantedIndex=std::move(wanted);
        tradeLocalWatches=std::move(local);
        if (!tradeChatFailed) {
            if (const char* notice=tradeNotices.Peek(now)) {
                if (const auto chat=NativeMythicSounds::ChatReady(reader,image)) {
                    AddNativeLocalLine(image+0x200120,chat,notice,tradeChatFailed);
                    tradeNotices.Pop();
                }
            }
        }
        if (browse) mythicSounds.Browse(browse);
        mythicSounds.Service(reader,image,soundSettings,preview,shown,now,previewVolume);
        wishingWell.Service(reader,image,wellSettings,wellAction,wellInstalled,shown,now,utc);
    }
    InterlockedExchange(&hideGold,MeterOverlayHideGold() ? 1 : 0);
    InterlockedExchange(&nameplateMask,static_cast<LONG>(MeterOverlayNameplates()));
    UpdateReports(reader,shown,now);
    bool updated = false;
    {
        std::lock_guard<std::recursive_mutex> lock(stateGate);
        if (actions & 1) { meter.Reset(); nextSnapshot = nextRoster = 0; }
        if (actions & MeterResetAccuracy) { accuracy.Reset(); nextSnapshot = 0; }
        accuracy.Character(localCharacter);
        if (!enabled) accuracy.Close();
        if (actions & 2) { history.Finish("Finished manually",now); nextHistory=0; }
        meter.Enable(enabled);
        if (!enabled) history.Pause(true);
        if (!shown && inWorld) { meter.Zone(); history.LeaveZone(); cursorCombat.Reset(); nextRoster = 0; }
        if (!cursorEnabled) cursorCombat.Reset();
        inWorld = shown;
        if (shown && now >= nextRoster) {
            uint32_t self = 0;
            std::vector<MeterMember> members;
            const bool rosterReady = reader.Party(self, members) && meter.Roster(self, members);
            cursorCombat.Player(cursorEnabled && rosterReady ? self : 0);
            if (!rosterReady) meter.Zone();
            std::string zoneKey;
            uint32_t seed = 0;
            if (rosterReady && meter.Enabled() && reader.ZoneIdentity(zoneKey,seed)) {
                const auto end=std::end(DungeonZones);
                const auto zone=std::lower_bound(std::begin(DungeonZones),end,zoneKey,[](const CatalogZone& item,const std::string& key) { return item.key<key; });
                if (zone!=end && zoneKey==zone->key) history.Context(zoneKey,zone->family,zone->title,seed,self,members,now);
                else history.Pause(true);
            } else history.Pause();
            nextRoster = now + (rosterReady ? 500 : 100);
        }
        if (cursorEnabled && shown && !reader.LocalAvatarAlive()) cursorCombat.Reset();
        InterlockedExchange(&collecting, shown && meter.HasRoster() && (meter.Enabled() || cursorEnabled) ? 1 : 0);
        const bool canMeasureAccuracy = InterlockedCompareExchange(&accuracyAvailable, 0, 0) != 0;
        InterlockedExchange(&accuracyCollecting, shown && meter.Enabled() && canMeasureAccuracy ? 1 : 0);
        MeterOverlayCursorCombat(cursorEnabled ? cursorCombat.Until() : 0);
        if (now >= nextSnapshot) {
            meter.Snapshot(snapshot, now);
            snapshot.accuracy = accuracy.Snapshot(canMeasureAccuracy);
            updated = true;
            nextSnapshot = now + 200;
        }
        history.Save(now);
        if (now >= nextHistory) { history.Share(historySnapshot,now); MeterOverlaySharedHistory(&historySnapshot); nextHistory=now+1000; }
    }
    MeterOverlayWorld(shown);
    ServiceMouseLook(reader);
    const auto health = shown && MeterOverlayLowHpEnabled() ? reader.LocalHealth(now) : LocalHealthFrame{};
    MeterOverlayHealth(&health);
    InterlockedExchange(&unbindLeft,MeterOverlayUnbindEnabled() ? 1 : 0);
    characterSheet.Prepare(reader,image,MeterOverlayCharacterSheetEnabled(),shown,now,SetSheetGeometry);
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&CharacterSheetVisualTarget),static_cast<LONG>(characterSheet.VisualTarget()));
    int32_t uiWidth = 0, uiHeight = 0;
    if (shown && reader.Read(ui + 0xf8, uiWidth) && reader.Read(ui + 0xfc, uiHeight)) MeterOverlayUiSize(uiWidth, uiHeight);
    else MeterOverlayUiSize(0, 0);
    CooldownFrame cooldowns;
    if (shown && MeterOverlayCooldownsEnabled()) NativeCooldowns(reader,image).Sample(cooldowns);
    MeterOverlayCooldowns(&cooldowns);
    if (updated) MeterOverlayUpdate(&snapshot, sizeof(snapshot));
    std::array<float, 4> rect{};
    if (shown) reader.Menu(rect, ExpandMenu, MeterOverlayLeaderboardEnabled() ? 2 : 1);
    MeterOverlayMenu(rect[0], rect[1], rect[2], rect[3]);
}
