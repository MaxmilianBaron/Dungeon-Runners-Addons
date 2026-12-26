#include <windows.h>
#include "windows_compat.h"
#include <d3d9.h>
#include <cstdio>
#include <cwchar>
#include "addon_api.h"

static WindowsCompat::Once bootstrap;
static WindowsCompat::ThreadData<bool> loaderActive;
static HMODULE graphicsD3D = nullptr;
static HMODULE damageMeter = nullptr;
static IDirect3D9* (WINAPI* createD3D)(UINT) = nullptr;

static bool JoinPath(wchar_t (&result)[MAX_PATH], const wchar_t* directory, const wchar_t* relative) {
    const size_t left = std::wcslen(directory), right = std::wcslen(relative);
    if (!left || left + 1 + right >= MAX_PATH) return false;
    std::wmemcpy(result, directory, left);
    result[left] = L'\\';
    std::wmemcpy(result + left + 1, relative, right + 1);
    return true;
}

static void WriteStatus(const wchar_t* directory, const char* message, DWORD error) {
    wchar_t file[MAX_PATH]{};
    if (!JoinPath(file, directory, L"Addons\\loader.log")) return;
    HANDLE output = CreateFileW(file, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (output == INVALID_HANDLE_VALUE) return;
    char text[256]{};
    const int length = std::snprintf(text, sizeof(text), "%s\nWin32 error: %lu\n", message, error);
    DWORD written = 0;
    if (length > 0 && length < static_cast<int>(sizeof(text))) WriteFile(output, text, static_cast<DWORD>(length), &written, nullptr);
    CloseHandle(output);
}

static bool BindGraphics(const wchar_t* path, bool chained) {
    const HMODULE library = WindowsCompat::LoadLibrary(path);
    if (!library) return false;
    const bool recursive = chained && GetProcAddress(library, "DungeonRunnersAddonsLoaderVersion");
    const auto factory = reinterpret_cast<decltype(createD3D)>(GetProcAddress(library, "Direct3DCreate9"));
    if (recursive || !factory) {
        FreeLibrary(library);
        SetLastError(recursive ? ERROR_INVALID_DATA : ERROR_PROC_NOT_FOUND);
        return false;
    }
    graphicsD3D = library;
    createD3D = factory;
    return true;
}

static BOOL CALLBACK InitializeLoader() {
    wchar_t directory[MAX_PATH]{}, path[MAX_PATH]{};
    DWORD length = GetModuleFileNameW(nullptr, directory, MAX_PATH);
    bool game = false;
    if (length && length < MAX_PATH) {
        if (wchar_t* name = std::wcsrchr(directory, L'\\')) {
            game = _wcsicmp(name + 1, L"DungeonRunners.exe") == 0;
            *name = 0;
        }
    }
    bool chained = false;
    DWORD wrapperError = ERROR_SUCCESS;
    if (game) {
        if (!JoinPath(path, directory, L"d3d9.previous.dll")) return TRUE;
        const DWORD attributes = GetFileAttributesW(path);
        if (attributes != INVALID_FILE_ATTRIBUTES) {
            if (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) wrapperError = ERROR_BAD_PATHNAME;
            else {
                chained = BindGraphics(path, true);
                if (!chained) wrapperError = GetLastError();
            }
        } else if (GetLastError() != ERROR_FILE_NOT_FOUND) {
            wrapperError = GetLastError();
        }
    }
    if (!chained) {
        wchar_t system[MAX_PATH]{};
        length = GetSystemDirectoryW(system, MAX_PATH);
        if (!length || length >= MAX_PATH || !JoinPath(path, system, L"d3d9.dll")) return TRUE;
        if (!BindGraphics(path, false)) {
            if (game) WriteStatus(directory, "Cannot load system d3d9.dll", GetLastError());
            return TRUE;
        }
    }
    if (!game) return TRUE;
    for (const wchar_t* transaction : {L".dr-client\\transaction\\journal.json", L".dr-client\\android-addon-install.json",
            L".dr-client\\addon-removal.json", L".dr-client\\graphics-transaction.json"}) {
        if (!JoinPath(path, directory, transaction)) return TRUE;
        if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
            WriteStatus(directory, "An installation transaction is pending; graphics remain available. Run Repair before using addons", ERROR_BUSY);
            return TRUE;
        }
    }
    if (!JoinPath(path, directory, L"Addons\\Runtime\\Addons.dll")) {
        WriteStatus(directory, "Addon path is too long; graphics remain available", ERROR_FILENAME_EXCED_RANGE);
        return TRUE;
    }
    damageMeter = WindowsCompat::LoadLibrary(path);
    const DWORD loadError = GetLastError();
    if (!damageMeter) {
        WriteStatus(directory, "DamageMeter is unavailable; graphics remain available", loadError);
        return TRUE;
    }
    const auto initialize = reinterpret_cast<DungeonRunnersAddonsInitializeProc>(GetProcAddress(damageMeter, "DungeonRunnersAddonsInitialize"));
    if (!initialize) {
        WriteStatus(directory, "DamageMeter has no compatible initialization export; graphics remain available", ERROR_PROC_NOT_FOUND);
        return TRUE;
    }
    if (!initialize(DungeonRunnersAddonsApiVersion)) {
        WriteStatus(directory, "DamageMeter initialization declined; see DamageMeter/status.txt", ERROR_SUCCESS);
        return TRUE;
    }
    const char* message = wrapperError != ERROR_SUCCESS ? "Loaded Addons with system graphics; d3d9.previous.dll was not usable" :
        chained ? "Loaded Addons/Runtime/Addons.dll and preserved d3d9.previous.dll" : "Loaded Addons/Runtime/Addons.dll";
    WriteStatus(directory, message, wrapperError);
    return TRUE;
}

extern "C" IDirect3D9* WINAPI Direct3DCreate9(UINT version) {
    bool* active=loaderActive.Get();
    if (!active || *active) return nullptr;
    *active = true;
    bootstrap.Run(InitializeLoader);
    IDirect3D9* result = createD3D ? createD3D(version) : nullptr;
    *active = false;
    return result;
}

extern "C" DWORD WINAPI DungeonRunnersAddonsLoaderVersion() { return 2; }

BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH)return loaderActive.Initialize();
    if(reason==DLL_THREAD_DETACH)loaderActive.ReleaseCurrent();
    if(reason==DLL_PROCESS_DETACH)loaderActive.Shutdown();
    return TRUE;
}
