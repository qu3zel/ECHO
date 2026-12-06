// ECHO — main Direct2D Acoustic Studio window (per-app mixer, auto-ducker, mic sentinel, tray).
#pragma once
#include "d2d_renderer.h"
#include "mic_pill.h"
#include "../core/config.h"
#include "../core/audio_engine.h"
#include "../core/ducker.h"
#include <shellapi.h>
#include <unordered_map>

namespace echo { namespace ui {

class MainWindow : public FramelessWindow {
public:
    MainWindow() = default;
    ~MainWindow() override;

    void Initialize();
    static bool RenderDemoPreview(const std::wstring& outPngPath);

protected:
    void OnPaint(Graphics& g) override;
    void OnMouseMove(float x, float y) override;
    void OnMouseLeave() override;
    void OnMouseDown(float x, float y, int btn) override;
    void OnMouseUp(float x, float y, int btn) override;
    void OnMouseWheel(float x, float y, float delta) override;
    void OnKeyDown(UINT vk) override;
    void OnTimer(UINT_PTR id) override;
    void OnResize(float w, float h) override;
    bool OnIsInteractiveCaptionPoint(float x, float y) const override;
    void OnDeviceLost() override;
    bool OnCustomMessage(UINT msg, WPARAM wp, LPARAM lp, LRESULT& out) override;
    bool OnCloseRequested() override;
    void OnDestroy() override;

private:
    struct HitItem {
        std::string id;
        Rect rc;
        int index = -1;
        std::wstring appKey;
        bool enabled = true;
    };

    void PaintScene(Graphics& g, float w, float h, bool recordHits);
    void PaintTitleBar(Graphics& g, float w, bool recordHits);
    void PaintSidebar(Graphics& g, Rect area, bool recordHits);
    void PaintMixerArea(Graphics& g, Rect area, bool recordHits);
    void PaintToast(Graphics& g, float w, float h);
    void PaintQuickTour(Graphics& g, float w, float h, bool recordHits);
    void DrawWaveMark(Graphics& g, float cx, float cy, float size);
    void DrawMeterBar(Graphics& g, Rect rc, float peak, Color c0, Color c1);
    void DrawSlider(Graphics& g, Rect rc, float val, Color fill, bool hovered);

    void AddHit(bool record, const std::string& id, Rect rc, int index = -1, bool enabled = true, const std::wstring& appKey = L"");
    const HitItem* HitAt(float x, float y) const;
    void TriggerAction(const std::string& id, const std::wstring& appKey, float clickX);
    void HandleDragAt(float x);
    AudioSessionInfo* FindSession(const std::wstring& appKey);

    void PollAudioStep();
    void ApplyRememberedVolumes();
    void RefreshIcons();
    void RegisterMicHotkey();
    void UnregisterMicHotkey();
    void SetupTrayIcon();
    void RemoveTrayIcon();
    void ShowTrayMenu();
    void RestoreDuckingAndExit();
    void SetToast(const std::wstring& msg, Color accent);
    void StartQuickTour();
    void FinishQuickTour();
    AppRole RoleForApp(const std::wstring& appKey) const;
    bool IsRemembered(const std::wstring& appKey) const;
    const wchar_t* Tr(const wchar_t* tr, const wchar_t* en) const { return T(lang_, tr, en); }

    EchoConfig cfg_;
    Lang lang_ = Lang::En;
    AudioEngine audio_;
    AutoDucker ducker_;
    AudioSnapshot snap_;
    std::unique_ptr<MicPillWindow> micPill_;
    std::unordered_map<std::wstring, std::unique_ptr<Image>> iconCache_;
    std::unordered_map<std::wstring, bool> appliedInitialVol_;

    bool trayAdded_ = false;
    NOTIFYICONDATAW nid_{};
    UINT msgTaskbarCreated_ = 0;
    bool hotkeyOk_ = false;
    bool exiting_ = false;
    ULONGLONG lastTickMs_ = 0;

    std::vector<HitItem> hits_;
    Rect listViewport_{};
    float scrollY_ = 0.0f;
    float maxScroll_ = 0.0f;
    std::string hoverId_;
    int hoverIndex_ = -1;
    std::string pressedId_;
    std::wstring pressedAppKey_;
    // Active slider dragging state (keyed by appKey to survive 65ms session re-sorting!)
    std::string dragId_;
    std::wstring dragAppKey_;
    Rect dragSliderRc_{};

    std::wstring toastText_;
    Color toastColor_ = Color::FromHex(0x38BDF8);
    ULONGLONG toastUntilTick_ = 0;

    int tourStep_ = -1;
    Rect tourMicRc_{}, tourDuckRc_{}, tourMixerRc_{}, tourScaleRc_{};
};

}} // namespace echo::ui
