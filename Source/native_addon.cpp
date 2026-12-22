#include <windows.h>
#include "windows_compat.h"
#include <d3d9.h>
#include "windows_hash.h"
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include "AardvarkHook/patch.h"
#include "native_reader.h"
#include "native_accuracy.h"
#include "native_nameplates.h"
#include "native_hotkeys.h"
#include "native_controller.h"
#include "native_mouse_look.h"
#include "native_enhanced_zoom.h"
#include "mouse_look_hooks.h"
#include "native_cooldowns.h"
#include "native_character_sheet.h"
#include "native_mythic_sounds.h"
#include "native_wishing_well.h"
#include "native_hooks.h"
#include "native_chat.h"
#include "native_chat_timestamps.h"
#include "native_archive.h"
#include "native_history.h"
#include "addon_api.h"
#include "native_catalog.generated.h"
#include "combat_cursor.h"
#include "unbind_left_click.h"
#include "native_bank_sort.h"
#include "native_loadouts.h"
#include "native_trade_auction.h"
#include "native_quest_log.h"
#include "mythic_collection.h"
#include "native_sally_sam.h"
#include "native_move_layout.h"
#include "move_projection.h"
#include "client_compatibility.h"

extern "C" int __cdecl MeterOverlayStart(const char*);
extern "C" int __cdecl MeterOverlayUpdate(const void*, unsigned);
extern "C" void __cdecl MeterOverlayMenu(float, float, float, float);
extern "C" void __cdecl MeterOverlayUiSize(int, int);
extern "C" void __cdecl MeterOverlayLayer(IDirect3DDevice9*,AddonUiLayer);
extern "C" void __cdecl MeterOverlayEndFrame();
bool MeterOverlaySallySamEnabled();
void MeterOverlaySallySam(const SallySam::Frame& frame);
bool MeterOverlayMythicCollectionEnabled();
void MeterOverlayMythicCollection(const MythicCollection::Finds& items,uintptr_t base,decltype(&TradeAuction::Inflate) unpack);
bool MeterOverlayQuestLog(const QuestLogFrame& frame);
void MeterOverlayQuestLogInputTest(AddonInputTest test);
extern "C" void __cdecl MeterOverlayInputTest(AddonInputTest);
extern "C" void __cdecl MeterOverlayHotkeyTest(AddonHotkeyTest);
extern "C" bool __cdecl MeterOverlayController(Controller::Settings*,const Controller::Status*,HWND*,bool*,IDirect3DDevice9*);
extern "C" void __cdecl MeterOverlayInvalidate();
extern "C" unsigned __cdecl MeterOverlayStatus();
extern "C" bool __cdecl MeterOverlayEnabled();
extern "C" bool __cdecl MeterOverlayAddonsOpen();
extern "C" bool __cdecl MeterOverlayLeaderboardEnabled();
extern "C" void __cdecl MeterOverlayWorld(bool);
extern "C" bool __cdecl MeterOverlayHideGold();
extern "C" unsigned __cdecl MeterOverlayNameplates();
extern "C" bool __cdecl MeterOverlayTakeReport(MeterReport*);
extern "C" void __cdecl MeterOverlayReportState(bool,bool,const char*,const ReportContext*);
extern "C" void __cdecl MeterOverlaySharedHistory(const DungeonHistorySnapshot*);
extern "C" bool __cdecl MeterOverlayCooldownsEnabled();
extern "C" void __cdecl MeterOverlayCooldowns(const CooldownFrame*);
extern "C" bool __cdecl MeterOverlayEffectsEnabled();
extern "C" void __cdecl MeterOverlayEffects(const EffectFrame*);
extern "C" bool __cdecl MeterOverlayCharacterSheetEnabled();
extern "C" void __cdecl MeterOverlayCharacterSheet(const CharacterSheetFrame*);
extern "C" void __cdecl MeterOverlayCharacterInputTest(AddonInputTest);
extern "C" int __cdecl MeterOverlayMythicSettings(MythicSettings*,bool,unsigned*,HWND*,CustomSoundStatus,bool);
extern "C" bool __cdecl MeterOverlayWellSettings(WellSettings*,WellUiAction*,const WellUiState*);
extern "C" bool __cdecl MeterOverlayCursorEnabled();
extern "C" bool __cdecl MeterOverlayLowHpEnabled();
extern "C" void __cdecl MeterOverlayHealth(const LocalHealthFrame*);
extern "C" bool __cdecl MeterOverlayUnbindInstalled();
extern "C" bool __cdecl MeterOverlayUnbindEnabled();
extern "C" void __cdecl MeterOverlayUnbindAvailable(bool);
extern "C" bool __cdecl MeterOverlayMouseLookInstalled();
extern "C" void __cdecl MeterOverlayMouseLookAvailable(bool);
extern "C" void __cdecl MeterOverlayEnhancedZoomAvailable(bool);
extern "C" bool __cdecl MeterOverlayEnhancedZoomEnabled();
extern "C" void __cdecl MeterOverlayChatTimestampsAvailable(bool);
extern "C" bool __cdecl MeterOverlayMouseLook(HWND*,bool*);
extern "C" void __cdecl MeterOverlayCursorCombat(uint64_t);
extern "C" bool __cdecl MeterOverlayBankSettings(const BankSortFrame*,BankSortCommand*,bool*);
extern "C" bool __cdecl MeterOverlayInventorySort(const BankSortFrame*,unsigned*,bool*);
extern "C" bool __cdecl MeterOverlayMoveSettings(MoveLayoutSettings*,const MoveLayoutFrame*);
extern "C" void __cdecl MeterOverlayBankInputTest(AddonInputTest);
extern "C" bool __cdecl MeterOverlayLoadouts(const LoadoutFrame*,LoadoutCommand*,bool*);
extern "C" void __cdecl MeterOverlayLoadoutInputTest(AddonInputTest);
extern "C" bool __cdecl MeterOverlayTradeRequest(TradeAuction::Capture*);
extern "C" bool __cdecl MeterOverlayTradeEnabled();
std::shared_ptr<const TradeAuction::WantedIndex> MeterOverlayTradeWanted(uint64_t now);
std::shared_ptr<const TradeAuction::LocalWatches> MeterOverlayTradeLocalWatches();
void MeterOverlayTradeLocalAvailable(bool available);
extern "C" void __cdecl MeterOverlayTradeGeometry(const BankSortFrame&,unsigned,bool,uintptr_t,
    bool (*)(uintptr_t,const unsigned char*,unsigned,unsigned char*,unsigned));
extern "C" void __cdecl MeterOverlayTradeSelection(const TradeAuction::Capture&,bool,std::string,uint32_t,
    std::vector<TradeAuction::Choice>,TradeAuction::Item);

static WindowsCompat::Once bootstrap;
static volatile LONG ready = 0;
static volatile LONG collecting = 0;
static volatile LONG accuracyAvailable = 0, accuracyCollecting = 0;
static uintptr_t image = 0;
static std::recursive_mutex stateGate;
static NativeMeter meter;
static NativeAccuracy accuracy;
static CursorCombat cursorCombat;
static NativeBankSort bankSort;
static NativeBankSort inventorySort(true);
static NativeQuestLog questLog;
static bool questLogTitleAvailable=false;
static NativeLoadouts loadouts;
static NativeController controller;
extern "C" void __cdecl MeterControllerRelease() { controller.Release(); }
static MouseLookGesture mouseLook;
static NativeEnhancedZoom enhancedZoom;
static std::recursive_mutex mouseLookGate;
static volatile LONG mouseLookOn = 0;
static volatile LONG mouseLookBlockedPress = 0;
static WindowsCompat::ThreadData<bool> mouseLookReleasing;
static NativeMoveLayout moveLayout;
static MeterPacket snapshot{};
static DungeonHistory history;
static DungeonHistorySnapshot historySnapshot;
static uint64_t nextHistory = 0;
static uint64_t nextRoster = 0;
static uint64_t nextSnapshot = 0;
static bool inWorld = false;
static uintptr_t hiddenMenuFrame = 0;
static bool uiPrepared = false;
static NativeCharacterSheet characterSheet;
static NativeMythicSounds mythicSounds;
static bool tradeNativeAvailable=false,tradeLocalAvailable=false,tradeChatFailed=false,tradeLinkFailed=false;
static bool tradeHoverAvailable=false;
static std::shared_ptr<const TradeAuction::WantedIndex> tradeWantedIndex;
static std::shared_ptr<const TradeAuction::LocalWatches> tradeLocalWatches;
static MythicQueue tradeDrops;
static MythicNotices tradeNotices;
static uintptr_t tradeZone=0;
static NativeWishingWell wishingWell;
static volatile LONG hideGold = 0;
static volatile LONG unbindLeft = 0;
static volatile LONG nameplateMask = 0;
static volatile LONG nameplateGate = 0;
static NameplateIndex nameplateIndex;
static PartyReportQueue partyReports;
static const char* reportStatus = "";
struct PendingHit { uintptr_t unit, damage; int32_t hp; bool valid; };
static WindowsCompat::ThreadData<PendingHit> pendingHit;

static bool CopyMemoryChecked(uintptr_t address, void* destination, size_t length) {
    if (address < 0x10000 || length > 4096 || address > UINTPTR_MAX - length) return false;
    __try { std::memcpy(destination, reinterpret_cast<const void*>(address), length); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

#include "Native/Catalog.inl"
static void Fault(const char* text) {
    std::lock_guard<std::recursive_mutex> lock(stateGate);
    meter.Fail(text);
    accuracy.Close();
    InterlockedExchange(&accuracyCollecting, 0);
    cursorCombat.Reset();
    MeterOverlayCursorCombat(0);
    bankSort.Reset();
    inventorySort.Reset();
    loadouts.Reset();
    history.Pause(true);
    InterlockedExchange(&collecting, 0);
    nextSnapshot = 0;
}

static bool ExpandMenu(uintptr_t menu, uintptr_t frame, uintptr_t back) {
    NativeReader reader(image, CopyMemoryChecked, LookupLabel);
    const auto size = image + 0x27fed0;
    const auto location = image + 0x27fc60;
    if (reader.Pointer(reader.Pointer(menu) + 0xac) != size || reader.Pointer(reader.Pointer(frame) + 0xac) != size || reader.Pointer(reader.Pointer(back) + 0xa4) != location) return false;
    int32_t menuWidth = 0, frameWidth = 0, backX = 0;
    if (!reader.Read(menu + 0xf8, menuWidth) || !reader.Read(frame + 0xf8, frameWidth) || !reader.Read(back + 0xf0, backX) || menuWidth != 172 || frameWidth != 172 || backX != 15) return false;
    const int32_t extra = MeterOverlayLeaderboardEnabled() ? 39 : 0;
    const int32_t dimension[] = {172,279+extra}, point[] = {15,230+extra};
    using Setter = void (__thiscall*)(void*, const int32_t*, bool);
    reinterpret_cast<Setter>(size)(reinterpret_cast<void*>(menu), dimension, true);
    reinterpret_cast<Setter>(size)(reinterpret_cast<void*>(frame), dimension, true);
    reinterpret_cast<Setter>(location)(reinterpret_cast<void*>(back), point, true);
    return true;
}

#include "Native/Geometry.inl"
extern "C" void __fastcall CharacterSheetVisualDraw(uintptr_t visual,uintptr_t,uintptr_t event,SheetQuad area) {
    using Draw = void (__thiscall*)(void*,void*,SheetQuad);
    const auto original = reinterpret_cast<Draw>(CharacterSheetVisualOriginal);
    NativeReader reader(image,CopyMemoryChecked,LookupLabel);
    if (!characterSheet.DrawVisual(reader,image,visual,event,area,original)) original(reinterpret_cast<void*>(visual),reinterpret_cast<void*>(event),area);
}

static bool SafeSendParty(uintptr_t chat,const char* text) {
    __try { return SendNativePartyLine(image + 0x1ffca0,chat,text); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static void UpdateReports(const NativeReader& reader,bool shown,uint64_t now) {
    std::lock_guard<std::recursive_mutex> lock(stateGate);
    ReportContext destination;
    const bool available = shown && reader.PartyChat(destination);
    MeterReport request;
    if (MeterOverlayTakeReport(&request)) {
        if (!available) reportStatus = "Join a party to send a report.";
        else if (!(request.recipient == destination)) reportStatus = "Report cancelled: party changed before submission.";
        else if (!partyReports.Start(request,destination,now)) reportStatus = "Please wait before sending another report.";
        else reportStatus = "Sending to party /g...";
    }
    if (partyReports.Pending()) {
        if (!available) { partyReports.Cancel(); reportStatus = "Report cancelled: party or connection unavailable."; }
        else {
            const char* line = partyReports.Next(destination,now);
            if (!partyReports.Pending()) reportStatus = "Report cancelled: party or character changed.";
            else if (line) {
                const bool sent = SafeSendParty(destination.identity[4],line);
                partyReports.Sent(sent,now);
                if (!sent) reportStatus = "Report stopped: chat submission failed.";
                else if (!partyReports.Pending()) reportStatus = "Report submitted to party /g.";
            }
        }
    }
    MeterOverlayReportState(available,partyReports.Pending() || partyReports.CoolingDown(now),reportStatus,&destination);
}

extern "C" uintptr_t __cdecl LootLabelDispatch(const HookRegisters* registers) {
    const DWORD error = GetLastError();
    uintptr_t next = reinterpret_cast<uintptr_t>(LootLabelOriginal);
    if (InterlockedCompareExchange(&ready,0,0) && InterlockedCompareExchange(&hideGold,0,0)) {
        NativeReader reader(image,CopyMemoryChecked,LookupLabel);
        if (reader.IsGold(registers->esi)) next = image + 0x86f17;
    }
    SetLastError(error);
    return next;
}

extern "C" uintptr_t __cdecl LeftClickFallbackDispatch(const HookRegisters* registers) {
    const DWORD error = GetLastError();
    const NativeReader reader(image,CopyMemoryChecked,LookupLabel);
    const bool enabled = InterlockedCompareExchange(&ready,0,0) && InterlockedCompareExchange(&unbindLeft,0,0);
    const auto next = LeftClickFallbackTarget(reader,image,registers->esi,enabled,reinterpret_cast<uintptr_t>(LeftClickFallbackOriginal));
    SetLastError(error);
    return next;
}

static uintptr_t VisibleControlAt(uintptr_t root,const int32_t* point) {
    using HitTest = uintptr_t (__thiscall*)(void*,const int32_t*,bool);
    __try { return reinterpret_cast<HitTest>(image + 0x281540)(reinterpret_cast<void*>(root),point,true); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static bool OverlayInput(float x,float y,bool menuLayer) {
    NativeReader reader(image,CopyMemoryChecked,LookupLabel);
    if (!std::isfinite(x) || !std::isfinite(y) || x < 0 || y < 0 || x > 1 || y > 1 || !reader.InWorld()) return false;
    const uintptr_t root = reader.Pointer(image + 0x533e20);
    int32_t width = 0,height = 0;
    if (!root || !reader.Read(root + 0xf8,width) || !reader.Read(root + 0xfc,height) || width < 1 || height < 1 || width > 16384 || height > 16384) return false;
    const int32_t point[] = {static_cast<int32_t>(x * width),static_cast<int32_t>(y * height)};
    return reader.OverlayInput(VisibleControlAt(root,point),menuLayer);
}

static bool SetQuestLogTitle(uintptr_t label,const char* text) {
    struct GameString {
        uint32_t length;
        char text[32];
    } value{};
    value.length=static_cast<uint32_t>(std::strlen(text));
    if (value.length>=sizeof(value.text)) return false;
    std::memcpy(value.text,text,value.length+1);
    const GameString* argument=&value;
    using SetText=void (__thiscall*)(void*,const GameString* const*);
    __try {
        reinterpret_cast<SetText>(image+NativeQuestLog::LabelSetText)(reinterpret_cast<void*>(label),&argument);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool QuestLogInput(float x,float y,bool) {
    const auto panel=questLog.Panel();
    if (!panel || !std::isfinite(x) || !std::isfinite(y) || x<0 || y<0 || x>1 || y>1) return false;
    const NativeReader reader(image,CopyMemoryChecked,LookupLabel);
    const auto ui=reader.Pointer(image+0x5314b0),root=reader.Pointer(image+0x533e20);
    int32_t width=0,height=0;
    const auto modal=ui ? reader.Pointer(ui+0x180) : 0;
    if (!reader.InWorld() || !questLog.AcceptsInput(reader,image,ui) ||
        !root || !reader.Read(root+0xf8,width) || !reader.Read(root+0xfc,height) || width<1 || height<1 || width>16384 || height>16384) return false;
    const int32_t point[]={static_cast<int32_t>(x*width),static_cast<int32_t>(y*height)};
    auto target=VisibleControlAt(root,point);
    if (target==ui || target==root) return !modal || modal==panel;
    for (unsigned depth=0;target && depth<24;++depth) {
        if (target==panel) return true;
        target=reader.Pointer(target+0x14);
    }
    return false;
}

extern "C" void __cdecl MeterNativeTradeClearHover() {
    if (!InterlockedCompareExchange(&ready,0,0) || !tradeHoverAvailable) return;
    const NativeReader reader(image,CopyMemoryChecked,LookupLabel);
    if (reader.Pointer(image+0x533e18)) TradeAuction::ClearNativeHover(image);
}

#include "Native/MouseLook.inl"
static AddonHotkeyState OverlayHotkey(unsigned key,unsigned modifiers,bool activation) {
    NativeReader reader(image,CopyMemoryChecked,LookupLabel);
    return NativeHotkeys(reader,image).Check(key,modifiers,activation);
}

static bool PanelInput(float x,float y,unsigned offset,bool background,bool closeOnly = false) {
    NativeReader reader(image,CopyMemoryChecked,LookupLabel);
    if (!std::isfinite(x) || !std::isfinite(y) || x < 0 || y < 0 || x > 1 || y > 1 || !reader.InWorld()) return false;
    const uintptr_t ui = reader.Pointer(image + 0x5314b0), root = reader.Pointer(image + 0x533e20), sheet = reader.Pointer(ui + offset);
    int32_t width = 0, height = 0;
    if (!root || !sheet || reader.Pointer(ui+0x180) || !reader.Read(root + 0xf8,width) || !reader.Read(root + 0xfc,height) || width < 1 || height < 1 || width > 16384 || height > 16384) return false;
    const int32_t point[] = {static_cast<int32_t>(x * width),static_cast<int32_t>(y * height)};
    uintptr_t node = VisibleControlAt(root,point);
    if (closeOnly && offset == 0x23c) return NativeBankSort::Navigation(reader,image,node);
    if (background && !closeOnly && reader.OverlayInput(node,false)) return true;
    bool close = false;
    for (unsigned depth = 0; node && depth < 24; ++depth) {
        if (node == sheet) return !closeOnly || close;
        if (closeOnly) { const auto name = reader.String(node+0x10,96); close = close || name == "Close" || name == "Cancel" || name == "CloseBox"; }
        node = reader.Pointer(node + 0x14);
    }
    return false;
}

static bool CharacterInput(float x,float y,bool) { return PanelInput(x,y,0x270,false); }
static bool BankInput(float x,float y,bool closeOnly) { return PanelInput(x,y,0x23c,true,closeOnly); }
static bool LoadoutInput(float x,float y,bool closeOnly) { return PanelInput(x,y,0x230,true,closeOnly); }

static void EnablePlayerPlate(uintptr_t stack) {
    __try {
        auto* options = reinterpret_cast<uint32_t*>(stack + 0x30);
        options[0] = options[1] = 0x01010101;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

extern "C" uintptr_t __cdecl NameplateDispatch(unsigned kind,const HookRegisters* registers) {
    const DWORD error = GetLastError();
    void* originals[] = {NameplateOptionsOriginal,NameplateCreateOriginal,NameplateBarsOriginal,NameplateNameOriginal,NameplatePosseOriginal,NameplateRetireOriginal};
    uintptr_t next = kind < std::size(originals) ? reinterpret_cast<uintptr_t>(originals[kind]) : 0;
    const unsigned mask = static_cast<unsigned>(InterlockedCompareExchange(&nameplateMask,0,0));
    if (registers && InterlockedCompareExchange(&ready,0,0) && InterlockedCompareExchange(&nameplateGate,1,0)==0) {
        NativeReader reader(image,CopyMemoryChecked,LookupLabel);
        const uintptr_t stack = registers->esp + 8;
        if (kind == 5) nameplateIndex.Forget(registers->edi);
        else if (kind == 1) {
            const auto unit = reader.Pointer(stack + 8);
            nameplateIndex.Remember(registers->eax,mask ? NativeNameplates(reader,image).Classify(unit) : NameplateKind::Other);
        } else if (mask & 1u) {
            if (kind == 0) {
                const auto type = NativeNameplates(reader,image).Classify(registers->ebx);
                nameplateIndex.Remember(reader.Pointer(registers->edi + 0xf4),type);
                if (type == NameplateKind::Player || type == NameplateKind::Self) EnablePlayerPlate(stack);
            } else if (kind >= 2 && kind <= 4) {
                const auto part = static_cast<NameplatePart>(kind - 2);
                if (!NameplateVisible(mask,nameplateIndex.Find(registers->esi),part)) {
                    const uintptr_t targets[] = {0x288e94,0x288ecc,0x288f04};
                    next = image + targets[kind - 2];
                }
            }
        }
        InterlockedExchange(&nameplateGate,0);
    }
    SetLastError(error);
    return next;
}

static void ObserveMythicCollection(const NativeReader& reader,uint64_t now) {
    static uint64_t next=0;
    if (now<next) return;
    next=now+1000;
    if (!tradeNativeAvailable || !MeterOverlayMythicCollectionEnabled()) return;
    const auto unit=reader.LocalAvatar();
    if (!unit) return;
    MythicCollection::Finds observed;
    const auto collect=[&](const std::vector<uintptr_t>& items) {
        for (const auto item:items) {
            if (!NativeMythicSounds::Mythic(reader,image,item)) continue;
            const auto definition=NativeBankSort::TradeDefinition(reader,item);
            if (FindBankDefinition(definition.c_str()))
                MythicCollection::Record(observed,std::string(TradeAuction::CanonicalDefinition(definition)),TradeAuction::ItemRollTier(reader,item));
        }
    };
    std::vector<uintptr_t> items;
    if (NativeBankSort::TradePage(reader,image,true,unit,items,false)) collect(items);
    if (NativeBankSort::TradePage(reader,image,false,unit,items)) collect(items);
    if (NativeLoadouts::CollectionEquipment(reader,image,unit,items)) collect(items);
    MeterOverlayMythicCollection(observed,image,&TradeAuction::Inflate);
}

#include "Native/Refresh.inl"
static void SyncMenuFrame(const NativeReader& reader) {
    const uintptr_t frame = reader.MenuFrame();
    uint32_t frameFlags = 0;
    const bool frameVisible = !MeterOverlayAddonsOpen();
    if (hiddenMenuFrame != frame) hiddenMenuFrame = 0;
    if (frame && reader.Read(frame + 0xb4, frameFlags) && (!frameVisible || hiddenMenuFrame == frame)) {
        using Visibility = void (__thiscall*)(void*, bool);
        if (((frameFlags & 8) != 0) != frameVisible) {
            reinterpret_cast<Visibility>(image + 0x280100)(reinterpret_cast<void*>(frame), frameVisible);
            hiddenMenuFrame = frameVisible ? 0 : frame;
        } else if (frameVisible) hiddenMenuFrame = 0;
    }
}

static void Observe(unsigned kind, const HookRegisters& registers) {
    NativeReader reader(image, CopyMemoryChecked, LookupLabel);
    if (kind == MeterAccuracyDispatch) {
        if (!InterlockedCompareExchange(&accuracyCollecting, 0, 0)) return;
        const auto roll = ReadAccuracyRoll(reader, image, registers.esp + 4, registers.eax, registers.ecx);
        if (!roll.character) return;
        std::lock_guard<std::recursive_mutex> lock(stateGate);
        if (InterlockedCompareExchange(&accuracyCollecting, 0, 0)) accuracy.Record(roll, WindowsCompat::Milliseconds());
        return;
    }
    if (kind >= 10 && kind <= 12) {
        std::lock_guard<std::recursive_mutex> lock(stateGate);
        if (kind == 10) wishingWell.Accepted(reader,image,registers.ebp,registers.esi,NativeWishingWell::UtcNow());
        else if (kind == 11) wishingWell.Finalized(reader,image,registers.edi,registers.eax,NativeWishingWell::UtcNow());
        else wishingWell.Logout();
        return;
    }
    if (kind == 8 || kind == 9) {
        std::lock_guard<std::recursive_mutex> lock(stateGate);
        const auto now=WindowsCompat::Milliseconds();
        if (kind==9) {
            mythicSounds.InventoryDrop(reader,image,registers.esi,now);
            if (tradeWantedIndex || tradeLocalWatches)
                tradeDrops.Ignore(registers.esi,reader.Pointer(registers.esi+0x114),now);
            return;
        }
        const auto object=registers.ebx;
        mythicSounds.Drop(reader,image,object,now);
        const bool market=tradeWantedIndex && now<tradeWantedIndex->expires && !tradeWantedIndex->definitions.empty();
        const bool personal=tradeLocalWatches && !tradeLocalWatches->empty();
        if ((!market && !personal) ||
            !tradeZone || !reader.InWorld() || tradeZone!=reader.Pointer(reader.Pointer(image+0x5314b0)+0x1b4)) return;
        bool own=false;
        uintptr_t ownerName=0;
        const auto item=NativeMythicSounds::OwnedGroundItem(reader,image,object,own,ownerName);
        if (!item) return;
        const auto definition=NativeBankSort::TradeDefinition(reader,item);
        const auto tier=personal ? TradeAuction::ItemRollTier(reader,item) : 0;
        const bool personalMatch=personal && tier && TradeAuction::MatchesLocalWatch(
            *tradeLocalWatches,definition,tier,[&](auto& roll) {
                return TradeAuction::ReadLocalRoll(reader,image,item,definition,tier,roll);
            });
        bool marketMatch=false;
        std::string signature;
        if (market) {
            const auto match=tradeWantedIndex->definitions.find(definition);
            if (match!=tradeWantedIndex->definitions.end() && TradeAuction::Tradable(reader,image,item)) {
                signature=TradeAuction::Signature(reader,image,item);
                marketMatch=match->second.count(signature)!=0;
            }
        }
        if ((!personalMatch && !marketMatch) || !tradeDrops.Push(object,item,now,false)) return;
        const auto* catalog=FindBankDefinition(definition.c_str());
        const std::string name=catalog ? catalog->label : "";
        char link[NativeLocalTextCapacity]{};
        bool copied=false,marketTracked=false;
        const auto itemLink=[&]() {
            if (!copied) CopyNativeItemLink(image+0x97a30,image+0x320925,item,link,tradeLinkFailed);
            copied=true;
            return link;
        };
        if (personalMatch && !tradeChatFailed)
            tradeNotices.Push(TradeAuction::LocalWatchNotice(itemLink(),name,tier),now);
        if (marketMatch) {
            const auto tracked=tradeWantedIndex->tracked.find(signature);
            if (tracked!=tradeWantedIndex->tracked.end()) for (const auto& offer:tracked->second) {
                if (offer.definition!=definition) continue;
                if (!tradeChatFailed) tradeNotices.Push(TradeAuction::TrackedNotice(itemLink(),name,offer),now);
                marketTracked=true;
            }
        }
        if (personalMatch || marketTracked) mythicSounds.TrackedDrop(reader,image,object,item,now);
        else if (marketMatch && !tradeChatFailed) tradeNotices.Push("Trade Auction: "+TradeAuction::ChatPhrase(name,"An item")+
            " dropped. Someone is looking for this exact item.",now);
        return;
    }
    if (kind == 0) {
        auto* local=pendingHit.Get();if(!local){Fault("Measurement stopped: thread data unavailable");return;}auto& pending=*local;
        pending = {};
        if (!InterlockedCompareExchange(&collecting, 0, 0)) return;
        pending.unit = registers.ebx;
        pending.damage = registers.ebp;
        pending.valid = reader.Read(pending.unit + 0x2f0, pending.hp);
        if (!pending.valid) Fault("Measurement stopped: HP sample unavailable");
        return;
    }
    if (kind == 1) {
        auto* local=pendingHit.Get();if(!local){Fault("Measurement stopped: thread data unavailable");return;}auto& pending=*local;
        const auto before = pending;
        pending = {};
        if (!before.valid || !InterlockedCompareExchange(&collecting, 0, 0)) return;
        if (before.unit != registers.ebx || before.damage != registers.ebp) { Fault("Measurement stopped: unmatched HP commit"); return; }
        MeterHit hit;
        hit.before = before.hp;
        if (!reader.Read(before.unit + 0x2f0, hit.after) || !reader.Read(before.damage + 0x38, hit.amount) || !reader.Read(before.damage + 0x40, hit.element) || !reader.Read(before.damage + 0x3e, hit.damageClass)) { Fault("Measurement stopped: damage unavailable"); return; }
        const auto source = reader.Pointer(before.damage + 0x2c);
        if (source == before.unit) return;
        hit.sourceId = reader.OwnerId(source);
        hit.targetId = reader.PlayerId(before.unit);
        if (!hit.targetId) hit.targetPetOwnerId = reader.OwnerId(before.unit);
        if (!hit.sourceId && !hit.targetId && !hit.targetPetOwnerId) return;
        hit.pet = hit.sourceId && !reader.PlayerId(source);
        std::lock_guard<std::recursive_mutex> lock(stateGate);
        const uint64_t now = WindowsCompat::Milliseconds();
        if (MeterOverlayCursorEnabled()) {
            cursorCombat.Hit(hit.sourceId,hit.targetId,hit.targetPetOwnerId,hit.before,hit.after,now);
            MeterOverlayCursorCombat(cursorCombat.Until());
        }
        if (!meter.Enabled()) return;
        uint8_t damageFlags = 0;
        hit.criticalKnown = reader.Read(before.damage + 0x41,damageFlags);
        hit.critical = hit.criticalKnown && (damageFlags & 1);
        const uintptr_t producer = reader.Pointer(before.damage + 0x30);
        hit.criticalSource = reader.CriticalSource(producer,hit.damageClass);
        const auto attacker=reader.Identity(source), target=reader.Identity(before.unit);
        hit.sourceKey=attacker.first; hit.sourceName=attacker.second;
        hit.targetKey=target.first; hit.targetName=target.second;
        const auto skill = reader.Skill(reader.Pointer(before.damage + 0x30));
        hit.skillKey = skill.first;
        hit.skillName = skill.second;
        meter.Hit(hit, now);
        history.Hit(hit, now);
        return;
    }
    if (kind == 2) {
        controller.Release();
        std::lock_guard<std::recursive_mutex> lock(stateGate);
        mythicSounds.Reset(reader,image);
        cursorCombat.Reset();
        MeterOverlayCursorCombat(0);
        bankSort.Reset();
        inventorySort.Reset();
        loadouts.Reset();
        meter.Zone();
        accuracy.Close();
        InterlockedExchange(&accuracyCollecting, 0);
        history.LeaveZone();
        inWorld = false;
        uiPrepared = false;
        nextRoster = nextSnapshot = 0;
        pendingHit.ReleaseCurrent();
        InterlockedExchange(&collecting, 0);
        reportStatus = partyReports.Pending() ? "Report cancelled by map transition." : "";
        partyReports.Cancel();
        MeterOverlayWorld(false);
        return;
    }
    if (kind == 3) {
        if (!(registers.eax & 255)) Fault("Client reported a sync error; reset meter after recovery");
        return;
    }
    if (kind == 5) { MeterOverlayInvalidate(); return; }
    if (kind == 13) { moveLayout.BeginFrame(reader,image,registers.ecx,SetMoveGeometry); return; }
    if (kind == 4) {
        if (!uiPrepared || !reader.InWorld()) RefreshUi(reader);
        MeterOverlayMoveSettings(nullptr,&moveLayout.Frame());
        static SallySam::Tracker vendors;
        MeterOverlaySallySam(vendors.Update(reader,image,MeterOverlaySallySamEnabled(),WindowsCompat::Milliseconds()));
        MeterOverlayEndFrame();
        SyncMenuFrame(reader);
        uiPrepared = false;
        return;
    }
    const uintptr_t ui = reader.Pointer(image + 0x5314b0);
    if (!ui) return;
    if (kind == 6) {
        const uintptr_t control = reader.Pointer(registers.esp + 8);
        if (control == ui) {
            RefreshUi(reader);
            uiPrepared = true;
            moveLayout.BeforeChildren(reader,image,control,SetMoveGeometry,MovePendingLayout);
            return;
        }
        if (uiPrepared) moveLayout.BeforeChildren(reader,image,control,SetMoveGeometry,MovePendingLayout);
        if (!uiPrepared || !control || control != reader.UiForeground()) return;
        const uintptr_t graphics = reader.Pointer(image + 0x533a44);
        const auto device = reinterpret_cast<IDirect3DDevice9*>(reader.Pointer(graphics + 0x1c));
        MeterOverlayLayer(device,AddonUiLayer::Meter);
    } else if (kind == 7 && uiPrepared) {
        AddonUiLayer layer;
        if (registers.edi == reader.Pointer(ui + 0x22c)) layer = AddonUiLayer::Hotbar;
        else if (registers.edi == reader.Pointer(ui + 0x26c)) layer = AddonUiLayer::Effects;
        else if (registers.edi == reader.Pointer(ui + 0x1dc)) layer = AddonUiLayer::Menu;
        else if (registers.edi == reader.Pointer(ui + 0x270)) layer = AddonUiLayer::CharacterSheet;
        else if (registers.edi == reader.Pointer(ui + 0x23c)) layer = AddonUiLayer::Bank;
        else if (registers.edi == reader.Pointer(ui + 0x230)) layer = AddonUiLayer::Inventory;
        else if (registers.edi && registers.edi == questLog.Panel()) layer = AddonUiLayer::QuestLog;
        else return;
        if (!reader.InWorld()) return;
        if (layer == AddonUiLayer::CharacterSheet) {
            const auto frame = MeterOverlayCharacterSheetEnabled() ? characterSheet.Frame(reader,image,WindowsCompat::Milliseconds()) : CharacterSheetFrame{};
            MeterOverlayCharacterSheet(&frame);
        }
        if (layer==AddonUiLayer::Inventory && tradeNativeAvailable && MeterOverlayTradeEnabled()) {
            static uintptr_t currency=0;
            bool held=false;
            const auto storage=NativeBankSort::TradeStorage(reader,image,held);
            MeterOverlayTradeGeometry(NativeBankSort::TradeGeometry(reader,image,currency),storage,held,image,&TradeAuction::Inflate);
        }
        if (layer == AddonUiLayer::Effects) {
            if (!MoveProjectionTarget) DrawEffectTimers(reader);
            return;
        }
        const uintptr_t graphics = reader.Pointer(image + 0x533a44);
        const auto device = reinterpret_cast<IDirect3DDevice9*>(reader.Pointer(graphics + 0x1c));
        MeterOverlayLayer(device,layer);
    }
}

extern "C" void __cdecl MeterDispatch(unsigned kind, const HookRegisters* registers) {
    const DWORD error = GetLastError();
    if (InterlockedCompareExchange(&ready, 0, 0)) {
        try { Observe(kind, *registers); }
        catch (...) {
            if (kind == MeterAccuracyDispatch) {
                InterlockedExchange(&accuracyCollecting, 0);
                InterlockedExchange(&accuracyAvailable, 0);
            } else {
                try { Fault("Measurement stopped: observer failure"); }
                catch (...) { InterlockedExchange(&collecting, 0); }
            }
        }
    }
    SetLastError(error);
}

#include "Native/Registration.inl"
static BOOL CALLBACK InitializeAddon() {
    wchar_t executable[32768]{};
    const DWORD chars = GetModuleFileNameW(nullptr, executable, static_cast<DWORD>(std::size(executable)));
    if (!chars || chars >= std::size(executable)) return TRUE;
    const std::filesystem::path path(executable);
    if (_wcsicmp(path.filename().c_str(), L"DungeonRunners.exe") != 0) return TRUE;
    std::filesystem::path status;
    try {
        const auto directory = path.parent_path();
        const auto addon = directory / L"Addons" / L"DamageMeter";
        std::filesystem::create_directories(addon);
        status = addon / L"status.txt";
        const auto archive = ArchiveMeterReports(directory, addon / L"reports", [](const auto& file) { return FileHash(file, WindowsHash::Sha256Algorithm, 32); });
        const auto digest = FileHash(path, WindowsHash::Sha256Algorithm, 32);
        if (!ClientImageCompatible(path)) throw std::runtime_error("Required client code or layout differs; addon disabled");
        if (!VerifyCatalog(directory)) throw std::runtime_error("Skill data identity differs; addon disabled");
        image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const NativeReader reader(image,CopyMemoryChecked,LookupLabel);
        tradeNativeAvailable=TradeAuction::SupportsNativeItemView(reader,image);
        tradeLocalAvailable=tradeNativeAvailable && TradeAuction::SupportsLocalRolls(reader,image);
        tradeHoverAvailable=TradeAuction::SupportsNativeHover(reader,image);
        const bool mouseLookCompatible = MouseLookProfileMatches(reader,image);
        const bool enhancedZoomCompatible = EnhancedZoomProfileMatches(reader,image);
        const bool chatTimestampsCompatible = ChatTimestampProfileMatches(reader,image);
        questLogTitleAvailable=Matches({NativeQuestLog::LabelSetText,
            "53568bf18b4c240c8b098d86bc00000085c974048b19eb0233db85c9740583c104eb05",nullptr,nullptr}) &&
            Matches({0x1610,"56578bf885db767d8d7305c1ee0446c1e604",nullptr,nullptr});
        const auto settings = (addon / L"ui.ini").u8string();
        mythicSounds.Configure(directory / L"Addons" / L"MythicDropSounds");
        wishingWell.Configure(directory / L"Addons" / L"WishingWellTracker");
        history.Open(addon / L"history.bin");
        if (!MeterOverlayStart(settings.c_str())) throw std::runtime_error("UI initialization failed; addon disabled");
        MeterOverlayTradeLocalAvailable(tradeLocalAvailable);
        MeterOverlayWorld(false);
        MeterOverlayInputTest(OverlayInput);
        MeterOverlayQuestLogInputTest(QuestLogInput);
        MeterOverlayHotkeyTest(OverlayHotkey);
        MeterOverlayCharacterInputTest(CharacterInput);
        MeterOverlayBankInputTest(BankInput);
        MeterOverlayLoadoutInputTest(LoadoutInput);
        InterlockedExchange(&nameplateMask,static_cast<LONG>(MeterOverlayNameplates()));
        if (!InstallHooks()) throw std::runtime_error("Native hook validation failed; addon disabled");
        bool accuracyInstalled = false;
        try { accuracyInstalled = InstallAccuracyHook(); } catch (...) {}
        InterlockedExchange(&accuracyAvailable, accuracyInstalled ? 1 : 0);
        if (MeterOverlayUnbindInstalled()) {
            static NativePatchSet leftClickPatch;
            const NativePatchSpec spec{reinterpret_cast<void*>(image+0x2aad0),reinterpret_cast<void*>(LeftClickFallbackHook),
                &LeftClickFallbackOriginal,"8b4c2404575156e804f5ffff84c07403895e5cc20400",5};
            const bool valid = Matches({0x2aaa0,"8bc32b465c3dc800000076378b463483f8017507b869000000eb0985c07511b86a000000568bcfe8c4f1ffff84c07510",nullptr,nullptr});
            MeterOverlayUnbindAvailable(valid && leftClickPatch.Install(&spec,1));
            InterlockedExchange(&unbindLeft,MeterOverlayUnbindEnabled() ? 1 : 0);
        }
        bool mouseLookInstalled = false;
        if (MeterOverlayMouseLookInstalled()) {
            static NativePatchSet mouseLookPatches;
            MouseLookSelectContinue = image + 0x2a9f8;
            MouseLookSelectExit = image + 0x2aa99;
            const NativePatchSpec specs[] = {
                {reinterpret_cast<void*>(image + 0x2a9f0),reinterpret_cast<void*>(MouseLookSelectHook),&MouseLookSelectGateway,"85ff0f84a1000000807e78000f8480000000807e7a00740d",8},
                {reinterpret_cast<void*>(image + 0x2a2b0),reinterpret_cast<void*>(MouseLookClickHook),&MouseLookClickOriginal,"83ec0853558b6c241456578bf86a008bc5e80ac004008b0d",5},
                {reinterpret_cast<void*>(image + 0x2ee930),reinterpret_cast<void*>(MouseLookRightHook),&MouseLookRightOriginal,"33c038818d0000000f95c0c3",8}
            };
            mouseLookInstalled = mouseLookCompatible && mouseLookPatches.Install(specs,std::size(specs));
            MeterOverlayMouseLookAvailable(mouseLookInstalled);
        }
        MeterOverlayEnhancedZoomAvailable(MeterOverlayMouseLookInstalled() && enhancedZoom.Install(reader,image,enhancedZoomCompatible));
        const bool chatTimestampsInstalled = MeterOverlayMouseLookInstalled() && ChatTimestampNative::Install(image,chatTimestampsCompatible);
        MeterOverlayChatTimestampsAvailable(chatTimestampsInstalled);
        std::ofstream output(status, std::ios::trunc);
        output << "Addons loaded inside DungeonRunners.exe\nClient SHA256: " << digest << "\nHooks: " << std::size(hooks) << "\nSkill labels: " << std::size(SkillLabels) << "\nZone definitions: " << std::size(DungeonZones) << "\n";
        output << "Accuracy hook: " << (accuracyInstalled ? "installed" : "unavailable") << '\n';
        output << "Mouse look hooks: " << (mouseLookInstalled ? "installed" : "unavailable") << '\n';
        output << "Enhanced zoom hooks: " << (enhancedZoom.Available() ? "installed" : "unavailable") << '\n';
        output << "Chat timestamps hook: " << (chatTimestampsInstalled ? "installed" : "unavailable") << '\n';
        HMODULE ownModule = nullptr;
        wchar_t ownPath[32768]{};
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&InitializeAddon), &ownModule) && GetModuleFileNameW(ownModule, ownPath, static_cast<DWORD>(std::size(ownPath))))
            output << "Addon SHA256: " << FileHash(ownPath, WindowsHash::Sha256Algorithm, 32) << "\nAddon base: " << std::hex << reinterpret_cast<uintptr_t>(ownModule) << std::dec << '\n';
        SYSTEMTIME now{};
        GetSystemTime(&now);
        output << "Process: " << GetCurrentProcessId() << "\nStarted UTC: " << now.wYear << '-' << now.wMonth << '-' << now.wDay << 'T' << now.wHour << ':' << now.wMinute << ':' << now.wSecond << "\n";
        output << "Crash archive: copied=" << archive.copied << " existing=" << archive.existing << " skipped=" << archive.skipped << " errors=" << archive.errors << "\n";
    } catch (const std::exception& error) {
        if (!status.empty()) { std::ofstream output(status, std::ios::trunc); output << error.what() << '\n'; }
    } catch (...) {}
    return TRUE;
}

extern "C" BOOL WINAPI DungeonRunnersAddonsInitialize(uint32_t version) {
    if (version != DungeonRunnersAddonsApiVersion) return FALSE;
    try { bootstrap.Run(InitializeAddon); } catch (...) { return FALSE; }
    return InterlockedCompareExchange(&ready, 0, 0) ? TRUE : FALSE;
}

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {if(!pendingHit.Initialize())return FALSE;if(!mouseLookReleasing.Initialize()){pendingHit.Shutdown();return FALSE;}}
    if (reason == DLL_THREAD_DETACH) {pendingHit.ReleaseCurrent();mouseLookReleasing.ReleaseCurrent();}
    if (reason == DLL_PROCESS_DETACH) { InterlockedExchange(&ready, 0); InterlockedExchange(&collecting, 0); pendingHit.Shutdown();mouseLookReleasing.Shutdown(); }
    return TRUE;
}
