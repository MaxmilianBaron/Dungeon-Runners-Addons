#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <array>
#include <cstring>
#include <iostream>
#include "../Source/mythic_collection.h"

static void check(bool ok) {
    if (!ok) throw std::runtime_error("Collection check failed.");
}

// Baseline from the original C++ catalogue. Recheck when changing game data.
static void CheckRollLabels() {
    using namespace TradeAuction;
    uint64_t hash=14695981039346656037ull;
    auto record=[&](const auto& recipe, unsigned tier, const auto& choices){
        auto label=ShieldBlockLabel(recipe,tier,choices);
        label+=CompatibleRolls(recipe,choices) ? 'Y' : 'N';
        for(unsigned char c:label) hash=(hash^c)*1099511628211ull;
    };
    for(const auto& recipe:TradeRollRecipes){
        std::array<unsigned,6> choices{};
        for(unsigned tier=0;tier<=3;++tier) record(recipe,tier,choices);
        for(size_t i=0;i<choices.size() && recipe.slots[i];++i){
            for(unsigned n=1;n<=TradeRollGroups[recipe.slots[i]].count;++n){
                choices[i]=n;
                record(recipe,0,choices);
            }
            choices[i]=1;
        }
    }
    check(hash==15371379409213581111ull);
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    CheckRollLabels();
    namespace fs = std::filesystem;
    const fs::path test = fs::absolute(argv[1]) / ("collection-" + std::to_string(GetCurrentProcessId()));
    check(fs::create_directory(test));
    const auto path = test / "collection.txt";
    MythicCollection::Book a, b;
    a.Initialize(path);
    b.Initialize(path);
    check(a.Sync() && b.Sync());
    a.Add({{"a",1},{"b",2}});
    b.Add({{"b",1},{"c",3}});
    check(a.Sync() && b.Sync() && a.Sync());
    check(a.Entries()==b.Entries() && a.Entries().size()==3 && a.Entries().at("b")==2);
    a.Add({{"a",3}});
    const auto lock = test / "collection.txt.lock";
    HANDLE busy = CreateFileW(lock.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    check(busy!=INVALID_HANDLE_VALUE && !a.Sync() && a.Dirty());
    CloseHandle(busy);
    check(a.Sync() && !a.Dirty() && b.Sync() && b.Entries().at("a")==3);
    std::ofstream(path, std::ios::binary) << "DR Mythic Collection 1\n1 a\n" << char(26) << "bad";
    const auto original = fs::file_size(path);
    b.Add({{"d",1}});
    check(!b.Sync() && b.Dirty() && fs::file_size(path)==original);
    const auto& catalog = TradeAuction::SortedCatalog();
    check(!catalog.empty());
    for (const auto& item : catalog) {
        check(!item.recipes.empty());
        check(static_cast<unsigned>(item.section.group)<std::size(TradeAuction::GroupNames));
        check(static_cast<unsigned>(item.section.type)<std::size(TradeAuction::TypeNames));
        for (const auto* recipe : item.recipes) check(item.rarity==recipe->rarity);
        check(item.searchName==BankLower(item.entry->label));
    }
    check(fs::remove(path) && fs::remove(lock) && fs::remove(test));
    std::cout << "Collection merge, retry, corruption and " << catalog.size() << " search keys passed.\n";
}
