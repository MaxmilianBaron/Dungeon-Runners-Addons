static void SavePreferences() {
    if (settingsFile.empty()) return;
    const auto path = std::filesystem::u8path(settingsFile + ".prefs");
    auto pending = path;
    pending += L".pending-" + std::to_wstring(GetCurrentProcessId());
    std::ofstream output(pending, std::ios::trunc);
    output << (visible ? 1 : 0) << ' ' << mode << ' ' << (measurementEnabled ? 1 : 0) << ' ' << direction << ' ' << meterScalePercent << ' ' << (accuracyView ? 1 : 0) << '\n';
    output.close();
    if (!output.good() || !MoveFileExW(pending.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        DeleteFileW(pending.c_str());
}

static bool SaveHotkey() {
    if (settingsFile.empty() || !draftVisibilityHotkey.Valid()) return false;
    const auto path=std::filesystem::u8path(settingsFile+".hotkey");
    auto pending=path;
    pending+=L".pending";
    std::ofstream output(pending,std::ios::trunc);
    output<<draftVisibilityHotkey.key<<' '<<draftVisibilityHotkey.modifiers<<'\n';
    output.close();
    return output.good() && MoveFileExW(pending.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

static bool CheckHotkey(const HotkeyBinding& binding) {
    const auto state=nativeHotkeyTest ? nativeHotkeyTest(binding.key,binding.modifiers,false) : AddonHotkeyState::Available;
    if (state==AddonHotkeyState::Available) return true;
    hotkeyMessage=state==AddonHotkeyState::Conflict ? "Already used by the game." : "Game key bindings unavailable.";
    return false;
}

static bool SaveLootSettings() {
    if (lootSettings.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(lootSettings.parent_path(),error);
    if (error) return false;
    auto pending = lootSettings;
    pending += L".pending";
    std::ofstream output(pending,std::ios::trunc);
    output << (draftGoldHidden ? 1 : 0) << '\n';
    output.close();
    return output.good() && MoveFileExW(pending.c_str(),lootSettings.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

static bool SaveCooldownSettings() {
    if (cooldownSettings.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(cooldownSettings.parent_path(),error);
    if (error) return false;
    auto pending = cooldownSettings;
    pending += L".pending";
    std::ofstream output(pending,std::ios::trunc);
    output << (draftCooldownsEnabled ? 1 : 0) << ' ' << (draftCooldownTenths ? 1 : 0) << ' ' << (draftCooldownReady ? 1 : 0) << ' ' << (draftEffectTimers ? 1 : 0) << '\n';
    output.close();
    return output.good() && MoveFileExW(pending.c_str(),cooldownSettings.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

static bool SaveNameplateSettings() {
    if (nameplateSettings.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(nameplateSettings.parent_path(),error);
    if (error) return false;
    auto pending = nameplateSettings;
    pending += L".pending";
    std::ofstream output(pending,std::ios::trunc);
    draftNameplateOptions.Save(output);
    output.close();
    return output.good() && MoveFileExW(pending.c_str(),nameplateSettings.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

static bool SaveCharacterSheetSettings() {
    if (characterSheetSettings.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(characterSheetSettings.parent_path(),error);
    if (error) return false;
    auto pending = characterSheetSettings;
    pending += L".pending";
    std::ofstream output(pending,std::ios::trunc);
    output << (draftCharacterSheetEnabled ? 1 : 0) << '\n';
    output.close();
    return output.good() && MoveFileExW(pending.c_str(),characterSheetSettings.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

static bool SaveCursorSettings() {
    if (cursorSettings.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(cursorSettings.parent_path(),error);
    if (error) return false;
    auto pending = cursorSettings; pending += L".pending";
    std::ofstream output(pending,std::ios::trunc);
    const bool written = draftCursorOptions.Write(output);
    output.close();
    return written && output.good() && MoveFileExW(pending.c_str(),cursorSettings.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

template<class Settings> static bool SaveAddonOptions(const std::filesystem::path& path,const Settings& value) {
    if (path.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(),error);
    if (error) return false;
    auto pending = path; pending += L".pending." + std::to_wstring(GetCurrentProcessId());
    std::ofstream output(pending,std::ios::trunc);
    const bool written = value.Write(output);
    output.close();
    const bool saved = written && output.good() && MoveFileExW(pending.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!saved) std::filesystem::remove(pending,error);
    return saved;
}

static bool SaveBankSettings() {
    if (bankSettings.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(bankSettings.parent_path(),error);
    if (error) return false;
    auto pending = bankSettings; pending += L".pending";
    std::ofstream output(pending,std::ios::trunc);
    output << (draftBankEnabled ? 1 : 0) << '\n';
    output.close();
    return output.good() && MoveFileExW(pending.c_str(),bankSettings.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

static bool SaveMoveSettings() {
    if (moveSettings.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(moveSettings.parent_path(),error);
    if (error) return false;
    auto pending = moveSettings; pending += L".pending";
    std::ofstream output(pending,std::ios::trunc);
    const bool written = draftMoveOptions.Write(output);
    output.close();
    return written && output.good() && MoveFileExW(pending.c_str(),moveSettings.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

static bool SaveMythicSettings(const MythicSettings& value = draftMythicOptions) {
    if (mythicSettings.empty() || value.sound >= std::size(MythicSounds) || value.volume > 100) return false;
    std::error_code error;
    std::filesystem::create_directories(mythicSettings.parent_path(),error);
    if (error) return false;
    auto pending = mythicSettings;
    pending += L".pending";
    std::ofstream output(pending,std::ios::trunc);
    output << (value.enabled ? 1 : 0) << ' ' << value.sound << ' ' << (value.announcements ? 1 : 0) << ' ' << value.volume << ' ' << (value.bossChestInfo ? 1 : 0) << '\n';
    output.close();
    return output.good() && MoveFileExW(pending.c_str(),mythicSettings.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

static bool SaveWellSettings(const WellSettings& value = draftWellOptions) {
    if (wellSettings.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(wellSettings.parent_path(),error);
    if (error) return false;
    auto pending = wellSettings; pending += L".pending";
    std::ofstream output(pending,std::ios::trunc);
    const bool written = value.Write(output);
    output.close();
    return written && output.good() && MoveFileExW(pending.c_str(),wellSettings.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

static void SavePanelSize() {
    if (!panelSizeDirty) return;
    panelSizeDirty = false;
    panelSizeSaveFailed = true;
    if (settingsFile.empty()) return;
    const auto path = std::filesystem::u8path(settingsFile + ".scale");
    auto pending = path;
    pending += L".pending";
    std::ofstream output(pending,std::ios::trunc);
    output.precision(9);
    output << "size " << panelWidth << ' ' << panelRowHeight << '\n';
    output.close();
    panelSizeSaveFailed = !output.good() || !MoveFileExW(pending.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}
