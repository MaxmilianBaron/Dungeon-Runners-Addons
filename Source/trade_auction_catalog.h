#pragma once
#include "bank_sort.h"
#include "trade_auction_watch.h"
#include <climits>
#include <map>
#include <optional>
#include <string_view>

namespace TradeAuction {
enum class CatalogGroup { All, Jewelry, Fighter, Ranger, Mage, Other };
enum class CatalogType {
    All, Rings, Amulets, OneHanded, TwoHanded, Shields, Pistols, Crossbows, Shotguns, Cannons, Wands, Staves,
    BodyArmor, Helmets, Shoulders, Gloves, Boots, Potions, Scrolls, QuestItems, Other
};

inline constexpr const char* GroupNames[]={"All Items","Jewelry","Fighter","Ranger","Mage","Other"};
inline constexpr const char* TypeNames[]={
    "All Types","Rings","Amulets","1H Weapons","2H Weapons","Shields","Pistols","Crossbows","Shotguns","Cannons","Wands","Staves",
    "Body Armor","Helmets","Shoulders","Gloves","Boots","Potions","Scrolls","Quest Items","Other Items"
};
struct CatalogSection {
    CatalogGroup group;
    CatalogType type;
};

struct SearchRow {
    unsigned item, first, count;
    const char* name;
    CatalogSection section;
};
#include "trade_search.generated.h"

struct CatalogItem {
    const BankCatalogEntry* entry;
    std::string_view rarity;
    std::vector<const TradeRollRecipe*> recipes;
    std::string searchName;
    CatalogSection section;
};

inline const std::vector<CatalogItem>& SortedCatalog() {
    static const auto entries=[] {
        std::vector<CatalogItem> sorted;
        sorted.reserve(std::size(SearchRows));
        for (const auto& row : SearchRows) {
            const auto first = CatalogRecipeIds + row.first;
            const auto& recipe = TradeRollRecipes[*first];
            sorted.push_back({&BankItemCatalog[row.item], recipe.rarity, {}, row.name, row.section});
            auto& variants = sorted.back().recipes;
            variants.reserve(row.count);
            for (unsigned i = 0; i < row.count; ++i)
                variants.push_back(&TradeRollRecipes[first[i]]);
        }
        return sorted;
    }();
    return entries;
}

inline std::string VariantMaterial(const BankCatalogEntry& entry) {
    std::string_view material=entry.family;
    material=material.substr(0,material.find('_'));
    if (material.size()>6 && (material.substr(material.size()-6)=="mythic" ||
        material.substr(material.size()-6)=="unique")) material.remove_suffix(6);
    if (material.empty()) return {};
    std::string label(material);
    if (label.front()>='a' && label.front()<='z') label.front()=static_cast<char>(label.front()-'a'+'A');
    return label;
}

inline const TradeRollOption* RollChoice(unsigned group,unsigned number) {
    const auto& slot=TradeRollGroups[group];
    return number && number<=slot.count ? &TradeRollOptions[slot.first+number-1] : nullptr;
}

inline int ShieldBlockEffect(std::string_view effect,unsigned tier,unsigned quality) {
    const auto end=std::end(TradeBlockEffects);
    const auto found=std::lower_bound(std::begin(TradeBlockEffects),end,effect,
        [](const TradeBlockEffect& row,std::string_view key){return row.effect<key;});
    return found!=end && effect==found->effect ? found->values[(quality==7 ? 3u : 0u)+tier-1] : 0;
}

namespace RollRules {
using Range=TradeRuleRange;
using Roll=TradeRuleRoll;
struct Slot { const Roll* data; size_t count; };
extern "C" bool dr_compatible(Range,const Slot*,const unsigned*);
extern "C" void dr_block_range(Range,const Slot*,const unsigned*,const int*,unsigned,int*,int*);

inline std::array<Slot,6> Slots(const TradeRollRecipe& recipe,unsigned quality) {
    static_assert(std::size(TradeUniqueRules)==std::size(TradeRollOptions));
    static_assert(std::size(TradeMythicRules)==std::size(TradeRollOptions));
    const auto* rows=quality==7 ? TradeMythicRules : TradeUniqueRules;
    std::array<Slot,6> slots{};
    for (size_t i=0;i<slots.size();++i) {
        const auto& group=TradeRollGroups[recipe.slots[i]];
        if (group.count) slots[i]={rows+group.first,group.count};
    }
    return slots;
}
}
inline bool CompatibleRolls(const TradeRollRecipe& recipe,const std::array<unsigned,6>& chosen) {
    return RollRules::dr_compatible({recipe.low,recipe.high},RollRules::Slots(recipe,5).data(),chosen.data());
}
inline std::string ShieldBlockLabel(const TradeRollRecipe& recipe,unsigned tier,const std::array<unsigned,6>& chosen) {
    int minimum=0,maximum=0,base[3]{};
    const auto& fixed=TradeFixedEffectSets[recipe.fixedSet];
    const unsigned quality=std::string_view(recipe.rarity)=="Mythic" ? 7 : 5;
    for (unsigned level=1;level<=3;++level)
        for (unsigned i=0;i<fixed.count;++i)
            base[level-1]+=ShieldBlockEffect(TradeFixedEffectIds[fixed.first+i],level,quality);
    RollRules::dr_block_range({recipe.low,recipe.high},RollRules::Slots(recipe,quality).data(),chosen.data(),base,tier,&minimum,&maximum);
    return std::to_string(minimum)+(minimum==maximum ? "" : "–"+std::to_string(maximum))+"%";
}

inline std::optional<LocalWatch> MakeLocalWatch(const TradeRollRecipe& recipe,unsigned tier,
    const std::array<unsigned,6>& chosen) {
    if (!recipe.exact || tier<1 || tier>3 || !CompatibleRolls(recipe,chosen)) return std::nullopt;
    const std::string_view rarity=recipe.rarity;
    const unsigned quality=rarity=="Mythic" ? 7 : rarity=="Unique" ? 5 : 0;
    const auto& fixed=TradeFixedEffectSets[recipe.fixedSet];
    LocalWatch watch{{std::string(CanonicalDefinition(recipe.item)),tier,quality,{}},{}};
    if (const auto* armor=FindArmorRating(watch.roll.definition))
        watch.roll.defense=DefenseRating(*armor,tier,quality);
    watch.roll.effects.assign(TradeFixedEffectIds+fixed.first,TradeFixedEffectIds+fixed.first+fixed.count);
    for (size_t i=0;i<recipe.slots.size() && recipe.slots[i];++i) {
        const auto group=recipe.slots[i];
        const auto* option=RollChoice(group,chosen[i]);
        if (!option || !option->effect) return std::nullopt;
        if (*option->effect) watch.roll.effects.emplace_back(option->effect);
        watch.labels.push_back(std::string(TradeRollGroups[group].label)+" · "+option->label);
    }
    if (*recipe.fixed) {
        std::string_view bonuses=recipe.fixed;
        constexpr std::string_view separator=" · ";
        std::string line="Fixed Bonuses";
        while (!bonuses.empty()) {
            const auto end=bonuses.find(separator);
            const auto bonus=bonuses.substr(0,end);
            if (line.size()+separator.size()+bonus.size()<=192) {
                line.append(separator);
                line.append(bonus);
            }
            if (end==std::string_view::npos) break;
            bonuses.remove_prefix(end+separator.size());
        }
        watch.labels.push_back(std::move(line));
    }
    std::sort(watch.roll.effects.begin(),watch.roll.effects.end());
    if (!watch.roll.Valid() ||
        std::any_of(watch.labels.begin(),watch.labels.end(),[](const auto& label){return label.size()>192;}))
        return std::nullopt;
    return watch;
}
}
