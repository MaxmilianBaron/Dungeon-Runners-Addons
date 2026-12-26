#pragma once
#include <cstddef>
#include <cstdint>

constexpr uint32_t RuleJsonNoNode = UINT32_MAX;
constexpr uint32_t RuleJsonNoKey = UINT32_MAX;
constexpr uint32_t RuleJsonNoText = UINT32_MAX;
constexpr size_t RuleJsonNodeLimit = 8192;

struct RuleJsonNode {
    uint32_t kind;
    uint32_t text_offset;
    uint32_t text_len;
    uint32_t key_offset;
    uint32_t key_len;
    uint32_t first_child;
    uint32_t next_sibling;
    uint32_t child_count;
};

struct RuleJsonDocument {
    uint32_t root;
    uint32_t node_count;
    uint32_t text_len;
};

extern "C" int dr_json_parse(const uint8_t*, size_t, RuleJsonNode*, size_t,
    uint8_t*, size_t, RuleJsonDocument*);
