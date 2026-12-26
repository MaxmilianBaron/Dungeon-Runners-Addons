#pragma once

#include "json_rules.h"

// Borrowed inputs and caller-owned output for Rules/watch_codec.rs.
// Negative values are errors.
#define DR_WATCH_OK 0
#define DR_WATCH_INVALID (-1)
#define DR_WATCH_NODE_CAPACITY (-2)
#define DR_WATCH_TEXT_CAPACITY (-3)
#define DR_WATCH_BAD_ARGUMENT (-4)
#define DR_WATCH_OUTPUT_TOO_SMALL (-5)
#define DR_WATCH_TOO_LARGE (-6)
/* Positive result used only by DrWatchArmorRatingFn. */
#define DR_WATCH_ARMOR_NOT_FOUND 1

/* Limits from TradeAuction::LocalWatchList and LocalRoll. */
#define DR_WATCH_MAX_WATCHES 12
#define DR_WATCH_MAX_EFFECTS 24
#define DR_WATCH_MAX_LABELS 8
#define DR_WATCH_DEFINITION_LIMIT 192
#define DR_WATCH_EFFECT_LIMIT 64
#define DR_WATCH_LABEL_LIMIT 192
#define DR_WATCH_BODY_LIMIT 65536
#define DR_WATCH_MAX_DEFENSE 65535

/* A borrowed pointer+length byte string. len == 0 permits data == NULL. */
typedef struct DrWatchText {
    const uint8_t* data;
    size_t len;
} DrWatchText;

/* Fixed output strings. len is the number of valid bytes in data. */
typedef struct DrWatchDefinitionOut {
    uint8_t data[DR_WATCH_DEFINITION_LIMIT];
    uint32_t len;
} DrWatchDefinitionOut;

typedef struct DrWatchEffectOut {
    uint8_t data[DR_WATCH_EFFECT_LIMIT];
    uint32_t len;
} DrWatchEffectOut;

typedef struct DrWatchLabelOut {
    uint8_t data[DR_WATCH_LABEL_LIMIT];
    uint32_t len;
} DrWatchLabelOut;

/* Input roll for dr_watch_roll_valid and DrWatchIn. effects points to an array
 * of effects_count DrWatchText values. */
typedef struct DrWatchRollIn {
    DrWatchText definition;
    uint32_t tier;
    uint32_t quality;
    uint32_t defense;
    const DrWatchText* effects;
    size_t effects_count;
} DrWatchRollIn;

/* Input watch for Save. labels points to labels_count DrWatchText values. */
typedef struct DrWatchIn {
    DrWatchRollIn roll;
    const DrWatchText* labels;
    size_t labels_count;
} DrWatchIn;

/* Input list for Save. watches points to watches_count DrWatchIn values. */
typedef struct DrWatchListIn {
    const DrWatchIn* watches;
    size_t watches_count;
} DrWatchListIn;

/* Optional integration hooks. A NULL hooks pointer or callback field disables
 * that hook. The canonicalization callback returns DR_WATCH_OK and fills
 * canonical with a borrowed view valid for the outer codec call; the codec
 * copies it immediately after the callback returns. Any nonzero result rejects
 * the input. It must return the final canonical name.
 *
 * The armor callback receives the canonical definition. It returns
 * DR_WATCH_OK and sets defense when found, DR_WATCH_ARMOR_NOT_FOUND when there
 * is no entry, or DR_WATCH_INVALID to reject the document. If it is absent,
 * an omitted defense field becomes zero. */
typedef int32_t (*DrWatchCanonicalizeFn)(void* context,
    const DrWatchText* definition, DrWatchText* canonical);
typedef int32_t (*DrWatchArmorRatingFn)(void* context,
    const DrWatchText* definition, uint32_t tier, uint32_t quality,
    uint32_t* defense);

typedef struct DrWatchHooks {
    void* context;
    DrWatchCanonicalizeFn canonicalize;
    DrWatchArmorRatingFn armor_rating;
} DrWatchHooks;

/* Fixed output roll. String storage is owned by the record, not by the JSON
 * text arena. effects_count entries of effects are valid. */
typedef struct DrWatchRollOut {
    DrWatchDefinitionOut definition;
    uint32_t tier;
    uint32_t quality;
    uint32_t defense;
    DrWatchEffectOut effects[DR_WATCH_MAX_EFFECTS];
    uint32_t effects_count;
} DrWatchRollOut;

/* Fixed output watch. Labels preserve input order and duplicates. */
typedef struct DrWatchOut {
    DrWatchRollOut roll;
    DrWatchLabelOut labels[DR_WATCH_MAX_LABELS];
    uint32_t labels_count;
} DrWatchOut;

/* Fixed output list. watches_count entries of watches are valid. ready is 1
 * after a successful open and after dr_watch_list_init (including an empty
 * list), and 0 for a zero-initialized record or after failure. */
typedef struct DrWatchListOut {
    DrWatchOut watches[DR_WATCH_MAX_WATCHES];
    uint32_t watches_count;
    uint32_t ready;
} DrWatchListOut;

extern "C" {
/* Initialize an empty, ready list for the C++ Open missing-file case. */
int32_t dr_watch_list_init(DrWatchListOut* output);

/* Fixed record sizing for caller allocation. */
size_t dr_watch_list_out_size(void);
size_t dr_watch_watch_out_size(void);
size_t dr_watch_roll_out_size(void);

/* Validate a LocalRoll without canonicalizing it. Returns DR_WATCH_OK when
 * valid, DR_WATCH_INVALID for invalid data, or DR_WATCH_BAD_ARGUMENT for a
 * null roll/nested nonzero null view. */
int32_t dr_watch_roll_valid(const DrWatchRollIn* roll);

/* Parse one watchlist.json document. source is limited to 65,536 bytes.
 * nodes/node_capacity and text/text_capacity are scratch storage for the JSON
 * DOM; RuleJsonNodeLimit nodes and at least source_len text bytes are the
 * repository's normal scratch sizing (smaller capacities report status). On
 * success all output strings are copied into fixed records, so the source and
 * text arena need not outlive the call. On failure output is
 * reset to an empty, not-ready list.
 *
 * Returns DR_WATCH_OK, DR_WATCH_INVALID, DR_WATCH_NODE_CAPACITY,
 * DR_WATCH_TEXT_CAPACITY, DR_WATCH_TOO_LARGE, or DR_WATCH_BAD_ARGUMENT. */
int32_t dr_watch_open(const uint8_t* source, size_t source_len,
    RuleJsonNode* nodes, size_t node_capacity,
    uint8_t* text, size_t text_capacity,
    const DrWatchHooks* hooks, DrWatchListOut* output);

/* Serialize using LocalWatchList::Save's exact field order and quoting:
 * {"version":1,"watches":[...]} followed by one newline. Each watch emits
 * definition,tier,quality,defense,effects,labels in that order. No NUL is
 * written. Save preserves input order and does not deduplicate; Open performs
 * first-roll-wins deduplication. A NULL output with zero capacity is a sizing
 * call: valid input returns DR_WATCH_OUTPUT_TOO_SMALL and sets required to the
 * exact byte count (including the newline). DR_WATCH_OK means the buffer was
 * written. required is zero on argument or validation failure.
 *
 * Returns DR_WATCH_OK, DR_WATCH_INVALID, DR_WATCH_OUTPUT_TOO_SMALL, or
 * DR_WATCH_BAD_ARGUMENT. Input and output/required storage must not overlap. */
int32_t dr_watch_save(const DrWatchListIn* list, const DrWatchHooks* hooks,
    uint8_t* output, size_t output_capacity, size_t* required);

}

/* Catch packing or field-order drift at compile time on C++ integrations. */
static_assert(sizeof(DrWatchText) == 2 * sizeof(size_t),
    "DrWatchText ABI mismatch");
static_assert(sizeof(DrWatchDefinitionOut) == DR_WATCH_DEFINITION_LIMIT + 4,
    "DrWatchDefinitionOut ABI mismatch");
static_assert(sizeof(DrWatchEffectOut) == DR_WATCH_EFFECT_LIMIT + 4,
    "DrWatchEffectOut ABI mismatch");
static_assert(sizeof(DrWatchLabelOut) == DR_WATCH_LABEL_LIMIT + 4,
    "DrWatchLabelOut ABI mismatch");
static_assert(sizeof(DrWatchRollOut) == sizeof(DrWatchDefinitionOut)
    + 3 * sizeof(uint32_t) + DR_WATCH_MAX_EFFECTS * sizeof(DrWatchEffectOut)
    + sizeof(uint32_t), "DrWatchRollOut ABI mismatch");
static_assert(sizeof(DrWatchOut) == sizeof(DrWatchRollOut)
    + DR_WATCH_MAX_LABELS * sizeof(DrWatchLabelOut) + sizeof(uint32_t),
    "DrWatchOut ABI mismatch");
static_assert(sizeof(DrWatchListOut) == DR_WATCH_MAX_WATCHES * sizeof(DrWatchOut)
    + 2 * sizeof(uint32_t), "DrWatchListOut ABI mismatch");
