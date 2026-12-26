#pragma once
#include <cstddef>
#include <cstdint>
#include "json_rules.h"
constexpr int32_t DR_TRADE_INVALID_CURSOR = -6;
constexpr int32_t DR_TRADE_SELECT_ITEM = -7;

// Status codes returned by the Trade Auction codec functions.
constexpr int32_t DR_TRADE_OK = 0;
constexpr int32_t DR_TRADE_INVALID = -1;
constexpr int32_t DR_TRADE_NODE_CAPACITY = -2;
constexpr int32_t DR_TRADE_TEXT_CAPACITY = -3;
constexpr int32_t DR_TRADE_BAD_ARGUMENT = -4;
constexpr int32_t DR_TRADE_OUTPUT_TOO_SMALL = -5;

// Limits mirroring Source/trade_auction.h.
constexpr size_t DR_TRADE_MAX_OFFERS = 6;
constexpr size_t DR_TRADE_MAX_WANTED_OPTIONS = 8;
constexpr size_t DR_TRADE_MAX_STATS = 28;

// A pointer+length view of a byte string. Used for Write inputs so that
// arbitrary std::string lengths are supported without copying.
struct DrText {
    const uint8_t* data;
    size_t len;
};

// A reference into the JSON text arena produced by dr_json_parse.
// The caller owns the text arena and must keep it alive while the
// referenced bytes are in use. All offsets are byte offsets.
struct DrTextRef {
    uint32_t offset;
    uint32_t len;
};

// Output item record. item_kind is 0 when the source "item" was null or
// absent, 1 when it was an object. String fields are references into the
// JSON text arena; stats_count entries of stats are valid.
struct DrItemOut {
    DrTextRef definition;
    DrTextRef name;
    DrTextRef signature;
    DrTextRef stats[DR_TRADE_MAX_STATS];
    uint32_t stats_count;
    uint32_t roll_tier;
    uint32_t item_kind;
};

// Output offer record. All string fields reference the JSON text arena.
// wanted_options_count entries of wanted_options are valid; entries whose
// label started with "Tier: " were filtered out during parsing.
struct DrOfferOut {
    DrTextRef id;
    DrTextRef character;
    DrTextRef wanted;
    DrTextRef wanted_definition;
    DrTextRef wanted_signature;
    DrTextRef wanted_options[DR_TRADE_MAX_WANTED_OPTIONS];
    uint32_t wanted_options_count;
    uint32_t revision;
    uint32_t closed;
    DrItemOut item;
};

// Output page record. offers_count entries of offers are valid.
// next references the JSON text arena (empty when len == 0).
// page_count is valid only when has_page_count != 0.
struct DrPageOut {
    DrOfferOut offers[DR_TRADE_MAX_OFFERS];
    uint32_t offers_count;
    DrTextRef next;
    uint32_t page_count;
    uint32_t has_page_count;
};

// Input item record for Write. All DrText fields are pointer+length views.
// stats points to an array of stats_count DrText views.
struct DrItemIn {
    DrText definition;
    DrText name;
    DrText signature;
    const DrText* stats;
    size_t stats_count;
    uint32_t roll_tier;
};

// Input offer record for Write. wanted_options points to an array of
// wanted_options_count DrText views.
struct DrOfferIn {
    DrText id;
    DrText character;
    DrText wanted;
    DrItemIn item;
    uint32_t revision;
    uint32_t closed;
    DrText wanted_definition;
    DrText wanted_signature;
    const DrText* wanted_options;
    size_t wanted_options_count;
};

extern "C" {

// Parses a Trade Auction JSON page into caller-provided storage.
//
// source/source_len: the JSON document bytes (borrowed for the call).
// nodes/node_capacity: scratch array of RuleJsonNode for the JSON parser.
// text/text_capacity: scratch byte arena for the JSON parser; on success
//   all strings in page reference this arena, which the caller must keep
//   alive and must not modify while the page is in use.
// page: output record, fully written on success.
//
// Returns DR_TRADE_OK on success, DR_TRADE_INVALID when the JSON or page
// data fails validation, DR_TRADE_NODE_CAPACITY / DR_TRADE_TEXT_CAPACITY
// when the scratch buffers are too small, or DR_TRADE_BAD_ARGUMENT for
// null pointers. No pointer is retained after this call returns.
int32_t dr_trade_read_page(
    const uint8_t* source, size_t source_len,
    RuleJsonNode* nodes, size_t node_capacity,
    uint8_t* text, size_t text_capacity,
    DrPageOut* page);

// Serializes an offer to a JSON object, mirroring TradeAuction::Write.
//
// offer: input record; all DrText fields are pointer+length views and may
//   have arbitrary lengths.
// output/output_capacity: caller-provided buffer for the serialized JSON.
// required: when the buffer is too small, receives the exact byte count
//   needed (not counting a terminating NUL; none is written).
//
// Returns DR_TRADE_OK on success, DR_TRADE_INVALID when the offer fails
// validation, DR_TRADE_OUTPUT_TOO_SMALL when output_capacity is insufficient
// (*required is set), or DR_TRADE_BAD_ARGUMENT for null pointers.
int32_t dr_trade_write_offer(
    const DrOfferIn* offer,
    uint8_t* output, size_t output_capacity,
    size_t* required);

}
