// ECHO — native Windows Core Audio (WASAPI) per-app mixer, master & mic monitor.
#pragma once
#include "common.h"
#include "config.h"
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <endpointvolume.h>

#ifndef __IAudioMeterInformation_INTERFACE_DEFINED__
#define __IAudioMeterInformation_INTERFACE_DEFINED__
struct IAudioMeterInformation : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetPeakValue(float* pfPeak) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMeteringChannelCount(UINT* pnChannelCount) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetChannelsPeakValues(UINT32 u32ChannelCount, float* afPeakValues) = 0;
    virtual HRESULT STDMETHODCALLTYPE QueryHardwareSupport(DWORD* pdwHardwareSupportMask) = 0;
};
#endif

inline constexpr IID kIID_IAudioMeterInformation = {
    0xC02216F6, 0x8C67, 0x4B5B, {0x9D, 0x00, 0xD0, 0x08, 0xE7, 0x3E, 0x00, 0x64}
};

namespace echo {

struct AudioSessionInfo {
    std::wstring appKey;        // lowercase exeName (e.g. "spotify.exe") or "system_sounds"
    std::wstring displayName;   // friendly name ("Spotify", "Discord", "System Sounds")
    std::wstring exeName;       // "Spotify.exe"
    std::wstring exePath;       // full path for icon extraction
    DWORD pid = 0;
    float volume = 1.0f;        // 0.0 .. 1.0
    float peak = 0.0f;          // 0.0 .. 1.0 live meter
    bool muted = false;
    bool active = false;        // AudioSessionStateActive
    bool isSystemSounds = false;
};

struct EndpointState {
    bool available = false;
    std::wstring deviceName;
    float volume = 1.0f;
    float peak = 0.0f;
    bool muted = false;
};

struct AudioSnapshot {
    EndpointState master;
    EndpointState mic;
    std::vector<AudioSessionInfo> sessions;
};

class AudioEngine {
public:
    AudioEngine() = default;
    ~AudioEngine() { Shutdown(); }
    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool Init();
    void Shutdown();

    // Polls current default playback/capture endpoints and active per-app WASAPI sessions.
    AudioSnapshot Poll();

    // Controls (safe no-op if endpoint/session no longer exists).
    bool SetMasterVolume(float vol);
    bool SetMasterMute(bool muted);
    bool ToggleMasterMute();

    bool SetMicMute(bool muted);
    bool ToggleMicMute(bool* outNewMuted = nullptr);
    bool SetMicVolume(float vol);

    // Sets volume/mute for ALL sessions belonging to `appKey` (e.g. all Chrome tabs).
    bool SetAppVolume(const std::wstring& appKey, float vol);
    bool SetAppMute(const std::wstring& appKey, bool muted);

private:
    struct LiveSession {
        std::wstring appKey;
        ISimpleAudioVolume* vol = nullptr;
        IAudioMeterInformation* meter = nullptr;
    };

    void ReleaseSessionCache();
    void RefreshEndpoints();
    static std::wstring QueryDeviceFriendlyName(IMMDevice* dev);

    IMMDeviceEnumerator* enumerator_ = nullptr;
    IMMDevice* renderDev_ = nullptr;
    IAudioEndpointVolume* masterVol_ = nullptr;
    IAudioMeterInformation* masterMeter_ = nullptr;
    IAudioSessionManager2* sessionMgr_ = nullptr;
    std::wstring renderName_;

    IMMDevice* captureDev_ = nullptr;
    IAudioEndpointVolume* micVol_ = nullptr;
    IAudioMeterInformation* micMeter_ = nullptr;
    std::wstring captureName_;

    std::vector<LiveSession> liveSessions_;
    ULONGLONG lastEndpointCheck_ = 0;
    std::wstring renderId_;
    std::wstring captureId_;
};

} // namespace echo
