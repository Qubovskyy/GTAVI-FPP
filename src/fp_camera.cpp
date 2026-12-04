// First person for GTA VI: switches on the game's own first-person view, which the game has but keeps off.
//
// The follow camera has view modes; mode 2 is first person at eye level (what the phone-camera glitch leaves
// on). The current mode is +0x98 of a camera settings record the game finds in a hash table (key 0x2B95EA5E,
// game+0x5073C40 in the Xbox build). While on, this mod keeps that mode at 2; off puts the game's mode back.
// V or D-pad Right switches; it starts off (third person).
//
// Build: build.bat (this file alone is the VILoader mod; with standalone/standalone.cpp, the loader-free one).
#include <windows.h>

#include <atomic>
#include <chrono>
#include <optional>
#include <string>
#include <thread>

#include "viloader.hpp"

namespace {

// The game's "is the view first person" check: `push...; call view_settings; mov ebp, [rax+98h]; mov rsi, rax;
// call camera_manager; cmp byte [rax+0BEEh], 1`. view_settings (maybe through a jmp) is the record's lookup.
constexpr const char* FP_CHECK = "56 57 55 53 48 83 EC 28 E8 ?? ?? ?? ?? 8B A8 98 00 00 00 48 89 C6 E8 ?? ?? ?? ?? "
                                 "80 B8 EE 0B 00 00 01";
constexpr uintptr_t VIEW_MODE = 0x98;
constexpr int32_t FIRST_PERSON = 2;

// The record's lookup, redone with safe reads (calling the game's crashes before its table exists): a hash
// table of 16-slot groups (0x110 bytes: 16 control bytes, then 16 {key, value} pairs) starting at group `start`.
struct Lookup {
    uintptr_t h2, size, table;
    uint32_t start, key;
};
Lookup lookup{};
std::atomic<bool> wanted{false};
uint32_t toggle_key = 'V';
bool pad_toggle = true;
constexpr uint32_t PAD_KEY = VK_GAMEPAD_DPAD_RIGHT;  // the pad toggle

uintptr_t record() {
    auto h2 = vi::read<uint8_t>(lookup.h2);
    auto size = vi::read<uint32_t>(lookup.size);
    auto table = vi::read<uintptr_t>(lookup.table);
    if (!h2 || !size || !table || !*table || *size == 0 || (*size & (*size - 1)) != 0) return 0;
    for (uint32_t probe = 0, g = lookup.start; probe < *size; probe++, g++) {
        g &= *size - 1;
        uintptr_t group = *table + static_cast<uintptr_t>(g) * 0x110;
        for (int k = 0; k < 16; k++) {
            auto control = vi::read<uint8_t>(group + k);
            if (!control) return 0;
            if (*control != *h2 || vi::read<uint32_t>(group + 0x10 + k * 16) != lookup.key) continue;
            return vi::read<uintptr_t>(group + 0x18 + k * 16).value_or(0);
        }
    }
    return 0;
}

// `vpbroadcastb xmm0, [h2]; mov edx, [size]; mov rax, [table]; mov ecx, start; ...; cmp dword [r8+r11], key`.
bool read_lookup(uintptr_t fn) {
    auto code = [&](size_t at) { return vi::read<uint8_t>(fn + at).value_or(0); };
    if (code(0) == 0xE9) fn = *vi::rip_relative(fn, 1, 5);  // a jmp to the lookup
    if (code(0) != 0xC4 || code(4) != 0x05 || code(9) != 0x8B || code(15) != 0x48 || code(17) != 0x05 || code(22) != 0xB9)
        return false;
    lookup.h2 = *vi::rip_relative(fn, 5, 9);
    lookup.size = *vi::rip_relative(fn + 9, 2, 6);
    lookup.table = *vi::rip_relative(fn + 15, 3, 7);
    lookup.start = vi::read<uint32_t>(fn + 23).value_or(0);
    for (size_t at = 27; at < 0x80; at++) {
        if (code(at) == 0x43 && code(at + 1) == 0x81 && code(at + 2) == 0x3C && code(at + 3) == 0x18) {
            lookup.key = vi::read<uint32_t>(fn + at + 4).value_or(0);
            return true;
        }
    }
    return false;
}

void set_mode(uintptr_t rec, int32_t mode) { vi::api()->write_memory(vi::api(), rec + VIEW_MODE, &mode, 4); }

void run() {
    uintptr_t held = 0;  // the record whose mode is ours
    int32_t saved = 0;   // the game's mode before
    int resets = 0;      // how often the game put its own mode back while on
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        static bool pad_was = false;  // switch on the press, not while held
        bool pad = pad_toggle && vi::key_down(PAD_KEY);
        if (pad && !pad_was) wanted = !wanted;
        pad_was = pad;
        bool on = wanted;
        uintptr_t rec = record();
        if (held && (!on || rec != held)) {
            if (vi::read<int32_t>(held + VIEW_MODE)) set_mode(held, saved);
            vi::log("off: view mode " + std::to_string(saved) + " again (the game reset it " + std::to_string(resets) +
                    " times while on)");
            held = 0;
        }
        if (!on || !rec) continue;
        auto mode = vi::read<int32_t>(rec + VIEW_MODE);
        if (!mode) continue;
        if (!held) {
            held = rec, saved = *mode, resets = 0;
            vi::log("on: view mode " + std::to_string(*mode) + " -> " + std::to_string(FIRST_PERSON));
        } else if (*mode != FIRST_PERSON) {
            resets++;
        }
        if (*mode != FIRST_PERSON) set_mode(rec, FIRST_PERSON);
    }
}

}  // namespace

VI_EXPORT int vi_mod_init(const ViApi* api) {
    if (!vi::init(api)) return 1;
    wanted = vi::config("enabled", 0) != 0;
    toggle_key = static_cast<uint32_t>(vi::config("toggle_key", 'V'));
    pad_toggle = vi::config("pad_toggle", 1) != 0;
    auto check = vi::find(FP_CHECK);
    if (!check || !read_lookup(*vi::rip_relative(*check + 8, 1, 5))) {
        vi::log(check ? "the view record lookup has another shape in this build" : "not found: the first person check");
        vi::notify("First person: this game build is not supported", 10.0f);
        return 2;
    }
    vi::log("loaded: V or D-pad Right switches");
    vi::on_key([](uint32_t vk, bool down) {
        if (!down) return;
        if (vk == toggle_key) wanted = !wanted;
    });
    std::thread(run).detach();
    return 0;
}
