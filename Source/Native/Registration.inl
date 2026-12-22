struct HookSpec { uintptr_t rva; const char* bytes; void* handler; void** original; };
static HookSpec hooks[] = {
    {0x281187, "558bceffd08b4f082b4f04c1f904", reinterpret_cast<void*>(MoveControlHook), &MoveControlOriginal},
    {0x2e1520, "8bc10fb74c240483f911", reinterpret_cast<void*>(MoveProjectionHook), &MoveProjectionOriginal},
    {0x281000, "6aff68387c7c0064a100000000506489250000000083ec10", reinterpret_cast<void*>(MeterUiBegin), &MeterUiBeginOriginal},
    {0x280f00, "558bec83e4f883ec1c5356578bf98b87b4000000c1e806a8", reinterpret_cast<void*>(MoveUiFrameHook), &MoveUiFrameOriginal},
    {0x280fc5, "8b4b342b4b30c1f90285c976168b43348bd02b5330f7c2fc", reinterpret_cast<void*>(MeterUiControl), &MeterUiControlOriginal},
    {0x10bfd8, "8b83f00200008b4d383bc1760a2bc18983f0020000", reinterpret_cast<void*>(MeterBefore), &MeterBeforeOriginal},
    {0x10bffc, "8a453e3c040f84080100008b8b34010000", reinterpret_cast<void*>(MeterCommit), &MeterCommitOriginal},
    {0x1fc510, "6aff64a10000000068589d7d005064892500000000", reinterpret_cast<void*>(MeterLoading), &MeterLoadingOriginal},
    {0x1ddafa, "8b8c243c0800005e5d64890d000000005b", reinterpret_cast<void*>(MeterValidate), &MeterValidateOriginal},
    {0x2e113a, "8b461c8b088b51446a006a006a006a0050ffd2", reinterpret_cast<void*>(MeterPresent), &MeterPresentOriginal},
    {0x2e4060, "515355568bf033db57389e29050000", reinterpret_cast<void*>(MeterResources), &MeterResourcesOriginal},
    {0x86bf0, "8b8bfc0000008bbbf80000008b54241083ec088bc4c70096", reinterpret_cast<void*>(LootLabelHook), &LootLabelOriginal},
    {0xbb22a, "8b4424308844241188642410c64424120184c0750484e474", reinterpret_cast<void*>(NameplateOptionsHook), &NameplateOptionsOriginal},
    {0x288a81, "8b74242c890685c0740c83c004ba01000000f00fc110c744", reinterpret_cast<void*>(NameplateCreateHook), &NameplateCreateOriginal},
    {0x288e5b, "8d4c241c51518bc48964243c893085f6740c8d5604b80100", reinterpret_cast<void*>(NameplateBarsHook), &NameplateBarsOriginal},
    {0x288e94, "8d4c241c51518bc48964243c893085f6740c8d5604b80100", reinterpret_cast<void*>(NameplateNameHook), &NameplateNameOriginal},
    {0x288ecc, "8d44241c50518bc48964243c893085f6740c8d4e04ba0100", reinterpret_cast<void*>(NameplatePosseHook), &NameplatePosseOriginal},
    {0x2888e0, "895c24248d47048bcbf00fc108750a8b178b026a018bcfff", reinterpret_cast<void*>(NameplateRetireHook), &NameplateRetireOriginal},
    {0x28f270, "558bec83e4f864a1000000006aff6880077d00508b4508", reinterpret_cast<void*>(CharacterSheetVisualHook), &CharacterSheetVisualOriginal},
    {0x18ac2e, "c68301010000016a01e8a4f5ffff", reinterpret_cast<void*>(MythicDropHook), &MythicDropOriginal},
    {0x18d7cc, "8bc5c644242402", reinterpret_cast<void*>(MythicInventoryHook), &MythicInventoryOriginal},
    {0x1c3901, "8b46685068f8c304008d442420508bfd", reinterpret_cast<void*>(WellAcceptedHook), &WellAcceptedOriginal},
    {0x1c3c7f, "8b108bc88b4258ffd05368ffc30400", reinterpret_cast<void*>(WellFinalizedHook), &WellFinalizedOriginal},
    {0x9a40, "6aff6838bb7d0064a1000000005064892500", reinterpret_cast<void*>(WellLoginHook), &WellLoginOriginal},
};
static_assert(std::size(hooks)<=NativePatchSet::Capacity,"Native hook table exceeds its patch capacity");

static bool Matches(const HookSpec& hook) {
    const size_t count = std::strlen(hook.bytes) / 2;
    unsigned char actual[64]{};
    if (count > sizeof(actual) || !CopyMemoryChecked(image + hook.rva, actual, count)) return false;
    const auto hex = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    for (size_t i = 0; i < count; ++i) if (actual[i] != ((hex(hook.bytes[i * 2]) << 4) | hex(hook.bytes[i * 2 + 1]))) return false;
    return true;
}

static bool InstallHooks() {
    for (const auto& hook : hooks) if (!Matches(hook)) return false;
    if (!Matches({0x27fed0, "8b91fc0000008b4424043b5004", nullptr, nullptr}) || !Matches({0x27fc60, "8b91f00000008b4424043b10", nullptr, nullptr})) return false;
    if (!Matches({0x281d50,"558bec83e4f883ec18535556578be98b8d18",nullptr,nullptr}) ||
        !Matches({0x53630,"568bf1e818e722008b86900100008b8e9401",nullptr,nullptr})) return false;
    if (!Matches({0x86f17,"8b44241083c008894424103b4424300f8514fcffff8b7424",nullptr,nullptr}) ||
        !Matches({0x1ffca0,"64a1000000006aff68636f7c0050648925000000008b8394",nullptr,nullptr}) ||
        !Matches({0x22c260,"518b0085c074048b08eb0233c985c0740583c004eb05b806",nullptr,nullptr})) return false;
    if (!Matches({0x281540,"83ec14535556578bf98b87b4000000c1e803897c2414a801",nullptr,nullptr})) return false;
    if (!Matches({0x18beb0,"6aff68fb707c0064a100000000506489250000000083ec08",nullptr,nullptr}) ||
        !Matches({0x18bd80,"6aff68cb717c0064a100000000506489250000000083ec08",nullptr,nullptr}) ||
        !Matches({0x18e400,"565785c07454e8b512ffff8bf0f686d800000001",nullptr,nullptr})) return false;
    if (!Matches({0x288f04,"c7842428010000ffffffff85f674168d560483c8fff00fc1",nullptr,nullptr})) return false;
    static NativePatchSet patches;
    MoveControlContinue = image+0x28118c;
    const size_t lengths[] = {5,7,7,6,6,6,5,8,7,5,6,6,8,6,6,6,6,7,6,7,7,9,7,7};
    static_assert(std::size(lengths) == std::size(hooks));
    std::array<NativePatchSpec,std::size(hooks)> specs{};
    for (size_t i=0;i<specs.size();++i) specs[i]={reinterpret_cast<void*>(image+hooks[i].rva),hooks[i].handler,hooks[i].original,hooks[i].bytes,lengths[i]};
    InterlockedExchange(&ready, 1);
    if (patches.Install(specs.data(),specs.size())) return true;
    InterlockedExchange(&ready, 0);
    return false;
}

static bool InstallAccuracyHook() {
    if (image != 0x400000) return false;
    struct Region { uintptr_t rva; unsigned size; const char* sha256; };
    constexpr Region regions[] = {
        {0x197e50, 2076, "ff3c08501354cdb805475173fc2d79c8c5bdd9e872c56dd6b473391525e20c1a"},
        {0x1921c0, 116, "bc4765692c5470d332ae698fdaec3e65a1316534c3412058bc0566d0f77531dd"},
        {0x194430, 702, "b08112db6ccdf121661ec0157d66b6cef311a410e81691e1b4dbaab958961bc4"},
        {0x1960f0, 128, "e916bb8dc44a420cd0a419d6a93255decef5e4ab39545154fbe2fbbc6eb0dca8"},
    };
    unsigned char code[2076];
    for (const auto& region : regions) {
        if (!CopyMemoryChecked(image + region.rva, code, region.size) ||
            WindowsHash::Sha256(code, region.size) != region.sha256) return false;
    }
    static NativePatchSet patch;
    const NativePatchSpec spec{reinterpret_cast<void*>(image + 0x19815c), reinterpret_cast<void*>(MeterAccuracy),
        &MeterAccuracyOriginal, "84c00f94c084c00f8470010000", 5};
    return patch.Install(&spec, 1);
}
