// ECHO — always-on-top floating Mic Sentinel status pill implementation.
#include "mic_pill.h"
#include <algorithm>
#include <cmath>

namespace echo { namespace ui {

bool MicPillWindow::CreatePill(int savedX, int savedY, std::function<void()> onToggleMic,
                               std::function<void(int, int)> onMoved) {
    onToggleMic_ = std::move(onToggleMic);
    onMoved_ = std::move(onMoved);
    SetCaptionHeight(42.0f);
    if (!Create(L"ECHO Mic Sentinel", 174, 40, nullptr, false, true)) return false;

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
    bool changed = (available_ != micAvailable) || (muted_ != muted) || (ducking_ != duckingActive) ||
                   (lang_ != lang) || (fabsf(lastPaintedPeak_ - peak) > 0.025f);
    available_ = micAvailable;
    muted_ = muted;
    peak_ = peak;
    ducking_ = duckingActive;
    lang_ = lang;
    if (changed && Handle() && IsWindowVisible(Handle())) {
        lastPaintedPeak_ = peak;
        Invalidate();
    }
}

void MicPillWindow::OnPaint(Graphics& g) {
    float w = Width(), h = Height();
    Color bg = Color::FromHex(0x0D121B);
    Color accent = !available_ ? Color::FromHex(0x64748B)
                 : (muted_ ? Color::FromHex(0xEF4444) : Color::FromHex(0x22C55E));
    Color txt = Color::FromHex(0xF1F5F9);

    g.Clear(bg);
    g.FillRoundRect({0, 0, w, h}, 10.0f, bg);
    g.DrawRoundRect({0, 0, w, h}, 10.0f, accent.WithAlpha(0.75f), 1.4f);

    // Clickable mic badge on left
    toggleRc_ = {5.0f, 5.0f, 30.0f, h - 10.0f};
    g.FillRoundRect(toggleRc_, 7.0f, hoverToggle_ ? accent.WithAlpha(0.28f) : accent.WithAlpha(0.16f));
    g.FillCircle(toggleRc_.Cx(), toggleRc_.Cy(), 5.0f, accent);
    if (muted_) {
        g.DrawLine(toggleRc_.x + 7.0f, toggleRc_.Bottom() - 7.0f,
                   toggleRc_.Right() - 7.0f, toggleRc_.y + 7.0f, accent, 1.8f);
    }

    // Status label
    std::wstring lbl = !available_ ? T(lang_, L"MİK YOK", L"NO MIC")
                     : (muted_ ? T(lang_, L"MİK KAPALI", L"MIC MUTED")
                               : T(lang_, L"MİK AÇIK", L"MIC LIVE"));
    g.DrawText(lbl, {41.0f, 0.0f, 84.0f, h}, muted_ ? Color::FromHex(0xFCA5A5) : txt,
               11.2f, Weight::Bold, Align::Left, VAlign::Center, true);

    // Mini 4-bar live acoustic level meter on right
    float bx = w - 42.0f;
    float baseY = h - 10.0f;
    float maxH = 18.0f;
    float lvl = muted_ ? 0.0f : std::min(1.0f, peak_ * 1.6f);
    for (int i = 0; i < 4; ++i) {
        float thresh = (i + 1) * 0.22f;
        float barH = 4.0f + (maxH - 4.0f) * ((i + 1) / 4.0f);
        bool lit = (lvl >= thresh * 0.65f);
        Color bc = lit ? (ducking_ ? Color::FromHex(0xF59E0B) : Color::FromHex(0x2DD4BF))
                       : Color::FromHex(0x1E293B);
        g.FillRoundRect({bx + i * 7.5f, baseY - barH, 4.5f, barH}, 2.0f, bc);
    }
}

bool MicPillWindow::OnIsInteractiveCaptionPoint(float x, float y) const {
    return toggleRc_.Contains(x, y);
}

void MicPillWindow::OnMouseMove(float x, float y) {
    bool h = toggleRc_.Contains(x, y);
    if (h != hoverToggle_) { hoverToggle_ = h; SetCursorHand(h); Invalidate(); }
}

void MicPillWindow::OnMouseLeave() {
    hoverToggle_ = false;
    pressedToggle_ = false;
    SetCursorHand(false);
    Invalidate();
}

void MicPillWindow::OnMouseDown(float x, float y, int) {
    pressedToggle_ = toggleRc_.Contains(x, y);
}

void MicPillWindow::OnMouseUp(float x, float y, int) {
    bool p = pressedToggle_;
    pressedToggle_ = false;
    if (p && toggleRc_.Contains(x, y) && onToggleMic_) onToggleMic_();
}

bool MicPillWindow::OnCustomMessage(UINT msg, WPARAM, LPARAM, LRESULT&) {
    if (msg == WM_EXITSIZEMOVE && Handle() && onMoved_) {
        RECT rc{};
        if (GetWindowRect(Handle(), &rc)) onMoved_(rc.left, rc.top);
    }
    return false;
}

}} // namespace echo::ui
