#pragma once
#include <array>
struct TradeRollOption { const char* label; unsigned low, high; const char* effect; };
struct TradeRollGroup { const char* label; unsigned first, count; };
struct TradeRollRecipe { const char* item; const char* rarity; const char* fixed; unsigned low, high; std::array<unsigned,6> slots; unsigned fixedSet; bool exact; };
struct TradeModifierEffect { const char* definition; const char* effect; };
struct TradeFixedEffects { unsigned first, count; };
struct TradeItemAlias { const char* definition; const char* canonical; };
struct TradeArmorRating { const char* definition; std::array<unsigned,6> ratings; };
struct TradeBlockEffect { const char* effect; std::array<int,6> values; };
inline constexpr TradeRollOption TradeRollOptions[] = {
