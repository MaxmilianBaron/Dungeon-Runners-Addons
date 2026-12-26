static const char* LookupLabel(const char* path) {
    const auto first = std::begin(SkillLabels), end = std::end(SkillLabels);
    const auto found = std::lower_bound(first, end, path, [](const CatalogLabel& row, const char* key) { return std::strcmp(row.path, key) < 0; });
    return found != end && std::strcmp(found->path, path) == 0 ? found->label : nullptr;
}

using Hash = WindowsHash;

static std::string FileHash(const std::filesystem::path& path, ALG_ID algorithm, ULONG size) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Required file cannot be read");
    Hash hash(algorithm);
    unsigned char block[32768];
    while (input.read(reinterpret_cast<char*>(block), sizeof(block)) || input.gcount()) hash.Add(block, static_cast<ULONG>(input.gcount()));
    if (!input.eof()) throw std::runtime_error("File hash read failed");
    return hash.Finish(size);
}

static bool VerifyCatalog(const std::filesystem::path& directory) {
    if (FileHash(directory / L"game.pki", CALG_SHA1, 20) != CatalogPkiSha1) return false;
    std::ifstream input(directory / L"game.pkg", std::ios::binary);
    if (!input) return false;
    Hash hash(WindowsHash::Sha256Algorithm);
    unsigned char block[32768];
    for (const auto& range : SkillRanges) {
        input.seekg(static_cast<std::streamoff>(range.offset));
        for (uint32_t left = range.length; left;) {
            const auto size = std::min<uint32_t>(left, sizeof(block));
            if (!input.read(reinterpret_cast<char*>(block), size)) return false;
            hash.Add(block, size);
            left -= size;
        }
    }
    return hash.Finish(32) == CatalogPayloadSha256;
}
