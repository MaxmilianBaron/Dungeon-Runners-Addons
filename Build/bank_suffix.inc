};
inline const BankCatalogEntry* FindBankDefinition(const char* key) {
    const auto end = std::end(BankItemCatalog);
    const auto found = std::lower_bound(std::begin(BankItemCatalog),end,key,[](const auto& row,const char* value) { return std::strcmp(row.key,value)<0; });
    return found!=end && !std::strcmp(found->key,key) ? found : nullptr;
}
