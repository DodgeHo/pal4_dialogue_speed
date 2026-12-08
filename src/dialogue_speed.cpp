// dialogue_speed - PAL4 native MOD
// 对白打字加速开关。开启时把 OIRAMLOOK.dll 的四处指令改成"无延迟 + 每帧 4 字符"
// （与翻译包的效果一致）：
//   RVA 0xB127 (13B): mov eax,[esi+108]; inc eax; mov [esi+108],eax -> add [esi+108],4; nop*6
//   RVA 0xB154 (7B) : inc eax; mov [esi+108],eax                    -> add [esi+108],4
//   RVA 0xB8902 (4B) : float 0.1f（每字符延迟）                      -> 0.0f
//   RVA 0xB8ACE (15B): fcomp [esi+0x878]; fnstsw; and; jnz          -> fstp st(0); nop*13
// 关闭时写回开启前保存的原字节。写之前校验原字节，版本不符时跳过，避免损坏游戏。
#include <Windows.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "pal4mods/host.h"

namespace {

constexpr uintptr_t kPatch1Rva = 0xB127;
constexpr std::size_t kPatch1Size = 13;
constexpr uintptr_t kPatch2Rva = 0xB154;
constexpr std::size_t kPatch2Size = 7;
constexpr uintptr_t kTimeRva = 0xB8902;
constexpr std::size_t kTimeSize = 4;
constexpr uintptr_t kSkipRva = 0xB8ACE;
constexpr std::size_t kSkipSize = 15;
constexpr std::size_t kMaxSiteSize = kSkipSize;

// 开启后的每帧字符数，和翻译包保持一致。
constexpr std::uint8_t kStep = 4;

// 原版指令：只有命中这一组（或已被本 MOD 改过）才动手。
constexpr std::uint8_t kOriginal1[kPatch1Size] = {
    0x8b, 0x86, 0x08, 0x01, 0x00, 0x00, 0x40, 0x89, 0x86, 0x08, 0x01, 0x00, 0x00};
constexpr std::uint8_t kOriginal2[kPatch2Size] = {
    0x40, 0x89, 0x86, 0x08, 0x01, 0x00, 0x00};
constexpr std::uint8_t kOriginalTime[kTimeSize] = {0xcd, 0xcc, 0xcc, 0x3d};  // 0.1f
constexpr std::uint8_t kPatchedTime[kTimeSize] = {0x00, 0x00, 0x00, 0x00};   // 0.0f
constexpr std::uint8_t kOriginalSkip[kSkipSize] = {
    0xd8, 0x9e, 0x78, 0x08, 0x00, 0x00, 0xdf, 0xe0, 0x25, 0x00, 0x41, 0x00, 0x00, 0x75, 0x21};
constexpr std::uint8_t kPatchedSkip[kSkipSize] = {
    0xdd, 0xd8, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};

struct Site {
    uintptr_t rva;
    std::size_t size;
};

constexpr Site kSites[] = {
    {kPatch1Rva, kPatch1Size},
    {kPatch2Rva, kPatch2Size},
    {kTimeRva, kTimeSize},
    {kSkipRva, kSkipSize},
};

bool g_enabled = true;
bool g_patched = false;
bool g_reported_mismatch = false;
bool g_saved_valid = false;
std::uint8_t g_saved[sizeof(kSites) / sizeof(kSites[0])][kMaxSiteSize]{};
const Pal4ModHostV1* g_host = nullptr;

void Log(const char* text) {
    if (g_host && g_host->log) g_host->log(g_host->context, 0, text);
}

void LogBytes(const char* label, const std::uint8_t* const p, const std::size_t size) {
    char line[192]{};
    int written = std::snprintf(line, sizeof(line), "%s", label);
    for (std::size_t i = 0; i < size && written > 0 &&
         static_cast<std::size_t>(written) + 4 < sizeof(line); ++i) {
        written += std::snprintf(line + written, sizeof(line) - written, " %02x", p[i]);
    }
    Log(line);
}

bool Matches(const std::uint8_t* const p, const std::uint8_t* const expected,
             const std::size_t size) {
    return std::memcmp(p, expected, size) == 0;
}

// 本 MOD 已改过的形态：add dword ptr [esi+0x108], imm8  =>  83 86 08 01 00 00 <1..16>
bool IsOwnCounter(const std::uint8_t* const p) {
    return p[0] == 0x83 && p[1] == 0x86 && p[2] == 0x08 && p[3] == 0x01 &&
        p[4] == 0x00 && p[5] == 0x00 && p[6] >= 1 && p[6] <= 16;
}

bool WriteRange(const std::uint8_t* const target, const std::uint8_t* const bytes,
                const std::size_t size, const char* const label) {
    DWORD old_protect = 0;
    if (!VirtualProtect(const_cast<std::uint8_t*>(target), size, PAGE_EXECUTE_READWRITE,
                        &old_protect)) {
        char line[96]{};
        std::snprintf(line, sizeof(line), "dialogue_speed: VirtualProtect failed for %s", label);
        Log(line);
        return false;
    }
    std::memcpy(const_cast<std::uint8_t*>(target), bytes, size);
    FlushInstructionCache(GetCurrentProcess(), target, size);
    VirtualProtect(const_cast<std::uint8_t*>(target), size, old_protect, &old_protect);
    if (std::memcmp(target, bytes, size) != 0) {
        char line[96]{};
        std::snprintf(line, sizeof(line), "dialogue_speed: verify failed for %s", label);
        Log(line);
        return false;
    }
    return true;
}

void SaveOriginal(std::uint8_t* const base) {
    for (std::size_t i = 0; i < sizeof(kSites) / sizeof(kSites[0]); ++i) {
        std::memcpy(g_saved[i], base + kSites[i].rva, kSites[i].size);
    }
    g_saved_valid = true;
}

bool ApplyPatch() {
    HMODULE module = GetModuleHandleA("OIRAMLOOK.dll");
    if (!module) {
        return false;
    }
    auto* base = reinterpret_cast<std::uint8_t*>(module);

    if (!Matches(base + kPatch1Rva, kOriginal1, kPatch1Size) &&
        !IsOwnCounter(base + kPatch1Rva)) {
        if (!g_reported_mismatch) {
            g_reported_mismatch = true;
            LogBytes("dialogue_speed: unexpected bytes at 0xB127:", base + kPatch1Rva, kPatch1Size);
        }
        return false;
    }
    if (!Matches(base + kPatch2Rva, kOriginal2, kPatch2Size) &&
        !IsOwnCounter(base + kPatch2Rva)) {
        if (!g_reported_mismatch) {
            g_reported_mismatch = true;
            LogBytes("dialogue_speed: unexpected bytes at 0xB154:", base + kPatch2Rva, kPatch2Size);
        }
        return false;
    }
    // 时间控制两处接受"原版"或"已改为无延迟"（翻译包属于后者）。
    if (!Matches(base + kTimeRva, kOriginalTime, kTimeSize) &&
        !Matches(base + kTimeRva, kPatchedTime, kTimeSize)) {
        if (!g_reported_mismatch) {
            g_reported_mismatch = true;
            LogBytes("dialogue_speed: unexpected bytes at 0xB8902:", base + kTimeRva, kTimeSize);
        }
        return false;
    }
    if (!Matches(base + kSkipRva, kOriginalSkip, kSkipSize) &&
        !Matches(base + kSkipRva, kPatchedSkip, kSkipSize)) {
        if (!g_reported_mismatch) {
            g_reported_mismatch = true;
            LogBytes("dialogue_speed: unexpected bytes at 0xB8ACE:", base + kSkipRva, kSkipSize);
        }
        return false;
    }

    if (!g_saved_valid) SaveOriginal(base);

    const std::uint8_t patch1[kPatch1Size] = {
        0x83, 0x86, 0x08, 0x01, 0x00, 0x00, kStep, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
    const std::uint8_t patch2[kPatch2Size] = {
        0x83, 0x86, 0x08, 0x01, 0x00, 0x00, kStep};

    if (!WriteRange(base + kPatch1Rva, patch1, kPatch1Size, "0xB127") ||
        !WriteRange(base + kPatch2Rva, patch2, kPatch2Size, "0xB154") ||
        !WriteRange(base + kTimeRva, kPatchedTime, kTimeSize, "0xB8902") ||
        !WriteRange(base + kSkipRva, kPatchedSkip, kSkipSize, "0xB8ACE")) {
        return false;
    }
    Log("dialogue_speed: patched OIRAMLOOK.dll (4 sites), step=4");
    return true;
}

bool RestoreOriginal() {
    if (!g_saved_valid) return true;
    HMODULE module = GetModuleHandleA("OIRAMLOOK.dll");
    if (!module) return false;
    auto* base = reinterpret_cast<std::uint8_t*>(module);
    for (std::size_t i = 0; i < sizeof(kSites) / sizeof(kSites[0]); ++i) {
        char label[16]{};
        std::snprintf(label, sizeof(label), "restore %zu", i);
        if (!WriteRange(base + kSites[i].rva, g_saved[i], kSites[i].size, label)) return false;
    }
    Log("dialogue_speed: restored original bytes");
    return true;
}

bool ParseBool(const char* const text) {
    if (!text || !*text) return true;
    return text[0] == '1' || text[0] == 't' || text[0] == 'T' || text[0] == 'y' ||
        text[0] == 'Y';
}

int32_t PAL4_MOD_CALL OnEvent(void*, const Pal4ModEventV1* event) {
    if (!event) return 0;
    if (event->event_id == PAL4_MOD_EVENT_SETTING) {
        if (event->key && std::strcmp(event->key, "enabled") == 0) {
            const bool enabled = ParseBool(event->json);
            if (enabled != g_enabled) {
                g_enabled = enabled;
                if (enabled) {
                    if (!g_patched && ApplyPatch()) g_patched = true;
                } else {
                    if (RestoreOriginal()) g_patched = false;
                }
            }
        }
        return 0;
    }
    if (event->event_id == PAL4_MOD_EVENT_BOOTSTRAP || event->event_id == PAL4_MOD_EVENT_FRAME) {
        if (g_enabled && !g_patched && ApplyPatch()) {
            g_patched = true;
        }
    }
    return 0;
}

}  // namespace

extern "C" __declspec(dllexport) int32_t PAL4_MOD_CALL
pal4_mod_register_v1(const Pal4ModHostV1* host) {
    if (!host || host->abi_version != PAL4_MOD_ABI_VERSION) {
        return 0;
    }
    g_host = host;
    Log("dialogue_speed: registered");

    char buffer[32]{};
    const auto size = host->get_setting(host->context, "enabled", buffer, sizeof(buffer));
    if (size != 0 && size <= sizeof(buffer)) {
        g_enabled = ParseBool(buffer);
    }

    host->subscribe(host->context, PAL4_MOD_EVENT_SETTING, PAL4_MOD_AFTER, OnEvent, nullptr);
    host->subscribe(host->context, PAL4_MOD_EVENT_BOOTSTRAP, PAL4_MOD_AFTER, OnEvent, nullptr);
    host->subscribe(host->context, PAL4_MOD_EVENT_FRAME, PAL4_MOD_AFTER, OnEvent, nullptr);

    if (g_enabled) {
        if (ApplyPatch()) {
            g_patched = true;
        } else {
            Log("dialogue_speed: OIRAMLOOK.dll not ready, will retry each frame");
        }
    }
    return 1;
}
