#pragma once
#include "rules.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <iomanip>
#include <istream>
#include <ostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

struct LoadoutSlot { unsigned id, type; const char* name; };
inline constexpr std::array<LoadoutSlot,10> LoadoutSlots{{
    {10,10,"Main hand"},{11,11,"Off hand"},{5,5,"Head"},{6,6,"Chest"},{8,8,"Shoulders"},
    {2,2,"Hands"},{7,7,"Feet"},{1,1,"Amulet"},{3,3,"Ring 1"},{4,3,"Ring 2"}
}};
inline int LoadoutSlotIndex(unsigned id) {
    for (size_t i=0;i<LoadoutSlots.size();++i) if (LoadoutSlots[i].id==id) return static_cast<int>(i);
    return -1;
}
struct LoadoutRef {
    std::string key, name;
    unsigned type=0;
    bool twoHanded=false;
    bool Fits(size_t slot) const {
        return slot<LoadoutSlots.size() && !key.empty() &&
            (type==LoadoutSlots[slot].type || (slot==1 && type==10 && !twoHanded));
    }
};
struct LoadoutBinding {
    unsigned slot=0;
    std::string key, name;
    bool operator==(const LoadoutBinding& b) const { return slot==b.slot && key==b.key; }
};
struct LoadoutSkill {
    std::string key, name;
    unsigned slot=0, rank=0;
};
struct Loadout {
    std::string name;
    std::array<LoadoutRef,10> slots{};
    bool hotbarSaved=false;
    std::vector<LoadoutBinding> hotbar;
    bool Valid() const {
        if (name.empty() || name.size()>80 || name.find_first_of("\r\n\t")!=std::string::npos) return false;
        bool any=false;
        for (size_t i=0;i<slots.size();++i) {
            const auto& ref=slots[i];
            if (ref.key.empty()) continue;
            if (!ref.Fits(i) || ref.key.size()>8192 || ref.name.empty() || ref.name.size()>256) return false;
            any=true;
        }
        if ((!hotbarSaved && !hotbar.empty()) || hotbar.size()>32) return false;
        std::set<unsigned> bindings;
        std::set<std::string> skills;
        for (const auto& binding:hotbar) {
            if (!binding.slot || binding.slot>255 || !bindings.insert(binding.slot).second || binding.key.size()>256 || binding.name.size()>256 ||
                binding.key.find_first_of("\r\n\t")!=std::string::npos || binding.name.find_first_of("\r\n\t")!=std::string::npos ||
                (binding.key.empty() ? !binding.name.empty() : binding.name.empty() || !skills.insert(binding.key).second)) return false;
        }
        return any && !(slots[0].twoHanded && !slots[1].key.empty());
    }
};
struct LoadoutHotbarPlan {
    std::vector<LoadoutBinding> changes;
    std::string error;
};
namespace EquipmentPlan {
struct Binding { RuleText key; unsigned slot; };
struct Choice { RuleText key; int slot; unsigned type,twoHanded,allowed; };
struct Goal { RuleText key; unsigned type; };
inline RuleText Text(const std::string& value) { return {value.data(),value.size()}; }
extern "C" int dr_hotbar(const Binding*,size_t,const Binding*,size_t,const Binding*,size_t,uint32_t*);
extern "C" int dr_select_gear(const Goal*,const Choice*,size_t,int*);
}

inline LoadoutHotbarPlan PlanLoadoutHotbar(const Loadout& goal,const std::vector<LoadoutBinding>& current,const std::vector<LoadoutSkill>& learned) {
    LoadoutHotbarPlan plan;
    if (!goal.Valid()) { plan.error="Saved loadout is invalid."; return plan; }
    if (!goal.hotbarSaved) return plan;
    std::vector<EquipmentPlan::Binding> wanted,assigned,skills;
    for (const auto& value:goal.hotbar) wanted.push_back({EquipmentPlan::Text(value.key),value.slot});
    for (const auto& value:current) assigned.push_back({EquipmentPlan::Text(value.key),value.slot});
    for (const auto& value:learned) skills.push_back({EquipmentPlan::Text(value.key),value.rank});
    uint32_t mask=0;
    const auto status=EquipmentPlan::dr_hotbar(wanted.data(),wanted.size(),assigned.data(),assigned.size(),skills.data(),skills.size(),&mask);
    if (status<0) plan.error="A saved hotbar slot is unavailable.";
    else if (status>0) plan.error="Missing learned skill: "+goal.hotbar.at(status-1).name;
    else for (size_t i=0;i<goal.hotbar.size();++i) if (mask&(1u<<i)) plan.changes.push_back(goal.hotbar[i]);
    return plan;
}
inline bool WriteLoadouts(std::ostream& out,const std::string& owner,const std::vector<Loadout>& sets) {
    if (owner.empty() || owner.size()>256 || sets.size()>12) return false;
    for (const auto& set:sets) if (!set.Valid()) return false;
    out<<"Loadouts 2 "<<std::quoted(owner)<<' '<<sets.size()<<'\n';
    for (const auto& set:sets) {
        out<<std::quoted(set.name)<<'\n';
        for (const auto& ref:set.slots) out<<ref.type<<' '<<ref.twoHanded<<' '<<std::quoted(ref.name)<<' '<<std::quoted(ref.key)<<'\n';
        out<<set.hotbarSaved<<' '<<set.hotbar.size()<<'\n';
        for (const auto& binding:set.hotbar) out<<binding.slot<<' '<<std::quoted(binding.name)<<' '<<std::quoted(binding.key)<<'\n';
    }
    return out.good();
}
inline bool ReadLoadouts(std::istream& in,const std::string& owner,std::vector<Loadout>& sets) {
    std::string bytes;
    char block[4096];
    while (in.read(block,sizeof(block)) || in.gcount()) {
        bytes.append(block,static_cast<size_t>(in.gcount()));
        if (bytes.size()>1024*1024) return false;
    }
    if (in.bad()) return false;
    std::istringstream input(bytes);
    std::string header, savedOwner;
    unsigned version=0,count=0;
    if (!(input>>header>>version>>std::quoted(savedOwner)>>count) || header!="Loadouts" || (version!=1 && version!=2) || savedOwner!=owner || count>12) return false;
    std::vector<Loadout> loaded(count);
    for (auto& set:loaded) {
        if (!(input>>std::quoted(set.name))) return false;
        for (auto& ref:set.slots) {
            unsigned two=0;
            if (!(input>>ref.type>>two>>std::quoted(ref.name)>>std::quoted(ref.key)) || two>1) return false;
            ref.twoHanded=two!=0;
            if (ref.key.empty() && (ref.type || two || !ref.name.empty())) return false;
        }
        if (version==2) {
            unsigned saved=0,bindings=0;
            if (!(input>>saved>>bindings) || saved>1 || bindings>32) return false;
            set.hotbarSaved=saved!=0;
            set.hotbar.resize(bindings);
            for (auto& binding:set.hotbar) if (!(input>>binding.slot>>std::quoted(binding.name)>>std::quoted(binding.key))) return false;
        }
        if (!set.Valid()) return false;
    }
    input>>std::ws;
    if (!input.eof()) return false;
    sets=std::move(loaded);
    return true;
}

struct LoadoutPosition {
    int inventory=-1, x=0, y=0, slot=-1;
    bool operator==(const LoadoutPosition& b) const { return inventory==b.inventory && x==b.x && y==b.y && slot==b.slot; }
};
struct LoadoutItem {
    LoadoutRef ref;
    LoadoutPosition at;
    int width=0,height=0;
    bool equippable=false;
};
struct LoadoutBag { int id=0,width=0,height=0; bool bank=false; };
struct LoadoutSnapshot {
    std::vector<LoadoutBag> bags;
    std::vector<LoadoutItem> items;
    LoadoutItem held;
    bool bankOpen=false;
    int Equipped(size_t slot) const {
        for (size_t i=0;i<items.size();++i) if (items[i].at.slot==static_cast<int>(slot)) return static_cast<int>(i);
        return -1;
    }
    bool Free(const LoadoutPosition& p,int width,int height) const {
        if (p.inventory<0 || p.inventory>=static_cast<int>(bags.size()) || width<1 || height<1) return false;
        const auto& bag=bags[p.inventory];
        if (p.x<0 || p.y<0 || p.x+width>bag.width || p.y+height>bag.height) return false;
        for (const auto& item:items) if (item.at.inventory==p.inventory && item.at.slot<0 &&
            p.x<item.at.x+item.width && item.at.x<p.x+width && p.y<item.at.y+item.height && item.at.y<p.y+height) return false;
        return true;
    }
    bool FindSpace(int width,int height,bool bank,int preferred,LoadoutPosition& result) const {
        if (bank && !bankOpen) return false;
        for (int pass=0;pass<(bank?2:1);++pass) for (size_t b=0;b<bags.size();++b) {
            const auto& bag=bags[b];
            if (bag.bank!=bank || (bank && ((bag.id==preferred)!=(pass==0)))) continue;
            uint32_t rows[32]{};
            for (const auto& item:items) {
                if (item.at.inventory!=static_cast<int>(b) || item.at.slot>=0) continue;
                if (item.width<1 || item.width>32 || item.height<1 || item.height>32 ||
                    item.at.x<0 || item.at.x>32-item.width || item.at.y<0 || item.at.y>32-item.height) return false;
                const auto mask=(UINT32_MAX>>(32-item.width))<<item.at.x;
                for (int y=item.at.y;y<item.at.y+item.height;++y) rows[y]|=mask;
            }
            const int cell=dr_space(rows,bag.width,bag.height,width,height);
            if (cell>=0) {
                result={static_cast<int>(b),cell%bag.width,cell/bag.width,-1};
                return true;
            }
        }
        return false;
    }
    bool Space(int width,int height,LoadoutPosition& result) const {
        return FindSpace(width,height,false,0,result);
    }
    bool BankSpace(int width,int height,int preferred,LoadoutPosition& result) const {
        return FindSpace(width,height,true,preferred,result);
    }
    bool Valid() const {
        if (bags.empty() || bags.size()>16 || items.size()>2048) return false;
        std::set<int> ids,slots;
        std::vector<std::vector<bool>> occupied;
        for (const auto& bag:bags) if (bag.width<1 || bag.height<1 || bag.width>32 || bag.height>32 || !ids.insert(bag.id).second) return false;
        for (const auto& bag:bags) occupied.emplace_back(static_cast<size_t>(bag.width*bag.height),false);
        for (size_t i=0;i<items.size();++i) {
            const auto& item=items[i];
            if (item.width<1 || item.height<1 || item.width>32 || item.height>32 || item.ref.key.empty()) return false;
            if (item.at.slot>=0) {
                if (item.at.slot>=10 || item.at.inventory!=-1 || !slots.insert(item.at.slot).second) return false;
            } else {
                if (item.at.inventory<0 || item.at.inventory>=static_cast<int>(bags.size())) return false;
                const auto& bag=bags[item.at.inventory];
                if (item.at.x<0 || item.at.y<0 || item.at.x+item.width>bag.width || item.at.y+item.height>bag.height || (bag.bank && !bankOpen)) return false;
                auto& cells=occupied[item.at.inventory];
                for (int y=item.at.y;y<item.at.y+item.height;++y) for (int x=item.at.x;x<item.at.x+item.width;++x) {
                    const auto cell=static_cast<size_t>(y*bag.width+x);
                    if (cells[cell]) return false;
                    cells[cell]=true;
                }
            }
        }
        return true;
    }
};
enum class LoadoutOperation { None, Unequip, Take, Equip, Put, Store };
struct LoadoutStep {
    LoadoutOperation operation=LoadoutOperation::None;
    LoadoutItem item;
    int slot=-1;
    LoadoutPosition destination;
};
struct LoadoutReturn {
    LoadoutItem item;
    int bank=-1;
};
struct LoadoutPlan {
    std::vector<LoadoutStep> steps;
    std::vector<LoadoutReturn> bankReturns;
    std::string error;
};
namespace EquipmentPlan {
struct Bag { int id,width,height; unsigned bank; };
struct Item { LoadoutPosition at; int width,height; unsigned twoHanded; int returnTo; };
struct Step { int index,slot; LoadoutPosition source,destination; };
static_assert(sizeof(Item)==32 && sizeof(Step)==40 && sizeof(Bag)==16);
extern "C" int dr_loadout(const Bag*,size_t,Item*,Item*,size_t,const int*,Step*,size_t);
}

inline LoadoutPlan PlanLoadout(LoadoutSnapshot state,const Loadout& goal,const std::vector<LoadoutReturn>& bankReturns={}) {
    LoadoutPlan plan;
    if (!goal.Valid() || !state.Valid()) { plan.error="Equipment data is unavailable."; return plan; }
    if (!state.held.ref.key.empty()) { plan.error="Put down the item on your cursor first."; return plan; }
    std::array<int,10> wanted;
    EquipmentPlan::Goal slots[10];
    for (size_t i=0;i<goal.slots.size();++i) slots[i]={EquipmentPlan::Text(goal.slots[i].key),LoadoutSlots[i].type};
    std::vector<EquipmentPlan::Choice> candidates;
    candidates.reserve(state.items.size());
    for (const auto& item:state.items)
        candidates.push_back({EquipmentPlan::Text(item.ref.key),item.at.slot,item.ref.type,item.ref.twoHanded,item.equippable});
    const int blocked=EquipmentPlan::dr_select_gear(slots,candidates.data(),candidates.size(),wanted.data());
    if (blocked) { plan.error="Cannot equip: "+goal.slots.at(blocked-1).name; return plan; }
    std::set<int> used;
    std::string missing;
    for (size_t s=0;s<goal.slots.size();++s) {
        if (wanted[s]>=0) used.insert(wanted[s]);
        else if (!goal.slots[s].key.empty()) {
            if (!missing.empty()) missing+="\n";
            missing+=std::string(LoadoutSlots[s].name)+": "+goal.slots[s].name;
        }
    }
    if (!missing.empty()) { plan.error="Missing items:\n"+missing+(state.bankOpen ? "" : "\nOpen the bank to use stored items."); return plan; }
    std::vector<int> returnBank(state.items.size(),-1);
    for (const auto& entry:bankReturns) {
        int found=-1;
        for (size_t i=0;i<state.items.size();++i) if (state.items[i].ref.key==entry.item.ref.key && state.items[i].at==entry.item.at) { found=static_cast<int>(i); break; }
        if (found<0 || used.count(found) || !state.bankOpen) { plan.error="Equipment changed. Try again."; return plan; }
        returnBank[found]=entry.bank;
    }
    const auto markReturn=[&](int old,int replacement) {
        if (old<0 || replacement<0 || used.count(old)) return;
        const int bag=state.items[replacement].at.inventory;
        if (bag>=0 && state.bags[bag].bank) returnBank[old]=state.bags[bag].id;
    };
    for (size_t s=0;s<wanted.size();++s) if (wanted[s]>=0 && state.items[wanted[s]].at.slot!=static_cast<int>(s)) {
        const int current=state.Equipped(s);
        markReturn(current,wanted[s]);
    }
    if (wanted[0]>=0 && state.items[wanted[0]].ref.twoHanded) {
        const int off=state.Equipped(1);
        markReturn(off,wanted[0]);
    }
    if (wanted[1]>=0) {
        const int main=state.Equipped(0);
        if (main>=0 && state.items[main].ref.twoHanded) markReturn(main,wanted[1]);
    }
    for (size_t i=0;i<returnBank.size();++i) if (returnBank[i]>=0) plan.bankReturns.push_back({state.items[i],returnBank[i]});
    std::vector<EquipmentPlan::Bag> bags;
    for (const auto& bag:state.bags) bags.push_back({bag.id,bag.width,bag.height,bag.bank});
    std::vector<EquipmentPlan::Item> items;
    items.reserve(state.items.size());
    for (const auto& item:state.items)
        items.push_back({item.at,item.width,item.height,item.ref.twoHanded,returnBank[items.size()]});
    std::vector<EquipmentPlan::Item> scratch(items.size());
    // Each item returns at most once. Each slot can displace three items and take one.
    std::vector<EquipmentPlan::Step> steps(items.size()+4*wanted.size());
    const int count=EquipmentPlan::dr_loadout(bags.data(),bags.size(),items.data(),scratch.data(),items.size(),wanted.data(),steps.data(),steps.size());
    if (count<0) {
        plan.error=count==-1 ? "Make room in Inventory to switch this equipment." :
            count==-2 ? "Make room in the bank for the equipment being removed." : "Equipment data is unavailable.";
        return plan;
    }
    for (int i=0;i<count;++i) {
        const auto& step=steps[i];
        auto& item=state.items.at(step.index);
        item.at=step.source;
        const auto operation=step.slot<0 ? LoadoutOperation::Store :
            step.source.slot>=0 ? LoadoutOperation::Unequip : LoadoutOperation::Take;
        plan.steps.push_back({operation,item,step.slot,step.destination});
    }
    return plan;
}

struct LoadoutCommand {
    enum class Kind { None, Capture, Equip, Cancel } kind=Kind::None;
    Loadout set;
    std::string owner;
};
struct LoadoutFrame {
    bool visible=false, busy=false, bankOpen=false;
    float x=0,y=0,width=0,height=0;
    float titleX=0,titleY=0,titleWidth=0,titleHeight=0;
    std::string owner, character, message;
    unsigned completed=0;
    uint64_t response=0;
    bool captured=false;
    Loadout equipment;
};
