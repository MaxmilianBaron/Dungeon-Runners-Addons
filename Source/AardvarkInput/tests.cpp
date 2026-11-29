#include "windows_devices.h"

#include <iostream>

namespace {
DWORD connected_slot = 2;

DWORD WINAPI state_at(DWORD slot, XINPUT_STATE* state) {
    if (slot != connected_slot) return ERROR_DEVICE_NOT_CONNECTED;
    state->Gamepad.wButtons = XINPUT_GAMEPAD_A;
    state->Gamepad.sThumbLX = 32767;
    return ERROR_SUCCESS;
}
}

int main() {
    using namespace aardvark::input;
    WindowsDevices devices(state_at);
    const auto first = devices.read(nullptr, 0);
    const auto next = devices.read(nullptr, 10);
    connected_slot = XUSER_MAX_COUNT;
    const auto disconnected = devices.read(nullptr, 20);
    connected_slot = 1;
    const auto paused = devices.read(nullptr, 100);
    const auto reconnected = devices.read(nullptr, 520);
    const auto neutral = Normalize(100, -100, 20);
    const auto diagonal = Normalize(32767, 32767, 20);
    const auto disabled = Normalize(32767, 32767, 100);
    if (!first.device_changed || first.slot != 3 || first.pad.buttons != A || next.device_changed ||
        disconnected.pad.connected || paused.pad.connected || reconnected.slot != 2 ||
        !reconnected.device_changed || neutral.x != 0 || neutral.y != 0 ||
        std::abs(diagonal.x - 0.7071f) > 0.001f || disabled.x != 0 || disabled.y != 0) {
        std::cerr << "Controller polling or deadzone contract failed.\n";
        return 1;
    }
}
