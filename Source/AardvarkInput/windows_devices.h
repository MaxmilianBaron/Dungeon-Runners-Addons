#pragma once
#include "native_dualsense.h"
#include <Xinput.h>

namespace aardvark::input {

struct Sample {
    Pad pad;
    unsigned slot = 0;
    bool device_changed = false;
};

class WindowsDevices {
public:
    using XInputProvider = DWORD (WINAPI*)(DWORD, XINPUT_STATE*);

    explicit WindowsDevices(XInputProvider provider = nullptr)
        : provider_(provider), initialized_(provider != nullptr), use_dualsense_(provider == nullptr) {}
    WindowsDevices(const WindowsDevices&) = delete;
    WindowsDevices& operator=(const WindowsDevices&) = delete;
    ~WindowsDevices() { if (xinput_) FreeLibrary(xinput_); }

    Sample read(HWND window, std::uint64_t now) {
        if (!initialized_) initialize();
        if (provider_ && now >= next_probe_) {
            XINPUT_STATE state{};
            bool found = provider_(slot_, &state) == ERROR_SUCCESS;
            const bool scan = !found;
            if (scan) {
                for (slot_ = 0; slot_ < XUSER_MAX_COUNT; ++slot_) {
                    if (provider_(slot_, &state) == ERROR_SUCCESS) {
                        found = true;
                        break;
                    }
                }
            }
            if (found) {
                const bool switched = dualsense_active_;
                if (switched) {
                    dualsense_.Disconnect();
                    dualsense_active_ = false;
                }
                const auto& pad = state.Gamepad;
                return {{true, pad.wButtons, pad.sThumbLX, pad.sThumbLY, pad.sThumbRX, pad.sThumbRY,
                    pad.bLeftTrigger, pad.bRightTrigger}, slot_ + 1, scan || switched};
            }
            slot_ = 0;
            next_probe_ = now + 500;
        }

        const Pad pad = use_dualsense_ ? dualsense_.Read(window, now) : Pad{};
        const bool changed = pad.connected && (!dualsense_active_ || dualsense_generation_ != dualsense_.Generation());
        if (changed) dualsense_generation_ = dualsense_.Generation();
        dualsense_active_ = pad.connected;
        return {pad, pad.connected ? 1u : 0u, changed};
    }

private:
    void initialize() {
        initialized_ = true;
        for (const auto name : {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"}) {
            const auto library = SystemLibrary(name);
            if (!library) continue;
            provider_ = reinterpret_cast<XInputProvider>(GetProcAddress(library, "XInputGetState"));
            if (provider_) {
                xinput_ = library;
                return;
            }
            FreeLibrary(library);
        }
    }

    HMODULE xinput_ = nullptr;
    XInputProvider provider_ = nullptr;
    bool initialized_ = false;
    bool use_dualsense_ = true;
    bool dualsense_active_ = false;
    unsigned dualsense_generation_ = 0;
    DWORD slot_ = 0;
    std::uint64_t next_probe_ = 0;
    NativeDualSense dualsense_;
};

}
