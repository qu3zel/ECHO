// ECHO — bilingual TR/EN localization, hotkey presets, per-app profiles, and atomic config storage.
#pragma once
#include "common.h"
#include "json.h"
#include <shlobj.h>
#include <climits>
#include <cmath>
#include <map>

namespace echo {

enum class Lang { Tr, En };

inline Lang DetectSystemLang() {
    LANGID id = GetUserDefaultUILanguage();
    return PRIMARYLANGID(id) == LANG_TURKISH ? Lang::Tr : Lang::En;
}

inline Lang ResolveLang(const std::wstring& code) {
    if (_wcsicmp(code.c_str(), L"tr") == 0) return Lang::Tr;
    if (_wcsicmp(code.c_str(), L"en") == 0) return Lang::En;
    return DetectSystemLang();
}

inline const wchar_t* T(Lang l, const wchar_t* tr, const wchar_t* en) {
    return l == Lang::Tr ? tr : en;
}

inline float ClampUiScale(float s) {
    if (!std::isfinite(s)) return 1.0f;
    if (s < 0.80f) return 0.80f;
    if (s > 1.30f) return 1.30f;
    return s;
}

inline float Clamp01(float v) {
    if (!std::isfinite(v)) return 0.0f;
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

enum class AppRole { Normal = 0, Priority = 1, Duckable = 2 };

struct AppProfile {
    AppRole role = AppRole::Normal;
    bool rememberVolume = false;
    float targetVolume = 1.0f; // 0.0 .. 1.0
};

struct HotkeyPreset {
    const wchar_t* id = nullptr;
    const wchar_t* label = nullptr;
    UINT mods = 0;
    UINT vk = 0;
};

inline const std::vector<HotkeyPreset>& HotkeyPresets() {
    static const std::vector<HotkeyPreset> kPresets = {
        {L"ctrl_alt_m",   L"Ctrl + Alt + M",   MOD_CONTROL | MOD_ALT | MOD_NOREPEAT,   'M'},
        {L"ctrl_shift_m", L"Ctrl + Shift + M", MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT, 'M'},
        {L"alt_m",        L"Alt + M",          MOD_ALT | MOD_NOREPEAT,                 'M'},
        {L"f9",           L"F9",               MOD_NOREPEAT,                           VK_F9}
    };
    return kPresets;
}

inline HotkeyPreset FindHotkeyPreset(const std::wstring& id) {
    for (const auto& p : HotkeyPresets()) {
        if (_wcsicmp(p.id, id.c_str()) == 0) return p;
    }
    return HotkeyPresets()[0];
}

struct EchoConfig {
    std::wstring language = L"auto";
    float uiScale = 1.0f;
    bool tutorialSeen = false;
    bool duckEnabled = true;
    float duckLevel = 0.25f;          // 0.10 .. 0.70 (lowered to 25% of base)
    float voiceThreshold = 0.025f;    // peak threshold to consider priority app active
    bool rememberEnabled = true;
    bool micPillVisible = true;
    int micPillX = INT_MIN;           // INT_MIN = auto top-right (supports negative multi-monitor coords)
    int micPillY = INT_MIN;
    std::wstring micHotkeyId = L"ctrl_alt_m";
    std::map<std::wstring, AppProfile> apps; // keyed by lowercase exeName (e.g. "discord.exe")
};

inline void SeedDefaultAppProfiles(EchoConfig& cfg) {
    const wchar_t* kDefaultPriority[] = {
        L"discord.exe", L"teams.exe", L"ms-teams.exe", L"zoom.exe",
        L"skype.exe", L"obs64.exe", L"slack.exe", L"webexmta.exe"
    };
    const wchar_t* kDefaultDuckable[] = {
        L"spotify.exe", L"chrome.exe", L"msedge.exe", L"firefox.exe",
        L"brave.exe", L"opera.exe", L"vlc.exe", L"music.ui.exe", L"foobar2000.exe"
    };
    for (const wchar_t* n : kDefaultPriority) {
        cfg.apps.try_emplace(n, AppProfile{AppRole::Priority, false, 1.0f});
    }
    for (const wchar_t* n : kDefaultDuckable) {
        cfg.apps.try_emplace(n, AppProfile{AppRole::Duckable, false, 1.0f});
    }
}

inline std::wstring ConfigPath() {
    PWSTR p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p)) && p) {
        std::wstring base(p);
        CoTaskMemFree(p);
        return PathJoin(PathJoin(base, L"ECHO"), L"config.json");
    }
    return PathJoin(PathJoin(GetTempDir(), L"ECHO"), L"config.json");
}

inline EchoConfig LoadConfig(const std::wstring& pathOverride = L"") {
    EchoConfig cfg;
    SeedDefaultAppProfiles(cfg);
    std::wstring path = pathOverride.empty() ? ConfigPath() : pathOverride;
    std::vector<uint8_t> buf;
    if (!ReadWholeFile(path, buf)) return cfg;
    Json j;
    if (!Json::Parse(std::string(buf.begin(), buf.end()), j)) return cfg;

    std::wstring pref = j.Get("language").AsWString(L"auto");
    if (_wcsicmp(pref.c_str(), L"tr") == 0) cfg.language = L"tr";
    else if (_wcsicmp(pref.c_str(), L"en") == 0) cfg.language = L"en";
    else cfg.language = L"auto";

    cfg.uiScale = ClampUiScale((float)j.Get("uiScale").AsNumber(1.0));
    cfg.tutorialSeen = j.Get("tutorialSeen").AsBool(false);
    cfg.duckEnabled = j.Get("duckEnabled").AsBool(true);
    cfg.duckLevel = std::max(0.10f, std::min(0.70f, (float)j.Get("duckLevel").AsNumber(0.25)));
    cfg.voiceThreshold = std::max(0.005f, std::min(0.25f, (float)j.Get("voiceThreshold").AsNumber(0.025)));
    cfg.rememberEnabled = j.Get("rememberEnabled").AsBool(true);
    cfg.micPillVisible = j.Get("micPillVisible").AsBool(true);
    cfg.micPillX = j.Has("micPillX") ? j.Get("micPillX").AsInt(INT_MIN) : INT_MIN;
    cfg.micPillY = j.Has("micPillY") ? j.Get("micPillY").AsInt(INT_MIN) : INT_MIN;
    cfg.micHotkeyId = FindHotkeyPreset(j.Get("micHotkeyId").AsWString(L"ctrl_alt_m")).id;

    const Json& apps = j.Get("apps");
    if (apps.IsObject()) {
        for (const auto& kv : apps.Entries()) {
            std::wstring key = ToLowerW(FromUtf8(kv.first));
            if (key.empty()) continue;
            AppProfile ap;
            int r = kv.second.Get("role").AsInt(0);
            ap.role = (r == 1) ? AppRole::Priority : (r == 2 ? AppRole::Duckable : AppRole::Normal);
            ap.rememberVolume = kv.second.Get("remember").AsBool(false);
            ap.targetVolume = Clamp01((float)kv.second.Get("volume").AsNumber(1.0));
            cfg.apps[key] = ap;
        }
    }
    return cfg;
}

inline bool SaveConfig(const EchoConfig& cfg, const std::wstring& pathOverride = L"") {
    std::wstring path = pathOverride.empty() ? ConfigPath() : pathOverride;
    CreateDirectoryTree(PathParent(path));

    Json j = Json::Object();
    j["language"] = cfg.language;
    j["uiScale"] = Json((double)ClampUiScale(cfg.uiScale));
    j["tutorialSeen"] = cfg.tutorialSeen;
    j["duckEnabled"] = cfg.duckEnabled;
    j["duckLevel"] = Json((double)cfg.duckLevel);
    j["voiceThreshold"] = Json((double)cfg.voiceThreshold);
    j["rememberEnabled"] = cfg.rememberEnabled;
    j["micPillVisible"] = cfg.micPillVisible;
    if (cfg.micPillX != INT_MIN && cfg.micPillY != INT_MIN) {
        j["micPillX"] = cfg.micPillX;
        j["micPillY"] = cfg.micPillY;
    }
    j["micHotkeyId"] = cfg.micHotkeyId;

    Json apps = Json::Object();
    for (const auto& kv : cfg.apps) {
        Json item = Json::Object();
        item["role"] = (int)kv.second.role;
        item["remember"] = kv.second.rememberVolume;
        item["volume"] = Json((double)Clamp01(kv.second.targetVolume));
        apps[ToUtf8(kv.first)] = std::move(item);
    }
    j["apps"] = std::move(apps);

    std::string s = j.Dump(true);
    std::wstring tmp = path + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    if (!WriteWholeFile(tmp, s.data(), s.size())) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

} // namespace echo
