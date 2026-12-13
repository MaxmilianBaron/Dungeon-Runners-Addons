#include <windows.h>
#include "windows_compat.h"
#include <windowsx.h>
#include <d3d9.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include "AardvarkUI/ui.h"
#include "overlay_protocol.h"
#include "addon_features.h"
#include "native_history.h"
#include "meter_details.h"
#include "native_skin.h"
#include "native_registry.h"
#include "cooldown_timers.h"
#include "native_ui.h"
#include "hotkey_binding.h"
#include "nameplates.h"
#include "character_sheet.h"
#include "mythic_sounds.h"
#include "wishing_well.h"
#include "combat_cursor.h"
#include "cursor_ring.h"
#include "low_hp_warning.h"
#include "health_vignette.h"
#include "unbind_left_click.h"
#include "enhanced_settings.h"
#include "bank_sort.h"
#include "move_layout.h"
#include "loadouts_store.h"
#include "loadout_name.h"
#include "leaderboard_client.h"
#include "trade_auction_client.h"
#include "AardvarkUI/layout.h"
#include "trade_auction_catalog.h"
#include "trade_auction_icons.h"
#include "trade_auction_layout.h"
#include "mythic_collection.h"
#include "sally_sam.h"
#include "controller.h"
#include "controller_discovery.h"

extern "C" void __cdecl MeterControllerRelease();
extern "C" void __cdecl MeterMouseLookRelease();
extern "C" void __cdecl MeterMouseLookButton(bool,bool);
extern "C" void __cdecl MeterNativeTradeClearHover();
static Controller::Settings controllerOptions,draftControllerOptions;
static Controller::Status controllerStatus;
static std::filesystem::path controllerSettings;
static std::string controllerMessage;
static unsigned controllerPage=0;



static CRITICAL_SECTION gate;
static WindowsCompat::Once gateOnce;
static MeterPacket packet{};
static MeterPacket pendingPacket{};
static uint64_t detailRevision = 0;
static uint64_t detailSkill = 0;
static std::vector<MeterDetailRow> detailRows;
static std::vector<float> detailOffsets;
static uint64_t cachedDetailRevision = UINT64_MAX, cachedDetailActor = 0;
static const PlayerRow* cachedDetailPlayer = nullptr;
static const MeterView* cachedDetailView = nullptr;
static std::string cachedDetailName;
static bool cachedDetailActors = false;
static bool detailHasLimit = false;
static UiPoint cachedDetailScale;
static DungeonHistorySnapshot historyData;
static bool historyOpen = false;
static uint64_t historySelected = 0;
static RECT historyButtonRect{}, historyFirstRect{}, historyPlayerRect{}, historyBackRect{}, historyFinishRect{}, historyReportRect{}, historyArea{};
static IDirect3DDevice9* graphics = nullptr;
static HWND gameWindow = nullptr;
static ControllerDeviceNotifications controllerDeviceNotifications;
static WNDPROC previousProcedure = nullptr;
static UiContext* context = nullptr;
static bool visible = true;
static bool measurementEnabled = true;
static bool worldVisible = false;
static bool nativeFrame = false;
static unsigned nativeLayers = 0;
static AddonInputTest nativeInputTest = nullptr;
static AddonHotkeyTest nativeHotkeyTest = nullptr;
static bool addonsOpen = false;
static bool leaderboardOpen=false, leaderboardWeek=false;
static std::unique_ptr<Leaderboard::Client> leaderboardClient;
static Leaderboard::Category leaderboardCategory=Leaderboard::Category::Level, leaderboardViewCategory=Leaderboard::Category::Level;
static std::shared_ptr<const Leaderboard::Board> leaderboardBoard;
static std::vector<Leaderboard::Row> leaderboardRows;
static size_t leaderboardPage=0;
static RECT leaderboardArea{}, leaderboardButtonRect{}, leaderboardCloseRect{}, leaderboardRefreshRect{}, leaderboardPreviousRect{}, leaderboardNextRect{};
static std::array<RECT,2> leaderboardPeriodRects{};
static std::array<RECT,static_cast<size_t>(Leaderboard::Category::Count)> leaderboardTabRects{};
enum class TradeScreen { Browse, Picker, Details, Editor, Catalog, Variant, RollChoices, Watches, WatchDetails };
enum class TradeCatalogPage { Groups, Types, Items };
static TradeScreen tradeScreen=TradeScreen::Browse;
static std::unique_ptr<TradeAuction::Client> tradeClient;
static TradeAuction::Icons tradeIcons;
static TradeAuction::Page tradePage;
static TradeAuction::Offer tradeDraft;
static TradeAuction::Item tradeWantedSample;
static TradeAuction::LocalWatchList tradeWatchList;
static TradeAuction::LocalWatch tradeWatchSelection;
static std::string tradeWatchStatus;
static size_t tradeWatchPage=0;
static bool tradeWatchAvailable=false;
static TradeAuction::Capture tradeRequest,tradeOfferSource;
static std::vector<TradeAuction::Choice> tradeChoices;
static BankSortFrame tradeGeometry;
static LoadoutNameInput tradeSearch;
static TradeCatalogPage tradeCatalogPage=TradeCatalogPage::Groups;
static TradeAuction::CatalogGroup tradeCatalogGroup=TradeAuction::CatalogGroup::All;
static TradeAuction::CatalogType tradeCatalogType=TradeAuction::CatalogType::All;
// Results point into the immutable, process-lifetime SortedCatalog.
static std::vector<const TradeAuction::CatalogItem*> tradeCatalog;
static std::vector<const TradeRollRecipe*> tradeRecipes;
static std::array<unsigned,6> tradeRolls{};
static size_t tradeRecipeIndex=0,tradeRollSlot=0,tradeRollPage=0;
static TradeScreen tradeCatalogBack=TradeScreen::Editor;
static bool tradeShowingWanted=false;
static std::string tradeSearchFilter;
static std::string tradeBefore,tradeStatus,tradeReplyItem;
static uint64_t tradeLastSync=0;
static uint32_t tradeCharacterId=0;
static size_t tradeChoicePage=0,tradeStatOffset=0;
static size_t tradeMarketPage=0,tradeMarketTarget=0;
static bool tradeOpen=false,tradeTyping=false,tradeMine=false,tradeRefresh=false,tradeCapturing=false;
static bool tradeEnabled=true,sallySamEnabled=true,mythicCollectionEnabled=true;
static bool collectionLogOpen=false;
static QuestLogFrame questLogFrame{};
static AddonInputTest questLogInputTest=nullptr;
static RECT collectionLogArea{},questArrows[2]{};

static void ResetQuestLog() {
    questLogFrame={};
    collectionLogOpen=false;
    collectionLogArea=questArrows[0]=questArrows[1]={};
}
static SallySam::Frame sallySamFrame;
static RECT tradeArea{},tradeEntrance{},tradeSearchArea{},tradeScrollArea{};
static RECT tradeTitleArea{},tradeResizeArea{};
static TradeAuction::WindowLayout tradeWindowLayout;
static std::filesystem::path tradeWindowSettings;
static bool tradeWindowDirty=false;
static unsigned tradeStorage=0,tradeScannedStorage=0;
static bool tradeHoldingItem=false,tradeHoverBlocked=false,nativeLeftDown=false;
static bool TradeMouseArea(POINT);
static bool TradeKeyboard(UINT,WPARAM);
static bool TradeWindowInput(HWND,UINT,WPARAM,LPARAM,LPARAM);
static void EndTradeWindowDrag();
static void CloseTrade();
static bool goldHidden = true, draftGoldHidden = true;
static bool cooldownsEnabled = true, draftCooldownsEnabled = true;
static bool cooldownTenths = true, draftCooldownTenths = true;
static bool cooldownReady = true, draftCooldownReady = true;
static bool effectTimers = true, draftEffectTimers = true;
static CooldownFrame cooldownFrame;
static EffectFrame effectFrame;
static CooldownHighlights cooldownHighlights;
static std::filesystem::path cooldownSettings;
static std::string cooldownMessage;
static NameplateSettings nameplateOptions, draftNameplateOptions;
static std::filesystem::path nameplateSettings;
static std::string nameplateMessage;
static std::array<RECT,3> nameplateOptionRects{}, nameplateCategoryRects{};
static unsigned nameplatePage = 0;
static bool characterSheetEnabled = true, draftCharacterSheetEnabled = true;
static CharacterSheetFrame characterSheetFrame;
static std::filesystem::path characterSheetSettings;
static std::string characterSheetMessage;
static MythicSettings mythicOptions, draftMythicOptions;
static unsigned mythicPreviewVolume = 100;
static std::filesystem::path mythicSettings;
static std::string mythicMessage;
static int mythicPreview = -1;
static bool mythicFailed = false;
static bool mythicBrowse = false;
static CustomSoundStatus mythicCustomStatus = CustomSoundStatus::None;
static WellSettings wellOptions, draftWellOptions;
static CombatCursorSettings cursorOptions, draftCursorOptions;
static std::filesystem::path cursorSettings;
static std::string cursorMessage;
static uint64_t cursorCombatUntil = 0;
static CursorRing combatCursorRing, previewCursorRing;
static LowHpSettings lowHpOptions;
static LocalHealthFrame healthFrame;
static HealthVignette healthVignette;
static uint64_t lowHpPreviewUntil = 0;
static UnbindLeftClickSettings unbindOptions;
static bool unbindAvailable = false;
static EnhancedSettings draftEnhancedOptions;
static std::filesystem::path enhancedSettings;
static std::string enhancedMessage;
static bool mouseLookEnabled = false, mouseLookAvailable = false;
static bool enhancedZoomEnabled = false, enhancedZoomAvailable = false;
static bool chatTimestampsEnabled = false, chatTimestampsAvailable = false;
static BankSortFrame bankFrame;
static BankSortFrame inventoryFrame;
static unsigned bankAction = 0;
static unsigned inventoryAction=0;
static bool bankPagePicker=false;
static std::set<unsigned> bankSelected;
static std::vector<unsigned> bankAvailable;
static bool bankEnabled = true, draftBankEnabled = true;
static std::filesystem::path bankSettings;
static std::string bankMessage;
static RECT bankArea{};
static RECT bankPickerArea{},inventoryArea{};
static LoadoutStore loadoutStore;
static LoadoutFrame loadoutFrame;
static LoadoutCommand loadoutCommand;
static bool loadoutOpen=false, loadoutEditor=false, loadoutDelete=false, loadoutRenaming=false;
static LoadoutNameInput loadoutName;
static std::array<bool,256> loadoutKeys{};
static int loadoutEditing=-1, loadoutCapture=-2;
static uint64_t loadoutResponse=0;
static std::string loadoutMessage;
static RECT loadoutArea{};
static RECT loadoutListButton{},loadoutSortButton{},loadoutNameArea{};
static bool LoadoutContains(POINT point) { return PtInRect(&loadoutArea,point) || PtInRect(&loadoutListButton,point) || PtInRect(&loadoutSortButton,point); }
static AddonInputTest loadoutInputTest=nullptr;
static bool LoadoutInput(HWND,UINT,WPARAM,LPARAM);
static MoveLayoutSettings moveOptions, draftMoveOptions;
static MoveLayoutFrame moveFrame;
static std::filesystem::path moveSettings;
static std::string moveMessage;
static bool moveEditing = false, moveResizing = false;
static int moveSelected = -1;
static MoveRect moveDragStart;
static UiPoint moveDragMouse;
static RECT moveToolbar{}, moveOkay{}, moveBack{}, moveReset{}, moveToggle{};
static WellUiState wellState;
static WellUiAction wellAction;
static unsigned wellPage = 0;
static std::filesystem::path wellSettings;
static std::string wellMessage;
static RECT wellTimerArea{};
static AddonInputTest characterInputTest = nullptr;
static AddonInputTest bankInputTest = nullptr;
static NameplateSettings nameplatePageOptions;
static bool reportOpen = false, reportPending = false, reportBusy = false, reportParty = false;
static MeterReport reportPreview, reportRequest;
struct ReportChoice { std::string label; std::array<MeterReport,2> reports; };
static std::vector<ReportChoice> reportChoices;
static size_t reportChoice = 0;
static unsigned reportType = 0;
static std::array<RECT,2> reportSourceRects{}, reportTypeRects{};
static ReportContext reportDestination;
static std::string reportMessage, lootMessage;
static std::filesystem::path lootSettings;
struct AddonDefinition {
    const char* id;
    const char* name;
    const char* description;
    void (*open)();
    void (*settings)(UiPoint,UiPoint);
    const ExtensionDefinition* extension;
    const ExtensionSettings* advanced = nullptr;
};
static AddonRegistry addonRegistry;
static std::vector<AddonDefinition> registeredAddons;
static size_t libraryPage=0;
static RECT libraryPreviousRect{}, libraryNextRect{};
static int extensionDraft[ExtensionSettingsLimit]{};
static unsigned extensionPage=0;
static bool extensionReadable=false;
static std::string extensionMessage;
static const AddonDefinition* activeAddon = nullptr;
static UiPoint logicalUiSize;
static bool consumeEscapeUp = false;
static float menuBounds[4]{};
static bool dragging = false;
static float panelWidth = 330, panelRowHeight = 25;
static bool panelResizing = false, panelSizeDirty = false, panelSizeSaveFailed = false;
static unsigned resizeAxes = 0, resizeRows = 1;
static float resizeStartRowHeight = 25;
static UiPoint resizeStartMouse, resizeStartSize, resizeStartOrigin, panelNextPosition;
static bool panelPositionPending = false;
static HCURSOR panelCursor = nullptr, previousCursor = nullptr;
static RECT panelResizeRect{}, panelWidthRect{}, panelHeightRect{}, panelLeftRect{}, panelTopRect{};
static bool panelOptionsOpen = false;
static RECT panelOptionsRect{}, panelOptionsArea{}, panelModeRect{}, panelDirectionRect{}, panelResetRect{}, panelHideRect{};
static bool shuttingDown = false;
static uint32_t selectedCharacter = 0;
static uint64_t selectedPet = 0;
static unsigned mode = 0;
static bool accuracyView = false;
static unsigned direction = 0;
static bool detailByActor = true;
static uint64_t detailActor = 0;
static std::string detailActorName;
static volatile LONG actions = 0;
static volatile LONG frames = 0;
static volatile LONG stopped = 0;
static RECT hitRects[8]{};
static unsigned hitCount = 0;
static RECT firstRowRect{};
static RECT addonsButtonRect{};
static RECT meterCheckboxRect{};
static RECT okayRect{}, cancelRect{};
static RECT libraryEntryRect{}, libraryBackRect{}, helpRect{}, detailBackRect{}, detailViewRect{}, detailCloseRect{}, detailsArea{}, panelArea{};
static RECT lootEntryRect{}, goldOptionRect{}, reportButtonRect{}, reportSendRect{}, reportCloseRect{};
static bool draftVisible = true, draftEnabled = true, draftReset = false;
static unsigned draftMode = 0;
static unsigned meterScalePercent = 100, draftMeterScalePercent = 100;
static RECT meterScaleRect{};
static RECT meterHotkeyRect{};
static HotkeyBinding visibilityHotkey, draftVisibilityHotkey;
static HotkeyInput hotkeyInput;
static std::string hotkeyMessage;
static UiFont* valueFont = nullptr;
static std::unique_ptr<UiFont> meterFont;
static std::unique_ptr<UiFont> tradeFont;
static int tradeFontEm=0;
static ULONGLONG lastUpdate = 0;
static std::string settingsFile;
static NativeSkin nativeSkin;
static bool skinAttempted = false;
static UINT shutdownMessage = 0;
static void ShutdownUnlocked();
static void BackFromAddons();
static void BackFromDetails();
static void OpenReport(uint64_t dungeon = 0);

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

static void RestoreResizeCursor() {
    if (panelCursor && GetCursor() == panelCursor) SetCursor(previousCursor);
    panelCursor = previousCursor = nullptr;
}

static void EndPanelResize() {
    panelResizing = false;
    resizeAxes = 0;
    RestoreResizeCursor();
    SavePanelSize();
}

static BOOL CALLBACK InitializeGate() {
    InitializeCriticalSection(&gate);
    return TRUE;
}

struct Lock {
    Lock() { gateOnce.Run(InitializeGate); EnterCriticalSection(&gate); }
    ~Lock() { LeaveCriticalSection(&gate); }
};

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

static void RegisterHitArea() {
    if (hitCount >= std::size(hitRects)) return;
    const UiPoint pos = Ui::GetWindowPos();
    const UiPoint size = Ui::GetWindowSize();
    hitRects[hitCount++] = RECT{static_cast<LONG>(pos.x), static_cast<LONG>(pos.y), static_cast<LONG>(pos.x + size.x), static_cast<LONG>(pos.y + size.y)};
}

static constexpr UiColor BodyColor = UI_COLOR(244, 238, 216, 255);
static constexpr UiColor MutedColor = UI_COLOR(185, 172, 143, 255);
static constexpr UiColor GoldColor = UI_COLOR(251, 187, 6, 255);
static constexpr int SurfaceFlags = 0;

struct HelpRequest {
    std::string text;
    UiPoint position, scale;
    float otherEdge = 0;
    bool native = false;
    RECT anchor{};
    bool attached = false;
};
static HelpRequest help;

static RECT Rectangle(UiPoint a, UiPoint size) {
    return RECT{static_cast<LONG>(a.x), static_cast<LONG>(a.y), static_cast<LONG>(a.x + size.x), static_cast<LONG>(a.y + size.y)};
}

static RECT ItemRectangle() {
    const UiPoint a = Ui::GetItemRectMin(), b = Ui::GetItemRectMax();
    return Rectangle(a, UiPoint(b.x - a.x, b.y - a.y));
}

static UiPoint GameScale() {
    const UiPoint display = Ui::GetIO().DisplaySize;
    if (logicalUiSize.x > 0 && logicalUiSize.y > 0)
        return UiPoint(display.x / logicalUiSize.x, display.y / logicalUiSize.y);
    if (menuBounds[2] > 0 && menuBounds[3] > 0)
        return UiPoint(menuBounds[2] * display.x / 141, menuBounds[3] * display.y / 39);
    const float scale = std::clamp(display.y / 1080.0f, 1.0f, 2.0f);
    return UiPoint(scale, scale);
}

static UiPoint FitScale(UiPoint scale, UiPoint logicalSize) {
    const UiPoint display = Ui::GetIO().DisplaySize;
    const float factor = std::min({scale.x, scale.y, (display.x - 16) / logicalSize.x, (display.y - 16) / logicalSize.y});
    return UiPoint(factor, factor);
}

static UiPoint MeterScale(UiPoint logicalSize) {
    const auto scale = GameScale();
    const float zoom = meterScalePercent / 100.0f;
    return FitScale(UiPoint(scale.x * zoom, scale.y * zoom), logicalSize);
}

static UiPoint At(UiPoint origin, UiPoint scale, float x, float y) {
    return UiPoint(origin.x + x * scale.x, origin.y + y * scale.y);
}

static void BodyText(UiDrawList* draw, const char* text, UiPoint position, UiPoint scale, UiColor color = BodyColor, float wrap = 0) {
    draw->AddText(valueFont, 14 * scale.y, UiPoint(position.x + scale.x * 0.6f, position.y + scale.y * 0.6f), UI_COLOR(0,0,0,220), text, nullptr, wrap);
    draw->AddText(valueFont, 14 * scale.y, position, color, text, nullptr, wrap);
}

static UiPoint MeterTextSize(const char* text,UiPoint scale,float wrap=0) {
    return meterFont->CalcTextSizeA(14*scale.y,FLT_MAX,wrap,text);
}

static void MeterText(UiDrawList* draw,const char* text,UiPoint position,UiPoint scale,UiColor color=BodyColor,float wrap=0) {
    draw->AddText(meterFont.get(),14*scale.y,UiPoint(std::round(position.x),std::round(position.y)),color,text,nullptr,wrap);
}

static void RightMeterText(UiDrawList* draw,const char* text,UiPoint right,UiPoint scale,UiColor color=BodyColor,float width=0) {
    const float actual=MeterTextSize(text,scale).x;
    if (width>0 && actual>width) { const float factor=width/actual; scale.x*=factor; scale.y*=factor; }
    MeterText(draw,text,UiPoint(right.x-MeterTextSize(text,scale).x,right.y),scale,color);
}

static std::string FitTextLine(UiFont& font,float size,const char* text,float width) {
    auto fits=[&](const char* value) { return font.CalcTextSizeA(size,FLT_MAX,0,value).x<=width; };
    std::string name(text);
    if (fits(text)) return name;
    while (!name.empty()) {
        size_t end=name.size()-1;
        while (end && (static_cast<unsigned char>(name[end])&0xc0)==0x80) --end;
        name.resize(end);
        if (fits((name+"...").c_str())) break;
    }
    return name+"...";
}

static std::string MeterName(const char* text,UiPoint scale,float width) {
    return FitTextLine(*meterFont,14*scale.y,text,width);
}

static void Heading(UiDrawList* draw, const char* text, UiPoint position, UiPoint scale, float width, float factor = 1) {
    const float textWidth = nativeSkin.TextWidth(text,1);
    if (textWidth > 0) factor = std::min(factor,width/textWidth);
    nativeSkin.Text(draw, text, position, UiPoint(width * scale.x, 24 * scale.y), UiPoint(scale.x * factor, scale.y * factor));
}

static bool HoverArea(UiPoint a, UiPoint size) {
    return Ui::IsWindowHovered(0) && Ui::IsMouseHoveringRect(a, UiPoint(a.x + size.x, a.y + size.y));
}

static void QueueHelp(const char* text, UiPoint right, UiPoint scale, float left, bool native = false) {
    help = {text, right, scale, left, native};
}
static void QueueButtonHelp(const char* text,UiPoint position,UiPoint size,UiPoint scale) {
    QueueHelp(text,position,scale,position.x,true);
    help.anchor=Rectangle(position,size); help.attached=true;
}

static void DrawHelp() {
    helpRect = {};
    if (help.text.empty()) return;
    const UiPoint display = Ui::GetIO().DisplaySize;
    const UiPoint scale = FitScale(help.scale, UiPoint(205, 300));
    const float padding = (help.native ? 11 : 24) * scale.x;
    const float textSize = help.native ? valueFont->SizeForEm(14 * scale.y) : 14 * scale.y;
    const float naturalWidth=valueFont->CalcTextSizeA(textSize,FLT_MAX,0,help.text.c_str()).x+padding*2;
    const float width=help.attached ? std::clamp(naturalWidth,84*scale.x,190*scale.x) : (help.native ? 190 : 205)*scale.x;
    const UiPoint extent = valueFont->CalcTextSizeA(textSize, FLT_MAX, width - padding * 2, help.text.c_str());
    const UiPoint size(width, extent.y + (help.native ? 12 : 36) * scale.y);
    UiPoint position = help.position;
    if (help.attached) {
        position.x=(help.anchor.left+help.anchor.right)*.5f-size.x*.5f;
        position.y=help.anchor.top-size.y-6*scale.y;
        if (position.y<8) position.y=help.anchor.bottom+6*scale.y;
    } else if (position.x + size.x > display.x - 8) position.x = help.otherEdge - size.x - 5 * scale.x;
    position.x = std::clamp(position.x, 8.0f, std::max(8.0f, display.x - size.x - 8));
    position.y = std::clamp(position.y, 8.0f, std::max(8.0f, display.y - size.y - 8));
    UiDrawList* draw = Ui::GetForegroundDrawList();
    if (help.native) {
        nativeSkin.Tooltip(draw, position, size, scale);
        if (help.attached) {
            const bool below=position.y>=help.anchor.bottom;
            if (below || position.y+size.y<=help.anchor.top) {
                const float tip=std::clamp((help.anchor.left+help.anchor.right)*.5f,position.x+10*scale.x,position.x+size.x-10*scale.x);
                const float edge=below ? position.y : position.y+size.y;
                const float point=below ? help.anchor.bottom+1.0f : help.anchor.top-1.0f;
                draw->AddLine({tip-5*scale.x,edge},{tip,point},UI_COLOR(112,82,34,255),std::max(1.0f,scale.y));
                draw->AddLine({tip,point},{tip+5*scale.x,edge},UI_COLOR(112,82,34,255),std::max(1.0f,scale.y));
            }
        }
        draw->AddText(valueFont,textSize,At(position,scale,11,6),UI_WHITE,help.text.c_str(),nullptr,width - padding * 2);
    } else {
        nativeSkin.Frame(draw, position, size, scale);
        BodyText(draw, help.text.c_str(), At(position, scale, 24, 18), scale, UI_WHITE, width - padding * 2);
    }
    helpRect = Rectangle(position, size);
}

static bool SkinControl(const char* id, const char* label, UiPoint position, UiPoint size, UiPoint textScale, RECT* bounds = nullptr) {
    Ui::SetCursorScreenPos(position);
    const bool clicked = Ui::InvisibleButton(id, size);
    if (bounds) *bounds = ItemRectangle();
    nativeSkin.ButtonScaled(Ui::GetWindowDrawList(), position, size, textScale, Ui::IsItemHovered(), Ui::IsItemActive(), label);
    return clicked;
}

static bool DrawSkinControl(const char* label, UiPoint position, UiPoint scale, RECT* bounds = nullptr) {
    return SkinControl(label, label, position, UiPoint(141 * scale.x, 39 * scale.y), scale, bounds);
}

static UiPoint MoveSurface(UiPoint size, UiPoint scale, float titleWidth, float titleHeight = 25, UiPoint inset = UiPoint(15,10)) {
    UiPoint position = Ui::GetWindowPos();
    Ui::SetCursorScreenPos(At(position, scale, inset.x, inset.y));
    Ui::InvisibleButton("##move", UiPoint(titleWidth * scale.x, titleHeight * scale.y));
    if (Ui::IsItemActive() && Ui::IsMouseDragging(0, 0)) {
        position.x += Ui::GetIO().MouseDelta.x;
        position.y += Ui::GetIO().MouseDelta.y;
    }
    const UiPoint display = Ui::GetIO().DisplaySize;
    position.x = std::clamp(position.x, 0.0f, std::max(0.0f, display.x - size.x));
    position.y = std::clamp(position.y, 0.0f, std::max(0.0f, display.y - size.y));
    Ui::SetWindowPos(position);
    return position;
}

static void ResizePanel(UiPoint origin,UiPoint size,UiPoint scale,unsigned rows,float rowHeight,float headerHeight,float footer,float rowExtra) {
    const UiPoint corner(std::max(8.0f,12*scale.x),std::max(8.0f,12*scale.y));
    const UiPoint edge(std::max(5.0f,7*scale.x),std::max(5.0f,7*scale.y));
    const UiInput& io = Ui::GetIO();
    if (panelResizing && resizeRows != rows) EndPanelResize();
    bool handleActive = false;
    HCURSOR cursor = nullptr;
    auto handle = [&](const char* id,UiPoint at,UiPoint extent,unsigned axes,RECT& bounds) {
        Ui::SetCursorScreenPos(at);
        Ui::InvisibleButton(id,extent);
        bounds = ItemRectangle();
        const bool hovered = Ui::IsItemHovered(), active = Ui::IsItemActive();
        const bool left = (axes & 4) != 0, top = (axes & 8) != 0;
        handleActive |= active;
        if (hovered && Ui::IsMouseDoubleClicked(0)) {
            panelWidth = 330;
            panelRowHeight = 25;
            panelSizeDirty = true;
            EndPanelResize();
        } else if (Ui::IsItemActivated()) {
            panelResizing = true;
            resizeAxes = axes;
            resizeRows = rows;
            resizeStartMouse = io.MousePos;
            resizeStartOrigin = origin;
            resizeStartSize = size;
            resizeStartRowHeight = rowHeight;
        }
        if (panelResizing && active && resizeAxes == axes) {
            const float roomX = left ? resizeStartOrigin.x+resizeStartSize.x : io.DisplaySize.x-resizeStartOrigin.x;
            const float roomY = top ? resizeStartOrigin.y+resizeStartSize.y : io.DisplaySize.y-resizeStartOrigin.y;
            const float widthLimit = std::max(240.0f,std::min(1200.0f,roomX/scale.x));
            const float rowLimit = std::max(18.0f,std::min(160.0f,(roomY/scale.y-headerHeight-footer)/rows-rowExtra));
            UiPoint nextPosition = resizeStartOrigin;
            if (axes & 1) {
                const float delta = (io.MousePos.x-resizeStartMouse.x)*(left ? -1.0f : 1.0f);
                const float next = std::clamp((resizeStartSize.x+delta)/scale.x,240.0f,widthLimit);
                if (panelWidth != next) { panelWidth = next; panelSizeDirty = true; }
                if (left) nextPosition.x += resizeStartSize.x-next*scale.x;
            }
            if (axes & 2) {
                const float delta = (io.MousePos.y-resizeStartMouse.y)*(top ? -1.0f : 1.0f);
                const float next = std::clamp(resizeStartRowHeight-rowExtra+delta/(scale.y*resizeRows),18.0f,rowLimit);
                if (panelRowHeight != next) { panelRowHeight = next; panelSizeDirty = true; }
                if (top) nextPosition.y += resizeStartSize.y-(headerHeight+(next+rowExtra)*rows+footer)*scale.y;
            }
            if (left || top) { panelNextPosition = nextPosition; panelPositionPending = true; }
        }
        if (hovered || active) {
            const unsigned dimensions = axes & 3;
            cursor = LoadCursorW(nullptr,dimensions == 1 ? IDC_SIZEWE : dimensions == 2 ? IDC_SIZENS : left == top ? IDC_SIZENWSE : IDC_SIZENESW);
            QueueHelp(dimensions == 1 ? "Drag to change width only. Double-click to restore the default size." : dimensions == 2 ? "Drag to change player bar height. The panel still follows party size. Double-click to restore the default size." : "Drag to change width and height independently. Text fits the player bars. Double-click to restore the default size.",UiPoint(origin.x+size.x+5*scale.x,at.y),scale,origin.x);
        }
    };
    RECT unused{};
    handle("##resize-top-left",origin,corner,15,unused);
    handle("##resize-top-right",UiPoint(origin.x+size.x-corner.x,origin.y),corner,11,unused);
    handle("##resize-bottom-left",UiPoint(origin.x,origin.y+size.y-corner.y),corner,7,unused);
    handle("##resize-panel",UiPoint(origin.x+size.x-corner.x,origin.y+size.y-corner.y),corner,3,panelResizeRect);
    handle("##resize-width",UiPoint(origin.x+size.x-edge.x,origin.y+corner.y),UiPoint(edge.x,size.y-2*corner.y),1,panelWidthRect);
    handle("##resize-left",UiPoint(origin.x,origin.y+corner.y),UiPoint(edge.x,size.y-2*corner.y),5,panelLeftRect);
    handle("##resize-height",UiPoint(origin.x+corner.x,origin.y+size.y-edge.y),UiPoint(size.x-2*corner.x,edge.y),2,panelHeightRect);
    handle("##resize-top",UiPoint(origin.x+corner.x,origin.y),UiPoint(size.x-2*corner.x,edge.y),10,panelTopRect);
    if (panelResizing && (!handleActive || !io.MouseDown[0])) EndPanelResize();
    if (cursor) {
        if (!panelCursor) previousCursor = GetCursor();
        panelCursor = cursor;
        SetCursor(cursor);
    } else RestoreResizeCursor();
}

static UiColor DamageColor(const char* type) {
    if (!std::strcmp(type,"Fire")) return UI_COLOR(255,169,104,255);
    if (!std::strcmp(type,"Ice")) return UI_COLOR(158,219,255,255);
    if (!std::strcmp(type,"Poison")) return UI_COLOR(173,227,123,255);
    if (!std::strcmp(type,"Shadow")) return UI_COLOR(209,176,255,255);
    if (!std::strcmp(type,"Divine")) return UI_COLOR(255,235,150,255);
    return BodyColor;
}

struct MeterDisplayRow {
    const PlayerRow* data;
    uint64_t pet;
    const char* owner;
};

static std::vector<MeterDisplayRow> DisplayRows(const MeterView& view) {
    std::vector<MeterDisplayRow> rows;
    rows.reserve(view.playerCount+view.petCount);
    for (unsigned i=0;i<view.playerCount;++i) {
        const auto& owner=view.players[i];
        rows.push_back({&owner,0,owner.name});
        for (unsigned j=0;j<view.petCount;++j) {
            const auto& pet=view.pets[j];
            if (pet.data.characterId==owner.characterId) rows.push_back({&pet.data,pet.key,owner.name});
        }
    }
    return rows;
}

static void SelectRow(const MeterDisplayRow& row) {
    detailSkill = 0;
    selectedCharacter=row.data->characterId;
    selectedPet=row.pet;
    detailByActor=direction!=0;
    detailActor=0;
    detailActorName.clear();
}

static void BackFromDetails() {
    if (detailSkill) { detailSkill = 0; return; }
    if (detailByActor || (!direction && detailActorName.empty())) { selectedCharacter = 0; selectedPet = 0; }
    detailByActor = true;
    detailActor = 0;
    detailActorName.clear();
}

static void CriticalRateText(char* text,size_t capacity,const char* label,uint32_t critical,uint32_t hits) {
    if (hits) std::snprintf(text,capacity,"%s: %u/%u (%.1f%%)",label,critical,hits,100.0*critical/hits);
    else std::snprintf(text,capacity,"%s: 0/0 (-)",label);
}

static void DrawDetails(const MeterView& view,const char* period=nullptr) {
    const PlayerRow* player = nullptr;
    if (selectedPet) {
        for (unsigned i=0;i<view.petCount;++i) if (view.pets[i].key==selectedPet && view.pets[i].data.characterId==selectedCharacter) player=&view.pets[i].data;
    } else {
        for (unsigned i=0;i<view.playerCount;++i) if (view.players[i].characterId==selectedCharacter) player=&view.players[i];
    }
    if (!player) { selectedCharacter = 0; selectedPet = 0; detailSkill = 0; return; }
    const UiPoint display = Ui::GetIO().DisplaySize;
    const float detailHeight = detailSkill ? 516.0f : 446.0f;
    const UiPoint scale = MeterScale(UiPoint(720,detailHeight));
    const UiPoint size(720 * scale.x, detailHeight * scale.y);
    Ui::SetNextWindowSize(size);
    Ui::SetNextWindowPos(UiPoint(display.x * 0.5f, display.y * 0.5f), Ui::FirstUse, UiPoint(0.5f,0.5f));
    bool back = false, close = false;
    const bool showView = !detailSkill && (detailByActor || (!direction && detailActorName.empty()));
    const bool showBack = !showView || historyOpen;
    detailBackRect = detailViewRect = {};
    if (Ui::Begin("Damage details", nullptr, SurfaceFlags | Ui::KeepInView | ((addonsOpen || reportOpen) ? Ui::NoInputs : 0))) {
        const UiPoint origin = MoveSurface(size, scale, showBack && showView ? 350.0f : 450.0f);
        detailsArea = Rectangle(origin, size);
        auto point = [origin,scale](float x, float y) { return At(origin,scale,x,y); };
        UiDrawList* draw = Ui::GetWindowDrawList();
        nativeSkin.Frame(draw, origin, size, scale);
        Heading(draw, direction ? "Damage Taken" : "Damage Done", point(23,17), scale, 350);
        if (showBack) {
            back = SkinControl("detail-back","Back",point(showView ? 372.0f : 472.0f,16),UiPoint((showView ? 90.0f : 142.0f) * scale.x,29.25f * scale.y),UiPoint(scale.x * 0.72f,scale.y * 0.72f),&detailBackRect);
            if (Ui::IsItemHovered()) QueueHelp(detailSkill ? "Returns to the skill list. Escape does the same." : showView ? "Returns to this dungeon's players. Escape does the same." : "Returns to the attacker or target list. Escape does the same.",point(725,10),scale,origin.x);
        }
        if (showView) {
            const bool showSkills = detailByActor;
            if (SkinControl("detail-view",showSkills ? "Skills" : "Targets",point(472,16),UiPoint(142 * scale.x,29.25f * scale.y),UiPoint(scale.x * 0.72f,scale.y * 0.72f),&detailViewRect)) { detailByActor=!detailByActor; detailActor=0; detailActorName.clear(); }
            if (Ui::IsItemHovered()) QueueHelp(showSkills ? "Shows skills across all attackers or targets in the selected view." : "Shows targets in the selected view. Click a target for its skill breakdown.",point(725,10),scale,origin.x);
        }
        close = SkinControl("close", "Close", point(624,16), UiPoint(72 * scale.x,29.25f * scale.y), UiPoint(scale.x * 0.75f,scale.y * 0.75f), &detailCloseRect);
        if (Ui::IsItemHovered()) QueueHelp("Closes this window and returns to the damage meter.",point(725,10),scale,origin.x);
        char summary[192];
        std::snprintf(summary,sizeof(summary),"%s  |  %s damage  |  %.0f DPS",player->name,FormatDamage(player->damage).c_str(),player->dps);
        MeterText(draw,summary,point(23,49),scale);
        std::snprintf(summary,sizeof(summary),"%s  |  %.1f seconds  |  %u hits",period ? period : mode ? "Overall" : "Current fight",view.duration,player->hits);
        MeterText(draw,summary,point(23,69),scale,MutedColor);
        const auto& crit = player->critical;
        const uint64_t samples = uint64_t(crit.weaponHits)+crit.magicHits+crit.otherHits;
        const bool ratesKnown = crit.known == player->hits && samples+crit.reflectedHits == crit.known;
        if (ratesKnown) {
            CriticalRateText(summary,sizeof(summary),"Critical hits",crit.total,static_cast<uint32_t>(samples));
            MeterText(draw,summary,point(23,89),scale,MutedColor);
            if (crit.otherHits) {
                CriticalRateText(summary,sizeof(summary),"Other",crit.total-crit.weapon-crit.magic,crit.otherHits);
                MeterText(draw,summary,point(370,89),scale,MutedColor);
            }
            CriticalRateText(summary,sizeof(summary),"Weapon",crit.weapon,crit.weaponHits);
            MeterText(draw,summary,point(23,109),scale,MutedColor);
            CriticalRateText(summary,sizeof(summary),"Magic",crit.magic,crit.magicHits);
            MeterText(draw,summary,point(370,109),scale,MutedColor);
        } else {
            if (crit.known == player->hits) std::snprintf(summary,sizeof(summary),"Critical hits: %u | Rates not recorded in this history",crit.total);
            else std::snprintf(summary,sizeof(summary),"Critical hits: not fully recorded");
            MeterText(draw,summary,point(23,89),scale,MutedColor);
        }
        if (HoverArea(point(23,86),UiPoint(670*scale.x,40*scale.y)))
            QueueHelp("Critical hits / damaging hits, per category. Reflection excluded. Other = unclassified. Damage components count separately.",point(725,89),scale,origin.x);
        if (detailSkill) {
            MeterDetailRow skill;
            if (MeterSkillDetail(view,*player,detailSkill,detailActor,detailActorName,skill)) {
                const auto& c = skill.critical;
                draw->AddRectFilled(point(15,135),point(705,179),UI_COLOR(60,38,8,195));
                Heading(draw,skill.name,point(23,143),scale,655,0.82f);
                std::snprintf(summary,sizeof(summary),"%s / %s",skill.component,skill.damageType);
                MeterText(draw,summary,point(23,188),scale,DamageColor(skill.damageType));
                std::snprintf(summary,sizeof(summary),"%s damage  |  %.0f DPS  |  %u hits",FormatDamage(skill.damage).c_str(),skill.dps,skill.hits);
                MeterText(draw,summary,point(23,214),scale);
                const uint64_t count = uint64_t(c.weaponHits)+c.magicHits+c.otherHits;
                if (c.known == skill.hits && count+c.reflectedHits == c.known) {
                    CriticalRateText(summary,sizeof(summary),"Critical hits",c.total,static_cast<uint32_t>(count));
                    MeterText(draw,summary,point(23,247),scale,GoldColor);
                    CriticalRateText(summary,sizeof(summary),"Weapon",c.weapon,c.weaponHits);
                    MeterText(draw,summary,point(23,282),scale);
                    CriticalRateText(summary,sizeof(summary),"Magic",c.magic,c.magicHits);
                    MeterText(draw,summary,point(370,282),scale);
                    CriticalRateText(summary,sizeof(summary),"Other",c.total-c.weapon-c.magic,c.otherHits);
                    MeterText(draw,summary,point(23,312),scale);
                    if (c.reflectedHits) {
                        std::snprintf(summary,sizeof(summary),"Reflection: %u hits (excluded)",c.reflectedHits);
                        MeterText(draw,summary,point(370,312),scale,MutedColor);
                    }
                } else MeterText(draw,"Critical hits: not recorded for this skill",point(23,247),scale,MutedColor);
                draw->AddRectFilled(point(15,337),point(705,364),UI_COLOR(60,38,8,195));
                Heading(draw,"Hit",point(23,342),scale,130,0.72f);
                const float valueColumns[] = {228,389,550};
                const char* valueLabels[] = {"Average","Lowest","Highest"};
                for (unsigned column=0;column<3;++column)
                    Heading(draw,valueLabels[column],point(valueColumns[column],342),scale,143,0.72f);
                const bool valuesKnown = uint64_t(skill.values.normal.hits)+skill.values.critical.hits == skill.hits;
                const HitValues combined = CombinedHitValues(skill.values);
                const char* labels[] = {"Damage Hit","Non-Crit","Crit"};
                const HitValues* groups[] = {&combined,&skill.values.normal,&skill.values.critical};
                for (unsigned row=0;row<3;++row) {
                    const float y = 372.0f+row*27.0f;
                    MeterText(draw,labels[row],point(23,y),scale,row ? MutedColor : GoldColor);
                    for (unsigned column=0;column<3;++column) {
                        const auto& values = *groups[row];
                        if (!valuesKnown) std::snprintf(summary,sizeof(summary),"Not recorded");
                        else if (!values.hits) std::snprintf(summary,sizeof(summary),"-");
                        else {
                            const double value = column == 0 ? static_cast<double>(values.amount)/values.hits : column == 1 ? values.lowest : values.highest;
                            std::snprintf(summary,sizeof(summary),"%.2f",value/256.0);
                        }
                        MeterText(draw,summary,point(valueColumns[column],y),scale);
                    }
                }
                if (HoverArea(point(23,369),UiPoint(175*scale.x,25*scale.y)))
                    QueueHelp("All recorded hits, including non-critical and critical hits. Average uses total damage divided by total hits.",point(725,372),scale,origin.x);
            } else MeterText(draw,"No damage recorded for this skill in the selected fight.",point(23,188),scale,MutedColor);
        } else {
        draw->AddRectFilled(point(15,135),point(705,162),UI_COLOR(60,38,8,195));
        const float columns[] = {23,232,376,465,545,626};
        const char* headers[] = {detailByActor ? (direction ? "Attacker" : "Target") : "Attack / Skill",detailByActor ? "Source" : "Component","Type","Damage","DPS","Share"};
        for (unsigned i=0;i<6;++i) Heading(draw,headers[i],point(columns[i],141),scale,100,0.72f);
        Ui::SetCursorScreenPos(point(17,163));
        if (Ui::BeginChild("damage-sources",UiPoint(686 * scale.x,223 * scale.y),0,0 | ((addonsOpen || reportOpen) ? Ui::NoInputs : 0))) {
            if (cachedDetailRevision!=detailRevision || cachedDetailPlayer!=player || cachedDetailView!=&view || cachedDetailActors!=detailByActor || cachedDetailActor!=detailActor || cachedDetailName!=detailActorName || cachedDetailScale.x!=scale.x || cachedDetailScale.y!=scale.y) {
                MeterDetailRows(view,*player,detailByActor,detailActor,detailActorName,detailRows);
                detailHasLimit=std::any_of(detailRows.begin(),detailRows.end(),[](const auto& row) { return row.limited; });
                detailOffsets.clear(); detailOffsets.push_back(0);
                for (const auto& entry:detailRows) {
                    const float textHeight=std::max(MeterTextSize(entry.name,scale,194*scale.x).y,MeterTextSize(entry.component,scale,134*scale.x).y);
                    detailOffsets.push_back(detailOffsets.back()+std::max(25*scale.y,textHeight+9*scale.y));
                }
                cachedDetailRevision=detailRevision; cachedDetailPlayer=player; cachedDetailView=&view; cachedDetailActors=detailByActor;
                cachedDetailActor=detailActor; cachedDetailName=detailActorName; cachedDetailScale=scale;
            }
            const auto& rows=detailRows;
            const UiPoint listStart=Ui::GetCursorScreenPos(),clipTop=Ui::GetWindowPos(),clipSize=Ui::GetWindowSize();
            size_t first=static_cast<size_t>(std::upper_bound(detailOffsets.begin(),detailOffsets.end(),clipTop.y-listStart.y)-detailOffsets.begin());
            if (first) --first;
            first=std::min(first,rows.size());
            size_t last=static_cast<size_t>(std::lower_bound(detailOffsets.begin(),detailOffsets.end(),clipTop.y+clipSize.y-listStart.y)-detailOffsets.begin());
            last=std::min(last,rows.size());
            Ui::Dummy(UiPoint(0,detailOffsets[first]));
            for (size_t i=first;i<last;++i) {
                const MeterDetailRow& skill = rows[i];
                const float height=detailOffsets[i+1]-detailOffsets[i];
                const UiPoint row = Ui::GetCursorScreenPos();
                Ui::PushID(static_cast<int>(i));
                if (Ui::InvisibleButton("source",UiPoint(673 * scale.x,height)) && !skill.limited) {
                    if (detailByActor) { detailByActor=false; detailActor=skill.counterpartId; detailActorName=skill.counterpart; }
                    else detailSkill=skill.key;
                }
                UiDrawList* list = Ui::GetWindowDrawList();
                const bool hovered = Ui::IsItemHovered();
                const float fraction = player->damage > 0 ? static_cast<float>(std::min(1.0,skill.damage / player->damage)) : 0;
                nativeSkin.Row(list,row,UiPoint(673*scale.x,height-scale.y),scale,fraction,hovered);
                MeterText(list,skill.name,UiPoint(origin.x+25 * scale.x,row.y+5 * scale.y),scale,BodyColor,192 * scale.x);
                MeterText(list,skill.component,UiPoint(origin.x+232 * scale.x,row.y+5 * scale.y),scale,MutedColor,134 * scale.x);
                MeterText(list,skill.damageType,UiPoint(origin.x+376 * scale.x,row.y+5 * scale.y),scale,DamageColor(skill.damageType));
                char number[64];
                RightMeterText(list,FormatDamage(skill.damage).c_str(),UiPoint(origin.x+530 * scale.x,row.y+5 * scale.y),scale,BodyColor,76*scale.x);
                std::snprintf(number,sizeof(number),"%.0f",skill.dps);
                RightMeterText(list,number,UiPoint(origin.x+607 * scale.x,row.y+5 * scale.y),scale,BodyColor,68*scale.x);
                std::snprintf(number,sizeof(number),"%.1f%%",100 * fraction);
                RightMeterText(list,number,UiPoint(origin.x+681 * scale.x,row.y+5 * scale.y),scale,GoldColor,65*scale.x);
                if (hovered) {
                    char description[512];
                    const char* identity = skill.limited ? "The detail capacity was reached. Total damage and hits are preserved; these individual sources were not recorded.\n" : !std::strcmp(skill.name,"Other effects") ? "This is a combined row from older history. Its original skill breakdown was not recorded.\n" : !std::strcmp(skill.name,"Additional damage") ? "No named skill is attached to this damage event. It is not classified as a melee/ranged weapon hit or reflection; the exact item or effect is unknown.\n" : "";
                    char critical[160]{};
                    const auto& c = skill.critical;
                    const uint64_t count = uint64_t(c.weaponHits)+c.magicHits+c.otherHits;
                    if (!detailByActor && !skill.limited) {
                        if (c.known == skill.hits && count+c.reflectedHits == c.known)
                            CriticalRateText(critical,sizeof(critical),"Critical hits",c.total,static_cast<uint32_t>(count));
                        else std::snprintf(critical,sizeof(critical),"Critical hits: not recorded");
                    }
                    std::snprintf(description,sizeof(description),"%s\n%s / %s\n%u hits, %s damage.\n%s%s%s%s",skill.name,skill.component,skill.damageType,skill.hits,FormatDamage(skill.damage).c_str(),identity,critical,critical[0] ? "\n" : "",skill.limited ? "" : detailByActor ? "Click for skills." : "Click for hit details.");
                    QueueHelp(description,UiPoint(origin.x+size.x+5 * scale.x,row.y),scale,origin.x);
                }
                Ui::PopID();
            }
            Ui::Dummy(UiPoint(0,detailOffsets.back()-detailOffsets[last]));
            if (rows.empty()) BodyText(Ui::GetWindowDrawList(),"No damage recorded in this view.",Ui::GetCursorScreenPos(),scale,MutedColor);
        }
        Ui::EndChild();
        }
        draw->AddLine(point(23,390),point(694,390),UI_COLOR(109,79,33,200),scale.y);
        draw->PushClipRect(point(23,detailHeight-47),point(697,detailHeight-18));
        BodyText(draw,detailHasLimit ? "Detail limit reached; total damage is preserved" : detailActorName.empty() ? (selectedPet ? "Pet damage received, grouped across all summons of this type" : "Effective HP damage observed by this client") : detailActorName.c_str(),point(23,detailHeight-47),scale,detailHasLimit ? GoldColor : MutedColor,674*scale.x);
        draw->PopClipRect();
        if (HoverArea(point(23,391),UiPoint(570 * scale.x,20 * scale.y)))
            QueueHelp("Counts actual HP removed, capped at the target's remaining HP. Only combat simulated by this client is visible. Distant party damage and pet ownership may be unavailable.",point(725,320),scale,origin.x);
        if (!addonsOpen && !reportOpen) RegisterHitArea();
    }
    Ui::End();
    if (close) { detailSkill = 0; selectedCharacter = 0; selectedPet = 0; historyOpen = false; historySelected = 0; detailActor = 0; detailActorName.clear(); detailByActor = true; }
    else if (back) BackFromDetails();
}

static void DrawPanelActions(UiPoint origin,UiPoint scale,float width,unsigned columns,bool showAccuracy) {
    auto* draw = Ui::GetWindowDrawList();
    const float contentWidth = width-30;
    const float buttonWidth = (contentWidth-4*(columns-1))/columns;
    const float height = (4/columns)*30.0f+4;
    panelOptionsArea = Rectangle(At(origin,scale,15,60),UiPoint(contentWidth*scale.x,height*scale.y));
    draw->AddLine(At(origin,scale,15,58),At(origin,scale,width-15,58),UI_COLOR(125,92,47,200),std::max(1.0f,scale.y));
    const UiPoint textScale(scale.x*0.62f,scale.y*0.62f);
    Ui::PushID("options");
    auto option = [&](const char* label,unsigned index,RECT& bounds,const char* description) {
        const UiPoint at = At(origin,scale,15+(index%columns)*(buttonWidth+4),60+(index/columns)*30.0f);
        const bool clicked = SkinControl(label,label,at,UiPoint(buttonWidth*scale.x,27*scale.y),textScale,&bounds);
        if (Ui::IsItemHovered()) QueueHelp(description,UiPoint(origin.x+(width+5)*scale.x,at.y),scale,origin.x);
        if (clicked) { panelOptionsOpen=false; help.text.clear(); }
        return clicked;
    };
    if (option("History",0,historyButtonRect,"Last 20 dungeon runs, including the current run. Floors and town visits stay together. Click a run for players and skills.")) { historyOpen=true; historySelected=0; selectedCharacter=0; selectedPet=0; }
    if (option("Report",1,reportButtonRect,"Choose Current, Overall or a saved dungeon and Damage Done or Taken before sending a preview to party chat /g.")) OpenReport();
    const char* resetHelp = showAccuracy ? "Clears Current and Overall accuracy counts for your character." :
        "Immediately clears Current and Overall damage totals for all displayed players.";
    if (option("Reset",2,panelResetRect,resetHelp)) InterlockedOr(&actions,showAccuracy ? MeterResetAccuracy : 1);
    if (option("Hide",3,panelHideRect,"Hides this panel. Measurement continues while enabled. Use your Show / hide shortcut or ESC > Addons > Damage Meter to show it again.")) { visible=false; selectedCharacter=0; selectedPet=0; SavePreferences(); }
    Ui::PopID();
}

static void DrawWellTimer() {
    wellTimerArea = {};
    if (!addonRegistry.WishingWell() || !wellOptions.timerVisible || !nativeSkin.Ready()) return;
    const auto display = Ui::GetIO().DisplaySize;
    const auto scale = FitScale(GameScale(),UiPoint(116,36));
    const UiPoint size(116*scale.x,36*scale.y);
    const bool blocked = addonsOpen || reportOpen || historyOpen || (visible && selectedCharacter);
    Ui::SetNextWindowPos(UiPoint(16*scale.x,display.y*.55f),Ui::FirstUse);
    Ui::SetNextWindowSize(size);
    if (Ui::Begin("##WishingWellTimer",nullptr,SurfaceFlags | Ui::KeepInView | (blocked ? Ui::NoInputs : 0))) {
        const auto origin = MoveSurface(size,scale,116,36,UiPoint(0,0));
        auto* draw = Ui::GetWindowDrawList();
        nativeSkin.Row(draw,origin,size,scale,0,false);
        nativeSkin.WellIcon(draw,graphics,UiPoint(origin.x+6*scale.x,origin.y+5*scale.y),UiPoint(26*scale.x,26*scale.y),wellState.known && wellState.remaining==0);
        draw->AddLine(UiPoint(origin.x+38*scale.x,origin.y+8*scale.y),UiPoint(origin.x+38*scale.x,origin.y+28*scale.y),UI_COLOR(125,98,52,135),scale.x);
        const auto label = WellTimerText(wellState,true);
        const auto extent = MeterTextSize(label.c_str(),scale);
        MeterText(draw,label.c_str(),UiPoint(origin.x+44*scale.x+(66*scale.x-extent.x)/2,origin.y+(size.y-extent.y)/2),scale,wellState.known || wellState.remaining ? BodyColor : MutedColor);
        wellTimerArea = Rectangle(origin,size);
        if (!blocked) RegisterHitArea();
    }
    Ui::End();
}

static void DrawAccuracyRows(const std::array<AccuracyCounts,2>& counts,UiPoint origin,UiPoint scale,UiPoint textScale,
                             float barWidth,float rowHeight,bool available,float panelLeft,float helpRight) {
    static const char* labels[] = {"Melee","Ranged"};
    for (unsigned index=0;index<counts.size();++index) {
        const auto& row = counts[index];
        const auto position = At(origin,scale,0,index*rowHeight);
        const UiPoint size(barWidth*scale.x,(rowHeight-2)*scale.y);
        const bool hovered = available && HoverArea(position,size);
        auto* draw = Ui::GetWindowDrawList();
        nativeSkin.Row(draw,position,size,scale,available ? static_cast<float>(row.Rate()) : 0.0f,hovered);
        const float inset = 10*scale.x, gap = 2*scale.y;
        const float innerHeight = size.y-10*scale.y;
        const float lineHeight = std::min(14*textScale.y,available ? (innerHeight-gap)*0.5f : innerHeight);
        const UiPoint lineScale(lineHeight/14,lineHeight/14);
        char summary[80]{};
        float summaryScale = 0.0f;
        float summaryWidth = 0.0f;
        if (available) {
            std::snprintf(summary,sizeof(summary),"%u %s  /  %u %s  /  %u %s",
                row.hits,row.hits==1 ? "hit" : "hits",row.misses,row.misses==1 ? "miss" : "misses",row.blocks,row.blocks==1 ? "block" : "blocks");
            const float width = valueFont->CalcTextSizeA(lineHeight,FLT_MAX,0,summary).x;
            summaryScale = std::min(0.96f,(size.x-2*inset)/width);
            summaryWidth = width*summaryScale;
        }
        const float textHeight = lineHeight+(available ? gap+lineHeight*summaryScale : 0);
        const float top = position.y+(size.y-textHeight)*0.5f;
        BodyText(draw,labels[index],UiPoint(position.x+inset,top),lineScale,GoldColor);
        const float right = position.x+size.x-inset;
        if (available && row.Attempts()) {
            char percent[24];
            std::snprintf(percent,sizeof(percent),"%.1f%%",100*row.Rate());
            const float width = valueFont->CalcTextSizeA(lineHeight,FLT_MAX,0,percent).x;
            BodyText(draw,percent,UiPoint(right-width,top),lineScale);
        } else {
            const float center = top+lineHeight*0.5f;
            draw->AddLine(UiPoint(right-11*lineScale.x,center),UiPoint(right,center),MutedColor,std::max(1.0f,lineScale.y));
        }
        if (available) {
            const UiPoint center(position.x+(size.x-summaryWidth)*0.5f,top+lineHeight+gap);
            BodyText(draw,summary,center,UiPoint(lineScale.x*summaryScale,lineScale.y*summaryScale));
        }
        if (hovered) QueueHelp("Counts your weapon attacks and weapon skills that roll for accuracy. Blocks passed the accuracy roll. Compare the same enemy type and skill when testing Attack Rating.",
            UiPoint(helpRight,position.y),scale,panelLeft);
    }
}

static void DrawPanel() {
    panelOptionsArea = {};
    if (!addonRegistry.Damage() || !nativeSkin.Ready() || historyOpen) { panelOptionsOpen=false; return; }
    if (addonsOpen || reportOpen) panelOptionsOpen=false;
    const bool optionsExpanded = panelOptionsOpen;
    const bool showAccuracy = accuracyView;
    const auto& accuracy = mode ? packet.accuracy.overall : packet.accuracy.current;
    const MeterView& view = packet.views[mode+direction*2];
    const UiPoint display = Ui::GetIO().DisplaySize;
    const char* status = showAccuracy && !packet.accuracy.available ? "Accuracy unavailable" :
        packet.status[0] ? packet.status : panelSizeSaveFailed ? "Panel size could not be saved." :
        !measurementEnabled ? "Measurement paused" : WindowsCompat::Milliseconds() - lastUpdate > 3000 ? "Waiting for combat data" : "";
    const UiPoint scale = MeterScale(UiPoint(330,300));
    const auto entries = showAccuracy ? std::vector<MeterDisplayRow>{} : DisplayRows(view);
    const unsigned rows = showAccuracy ? static_cast<unsigned>(accuracy.size()) :
        std::max(1u,std::min(12u,static_cast<unsigned>(entries.size())));
    const float footer = status[0] ? 36.0f : 18.0f;
    const float width = std::min(panelWidth,(display.x-8)/scale.x);
    const float contentWidth = width-30;
    const unsigned optionColumns = contentWidth >= 250 ? 4u : 2u;
    const float headerHeight = 60+(optionsExpanded ? (4/optionColumns)*30.0f+4 : 0);
    const float rowExtra = showAccuracy ? 15.0f : 0.0f;
    const float rowHeight = std::min(panelRowHeight+rowExtra,((display.y-8)/scale.y-headerHeight-footer)/rows);
    const float textFactor = std::clamp(showAccuracy ? rowHeight/40.0f : std::min(rowHeight/25,contentWidth/300),0.72f,2.0f);
    const UiPoint textScale(scale.x*textFactor,scale.y*textFactor);
    const UiPoint size(width*scale.x,(headerHeight+rows*rowHeight+footer)*scale.y);
    if (panelPositionPending) { Ui::SetNextWindowPos(panelNextPosition); panelPositionPending=false; }
    else Ui::SetNextWindowPos(UiPoint(display.x-16*scale.x,display.y-155*scale.y),Ui::FirstUse,UiPoint(1,1));
    Ui::SetNextWindowSize(size);
    if (Ui::Begin(packet.flags & 1 ? "Damage meter [DEMO]" : "Damage meter",nullptr,SurfaceFlags | Ui::KeepInView | ((addonsOpen || reportOpen) ? Ui::NoInputs : 0))) {
        const UiPoint origin = MoveSurface(size,scale,width-30,18);
        panelArea = Rectangle(origin,size);
        UiDrawList* draw = Ui::GetWindowDrawList();
        auto point = [origin,scale](float x,float y) { return At(origin,scale,x,y); };
        nativeSkin.Frame(draw,origin,size,scale);
        Heading(draw,"Damage Meter",point(19,9),scale,128,0.62f);
        char summary[48]{};
        if (showAccuracy) {
            if (packet.accuracy.available) {
                const auto rolls = accuracy[0].Attempts()+accuracy[1].Attempts();
                std::snprintf(summary,sizeof(summary),"%llu %s",static_cast<unsigned long long>(rolls),rolls==1 ? "roll" : "rolls");
            }
        } else std::snprintf(summary,sizeof(summary),"%.1f s",view.duration);
        RightMeterText(draw,summary,point(width-19,showAccuracy ? 9.0f : 13.0f),UiPoint(scale.x*0.85f,scale.y*0.85f),MutedColor,(width-158)*scale.x);
        const float controlFactor = 0.64f*std::min(1.0f,contentWidth/300);
        const UiPoint compact(scale.x*controlFactor,scale.y*controlFactor);
        const float modeWidth = (contentWidth-8)*0.26f, directionWidth = (contentWidth-8)*0.46f;
        if (SkinControl("view",mode ? "Overall" : "Current",point(15,31),UiPoint(modeWidth*scale.x,25*scale.y),compact,&panelModeRect)) { mode ^= 1; SavePreferences(); }
        if (Ui::IsItemHovered()) QueueHelp(showAccuracy ?
            "Current keeps your last group of attacks. The next roll after 10 seconds starts a new group. Overall counts all your rolls since reset." :
            "Current starts when anyone in the party deals or takes damage. Done and Taken share the same fight, ending after 10 seconds without either type of hit. Timeout waiting is excluded from DPS. Overall excludes idle gaps.",point(width+5,31),scale,origin.x);
        if (SkinControl("direction",showAccuracy ? "Accuracy" : direction ? "Damage Taken" : "Damage Done",
                        point(19+modeWidth,31),UiPoint(directionWidth*scale.x,25*scale.y),compact,&panelDirectionRect)) {
            if (showAccuracy) { accuracyView=false; direction=0; }
            else if (direction) accuracyView=true;
            else direction=1;
            selectedCharacter=0; selectedPet=0; detailActorName.clear(); detailByActor=true;
            EndPanelResize();
            SavePreferences();
        }
        if (Ui::IsItemHovered()) QueueHelp(showAccuracy ?
            "Accuracy shows your successful rolls, including blocks. Click to switch to Damage Done." :
            "Damage Done includes attacks by you and your pets. Damage Taken shows your HP loss and separate bars for your pets. Click to cycle Damage Done, Damage Taken and Accuracy.",point(width+5,31),scale,origin.x);
        if (SkinControl("options","Menu",point(23+modeWidth+directionWidth,31),UiPoint((contentWidth-modeWidth-directionWidth-8)*scale.x,25*scale.y),compact,&panelOptionsRect)) panelOptionsOpen = !panelOptionsOpen;
        if (Ui::IsItemHovered() && !panelOptionsOpen) QueueHelp("Expand the action bar for history, party report, reset and hide.",point(width+5,31),scale,origin.x);
        if (optionsExpanded) DrawPanelActions(origin,scale,width,optionColumns,showAccuracy);
        double highest=1;
        for (const auto& entry:entries) highest=std::max(highest,entry.data->damage);
        const float barWidth=contentWidth-(entries.size()>rows ? 12.0f : 0.0f);
        const float innerWidth=barWidth-16;
        const float damageWidth=innerWidth*0.28f,dpsWidth=innerWidth*0.32f;
        const float nameWidth=innerWidth-damageWidth-dpsWidth-16;
        const float textY=(rowHeight-2-MeterTextSize("Max",textScale).y/scale.y)*0.5f;
        Ui::SetCursorScreenPos(point(15,headerHeight));
        if (showAccuracy) {
            DrawAccuracyRows(accuracy,point(15,headerHeight),scale,textScale,barWidth,rowHeight,packet.accuracy.available,origin.x,point(width+5,0).x);
        } else {
            if (Ui::BeginChild("meter-bars",UiPoint(contentWidth*scale.x,rows*rowHeight*scale.y))) {
                for (unsigned i=0;i<entries.size();++i) {
                    const auto& entry=entries[i];
                    const PlayerRow& row=*entry.data;
                    const UiPoint position=Ui::GetCursorScreenPos();
                    const UiPoint rowSize(barWidth*scale.x,(rowHeight-2)*scale.y);
                    Ui::PushID(static_cast<int>(row.characterId));
                    Ui::PushID(std::to_string(entry.pet).c_str());
                    if (Ui::InvisibleButton("player",UiPoint(rowSize.x,rowHeight*scale.y))) SelectRow(entry);
                    if (!i) firstRowRect=ItemRectangle();
                    const bool hovered=Ui::IsItemHovered();
                    auto* list=Ui::GetWindowDrawList();
                    nativeSkin.Row(list,position,rowSize,scale,static_cast<float>(row.damage/highest),hovered);
                    const float indent=entry.pet ? 8.0f : 0.0f;
                    const std::string name=MeterName(row.name,textScale,(nameWidth-indent)*scale.x);
                    list->PushClipRect(At(position,scale,5,2),At(position,scale,barWidth-5,rowHeight-4));
                    MeterText(list,name.c_str(),At(position,scale,8+indent,textY),textScale,entry.pet ? BodyColor : GoldColor);
                    char number[64];
                    RightMeterText(list,FormatDamage(row.damage,1).c_str(),At(position,scale,barWidth-16-dpsWidth,textY),textScale,BodyColor,damageWidth*scale.x);
                    std::snprintf(number,sizeof(number),"%.0f DPS",row.dps);
                    RightMeterText(list,number,At(position,scale,barWidth-8,textY),textScale,BodyColor,dpsWidth*scale.x);
                    list->PopClipRect();
                    if (hovered) {
                        char description[384];
                        std::snprintf(description,sizeof(description),"%s%s%s\n%s damage, %.0f DPS, %u hits.\n%sClick for skills, damage components and their share of total damage.",row.name,entry.pet ? " | Owner: " : "",entry.pet ? entry.owner : "",FormatDamage(row.damage).c_str(),row.dps,row.hits,entry.pet ? "Damage received by all summons of this type, including respawns. Excluded from the owner's Damage Taken.\n" : "");
                        QueueHelp(description,UiPoint(origin.x+size.x+5*scale.x,position.y),scale,origin.x);
                    }
                    Ui::PopID();
                    Ui::PopID();
                }
                if (entries.empty()) {
                    const auto waiting=MeterName("Waiting for character / party",textScale,(contentWidth-16)*scale.x);
                    MeterText(Ui::GetWindowDrawList(),waiting.c_str(),point(23,headerHeight+textY),textScale,MutedColor);
                }
            }
            Ui::EndChild();
        }
        if (status[0]) {
            const auto label = MeterName(status,scale,contentWidth*scale.x);
            MeterText(draw,label.c_str(),point(15,headerHeight+3+rows*rowHeight),scale,MutedColor);
            if (HoverArea(point(15,headerHeight+rows*rowHeight),UiPoint(contentWidth*scale.x,18*scale.y))) QueueHelp(status,point(width+5,headerHeight+rows*rowHeight),scale,origin.x);
        }
        ResizePanel(origin,size,scale,rows,rowHeight,headerHeight,footer,rowExtra);
        if (!addonsOpen && !reportOpen) RegisterHitArea();
    }
    Ui::End();
    if (!showAccuracy && selectedCharacter && !historyOpen) DrawDetails(view);
}

static void DrawHistory() {
    if (!historyOpen || addonsOpen || reportOpen || !nativeSkin.Ready()) return;
    const DungeonRecord* record=nullptr;
    for (const auto& entry:historyData.records) if (entry->id==historySelected) record=entry.get();
    if (!record) { historySelected=0; selectedCharacter=0; selectedPet=0; }
    if (record && selectedCharacter) { DrawDetails(direction ? record->taken : record->view,"Dungeon run"); return; }
    const UiPoint scale=MeterScale(UiPoint(700,456));
    const UiPoint size(700*scale.x,456*scale.y),display=Ui::GetIO().DisplaySize;
    Ui::SetNextWindowSize(size);
    Ui::SetNextWindowPos(UiPoint((display.x-size.x)*0.5f,(display.y-size.y)*0.5f));
    bool back=false;
    if (Ui::Begin("##DungeonHistory",nullptr,SurfaceFlags | Ui::NoSavedSettings)) {
        const UiPoint origin=Ui::GetWindowPos();
        auto point=[origin,scale](float x,float y) { return At(origin,scale,x,y); };
        auto* draw=Ui::GetWindowDrawList();
        historyArea=Rectangle(origin,size);
        nativeSkin.Frame(draw,origin,size,scale);
        Heading(draw,"Dungeon History",point(24,17),scale,470);
        back=SkinControl("history-back",record ? "Back" : "Close",point(598,16),UiPoint(78*scale.x,29*scale.y),UiPoint(scale.x*.75f,scale.y*.75f),&historyBackRect);
        if (!record) {
            BodyText(draw,"Last 20 runs. Select a dungeon for players and skill details.",point(24,49),scale,MutedColor);
            Ui::SetCursorScreenPos(point(20,79));
            if (Ui::BeginChild("runs",UiPoint(660*scale.x,319*scale.y),0,0)) {
                unsigned i=0;
                for (const auto& item:historyData.records) {
                    const auto& entry=*item;
                    const UiPoint row=Ui::GetCursorScreenPos();
                    Ui::PushID(static_cast<int>(entry.id));
                    if (Ui::InvisibleButton("run",UiPoint(644*scale.x,48*scale.y))) historySelected=entry.id;
                    if (!i++) historyFirstRect=ItemRectangle();
                    auto* list=Ui::GetWindowDrawList();
                    nativeSkin.Row(list,row,UiPoint(644*scale.x,46*scale.y),scale,0,Ui::IsItemHovered());
                    MeterText(list,entry.title,At(row,scale,8,5),scale,GoldColor,450*scale.x);
                    std::tm time{}; const std::time_t stamp=static_cast<std::time_t>(entry.started); localtime_s(&time,&stamp);
                    char date[48]{}; std::strftime(date,sizeof(date),"%d.%m. %H:%M",&time);
                    RightMeterText(list,date,At(row,scale,636,5),scale,MutedColor);
                    char summary[160];
                    std::snprintf(summary,sizeof(summary),"%s%s | %.1f combat s | %u players",entry.ending,(entry.flags&2)?" (partial)":"",entry.view.duration,entry.view.playerCount);
                    MeterText(list,summary,At(row,scale,8,26),scale,BodyColor);
                    Ui::PopID();
                }
                if (historyData.records.empty()) BodyText(Ui::GetWindowDrawList(),"History starts with your first recorded dungeon combat.",Ui::GetCursorScreenPos(),scale,MutedColor);
            }
            Ui::EndChild();
        } else {
            const auto& runView=direction ? record->taken : record->view;
            BodyText(draw,record->title,point(24,51),scale,GoldColor,630*scale.x);
            char summary[192];
            std::snprintf(summary,sizeof(summary),"%s%s | %.1f combat s | %lld elapsed s",record->ending,(record->flags&2)?" (partial)":"",record->view.duration,static_cast<long long>(record->ended-record->started));
            BodyText(draw,summary,point(24,89),scale,MutedColor,645*scale.x);
            if (SkinControl("history-direction",direction ? "Damage Taken" : "Damage Done",point(470,110),UiPoint(180*scale.x,25*scale.y),UiPoint(scale.x*.65f,scale.y*.65f))) { direction^=1; SavePreferences(); }
            if (direction && !runView.playerCount) BodyText(draw,"Damage Taken was not recorded in this older run.",point(24,147),scale,MutedColor);
            const auto entries=DisplayRows(runView);
            double highest=1;
            for (const auto& entry:entries) highest=std::max(highest,entry.data->damage);
            Ui::SetCursorScreenPos(point(24,135));
            if (Ui::BeginChild("history-players",UiPoint(650*scale.x,202*scale.y))) {
                for (unsigned i=0;i<entries.size();++i) {
                    const auto& entry=entries[i];
                    const auto& player=*entry.data;
                    const UiPoint row=Ui::GetCursorScreenPos();
                    Ui::PushID(static_cast<int>(player.characterId));
                    Ui::PushID(std::to_string(entry.pet).c_str());
                    if (Ui::InvisibleButton("history-player",UiPoint(638*scale.x,35*scale.y))) SelectRow(entry);
                    if (!i) historyPlayerRect=ItemRectangle();
                    auto* list=Ui::GetWindowDrawList();
                    const bool hovered=Ui::IsItemHovered();
                    nativeSkin.Row(list,row,UiPoint(638*scale.x,32*scale.y),scale,static_cast<float>(player.damage/highest),hovered);
                    const auto name=MeterName(player.name,scale,280*scale.x);
                    MeterText(list,name.c_str(),At(row,scale,entry.pet ? 16.0f : 8.0f,9),scale,entry.pet ? BodyColor : GoldColor);
                    char number[96]; std::snprintf(number,sizeof(number),"%s damage | %.0f DPS",FormatDamage(player.damage).c_str(),player.dps);
                    RightMeterText(list,number,At(row,scale,628,9),scale,BodyColor,315*scale.x);
                    if (hovered && entry.pet) {
                        char description[256];
                        std::snprintf(description,sizeof(description),"%s | Owner: %s\nDamage received by all summons of this type, including respawns. Excluded from the owner's Damage Taken.",player.name,entry.owner);
                        QueueHelp(description,UiPoint(origin.x+size.x+5*scale.x,row.y),scale,origin.x);
                    }
                    Ui::PopID();
                    Ui::PopID();
                }
            }
            Ui::EndChild();
            if (DrawSkinControl("Report",point(record->flags&1 ? 365.f : 279.5f,347),scale,&historyReportRect)) OpenReport(record->id);
            if (record->flags&1) {
                if (DrawSkinControl("Finish run",point(180,347),scale,&historyFinishRect)) { InterlockedOr(&actions,2); historySelected=0; selectedCharacter=0; selectedPet=0; }
                if (Ui::IsItemHovered()) QueueHelp("Archives this run manually. Use after resetting an instance when no new floor seed has been observed yet. Does not reset the game or erase history.",point(705,300),scale,origin.x);
            }
        }
        BodyText(draw,historyData.status[0]?historyData.status:"DPS uses combat time. Only damage observed by this client is recorded.",point(24,411),scale,MutedColor,650*scale.x);
        RegisterHitArea();
    }
    Ui::End();
    if (back) { if (historySelected) historySelected=0; else historyOpen=false; selectedCharacter=0; selectedPet=0; }
}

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

static MoveRect EditorMoveRect(unsigned panel) {
    auto rect = moveFrame.natural[panel].Valid() ? moveFrame.natural[panel] : moveFrame.panels[panel];
    const float width = logicalUiSize.x, height = logicalUiSize.y;
    if (!rect.Valid()) {
        const std::array<MoveRect,MovePanelCount> fallback = {{{12,12,195,63},{8,98,150,120},{width*0.5f-70,14,140,25},{5,height-300,390,210},{width-208,8,200,200},{209,11,480,76}}};
        rect = fallback[panel];
    }
    return draftMoveOptions.enabled ? ResolveMoveRect(panel,draftMoveOptions.panels[panel],rect,width,height) : rect;
}

static void DrawMoveOutline(UiDrawList* draw,UiPoint origin,UiPoint size,float scale,bool active) {
    static constexpr UiColor colors[] = {0xffff6767,0xffffbc53,0xffeeed63,0xff70e477,0xff64e5e7,0xff719aff,0xffbb7dff,0xffff79cf};
    const UiPoint points[] = {{origin.x,origin.y},{origin.x+size.x/2,origin.y},{origin.x+size.x,origin.y},{origin.x+size.x,origin.y+size.y/2},
        {origin.x+size.x,origin.y+size.y},{origin.x+size.x/2,origin.y+size.y},{origin.x,origin.y+size.y},{origin.x,origin.y+size.y/2}};
    for (unsigned i = 0; i < 8; ++i) for (unsigned step = 0; step < 8; ++step) {
        const auto from = colors[i], to = colors[(i+1)%8];
        const auto channel = [from,to,step](unsigned shift) { return (((from>>shift)&255)*(8-step)+((to>>shift)&255)*step)/8; };
        const auto& a = points[i]; const auto& b = points[(i+1)%8];
        const UiPoint first(a.x+(b.x-a.x)*step/8,a.y+(b.y-a.y)*step/8),last(a.x+(b.x-a.x)*(step+1)/8,a.y+(b.y-a.y)*(step+1)/8);
        draw->AddLine(first,last,UI_COLOR(channel(16),channel(8),channel(0),active ? 105 : 60),7*scale);
        draw->AddLine(first,last,UI_COLOR(channel(16),channel(8),channel(0),255),2*scale);
    }
}

static void DrawMoveEditor() {
    if (!moveEditing || !addonsOpen || !worldVisible || !nativeSkin.Ready() || logicalUiSize.x < 320 || logicalUiSize.y < 200) return;
    const auto display = Ui::GetIO().DisplaySize, scale = GameScale();
    const float toolbarHeight = moveMessage.empty() ? 132.f : 156.f;
    const auto toolbarScale = FitScale(scale,UiPoint(480,toolbarHeight));
    const UiPoint size(480*toolbarScale.x,toolbarHeight*toolbarScale.y), origin((display.x-size.x)*0.5f,std::max(0.0f,display.y-size.y-12*toolbarScale.y));
    Ui::SetNextWindowPos(UiPoint(0,0)); Ui::SetNextWindowSize(display);
    if (Ui::Begin("##Moveeverything",nullptr,SurfaceFlags | Ui::NoSavedSettings)) {
        auto* draw = Ui::GetWindowDrawList();
        RegisterHitArea();
        moveToolbar = Rectangle(origin,size);
        nativeSkin.Frame(draw,origin,size,toolbarScale);
        nativeSkin.AlignedText(draw,"Moveeverything",At(origin,toolbarScale,24,18),UiPoint(310*toolbarScale.x,24*toolbarScale.y),toolbarScale);
        if (SkinControl("MoveToggle",draftMoveOptions.enabled ? "On" : "Off",At(origin,toolbarScale,361,18),UiPoint(95*toolbarScale.x,29*toolbarScale.y),toolbarScale,&moveToggle)) draftMoveOptions.enabled = !draftMoveOptions.enabled;
        BodyText(draw,"Drag the highlighted panels. Drag a corner to resize.",At(origin,toolbarScale,24,50),UiPoint(toolbarScale.x*.86f,toolbarScale.y*.86f),BodyColor,432*toolbarScale.x);
        if (SkinControl("MoveOkay","Okay",At(origin,toolbarScale,24,78),UiPoint(136*toolbarScale.x,34*toolbarScale.y),toolbarScale,&moveOkay)) {
            if (SaveMoveSettings()) { moveOptions = draftMoveOptions; moveEditing = false; moveSelected = -1; activeAddon = nullptr; }
            else moveMessage = "Settings could not be saved.";
        }
        if (SkinControl("MoveReset","Reset",At(origin,toolbarScale,172,78),UiPoint(136*toolbarScale.x,34*toolbarScale.y),toolbarScale,&moveReset)) { draftMoveOptions.panels = {}; moveSelected = -1; }
        if (SkinControl("MoveBack","Back",At(origin,toolbarScale,320,78),UiPoint(136*toolbarScale.x,34*toolbarScale.y),toolbarScale,&moveBack)) BackFromAddons();
        if (!moveMessage.empty()) BodyText(draw,moveMessage.c_str(),At(origin,toolbarScale,24,119),UiPoint(toolbarScale.x*.85f,toolbarScale.y*.85f),GoldColor,432*toolbarScale.x);
        if (moveEditing) {
            static constexpr std::array<const char*,MovePanelCount> names = {"Player HP / Mana","Party UI","Target","Chat","Minimap","Buffs / Curses"};
            auto& io = Ui::GetIO();
            if (!io.MouseDown[0]) moveSelected = -1;
            for (unsigned panel = 0; panel < MovePanelCount; ++panel) {
                Ui::PushID(static_cast<int>(panel));
                auto rect = EditorMoveRect(panel);
                if (moveSelected == static_cast<int>(panel) && io.MouseDown[0]) {
                    const float dx = (io.MousePos.x-moveDragMouse.x)/scale.x, dy = (io.MousePos.y-moveDragMouse.y)/scale.y;
                    rect = moveDragStart;
                    if (moveResizing) {
                        if (panel == unsigned(MovePanel::Minimap)) rect.width = rect.height = moveDragStart.width+std::max(dx,dy);
                        else if (MoveFixedAspect(panel)) {
                            const float delta = std::abs(dx/moveDragStart.width) >= std::abs(dy/moveDragStart.height) ? dx/moveDragStart.width : dy/moveDragStart.height;
                            rect.width *= std::max(.1f,1+delta); rect.height *= std::max(.1f,1+delta);
                            rect = FitMoveAspect(panel,rect,moveDragStart,logicalUiSize.x,logicalUiSize.y);
                        } else { rect.width += dx; rect.height += dy; }
                        rect.width = std::max(1.0f,rect.width); rect.height = std::max(1.0f,rect.height);
                    } else { rect.x += dx; rect.y += dy; }
                    rect = ClampMoveRect(panel,rect,logicalUiSize.x,logicalUiSize.y);
                    draftMoveOptions.panels[panel] = StoreMoveRect(panel,rect,logicalUiSize.x,logicalUiSize.y);
                }
                const UiPoint a(rect.x*scale.x,rect.y*scale.y), extent(rect.width*scale.x,rect.height*scale.y), b(a.x+extent.x,a.y+extent.y);
                draw->AddRectFilled(a,b,UI_COLOR(0,0,0,moveFrame.visible[panel] ? 22 : 80));
                DrawMoveOutline(draw,a,extent,scale.y,moveSelected == static_cast<int>(panel));
                const auto title = std::string(names[panel])+(moveFrame.visible[panel] ? "" : " (not visible)");
                const UiPoint label(a.x+5*scale.x,std::max(0.0f,a.y-20*scale.y));
                const auto labelSize = valueFont->CalcTextSizeA(13*scale.y,FLT_MAX,0,title.c_str());
                draw->AddRectFilled(label,UiPoint(std::min(display.x,label.x+labelSize.x+8*scale.x),label.y+19*scale.y),UI_COLOR(0,0,0,215));
                BodyText(draw,title.c_str(),At(label,scale,4,1),UiPoint(scale.x*.9f,scale.y*.9f),BodyColor);
                const POINT mouse{static_cast<LONG>(io.MousePos.x),static_cast<LONG>(io.MousePos.y)};
                Ui::BeginDisabled(!draftMoveOptions.enabled || PtInRect(&moveToolbar,mouse));
                if (MoveResizable(panel)) {
                    const UiPoint handle(b.x-18*scale.x,b.y-18*scale.y);
                    Ui::SetCursorScreenPos(handle); Ui::InvisibleButton("Resize",UiPoint(18*scale.x,18*scale.y));
                    if (Ui::IsItemActivated()) { moveSelected = static_cast<int>(panel); moveResizing = true; moveDragStart = rect; moveDragMouse = io.MousePos; }
                    draw->AddRectFilled(handle,b,UI_COLOR(0,0,0,180));
                    for (unsigned j = 0; j < 3; ++j) draw->AddLine(UiPoint(b.x-(5+j*4)*scale.x,b.y-3*scale.y),UiPoint(b.x-3*scale.x,b.y-(5+j*4)*scale.y),UI_WHITE,scale.y);
                }
                Ui::SetCursorScreenPos(a); Ui::InvisibleButton("Move",extent);
                if (Ui::IsItemActivated()) { moveSelected = static_cast<int>(panel); moveResizing = false; moveDragStart = rect; moveDragMouse = io.MousePos; }
                Ui::EndDisabled(); Ui::PopID();
            }
        }
    }
    Ui::End();
}

static void DrawBankSortingStatus() {
    const auto& frame=bankFrame;
    if (!addonRegistry.Loadouts() || !bankEnabled || !frame.visible || frame.busy || addonsOpen || reportOpen || moveEditing || bankPagePicker ||
        frame.statusWidth<=0 || frame.statusHeight<=0) return;
    const auto& status=frame.message;
    if (status.empty()) return;
    const auto scale=GameScale();
    const UiPoint origin(frame.statusX*scale.x,frame.statusY*scale.y);
    const UiPoint size(frame.statusWidth*scale.x,frame.statusHeight*scale.y);
    const auto display=Ui::GetIO().DisplaySize;
    if (origin.x<0 || origin.y<0 || origin.x+size.x>display.x || origin.y+size.y>display.y) return;
    Ui::SetNextWindowPos(origin); Ui::SetNextWindowSize(size);
    if (Ui::Begin("##BankSortingStatus",nullptr,SurfaceFlags|Ui::NoInputs|Ui::NoSavedSettings)) {
        std::string label=status;
        const float textSize=valueFont->SizeForEm(13*scale.y);
        const float room=size.x-4*scale.x;
        if (valueFont->CalcTextSizeA(textSize,FLT_MAX,0,label.c_str()).x>room) {
            while (!label.empty()) {
                label.pop_back();
                if (valueFont->CalcTextSizeA(textSize,FLT_MAX,0,(label+"...").c_str()).x<=room) break;
            }
            label+="...";
        }
        const auto extent=valueFont->CalcTextSizeA(textSize,FLT_MAX,0,label.c_str());
        auto* draw=Ui::GetWindowDrawList();
        draw->PushClipRect(origin,{origin.x+size.x,origin.y+size.y});
        draw->AddText(valueFont,textSize,{std::round(origin.x+(size.x-extent.x)*.5f),std::round(origin.y+(size.y-extent.y)*.5f)},UI_WHITE,label.c_str());
        draw->PopClipRect();
        if (label!=status && !loadoutOpen && !bankPagePicker && Ui::IsMouseHoveringRect(origin,{origin.x+size.x,origin.y+size.y})) QueueButtonHelp(status.c_str(),origin,size,scale);
    }
    Ui::End();
}

static void DrawBankSort() {
    const auto& frame=bankFrame;
    auto& action=bankAction;
    auto& area=bankArea;
    area = {};
    if (!addonRegistry.Loadouts() || (!bankEnabled && !frame.busy) || !frame.visible || addonsOpen || reportOpen) return;
    const auto scale = GameScale();
    const float width = frame.width, height = frame.height;
    const UiPoint size(width*scale.x,height*scale.y);
    const UiPoint origin(frame.x*scale.x,frame.y*scale.y);
    const float half=(width-8)*.5f;
    Ui::SetNextWindowPos(origin); Ui::SetNextWindowSize(size);
    if (Ui::Begin("##BankSort",nullptr,SurfaceFlags | Ui::NoSavedSettings)) {
        RegisterHitArea(); area = Rectangle(origin,size);
        const auto button = [&](const char* id,const char* label,float x,float buttonWidth) {
            const auto position = At(origin,scale,x,0);
            const UiPoint extent(buttonWidth*scale.x,height*scale.y);
            Ui::SetCursorScreenPos(position);
            const bool clicked = Ui::InvisibleButton(id,extent);
            nativeSkin.CompactButton(Ui::GetWindowDrawList(),position,extent,scale,Ui::IsItemHovered(),Ui::IsItemActive(),label);
            if (Ui::IsItemHovered() && !bankPagePicker) QueueButtonHelp(frame.busy ? "Cancel bank sorting." : x ? "Choose which bank pages to sort." : "Sort the current bank page.",position,extent,scale);
            return clicked;
        };
        if (frame.busy) {
            const auto progress = frame.total ? "Sorting " + std::to_string(frame.completed) + " / " + std::to_string(frame.total) : std::string("Planning...");
            BodyText(Ui::GetWindowDrawList(),progress.c_str(),At(origin,scale,2,3),UiPoint(scale.x*.85f,scale.y*.85f));
            if (button("CancelSort","Cancel",width-108,108)) action = 3;
        } else {
            Ui::BeginDisabled(!frame.available || loadoutFrame.busy || inventoryFrame.busy || loadoutCommand.kind==LoadoutCommand::Kind::Equip);
            if (button("SortPage","Sort Page",0,half)) action = 1;
            if (button("SortPages","Sort Pages",half+8,half)) {
                if (bankAvailable!=frame.pages) { bankAvailable=frame.pages; bankSelected={frame.pages.begin(),frame.pages.end()}; }
                bankPagePicker=!bankPagePicker;
            }
            Ui::EndDisabled();
        }
    }
    Ui::End();
}

static void DrawBankPagePicker() {
    bankPickerArea={};
    if (!bankPagePicker || !bankFrame.visible || bankFrame.busy || !bankEnabled || !addonRegistry.Loadouts() || addonsOpen || reportOpen) return;
    if (bankAvailable!=bankFrame.pages) { bankPagePicker=false; return; }
    const auto display=Ui::GetIO().DisplaySize;
    const unsigned columns=4,rows=static_cast<unsigned>((bankAvailable.size()+columns-1)/columns);
    const float width=360,height=104+rows*30.0f;
    const auto scale=FitScale(GameScale(),{width,height});
    const UiPoint size(width*scale.x,height*scale.y);
    const auto game=GameScale();
    const UiPoint origin(std::clamp(bankFrame.x*game.x,0.0f,std::max(0.0f,display.x-size.x)),std::clamp((bankFrame.y+26)*game.y,0.0f,std::max(0.0f,display.y-size.y)));
    Ui::SetNextWindowPos(origin); Ui::SetNextWindowSize(size);
    if (Ui::Begin("##BankPageSelection",nullptr,SurfaceFlags|Ui::NoSavedSettings)) {
        RegisterHitArea(); bankPickerArea=Rectangle(origin,size);
        nativeSkin.Frame(Ui::GetWindowDrawList(),origin,size,scale);
        BodyText(Ui::GetWindowDrawList(),"Select bank pages",At(origin,scale,18,12),scale,GoldColor);
        for (size_t i=0;i<bankAvailable.size();++i) {
            const auto id=bankAvailable[i];
            const auto at=At(origin,scale,18+static_cast<float>(i%columns)*82,42+static_cast<float>(i/columns)*30);
            Ui::SetCursorScreenPos(at); Ui::PushID(static_cast<int>(id));
            Ui::BeginDisabled(!bankFrame.available || inventoryFrame.busy || loadoutFrame.busy);
            if (Ui::InvisibleButton("Page",{78*scale.x,26*scale.y})) { if (!bankSelected.erase(id)) bankSelected.insert(id); }
            const auto label=std::string(bankSelected.count(id) ? "[x] " : "[ ] ")+std::to_string(i+1);
            nativeSkin.CompactButton(Ui::GetWindowDrawList(),at,{78*scale.x,26*scale.y},scale,Ui::IsItemHovered(),Ui::IsItemActive(),label.c_str());
            Ui::EndDisabled(); Ui::PopID();
        }
        const auto button=[&](const char* id,const char* label,float x) {
            const auto at=At(origin,scale,x,height-40); const UiPoint extent(100*scale.x,26*scale.y);
            Ui::SetCursorScreenPos(at); const bool clicked=Ui::InvisibleButton(id,extent);
            nativeSkin.CompactButton(Ui::GetWindowDrawList(),at,extent,scale,Ui::IsItemHovered(),Ui::IsItemActive(),label); return clicked;
        };
        if (button("SelectAll","All",18)) bankSelected={bankAvailable.begin(),bankAvailable.end()};
        Ui::BeginDisabled(bankSelected.empty() || !bankFrame.available || inventoryFrame.busy || loadoutFrame.busy);
        if (button("StartSort","Sort selected",130)) { bankAction=2; bankPagePicker=false; }
        Ui::EndDisabled();
        if (button("ClosePages","Cancel",242)) bankPagePicker=false;
    }
    Ui::End();
}

#include "loadouts_ui.h"
#include "controller_ui.h"
#include "enhanced_settings_ui.h"

static const char* CursorColorNames[] = {"Red","Yellow","White","Green","Cyan","Blue","Purple","Pink","Rainbow"};
static const UiColor CursorColors[] = {UI_COLOR(255,32,32,255),UI_COLOR(255,220,32,255),UI_COLOR(255,255,255,255),UI_COLOR(64,255,64,255),UI_COLOR(32,230,255,255),UI_COLOR(80,128,255,255),UI_COLOR(180,80,255,255),UI_COLOR(255,80,180,255)};

static void DrawCursorRing(UiPoint center,float radius,float scale,unsigned choice,bool preview=false) {
    if (choice>=CursorColorCount) return;
    auto& ring = preview ? previewCursorRing : combatCursorRing;
    const bool rainbow=choice==CursorRainbowColor;
    ring.Draw(graphics,Ui::GetForegroundDrawList(),center,radius,scale,rainbow ? UI_WHITE : CursorColors[choice],rainbow);
}

static void DrawCursorSettings(UiPoint origin,UiPoint scale) {
    auto point = [origin,scale](float x,float y) { return At(origin,scale,x,y); };
    auto* draw = Ui::GetWindowDrawList();
    Heading(draw,"Cursor Circle",point(34,20),scale,280);
    if (OptionRow("Cursor circle:",draftCursorOptions.enabled ? "On" : "Off",point(10,58),scale,"Highlights the cursor during your combat, including your pet. Works independently of Damage Meter.",point(355,58),origin.x)) draftCursorOptions.enabled = !draftCursorOptions.enabled;
    const auto size = std::to_string(draftCursorOptions.radius);
    const int step = OptionRow("Ring size:",size.c_str(),point(10,96),scale,"Radius in game UI pixels.",point(355,96),origin.x);
    if (step) draftCursorOptions.radius = static_cast<unsigned>(std::clamp(static_cast<int>(draftCursorOptions.radius) + step * 2,12,40));
    const int shade = OptionRow("Color:",CursorColorNames[draftCursorOptions.color],point(10,134),scale,"Choose a solid color or a rainbow ring.",point(355,134),origin.x);
    if (shade) draftCursorOptions.color = (draftCursorOptions.color + (shade > 0 ? 1 : CursorColorCount-1)) % CursorColorCount;
    DrawCursorRing(point(75,214),draftCursorOptions.radius * scale.y,scale.y,draftCursorOptions.color,true);
    BodyText(draw,"Hides after 10 seconds without damage dealt or received.",point(130,183),UiPoint(scale.x*.85f,scale.y*.85f),BodyColor,185 * scale.x);
    if (!cursorMessage.empty()) BodyText(draw,cursorMessage.c_str(),point(34,265),scale,GoldColor,282 * scale.x);
    if (DrawSkinControl("Okay",point(24,290),scale,&okayRect)) {
        if (SaveCursorSettings()) { cursorOptions = draftCursorOptions; if (!cursorOptions.enabled) cursorCombatUntil = 0; activeAddon = nullptr; }
        else cursorMessage = "Settings could not be saved.";
    }
    if (DrawSkinControl("Back",point(185,290),scale,&cancelRect)) activeAddon = nullptr;
}

static bool CombatCursorPosition(UiPoint& center) {
    if (!addonRegistry.CombatCursor() || !cursorOptions.enabled || !worldVisible || WindowsCompat::Milliseconds() >= cursorCombatUntil || !gameWindow || GetForegroundWindow() != gameWindow) return false;
    POINT pointer{};
    RECT client{};
    if (!GetCursorPos(&pointer) || !ScreenToClient(gameWindow,&pointer) || !GetClientRect(gameWindow,&client) || !PtInRect(&client,pointer) || client.right <= 0 || client.bottom <= 0) return false;
    const auto display = Ui::GetIO().DisplaySize;
    center = {pointer.x * display.x / client.right,pointer.y * display.y / client.bottom};
    return true;
}

static void DrawCharacterSheet() {
    if (!addonRegistry.CharacterSheet() || !characterSheetEnabled || !ValidCharacterSheet(characterSheetFrame)) return;
    const auto& frame = characterSheetFrame;
    const auto display = Ui::GetIO().DisplaySize;
    const auto scale = GameScale();
    const float textSize = valueFont->SizeForEm(14 * scale.y);
    Ui::SetNextWindowPos(UiPoint(0,0));
    Ui::SetNextWindowSize(display);
    if (Ui::Begin("##CharacterSheetStats",nullptr,SurfaceFlags | Ui::NoInputs | Ui::NoSavedSettings)) {
        auto* draw = Ui::GetWindowDrawList();
        const UiColor color = UI_COLOR(255,255,255,static_cast<unsigned>(255 * frame.opacity));
        char crit[32] = "N/A", magicCrit[32] = "N/A", movement[32] = "N/A", stunResist[32] = "N/A";
        if (frame.criticalValid) std::snprintf(crit,sizeof(crit),"%.2f%%",SheetCriticalPercent(frame.critical,frame.pvp));
        if (frame.magicCriticalValid) std::snprintf(magicCrit,sizeof(magicCrit),"%.2f%%",SheetCriticalProbability(frame.magicCritical));
        if (frame.movementValid) std::snprintf(movement,sizeof(movement),"%.0f%%",frame.movement);
        if (frame.stunResistValid) std::snprintf(stunResist,sizeof(stunResist),"%.1f%%",frame.stunResist);
        const char* texts[] = {"Weapon Crit:",crit,"Magic Crit:",magicCrit,"Stun Resist:",stunResist,"Movement:",movement};
        for (unsigned i = 0; i < frame.cells.size(); ++i) {
            const auto& cell = frame.cells[i];
            const auto extent = valueFont->CalcTextSizeA(textSize,FLT_MAX,0,texts[i]);
            const float space = cell.w * display.x - extent.x;
            const float x = cell.x * display.x + (i & 1 ? space : 0);
            const float y = cell.y * display.y;
            draw->PushClipRect(UiPoint(cell.x * display.x,y),UiPoint((cell.x + cell.w) * display.x,(cell.y + cell.h) * display.y),true);
            draw->AddText(valueFont,textSize,UiPoint(std::round(x),std::round(y)),color,texts[i]);
            draw->PopClipRect();
        }
        const auto& section = frame.section;
        const UiPoint a(section.x * display.x,section.y * display.y), b((section.x + section.w) * display.x,(section.y + section.h) * display.y);
        const UiColor line = UI_COLOR(0,0,0,static_cast<unsigned>(135 * frame.opacity));
        draw->AddLine(UiPoint(a.x,a.y + 24 * scale.y),UiPoint(b.x,a.y + 24 * scale.y),line,std::max(1.0f,scale.y * .6f));
        draw->AddLine(UiPoint(a.x,a.y + 46 * scale.y),UiPoint(b.x,a.y + 46 * scale.y),line,std::max(1.0f,scale.y * .6f));
        draw->AddLine(UiPoint((a.x+b.x)*.5f,a.y),UiPoint((a.x+b.x)*.5f,b.y),line,std::max(1.0f,scale.x * .6f));
        const auto mouse = Ui::GetIO().MousePos;
        const float rowTop = frame.cells[0].y * display.y;
        if (mouse.x >= a.x && mouse.x <= b.x && mouse.y >= rowTop && mouse.y <= b.y &&
            (!characterInputTest || characterInputTest(mouse.x / display.x,mouse.y / display.y,false))) {
            const bool left = mouse.x < (a.x+b.x)*.5f;
            const bool top = mouse.y < a.y + 46 * scale.y;
            std::string tooltip = top ? (left ? "Critical hit chance with weapons." : "Critical hit chance with magic skills.") :
                left ? (frame.pvp ? "Chance to resist stun from players." : "Chance to resist stun from equal-level enemies.") : "Current movement speed.\n100% = unmodified speed.";
            if (top && !left && frame.magicSkills[0]) { tooltip += "\n"; tooltip += frame.magicSkills.data(); }
            help.text.clear();
            QueueHelp(tooltip.c_str(),UiPoint(b.x + 8 * scale.x,top ? rowTop : frame.cells[4].y * display.y),scale,a.x,true);
            DrawHelp();
        }
        for (const auto& resistance : frame.resistances) {
            const auto& bounds = resistance.bounds;
            if (bounds.w <= 0 || bounds.h <= 0 || mouse.x < bounds.x * display.x || mouse.x >= (bounds.x + bounds.w) * display.x ||
                mouse.y < bounds.y * display.y || mouse.y >= (bounds.y + bounds.h) * display.y ||
                (characterInputTest && !characterInputTest(mouse.x / display.x,mouse.y / display.y,false))) continue;
            char tooltip[160] = "Chance to resist: N/A";
            const char* reference = frame.pvp ? "Against players." : "Against equal-level enemies.";
            if (resistance.valid) {
                if (resistance.weapon == resistance.magic)
                    std::snprintf(tooltip,sizeof(tooltip),"Chance to resist: %.1f%%\n%s",resistance.weapon / 256.0,reference);
                else
                    std::snprintf(tooltip,sizeof(tooltip),"Chance to resist:\nWeapon: %.1f%%\nMagic: %.1f%%\n%s",resistance.weapon / 256.0,resistance.magic / 256.0,reference);
            }
            help.text.clear();
            QueueHelp(tooltip,UiPoint(b.x + 8 * scale.x,bounds.y * display.y),scale,a.x,true);
            DrawHelp();
            break;
        }
    }
    Ui::End();
}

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

static void SelectReport() {
    reportPreview=reportChoices.empty() ? MeterReport{} : reportChoices[reportChoice].reports[reportType];
    reportMessage.clear();
}

static void OpenReport(uint64_t dungeon) {
    reportChoices.clear();
    reportChoices.reserve(22);
    for (unsigned view=0;view<2;++view)
        reportChoices.push_back({view ? "Overall" : "Current fight",{BuildPartyReport(packet.views[view],view!=0),BuildPartyReport(packet.views[view+2],view!=0,false,true)}});
    reportChoice=mode;
    reportType=direction;
    for (const auto& item:historyData.records) {
        const auto& entry=*item;
        if (reportChoices.size()==22) break;
        std::tm time{};
        const std::time_t stamp=static_cast<std::time_t>(entry.started);
        localtime_s(&time,&stamp);
        char date[48]{};
        std::strftime(date,sizeof(date),"%d.%m. %H:%M",&time);
        if (entry.id==dungeon) reportChoice=reportChoices.size();
        reportChoices.push_back({std::string(date)+" | "+entry.title,{BuildPartyReport(entry.view,false,true,false,entry.title),BuildPartyReport(entry.taken,false,true,true,entry.title)}});
    }
    SelectReport();
    reportOpen=true;
}

static int ReportSelector(const char* id,const char* label,const char* value,UiPoint at,UiPoint scale,std::array<RECT,2>& bounds) {
    auto* draw=Ui::GetWindowDrawList();
    draw->AddRectFilled(at,At(at,scale,584,32),UI_COLOR(0,0,0,120));
    Heading(draw,label,At(at,scale,10,8),scale,100,0.72f);
    int step=0;
    Ui::PushID(id);
    for (unsigned arrow=0;arrow<2;++arrow) {
        const UiPoint position=At(at,scale,arrow ? 554.0f : 122.0f,6);
        Ui::SetCursorScreenPos(position);
        if (Ui::InvisibleButton(arrow ? "next" : "previous",UiPoint(20*scale.x,20*scale.y))) step=arrow ? 1 : -1;
        bounds[arrow]=ItemRectangle();
        nativeSkin.Arrow(draw,position,scale,arrow!=0,Ui::IsItemActive());
    }
    Ui::PopID();
    const auto clipped=MeterName(value,scale,397*scale.x);
    MeterText(draw,clipped.c_str(),At(at,scale,149,10),scale,BodyColor,397*scale.x);
    return step;
}

static void DrawReport() {
    if (!reportOpen || addonsOpen || !nativeSkin.Ready()) return;
    const UiPoint display = Ui::GetIO().DisplaySize;
    const UiPoint scale = MeterScale(UiPoint(640,540));
    std::array<float,6> rowY{};
    float afterRows = 151;
    for (unsigned i=0;i<reportPreview.count;++i) {
        rowY[i] = afterRows;
        afterRows += std::max(25.0f,valueFont->CalcTextSizeA(14 * scale.y,FLT_MAX,584 * scale.x,reportPreview.lines[i]).y / scale.y + 7);
    }
    afterRows = std::max(301.0f,afterRows);
    const UiPoint size(640 * scale.x,(afterRows+103) * scale.y);
    Ui::SetNextWindowSize(size);
    Ui::SetNextWindowPos(UiPoint((display.x-size.x)*0.5f,(display.y-size.y)*0.5f));
    if (Ui::Begin("##PartyDamageReport",nullptr,SurfaceFlags | Ui::NoSavedSettings)) {
        const UiPoint origin = Ui::GetWindowPos();
        auto point = [origin,scale](float x,float y) { return At(origin,scale,x,y); };
        auto* draw = Ui::GetWindowDrawList();
        nativeSkin.Frame(draw,origin,size,scale);
        Heading(draw,"Party Report",point(28,20),scale,560);
        Ui::BeginDisabled(reportBusy || reportPending);
        const char* selected=reportChoices.empty() ? "No reports" : reportChoices[reportChoice].label.c_str();
        const int sourceStep=ReportSelector("report-source","Source:",selected,point(28,55),scale,reportSourceRects);
        if (HoverArea(point(28,55),UiPoint(584*scale.x,32*scale.y))) QueueHelp("Selects Current fight, Overall or one of the last 20 dungeon runs. Reports use the snapshot captured when this window opened.",point(645,55),scale,origin.x);
        const int typeStep=ReportSelector("report-type","Damage:",reportType ? "Damage Taken" : "Damage Done",point(28,97),scale,reportTypeRects);
        if (HoverArea(point(28,97),UiPoint(584*scale.x,32*scale.y))) QueueHelp("Selects damage dealt to targets or damage received from attackers. This changes only the report, not the meter's active view.",point(645,97),scale,origin.x);
        Ui::EndDisabled();
        for (unsigned i=0;i<reportPreview.count;++i) BodyText(draw,reportPreview.lines[i],point(28,rowY[i]),scale,i ? BodyColor : GoldColor,584 * scale.x);
        const char* message = !reportPreview.count ? "No damage recorded in the selected view." : !reportParty ? "Join a party to send a report." : reportMessage.empty() ? "Preview is frozen. Send posts these lines to party chat /g." : reportMessage.c_str();
        BodyText(draw,message,point(28,afterRows+8),scale,MutedColor,584 * scale.x);
        const bool canSend = reportPreview.count && reportParty && !reportBusy && !reportPending;
        Ui::BeginDisabled(!canSend);
        if (DrawSkinControl("Send to /g",point(160,afterRows+51),scale,&reportSendRect) && canSend) {
            reportRequest = reportPreview;
            reportRequest.recipient = reportDestination;
            reportPending = true;
        }
        Ui::EndDisabled();
        if (HoverArea(point(160,afterRows+51),UiPoint(141 * scale.x,39 * scale.y))) QueueHelp("Sends one heading and one line per player to party /g, spaced 1.5 seconds apart. A 15-second cooldown prevents repeated reports. Leaving the party or changing maps cancels remaining lines.",point(645,afterRows),scale,origin.x);
        if (DrawSkinControl("Close",point(340,afterRows+51),scale,&reportCloseRect)) reportOpen = false;
        if (!reportChoices.empty() && (sourceStep || typeStep)) {
            if (sourceStep) reportChoice=static_cast<size_t>((static_cast<int>(reportChoice)+sourceStep+static_cast<int>(reportChoices.size()))%static_cast<int>(reportChoices.size()));
            if (typeStep) reportType^=1;
            SelectReport();
        }
        RegisterHitArea();
    }
    Ui::End();
}

static void OpenExtensionSettings() {
    extensionMessage.clear();
    extensionPage=0; extensionReadable=true;
    const auto* extension=activeAddon->extension;
    const auto* advanced=activeAddon->advanced;
    for (unsigned i=0;i<(advanced ? advanced->optionCount : extension->optionCount);++i) {
        extensionDraft[i]=advanced ? AddonRegistry::ReadSetting(*advanced,i) : AddonRegistry::Read(*extension,i);
        if (extensionDraft[i]<0) { extensionReadable=false; extensionMessage="This addon could not read its settings."; }
    }
}

static void DrawAdvancedSettings(UiPoint origin,UiPoint scale) {
    auto point=[origin,scale](float x,float y) { return At(origin,scale,x,y); };
    const auto& settings=*activeAddon->advanced;
    const int pageStep=OptionRow("Settings:",settings.pages[extensionPage],point(10,54),scale,"Choose a settings page. Okay saves and applies all pages. Back or Escape discards changes.",point(355,54),origin.x);
    if (pageStep) extensionPage=(extensionPage+settings.pageCount+pageStep)%settings.pageCount;
    unsigned row=0;
    for (unsigned i=0;i<settings.optionCount;++i) {
        const auto& option=settings.options[i];
        if (option.page!=extensionPage) continue;
        char text[32];
        const int value=extensionDraft[i];
        if (value<0) strcpy_s(text,"Unavailable");
        else if (option.format==ExtensionValueFormat::Toggle) strcpy_s(text,value ? "On" : "Off");
        else if (option.format==ExtensionValueFormat::Percent) sprintf_s(text,"%d%%",value);
        else if (option.format==ExtensionValueFormat::TenthsSeconds) sprintf_s(text,"%d.%d s",value/10,value%10);
        else sprintf_s(text,"%d",value);
        const float y=94+34.0f*row++;
        Ui::PushID(static_cast<int>(i));
        const int step=OptionRow(option.label,text,point(10,y),scale,option.help,point(355,y),origin.x);
        if (step && extensionReadable) {
            extensionDraft[i]=option.format==ExtensionValueFormat::Toggle ? value^1 : std::clamp(value+step*option.step,option.minimum,option.maximum);
            extensionMessage.clear();
        }
        Ui::PopID();
    }
    if (row<7) {
        Ui::GetWindowDrawList()->PushClipRect(point(34,100+34.0f*row),point(316,368));
        BodyText(Ui::GetWindowDrawList(),activeAddon->description,point(34,100+34.0f*row),scale,BodyColor,282*scale.x);
        Ui::GetWindowDrawList()->PopClipRect();
    }
    if (DrawSkinControl("Defaults",point(105,374),scale) && extensionReadable) {
        for (unsigned i=0;i<settings.optionCount;++i) extensionDraft[i]=settings.options[i].initial;
        extensionMessage.clear();
    }
    char status[192]{};
    const bool hasStatus=activeAddon->extension && addonRegistry.Status(*activeAddon->extension,status,sizeof(status));
    const char* message=extensionMessage.empty() ? (hasStatus ? status : "Okay saves and applies all pages immediately.") : extensionMessage.c_str();
    Ui::GetWindowDrawList()->PushClipRect(point(24,415),point(326,447));
    BodyText(Ui::GetWindowDrawList(),message,point(24,415),scale,extensionMessage.empty() ? BodyColor : GoldColor,302*scale.x);
    Ui::GetWindowDrawList()->PopClipRect();
    if (HoverArea(point(24,415),UiPoint(302*scale.x,32*scale.y))) QueueHelp(message,point(355,415),scale,origin.x);
    if (DrawSkinControl("Okay",point(24,452),scale) && extensionReadable) {
        char error[192]{};
        if (AddonRegistry::ApplySettings(settings,extensionDraft,error,sizeof(error))) activeAddon=nullptr;
        else extensionMessage=error[0] ? error : "Could not save settings. Please try again.";
    }
    if (DrawSkinControl("Back",point(185,452),scale)) activeAddon=nullptr;
}

static void DrawExtensionSettings(UiPoint origin,UiPoint scale) {
    auto point=[origin,scale](float x,float y) { return At(origin,scale,x,y); };
    const auto& extension=*activeAddon->extension;
    Heading(Ui::GetWindowDrawList(),extension.name,point(34,20),scale,280);
    if (activeAddon->advanced) { DrawAdvancedSettings(origin,scale); return; }
    for (unsigned i=0;i<extension.optionCount;++i) {
        const float y=58+38.0f*i;
        if (OptionRow(extension.options[i].label,extensionDraft[i]>0 ? "On" : "Off",point(10,y),scale,extension.options[i].help,point(355,y),origin.x) && extensionReadable) { extensionDraft[i]^=1; extensionMessage.clear(); }
    }
    if (!extension.optionCount) BodyText(Ui::GetWindowDrawList(),extension.description,point(34,58),scale,BodyColor,280*scale.x);
    if (!extensionMessage.empty()) BodyText(Ui::GetWindowDrawList(),extensionMessage.c_str(),point(34,211),scale,GoldColor,282*scale.x);
    if (DrawSkinControl("Okay",point(24,232),scale) && extensionReadable) {
        if (!extension.optionCount || AddonRegistry::Apply(extension,extensionDraft)) activeAddon=nullptr;
        else extensionMessage="This addon could not save its settings.";
    }
    if (DrawSkinControl("Back",point(185,232),scale)) activeAddon=nullptr;
}

#include "mythic_collection_ui.h"

static void DiscoverAddons(const std::filesystem::path& root) {
    addonRegistry.Discover(root);
    registeredAddons.clear();
    libraryPage=0;
    if (addonRegistry.Damage()) registeredAddons.push_back({"damage-meter","Damage Meter","Combat damage, DPS, weapon accuracy and party reports.",OpenDamageSettings,DrawDamageSettings,nullptr});
    if (addonRegistry.Money()) registeredAddons.push_back({"hide-gold-labels","Hide Gold Labels","Hide gold labels in own and party loot.",OpenLootSettings,DrawLootSettings,nullptr});
    if (addonRegistry.Cooldowns()) registeredAddons.push_back({"cooldown-timers","Cooldown Timers","Skill cooldowns and Buff / Curse durations.",OpenCooldownSettings,DrawCooldownSettings,nullptr});
    if (addonRegistry.Nameplates()) registeredAddons.push_back({"nameplates","Nameplates","Player names, HP / Mana and Posse; pet HP bars.",OpenNameplateSettings,DrawNameplateSettings,nullptr});
    if (addonRegistry.CharacterSheet()) registeredAddons.push_back({"better-character-sheet","Better Character Sheet","Shows Weapon Crit, Magic Crit, Stun Resist and Movement.",OpenCharacterSheetSettings,DrawCharacterSheetSettings,nullptr});
    if (addonRegistry.MythicSounds()) registeredAddons.push_back({"mythic-drop-sounds","Mythic Drop Sounds","Drop alerts and boss chest info.",OpenMythicSettings,DrawMythicSettings,nullptr});
    if (addonRegistry.WishingWell()) registeredAddons.push_back({"wishing-well-tracker","Wishing Well Tracker","Cooldown and login reminders with separate sounds.",OpenWellSettings,DrawWellSettings,nullptr});
    if (addonRegistry.CombatCursor()) registeredAddons.push_back({"cursor-circle","Cursor Circle","Combat cursor ring with solid or rainbow colors.",OpenCursorSettings,DrawCursorSettings,nullptr});
    if (addonRegistry.MoveEverything()) registeredAddons.push_back({"moveeverything","Moveeverything","Move player, party, target, chat, minimap and buff/curse panels.",OpenMoveSettings,DrawMoveSettings,nullptr});
    if (addonRegistry.Loadouts()) registeredAddons.push_back({"loadouts","Loadouts & Sorting","Gear and hotbar loadouts, Inventory and selected bank page sorting.",OpenLoadoutSettings,DrawLoadoutSettings,nullptr});
    if (addonRegistry.ControllerEnabled()) registeredAddons.push_back({"controller","Controller","Gamepad movement, combat, consumables and menus.",OpenControllerSettings,DrawControllerSettings,nullptr});
    if (addonRegistry.Enhanced() || addonRegistry.TradeAuction() || addonRegistry.MythicCollection() || !addonRegistry.EnhancedToggles().empty()) registeredAddons.push_back({"enhanced-settings","Enhanced Settings","Camera, combat, chat and addon options.",OpenEnhancedSettings,DrawEnhancedSettings,nullptr});
    for (const auto& extension:addonRegistry.Extensions()) registeredAddons.push_back({extension.id,extension.name,extension.description,OpenExtensionSettings,DrawExtensionSettings,&extension,addonRegistry.Settings(extension)});
}

static void DrawLibrary(UiPoint origin,UiPoint scale,float listHeight) {
    auto point = [origin,scale](float x,float y) { return At(origin,scale,x,y); };
    UiDrawList* draw = Ui::GetWindowDrawList();
    const size_t pages=std::max<size_t>(1,(registeredAddons.size()+3)/4);
    libraryPage=std::min(libraryPage,pages-1);
    if (Ui::IsWindowHovered() && Ui::IsMouseHoveringRect(point(20,58),point(330,58+listHeight))) {
        if (Ui::MouseWheel()<0 && libraryPage+1<pages) ++libraryPage;
        else if (Ui::MouseWheel()>0 && libraryPage) --libraryPage;
    }
    Heading(draw,"Addons",point(34,20),scale,280);
    const auto pageLabel=std::to_string(libraryPage+1)+" / "+std::to_string(pages);
    nativeSkin.AlignedText(draw,pageLabel.c_str(),point(235,24),{80*scale.x,20*scale.y},{scale.x*.7f,scale.y*.7f},false,BodyColor);
    libraryEntryRect=lootEntryRect=libraryPreviousRect=libraryNextRect={};
    Ui::SetCursorScreenPos(point(20,58));
    if (Ui::BeginChild("addon-list",UiPoint(310 * scale.x,listHeight * scale.y),0,0)) {
        const size_t end=std::min(registeredAddons.size(),(libraryPage+1)*4);
        for (size_t index=libraryPage*4;index<end;++index) {
            const auto& addon=registeredAddons[index];
            const UiPoint cursor = Ui::GetCursorScreenPos();
            const UiPoint row(cursor.x+5*scale.x,cursor.y);
            if (SkinControl(addon.id,addon.name,row,UiPoint(300 * scale.x,39 * scale.y),scale,addon.open == OpenDamageSettings ? &libraryEntryRect : addon.open == OpenLootSettings ? &lootEntryRect : nullptr)) {
                activeAddon = &addon;
                addon.open();
            }
            if (Ui::IsItemHovered()) QueueHelp(addon.description,UiPoint(origin.x+355 * scale.x,row.y),scale,origin.x);
            Ui::SetCursorScreenPos(At(cursor,scale,0,47));
            Ui::Dummy(UiPoint(300 * scale.x,scale.y));
        }
    }
    Ui::EndChild();
    if (pages>1) for (unsigned side=0;side<2;++side) {
        const auto at=point(side ? 276.0f : 38.0f,68+listHeight);
        const UiPoint size(36*scale.x,36*scale.y);
        const bool enabled=side ? libraryPage+1<pages : libraryPage>0;
        Ui::SetCursorScreenPos(at); Ui::BeginDisabled(!enabled);
        if (Ui::InvisibleButton(side ? "next-addons" : "previous-addons",size)) { if (side) ++libraryPage; else --libraryPage; }
        (side ? libraryNextRect : libraryPreviousRect)=Rectangle(at,size);
        nativeSkin.Arrow(draw,{at.x+6*scale.x,at.y+6*scale.y},{scale.x*1.2f,scale.y*1.2f},side!=0,Ui::IsItemActive());
        if (!enabled) draw->AddRectFilled(at,{at.x+size.x,at.y+size.y},UI_COLOR(0,0,0,135));
        if (Ui::IsItemHovered()) QueueHelp(side ? "Next addons." : "Previous addons.",point(355,68+listHeight),scale,origin.x);
        Ui::EndDisabled();
    }
    if (DrawSkinControl("Back",point(104.5f,68+listHeight),scale,&libraryBackRect)) addonsOpen = false;
    if (Ui::IsItemHovered()) QueueHelp("Returns to the game's Escape menu.",point(355,68+listHeight),scale,origin.x);
}

#include "leaderboard_ui.h"
#include "trade_auction_ui.h"

static void DrawAddons() {
    if (moveEditing || tradeOpen) return;
    const UiPoint display = Ui::GetIO().DisplaySize;
    if (menuBounds[2]<=0 || menuBounds[3]<=0 || !nativeSkin.Ready()) return;
    const UiPoint position(menuBounds[0]*display.x,menuBounds[1]*display.y);
    const UiPoint size(menuBounds[2]*display.x,menuBounds[3]*display.y);
    const UiPoint buttonScale(size.x/141,size.y/39);
    const int flags = SurfaceFlags | Ui::NoSavedSettings;
    if (!addonsOpen && !leaderboardOpen) {
        Ui::SetNextWindowPos(position);
        Ui::SetNextWindowSize(size);
        if (Ui::Begin("##EscapeAddons",nullptr,flags)) {
            if (DrawSkinControl("Addons",position,buttonScale,&addonsButtonRect)) OpenAddons();
            RegisterHitArea();
        }
        Ui::End();
        leaderboardButtonRect={};
        if (addonRegistry.Leaderboard()) {
            const UiPoint next(position.x,position.y+size.y);
            Ui::SetNextWindowPos(next); Ui::SetNextWindowSize(size);
            if (Ui::Begin("##EscapeLeaderboard",nullptr,flags)) {
                if (DrawSkinControl("Leaderboard",next,buttonScale,&leaderboardButtonRect)) OpenLeaderboard();
                RegisterHitArea();
            }
            Ui::End();
        }
    }
    if (addonsOpen) {
        const float listHeight = std::clamp(static_cast<float>(registeredAddons.size())*48,48.0f,192.0f);
        const float height = activeAddon ? (activeAddon->advanced || activeAddon->open == OpenControllerSettings ? 506.0f : activeAddon->open == OpenWellSettings ? 518.0f : activeAddon->open == OpenEnhancedSettings ? 533.0f+EnhancedExtraHeight() : activeAddon->open == OpenDamageSettings ? 390.0f : activeAddon->open == OpenNameplateSettings && !nameplatePage ? 340.0f : activeAddon->open == OpenMythicSettings ? 403.0f : activeAddon->open == OpenLoadoutSettings ? 342.0f : activeAddon->open == OpenCursorSettings ? 347.0f : 289.0f) : 125+listHeight;
        const bool controllerPanel=activeAddon && activeAddon->open==OpenControllerSettings;
        const auto preferred=controllerPanel ? UiPoint(std::max(buttonScale.x,1.5f),std::max(buttonScale.y,1.5f)) : buttonScale;
        const auto scale=FitScale(preferred,UiPoint(350,height));
        const UiPoint panelSize(350*scale.x,height*scale.y);
        const UiPoint origin(std::floor((display.x-panelSize.x)*0.5f),std::floor((display.y-panelSize.y)*0.5f));
        Ui::SetNextWindowPos(origin);
        Ui::SetNextWindowSize(panelSize);
        if (Ui::Begin("##NativeAddonsOptions",nullptr,flags)) {
            nativeSkin.Frame(Ui::GetWindowDrawList(),origin,panelSize,scale);
            if (activeAddon) activeAddon->settings(origin,scale);
            else DrawLibrary(origin,scale,listHeight);
            RegisterHitArea();
        }
        Ui::End();
    }
}

extern "C" __declspec(dllexport) int __cdecl MeterOverlayStart(const char* iniFile) {
    Lock lock;
    if (context) return 0;
    HMODULE retained = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&MeterOverlayStart), &retained)) return 0;
    shutdownMessage = RegisterWindowMessageW(L"DungeonRunnersDamageMeter.Shutdown.v2");
    if (!shutdownMessage) return 0;
    settingsFile = iniFile ? iniFile : "";
    const auto addonsDirectory=std::filesystem::u8path(settingsFile).parent_path().parent_path();
    if (!LoadSkinData(addonsDirectory/L"Runtime"/L"ui.bin")) return 0;
    DiscoverAddons(addonsDirectory);
    const auto tradeDirectory=addonsDirectory/L"TradeAuction";
    tradeClient=addonRegistry.TradeAuction() ? std::make_unique<TradeAuction::Client>(TradeAuction::ServiceHost,tradeDirectory) : nullptr;
    tradeWatchList.Open(tradeClient ? tradeDirectory : std::filesystem::path{});
    tradeWindowLayout={};
    tradeWindowDirty=false;
    tradeWindowSettings=tradeClient ? tradeDirectory/L"window.ini" : std::filesystem::path{};
    if (!tradeWindowSettings.empty()) {
        std::ifstream saved(tradeWindowSettings);
        int version=0;
        float x=0,y=0,scale=0;
        if (saved>>version>>x>>y>>scale && version==1 &&
            x>=0 && x<=1 && y>=0 && y<=1 &&
            scale>=TradeAuction::WindowLayout::MinScale && scale<=TradeAuction::WindowLayout::MaxScale) {
            tradeWindowLayout.anchor.fraction={x,y};
            tradeWindowLayout.preferredScale=scale;
        }
    }
    tradeIcons.Configure(addonsDirectory.parent_path()/L"game.pkg");
    if (addonRegistry.MythicCollection()) collectionBook.Initialize(MythicCollection::LocalPath());
    enhancedSettings = addonsDirectory / L"EnhancedSettings" / L"settings.ini";
    const auto enhanced = EnhancedSettings::Read(addonsDirectory);
    lowHpOptions = enhanced.health; healthFrame = {}; lowHpPreviewUntil = 0;
    unbindOptions.enabled = enhanced.unbindLeft; unbindAvailable = false;
    mouseLookEnabled = enhanced.mouseLook; mouseLookAvailable = false;
    enhancedZoomEnabled = enhanced.enhancedZoom; enhancedZoomAvailable = false;
    chatTimestampsEnabled = enhanced.chatTimestamps; chatTimestampsAvailable = false;
    tradeEnabled = enhanced.tradeAuction;
    sallySamEnabled = enhanced.sallySam;
    mythicCollectionEnabled = enhanced.mythicCollection;
    controllerSettings=addonsDirectory/L"Controller"/L"settings.ini";
    controllerOptions={}; controllerStatus={};
    { std::ifstream input(controllerSettings); controllerOptions.Load(input); }
    leaderboardClient=addonRegistry.Leaderboard() ? std::make_unique<Leaderboard::Client>() : nullptr;
    leaderboardOpen=leaderboardWeek=false; leaderboardCategory=Leaderboard::Category::Level; leaderboardBoard.reset(); leaderboardRows.clear(); leaderboardPage=0;
    leaderboardArea=leaderboardButtonRect={};
    loadoutStore.Initialize(addonsDirectory/L"Loadouts");
    loadoutFrame={}; loadoutCommand={}; loadoutOpen=loadoutEditor=loadoutDelete=loadoutRenaming=false; loadoutKeys={}; loadoutCapture=-2; loadoutArea=loadoutListButton=loadoutSortButton=loadoutNameArea={};
    cursorSettings = addonsDirectory / L"CursorCircle" / L"settings.ini";
    cursorOptions = {}; cursorCombatUntil = 0;
    { std::ifstream input(cursorSettings); cursorOptions.Load(input); }
    bankSettings = addonsDirectory / L"SortBankPages" / L"settings.ini";
    bankEnabled = true; bankFrame = {}; bankAction = 0; bankArea = {}; bankPickerArea={}; bankPagePicker=false; bankSelected.clear(); bankAvailable.clear(); inventoryFrame={}; inventoryAction=0; inventoryArea={};
    { unsigned value = 1; std::ifstream input(bankSettings); if (input >> value && value <= 1) bankEnabled = value != 0; }
    moveSettings = addonsDirectory / L"Moveeverything" / L"settings.ini";
    moveOptions = {}; moveFrame = {}; moveEditing = false; moveSelected = -1;
    { std::ifstream input(moveSettings); moveOptions.Load(input); }
    mythicSettings = addonsDirectory / L"MythicDropSounds" / L"settings.ini";
    mythicOptions = {}; mythicPreview = -1; mythicFailed = false;
    mythicBrowse = false; mythicCustomStatus = CustomSoundStatus::None;
    { std::ifstream input(mythicSettings); mythicOptions.Load(input); }
    wellSettings = addonsDirectory / L"WishingWellTracker" / L"settings.ini";
    wellOptions = {}; wellState = {}; wellAction = {}; wellPage = 0; wellTimerArea = {};
    { std::ifstream input(wellSettings); wellOptions.Load(input); }
    characterSheetSettings = addonsDirectory / L"BetterCharacterSheet" / L"settings.ini";
    characterSheetEnabled = true; characterSheetFrame = {};
    { unsigned value = 1; std::ifstream input(characterSheetSettings); if (input >> value && value <= 1) characterSheetEnabled = value != 0; }
    nameplateSettings = addonsDirectory / L"Nameplates" / L"settings.ini";
    nameplateOptions = {};
    { std::ifstream input(nameplateSettings); nameplateOptions.Load(input); }
    cooldownSettings = addonsDirectory / L"CooldownTimers" / L"settings.ini";
    cooldownsEnabled = cooldownTenths = cooldownReady = effectTimers = true;
    cooldownFrame = {};
    effectFrame = {};
    cooldownHighlights.Reset();
    {
        unsigned enabled = 1, tenths = 1, ready = 1, effects = 1;
        std::ifstream input(cooldownSettings);
        if (input >> enabled >> tenths && enabled <= 1 && tenths <= 1) {
            cooldownsEnabled = enabled != 0;
            cooldownTenths = tenths != 0;
            if (input >> ready && ready <= 1) cooldownReady = ready != 0;
            if (input >> effects && effects <= 1) effectTimers = effects != 0;
        }
    }
    lootSettings = addonsDirectory / L"HideGoldLabels" / L"settings.ini";
    goldHidden = true;
    for (const auto* directory : {L"HideGoldLabels",L"HideMoneyBoxes",L"LootLabels"}) {
        unsigned savedGold = 1;
        std::ifstream goldInput(addonsDirectory / directory / L"settings.ini");
        if (goldInput >> savedGold && savedGold <= 1) { goldHidden = savedGold != 0; break; }
    }
    reportOpen = reportPending = reportBusy = reportParty = false;
    historyOpen = false; historySelected=0; historyData={};
    reportPreview = reportRequest = {};
    reportChoices.clear(); reportChoice=0; reportType=0;
    reportMessage.clear();
    visible = true;
    measurementEnabled = true;
    worldVisible = false;
    nativeFrame = false;
    nativeLayers = 0;
    addonsOpen = false;
    activeAddon = nullptr;
    logicalUiSize = {};
    consumeEscapeUp = false;
    std::fill(std::begin(menuBounds), std::end(menuBounds), 0.0f);
    shuttingDown = false;
    selectedCharacter = 0; selectedPet = 0;
    mode = 0;
    direction = 0; accuracyView = false; detailActor=0; detailActorName.clear(); detailByActor=true;
    panelWidth = 330; panelRowHeight = 25;
    meterScalePercent = draftMeterScalePercent = 100;
    meterScaleRect = {};
    meterHotkeyRect={}; hotkeyInput.Reset(); hotkeyMessage.clear();
    visibilityHotkey={}; draftVisibilityHotkey={};
    panelOptionsOpen = false; panelOptionsArea = {};
    panelResizing = panelSizeDirty = panelSizeSaveFailed = false;
    resizeAxes = 0;
    panelPositionPending = false;
    panelResizeRect = panelWidthRect = panelHeightRect = panelLeftRect = panelTopRect = {};
    if (!settingsFile.empty()) {
        std::ifstream input(std::filesystem::u8path(settingsFile + ".prefs"));
        unsigned shown = 1, savedMode = 0;
        if (input >> shown >> savedMode && shown <= 1 && savedMode <= 1) { visible = shown != 0; mode = savedMode; }
        unsigned savedEnabled = 1;
        if (input >> savedEnabled && savedEnabled <= 1) measurementEnabled = savedEnabled != 0;
        unsigned savedDirection=0;
        if (input >> savedDirection && savedDirection<=1) direction=savedDirection;
        unsigned savedScale=100;
        if (input >> savedScale && savedScale>=50 && savedScale<=200 && savedScale%10==0) meterScalePercent=savedScale;
        unsigned savedAccuracy = 0;
        if (input >> savedAccuracy && savedAccuracy <= 1) accuracyView = savedAccuracy != 0;
        std::ifstream hotkeyFile(std::filesystem::u8path(settingsFile+".hotkey"));
        HotkeyBinding savedHotkey;
        std::string extra;
        if (hotkeyFile>>savedHotkey.key>>savedHotkey.modifiers && !(hotkeyFile>>extra) && savedHotkey.Valid()) visibilityHotkey=savedHotkey;
        std::ifstream scaleInput(std::filesystem::u8path(settingsFile + ".scale"));
        std::string format;
        if (scaleInput >> format) {
            float width = 330, height = 25;
            if (format == "size") {
                if (scaleInput >> width >> height && std::isfinite(width) && std::isfinite(height) && width >= 240 && width <= 1200 && height >= 18 && height <= 160) { panelWidth=width; panelRowHeight=height; }
            } else {
                std::istringstream legacy(format);
                float zoom = 1;
                if (legacy >> zoom && legacy.eof() && std::isfinite(zoom) && zoom >= 0.6f && zoom <= 2) { panelWidth=std::max(240.0f,330*zoom); panelRowHeight=std::max(18.0f,25*zoom); }
            }
        }
    }
    actions = 0;
    frames = 0;
    stopped = 0;
    packet = {}; pendingPacket = {}; ++detailRevision;
    packet.magic = MeterMagic;
    packet.version = MeterVersion;
    return 1;
}

extern "C" __declspec(dllexport) void __cdecl MeterOverlayMenu(float x, float y, float width, float height) {
    Lock lock;
    if (!worldVisible || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(width) || !std::isfinite(height) ||
        x < 0 || y < 0 || width <= 0 || height <= 0 || x + width > 1 || y + height > 1) {
        std::fill(std::begin(menuBounds), std::end(menuBounds), 0.0f);
        addonsOpen = false;
        leaderboardOpen=false; leaderboardArea=leaderboardButtonRect={};
        moveEditing = false; moveSelected = -1;
        activeAddon = nullptr;
        addonsButtonRect = {};
        return;
    }
    menuBounds[0] = x; menuBounds[1] = y; menuBounds[2] = width; menuBounds[3] = height;
}

extern "C" void __cdecl MeterOverlayUiSize(int width, int height) {
    Lock lock;
    logicalUiSize = width >= 320 && height >= 200 && width <= 16384 && height <= 16384 ? UiPoint(static_cast<float>(width),static_cast<float>(height)) : UiPoint();
}

extern "C" __declspec(dllexport) int __cdecl MeterOverlayUpdate(const void* input, unsigned size) {
    if (!input || size != sizeof(MeterPacket)) return 0;
    const MeterPacket& next = *static_cast<const MeterPacket*>(input);
    if (next.magic != MeterMagic || next.version != MeterVersion) return 0;
    for (const MeterView& view:next.views) if (!ValidMeterView(view)) return 0;
    if (next.views[0].petCount || next.views[1].petCount) return 0;
    Lock lock;
    try { pendingPacket=next; std::swap(packet,pendingPacket); }
    catch (...) { return 0; }
    ++detailRevision;
    packet.status[sizeof(packet.status)-1]=0;
    lastUpdate = WindowsCompat::Milliseconds();
    return 1;
}

extern "C" void __cdecl MeterOverlayLayer(IDirect3DDevice9* device,AddonUiLayer layer) {
    Lock lock;
    if (shuttingDown) { ShutdownUnlocked(); InterlockedExchange(&stopped, 1); return; }
    if (!worldVisible) { hitCount = 0; return; }
    if (!device) return;
    if (FAILED(device->TestCooperativeLevel())) { nativeFrame = false; hitCount = 0; return; }
    const bool canStartFrame=layer==AddonUiLayer::Meter || (layer==AddonUiLayer::QuestLog && questLogFrame.panel[2]>0);
    if (!canStartFrame && (!nativeFrame || graphics!=device)) return;
    if (graphics && graphics!=device) {
        ShutdownUnlocked();
        nativeFrame=false;
    }
    if (!context && !InitializeGraphics(device)) return;
    if (!skinAttempted) {
        skinAttempted=true;
        if (nativeSkin.Load(device)) {
            meterFont=std::make_unique<UiFont>();
            if (!meterFont->LoadAtlas(nativeSkin.FontTexture(),SkinAdvance.data(),SkinAdvance.size(),valueFont)) { meterFont.reset(); nativeSkin.Release(); }
        }
    }
    const uint64_t now = WindowsCompat::Milliseconds();
    Ui::SetCurrentContext(context);
    if (!nativeFrame) {
        Ui::NewFrame();
        nativeFrame = true;
        nativeLayers = 0;
        hitCount = 0;
        tradeEntrance={};
    }
    const unsigned bit = 1u << static_cast<unsigned>(layer);
    if (nativeLayers & bit) return;
    nativeLayers |= bit;
    if (layer == AddonUiLayer::Menu && menuBounds[2] <= 0) return;
    Ui::SetInputEnabled(InputAllowed(Ui::GetIO().MousePos,layer == AddonUiLayer::Menu));
    if (layer == AddonUiLayer::Meter) {
        help.text.clear();
        DrawLowHpWarning(now);
        DrawControllerHints();
        DrawWellTimer();
        if (visible) DrawPanel(); else panelOptionsOpen=false;
        DrawHistory();
        DrawReport();
        DrawHelp();
    } else if (layer == AddonUiLayer::Menu) {
        help.text.clear();
        DrawAddons(); DrawLeaderboard();
        DrawHelp();
    }
    else if (layer == AddonUiLayer::CharacterSheet) DrawCharacterSheet();
    else if (layer == AddonUiLayer::Bank) {
        help.text.clear(); DrawBankSort(); DrawBankSortingStatus(); DrawBankPagePicker();
        DrawHelp();
    }
    else if (layer == AddonUiLayer::Inventory) {
        help.text.clear();
        if (loadoutFrame.visible && addonRegistry.Loadouts()) DrawLoadouts();
        else loadoutArea=loadoutListButton=loadoutSortButton=loadoutNameArea=inventoryArea={};
        DrawTradeEntrance();
        if (tradeOpen) DrawTradeWindow(now);
        DrawHelp();
    }
    else if (layer == AddonUiLayer::QuestLog) {
        help.text.clear();
        DrawQuestCollection();
        DrawHelp();
    }
    else DrawCooldowns(now,layer);
    Ui::Flush();
    Ui::SetInputEnabled(true);
}

bool MeterOverlaySallySamEnabled() {
    Lock lock;
    return addonRegistry.SallySam() && sallySamEnabled && !shuttingDown;
}

bool MeterOverlayMythicCollectionEnabled() {
    Lock lock;
    return addonRegistry.MythicCollection() && mythicCollectionEnabled && !shuttingDown;
}

void MeterOverlayMythicCollection(const MythicCollection::Finds& items,uintptr_t base,TradeAuction::Unpack unpack) {
    Lock lock;
    if (!addonRegistry.MythicCollection() || !mythicCollectionEnabled || shuttingDown) return;
    tradeIcons.Bind(base,unpack);
    collectionBook.Add(items);
    if (collectionBook.Dirty()) collectionSaveAvailable=collectionBook.Sync();
}

bool MeterOverlayQuestLog(const QuestLogFrame& frame) {
    Lock lock;
    if (frame.panel[2]<=0 || !mythicCollectionEnabled || shuttingDown) ResetQuestLog();
    else questLogFrame=frame;
    return collectionLogOpen && QuestCollectionVisible();
}

void MeterOverlayQuestLogInputTest(AddonInputTest test) {
    Lock lock;
    questLogInputTest=test;
}

void MeterOverlaySallySam(const SallySam::Frame& frame) {
    Lock lock;
    sallySamFrame=frame;
}

static void DrawSallySamMap() {
    const auto& map=sallySamFrame.map;
    const auto display=Ui::GetIO().DisplaySize;
    if (!valueFont || map.screen.x<=0 || map.screen.y<=0 || display.x<=0 || display.y<=0) return;
    const float sx=display.x/map.screen.x,sy=display.y/map.screen.y;
    const auto position=[&](float x,float y) { return UiPoint{x*sx,y*sy}; };
    const auto left=position(map.rect.left,map.rect.top),right=position(map.rect.right,map.rect.bottom);
    const float width=right.x-left.x,height=right.y-left.y;
    const float unit=std::clamp(GameScale().y,.65f,2.5f);
    const float size=valueFont->SizeForEm(14*unit);
    auto* draw=Ui::GetForegroundDrawList();
    const auto text=[&](const std::string& label,UiPoint at,float fontSize,UiColor color) {
        const auto extent=valueFont->CalcTextSizeA(fontSize,FLT_MAX,0,label.c_str());
        draw->AddRectFilled({at.x-3*unit,at.y-unit},{at.x+extent.x+3*unit,at.y+extent.y+unit},UI_COLOR(18,13,8,220));
        draw->AddText(valueFont,fontSize,at,color,label.c_str());
    };
    static constexpr UiColor colors[]={UI_COLOR(226,203,156,255),UI_COLOR(255,211,96,255),UI_COLOR(116,220,233,255),
        UI_COLOR(222,161,255,255),UI_COLOR(155,181,246,255),UI_COLOR(247,158,231,255)};
    if (map.mode==2) {
        std::array<bool,std::size(SallySam::Names)> seen{};
        std::string caption;
        for (const auto& vendor:sallySamFrame.vendors) {
            const auto index=static_cast<unsigned>(vendor.kind);
            if (seen[index]) continue;
            seen[index]=true;
            if (!caption.empty()) caption+='\n';
            caption+=SallySam::Names[index];
        }
        const auto natural=valueFont->CalcTextSizeA(size,FLT_MAX,0,caption.c_str());
        const float fontSize=size*std::min(1.f,(width-8*unit)/std::max(1.f,natural.x));
        if (fontSize>0) {
            const auto extent=valueFont->CalcTextSizeA(fontSize,FLT_MAX,0,caption.c_str());
            text(caption,{left.x+(width-extent.x)*.5f,std::min(right.y+4*unit,display.y-extent.y-2*unit)},fontSize,GoldColor);
        }
    }
    draw->PushClipRect(left,right);
    for (const auto& vendor:sallySamFrame.vendors) {
        bool edge=false;
        const auto projected=SallySam::Project(map,vendor.position,13*unit/std::min(sx,sy),edge);
        const auto at=position(projected.x,projected.y);
        const auto color=colors[static_cast<unsigned>(vendor.kind)];
        const float marker=(edge ? 4.f : 3.f)*unit;
        draw->AddRectFilled({at.x-marker-unit,at.y-marker-unit},{at.x+marker+unit,at.y+marker+unit},UI_COLOR(0,0,0,255));
        draw->AddRectFilled({at.x-marker,at.y-marker},{at.x+marker,at.y+marker},color);
        auto label=SallySam::Label(vendor);
        if (edge) label+=" >";
        const auto extent=valueFont->CalcTextSizeA(size,FLT_MAX,0,label.c_str());
        if (extent.x+8*unit>=width || extent.y+6*unit>=height) continue;
        float x=std::clamp(at.x+8*unit,left.x+4*unit,right.x-extent.x-4*unit);
        float y=std::clamp(at.y-extent.y*.5f, left.y+2*unit,right.y-extent.y-2*unit);
        if (map.mode==2) {
            const float radius=std::min(width,height)*.5f-std::hypot(extent.x*.5f+3*unit,extent.y*.5f+unit)-unit;
            if (radius<=0) continue;
            const float dx=x+extent.x*.5f-(left.x+width*.5f),dy=y+extent.y*.5f-(left.y+height*.5f);
            const float distance=std::hypot(dx,dy);
            if (distance>radius) { x-=dx*(1-radius/distance); y-=dy*(1-radius/distance); }
        }
        text(label,{x,y},size,color);
    }
    draw->PopClipRect();
}

extern "C" void __cdecl MeterOverlayEndFrame() {
    Lock lock;
    if (!nativeFrame || !(nativeLayers & (1u<<static_cast<unsigned>(AddonUiLayer::QuestLog))))
        collectionLogArea=questArrows[0]=questArrows[1]={};
    if (context && nativeFrame) {
        Ui::SetCurrentContext(context);
        if (tradeOpen && !(nativeLayers & (1u<<static_cast<unsigned>(AddonUiLayer::Inventory)))) CloseTrade();
        UiPoint cursorCenter;
        const bool showCursor = CombatCursorPosition(cursorCenter);
        const bool showVendors=sallySamEnabled && !sallySamFrame.vendors.empty() && !addonsOpen && !tradeOpen && !moveEditing &&
            !(nativeLayers & (1u<<static_cast<unsigned>(AddonUiLayer::Menu)));
        if (graphics && worldVisible && (moveEditing || showCursor || showVendors) && SUCCEEDED(graphics->TestCooperativeLevel()) && SUCCEEDED(graphics->BeginScene())) {
            if (showVendors) DrawSallySamMap();
            DrawMoveEditor();
            if (showCursor) { const float scale = GameScale().y; DrawCursorRing(cursorCenter,cursorOptions.radius*scale,scale,cursorOptions.color); }
            Ui::Flush();
            graphics->EndScene();
        }
        Ui::EndFrame(); InterlockedIncrement(&frames);
    }
    nativeFrame = false;
}

extern "C" void __cdecl MeterOverlayInputTest(AddonInputTest test) { Lock lock; nativeInputTest = test; }
extern "C" void __cdecl MeterOverlayHotkeyTest(AddonHotkeyTest test) { Lock lock; nativeHotkeyTest = test; }

extern "C" __declspec(dllexport) void __cdecl MeterOverlayRender(IDirect3DDevice9* device) {
    Lock lock;
    if (shuttingDown) { ShutdownUnlocked(); InterlockedExchange(&stopped,1); return; }
    if (!device || !worldVisible || FAILED(device->BeginScene())) return;
    for (auto layer : {AddonUiLayer::Meter,AddonUiLayer::Hotbar,AddonUiLayer::Effects,AddonUiLayer::CharacterSheet,AddonUiLayer::Bank,AddonUiLayer::Inventory,AddonUiLayer::Menu}) MeterOverlayLayer(device,layer);
    device->EndScene();
    MeterOverlayEndFrame();
}

extern "C" bool __cdecl MeterOverlayCursorEnabled() { Lock lock; return addonRegistry.CombatCursor() && cursorOptions.enabled; }
extern "C" bool __cdecl MeterOverlayLowHpEnabled() { Lock lock; return addonRegistry.LowHp() && lowHpOptions.enabled; }
extern "C" void __cdecl MeterOverlayHealth(const LocalHealthFrame* value) { Lock lock; healthFrame = value && value->Valid() ? *value : LocalHealthFrame{}; }
extern "C" bool __cdecl MeterOverlayUnbindInstalled() { Lock lock; return addonRegistry.UnbindLeft(); }
extern "C" bool __cdecl MeterOverlayUnbindEnabled() { Lock lock; return addonRegistry.UnbindLeft() && unbindAvailable && unbindOptions.enabled; }
extern "C" void __cdecl MeterOverlayUnbindAvailable(bool value) { Lock lock; unbindAvailable = value; }
extern "C" bool __cdecl MeterOverlayMouseLookInstalled() { Lock lock; return addonRegistry.Enhanced(); }
extern "C" void __cdecl MeterOverlayMouseLookAvailable(bool value) { Lock lock; mouseLookAvailable = value; }
extern "C" void __cdecl MeterOverlayEnhancedZoomAvailable(bool value) { Lock lock; enhancedZoomAvailable = value; }
extern "C" bool __cdecl MeterOverlayEnhancedZoomEnabled() { Lock lock; return addonRegistry.Enhanced() && enhancedZoomAvailable && enhancedZoomEnabled && !shuttingDown; }
extern "C" void __cdecl MeterOverlayChatTimestampsAvailable(bool value) { Lock lock; chatTimestampsAvailable = value; }
extern "C" bool __cdecl MeterOverlayChatTimestampsEnabled() { Lock lock; return addonRegistry.Enhanced() && chatTimestampsAvailable && chatTimestampsEnabled && !shuttingDown; }
extern "C" bool __cdecl MeterOverlayMouseLook(HWND* window,bool* blocked) {
    Lock lock;
    if (window) *window = gameWindow;
    if (blocked) *blocked = !worldVisible || tradeOpen || addonsOpen || leaderboardOpen || reportOpen || historyOpen || panelOptionsOpen || moveEditing || loadoutOpen || bankFrame.busy || loadoutFrame.busy;
    return addonRegistry.Enhanced() && mouseLookAvailable && mouseLookEnabled && !shuttingDown;
}
extern "C" bool __cdecl MeterOverlayController(Controller::Settings* settings,const Controller::Status* value,HWND* window,bool* blocked,IDirect3DDevice9* device) {
    Lock lock;
    const bool installed=addonRegistry.ControllerEnabled() && !shuttingDown;
    if (installed && !context && device && SUCCEEDED(device->TestCooperativeLevel())) InitializeGraphics(device);
    if (settings) *settings=controllerOptions;
    if (value) controllerStatus=*value;
    if (window) *window=gameWindow;
    if (blocked) *blocked=tradeOpen || addonsOpen || leaderboardOpen || reportOpen || historyOpen || panelOptionsOpen || moveEditing || loadoutRenaming || bankFrame.busy || loadoutFrame.busy;
    return installed;
}
extern "C" void __cdecl MeterOverlayCursorCombat(uint64_t until) { Lock lock; cursorCombatUntil = until; }

extern "C" bool __cdecl MeterOverlayTradeRequest(TradeAuction::Capture* request) {
    Lock lock;
    if (!tradeClient || !tradeEnabled || !worldVisible || shuttingDown) return false;
    *request=tradeRequest;
    tradeRequest={};
    return true;
}

extern "C" bool __cdecl MeterOverlayTradeEnabled() {
    Lock lock;
    return tradeClient && tradeEnabled && worldVisible && !shuttingDown;
}

std::shared_ptr<const TradeAuction::WantedIndex> MeterOverlayTradeWanted(uint64_t now) {
    Lock lock;
    return tradeClient && tradeEnabled && worldVisible && !shuttingDown ? tradeClient->Wanted(now) : nullptr;
}

std::shared_ptr<const TradeAuction::LocalWatches> MeterOverlayTradeLocalWatches() {
    Lock lock;
    return tradeClient && tradeEnabled && worldVisible && !shuttingDown ? tradeWatchList.Snapshot() : nullptr;
}

void MeterOverlayTradeLocalAvailable(bool available) {
    Lock lock;
    tradeWatchAvailable=available;
}

extern "C" void __cdecl MeterOverlayTradeGeometry(const BankSortFrame& inventory,unsigned storage,bool held,uintptr_t image,
    TradeAuction::Unpack unpack) {
    Lock lock;
    tradeGeometry=inventory;
    tradeStorage=storage;
    tradeHoldingItem=held;
    tradeIcons.Bind(image,unpack);
    if (tradeOpen && !inventory.visible) CloseTrade();
}

extern "C" void __cdecl MeterOverlayTradeSelection(const TradeAuction::Capture& request,bool success,std::string character,
    uint32_t characterId,std::vector<TradeAuction::Choice> choices,TradeAuction::Item item) {
    Lock lock;
    if (!tradeOpen || !tradeCapturing) return;
    tradeCapturing=false;
    tradeStatus.clear();
    if (request.kind==TradeAuction::Capture::Kind::Character) {
        if (tradeScreen!=TradeScreen::Editor || !tradeDraft.WantedOnly() || tradeDraft.revision) return;
        if (!success) { tradeStatus="Could not read your character. Try again."; return; }
        if (tradeDraft.id.empty()) tradeDraft.id=TradeAuction::NewOfferId();
        if (tradeDraft.id.empty()) { tradeStatus="Could not prepare an item request."; return; }
        tradeDraft.character=std::move(character);
        if (tradeClient && tradeClient->Request({},tradeDraft)) tradeStatus="Saving item request…";
        else tradeStatus="Could not save the item request. Try again.";
        return;
    }
    if (request.kind==TradeAuction::Capture::Kind::Confirm) {
        if (tradeScreen!=TradeScreen::Editor || tradeDraft.revision) return;
        if (!success || item.signature!=tradeDraft.item.signature || character!=tradeDraft.character) {
            tradeStatus="The item changed or is unavailable. Select it again.";
            return;
        }
        if (tradeClient && tradeClient->Request({},tradeDraft)) tradeStatus="Saving offer…";
        else tradeStatus="Could not save the offer. Try again.";
        return;
    }
    if (tradeScreen!=TradeScreen::Picker) return;
    if (!success) { tradeStatus="Open Inventory or Bank and refresh Items."; return; }
    if (request.kind==TradeAuction::Capture::Kind::Page) {
        tradeCharacterId=characterId; tradeChoices=std::move(choices);
        if (!tradeReplyItem.empty())
            tradeChoices.erase(std::remove_if(tradeChoices.begin(),tradeChoices.end(),[](const TradeAuction::Choice& choice) {
                return choice.definition!=tradeReplyItem;
            }),tradeChoices.end());
        return;
    }
    auto id=TradeAuction::NewOfferId();
    if (id.empty()) { tradeStatus="Could not prepare a new offer."; return; }
    tradeDraft={std::move(id),std::move(character),{},std::move(item),0,false,{},{},{}};
    tradeOfferSource=request;
    if (!tradeWantedSample.signature.empty()) {
        tradeDraft.wantedDefinition=std::move(tradeWantedSample.definition);
        tradeDraft.wantedSignature=std::move(tradeWantedSample.signature);
        tradeDraft.wanted=std::move(tradeWantedSample.name);
        tradeWantedSample={};
    }
    tradeStatOffset=0;
    tradeScreen=TradeScreen::Editor;
}

extern "C" bool __cdecl MeterOverlayBankSettings(const BankSortFrame* value,BankSortCommand* action,bool* focused) {
    Lock lock;
    if (value) { bankFrame = *value; if (!value->visible) { bankPagePicker=false; bankPickerArea={}; } }
    if (action) { action->action=bankAction; action->pages.assign(bankSelected.begin(),bankSelected.end()); bankAction = 0; }
    if (focused) *focused = gameWindow && GetForegroundWindow() == gameWindow && !addonsOpen && !reportOpen;
    return addonRegistry.BankSort() && bankEnabled;
}

extern "C" bool __cdecl MeterOverlayInventorySort(const BankSortFrame* value,unsigned* action,bool* focused) {
    Lock lock;
    if (value) inventoryFrame=*value;
    if (action) { *action=inventoryAction; inventoryAction=0; }
    if (focused) *focused=gameWindow && GetForegroundWindow()==gameWindow && !addonsOpen && !reportOpen;
    return addonRegistry.Loadouts() && bankEnabled;
}

extern "C" bool __cdecl MeterOverlayMoveSettings(MoveLayoutSettings* settings,const MoveLayoutFrame* value) {
    Lock lock;
    if (value) moveFrame = *value;
    if (settings) *settings = moveEditing ? draftMoveOptions : moveOptions;
    return addonRegistry.MoveEverything();
}

extern "C" bool __cdecl MeterOverlayAddonsOpen() {
    Lock lock;
    return addonsOpen || leaderboardOpen;
}

extern "C" bool __cdecl MeterOverlayLeaderboardEnabled() { Lock lock; return addonRegistry.Leaderboard(); }

extern "C" bool __cdecl MeterOverlayHideGold() { Lock lock; return addonRegistry.Money() && goldHidden; }
extern "C" void __cdecl MeterOverlayCharacterInputTest(AddonInputTest test) { Lock lock; characterInputTest = test; }
extern "C" void __cdecl MeterOverlayBankInputTest(AddonInputTest test) { Lock lock; bankInputTest = test; }
extern "C" bool __cdecl MeterOverlayCharacterSheetEnabled() { Lock lock; return addonRegistry.CharacterSheet() && characterSheetEnabled; }
extern "C" void __cdecl MeterOverlayCharacterSheet(const CharacterSheetFrame* input) {
    Lock lock;
    characterSheetFrame = input && worldVisible && ValidCharacterSheet(*input) ? *input : CharacterSheetFrame{};
}
extern "C" unsigned __cdecl MeterOverlayNameplates() { Lock lock; return addonRegistry.Nameplates() ? nameplateOptions.Mask() : 0; }
extern "C" bool __cdecl MeterOverlayCooldownsEnabled() { Lock lock; return addonRegistry.Cooldowns() && cooldownsEnabled; }
extern "C" void __cdecl MeterOverlayCooldowns(const CooldownFrame* input) {
    Lock lock;
    if (input && ValidTimerFrame(*input) && worldVisible) {
        cooldownFrame = *input;
        cooldownHighlights.Update(cooldownFrame,WindowsCompat::Milliseconds(),cooldownsEnabled && cooldownReady);
    } else { cooldownFrame = {}; cooldownHighlights.Reset(); }
}
extern "C" bool __cdecl MeterOverlayEffectsEnabled() { Lock lock; return addonRegistry.Cooldowns() && cooldownsEnabled && effectTimers; }
extern "C" void __cdecl MeterOverlayEffects(const EffectFrame* input) {
    Lock lock;
    if (input && ValidTimerFrame(*input) && worldVisible) effectFrame = *input;
    else effectFrame = {};
}
extern "C" void __cdecl MeterOverlaySharedHistory(const DungeonHistorySnapshot* input) {
    if (!input || input->records.size()>20 || !std::memchr(input->status,0,sizeof(input->status))) return;
    Lock lock;
    for (const auto& record:input->records) {
        if (!record) return;
        if (std::find(historyData.records.begin(),historyData.records.end(),record)==historyData.records.end() && !ValidDungeonRecord(*record)) return;
    }
    historyData=*input;
    ++detailRevision;
}
extern "C" void __cdecl MeterOverlayHistory(const DungeonHistoryView* input) {
    if (!input || input->records.size()>20 || !std::memchr(input->status,0,sizeof(input->status))) return;
    DungeonHistorySnapshot shared;
    std::memcpy(shared.status,input->status,sizeof(shared.status));
    shared.records.reserve(input->records.size());
    for (const auto& record:input->records) {
        if (!ValidDungeonRecord(record)) return;
        shared.records.push_back(std::make_shared<const DungeonRecord>(record));
    }
    MeterOverlaySharedHistory(&shared);
}
extern "C" bool __cdecl MeterOverlayTakeReport(MeterReport* output) {
    Lock lock;
    if (!output || !reportPending) return false;
    *output = reportRequest;
    reportPending = false;
    return true;
}

extern "C" int __cdecl MeterOverlayMythicSettings(MythicSettings* output,bool failed,unsigned* previewVolume = nullptr,HWND* browse = nullptr,CustomSoundStatus status = CustomSoundStatus::None,bool imported = false) {
    Lock lock;
    mythicFailed = failed;
    mythicCustomStatus = status;
    if (imported) {
        auto saved = mythicOptions;
        saved.sound = MythicCustomSound;
        if (SaveMythicSettings(saved)) {
            mythicOptions = saved;
            draftMythicOptions.sound = MythicCustomSound;
            mythicMessage.clear();
        } else mythicMessage = "Custom sound loaded. Settings could not be saved.";
    }
    *output = mythicOptions;
    output->enabled = output->enabled && addonRegistry.MythicSounds();
    output->announcements = output->announcements && addonRegistry.MythicSounds();
    output->bossChestInfo = output->bossChestInfo && addonRegistry.MythicSounds();
    const int preview = addonRegistry.MythicSounds() && (!failed || mythicPreview == int(MythicCustomSound)) ? mythicPreview : -1;
    if (browse) *browse = addonRegistry.MythicSounds() && mythicBrowse && activeAddon && activeAddon->open == OpenMythicSettings && draftMythicOptions.sound == MythicCustomSound ? gameWindow : nullptr;
    mythicBrowse = false;
    if (previewVolume) *previewVolume = mythicPreviewVolume;
    mythicPreview = -1;
    return preview;
}
extern "C" bool __cdecl MeterOverlayWellSettings(WellSettings* output,WellUiAction* action,const WellUiState* state) {
    Lock lock;
    wellState = *state;
    for (unsigned i = 0; i < 2; ++i) if (state->imported[i]) {
        auto saved = wellOptions; saved.alerts[i].choice = WellCustomSound;
        if (SaveWellSettings(saved)) { wellOptions = saved; draftWellOptions.alerts[i].choice = WellCustomSound; wellMessage.clear(); }
        else wellMessage = "Custom loaded. Settings could not be saved.";
    }
    *output = wellOptions;
    *action = {};
    if (addonRegistry.WishingWell() && activeAddon && activeAddon->open == OpenWellSettings) {
        *action = wellAction;
        action->owner = reinterpret_cast<uintptr_t>(gameWindow);
        if (action->browse < 0 || action->browse > 1 || draftWellOptions.alerts[action->browse].choice != WellCustomSound) action->browse = -1;
    }
    wellAction = {};
    return addonRegistry.WishingWell();
}

extern "C" void __cdecl MeterOverlayReportState(bool party,bool busy,const char* message,const ReportContext* destination) {
    Lock lock;
    reportParty = party;
    reportBusy = busy;
    reportMessage = message ? message : "";
    reportDestination = destination ? *destination : ReportContext{};
}

extern "C" __declspec(dllexport) bool __cdecl MeterOverlayEnabled() {
    Lock lock;
    return addonRegistry.Damage() && measurementEnabled;
}

extern "C" __declspec(dllexport) void __cdecl MeterOverlayWorld(bool shown) {
    Lock lock;
    worldVisible = shown;
    if (!shown) { characterSheetFrame = {}; cooldownFrame = {}; effectFrame = {}; cooldownHighlights.Reset(); healthFrame = {}; lowHpPreviewUntil = 0; }
    if (!shown) {
        ResetQuestLog();
        CloseTrade();
        tradeGeometry={};
        hotkeyInput.recording=false; hotkeyMessage.clear();
        EndPanelResize(); hitCount = 0; dragging = false; wellTimerArea = {};
        addonsOpen = historyOpen = panelOptionsOpen = false;
        leaderboardOpen=false; leaderboardArea=leaderboardButtonRect={};
        moveEditing = false; moveSelected = -1; moveFrame = {};
        activeAddon = nullptr; addonsButtonRect = {}; consumeEscapeUp = false;
        selectedCharacter = 0; selectedPet = 0;
        reportOpen = reportPending = false; reportPreview = reportRequest = {};
        std::fill(std::begin(menuBounds),std::end(menuBounds),0.0f);
        if (context) { Ui::SetCurrentContext(context); Ui::ClearInput(); if (nativeFrame) Ui::EndFrame(); }
        nativeFrame = false;
    }
}

extern "C" __declspec(dllexport) void __cdecl MeterOverlayInvalidate() {
    Lock lock;
    if (context) { Ui::SetCurrentContext(context); Ui::ClearInput(); }
}

extern "C" __declspec(dllexport) void __cdecl MeterOverlayStop() {
    Lock lock;
    if (leaderboardClient) leaderboardClient->Stop();
    CloseTrade();
    tradeClient.reset();
    leaderboardOpen=false; leaderboardArea=leaderboardButtonRect={};
    EndPanelResize();
    shuttingDown = true;
    visible = false;
    addonsOpen = false;
    hitCount = 0;
    if (!context) InterlockedExchange(&stopped, 1);
    else if (gameWindow) PostMessageW(gameWindow, shutdownMessage, 0, 0);
}

extern "C" __declspec(dllexport) unsigned __cdecl MeterOverlayStatus() {
    Lock lock;
    const unsigned command = static_cast<unsigned>(InterlockedExchange(&actions, 0));
    return command | (context ? 0x100 : 0) | (stopped ? 0x200 : 0) | (frames ? 0x400 : 0);
}
