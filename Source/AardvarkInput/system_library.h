#pragma once
#include <windows.h>
#include <cwchar>

namespace aardvark::input {
inline HMODULE SystemLibrary(const wchar_t* name) {
    if (!name || std::wcspbrk(name,L"\\/:")) { SetLastError(ERROR_BAD_PATHNAME); return nullptr; }
    wchar_t path[MAX_PATH]{};
    const DWORD size=GetSystemDirectoryW(path,MAX_PATH);
    if (!size || size+1+std::wcslen(name)>=MAX_PATH) { SetLastError(ERROR_FILENAME_EXCED_RANGE); return nullptr; }
    path[size]=L'\\';std::wmemcpy(path+size+1,name,std::wcslen(name)+1);
    return LoadLibraryW(path);
}
}
