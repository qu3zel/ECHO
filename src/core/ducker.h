// ECHO — smooth voice-activity Auto-Ducking state machine (pure deterministic logic).
#pragma once
#include "config.h"
#include <unordered_map>

namespace echo {

struct SessionDuckInput {
    std::wstring appKey;   // lowercase exeName (e.g. "spotify.exe")
    AppRole role = AppRole::Normal;
    float currentVolume = 1.0f;
    float peakLevel = 0.0f;
    bool muted = false;
};

struct SessionDuckCommand {
    std::wstring appKey;
    float newVolume = 1.0f;
};

class AutoDucker {
public:
    // Advances ducking state by `dtSec` and returns desired volume changes for duckable apps.
    // `skipAppKey` (if non-empty) prevents fighting an actively dragged slider.
    std::vector<SessionDuckCommand> Step(const std::vector<SessionDuckInput>& sessions,
                                         bool enabled,
                                         float duckFactor,
                                         float voiceThreshold,
                                         float dtSec,
                                         const std::wstring& skipAppKey = L"");

    // Notify ducker when the user manually moves a Duckable app's volume slider.
    void OnUserSetVolume(const std::wstring& appKey, AppRole role, float userVol);

    // Returns the un-ducked base volume for `appKey` (or `fallback` if not tracked).
    float BaseVolumeFor(const std::wstring& appKey, float fallback) const;

    // Returns restore commands for all currently ducked apps (e.g. on exit or disabling Auto-Duck).
    std::vector<SessionDuckCommand> BuildRestoreAll();

    bool IsDuckingActive() const { return currentGain_ < 0.995f; }
    float CurrentGain() const { return currentGain_; }
    const std::wstring& ActiveTriggerApp() const { return activeTrigger_; }

private:
    float currentGain_ = 1.0f;
    float holdRemainingSec_ = 0.0f;
    std::wstring activeTrigger_;
    std::unordered_map<std::wstring, float> baseVolumes_;
    std::unordered_map<std::wstring, float> lastApplied_;
};

} // namespace echo
