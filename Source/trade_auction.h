#pragma once
#include "rules.h"
#include "leaderboard.h"
#include <map>
#include <optional>

namespace TradeAuction {
using Value=Leaderboard::Json::Value;
struct Item {
    std::string definition,name,signature;
    std::vector<std::string> stats;
    unsigned rollTier=0;
};
struct Choice {
    uint32_t id=0;
    std::string definition,name;
    bool inventory=false;
    unsigned rollTier=0;
};
struct Capture {
    enum class Kind { None, Page, Item, Confirm, Character };
    Kind kind=Kind::None;
    bool inventory=false;
    uint32_t id=0, characterId=0;
};
struct Offer {
    std::string id,character,wanted;
    Item item;
    uint32_t revision=0;
    bool closed=false;
    std::string wantedDefinition,wantedSignature;
    std::vector<std::string> wantedOptions;
    bool WantedOnly() const { return item.definition.empty(); }
};
struct Page {
    std::vector<Offer> offers;
    std::string next;
    std::optional<unsigned> pageCount;
};
inline size_t PageCount(size_t entries,size_t pageSize) { return entries ? 1+(entries-1)/pageSize : 0; }
inline std::string PageLabel(size_t current,size_t total) {
    return std::to_string(current)+"/"+(total ? std::to_string(total) : "?");
}
inline constexpr size_t TrackLimit=12;
inline constexpr unsigned TierFromItemLevel(unsigned level) { return level>=100 && level<=102 ? level-99 : 0; }
inline std::string TierLabel(unsigned tier) { return tier>=1 && tier<=3 ? "Tier: "+std::to_string(tier) : "Tier: —"; }
inline unsigned WantedTier(const Offer& offer) {
    for (const auto& option:offer.wantedOptions)
        if (option.size()==12 && option.compare(0,11,"Roll tier: ")==0 && option.back()>='1' && option.back()<='3')
            return static_cast<unsigned>(option.back()-'0');
    return 0;
}
struct TrackedOffer {
    std::string id,definition,character,offered;
};
struct WantedIndex {
    std::map<std::string,std::set<std::string>> definitions;
    std::map<std::string,std::vector<TrackedOffer>> tracked;
    uint64_t expires=0;
};

inline RuleText Bytes(const std::string& value) { return {value.data(),value.size()}; }
inline bool Hex(const std::string& text,size_t length) {
    return text.size()==length && dr_trade_key(text.data(),text.size(),true);
}
inline bool Definition(const std::string& name) {
    return dr_trade_key(name.data(),name.size(),false);
}
inline bool CanTrack(const Offer& offer) {
    return !offer.closed && !offer.WantedOnly() && Hex(offer.id,32) &&
        Definition(offer.wantedDefinition) && Hex(offer.wantedSignature,64);
}
inline const Value& Require(const Value& object,const char* key,Value::Type type) {
    const auto* field=object.Find(key);
    if (!field || field->type!=type) throw std::runtime_error("Invalid Trade Auction response.");
    return *field;
}
inline std::string Text(const Value& field,size_t limit,bool allowEmpty=false) {
    if (field.type!=Value::Type::String || !dr_trade_text(Bytes(field.text),limit,allowEmpty))
        throw std::runtime_error("Invalid Trade Auction response text.");
    return field.text;
}
}

#include "trade_adapter.h"

namespace TradeAuction {
using RustAdapter::ReadPage;
using RustAdapter::Write;
}
