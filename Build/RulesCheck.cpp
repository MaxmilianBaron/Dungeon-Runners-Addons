#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <cassert>
#include "../Source/bank_sort.h"
#include "../Source/overlay_protocol.h"
#include "../Source/loadouts.h"
#include "../Source/rules.h"

#include "../Source/meter_history_io.h"
#include "../Source/trade_auction_watch.h"
#include "../Source/cooldown_timers.h"
#include "../Source/move_layout.h"
#include "../Source/character_sheet.h"
#include "../Source/sally_sam.h"

static void CheckBoardAndLayout() {
    const auto board=Leaderboard::Parse(
        R"({"rows":[{"name":"Hero","class":"Mage","level":100,"rating":1.25}],"generated_at":123,"stale":true})",
        Leaderboard::Feed::Week);
    assert(board.stale && board.generated==123 && board.rows.size()==1);
    const auto& row=board.rows.front();
    assert(row.name=="Hero" && row.characterClass=="Mage" && row.rating==1.25);
    assert(Leaderboard::Duration(90061)=="1d 1h 1m");
    assert(FormatCooldown(90,true)=="3.0" && FormatCooldown(90,false)=="3");
    int32_t critical=0;
    assert(SheetCritical(1,17,-33,41,-59,5,critical) && critical==404);
    const SallySam::Rect rect{10,10,150,150};
    assert(rect.Valid());
    MoveLayoutSettings before,after;
    before.panels[0]=StoreMoveRect(0,{120,90,240,64},1920,1080);
    std::stringstream settings;
    assert(before.Write(settings) && after.Load(settings));
    std::istringstream oversized(settings.str()+std::string(65536,' '));
    assert(!after.Load(oversized));
    const auto& panel=after.panels[0];
    assert(panel.custom && panel.x==before.panels[0].x && panel.y==before.panels[0].y);
}

static void CheckTradeCodec() {
    using namespace TradeAuction;
    const auto page=ReadPage(R"({"offers":[],"pageCount":2,"next":""})");
    assert(page.offers.empty() && page.pageCount==2 && page.next.empty());
    bool rejected=false;
    try { ReadPage(R"({"offers":[],"next":"bad"})"); }
    catch (const std::runtime_error&) { rejected=true; }
    assert(rejected);
    assert(dr_watch_list_out_size()==sizeof(DrWatchListOut));
    LocalWatch watch{{"item.shield",2,7,{std::string(64,'a'),std::string(64,'f')},5533},
        {"Fire","Quote \" test","Back\\slash"}};
    std::string data;
    LocalWatches result;
    assert(WatchCodec::Write({watch},data) && WatchCodec::Read(data,result));
    assert(result.size()==1 && result.front().roll==watch.roll && result.front().labels==watch.labels);
    assert(!WatchCodec::Read(data.substr(0,data.find_last_of('}')),result));
    assert(!WatchCodec::Write(LocalWatches(TrackLimit+1,watch),data));
    watch.roll.effects.resize(WatchEffectLimit+1);
    assert(!watch.roll.Valid() && !WatchCodec::Write({watch},data));
}

static void CheckHistory() {
    PlayerRow player{};
    player.characterId=7;
    player.skillCount=player.targetCount=1;
    PetRow pet{};
    pet.key=42;
    pet.data.characterId=7;
    SkillRow skill{};
    TargetRow target{};
    target.detailCount=1;
    DetailRow detail{};
    auto valid=[&]{return dr_meter_view(1.0,&player,1,&pet,1,&skill,1,&target,1,&detail,1);};
    assert(valid());
    detail.skill=1;
    assert(!valid());
    detail.skill=0;
    pet.data.characterId=8;
    assert(!valid());
    pet.data.characterId=7;
    target.detailFirst=UINT32_MAX;
    assert(!valid());
}

static void CheckLoadout() {
    LoadoutSnapshot snapshot;
    snapshot.bankOpen=true;
    snapshot.bags={{1,2,1,false},{2,2,1,true}};
    LoadoutRef sword{"sword","Sword",10,false}, shield{"shield","Shield",11,false}, bow{"bow","Bow",10,true};
    snapshot.items={{sword,{-1,0,0,0},1,1,true},{shield,{-1,0,0,1},1,1,true},{bow,{1,0,0,-1},1,1,true}};
    Loadout goal;
    goal.name="Ranged";
    goal.slots[0]=bow;
    goal.hotbarSaved=true;
    goal.hotbar={{1,"a","A"},{2,"",""}};
    const std::vector<LoadoutBinding> current={{1,"b","B"},{2,"c","C"}};
    const LoadoutSkill skill{"a","A",1,1};
    assert(PlanLoadoutHotbar(goal,current,{skill}).changes==goal.hotbar);
    assert(!PlanLoadoutHotbar(goal,current,{skill,skill}).error.empty());
    assert(PlanLoadoutHotbar(goal,{{1,"a","A"}},{skill}).changes.empty());
    auto plan=PlanLoadout(snapshot,goal);
    assert(plan.error.empty() && plan.steps.size()==5 && plan.bankReturns.size()==2);
    assert(plan.steps[0].operation==LoadoutOperation::Unequip && plan.steps[0].slot==0);
    assert(plan.steps[1].operation==LoadoutOperation::Store && plan.steps[1].destination.x==1);
    assert(plan.steps[2].operation==LoadoutOperation::Unequip && plan.steps[2].slot==1);
    assert(plan.steps[3].operation==LoadoutOperation::Take && plan.steps[3].item.ref.key=="bow");
    assert(plan.steps[4].operation==LoadoutOperation::Store && plan.steps[4].destination.x==0);
    snapshot.bags[0].width=1;
    plan=PlanLoadout(snapshot,goal);
    assert(!plan.error.empty() && plan.steps.empty());
}

static void CheckBank() {
    BankLayout source;
    source.pages.push_back({1,5,2});
    BankItem item;
    item.id=1; item.quantity=1; item.width=item.height=2;
    item.position={0,0,0};
    source.items.push_back(item);
    item.id=2; item.width=1; item.position.x=2;
    source.items.push_back(item);
    auto target=source;
    target.items[0].position.x=1;
    target.items[1].position.x=0;
    auto plan=BankPlanMoves(source,target,{0,1});
    assert(plan.error.empty() && !plan.steps.empty());
    auto replay=source;
    for (const auto& step:plan.steps) assert(ApplyBankStep(replay,step));
    assert(replay==target);
    source.pages[0].width=target.pages[0].width=3;
    plan=BankPlanMoves(source,target,{0,1});
    assert(!plan.error.empty() && plan.steps.empty());
}

int main() {
    CheckBoardAndLayout();
    CheckTradeCodec();
    CheckBank();
    CheckHistory();
    CheckLoadout();
    const char cursor[]="123.0123456789abcdef0123456789abcdef";
    assert(dr_trade_cursor({cursor,sizeof(cursor)-1}) && !dr_trade_cursor({cursor,sizeof(cursor)-2}));
    assert(dr_offer({cursor+4,32},1,{"axe",3},{nullptr,0},true));
    assert(!dr_offer({cursor+4,32},1,{"axe",3},{nullptr,0},false));
    unsigned settings[11]={1,1,30,45,0,1};
    assert(dr_settings(settings,6) && settings[8]==1 && settings[10]==1);
    const int page[]={-1,-1,-1,-1};
    const BankShape shapes[]={{1,1}};
    const BankSearch search{{2,2},{1,1},{1,1},0,0};
    uint64_t best=UINT64_MAX;
    assert(dr_bank_scratch(page,&search,shapes,1,&best)==1 && best==1);
    assert(dr_history_hash(2166136261u,"hello",5)==0x4f9f2cabu);
    CriticalHits sample{1,1,1,0,1,0,0,0};
    HitStatistics history{};
    dr_record_hit(&history,256,true,false);
    assert(dr_valid_critical(&sample,1) && dr_valid_stats(&history,&sample,1,1.0));
    assert(!dr_valid_stats(&history,&sample,1,2.0));

    CriticalHits counts{};
    HitStatistics values{};
    dr_critical(&counts,1,false,true);
    dr_critical(&counts,2,true,true);
    dr_record_hit(&values,41,true,false);
    dr_record_hit(&values,17,true,true);
    dr_record_hit(&values,9,false,false);
    assert(counts.known==2 && counts.weapon==1 && counts.total==1 && counts.reflectedHits==1);
    assert(values.normal.amount==26 && values.normal.lowest==9 && values.normal.highest==17);
    assert(values.critical.hits==1 && values.critical.amount==41);
    ArmorPiece pieces[5]={{2,2},{3,4},{2,3},{},{1,1}};
    unsigned width=0,height=0;
    dr_armor_layout(pieces,&width,&height);
    assert(width==5 && height==6 && pieces[4].x==3 && pieces[4].y==3);
    LoadoutSnapshot snapshot;
    snapshot.bags={{1,4,3,false},{2,4,3,true},{3,4,3,true}};
    snapshot.bankOpen=true;
    LoadoutPosition result;
    assert(snapshot.BankSpace(2,2,3,result) && result.inventory==2);
    for (unsigned bits=0;bits<4096;++bits) {
        snapshot.items.clear();
        int cells[12];
        for (int i=0;i<12;++i) {
            cells[i]=-1;
            if (!(bits&(1u<<i))) continue;
            LoadoutItem item;
            item.at={0,i%4,i/4,-1};
            item.width=item.height=1;
            snapshot.items.push_back(item);
            cells[i]=i;
        }
        for (int w=1;w<=4;++w) for (int h=1;h<=3;++h) {
            int first=-1;
            for (int i=0;i<12;++i) {
                bool free=snapshot.Free({0,i%4,i/4,-1},w,h);
                assert(free==dr_fits(cells,4,3,i%4,i/4,w,h,-1));
                if (free && first<0) first=i;
            }
            assert(snapshot.Space(w,h,result)==(first>=0));
            if (first>=0) assert(result.x+4*result.y==first && result.inventory==0);
        }
    }
    assert(dr_trade_key("a.b-1",5,false) && !dr_trade_key("a.b-1",5,true));
}
