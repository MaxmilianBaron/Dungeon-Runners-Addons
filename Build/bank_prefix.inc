#pragma once
#include <algorithm>
#include <cstring>
#include <iterator>
struct BankCatalogEntry { const char* key; const char* icon; const char* family; const char* kind; unsigned slot, width, height, category, role; const char* label; };
inline constexpr BankCatalogEntry BankItemCatalog[] = {
