// ECHO — automated end-to-end self-test suite (JSON, AutoDucker math, config persistence, WASAPI, D2D preview).
#include "selftest.h"
#include "json.h"
#include "config.h"
#include "ducker.h"
#include "audio_engine.h"
#include "../ui/d2d_renderer.h"
#include "../ui/main_window.h"
#include <cmath>

namespace echo {

namespace {

struct TestRunner {
    int passed = 0;
    int failed = 0;
    std::string log;

    void Check(bool cond, const char* name, const std::string& detail = "") {
        if (cond) {
            ++passed;
            log += std::string("[PASS] ") + name + "\n";
        } else {
            ++failed;
            log += std::string("[FAIL] ") + name + (detail.empty() ? "" : (" — " + detail)) + "\n";
        }
    }
};

} // namespace

int RunSelfTest(const std::wstring& reportDir) {
    TestRunner t;
    CreateDirectoryTree(reportDir);

    // 1. JSON & Turkish UTF-8 round-trip + overflow safety
    {
        Json j = Json::Object();
        j["title"] = std::wstring(L"Mikrofon Nöbetçisi — ÖÇŞİĞÜ");
        j["duckLevel"] = 0.25;
        j["enabled"] = true;
        j["overflow"] = 1e18;
        std::string s = j.Dump(false);
        Json p;
        t.Check(Json::Parse(s, p), "json_roundtrip_parse");
        t.Check(p.Get("title").AsWString() == L"Mikrofon Nöbetçisi — ÖÇŞİĞÜ", "json_turkish_unicode");
        t.Check(fabs(p.Get("duckLevel").AsNumber() - 0.25) < 1e-6, "json_number_exact");
        t.Check(p.Get("overflow").AsInt(-99) == -99, "json_int_overflow_guard");
        Json bad;
        t.Check(!Json::Parse("{\"bad\":", bad), "json_reject_malformed");
    }

    // 2. ClampUiScale & Clamp01 edge cases
    {
        t.Check(fabsf(ClampUiScale(NAN) - 1.0f) < 0.001f, "scale_clamp_nan");
        t.Check(fabsf(ClampUiScale(INFINITY) - 1.0f) < 0.001f, "scale_clamp_inf");
        t.Check(fabsf(ClampUiScale(0.3f) - 0.80f) < 0.001f, "scale_clamp_min");
        t.Check(fabsf(ClampUiScale(2.5f) - 1.30f) < 0.001f, "scale_clamp_max");
        t.Check(fabsf(Clamp01(-0.5f) - 0.0f) < 0.001f, "clamp01_low");
        t.Check(fabsf(Clamp01(1.7f) - 1.0f) < 0.001f, "clamp01_high");
        t.Check(fabsf(Clamp01(NAN) - 0.0f) < 0.001f, "clamp01_nan");
    }

    // 3. Hotkey preset resolution
    {
        t.Check(FindHotkeyPreset(L"ctrl_alt_m").vk == 'M', "hotkey_ctrl_alt_m");
        t.Check(FindHotkeyPreset(L"f9").vk == VK_F9, "hotkey_f9");
        t.Check(_wcsicmp(FindHotkeyPreset(L"nonexistent").id, L"ctrl_alt_m") == 0, "hotkey_fallback_default");
    }

    // 4. Atomic config save & load round-trip (isolated in reportDir)
    {
        std::wstring cfgFile = PathJoin(reportDir, L"_selftest_config.json");
        EchoConfig c;
        c.language = L"tr";
        c.uiScale = 1.15f;
        c.duckEnabled = true;
        c.duckLevel = 0.30f;
        c.micHotkeyId = L"ctrl_shift_m";
        c.apps[L"spotify.exe"] = {AppRole::Duckable, true, 0.62f};
        c.apps[L"discord.exe"] = {AppRole::Priority, false, 1.0f};
        t.Check(SaveConfig(c, cfgFile), "config_atomic_save");

        EchoConfig loaded = LoadConfig(cfgFile);
        t.Check(loaded.language == L"tr", "config_load_language");
        t.Check(fabsf(loaded.uiScale - 1.15f) < 0.01f, "config_load_scale");
        t.Check(fabsf(loaded.duckLevel - 0.30f) < 0.01f, "config_load_duck_level");
        t.Check(loaded.micHotkeyId == L"ctrl_shift_m", "config_load_hotkey");
        t.Check(loaded.apps[L"spotify.exe"].role == AppRole::Duckable &&
                loaded.apps[L"spotify.exe"].rememberVolume &&
                fabsf(loaded.apps[L"spotify.exe"].targetVolume - 0.62f) < 0.01f, "config_load_app_profile");
        DeleteFileW(cfgFile.c_str());
    }

    // 5. AutoDucker state machine: attack -> hold -> smooth release -> clean restore!
    {
        AutoDucker d;
        float spotifyVol = 0.80f;
        float discordPeak = 0.0f;

        auto stepWith = [&](float dt) {
            std::vector<SessionDuckInput> in = {
                {L"discord.exe", AppRole::Priority, 1.0f, discordPeak, false},
                {L"spotify.exe", AppRole::Duckable, spotifyVol, 0.40f, false},
                {L"game.exe",    AppRole::Normal,   0.70f, 0.30f, false}
            };
            auto cmds = d.Step(in, true, 0.25f, 0.03f, dt);
            for (const auto& c : cmds) {
                if (c.appKey == L"spotify.exe") spotifyVol = c.newVolume;
            }
            return cmds;
        };

        // Idle: no ducking
        stepWith(0.05f);
        t.Check(!d.IsDuckingActive() && fabsf(spotifyVol - 0.80f) < 0.005f, "ducker_idle_untouched");

        // Priority app starts speaking -> spotify ducks down smoothly to ~0.20 (25% of 0.80)
        discordPeak = 0.55f;
        for (int i = 0; i < 15; ++i) stepWith(0.05f);
        t.Check(d.IsDuckingActive(), "ducker_activates_on_priority_voice");
        t.Check(d.ActiveTriggerApp() == L"discord.exe", "ducker_tracks_trigger_app");
        t.Check(spotifyVol < 0.25f && spotifyVol > 0.18f, "ducker_lowers_to_target_ratio",
                "spotifyVol=" + std::to_string(spotifyVol));

        // Priority goes silent -> holds for ~1.1s before releasing
        discordPeak = 0.0f;
        for (int i = 0; i < 10; ++i) stepWith(0.05f); // 0.5s < 1.1s hold
        t.Check(d.IsDuckingActive() && spotifyVol < 0.25f, "ducker_holds_during_brief_pause");

        // Advance past hold + release -> smoothly restores back to original 0.80!
        for (int i = 0; i < 60; ++i) stepWith(0.06f);
        t.Check(!d.IsDuckingActive(), "ducker_releases_after_silence");
        t.Check(fabsf(spotifyVol - 0.80f) < 0.01f, "ducker_restores_exact_base_volume",
                "spotifyVol=" + std::to_string(spotifyVol));

        // Duck again then test role switch out of Duckable restores immediately!
        discordPeak = 0.60f;
        for (int i = 0; i < 10; ++i) stepWith(0.05f);
        // Changing Normal app volume while ducked must NOT enter restore table
        d.OnUserSetVolume(L"game.exe", AppRole::Normal, 0.50f);
        std::vector<SessionDuckInput> switched = {
            {L"discord.exe", AppRole::Priority, 1.0f, 0.60f, false},
            {L"spotify.exe", AppRole::Normal,   spotifyVol, 0.40f, false}
        };
        auto roleCmds = d.Step(switched, true, 0.25f, 0.03f, 0.05f);
        bool roleRestored = false;
        for (const auto& c : roleCmds) {
            if (c.appKey == L"spotify.exe" && fabsf(c.newVolume - 0.80f) < 0.01f) roleRestored = true;
        }
        t.Check(roleRestored, "ducker_restores_immediately_on_role_switch");

        // Re-duck spotify and verify BuildRestoreAll() on exit restores ONLY duckable app
        spotifyVol = 0.80f;
        for (int i = 0; i < 10; ++i) stepWith(0.05f);
        auto restores = d.BuildRestoreAll();
        bool restoredSpotify = false, touchedGame = false;
        for (const auto& c : restores) {
            if (c.appKey == L"spotify.exe" && fabsf(c.newVolume - 0.80f) < 0.01f) restoredSpotify = true;
            if (c.appKey == L"game.exe") touchedGame = true;
        }
        t.Check(restoredSpotify && !touchedGame && !d.IsDuckingActive(), "ducker_build_restore_all_on_exit");
    }

    // 6. Real WASAPI AudioEngine init & poll (safe even on headless systems without audio hardware)
    {
        bool comOk = ui::Engine::Get().Init();
        t.Check(comOk, "d2d_wic_com_engine_init");
        AudioEngine eng;
        bool initOk = eng.Init();
        t.Check(initOk, "wasapi_enumerator_init");
        AudioSnapshot snap = eng.Poll();
        t.Check(snap.master.volume >= 0.0f && snap.master.volume <= 1.0f, "wasapi_poll_master_range");
        t.Check(snap.mic.volume >= 0.0f && snap.mic.volume <= 1.0f, "wasapi_poll_mic_range");
        eng.Shutdown();
    }

    // 7. Monitor Hz query & frame-rate-independent animation spring verification
    {
        float hz = ui::QueryMonitorRefreshHz(nullptr);
        t.Check(hz >= 30.0f && hz <= 360.0f, "monitor_refresh_hz_valid");
        float v60 = 0.0f, v240 = 0.0f;
        for (int i = 0; i < 6; ++i) ui::StepApproach(v60, 1.0f, 1.0f / 60.0f, 0.06f);
        for (int i = 0; i < 24; ++i) ui::StepApproach(v240, 1.0f, 1.0f / 240.0f, 0.06f);
        t.Check(fabsf(v60 - v240) < 0.005f, "animation_hz_invariance_60_vs_240");
    }

    // 8. Offscreen Direct2D preview PNG verification
    {
        std::wstring tmpPng = PathJoin(reportDir, L"_selftest_preview.png");
        bool rendered = ui::MainWindow::RenderDemoPreview(tmpPng);
        std::vector<uint8_t> bytes;
        bool validPng = rendered && ReadWholeFile(tmpPng, bytes) && bytes.size() > 8000 &&
                        bytes[0] == 0x89 && bytes[1] == 'P' && bytes[2] == 'N' && bytes[3] == 'G';
        t.Check(validPng, "d2d_offscreen_preview_png");
        DeleteFileW(tmpPng.c_str());
    }

    std::string header = "ECHO Self-Test Report\n=====================\nPassed: " +
                         std::to_string(t.passed) + "  Failed: " + std::to_string(t.failed) + "\n\n";
    std::string full = header + t.log;
    WriteWholeFile(PathJoin(reportDir, L"selftest_report.txt"), full.data(), full.size());
    return t.failed == 0 ? 0 : 1;
}

} // namespace echo
