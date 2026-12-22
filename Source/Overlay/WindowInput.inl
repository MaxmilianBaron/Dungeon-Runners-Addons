static bool MouseInside(LPARAM value) {
    POINT point{GET_X_LPARAM(value), GET_Y_LPARAM(value)};
    if (PtInRect(&tradeArea,point) || PtInRect(&tradeEntrance,point)) return TradeMouseArea(point);
    if (PtInRect(&collectionLogArea,point) || PtInRect(&questArrows[0],point) || PtInRect(&questArrows[1],point)) return true;
    for (unsigned i = 0; i < hitCount; ++i) if (PtInRect(&hitRects[i], point)) return true;
    return false;
}

static LPARAM OverlayMousePosition(HWND window,UINT message,LPARAM value) {
    POINT point{GET_X_LPARAM(value),GET_Y_LPARAM(value)};
    if (message==WM_MOUSEWHEEL || message==WindowsCompat::MouseHorizontalWheel) ScreenToClient(window,&point);
    RECT client{};
    const auto display=Ui::GetIO().DisplaySize;
    if (GetClientRect(window,&client) && client.right>0 && client.bottom>0 && display.x>0 && display.y>0) {
        const auto projected=ProjectUiPoint({float(point.x),float(point.y)},{float(client.right),float(client.bottom)},display);
        point={std::lround(projected.x),std::lround(projected.y)};
    }
    return MAKELPARAM(std::clamp<LONG>(point.x,-32768,32767),std::clamp<LONG>(point.y,-32768,32767));
}

static bool InputAllowed(UiPoint point,bool menuLayer) {
    if (moveEditing) return true;
    const auto display = Ui::GetIO().DisplaySize;
    const POINT pointer{static_cast<LONG>(point.x),static_cast<LONG>(point.y)};
    if (TradeMouseArea(pointer)) return true;
    if (questLogInputTest && (PtInRect(&collectionLogArea,pointer) || PtInRect(&questArrows[0],pointer) || PtInRect(&questArrows[1],pointer)))
        return display.x>0 && display.y>0 && questLogInputTest(point.x/display.x,point.y/display.y,false);
    if (loadoutInputTest && loadoutFrame.visible && (LoadoutContains(pointer) || PtInRect(&inventoryArea,pointer)) && display.x>0 && display.y>0) return loadoutInputTest(point.x/display.x,point.y/display.y,false);
    if (bankInputTest && bankFrame.visible && (PtInRect(&bankArea,pointer) || PtInRect(&bankPickerArea,pointer)) && display.x > 0 && display.y > 0) return bankInputTest(point.x/display.x,point.y/display.y,false);
    if (!nativeInputTest) return true;
    return display.x > 0 && display.y > 0 && nativeInputTest(point.x / display.x,point.y / display.y,menuLayer);
}

static LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    ControllerDeviceNotifications::Observe(message,wparam);
    if (message==WM_KILLFOCUS || message==WM_NCDESTROY || (message==WM_ACTIVATEAPP && !wparam) || (message==WM_SIZE && wparam==SIZE_MINIMIZED)) { MeterControllerRelease(); MeterMouseLookRelease(); }
    WNDPROC original;
    bool consume=false,nativeBankClose=false,clearNativeHover=false,releaseNativeLeft=false;
    {
        Lock lock;
        original = previousProcedure;
        const bool mouse=message>=WM_MOUSEFIRST && message<=WindowsCompat::MouseHorizontalWheel;
        LPARAM position=lparam;
        if (shutdownMessage && message == shutdownMessage) {
            ShutdownUnlocked();
            InterlockedExchange(&stopped, 1);
            return 0;
        }
        if (context && !shuttingDown) {
            Ui::SetCurrentContext(context);
            if (mouse) position=OverlayMousePosition(window,message,lparam);
            const POINT pointer{GET_X_LPARAM(position),GET_Y_LPARAM(position)};
            const bool tradePointer=mouse && (PtInRect(&tradeArea,pointer) || PtInRect(&tradeEntrance,pointer));
            if (message==WM_KILLFOCUS || message==WM_CANCELMODE) nativeLeftDown=false;
            if (message==WM_KILLFOCUS || message==WM_CANCELMODE || message==WM_MOUSELEAVE) tradeHoverBlocked=false;
            if (TradeWindowInput(window,message,wparam,lparam,position)) return message==WM_SETCURSOR ? TRUE : 0;
            if ((message==WM_LBUTTONDOWN || message==WM_LBUTTONDBLCLK) && !PtInRect(&tradeSearchArea,pointer)) tradeTyping=false;
            if (TradeKeyboard(message,wparam)) return 0;
            if (!(mouse && (tradePointer || (tradeOpen && tradeHoldingItem))) &&
                LoadoutInput(window,message,wparam,position)) {
                if (message==WM_LBUTTONUP) nativeLeftDown=false;
                if (message == WM_RBUTTONDOWN || message == WM_RBUTTONDBLCLK) MeterMouseLookButton(true,true);
                else if (message == WM_RBUTTONUP) MeterMouseLookButton(false,true);
                return 0;
            }
            const auto previousDraft=draftVisibilityHotkey;
            auto binding=visibilityHotkey;
            if (!hotkeyInput.recording && worldVisible && nativeHotkeyTest && (message==WM_KEYDOWN || message==WM_SYSKEYDOWN) && wparam==binding.key && nativeHotkeyTest(binding.key,binding.modifiers,true)!=AddonHotkeyState::Available) binding={0,0};
            const auto shortcut=hotkeyInput.Message(message,wparam,lparam,worldVisible && !moveEditing,HotkeyBinding::Modifiers(),binding,draftVisibilityHotkey);
            consume=shortcut!=HotkeyEvent::Pass;
            if (shortcut==HotkeyEvent::Toggle) {
                EndPanelResize(); panelOptionsOpen=false; visible=!visible; dragging=false;
                if (addonsOpen && activeAddon && !std::strcmp(activeAddon->id,"damage-meter")) draftVisible=visible;
                SavePreferences();
            } else if (shortcut==HotkeyEvent::Invalid) hotkeyMessage="Choose another key or combination.";
            else if (shortcut==HotkeyEvent::Changed) {
                if (CheckHotkey(draftVisibilityHotkey)) hotkeyMessage.clear();
                else { draftVisibilityHotkey=previousDraft; hotkeyInput.recording=true; }
            } else if (shortcut==HotkeyEvent::Cancelled || message==WM_KILLFOCUS) hotkeyMessage.clear();
        }
        if (context && !shuttingDown && worldVisible && !consume) {
            Ui::SetCurrentContext(context);
            if (bankFrame.busy || inventoryFrame.busy) {
                const bool inventory=inventoryFrame.busy;
                if ((message == WM_KEYDOWN || message == WM_KEYUP) && wparam == VK_ESCAPE) { (inventory ? inventoryAction : bankAction) = 3; consumeEscapeUp = false; nativeBankClose = true; }
                else if (message == WM_KEYDOWN || message == WM_KEYUP || message == WM_CHAR) consume = true;
                else if (message >= WM_MOUSEFIRST && message <= WindowsCompat::MouseHorizontalWheel) {
                    POINT point{GET_X_LPARAM(position),GET_Y_LPARAM(position)};
                    const auto display = Ui::GetIO().DisplaySize;
                    const bool closeMouse = message == WM_MOUSEMOVE || message == WM_LBUTTONDOWN || message == WM_LBUTTONUP;
                    const auto navigation=inventory ? loadoutInputTest : bankInputTest;
                    nativeBankClose = closeMouse && navigation && display.x > 0 && display.y > 0 && navigation(point.x/display.x,point.y/display.y,true);
                    if (!nativeBankClose) { if (message == WM_MOUSEMOVE || PtInRect(inventory ? &inventoryArea : &bankArea,point)) Ui::Message(window,message,wparam,position); consume = true; }
                }
                if (nativeBankClose) { Ui::ClearInput(); dragging = false; }
                if (message == WM_KILLFOCUS) (inventory ? inventoryAction : bankAction) = 3;
            }
            if (bankPagePicker && message==WM_KEYDOWN && wparam==VK_ESCAPE) { bankPagePicker=false; consumeEscapeUp=true; consume=true; }
        }
        if (context && !shuttingDown && worldVisible && !consume && !nativeBankClose) {
            Ui::SetCurrentContext(context);
            if (message == WM_KEYDOWN && wparam == VK_ESCAPE && (tradeOpen || leaderboardOpen || panelOptionsOpen || addonsOpen || reportOpen || historyOpen || (visible && selectedCharacter) || consumeEscapeUp)) {
                if (!(lparam & (1LL << 30)) && !consumeEscapeUp) {
                    if (tradeOpen) { CloseTrade(); Ui::ClearInput(); }
                    else if (leaderboardOpen) { leaderboardOpen=false; Ui::ClearInput(); }
                    else if (reportOpen) reportOpen = false;
                    else if (addonsOpen) BackFromAddons();
                    else if (selectedCharacter && (visible || historyOpen)) BackFromDetails();
                    else if (historyOpen) { if (historySelected) historySelected=0; else historyOpen=false; }
                    else panelOptionsOpen = false;
                }
                consumeEscapeUp = true;
                consume = true;
            } else if (message == WM_KEYUP && wparam == VK_ESCAPE && consumeEscapeUp) {
                consumeEscapeUp = false;
                consume = true;
            } else {
                const bool down = message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN || message == WM_MBUTTONDOWN || message == WM_XBUTTONDOWN || message == WM_LBUTTONDBLCLK;
                const bool up = message == WM_LBUTTONUP || message == WM_RBUTTONUP || message == WM_MBUTTONUP || message == WM_XBUTTONUP;
                const POINT pointer{GET_X_LPARAM(position),GET_Y_LPARAM(position)};
                const bool allowed = !mouse || InputAllowed({static_cast<float>(pointer.x),static_cast<float>(pointer.y)},addonsOpen || leaderboardOpen || PtInRect(&addonsButtonRect,pointer) || PtInRect(&leaderboardButtonRect,pointer));
                if (!allowed) { Ui::ClearInput(); dragging = false; EndPanelResize(); }
                const bool dismissOptions = allowed && down && panelOptionsOpen && !PtInRect(&panelArea,pointer);
                if (dismissOptions) { panelOptionsOpen = false; dragging = true; Ui::ClearInput(); }
                const bool inside = allowed && MouseInside(position);
                if (down && inside) dragging = true;
                consume = mouse && allowed && (moveEditing || reportOpen || inside || dragging);
                const bool overTrade=PtInRect(&tradeArea,pointer) || PtInRect(&tradeEntrance,pointer);
                if (mouse && !moveEditing) {
                    const bool blocked=overTrade && !tradeHoldingItem;
                    clearNativeHover=blocked && !tradeHoverBlocked;
                    releaseNativeLeft=blocked && message==WM_LBUTTONUP && nativeLeftDown;
                    tradeHoverBlocked=blocked;
                    if (tradeHoldingItem && (tradeOpen || overTrade)) consume=false;
                }
                if (message==WM_LBUTTONDOWN || message==WM_LBUTTONDBLCLK) nativeLeftDown=!consume;
                else if (message==WM_LBUTTONUP) nativeLeftDown=false;
                if (moveEditing && (message == WM_KEYDOWN || message == WM_KEYUP || message == WM_CHAR)) consume = true;
                if (consume && (down || up))
                    Ui::GetIO().AddMousePosEvent(static_cast<float>(GET_X_LPARAM(position)), static_cast<float>(GET_Y_LPARAM(position)));
                const bool tradeWheel=overTrade && !tradeHoldingItem && message==WM_MOUSEWHEEL && !PtInRect(&tradeScrollArea,pointer);
                if (!dismissOptions && !tradeWheel && (consume || message == WM_MOUSEMOVE || message == WM_MOUSELEAVE || message == WM_KILLFOCUS || message == WM_SETFOCUS))
                    Ui::Message(window, message, wparam, position);
                if (up) dragging = false;
                if (message == WM_KILLFOCUS || message == WM_CAPTURECHANGED) { dragging = false; moveSelected = -1; EndPanelResize(); }
                if (message == WM_KILLFOCUS) panelOptionsOpen = false;
            }
        }
    }
    if (consume && clearNativeHover) MeterNativeTradeClearHover();
    if (consume && releaseNativeLeft && original) {
        RECT client{};
        if (GetClientRect(window,&client) && client.right>0 && client.bottom>0 &&
            client.right<32767 && client.bottom<32767) {
            const auto outside=MAKELPARAM(client.right,client.bottom);
            CallWindowProcW(original,window,WM_LBUTTONUP,0,outside);
        }
    }
    if (message == WM_RBUTTONDOWN || message == WM_RBUTTONDBLCLK) MeterMouseLookButton(true,consume);
    else if (message == WM_RBUTTONUP) MeterMouseLookButton(false,consume);
    return consume ? 0 : original ? CallWindowProcW(original, window, message, wparam, lparam) : DefWindowProcW(window, message, wparam, lparam);
}
