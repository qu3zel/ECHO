// ECHO — main Direct2D window (Dieter Rams / Analog Studio Mixing Console + Hz-synced animations).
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
    bool OnAnimate(float dt) override;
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
        Rect trackRc{}; // unclipped fader track rect for exact 0-100% drag mapping
        int index = -1;
        std::wstring appKey;
        bool enabled = true;
    };

    struct MeterAnim {
        float level = 0.0f;
        float peakHold = 0.0f;
        float holdTimer = 0.0f;
        float smoothVol = 1.0f;
        bool initialized = false;
    };

    void PaintScene(Graphics& g, float w, float h, bool recordHits);
    void PaintTitleBar(Graphics& g, float w, bool recordHits);
    void PaintRackStrip(Graphics& g, Rect area, bool recordHits);
    void PaintConsoleDesk(Graphics& g, Rect area, bool recordHits);
    void PaintToast(Graphics& g, float w, float h);
    void PaintQuickTour(Graphics& g, float w, float h, bool recordHits);

    void DrawConsoleMark(Graphics& g, float cx, float cy, float size);
    void DrawHardwareSwitch(Graphics& g, Rect rc, float animT, Color activeColor);
    void DrawHorizontalLedMeter(Graphics& g, Rect rc, float level, float peakHold, int segments);
    void DrawVerticalLedMeter(Graphics& g, Rect rc, float level, float peakHold, int segments);
    void DrawHorizontalFader(Graphics& g, Rect rc, float val, Color capColor, float hoverT);
    void DrawVerticalFader(Graphics& g, Rect rc, float val, Color capColor, float hoverT);

    void AddHit(bool record, const std::string& id, Rect rc, int index = -1, bool enabled = true,
                const std::wstring& appKey = L"", Rect trackRc = {});
    const HitItem* HitAt(float x, float y) const;
    float HoverT(const std::string& id, int index = -1) const;
    static std::string AnimKey(const std::string& id, int index);
    void TriggerAction(const std::string& id, const std::wstring& appKey);
    void HandleDragAt(float x, float y);
    AudioSessionInfo* FindSession(const std::wstring& appKey);

    static bool StepMeterBallistics(MeterAnim& m, float targetLevel, float dt);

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
    Rect deskViewport_{};
    float scrollX_ = 0.0f;
    float scrollTargetX_ = 0.0f;
    float maxScrollX_ = 0.0f;
    std::string hoverId_;
    int hoverIndex_ = -1;
    std::string pressedId_;
    std::wstring pressedAppKey_;
    std::string dragId_;
    std::wstring dragAppKey_;
    Rect dragSliderRc_{};

    // Hz-synced smooth animation states
    std::unordered_map<std::string, float> hoverAnims_;
    std::unordered_map<std::wstring, MeterAnim> appMeters_;
    MeterAnim micMeter_{};
    MeterAnim masterMeter_{};
    float pillSwAnim_ = 1.0f;
    float duckSwAnim_ = 1.0f;
    float remSwAnim_ = 1.0f;
    float toastAnim_ = 0.0f;
    float tourFadeAnim_ = 0.0f;
    Rect tourSpotCur_{};
    bool tourSpotInit_ = false;

    std::wstring toastText_;
    Color toastColor_ = Color::FromHex(0xE86A2C);
    ULONGLONG toastUntilTick_ = 0;

    int tourStep_ = -1;
    Rect tourMicRc_{}, tourDuckRc_{}, tourDeskRc_{}, tourScaleRc_{};
};

}} // namespace echo::ui
