#include "ducker.h"
#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace echo {

static constexpr float kHoldDurationSec = 1.10f;
static constexpr float kAttackTauSec    = 0.09f;
static constexpr float kReleaseTauSec   = 0.35f;

void AutoDucker::OnUserSetVolume(const std::wstring& appKey, AppRole role, float userVol) {
    if (role != AppRole::Duckable) return; // never track Normal/Priority apps in duck restore table!
    float v = Clamp01(userVol);
    if (currentGain_ > 0.05f && currentGain_ < 0.995f) {
        baseVolumes_[appKey] = Clamp01(v / currentGain_);
    } else {
        baseVolumes_[appKey] = v;
    }
    lastApplied_[appKey] = v;
}

float AutoDucker::BaseVolumeFor(const std::wstring& appKey, float fallback) const {
    auto it = baseVolumes_.find(appKey);
    return it != baseVolumes_.end() ? it->second : Clamp01(fallback);
}

std::vector<SessionDuckCommand> AutoDucker::BuildRestoreAll() {
    std::vector<SessionDuckCommand> cmds;
    for (const auto& kv : baseVolumes_) {
        auto it = lastApplied_.find(kv.first);
        if (it != lastApplied_.end() && fabsf(it->second - kv.second) > 0.001f) {
            cmds.push_back({kv.first, kv.second});
        }
    }
    currentGain_ = 1.0f;
    holdRemainingSec_ = 0.0f;
    activeTrigger_.clear();
    baseVolumes_.clear();
    lastApplied_.clear();
    return cmds;
}

std::vector<SessionDuckCommand> AutoDucker::Step(const std::vector<SessionDuckInput>& sessions,
                                                 bool enabled,
                                                 float duckFactor,
                                                 float voiceThreshold,
                                                 float dtSec,
                                                 const std::wstring& skipAppKey) {
    dtSec = std::max(0.001f, std::min(0.5f, dtSec));
    duckFactor = std::max(0.08f, std::min(0.85f, duckFactor));

    if (!enabled) {
        return BuildRestoreAll();
    }

    std::vector<SessionDuckCommand> cmds;

    // 0. If any previously ducked app was switched out of Duckable role mid-duck, immediately restore it!
    std::unordered_set<std::wstring> currentDuckables;
    for (const auto& s : sessions) {
        if (s.role == AppRole::Duckable) currentDuckables.insert(s.appKey);
    }
    for (auto it = baseVolumes_.begin(); it != baseVolumes_.end(); ) {
        if (currentDuckables.find(it->first) == currentDuckables.end()) {
            auto lIt = lastApplied_.find(it->first);
            if (lIt != lastApplied_.end() && fabsf(lIt->second - it->second) > 0.001f) {
                cmds.push_back({it->first, it->second});
            }
            lastApplied_.erase(it->first);
            it = baseVolumes_.erase(it);
        } else {
            ++it;
        }
    }

    // 1. Check whether any Priority app is actively producing sound above threshold
    bool priorityTalking = false;
    std::wstring loudestApp;
    float loudestPeak = 0.0f;
    for (const auto& s : sessions) {
        if (s.role == AppRole::Priority && !s.muted && s.peakLevel >= voiceThreshold) {
            priorityTalking = true;
            if (s.peakLevel > loudestPeak) {
                loudestPeak = s.peakLevel;
                loudestApp = s.appKey;
            }
        }
    }

    if (priorityTalking) {
        holdRemainingSec_ = kHoldDurationSec;
        activeTrigger_ = loudestApp;
    } else if (holdRemainingSec_ > 0.0f) {
        holdRemainingSec_ = std::max(0.0f, holdRemainingSec_ - dtSec);
        if (holdRemainingSec_ <= 0.0f) activeTrigger_.clear();
    }

    // 2. Smoothly ramp gain toward targetGain
    float targetGain = (priorityTalking || holdRemainingSec_ > 0.0f) ? duckFactor : 1.0f;
    float tau = (targetGain < currentGain_) ? kAttackTauSec : kReleaseTauSec;
    float alpha = 1.0f - expf(-dtSec / tau);
    currentGain_ += (targetGain - currentGain_) * alpha;
    if (fabsf(currentGain_ - targetGain) < 0.004f) currentGain_ = targetGain;

    // 3. Apply gain to every Duckable app (skipping any app actively dragged by the user)
    float eps = (currentGain_ >= 0.999f) ? 0.001f : 0.008f;
    for (const auto& s : sessions) {
        if (s.role != AppRole::Duckable) continue;
        if (!skipAppKey.empty() && s.appKey == skipAppKey) continue;

        auto bIt = baseVolumes_.find(s.appKey);
        if (bIt == baseVolumes_.end()) {
            baseVolumes_[s.appKey] = Clamp01(s.currentVolume);
            lastApplied_[s.appKey] = Clamp01(s.currentVolume);
        } else {
            auto lIt = lastApplied_.find(s.appKey);
            float expected = (lIt != lastApplied_.end()) ? lIt->second : bIt->second;
            if (fabsf(s.currentVolume - expected) > 0.035f) {
                baseVolumes_[s.appKey] = (currentGain_ > 0.05f) ? Clamp01(s.currentVolume / currentGain_) : Clamp01(s.currentVolume);
            }
        }

        float desired = Clamp01(baseVolumes_[s.appKey] * currentGain_);
        if (fabsf(desired - s.currentVolume) > eps) {
            cmds.push_back({s.appKey, desired});
            lastApplied_[s.appKey] = desired;
        }
    }

    if (currentGain_ >= 0.999f) {
        baseVolumes_.clear();
        lastApplied_.clear();
    }

    return cmds;
}

} // namespace echo
