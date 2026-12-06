// ECHO — always-on-top Matte Hardware Mic Sentinel pill (smooth ballistic 5-LED VU meter).
#include "mic_pill.h"
#include <algorithm>
#include <cmath>

namespace echo { namespace ui {

bool MicPillWindow::CreatePill(int savedX, int savedY, std::function<void()> onToggleMic,
                               std::function<void(int, int)> onMoved) {
    onToggleMic_ = std::move(onToggleMic);
    onMoved_ = std::move(onMoved);
    SetCaptionHeight(42.0f);
    if (!Create(L"ECHO Mic Sentinel", 180, 38, nullptr, false, true)) return false;

    if (savedX != INT_MIN && savedY != INT_MIN) {
        RECT wr{};
        GetWindowRect(Handle(), &wr);
        int pw = std::max<int>(40, wr.right - wr.left);
        int ph = std::max<int>(24, wr.bottom - wr.top);
        POINT pt{savedX, savedY};
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        RECT wa{};
        if (mon && GetMonitorInfoW(mon, &mi)) wa = mi.rcWork;
        else SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        int x = std::max<int>(wa.left, std::min<int>(wa.right - pw, savedX));
        int y = std::max<int>(wa.top, std::min<int>(wa.bottom - ph, savedY));
        SetWindowPos(Handle(), HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    }
    return true;
}

void MicPillWindow::UpdateState(bool micAvailable, bool muted, float peak, bool duckingActive, Lang lang) {
    bool discrete = (available_ != micAvailable) || (muted_ != muted) || (ducking_ != duckingActive) || (lang_ != lang);
    available_ = micAvailable;
    muted_ = muted;
    targetPeak_ = muted ? 0.0f : Clamp01(peak);
    ducking_ = duckingActive;
    lang_ = lang;
    if (Handle() && IsWindowVisible(Handle())) {
        if (discrete || fabsf(targetPeak_ - smoothPeak_) > 0.01f) {
            RequestAnimation();
        }
    }
}

bool MicPillWindow::OnAnimate(float dt) {
    bool more = false;
    float tau = targetPeak_ > smoothPeak_ ? 0.025f : 0.14f;
    more |= StepApproach(smoothPeak_, targetPeak_, dt, tau, 0.004f);
    more |= StepApproach(hoverAnim_, hoverToggle_ ? 1.0f : 0.0f, dt, 0.055f);
    return more;
}

void MicPillWindow::OnPaint(Graphics& g) {
    float w = Width(), h = Height();
    Color chassis = Color::FromHex(0x161719);
    Color seam = Color::FromHex(0x32353B);
    Color led = !available_ ? Color::FromHex(0x6D7178)
              : (muted_ ? Color::FromHex(0xD94343) : Color::FromHex(0x34C77B));
    Color txt = Color::FromHex(0xE8E6E1);

    g.Clear(chassis);
    g.FillRoundRect({0, 0, w, h}, 6.0f, chassis);
    g.DrawRoundRect({0, 0, w, h}, 6.0f, muted_ ? led.WithAlpha(0.75f) : seam, 1.2f);

    // Tactile hardware mute switch on left
    toggleRc_ = {5.0f, 5.0f, 28.0f, h - 10.0f};
    g.FillRoundRect(toggleRc_, 4.0f, Color::Lerp(Color::FromHex(0x212327), Color::FromHex(0x2D3036), hoverAnim_));
    g.DrawRoundRect(toggleRc_, 4.0f, led.WithAlpha(0.55f), 1.0f);
    g.FillCircle(toggleRc_.Cx(), toggleRc_.Cy(), 4.5f, led);
    if (muted_) {
        g.DrawLine(toggleRc_.x + 7.0f, toggleRc_.Bottom() - 7.0f,
                   toggleRc_.Right() - 7.0f, toggleRc_.y + 7.0f, led, 1.6f);
    }

    std::wstring lbl = !available_ ? T(lang_, L"MİK YOK", L"NO MIC")
                     : (muted_ ? T(lang_, L"SESSİZ", L"MUTED")
                               : T(lang_, L"MİK CANLI", L"MIC LIVE"));
    g.DrawText(lbl, {40.0f, 0.0f, 82.0f, h}, muted_ ? Color::FromHex(0xF08080) : txt,
               10.6f, Weight::Bold, Align::Left, VAlign::Center, true);

    // 5-segment horizontal studio LED bar on right
    float bx = w - 52.0f;
    float by = h * 0.5f - 5.0f;
    float lvl = muted_ ? 0.0f : std::min(1.0f, smoothPeak_ * 1.5f);
    for (int i = 0; i < 5; ++i) {
        float thresh = (i + 1) * 0.19f;
        bool lit = (lvl >= thresh * 0.65f);
        Color segCol = i < 3 ? Color::FromHex(0x34C77B)
                     : (i == 3 ? Color::FromHex(0xE86A2C) : Color::FromHex(0xD94343));
        g.FillRoundRect({bx + i * 9.0f, by, 6.0f, 10.0f}, 1.5f, lit ? segCol : Color::FromHex(0x23252A));
    }
}

bool MicPillWindow::OnIsInteractiveCaptionPoint(float x, float y) const { return toggleRc_.Contains(x, y); }

void MicPillWindow::OnMouseMove(float x, float y) {
    bool h = toggleRc_.Contains(x, y);
    if (h != hoverToggle_) { hoverToggle_ = h; SetCursorHand(h); RequestAnimation(); }
}

void MicPillWindow::OnMouseLeave() {
    hoverToggle_ = false;
    pressedToggle_ = false;
    SetCursorHand(false);
    RequestAnimation();
}

void MicPillWindow::OnMouseDown(float x, float y, int) { pressedToggle_ = toggleRc_.Contains(x, y); }

void MicPillWindow::OnMouseUp(float x, float y, int) {
    bool p = pressedToggle_;
    pressedToggle_ = false;
    bool nowHov = toggleRc_.Contains(x, y);
    if (nowHov != hoverToggle_) { hoverToggle_ = nowHov; SetCursorHand(nowHov); RequestAnimation(); }
    if (p && nowHov && onToggleMic_) onToggleMic_();
}

bool MicPillWindow::OnCustomMessage(UINT msg, WPARAM, LPARAM, LRESULT&) {
    if (msg == WM_EXITSIZEMOVE && Handle() && onMoved_) {
        RECT rc{};
        if (GetWindowRect(Handle(), &rc)) onMoved_(rc.left, rc.top);
    }
    return false;
}

}} // namespace echo::ui
