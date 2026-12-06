// ECHO — always-on-top floating Mic Sentinel status pill.
#pragma once
#include "d2d_renderer.h"
#include "../core/config.h"
#include <functional>

namespace echo { namespace ui {

class MicPillWindow : public FramelessWindow {
public:
    MicPillWindow() = default;

    bool CreatePill(int savedX, int savedY, std::function<void()> onToggleMic,
                    std::function<void(int, int)> onMoved);
    void UpdateState(bool micAvailable, bool muted, float peak, bool duckingActive, Lang lang);

protected:
    void OnPaint(Graphics& g) override;
    void OnMouseMove(float x, float y) override;
    void OnMouseLeave() override;
    void OnMouseDown(float x, float y, int) override;
    void OnMouseUp(float x, float y, int) override;
    bool OnIsInteractiveCaptionPoint(float x, float y) const override;
    bool OnCustomMessage(UINT msg, WPARAM wp, LPARAM lp, LRESULT& out) override;

private:
    bool available_ = false;
    bool muted_ = false;
    bool ducking_ = false;
    float peak_ = 0.0f;
    float lastPaintedPeak_ = -1.0f;
    Lang lang_ = Lang::En;
    Rect toggleRc_{};
    bool hoverToggle_ = false;
    bool pressedToggle_ = false;
    std::function<void()> onToggleMic_;
    std::function<void(int, int)> onMoved_;
};

}} // namespace echo::ui
