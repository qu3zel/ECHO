// ECHO — native Windows Core Audio (WASAPI) implementation.
#include "audio_engine.h"
#include <functiondiscoverykeys_devpkey.h>
#include <propsys.h>
#include <algorithm>
#include <map>

namespace echo {

namespace {

std::wstring GetDeviceIdString(IMMDevice* dev) {
    if (!dev) return L"";
    LPWSTR id = nullptr;
    if (FAILED(dev->GetId(&id)) || !id) return L"";
    std::wstring s(id);
    CoTaskMemFree(id);
    return s;
}

bool QueryProcessImage(DWORD pid, std::wstring& outPath, std::wstring& outName) {
    if (pid == 0) return false;
    HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hp) return false;
    wchar_t buf[MAX_PATH * 4];
    DWORD sz = MAX_PATH * 4;
    bool ok = QueryFullProcessImageNameW(hp, 0, buf, &sz) != FALSE && sz > 0;
    CloseHandle(hp);
    if (!ok) return false;
    outPath.assign(buf, sz);
    outName = PathFileName(outPath);
    return true;
}

std::wstring PrettyAppTitle(const std::wstring& rmDisplay, const std::wstring& exeName, bool isSys) {
    if (isSys) return L"System Sounds";
    if (!rmDisplay.empty() && rmDisplay.find(L"@%") == std::wstring::npos && rmDisplay.find(L"AudioSrv") == std::wstring::npos) {
        return rmDisplay;
    }
    std::wstring base = StripExeExtension(exeName);
    if (!base.empty()) base[0] = (wchar_t)towupper(base[0]);
    return base.empty() ? L"Application" : base;
}

} // namespace

bool AudioEngine::Init() {
    if (enumerator_) return true;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator_));
    if (FAILED(hr) || !enumerator_) {
        enumerator_ = nullptr;
        return false;
    }
    RefreshEndpoints();
    return true;
}

void AudioEngine::ReleaseSessionCache() {
    for (auto& s : liveSessions_) {
        if (s.vol) s.vol->Release();
        if (s.meter) s.meter->Release();
    }
    liveSessions_.clear();
}

void AudioEngine::Shutdown() {
    ReleaseSessionCache();
    if (sessionMgr_) { sessionMgr_->Release(); sessionMgr_ = nullptr; }
    if (masterMeter_) { masterMeter_->Release(); masterMeter_ = nullptr; }
    if (masterVol_) { masterVol_->Release(); masterVol_ = nullptr; }
    if (renderDev_) { renderDev_->Release(); renderDev_ = nullptr; }
    if (micMeter_) { micMeter_->Release(); micMeter_ = nullptr; }
    if (micVol_) { micVol_->Release(); micVol_ = nullptr; }
    if (captureDev_) { captureDev_->Release(); captureDev_ = nullptr; }
    if (enumerator_) { enumerator_->Release(); enumerator_ = nullptr; }
    renderId_.clear();
    captureId_.clear();
}

std::wstring AudioEngine::QueryDeviceFriendlyName(IMMDevice* dev) {
    if (!dev) return L"";
    IPropertyStore* store = nullptr;
    if (FAILED(dev->OpenPropertyStore(STGM_READ, &store)) || !store) return L"";
    PROPVARIANT pv;
    PropVariantInit(&pv);
    std::wstring name;
    if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal) {
        name = pv.pwszVal;
    }
    PropVariantClear(&pv);
    store->Release();
    return name;
}

void AudioEngine::RefreshEndpoints() {
    if (!enumerator_) return;

    // Default playback (render) endpoint
    IMMDevice* newRender = nullptr;
    if (SUCCEEDED(enumerator_->GetDefaultAudioEndpoint(eRender, eConsole, &newRender)) && newRender) {
        std::wstring nid = GetDeviceIdString(newRender);
        if (nid != renderId_ || !renderDev_) {
            ReleaseSessionCache();
            if (sessionMgr_) { sessionMgr_->Release(); sessionMgr_ = nullptr; }
            if (masterMeter_) { masterMeter_->Release(); masterMeter_ = nullptr; }
            if (masterVol_) { masterVol_->Release(); masterVol_ = nullptr; }
            if (renderDev_) { renderDev_->Release(); renderDev_ = nullptr; }
            renderDev_ = newRender;
            renderId_ = nid;
            renderName_ = QueryDeviceFriendlyName(renderDev_);
            renderDev_->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&masterVol_));
            renderDev_->Activate(kIID_IAudioMeterInformation, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&masterMeter_));
            renderDev_->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&sessionMgr_));
        } else {
            newRender->Release();
        }
    } else {
        ReleaseSessionCache();
        if (sessionMgr_) { sessionMgr_->Release(); sessionMgr_ = nullptr; }
        if (masterMeter_) { masterMeter_->Release(); masterMeter_ = nullptr; }
        if (masterVol_) { masterVol_->Release(); masterVol_ = nullptr; }
        if (renderDev_) { renderDev_->Release(); renderDev_ = nullptr; }
        renderId_.clear();
        renderName_.clear();
    }

    // Default microphone (capture) endpoint — prefer eCommunications, fallback eConsole
    IMMDevice* newCapture = nullptr;
    if (FAILED(enumerator_->GetDefaultAudioEndpoint(eCapture, eCommunications, &newCapture)) || !newCapture) {
        enumerator_->GetDefaultAudioEndpoint(eCapture, eConsole, &newCapture);
    }
    if (newCapture) {
        std::wstring nid = GetDeviceIdString(newCapture);
        if (nid != captureId_ || !captureDev_) {
            if (micMeter_) { micMeter_->Release(); micMeter_ = nullptr; }
            if (micVol_) { micVol_->Release(); micVol_ = nullptr; }
            if (captureDev_) { captureDev_->Release(); captureDev_ = nullptr; }
            captureDev_ = newCapture;
            captureId_ = nid;
            captureName_ = QueryDeviceFriendlyName(captureDev_);
            captureDev_->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&micVol_));
            captureDev_->Activate(kIID_IAudioMeterInformation, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&micMeter_));
        } else {
            newCapture->Release();
        }
    } else {
        if (micMeter_) { micMeter_->Release(); micMeter_ = nullptr; }
        if (micVol_) { micVol_->Release(); micVol_ = nullptr; }
        if (captureDev_) { captureDev_->Release(); captureDev_ = nullptr; }
        captureId_.clear();
        captureName_.clear();
    }
    lastEndpointCheck_ = GetTickCount64();
}

AudioSnapshot AudioEngine::Poll() {
    AudioSnapshot snap;
    if (!enumerator_) return snap;

    // Re-verify default audio endpoints every 2 seconds (hot-plugged headphones/USB mics)
    if (GetTickCount64() - lastEndpointCheck_ > 2000ULL) {
        RefreshEndpoints();
    }

    bool needRefresh = false;
    if (masterVol_) {
        float v = 1.0f; BOOL m = FALSE;
        if (SUCCEEDED(masterVol_->GetMasterVolumeLevelScalar(&v)) && SUCCEEDED(masterVol_->GetMute(&m))) {
            snap.master.available = true;
            snap.master.deviceName = renderName_;
            snap.master.volume = Clamp01(v);
            snap.master.muted = (m != FALSE);
            if (masterMeter_) {
                float pk = 0.0f;
                if (SUCCEEDED(masterMeter_->GetPeakValue(&pk))) snap.master.peak = snap.master.muted ? 0.0f : Clamp01(pk);
            }
        } else {
            needRefresh = true;
        }
    }

    if (micVol_) {
        float v = 1.0f; BOOL m = FALSE;
        if (SUCCEEDED(micVol_->GetMasterVolumeLevelScalar(&v)) && SUCCEEDED(micVol_->GetMute(&m))) {
            snap.mic.available = true;
            snap.mic.deviceName = captureName_;
            snap.mic.volume = Clamp01(v);
            snap.mic.muted = (m != FALSE);
            if (micMeter_) {
                float pk = 0.0f;
                if (SUCCEEDED(micMeter_->GetPeakValue(&pk))) snap.mic.peak = snap.mic.muted ? 0.0f : Clamp01(pk);
            }
        } else {
            needRefresh = true;
        }
    }
    if (needRefresh) RefreshEndpoints();

    ReleaseSessionCache();
    if (!sessionMgr_) return snap;

    IAudioSessionEnumerator* sesEnum = nullptr;
    if (FAILED(sessionMgr_->GetSessionEnumerator(&sesEnum)) || !sesEnum) return snap;

    int count = 0;
    sesEnum->GetCount(&count);
    std::map<std::wstring, AudioSessionInfo> grouped;
    DWORD selfPid = GetCurrentProcessId();

    for (int i = 0; i < count; ++i) {
        IAudioSessionControl* ctrl = nullptr;
        if (FAILED(sesEnum->GetSession(i, &ctrl)) || !ctrl) continue;

        AudioSessionState state = AudioSessionStateExpired;
        ctrl->GetState(&state);
        if (state == AudioSessionStateExpired) {
            ctrl->Release();
            continue;
        }

        IAudioSessionControl2* ctrl2 = nullptr;
        if (FAILED(ctrl->QueryInterface(__uuidof(IAudioSessionControl2), reinterpret_cast<void**>(&ctrl2))) || !ctrl2) {
            ctrl->Release();
            continue;
        }

        bool isSys = (ctrl2->IsSystemSoundsSession() == S_OK);
        DWORD pid = 0;
        ctrl2->GetProcessId(&pid);
        if (!isSys && pid == selfPid) {
            ctrl2->Release();
            ctrl->Release();
            continue;
        }

        std::wstring exePath, exeName;
        if (!isSys) QueryProcessImage(pid, exePath, exeName);
        if (!isSys && exeName.empty()) exeName = L"pid_" + std::to_wstring(pid) + L".exe";

        LPWSTR dispPtr = nullptr;
        std::wstring dispName;
        if (SUCCEEDED(ctrl->GetDisplayName(&dispPtr)) && dispPtr) {
            dispName = dispPtr;
            CoTaskMemFree(dispPtr);
        }

        std::wstring key = isSys ? L"system_sounds" : ToLowerW(exeName);

        ISimpleAudioVolume* vol = nullptr;
        IAudioMeterInformation* meter = nullptr;
        ctrl->QueryInterface(__uuidof(ISimpleAudioVolume), reinterpret_cast<void**>(&vol));
        ctrl->QueryInterface(kIID_IAudioMeterInformation, reinterpret_cast<void**>(&meter));

        float v = 1.0f; BOOL m = FALSE; float pk = 0.0f;
        if (vol) {
            vol->GetMasterVolume(&v);
            vol->GetMute(&m);
        }
        if (meter) meter->GetPeakValue(&pk);

        if (vol) {
            liveSessions_.push_back({key, vol, meter});
        } else if (meter) {
            meter->Release();
        }

        bool isAct = (state == AudioSessionStateActive);
        bool isMuted = (m != FALSE);
        float effPeak = isMuted ? 0.0f : Clamp01(pk);

        auto it = grouped.find(key);
        if (it == grouped.end()) {
            AudioSessionInfo info;
            info.appKey = key;
            info.exeName = isSys ? L"System Sounds" : exeName;
            info.exePath = exePath;
            info.displayName = PrettyAppTitle(dispName, exeName, isSys);
            info.pid = pid;
            info.volume = Clamp01(v);
            info.peak = effPeak;
            info.muted = isMuted;
            info.active = isAct;
            info.isSystemSounds = isSys;
            grouped[key] = std::move(info);
        } else {
            // Merge multi-session apps: only muted if ALL sessions are muted; prefer active session's volume/metadata
            bool prevActive = it->second.active;
            it->second.muted = it->second.muted && isMuted;
            it->second.peak = std::max(it->second.peak, effPeak);
            it->second.active = prevActive || isAct;
            if (!prevActive && isAct) {
                it->second.volume = Clamp01(v);
                it->second.pid = pid;
                if (!dispName.empty()) it->second.displayName = PrettyAppTitle(dispName, exeName, isSys);
            }
            if (it->second.exePath.empty() && !exePath.empty()) it->second.exePath = exePath;
        }

        ctrl2->Release();
        ctrl->Release();
    }
    sesEnum->Release();

    for (auto& kv : grouped) snap.sessions.push_back(std::move(kv.second));
    std::sort(snap.sessions.begin(), snap.sessions.end(), [](const AudioSessionInfo& a, const AudioSessionInfo& b) {
        if (a.isSystemSounds != b.isSystemSounds) return !a.isSystemSounds;
        if (a.active != b.active) return a.active > b.active;
        return _wcsicmp(a.displayName.c_str(), b.displayName.c_str()) < 0;
    });
    return snap;
}

bool AudioEngine::SetMasterVolume(float vol) {
    if (!masterVol_) return false;
    return SUCCEEDED(masterVol_->SetMasterVolumeLevelScalar(Clamp01(vol), nullptr));
}

bool AudioEngine::SetMasterMute(bool muted) {
    if (!masterVol_) return false;
    return SUCCEEDED(masterVol_->SetMute(muted ? TRUE : FALSE, nullptr));
}

bool AudioEngine::ToggleMasterMute() {
    if (!masterVol_) return false;
    BOOL m = FALSE;
    if (FAILED(masterVol_->GetMute(&m))) return false;
    return SUCCEEDED(masterVol_->SetMute(m ? FALSE : TRUE, nullptr));
}

bool AudioEngine::SetMicMute(bool muted) {
    if (!micVol_) return false;
    return SUCCEEDED(micVol_->SetMute(muted ? TRUE : FALSE, nullptr));
}

bool AudioEngine::ToggleMicMute(bool* outNewMuted) {
    if (!micVol_) return false;
    BOOL m = FALSE;
    if (FAILED(micVol_->GetMute(&m))) return false;
    BOOL next = m ? FALSE : TRUE;
    if (FAILED(micVol_->SetMute(next, nullptr))) return false;
    if (outNewMuted) *outNewMuted = (next != FALSE);
    return true;
}

bool AudioEngine::SetMicVolume(float vol) {
    if (!micVol_) return false;
    return SUCCEEDED(micVol_->SetMasterVolumeLevelScalar(Clamp01(vol), nullptr));
}

bool AudioEngine::SetAppVolume(const std::wstring& appKey, float vol) {
    float v = Clamp01(vol);
    bool any = false;
    for (auto& s : liveSessions_) {
        if (s.appKey == appKey && s.vol) {
            if (SUCCEEDED(s.vol->SetMasterVolume(v, nullptr))) any = true;
        }
    }
    return any;
}

bool AudioEngine::SetAppMute(const std::wstring& appKey, bool muted) {
    bool any = false;
    for (auto& s : liveSessions_) {
        if (s.appKey == appKey && s.vol) {
            if (SUCCEEDED(s.vol->SetMute(muted ? TRUE : FALSE, nullptr))) any = true;
        }
    }
    return any;
}

} // namespace echo
