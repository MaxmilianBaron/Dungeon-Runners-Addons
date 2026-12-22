static bool MouseLookForeground(HWND window) {
    DWORD process = 0;
    return window && IsWindow(window) && !IsIconic(window) && GetForegroundWindow() == window &&
        GetWindowThreadProcessId(window,&process) == GetCurrentThreadId() && process == GetCurrentProcessId();
}

static bool MouseLookWorldPoint(HWND window) {
    POINT point{};
    RECT area{};
    if (!GetCursorPos(&point) || GetAncestor(WindowFromPoint(point),GA_ROOT) != window ||
        !ScreenToClient(window,&point) || !GetClientRect(window,&area) || !PtInRect(&area,point)) return false;
    return OverlayInput(float(point.x) / float(area.right - area.left),float(point.y) / float(area.bottom - area.top),false);
}

static void MouseLookRestore(const MouseLookGesture& previous) {
    bool* releasing=mouseLookReleasing.Get();
    if (!previous.Active() || !releasing || *releasing) return;
    const NativeReader reader(image,CopyMemoryChecked,LookupLabel);
    const auto context = MouseLookContext::Read(reader,image);
    if (!previous.Owns(context.handler,context.mouse)) return;
    *releasing = true;
    __try { MouseLookInvokeSelect(image + 0x2a9f0,context.handler,context.mouse); }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    *releasing = false;
}

extern "C" void __cdecl MeterMouseLookRelease() {
    MouseLookGesture previous;
    {
        std::lock_guard<std::recursive_mutex> lock(mouseLookGate);
        previous = mouseLook;
        mouseLook.Reset();
    }
    MouseLookRestore(previous);
}

extern "C" void __cdecl MeterMouseLookButton(bool down,bool consumed) {
    if (!down) { InterlockedExchange(&mouseLookBlockedPress,0); return; }
    HWND window = nullptr;
    bool blocked = true;
    bool allowed = false;
    if (!consumed && InterlockedCompareExchange(&mouseLookOn,0,0) && MeterOverlayMouseLook(&window,&blocked) && !blocked && MouseLookForeground(window)) {
        const NativeReader reader(image,CopyMemoryChecked,LookupLabel);
        allowed = MouseLookContext::Read(reader,image).available && MouseLookWorldPoint(window);
    }
    InterlockedExchange(&mouseLookBlockedPress,allowed ? 0 : 1);
    if (!allowed) MeterMouseLookRelease();
}

static void ServiceMouseLook(const NativeReader& reader) {
    HWND window = nullptr;
    bool blocked = true;
    const bool enabled = MeterOverlayMouseLook(&window,&blocked);
    const bool wasEnabled = InterlockedExchange(&mouseLookOn,enabled ? 1 : 0) != 0;
    if (!enabled) { if (wasEnabled) MeterMouseLookRelease(); return; }
    if (InterlockedCompareExchange(&mouseLookBlockedPress,0,0) && !(GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_LBUTTON : VK_RBUTTON) & 0x8000))
        InterlockedExchange(&mouseLookBlockedPress,0);
    const auto context = MouseLookContext::Read(reader,image);
    const bool available = context.available && !blocked && !InterlockedCompareExchange(&mouseLookBlockedPress,0,0) && MouseLookForeground(window);
    const bool worldPoint = available && MouseLookWorldPoint(window);
    MouseLookGesture previous;
    bool released = false;
    {
        std::lock_guard<std::recursive_mutex> lock(mouseLookGate);
        previous = mouseLook;
        released = !mouseLook.Update(context.handler,context.mouse,enabled,available,context.right,worldPoint,false) && previous.Active();
    }
    if (released) MouseLookRestore(previous);
}

extern "C" uintptr_t __cdecl MouseLookSelectDispatch(const HookRegisters* registers) {
    const DWORD error = GetLastError();
    uintptr_t next = MouseLookSelectContinue;
    const bool* releasing=mouseLookReleasing.Get();
    if (registers && releasing && !*releasing && InterlockedCompareExchange(&ready,0,0) && InterlockedCompareExchange(&mouseLookOn,0,0)) {
        HWND window = nullptr;
        bool blocked = true;
        const bool enabled = MeterOverlayMouseLook(&window,&blocked);
        const NativeReader reader(image,CopyMemoryChecked,LookupLabel);
        const auto context = MouseLookContext::Read(reader,image);
        if (registers->esi == context.handler && registers->edi == context.mouse) {
            const bool available = context.available && !blocked && !InterlockedCompareExchange(&mouseLookBlockedPress,0,0) && MouseLookForeground(window);
            const bool worldPoint = available && MouseLookWorldPoint(window);
            std::lock_guard<std::recursive_mutex> lock(mouseLookGate);
            if (mouseLook.Update(context.handler,context.mouse,enabled,available,context.right,worldPoint,true)) next = image + 0x2aa67;
        }
    }
    SetLastError(error);
    return next;
}

extern "C" uintptr_t __cdecl MouseLookClickDispatch(const HookRegisters* registers) {
    const DWORD error = GetLastError();
    uintptr_t next = reinterpret_cast<uintptr_t>(MouseLookClickOriginal);
    if (registers && InterlockedCompareExchange(&ready,0,0) && InterlockedCompareExchange(&mouseLookOn,0,0)) {
        const NativeReader reader(image,CopyMemoryChecked,LookupLabel);
        std::lock_guard<std::recursive_mutex> lock(mouseLookGate);
        if (MouseLookBlocksClick(reader,mouseLook,registers->esp + 8,registers->eax)) next = reinterpret_cast<uintptr_t>(MouseLookSkipClick);
    }
    SetLastError(error);
    return next;
}

extern "C" uintptr_t __cdecl MouseLookRightDispatch(const HookRegisters* registers) {
    const DWORD error = GetLastError();
    uintptr_t next = reinterpret_cast<uintptr_t>(MouseLookRightOriginal);
    if (registers && InterlockedCompareExchange(&ready,0,0) && InterlockedCompareExchange(&mouseLookOn,0,0)) {
        const NativeReader reader(image,CopyMemoryChecked,LookupLabel);
        std::lock_guard<std::recursive_mutex> lock(mouseLookGate);
        if (MouseLookMasksRight(reader,mouseLook,image,registers->esp + 8,registers->esi,registers->ecx)) next = reinterpret_cast<uintptr_t>(MouseLookRightReleased);
    }
    SetLastError(error);
    return next;
}
