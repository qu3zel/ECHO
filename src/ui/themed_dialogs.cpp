#include "themed_dialogs.h"
#include <algorithm>

namespace echo { namespace ui {

namespace {

Color ToneAccent(DialogTone t) {
    switch (t) {
        case DialogTone::Success: return Color::FromHex(0x22C55E);
        case DialogTone::Warning: return Color::FromHex(0xF59E0B);
        case DialogTone::Danger:  return Color::FromHex(0xEF4444);
        default:                  return Color::FromHex(0x38BDF8);
    }
}

class MessageDlg : public FramelessWindow {
public:
    MessageDlg(std::wstring title, std::wstring msg, std::wstring okTxt, DialogTone tone)
        : title_(std::move(title)), msg_(std::move(msg)), okTxt_(std::move(okTxt)), tone_(tone) {}

protected:
    void OnPaint(Graphics& g) override {
        float w = Width(), h = Height();
        Color bg = Color::FromHex(0x10151F);
        Color accent = ToneAccent(tone_);
        Color txt = Color::FromHex(0xF1F5F9);
        Color sub = Color::FromHex(0x94A3B8);

        g.Clear(bg);
        g.FillRoundRect({0, 0, w, h}, 12.0f, bg);
        g.FillRect({0, 0, w, 3.0f}, accent);
        g.DrawRoundRect({0, 0, w, h}, 12.0f, Color::FromHex(0x243046), 1.0f);

        g.FillCircle(26.0f, 30.0f, 5.0f, accent);
        g.DrawText(title_, {42.0f, 16.0f, w - 80.0f, 28.0f}, txt, 14.8f, Weight::SemiBold);

        closeRc_ = {w - 38.0f, 14.0f, 26.0f, 26.0f};
        if (hover_ == 2) g.FillRoundRect(closeRc_, 6.0f, Color::FromHex(0x1D273A));
        g.DrawText(L"\u2715", closeRc_, hover_ == 2 ? txt : sub, 11.5f, Weight::Medium, Align::Center, VAlign::Center);

        g.DrawLine(18.0f, 52.0f, w - 18.0f, 52.0f, Color::FromHex(0x1D2638), 1.0f);
        g.DrawText(msg_, {22.0f, 64.0f, w - 44.0f, h - 124.0f}, sub, 12.8f,
                   Weight::Regular, Align::Left, VAlign::Top, false, true, false);

        float okW = std::max(96.0f, Engine::Get().MeasureTextWidth(okTxt_, 12.5f, Weight::SemiBold) + 32.0f);
        okRc_ = {w - 22.0f - okW, h - 48.0f, okW, 32.0f};
        g.FillRoundRect(okRc_, 8.0f, hover_ == 1 ? accent.WithAlpha(0.9f) : accent);
        g.DrawText(okTxt_, okRc_, Color::FromHex(0x0A0D12), 12.5f, Weight::Bold, Align::Center, VAlign::Center);
    }

    bool OnIsInteractiveCaptionPoint(float x, float y) const override { return closeRc_.Contains(x, y); }
    void OnMouseMove(float x, float y) override {
        int nh = okRc_.Contains(x, y) ? 1 : (closeRc_.Contains(x, y) ? 2 : 0);
        if (nh != hover_) { hover_ = nh; SetCursorHand(nh != 0); Invalidate(); }
    }
    void OnMouseLeave() override { hover_ = 0; pressed_ = 0; SetCursorHand(false); Invalidate(); }
    void OnMouseDown(float x, float y, int) override {
        pressed_ = okRc_.Contains(x, y) ? 1 : (closeRc_.Contains(x, y) ? 2 : 0);
    }
    void OnMouseUp(float x, float y, int) override {
        int p = pressed_; pressed_ = 0;
        if ((p == 1 && okRc_.Contains(x, y)) || (p == 2 && closeRc_.Contains(x, y))) EndModal(1);
    }
    void OnKeyDown(UINT vk) override { if (vk == VK_RETURN || vk == VK_ESCAPE) EndModal(1); }

private:
    std::wstring title_, msg_, okTxt_;
    DialogTone tone_;
    Rect okRc_{}, closeRc_{};
    int hover_ = 0, pressed_ = 0;
};

} // namespace

void ShowMessageDialog(HWND owner, float uiScale, const std::wstring& title,
                       const std::wstring& message, DialogTone tone, const std::wstring& okLabel) {
    MessageDlg dlg(title, message, okLabel, tone);
    dlg.SetCaptionHeight(50.0f);
    dlg.SetUiScale(uiScale);
    if (dlg.Create(title, 440, 212, owner, false, false)) dlg.RunModal(owner);
}

}} // namespace echo::ui
