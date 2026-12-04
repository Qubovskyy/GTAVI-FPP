// GTAVI-FPP without VILoader: built together with src/fp_camera.cpp into xinput1_4.dll, which the game loads
// from its own folder. Every XInput export goes on to the real xinput1_4.dll in System32. On load it waits for
// the game's code, then starts the mod with a small ViApi of its own: the functions the mod uses (log, pattern
// scan, safe reads and writes, keys and the pad, settings from fp_camera.ini). No overlay: notify only logs.
#define NOMINMAX
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <psapi.h>
#include <xinput.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "viloader.h"

// shortcut: forwards to C:\Windows\System32; a Windows installed elsewhere needs these paths changed.
#pragma comment(linker, "/export:XInputGetState=C:\\Windows\\System32\\xinput1_4.XInputGetState,@2")
#pragma comment(linker, "/export:XInputSetState=C:\\Windows\\System32\\xinput1_4.XInputSetState,@3")
#pragma comment(linker, "/export:XInputGetCapabilities=C:\\Windows\\System32\\xinput1_4.XInputGetCapabilities,@4")
#pragma comment(linker, "/export:XInputEnable=C:\\Windows\\System32\\xinput1_4.XInputEnable,@5")
#pragma comment(linker, "/export:XInputGetBatteryInformation=C:\\Windows\\System32\\xinput1_4.XInputGetBatteryInformation,@7")
#pragma comment(linker, "/export:XInputGetKeystroke=C:\\Windows\\System32\\xinput1_4.XInputGetKeystroke,@8")
#pragma comment(linker, "/export:XInputGetAudioDeviceIds=C:\\Windows\\System32\\xinput1_4.XInputGetAudioDeviceIds,@10")
#pragma comment(linker, "/export:Ordinal100=C:\\Windows\\System32\\xinput1_4.#100,@100,NONAME")
#pragma comment(linker, "/export:Ordinal101=C:\\Windows\\System32\\xinput1_4.#101,@101,NONAME")
#pragma comment(linker, "/export:Ordinal102=C:\\Windows\\System32\\xinput1_4.#102,@102,NONAME")
#pragma comment(linker, "/export:Ordinal103=C:\\Windows\\System32\\xinput1_4.#103,@103,NONAME")
#pragma comment(linker, "/export:Ordinal104=C:\\Windows\\System32\\xinput1_4.#104,@104,NONAME")
#pragma comment(linker, "/export:Ordinal108=C:\\Windows\\System32\\xinput1_4.#108,@108,NONAME")
#pragma comment(linker, "/export:Ordinal109=C:\\Windows\\System32\\xinput1_4.#109,@109,NONAME")

extern "C" int vi_mod_init(const ViApi* api);

namespace {

std::wstring folder;  // this DLL's folder
uintptr_t game_base;
size_t game_size;
decltype(&XInputGetState) get_pad;  // the real XInputGetState (ours only forwards)

void log(const ViApi*, const char* msg) {
    static SRWLOCK lock = SRWLOCK_INIT;
    AcquireSRWLockExclusive(&lock);
    if (FILE* f = _wfopen((folder + L"\\GTAVI-FPP.log").c_str(), L"a")) {
        std::fprintf(f, "%s\n", msg);
        std::fclose(f);
    }
    ReleaseSRWLockExclusive(&lock);
}

int read_memory(uintptr_t addr, void* out, size_t len) {
    __try {
        std::memcpy(out, reinterpret_cast<const void*>(addr), len);
        return VI_OK;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return VI_E_FAILED;
    }
}

int write_memory(const ViApi*, uintptr_t addr, const void* data, size_t len) {
    DWORD old;
    if (!VirtualProtect(reinterpret_cast<void*>(addr), len, PAGE_EXECUTE_READWRITE, &old)) return VI_E_FAILED;
    std::memcpy(reinterpret_cast<void*>(addr), data, len);
    VirtualProtect(reinterpret_cast<void*>(addr), len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(addr), len);
    return VI_OK;
}

// "48 8B ?? 05": bytes, -1 for any.
std::vector<int> parse(const char* pattern) {
    std::vector<int> out;
    for (const char* p = pattern; *p;) {
        if (*p == ' ') { p++; continue; }
        if (*p == '?') { out.push_back(-1); while (*p == '?') p++; continue; }
        char* end;
        out.push_back(static_cast<int>(std::strtoul(p, &end, 16)));
        if (end == p) return {};
        p = end;
    }
    return out;
}

uintptr_t find_pattern(uintptr_t start, size_t len, const char* pattern) {
    auto pat = parse(pattern);
    if (pat.empty()) return 0;
    if (!start) start = game_base, len = game_size;
    MEMORY_BASIC_INFORMATION mbi;
    for (uintptr_t at = start; at < start + len && VirtualQuery(reinterpret_cast<void*>(at), &mbi, sizeof mbi);) {
        uintptr_t lo = at, hi = std::min(reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize, start + len);
        bool readable = mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) && mbi.Protect != 0;
        if (readable && hi - lo >= pat.size()) {
            auto* p = reinterpret_cast<const uint8_t*>(lo);
            for (size_t i = 0; i + pat.size() <= hi - lo; i++) {
                size_t k = 0;
                while (k < pat.size() && (pat[k] < 0 || p[i + k] == pat[k])) k++;
                if (k == pat.size()) return lo + i;
            }
        }
        at = hi;  // shortcut: a match across two regions is missed; code patterns sit inside one section
    }
    return 0;
}

bool in_front() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

// The same pad codes as VILoader: XInput button bits -> VK_GAMEPAD_*.
constexpr struct { WORD bit; uint32_t vk; } PAD_KEYS[] = {
    {XINPUT_GAMEPAD_A, 0xC3}, {XINPUT_GAMEPAD_B, 0xC4}, {XINPUT_GAMEPAD_X, 0xC5}, {XINPUT_GAMEPAD_Y, 0xC6},
    {XINPUT_GAMEPAD_RIGHT_SHOULDER, 0xC7}, {XINPUT_GAMEPAD_LEFT_SHOULDER, 0xC8}, {XINPUT_GAMEPAD_DPAD_UP, 0xCB},
    {XINPUT_GAMEPAD_DPAD_DOWN, 0xCC}, {XINPUT_GAMEPAD_DPAD_LEFT, 0xCD}, {XINPUT_GAMEPAD_DPAD_RIGHT, 0xCE},
    {XINPUT_GAMEPAD_START, 0xCF}, {XINPUT_GAMEPAD_BACK, 0xD0}, {XINPUT_GAMEPAD_LEFT_THUMB, 0xD1},
    {XINPUT_GAMEPAD_RIGHT_THUMB, 0xD2},
};

int key_down(uint32_t vk) {
    if (!in_front()) return 0;
    for (auto& k : PAD_KEYS) {
        if (k.vk != vk) continue;
        XINPUT_STATE s;
        return get_pad && get_pad(0, &s) == ERROR_SUCCESS && (s.Gamepad.wButtons & k.bit) ? 1 : 0;
    }
    return vk < 256 && (GetAsyncKeyState(static_cast<int>(vk)) & 0x8000) ? 1 : 0;
}

// Keyboard and mouse buttons only (the mod reads the pad with key_down), polled.
int on_key(const ViApi*, ViKeyCallback cb, void* user) {
    std::thread([cb, user] {
        bool was[256] = {};
        for (;;) {
            Sleep(10);
            for (uint32_t vk = 1; vk < 256; vk++) {
                bool down = key_down(vk) != 0;
                if (down != was[vk]) cb(vk, down, user);
                was[vk] = down;
            }
        }
    }).detach();
    return VI_OK;
}

void notify(const ViApi* api, const char* text, float) { log(api, text); }

// "key = value ; comment" from fp_camera.ini next to this DLL.
int config_get(const ViApi*, const char* key, char* out, size_t len) {
    FILE* f = _wfopen((folder + L"\\fp_camera.ini").c_str(), L"r");
    if (!f) return VI_E_FAILED;
    char line[512];
    int found = VI_E_FAILED;
    auto trim = [](std::string s) {
        s.erase(0, s.find_first_not_of(" \t\r\n"));
        s.erase(s.find_last_not_of(" \t\r\n") + 1);
        return s;
    };
    while (found == VI_E_FAILED && std::fgets(line, sizeof line, f)) {
        std::string l = line;
        l = l.substr(0, l.find(';'));
        auto eq = l.find('=');
        if (eq == std::string::npos || trim(l.substr(0, eq)) != key) continue;
        std::string v = trim(l.substr(eq + 1));
        if (v.size() + 1 > len) found = VI_E_ARGS;
        else std::memcpy(out, v.c_str(), v.size() + 1), found = static_cast<int>(v.size());
    }
    std::fclose(f);
    return found;
}

// The game's code: the largest module in the process once one is game-sized (the game image is ~180 MB), so it
// is found whether the executable is the game or a launcher that maps the game as a module.
constexpr size_t GAME_MIN_SIZE = 64 << 20;

bool find_game() {
    HMODULE mods[1024];
    DWORD bytes = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &bytes)) return false;
    game_size = 0;
    for (DWORD i = 0; i < std::min<DWORD>(bytes / sizeof(HMODULE), 1024); i++) {
        MODULEINFO info;
        if (!K32GetModuleInformation(GetCurrentProcess(), mods[i], &info, sizeof info) || info.SizeOfImage <= game_size)
            continue;
        game_base = reinterpret_cast<uintptr_t>(info.lpBaseOfDll);
        game_size = info.SizeOfImage;
    }
    return game_size >= GAME_MIN_SIZE;
}

ViApi api{};

void start() {
    while (!find_game()) Sleep(500);
    Sleep(3000);  // let the host finish mapping and patching the game's code
    api.version = VI_API_VERSION;
    api.size = sizeof api;
    api.mod_name = "fp_camera";
    api.mods_dir = folder.c_str();
    api.game_base = game_base;
    api.game_size = game_size;
    api.log = log;
    api.find_pattern = find_pattern;
    api.read_memory = read_memory;
    api.write_memory = write_memory;
    api.on_key = on_key;
    api.key_down = key_down;
    api.notify = notify;
    api.config_get = config_get;
    char msg[128];
    std::snprintf(msg, sizeof msg, "GTAVI-FPP standalone: game at %p, starting", reinterpret_cast<void*>(game_base));
    log(&api, msg);
    int r = vi_mod_init(&api);
    if (r != 0) {
        std::snprintf(msg, sizeof msg, "GTAVI-FPP standalone: the mod did not start (%d)", r);
        log(&api, msg);
    }
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE dll, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(dll);
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(dll, path, MAX_PATH);
    folder = path;
    folder.resize(folder.rfind(L'\\'));
    wchar_t sys[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH);
    // The real XInput by full path (by name it would be this DLL again), loaded on the thread: not in DllMain.
    CreateThread(nullptr, 0, [](void* p) -> DWORD {
        auto* s = static_cast<std::wstring*>(p);
        if (HMODULE real = LoadLibraryW((*s + L"\\xinput1_4.dll").c_str()))
            get_pad = reinterpret_cast<decltype(get_pad)>(GetProcAddress(real, "XInputGetState"));
        delete s;
        start();
        return 0;
    }, new std::wstring(sys), 0, nullptr);
    return TRUE;
}
