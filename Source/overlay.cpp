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

#include "Overlay/Preferences.inl"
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

#include "Overlay/WindowInput.inl"
#include "Overlay/Graphics.inl"
#include "Overlay/Layout.inl"
#include "Overlay/DamageDetails.inl"
#include "Overlay/MeterPanels.inl"
#include "Overlay/Settings.inl"
#include "Overlay/LayoutEditor.inl"
#include "Overlay/Bank.inl"
#include "loadouts_ui.h"
#include "controller_ui.h"
#include "enhanced_settings_ui.h"

#include "Overlay/CursorAndSheet.inl"
#include "Overlay/NameplatesAndTimers.inl"
#include "Overlay/Reports.inl"
#include "Overlay/Library.inl"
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

#include "Overlay/FinderMap.inl"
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
