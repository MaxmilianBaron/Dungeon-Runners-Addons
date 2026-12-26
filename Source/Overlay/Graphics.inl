static void ShutdownUnlocked() {
    controllerDeviceNotifications.Reset();
    MeterControllerRelease();
    MeterMouseLookRelease();
    combatCursorRing.Reset(); previewCursorRing.Reset();
    healthVignette.Reset();
    std::vector<MeterDetailRow>().swap(detailRows); std::vector<float>().swap(detailOffsets); cachedDetailRevision = UINT64_MAX;
    EndPanelResize();
    EndTradeWindowDrag();
    hotkeyInput.Reset();
    if (!context) return;
    Ui::SetCurrentContext(context);
    if (gameWindow && previousProcedure && reinterpret_cast<WNDPROC>(GetWindowLongPtrW(gameWindow, GWLP_WNDPROC)) == WindowProcedure)
        SetWindowLongPtrW(gameWindow, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(previousProcedure));
    nativeSkin.Release();
    tradeIcons.Reset();
    meterFont.reset();
    tradeFont.reset();
    tradeFontEm=0;
    skinAttempted = false;
    Ui::DestroyContext(context);
    context = nullptr;
    valueFont = nullptr;
    graphics = nullptr;
    gameWindow = nullptr;
    hitCount = 0;
    dragging = false;
    addonsOpen = false;
    leaderboardOpen=false; leaderboardArea=leaderboardButtonRect={};
    panelOptionsOpen = false;
}

static bool InitializeGraphics(IDirect3DDevice9* device) {
    D3DDEVICE_CREATION_PARAMETERS creation{};
    D3DVIEWPORT9 viewport{};
    if (FAILED(device->GetCreationParameters(&creation)) || FAILED(device->GetViewport(&viewport))) return false;
    DWORD owner = 0;
    GetWindowThreadProcessId(creation.hFocusWindow, &owner);
    if (!creation.hFocusWindow || owner != GetCurrentProcessId()) return false;
    graphics = device;
    gameWindow = creation.hFocusWindow;
    context = Ui::CreateContext(gameWindow,device,settingsFile.c_str());
    Ui::SetCurrentContext(context);
    valueFont = Ui::LoadFont(SkinSylfaen.data(),SkinSylfaen.size());
    if (!valueFont) { ShutdownUnlocked(); return false; }
    SetLastError(0);
    const LONG_PTR result = SetWindowLongPtrW(gameWindow, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(WindowProcedure));
    if (!result && GetLastError()) {
        ShutdownUnlocked();
        return false;
    }
    previousProcedure = reinterpret_cast<WNDPROC>(result);
    controllerDeviceNotifications.Watch(gameWindow);
    return true;
}
