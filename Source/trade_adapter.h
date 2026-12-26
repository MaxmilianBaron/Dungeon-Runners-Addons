#pragma once
#include "trade_rules.h"
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace TradeAuction::RustAdapter {
inline DrText View(const std::string& value) {
    return {reinterpret_cast<const uint8_t*>(value.data()),value.size()};
}

inline std::string Text(const std::vector<unsigned char>& arena,DrTextRef ref) {
    if (!ref.len) return {};
    if (ref.offset==RuleJsonNoText || ref.len>arena.size() || ref.offset>arena.size()-ref.len)
        throw std::runtime_error("Invalid Trade Auction response text.");
    return std::string(reinterpret_cast<const char*>(arena.data()+ref.offset),ref.len);
}

inline DrItemIn ItemIn(const Item& item,std::vector<DrText>& stats) {
    stats.clear();
    for (const auto& value:item.stats) stats.push_back(View(value));
    return {View(item.definition),View(item.name),View(item.signature),
        stats.empty() ? nullptr : stats.data(),stats.size(),item.rollTier};
}

inline DrOfferIn OfferIn(const Offer& offer,std::vector<DrText>& stats,std::vector<DrText>& options) {
    auto item=ItemIn(offer.item,stats);
    options.clear();
    for (const auto& value:offer.wantedOptions) options.push_back(View(value));
    return {View(offer.id),View(offer.character),View(offer.wanted),item,offer.revision,
        offer.closed ? 1u : 0u,View(offer.wantedDefinition),View(offer.wantedSignature),
        options.empty() ? nullptr : options.data(),options.size()};
}

inline Page ReadPage(std::string_view source) {
    if (source.empty() || source.size()>Leaderboard::BodyLimit)
        throw std::runtime_error("Invalid Trade Auction response.");
    std::vector<RuleJsonNode> nodes(std::min(RuleJsonNodeLimit,source.size()));
    std::vector<unsigned char> text(source.size());
    DrPageOut raw{};
    const auto status=dr_trade_read_page(reinterpret_cast<const uint8_t*>(source.data()),source.size(),
        nodes.data(),nodes.size(),text.data(),text.size(),&raw);
    if (status==DR_TRADE_INVALID_CURSOR) throw std::runtime_error("Invalid Trade Auction page.");
    if (status!=DR_TRADE_OK) throw std::runtime_error("Invalid Trade Auction response.");
    Page page;
    page.offers.reserve(raw.offers_count);
    for (uint32_t i=0;i<raw.offers_count;++i) {
        const auto& record=raw.offers[i];
        Offer offer;
        offer.id=Text(text,record.id);
        offer.character=Text(text,record.character);
        offer.wanted=Text(text,record.wanted);
        offer.wantedDefinition=Text(text,record.wanted_definition);
        offer.wantedSignature=Text(text,record.wanted_signature);
        offer.revision=record.revision;
        offer.closed=record.closed!=0;
        if (record.item.item_kind) {
            offer.item.definition=Text(text,record.item.definition);
            offer.item.name=Text(text,record.item.name);
            offer.item.signature=Text(text,record.item.signature);
            offer.item.rollTier=record.item.roll_tier;
            for (uint32_t n=0;n<record.item.stats_count;++n)
                offer.item.stats.push_back(Text(text,record.item.stats[n]));
        }
        for (uint32_t n=0;n<record.wanted_options_count;++n)
            offer.wantedOptions.push_back(Text(text,record.wanted_options[n]));
        page.offers.push_back(std::move(offer));
    }
    page.next=Text(text,raw.next);
    if (raw.has_page_count) page.pageCount=raw.page_count;
    return page;
}

inline std::string Write(const Offer& offer) {
    std::vector<DrText> stats,options;
    const auto input=OfferIn(offer,stats,options);
    size_t required=0;
    auto status=dr_trade_write_offer(&input,nullptr,0,&required);
    if (status==DR_TRADE_SELECT_ITEM) throw std::runtime_error("Select a wanted item.");
    if (status!=DR_TRADE_OUTPUT_TOO_SMALL || !required)
        throw std::runtime_error("Invalid control in offer.");
    std::string output(required,'\0');
    status=dr_trade_write_offer(&input,reinterpret_cast<uint8_t*>(output.data()),required,&required);
    if (status!=DR_TRADE_OK) throw std::runtime_error("Invalid control in offer.");
    output.resize(required);
    return output;
}
}
