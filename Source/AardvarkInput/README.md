# AardvarkInput

C++17 Windows controller input for Xbox-compatible XInput controllers and
DualSense devices via DirectInput. Provides a shared button and axis state,
radial deadzone normalization, device selection, and reconnect handling.
Applications own their key bindings, focus rules, and gameplay actions.

Add this directory with CMake `add_subdirectory` and link
`AardvarkInput::Input`. Poll `WindowsDevices::read(HWND, milliseconds)` using a
monotonic clock. Forward `WM_DEVICECHANGE` to
`ControllerDeviceNotifications::Observe` when using window notifications.
The state and normalization header also builds independently of Win32.

Enable `AARDVARK_INPUT_TESTS` to check polling with an injected XInput provider.
MIT licensed.
