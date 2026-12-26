#pragma once
#include "trade_auction.h"
#include "watch_rules.h"
#include <array>
#include "trade_variants.generated.h"
#include <windows.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string_view>

namespace TradeAuction {
inline constexpr size_t WatchEffectLimit=DR_WATCH_MAX_EFFECTS;
static_assert(TrackLimit==DR_WATCH_MAX_WATCHES);

inline std::string_view CanonicalDefinition(std::string_view definition) {
    const auto end=std::end(TradeItemAliases);
    const auto alias=std::lower_bound(std::begin(TradeItemAliases),end,definition,
        [](const TradeItemAlias& item,std::string_view key){return item.definition<key;});
    return alias!=end && definition==alias->definition ? alias->canonical : definition;
}

inline const TradeArmorRating* FindArmorRating(std::string_view definition) {
    definition=CanonicalDefinition(definition);
    const auto end=std::end(TradeArmorRatings);
    const auto found=std::lower_bound(std::begin(TradeArmorRatings),end,definition,
        [](const TradeArmorRating& item,std::string_view key){return item.definition<key;});
    return found!=end && definition==found->definition ? found : nullptr;
}

inline unsigned DefenseRating(const TradeArmorRating& armor,unsigned tier,unsigned quality) {
    return armor.ratings[(quality==7 ? 3u : 0u)+tier-1];
}

struct LocalRoll {
    std::string definition;
    unsigned tier=0, quality=0;
    std::vector<std::string> effects;
    unsigned defense=0;

    bool operator==(const LocalRoll& other) const {
        return definition==other.definition && tier==other.tier && quality==other.quality &&
            defense==other.defense && effects==other.effects;
    }
    bool Valid() const;
};

struct LocalWatch {
    LocalRoll roll;
    std::vector<std::string> labels;
};
using LocalWatches=std::vector<LocalWatch>;

namespace WatchCodec {
using Effects=std::array<DrWatchText,WatchEffectLimit>;
using Labels=std::array<DrWatchText,DR_WATCH_MAX_LABELS>;

inline DrWatchText View(std::string_view text) {
    return {reinterpret_cast<const uint8_t*>(text.data()),text.size()};
}
inline std::string_view String(const DrWatchText& text) {
    return {reinterpret_cast<const char*>(text.data),text.len};
}
template<class Field> inline std::string Copy(const Field& text) {
    return {reinterpret_cast<const char*>(text.data),text.len};
}

inline int32_t Canonicalize(void*,const DrWatchText* text,DrWatchText* canonical) noexcept {
    *canonical=View(CanonicalDefinition(String(*text)));
    return DR_WATCH_OK;
}
inline int32_t Armor(void*,const DrWatchText* text,uint32_t tier,uint32_t quality,uint32_t* defense) noexcept {
    if (!tier || tier>3) return DR_WATCH_INVALID;
    const auto* rating=FindArmorRating(String(*text));
    if (!rating) return DR_WATCH_ARMOR_NOT_FOUND;
    *defense=DefenseRating(*rating,tier,quality);
    return DR_WATCH_OK;
}

inline bool Read(std::string_view data,LocalWatches& parsed) {
    if (data.empty() || data.size()>DR_WATCH_BODY_LIMIT) return false;
    const DrWatchHooks hooks{nullptr,Canonicalize,Armor};
    auto result=std::make_unique<DrWatchListOut>();
    std::vector<RuleJsonNode> nodes(std::min(RuleJsonNodeLimit,data.size()));
    std::vector<uint8_t> text(data.size());
    if (dr_watch_open(View(data).data,data.size(),nodes.data(),nodes.size(),text.data(),text.size(),
                      &hooks,result.get())!=DR_WATCH_OK) return false;
    parsed.clear();
    parsed.reserve(result->watches_count);
    for (uint32_t i=0;i<result->watches_count;++i) {
        const auto& src=result->watches[i];
        LocalWatch watch;
        watch.roll.definition=Copy(src.roll.definition);
        watch.roll.tier=src.roll.tier;
        watch.roll.quality=src.roll.quality;
        watch.roll.defense=src.roll.defense;
        for (uint32_t j=0;j<src.roll.effects_count;++j) watch.roll.effects.push_back(Copy(src.roll.effects[j]));
        for (uint32_t j=0;j<src.labels_count;++j) watch.labels.push_back(Copy(src.labels[j]));
        parsed.push_back(std::move(watch));
    }
    return true;
}

inline bool Roll(const LocalRoll& roll,Effects& storage,DrWatchRollIn& output) {
    if (roll.effects.size()>storage.size()) return false;
    std::transform(roll.effects.begin(),roll.effects.end(),storage.begin(),View);
    output={View(roll.definition),roll.tier,roll.quality,roll.defense,storage.data(),roll.effects.size()};
    return true;
}

inline bool Write(const LocalWatches& watches,std::string& data) {
    if (watches.size()>TrackLimit) return false;
    struct Storage { Effects effects; Labels labels; };
    std::vector<Storage> strings(watches.size());
    std::vector<DrWatchIn> records(watches.size());
    for (size_t i=0;i<watches.size();++i) {
        const auto& watch=watches[i];
        auto& fields=strings[i];
        DrWatchRollIn roll{};
        if (!Roll(watch.roll,fields.effects,roll) || watch.labels.size()>fields.labels.size()) return false;
        std::transform(watch.labels.begin(),watch.labels.end(),fields.labels.begin(),View);
        records[i]={roll,fields.labels.data(),watch.labels.size()};
    }
    const DrWatchListIn list{records.data(),records.size()};
    size_t size=0;
    if (dr_watch_save(&list,nullptr,nullptr,0,&size)!=DR_WATCH_OUTPUT_TOO_SMALL || size>DR_WATCH_BODY_LIMIT)
        return false;
    data.resize(size);
    return dr_watch_save(&list,nullptr,reinterpret_cast<uint8_t*>(data.data()),data.size(),&size)==DR_WATCH_OK;
}
}

inline bool LocalRoll::Valid() const {
    WatchCodec::Effects storage;
    DrWatchRollIn roll{};
    return WatchCodec::Roll(*this,storage,roll) && dr_watch_roll_valid(&roll)==DR_WATCH_OK;
}

template<class ReadRoll>
bool MatchesLocalWatch(const LocalWatches& watches,const std::string& definition,unsigned tier,ReadRoll read) {
    const auto canonical=CanonicalDefinition(definition);
    const auto candidate=[&](const LocalWatch& watch) {
        return watch.roll.definition==canonical && watch.roll.tier==tier;
    };
    const auto first=std::find_if(watches.begin(),watches.end(),candidate);
    if (first==watches.end()) return false;
    LocalRoll actual;
    return read(actual) && std::any_of(first,watches.end(),[&](const LocalWatch& watch) {return watch.roll==actual;});
}

inline int WatchLevelDelta(unsigned quality) {
    return quality==7 ? TradeMythicLevelDelta : TradeUniqueLevelDelta;
}

inline const char* WatchModifierEffect(const std::string& definition) {
    const auto end=std::end(TradeModifierEffects);
    const auto found=std::lower_bound(std::begin(TradeModifierEffects),end,definition,
        [](const TradeModifierEffect& item,const std::string& key){return item.definition<key;});
    return found!=end && definition==found->definition ? found->effect : nullptr;
}

class LocalWatchList {
    std::filesystem::path path;
    std::shared_ptr<const LocalWatches> watches;
    bool ready=false;

    bool Save(const LocalWatches& next) const {
        std::string data;
        if (!WatchCodec::Write(next,data)) return false;
        auto pending=path;
        pending+=L".pending";
        std::ofstream output(pending,std::ios::binary|std::ios::trunc);
        output.write(data.data(),static_cast<std::streamsize>(data.size()));
        output.close();
        return output.good() && MoveFileExW(pending.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
    }

public:
    void Open(const std::filesystem::path& directory) {
        watches.reset();
        ready=false;
        if (directory.empty()) return;
        path=directory/L"watchlist.json";
        std::error_code error;
        const bool exists=std::filesystem::exists(path,error);
        if (error) return;
        if (!exists) { ready=true; return; }
        const auto size=std::filesystem::file_size(path,error);
        if (error || !size || size>DR_WATCH_BODY_LIMIT) return;
        std::ifstream input(path,std::ios::binary);
        std::string data(static_cast<size_t>(size),'\0');
        if (!input.read(data.data(),static_cast<std::streamsize>(data.size()))) return;
        LocalWatches parsed;
        if (!WatchCodec::Read(data,parsed)) return;
        if (!parsed.empty()) watches=std::make_shared<const LocalWatches>(std::move(parsed));
        ready=true;
    }

    bool Ready() const { return ready; }
    std::shared_ptr<const LocalWatches> Snapshot() const { return watches; }
    bool Contains(const LocalRoll& roll) const {
        return watches && std::any_of(watches->begin(),watches->end(),[&](const LocalWatch& entry){return entry.roll==roll;});
    }
    const char* Toggle(const LocalWatch& watch) {
        if (!ready) return "The private watch list could not be loaded.";
        if (!watch.roll.Valid()) return "Choose an exact tier and every roll.";
        LocalWatches next=watches ? *watches : LocalWatches{};
        const auto found=std::find_if(next.begin(),next.end(),[&](const LocalWatch& entry){return entry.roll==watch.roll;});
        const bool remove=found!=next.end();
        if (remove) next.erase(found);
        else {
            if (next.size()>=TrackLimit) return "Remove a private watch first.";
            next.push_back(watch);
        }
        auto updated=next.empty() ? nullptr : std::make_shared<const LocalWatches>(next);
        if (!Save(next)) return "The private watch list could not be saved.";
        watches=std::move(updated);
        return remove ? "Private watch removed." : "Tracking this roll privately.";
    }
};
}
