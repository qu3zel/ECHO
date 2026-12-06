// ECHO — main Direct2D window (Dieter Rams / Analog Hardware Mixing Console + Hz-synced animations).
#include "main_window.h"
#include "themed_dialogs.h"
#include <algorithm>
#include <cmath>

namespace echo { namespace ui {

namespace {

constexpr UINT_PTR kTimerAudio = 201;
constexpr UINT_PTR kTimerToast = 202;
constexpr int      kHotkeyMic  = 9001;
constexpr UINT     kMsgTray    = WM_APP + 42;

enum TrayCmd {
    kTrayOpen = 3001,
    kTrayMicToggle,
    kTrayPillToggle,
    kTrayDuckToggle,
    kTrayExit
};

// Matte Powder-Coated Studio Console palette (Dieter Rams / SSL / Teenage Engineering hardware feel)
constexpr Color kChassis     = Color::FromHex(0x141517);
constexpr Color kPlate       = Color::FromHex(0x1B1D20);
constexpr Color kStripBg     = Color::FromHex(0x181A1D);
constexpr Color kStripHover  = Color::FromHex(0x1E2125);
constexpr Color kWell        = Color::FromHex(0x0F1012);
constexpr Color kBtn         = Color::FromHex(0x23262B);
constexpr Color kBtnHover    = Color::FromHex(0x2D3138);
constexpr Color kSeam        = Color::FromHex(0x2A2D33);
constexpr Color kSeamHi      = Color::FromHex(0x3B3F47);
constexpr Color kText        = Color::FromHex(0xE8E6E1); // silk-screened warm off-white
constexpr Color kTextMuted   = Color::FromHex(0x8D9199);
constexpr Color kTextDim     = Color::FromHex(0x5E626A);
constexpr Color kOrange      = Color::FromHex(0xE86A2C); // Braun signal orange (Auto-Duck & active fader)
constexpr Color kOrangeHi    = Color::FromHex(0xF57C3F);
constexpr Color kMint        = Color::FromHex(0x34C77B); // Analog phosphor mint (Mic Live & healthy VU)
constexpr Color kClipRed     = Color::FromHex(0xD94343); // Peak clip / Muted LED
constexpr Color kBrass       = Color::FromHex(0xC8A252); // Priority voice channel marker

std::wstring PctText(float v) {
    return std::to_wstring((int)(Clamp01(v) * 100.0f + 0.5f)) + L"%";
}

Rect IntersectRectF(Rect a, Rect b) {
    float x1 = std::max(a.x, b.x);
    float y1 = std::max(a.y, b.y);
    float x2 = std::min(a.Right(), b.Right());
    float y2 = std::min(a.Bottom(), b.Bottom());
    if (x2 <= x1 || y2 <= y1) return {};
    return {x1, y1, x2 - x1, y2 - y1};
}

std::wstring RoleStamp(AppRole r, Lang lang) {
    switch (r) {
        case AppRole::Priority: return T(lang, L"ÖNCELİK", L"PRI");
        case AppRole::Duckable: return T(lang, L"KISILIR", L"DUCK");
        default:                return L"NRM";
    }
}

Color RoleColor(AppRole r) {
    switch (r) {
        case AppRole::Priority: return kBrass;
        case AppRole::Duckable: return kOrange;
        default:                return kTextMuted;
    }
}

} // namespace

MainWindow::~MainWindow() {
    auto restores = ducker_.BuildRestoreAll();
    for (const auto& cmd : restores) audio_.SetAppVolume(cmd.appKey, cmd.newVolume);
    audio_.Shutdown();
    iconCache_.clear();
}

void MainWindow::OnDestroy() {
    if (Handle()) {
        KillTimer(Handle(), kTimerAudio);
        KillTimer(Handle(), kTimerToast);
    }
    UnregisterMicHotkey();
    RemoveTrayIcon();
    if (micPill_) {
        micPill_->Close();
        micPill_.reset();
    }
    auto restores = ducker_.BuildRestoreAll();
    for (const auto& cmd : restores) audio_.SetAppVolume(cmd.appKey, cmd.newVolume);
}

void MainWindow::Initialize() {
    cfg_ = LoadConfig();
    lang_ = ResolveLang(cfg_.language);
    SetCaptionHeight(42.0f);
    SetMinSize(880, 560);
    SetUiScale(cfg_.uiScale);
    msgTaskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");

    pillSwAnim_ = cfg_.micPillVisible ? 1.0f : 0.0f;
    duckSwAnim_ = cfg_.duckEnabled ? 1.0f : 0.0f;
    remSwAnim_ = cfg_.rememberEnabled ? 1.0f : 0.0f;

    audio_.Init();
    RegisterMicHotkey();
    SetupTrayIcon();

    micPill_ = std::make_unique<MicPillWindow>();
    if (micPill_->CreatePill(
            cfg_.micPillX, cfg_.micPillY,
            [this]() {
                bool newMuted = false;
                if (audio_.ToggleMicMute(&newMuted)) {
                    snap_.mic.muted = newMuted;
                    micPill_->UpdateState(snap_.mic.available, snap_.mic.muted, snap_.mic.peak, ducker_.IsDuckingActive(), lang_);
                    RequestAnimation();
                }
            },
            [this](int nx, int ny) {
                cfg_.micPillX = nx;
                cfg_.micPillY = ny;
                SaveConfig(cfg_);
            })) {
        if (cfg_.micPillVisible) micPill_->Show(SW_SHOWNOACTIVATE);
    }

    lastTickMs_ = GetTickCount64();
    PollAudioStep();
    if (Handle()) SetTimer(Handle(), kTimerAudio, 65, nullptr);

    if (!cfg_.tutorialSeen) {
        tourStep_ = 0;
        tourFadeAnim_ = 0.0f;
        tourSpotInit_ = false;
        RequestAnimation();
    }
    Invalidate();
}

std::string MainWindow::AnimKey(const std::string& id, int index) {
    return index < 0 ? id : (id + "#" + std::to_string(index));
}

float MainWindow::HoverT(const std::string& id, int index) const {
    auto it = hoverAnims_.find(AnimKey(id, index));
    return it != hoverAnims_.end() ? it->second : 0.0f;
}

bool MainWindow::StepMeterBallistics(MeterAnim& m, float targetLevel, float dt) {
    bool more = false;
    float tau = (targetLevel > m.level) ? 0.020f : 0.140f; // crisp attack, silky analog decay
    more |= StepApproach(m.level, targetLevel, dt, tau, 0.003f);
    if (m.level >= m.peakHold) {
        m.peakHold = m.level;
        m.holdTimer = 0.55f;
    } else if (m.holdTimer > 0.0f) {
        m.holdTimer = std::max(0.0f, m.holdTimer - dt);
        more = true;
    } else if (m.peakHold > m.level + 0.004f) {
        m.peakHold = std::max(m.level, m.peakHold - dt * 0.65f);
        more = true;
    } else {
        m.peakHold = m.level;
    }
    return more;
}

bool MainWindow::OnAnimate(float dt) {
    bool more = false;

    // 1. Hover springs
    std::string activeKey = hoverId_.empty() ? "" : AnimKey(hoverId_, hoverIndex_);
    if (!activeKey.empty() && hoverAnims_.find(activeKey) == hoverAnims_.end()) hoverAnims_[activeKey] = 0.0f;
    for (auto it = hoverAnims_.begin(); it != hoverAnims_.end(); ) {
        float target = (it->first == activeKey) ? 1.0f : 0.0f;
        float tau = target > it->second ? 0.045f : 0.075f;
        if (StepApproach(it->second, target, dt, tau, 0.004f)) {
            more = true;
            ++it;
        } else if (target == 0.0f) {
            it = hoverAnims_.erase(it);
        } else {
            ++it;
        }
    }

    // 2. Hardware toggle springs
    more |= StepApproach(pillSwAnim_, cfg_.micPillVisible ? 1.0f : 0.0f, dt, 0.065f);
    more |= StepApproach(duckSwAnim_, cfg_.duckEnabled ? 1.0f : 0.0f, dt, 0.065f);
    more |= StepApproach(remSwAnim_, cfg_.rememberEnabled ? 1.0f : 0.0f, dt, 0.065f);

    // 3. Ballistic VU meters & silky fader motion at full monitor Hz!
    more |= StepMeterBallistics(micMeter_, snap_.mic.muted ? 0.0f : snap_.mic.peak, dt);
    more |= StepMeterBallistics(masterMeter_, snap_.master.muted ? 0.0f : snap_.master.peak, dt);
    for (const auto& s : snap_.sessions) {
        auto& m = appMeters_[s.appKey];
        if (!m.initialized) { m.smoothVol = s.volume; m.initialized = true; }
        more |= StepMeterBallistics(m, s.muted ? 0.0f : s.peak, dt);
        if (dragId_ == "app_slider" && dragAppKey_ == s.appKey) {
            m.smoothVol = s.volume;
        } else {
            more |= StepApproach(m.smoothVol, s.volume, dt, 0.055f, 0.002f);
        }
    }

    // 4. Smooth horizontal console scroll
    scrollTargetX_ = std::max(0.0f, std::min(scrollTargetX_, maxScrollX_));
    more |= StepApproach(scrollX_, scrollTargetX_, dt, 0.055f, 0.25f);

    // 5. Toast animation
    bool toastVisible = !toastText_.empty() && (!Handle() || GetTickCount64() <= toastUntilTick_);
    more |= StepApproach(toastAnim_, toastVisible ? 1.0f : 0.0f, dt, toastVisible ? 0.065f : 0.095f, 0.005f);
    if (!toastVisible && toastAnim_ <= 0.006f) toastText_.clear();

    // 6. Quick Tour backdrop fade & smooth spotlight glide
    more |= StepApproach(tourFadeAnim_, tourStep_ >= 0 ? 1.0f : 0.0f, dt, 0.08f, 0.005f);
    if (tourStep_ >= 0) {
        Rect dest = tourStep_ == 0 ? tourMicRc_ : (tourStep_ == 1 ? tourDuckRc_ : (tourStep_ == 2 ? tourDeskRc_ : tourScaleRc_));
        if (dest.w > 4.0f && dest.h > 4.0f) {
            if (!tourSpotInit_) { tourSpotCur_ = dest; tourSpotInit_ = true; }
            else {
                more |= StepApproach(tourSpotCur_.x, dest.x, dt, 0.075f, 0.5f);
                more |= StepApproach(tourSpotCur_.y, dest.y, dt, 0.075f, 0.5f);
                more |= StepApproach(tourSpotCur_.w, dest.w, dt, 0.075f, 0.5f);
                more |= StepApproach(tourSpotCur_.h, dest.h, dt, 0.075f, 0.5f);
            }
        }
    }

    return more;
}

AppRole MainWindow::RoleForApp(const std::wstring& appKey) const {
    auto it = cfg_.apps.find(appKey);
    return it != cfg_.apps.end() ? it->second.role : AppRole::Normal;
}

bool MainWindow::IsRemembered(const std::wstring& appKey) const {
    auto it = cfg_.apps.find(appKey);
    return it != cfg_.apps.end() && it->second.rememberVolume;
}

void MainWindow::RegisterMicHotkey() {
    if (!Handle()) return;
    UnregisterMicHotkey();
    HotkeyPreset hp = FindHotkeyPreset(cfg_.micHotkeyId);
    hotkeyOk_ = RegisterHotKey(Handle(), kHotkeyMic, hp.mods, hp.vk) != FALSE;
}

void MainWindow::UnregisterMicHotkey() {
    if (Handle() && hotkeyOk_) {
        UnregisterHotKey(Handle(), kHotkeyMic);
        hotkeyOk_ = false;
    }
}

void MainWindow::SetupTrayIcon() {
    if (!Handle() || trayAdded_) return;
    nid_ = {};
    nid_.cbSize = sizeof(nid_);
    nid_.hWnd = Handle();
    nid_.uID = 1;
    nid_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid_.uCallbackMessage = kMsgTray;
    nid_.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
    wcscpy_s(nid_.szTip, L"ECHO — Audio Mixer & Mic Sentinel");
    trayAdded_ = Shell_NotifyIconW(NIM_ADD, &nid_) != FALSE;
}

void MainWindow::RemoveTrayIcon() {
    if (trayAdded_) {
        Shell_NotifyIconW(NIM_DELETE, &nid_);
        trayAdded_ = false;
    }
}

void MainWindow::ShowTrayMenu() {
    if (!Handle()) return;
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, kTrayOpen, Tr(L"ECHO Konsolunu Aç", L"Open ECHO Console"));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (snap_.mic.muted ? MF_CHECKED : 0), kTrayMicToggle,
                snap_.mic.muted ? Tr(L"Mikrofonu Aç", L"Unmute Microphone")
                                : Tr(L"Mikrofonu Sustur", L"Mute Microphone"));
    AppendMenuW(menu, MF_STRING | (cfg_.micPillVisible ? MF_CHECKED : 0), kTrayPillToggle,
                Tr(L"Yüzen Mikrofon Göstergesi", L"Floating Mic Pill"));
    AppendMenuW(menu, MF_STRING | (cfg_.duckEnabled ? MF_CHECKED : 0), kTrayDuckToggle,
                Tr(L"Otomatik Ses Kısma (Auto-Duck)", L"Auto-Ducking"));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kTrayExit, Tr(L"Çıkış", L"Exit ECHO"));

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(Handle());
    UINT cmd = (UINT)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, Handle(), nullptr);
    PostMessageW(Handle(), WM_NULL, 0, 0);
    DestroyMenu(menu);

    switch (cmd) {
        case kTrayOpen:
            Show(IsIconic(Handle()) ? SW_RESTORE : SW_SHOW);
            SetForegroundWindow(Handle());
            break;
        case kTrayMicToggle:  TriggerAction("mic_mute", L""); break;
        case kTrayPillToggle: TriggerAction("toggle_pill", L""); break;
        case kTrayDuckToggle: TriggerAction("toggle_duck", L""); break;
        case kTrayExit:       RestoreDuckingAndExit(); break;
        default: break;
    }
}

void MainWindow::RestoreDuckingAndExit() {
    exiting_ = true;
    auto restores = ducker_.BuildRestoreAll();
    for (const auto& cmd : restores) audio_.SetAppVolume(cmd.appKey, cmd.newVolume);
    if (micPill_) micPill_->Close();
    RemoveTrayIcon();
    Close();
}

bool MainWindow::OnCloseRequested() {
    if (exiting_) return true;
    if (trayAdded_) { Hide(); return false; }
    return true;
}

void MainWindow::SetToast(const std::wstring& msg, Color accent) {
    toastText_ = msg;
    toastColor_ = accent;
    toastUntilTick_ = GetTickCount64() + 3000ULL;
    if (Handle()) SetTimer(Handle(), kTimerToast, 200, nullptr);
    RequestAnimation();
}

void MainWindow::StartQuickTour() {
    tourStep_ = 0;
    tourSpotInit_ = false;
    hoverId_.clear();
    hoverIndex_ = -1;
    RequestAnimation();
}

void MainWindow::FinishQuickTour() {
    tourStep_ = -1;
    hoverId_.clear();
    hoverIndex_ = -1;
    if (!cfg_.tutorialSeen) {
        cfg_.tutorialSeen = true;
        SaveConfig(cfg_);
    }
    RequestAnimation();
}

void MainWindow::ApplyRememberedVolumes() {
    for (auto it = appliedInitialVol_.begin(); it != appliedInitialVol_.end(); ) {
        bool stillPresent = false;
        for (const auto& s : snap_.sessions) if (s.appKey == it->first) { stillPresent = true; break; }
        if (!stillPresent) it = appliedInitialVol_.erase(it);
        else ++it;
    }
    if (!cfg_.rememberEnabled) return;
    for (auto& s : snap_.sessions) {
        if (appliedInitialVol_[s.appKey]) continue;
        auto it = cfg_.apps.find(s.appKey);
        if (it != cfg_.apps.end() && it->second.rememberVolume) {
            if (fabsf(s.volume - it->second.targetVolume) > 0.015f) {
                audio_.SetAppVolume(s.appKey, it->second.targetVolume);
                s.volume = it->second.targetVolume;
            }
        }
        appliedInitialVol_[s.appKey] = true;
    }
}

void MainWindow::RefreshIcons() {
    for (const auto& s : snap_.sessions) {
        if (s.exePath.empty()) continue;
        if (iconCache_.find(s.exePath) != iconCache_.end()) continue;
        HICON hIcon = nullptr;
        UINT extracted = ExtractIconExW(s.exePath.c_str(), 0, &hIcon, nullptr, 1);
        std::unique_ptr<Image> entry;
        if (extracted != (UINT)-1 && extracted > 0 && hIcon) {
            auto img = std::make_unique<Image>();
            if (img->LoadFromHIcon(hIcon)) entry = std::move(img);
            DestroyIcon(hIcon);
        }
        iconCache_[s.exePath] = std::move(entry);
    }
}

void MainWindow::OnDeviceLost() {
    for (auto& kv : iconCache_) if (kv.second) kv.second->DropDeviceResource();
}

void MainWindow::PollAudioStep() {
    ULONGLONG now = GetTickCount64();
    float dt = (float)(now - lastTickMs_) / 1000.0f;
    lastTickMs_ = now;
    if (dt < 0.01f || dt > 0.5f) dt = 0.065f;

    snap_ = audio_.Poll();
    ApplyRememberedVolumes();
    RefreshIcons();

    // Prune meter anim cache for exited sessions
    for (auto it = appMeters_.begin(); it != appMeters_.end(); ) {
        bool exists = false;
        for (const auto& s : snap_.sessions) if (s.appKey == it->first) { exists = true; break; }
        if (!exists) it = appMeters_.erase(it);
        else ++it;
    }

    std::vector<SessionDuckInput> inputs;
    inputs.reserve(snap_.sessions.size());
    for (const auto& s : snap_.sessions) {
        inputs.push_back({s.appKey, RoleForApp(s.appKey), s.volume, s.peak, s.muted});
    }
    std::wstring skipKey = (dragId_ == "app_slider") ? dragAppKey_ : L"";
    auto cmds = ducker_.Step(inputs, cfg_.duckEnabled, cfg_.duckLevel, cfg_.voiceThreshold, dt, skipKey);
    for (const auto& cmd : cmds) {
        audio_.SetAppVolume(cmd.appKey, cmd.newVolume);
        for (auto& s : snap_.sessions) if (s.appKey == cmd.appKey) s.volume = cmd.newVolume;
    }

    if (micPill_) {
        micPill_->UpdateState(snap_.mic.available, snap_.mic.muted, snap_.mic.peak, ducker_.IsDuckingActive(), lang_);
    }

    if (Handle() && IsWindowVisible(Handle())) {
        bool anyMotion = (snap_.mic.peak > 0.005f || snap_.master.peak > 0.005f ||
                          micMeter_.level > 0.005f || micMeter_.peakHold > 0.005f || micMeter_.holdTimer > 0.0f ||
                          masterMeter_.level > 0.005f || masterMeter_.peakHold > 0.005f || masterMeter_.holdTimer > 0.0f ||
                          !cmds.empty());
        if (!anyMotion) {
            for (const auto& s : snap_.sessions) {
                const auto& m = appMeters_[s.appKey];
                if (s.peak > 0.005f || m.level > 0.005f || m.peakHold > 0.005f || m.holdTimer > 0.0f ||
                    fabsf(m.smoothVol - s.volume) > 0.003f) {
                    anyMotion = true;
                    break;
                }
            }
        }
        if (anyMotion) RequestAnimation();
        else Invalidate();
    }
}

void MainWindow::AddHit(bool record, const std::string& id, Rect rc, int index, bool enabled,
                        const std::wstring& appKey, Rect trackRc) {
    if (!record || rc.w <= 0.0f || rc.h <= 0.0f) return;
    hits_.push_back({id, rc, trackRc.w > 0.0f ? trackRc : rc, index, appKey, enabled});
}

AudioSessionInfo* MainWindow::FindSession(const std::wstring& appKey) {
    if (appKey.empty()) return nullptr;
    for (auto& s : snap_.sessions) if (s.appKey == appKey) return &s;
    return nullptr;
}

const MainWindow::HitItem* MainWindow::HitAt(float x, float y) const {
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        if (it->rc.Contains(x, y)) return &(*it);
    }
    return nullptr;
}

bool MainWindow::OnIsInteractiveCaptionPoint(float x, float y) const {
    if (y > 42.0f) return false;
    if (tourStep_ >= 0) return true;
    return HitAt(x, y) != nullptr;
}

void MainWindow::DrawConsoleMark(Graphics& g, float cx, float cy, float sz) {
    // 4-bar precision hardware level mark in silk-screened ivory + signal orange peak
    const float ox[4] = {-0.32f, -0.11f, 0.11f, 0.32f};
    const float bh[4] = { 0.36f,  0.76f, 0.56f, 0.28f};
    float bw = std::max(2.0f, sz * 0.13f);
    for (int i = 0; i < 4; ++i) {
        float h = sz * bh[i];
        Color c = (i == 1) ? kOrange : kText;
        g.FillRoundRect({cx + ox[i] * sz - bw * 0.5f, cy - h * 0.5f, bw, h}, 1.0f, c);
    }
}

void MainWindow::DrawHardwareSwitch(Graphics& g, Rect rc, float animT, Color activeColor) {
    g.FillRoundRect(rc, rc.h * 0.5f, Color::Lerp(Color::FromHex(0x26292E), activeColor, animT));
    g.DrawRoundRect(rc, rc.h * 0.5f, Color::Lerp(kSeamHi, activeColor, animT), 1.0f);
    float pad = 2.8f;
    float r = (rc.h - pad * 2.0f) * 0.5f;
    float kx = (rc.x + pad + r) + ((rc.w - pad * 2.0f - r * 2.0f) * animT);
    g.FillCircle(kx, rc.Cy(), r, kText);
}

void MainWindow::DrawHorizontalLedMeter(Graphics& g, Rect rc, float level, float peakHold, int segments) {
    g.FillRoundRect(rc, 2.0f, kWell);
    float gap = 2.0f;
    float segW = (rc.w - 4.0f - gap * (segments - 1)) / (float)segments;
    if (segW < 2.0f) return;
    int holdIdx = (peakHold > 0.02f) ? std::max(0, std::min(segments - 1, (int)ceilf(peakHold * segments) - 1)) : -1;
    for (int i = 0; i < segments; ++i) {
        float frac = (float)(i + 1) / (float)segments;
        bool lit = (level >= frac - 0.03f);
        bool isHold = (i == holdIdx);
        Color onCol = (frac <= 0.65f) ? kMint : (frac <= 0.86f ? kBrass : kClipRed);
        Color c = (lit || isHold) ? onCol : Color::FromHex(0x202226);
        g.FillRect({rc.x + 2.0f + i * (segW + gap), rc.y + 2.0f, segW, rc.h - 4.0f}, c);
    }
}

void MainWindow::DrawVerticalLedMeter(Graphics& g, Rect rc, float level, float peakHold, int segments) {
    g.FillRoundRect(rc, 2.0f, kWell);
    g.DrawRoundRect(rc, 2.0f, kSeam, 1.0f);
    float gap = 2.0f;
    float segH = (rc.h - 6.0f - gap * (segments - 1)) / (float)segments;
    if (segH < 2.0f) return;
    int holdIdx = (peakHold > 0.02f) ? std::max(0, std::min(segments - 1, (int)ceilf(peakHold * segments) - 1)) : -1;
    for (int i = 0; i < segments; ++i) {
        float frac = (float)(i + 1) / (float)segments;
        bool lit = (level >= frac - 0.03f);
        bool isHold = (i == holdIdx);
        Color onCol = (frac <= 0.65f) ? kMint : (frac <= 0.85f ? kBrass : kClipRed);
        Color c = (lit || isHold) ? onCol : Color::FromHex(0x1E2024);
        float sy = rc.Bottom() - 3.0f - (i + 1) * segH - i * gap;
        g.FillRect({rc.x + 3.0f, sy, rc.w - 6.0f, segH}, c);
    }
}

void MainWindow::DrawHorizontalFader(Graphics& g, Rect rc, float val, Color capColor, float hoverT) {
    float v = Clamp01(val);
    Rect slot{rc.x, rc.Cy() - 2.0f, rc.w, 4.0f};
    g.FillRoundRect(slot, 2.0f, kWell);
    g.DrawRoundRect(slot, 2.0f, kSeam, 1.0f);
    if (v > 0.005f) {
        g.FillRoundRect({slot.x, slot.y, std::max(4.0f, slot.w * v), slot.h}, 2.0f, capColor.WithAlpha(0.70f));
    }
    // Machined rectangular hardware fader knob
    float kw = 12.0f, kh = 18.0f;
    float kx = slot.x + slot.w * v - kw * 0.5f;
    Rect knob{kx, rc.Cy() - kh * 0.5f, kw, kh};
    g.FillRoundRect(knob, 2.5f, Color::Lerp(Color::FromHex(0xD8D5CE), Color::FromHex(0xFFFFFF), hoverT));
    g.DrawRoundRect(knob, 2.5f, Color::FromHex(0x0B0C0E), 1.0f);
    g.DrawLine(knob.Cx(), knob.y + 3.0f, knob.Cx(), knob.Bottom() - 3.0f, capColor, 1.6f);
}

void MainWindow::DrawVerticalFader(Graphics& g, Rect rc, float val, Color capColor, float hoverT) {
    float v = Clamp01(val);
    // Engraved precision dB / percent tick marks along left & right of fader slot
    for (int t = 0; t <= 4; ++t) {
        float ty = rc.y + (rc.h * (float)t) / 4.0f;
        bool major = (t == 0 || t == 2 || t == 4);
        float len = major ? 7.0f : 4.0f;
        g.DrawLine(rc.Cx() - 15.0f, ty, rc.Cx() - 15.0f + len, ty, major ? kSeamHi : kSeam, 1.0f);
        g.DrawLine(rc.Cx() + 15.0f - len, ty, rc.Cx() + 15.0f, ty, major ? kSeamHi : kSeam, 1.0f);
    }

    // Recessed vertical fader slot
    Rect slot{rc.Cx() - 2.5f, rc.y, 5.0f, rc.h};
    g.FillRoundRect(slot, 2.0f, kWell);
    g.DrawRoundRect(slot, 2.0f, kSeam, 1.0f);

    float fillH = slot.h * v;
    if (fillH > 1.0f) {
        g.FillRect({slot.x + 1.0f, slot.Bottom() - fillH, slot.w - 2.0f, fillH}, capColor.WithAlpha(0.55f));
    }

    // Tactile console fader cap (classic SSL/Braun beveled block with center index line)
    float capW = 30.0f, capH = 16.0f;
    float cy = rc.Bottom() - v * rc.h;
    Rect cap{rc.Cx() - capW * 0.5f, cy - capH * 0.5f, capW, capH};
    g.FillRoundRect(cap, 2.5f, Color::Lerp(Color::FromHex(0x2D3036), Color::FromHex(0x393D45), hoverT));
    g.DrawRoundRect(cap, 2.5f, Color::Lerp(kSeamHi, capColor, 0.55f + 0.45f * hoverT), 1.1f);
    // Center grip groove + signal stripe
    g.DrawLine(cap.x + 4.0f, cap.Cy(), cap.Right() - 4.0f, cap.Cy(), capColor, 2.0f);
}

void MainWindow::OnPaint(Graphics& g) {
    PaintScene(g, Width(), Height(), true);
}

void MainWindow::PaintScene(Graphics& g, float w, float h, bool recordHits) {
    if (recordHits) hits_.clear();
    bool bgHits = recordHits && (tourStep_ < 0);

    g.Clear(kChassis);

    PaintTitleBar(g, w, bgHits);

    const float rackH = 108.0f;
    Rect rackRc{0, 42.0f, w, rackH};
    Rect deskRc{0, 42.0f + rackH, w, std::max(220.0f, h - 42.0f - rackH)};

    PaintRackStrip(g, rackRc, bgHits);
    PaintConsoleDesk(g, deskRc, bgHits);
    PaintToast(g, w, h);

    if (tourFadeAnim_ > 0.01f || tourStep_ >= 0) {
        PaintQuickTour(g, w, h, recordHits);
    }

    g.DrawRect({0, 0, w, h}, kSeam, 1.0f);
}

void MainWindow::PaintTitleBar(Graphics& g, float w, bool recordHits) {
    g.FillRect({0, 0, w, 42.0f}, kPlate);
    g.DrawLine(0, 42.0f, w, 42.0f, kSeam, 1.0f);

    Rect markRc{14.0f, 9.0f, 24.0f, 24.0f};
    g.FillRoundRect(markRc, 4.0f, kWell);
    g.DrawRoundRect(markRc, 4.0f, kSeamHi, 1.0f);
    DrawConsoleMark(g, markRc.Cx(), markRc.Cy(), 15.0f);

    g.DrawText(L"ECHO", {46.0f, 0.0f, 56.0f, 42.0f}, kText, 13.0f, Weight::Bold, Align::Left, VAlign::Center, true);
    g.DrawLine(98.0f, 14.0f, 98.0f, 28.0f, kSeamHi, 1.0f);
    g.DrawText(Tr(L"STÜDYO MİKSER & MİKROFON NÖBETÇİSİ", L"STUDIO MIXER & MIC SENTINEL"),
               {108.0f, 0.0f, 250.0f, 42.0f}, kTextDim, 9.8f, Weight::SemiBold, Align::Left, VAlign::Center, true);

    float bx = w - 38.0f;
    auto drawWinBtn = [&](const std::string& id, const wchar_t* glyph, bool isClose) {
        Rect rc{bx, 6.0f, 32.0f, 30.0f};
        float t = HoverT(id);
        if (t > 0.01f) g.FillRoundRect(rc, 4.0f, (isClose ? kClipRed : kBtnHover).WithAlpha(t));
        g.DrawText(glyph, rc, Color::Lerp(kTextMuted, Color::FromHex(0xFFFFFF), t), 11.0f, Weight::Medium, Align::Center, VAlign::Center);
        AddHit(recordHits, id, rc);
        bx -= 34.0f;
    };
    drawWinBtn("win_close", L"\u2715", true);
    drawWinBtn("win_max", Handle() && IsZoomed(Handle()) ? L"\u2750" : L"\u25A1", false);
    drawWinBtn("win_min", L"\u2013", false);

    // Explicit Quit button
    bx -= 6.0f;
    Rect quitRc{bx - 24.0f, 9.0f, 52.0f, 24.0f};
    float qt = HoverT("app_quit");
    g.FillRoundRect(quitRc, 4.0f, Color::Lerp(kBtn, kClipRed.WithAlpha(0.24f), qt));
    g.DrawRoundRect(quitRc, 4.0f, Color::Lerp(kSeam, kClipRed, qt), 1.0f);
    g.DrawText(Tr(L"Çıkış", L"Quit"), quitRc, Color::Lerp(kTextMuted, kClipRed, qt), 10.4f, Weight::SemiBold, Align::Center, VAlign::Center);
    AddHit(recordHits, "app_quit", quitRc);

    // Quick Tour "?"
    Rect helpRc{quitRc.x - 32.0f, 9.0f, 26.0f, 24.0f};
    float ht = HoverT("tour");
    g.FillRoundRect(helpRc, 4.0f, Color::Lerp(kBtn, kBtnHover, ht));
    g.DrawRoundRect(helpRc, 4.0f, Color::Lerp(kSeam, kOrange, ht), 1.0f);
    g.DrawText(L"?", helpRc, Color::Lerp(kTextMuted, kText, ht), 11.5f, Weight::Bold, Align::Center, VAlign::Center);
    AddHit(recordHits, "tour", helpRc);

    // Scale group
    float sRight = helpRc.x - 8.0f;
    Rect plusRc{sRight - 22.0f, 9.0f, 22.0f, 24.0f};
    Rect pctRc{plusRc.x - 42.0f, 9.0f, 42.0f, 24.0f};
    Rect minusRc{pctRc.x - 22.0f, 9.0f, 22.0f, 24.0f};
    Rect scaleGroup{minusRc.x, 9.0f, 86.0f, 24.0f};
    tourScaleRc_ = scaleGroup;

    g.FillRoundRect(scaleGroup, 4.0f, kWell);
    g.DrawRoundRect(scaleGroup, 4.0f, kSeam, 1.0f);
    if (HoverT("scale_down") > 0.01f) g.FillRoundRect(minusRc, 3.0f, kBtnHover.WithAlpha(HoverT("scale_down")));
    if (HoverT("scale_reset") > 0.01f) g.FillRoundRect(pctRc, 3.0f, kBtnHover.WithAlpha(HoverT("scale_reset")));
    if (HoverT("scale_up") > 0.01f) g.FillRoundRect(plusRc, 3.0f, kBtnHover.WithAlpha(HoverT("scale_up")));
    g.DrawText(L"-", minusRc, kTextMuted, 12.5f, Weight::Bold, Align::Center, VAlign::Center);
    g.DrawText(std::to_wstring((int)(UiScale() * 100.0f + 0.5f)) + L"%", pctRc, kText, 10.2f, Weight::SemiBold, Align::Center, VAlign::Center, true);
    g.DrawText(L"+", plusRc, kTextMuted, 12.5f, Weight::Bold, Align::Center, VAlign::Center);
    AddHit(recordHits, "scale_down", minusRc);
    AddHit(recordHits, "scale_reset", pctRc);
    AddHit(recordHits, "scale_up", plusRc);

    Rect langRc{minusRc.x - 52.0f, 9.0f, 44.0f, 24.0f};
    float lt = HoverT("lang");
    g.FillRoundRect(langRc, 4.0f, Color::Lerp(kBtn, kBtnHover, lt));
    g.DrawRoundRect(langRc, 4.0f, Color::Lerp(kSeam, kSeamHi, lt), 1.0f);
    g.DrawText(lang_ == Lang::Tr ? L"TR" : L"EN", langRc, kOrange, 10.5f, Weight::Bold, Align::Center, VAlign::Center, true);
    AddHit(recordHits, "lang", langRc);

    std::wstring hzTxt = std::to_wstring((int)(RefreshHz() + 0.5f)) + L" Hz";
    g.DrawText(hzTxt, {langRc.x - 66.0f, 9.0f, 56.0f, 24.0f}, kTextDim, 10.0f, Weight::Medium, Align::Right, VAlign::Center, true);
}

void MainWindow::PaintRackStrip(Graphics& g, Rect area, bool recordHits) {
    g.FillRect(area, kPlate);
    g.DrawLine(0, area.Bottom(), area.Right(), area.Bottom(), kSeam, 1.0f);

    float mW = area.w / 3.0f;
    Rect mod1{area.x, area.y, mW, area.h};
    Rect mod2{area.x + mW, area.y, mW, area.h};
    Rect mod3{area.x + mW * 2.0f, area.y, area.w - mW * 2.0f, area.h};
    g.DrawLine(mod2.x, area.y + 8.0f, mod2.x, area.Bottom() - 8.0f, kSeam, 1.0f);
    g.DrawLine(mod3.x, area.y + 8.0f, mod3.x, area.Bottom() - 8.0f, kSeam, 1.0f);

    tourMicRc_ = mod1.Inset(4.0f);
    tourDuckRc_ = mod2.Inset(4.0f);

    // ---- MODULE 1: MIC SENTINEL ----
    {
        Rect in = mod1.Inset(16.0f, 10.0f);
        Color led = !snap_.mic.available ? kTextDim : (snap_.mic.muted ? kClipRed : kMint);
        // Hotkey chip (top right) — compute first so title never overlaps
        HotkeyPreset hp = FindHotkeyPreset(cfg_.micHotkeyId);
        std::wstring hkTxt = hp.label;
        float hkW = Engine::Get().MeasureTextWidth(hkTxt, 9.5f, Weight::Bold, true) + 16.0f;
        Rect hkRc{in.Right() - hkW, in.y - 2.0f, hkW, 20.0f};
        float hkt = HoverT("cycle_hotkey");
        g.FillRoundRect(hkRc, 3.0f, Color::Lerp(kWell, kBtnHover, hkt));
        g.DrawRoundRect(hkRc, 3.0f, hotkeyOk_ ? Color::Lerp(kSeam, kBrass, hkt) : kOrange, 1.0f);
        g.DrawText(hkTxt, hkRc, hotkeyOk_ ? kTextMuted : kOrange, 9.4f, Weight::Bold, Align::Center, VAlign::Center, true);
        AddHit(recordHits, "cycle_hotkey", hkRc);

        g.FillCircle(in.x + 4.0f, in.y + 7.0f, 3.8f, led);
        g.DrawText(Tr(L"MİKROFON NÖBETÇİSİ", L"MIC SENTINEL"),
                   {in.x + 14.0f, in.y, std::max(60.0f, hkRc.x - (in.x + 14.0f) - 6.0f), 14.0f},
                   kTextDim, 9.2f, Weight::Bold, Align::Left, VAlign::Center, true);

        std::wstring mName = snap_.mic.available ? snap_.mic.deviceName : Tr(L"Mikrofon bağlı değil", L"No microphone detected");
        g.DrawText(mName, {in.x, in.y + 20.0f, in.w, 16.0f}, kText, 11.2f, Weight::Medium);

        DrawHorizontalLedMeter(g, {in.x, in.y + 40.0f, in.w, 10.0f},
                               snap_.mic.muted ? 0.0f : micMeter_.level,
                               snap_.mic.muted ? 0.0f : micMeter_.peakHold, 16);

        // Bottom row: Mute Push-Switch + Floating Pill toggle
        float by = in.y + 57.0f;
        Rect pillHit{in.Right() - 88.0f, by + 2.0f, 88.0f, 26.0f};
        if (HoverT("toggle_pill") > 0.01f) g.FillRoundRect(pillHit, 4.0f, kBtn.WithAlpha(HoverT("toggle_pill")));
        g.DrawText(Tr(L"Gösterge", L"Pill"), {pillHit.x + 2.0f, pillHit.y, 48.0f, pillHit.h}, kTextMuted, 10.4f, Weight::Medium);
        DrawHardwareSwitch(g, {pillHit.Right() - 34.0f, pillHit.y + 4.0f, 32.0f, 18.0f}, pillSwAnim_, kMint);
        AddHit(recordHits, "toggle_pill", pillHit);

        Rect muteBtn{in.x, by, std::max(96.0f, pillHit.x - in.x - 10.0f), 30.0f};
        float mt = HoverT("mic_mute");
        Color mBase = snap_.mic.muted ? kClipRed : kMint;
        g.FillRoundRect(muteBtn, 4.0f, !snap_.mic.available ? kWell
                        : Color::Lerp(mBase.WithAlpha(0.18f), mBase.WithAlpha(0.32f), mt));
        g.DrawRoundRect(muteBtn, 4.0f, snap_.mic.available ? mBase.WithAlpha(0.75f) : kSeam, 1.0f);
        g.DrawText(snap_.mic.muted ? Tr(L"MİK KAPALI — AÇ", L"MUTED — UNMUTE")
                                   : Tr(L"MİK CANLI — SUSTUR", L"LIVE — MUTE MIC"),
                   muteBtn, snap_.mic.available ? (snap_.mic.muted ? Color::FromHex(0xF69090) : kMint) : kTextDim,
                   10.5f, Weight::Bold, Align::Center, VAlign::Center, true);
        AddHit(recordHits, "mic_mute", muteBtn, -1, snap_.mic.available);
    }

    // ---- MODULE 2: AUTO-DUCKER ----
    {
        Rect in = mod2.Inset(16.0f, 10.0f);
        bool duckNow = ducker_.IsDuckingActive();
        Color led = duckNow ? kOrange : (cfg_.duckEnabled ? kMint : kTextDim);
        g.FillCircle(in.x + 4.0f, in.y + 7.0f, 3.8f, led);
        g.DrawText(Tr(L"OTOMATİK SES KISMA", L"AUTO-DUCKER"), {in.x + 14.0f, in.y, 150.0f, 14.0f},
                   kTextDim, 9.2f, Weight::Bold, Align::Left, VAlign::Center, true);

        // Status stamp (ARMED / DUCKING / OFF)
        std::wstring st = duckNow ? Tr(L"KISILIYOR", L"DUCKING") : (cfg_.duckEnabled ? Tr(L"HAZIR", L"ARMED") : Tr(L"KAPALI", L"OFF"));
        Rect stRc{in.Right() - 68.0f, in.y - 2.0f, 68.0f, 19.0f};
        g.FillRoundRect(stRc, 3.0f, led.WithAlpha(0.15f));
        g.DrawText(st, stRc, led, 9.2f, Weight::Bold, Align::Center, VAlign::Center, true);

        // Duck Target Fader
        g.DrawText(Tr(L"Kısma Hedefi", L"Duck Level"), {in.x, in.y + 20.0f, 110.0f, 16.0f}, kTextMuted, 10.6f, Weight::Medium);
        g.DrawText(PctText(cfg_.duckLevel), {in.Right() - 48.0f, in.y + 20.0f, 48.0f, 16.0f}, kOrange, 11.2f, Weight::Bold, Align::Right, VAlign::Center, true);

        Rect dSlider{in.x + 6.0f, in.y + 38.0f, in.w - 12.0f, 20.0f};
        float dNorm = (cfg_.duckLevel - 0.10f) / 0.60f;
        DrawHorizontalFader(g, dSlider, dNorm, kOrange, dragId_ == "duck_slider" ? 1.0f : HoverT("duck_slider"));
        AddHit(recordHits, "duck_slider", dSlider.Inset(-6.0f, 0.0f), -1, true, L"", dSlider);

        // Bottom toggles: [Auto-Duck ON] [Remember Volumes]
        float by = in.y + 61.0f;
        float halfW = (in.w - 8.0f) * 0.5f;
        Rect duckSw{in.x, by, halfW, 26.0f};
        if (HoverT("toggle_duck") > 0.01f) g.FillRoundRect(duckSw, 4.0f, kBtn.WithAlpha(HoverT("toggle_duck")));
        g.DrawText(Tr(L"Auto-Duck", L"Auto-Duck"), {duckSw.x + 2.0f, duckSw.y, halfW - 38.0f, duckSw.h}, kText, 10.6f, Weight::Medium);
        DrawHardwareSwitch(g, {duckSw.Right() - 34.0f, duckSw.y + 4.0f, 32.0f, 18.0f}, duckSwAnim_, kOrange);
        AddHit(recordHits, "toggle_duck", duckSw);

        Rect remSw{in.x + halfW + 8.0f, by, halfW, 26.0f};
        if (HoverT("toggle_remember") > 0.01f) g.FillRoundRect(remSw, 4.0f, kBtn.WithAlpha(HoverT("toggle_remember")));
        g.DrawText(Tr(L"Hafıza", L"Memory"), {remSw.x + 2.0f, remSw.y, halfW - 38.0f, remSw.h}, kTextMuted, 10.6f, Weight::Medium);
        DrawHardwareSwitch(g, {remSw.Right() - 34.0f, remSw.y + 4.0f, 32.0f, 18.0f}, remSwAnim_, kBrass);
        AddHit(recordHits, "toggle_remember", remSw);
    }

    // ---- MODULE 3: MASTER BUS ----
    {
        Rect in = mod3.Inset(16.0f, 10.0f);
        Color led = !snap_.master.available ? kTextDim : (snap_.master.muted ? kClipRed : kText);
        g.FillCircle(in.x + 4.0f, in.y + 7.0f, 3.8f, led);
        g.DrawText(Tr(L"ANA ÇIKIŞ VERİYOLU", L"MASTER OUTPUT BUS"), {in.x + 14.0f, in.y, 160.0f, 14.0f},
                   kTextDim, 9.2f, Weight::Bold, Align::Left, VAlign::Center, true);
        g.DrawText(snap_.master.muted ? Tr(L"SESSİZ", L"MUTED") : PctText(snap_.master.volume),
                   {in.Right() - 56.0f, in.y - 1.0f, 56.0f, 16.0f},
                   snap_.master.muted ? kClipRed : kText, 11.4f, Weight::Bold, Align::Right, VAlign::Center, true);

        std::wstring dName = snap_.master.available ? snap_.master.deviceName : Tr(L"Çıkış cihazı yok", L"No output device");
        g.DrawText(dName, {in.x, in.y + 20.0f, in.w, 16.0f}, kText, 11.2f, Weight::Medium);

        DrawHorizontalLedMeter(g, {in.x, in.y + 40.0f, in.w, 10.0f},
                               snap_.master.muted ? 0.0f : masterMeter_.level,
                               snap_.master.muted ? 0.0f : masterMeter_.peakHold, 16);

        float by = in.y + 60.0f;
        Rect mMute{in.x, by, 58.0f, 26.0f};
        float mt = HoverT("master_mute");
        g.FillRoundRect(mMute, 4.0f, snap_.master.muted ? kClipRed.WithAlpha(0.24f) : Color::Lerp(kBtn, kBtnHover, mt));
        g.DrawRoundRect(mMute, 4.0f, snap_.master.muted ? kClipRed : kSeamHi, 1.0f);
        g.DrawText(snap_.master.muted ? Tr(L"Aç", L"Unmute") : Tr(L"Sustur", L"Mute"), mMute,
                   snap_.master.muted ? kClipRed : kTextMuted, 10.2f, Weight::SemiBold, Align::Center, VAlign::Center);
        AddHit(recordHits, "master_mute", mMute, -1, snap_.master.available);

        Rect mSlider{mMute.Right() + 14.0f, by + 3.0f, std::max(60.0f, in.Right() - mMute.Right() - 20.0f), 20.0f};
        DrawHorizontalFader(g, mSlider, snap_.master.volume, snap_.master.muted ? kTextDim : kText,
                            dragId_ == "master_slider" ? 1.0f : HoverT("master_slider"));
        AddHit(recordHits, "master_slider", mSlider.Inset(-6.0f, 0.0f), -1, snap_.master.available, L"", mSlider);
    }
}

void MainWindow::PaintConsoleDesk(Graphics& g, Rect area, bool recordHits) {
    tourDeskRc_ = area.Inset(12.0f);

    // Sub-header console strip
    const float subH = 34.0f;
    Rect subRc{area.x, area.y, area.w, subH};
    g.FillRect(subRc, kChassis);
    g.DrawLine(area.x, subRc.Bottom(), area.Right(), subRc.Bottom(), kSeam, 1.0f);

    std::wstring title = Tr(L"KANAL ŞERİTLERİ  ·  ", L"CHANNEL STRIPS  ·  ") +
                         std::to_wstring(snap_.sessions.size()) + Tr(L" AKTİF", L" ACTIVE");
    g.DrawText(title, {area.x + 18.0f, subRc.y, 260.0f, subH}, kTextDim, 9.8f, Weight::Bold, Align::Left, VAlign::Center, true);

    if (ducker_.IsDuckingActive()) {
        std::wstring dMsg = Tr(L"● OTOMATİK KISMA AKTİF  (", L"● AUTO-DUCKING ENGAGED  (") +
                            PctText(ducker_.CurrentGain()) + L")";
        g.DrawText(dMsg, {area.x + 260.0f, subRc.y, area.w - 278.0f, subH}, kOrange, 10.0f, Weight::Bold, Align::Right, VAlign::Center, true);
    } else {
        g.DrawText(Tr(L"PRI: Konuşma tetikler  ·  DUCK: Otomatik kısılır  ·  NRM: Sabit",
                      L"PRI: Voice triggers duck  ·  DUCK: Lowers smoothly  ·  NRM: Untouched"),
                   {area.x + 260.0f, subRc.y, area.w - 278.0f, subH}, kTextDim, 9.8f, Weight::Regular, Align::Right, VAlign::Center, true);
    }

    Rect desk{area.x, subRc.Bottom(), area.w, std::max(140.0f, area.Bottom() - subRc.Bottom())};
    deskViewport_ = desk;

    if (snap_.sessions.empty()) {
        maxScrollX_ = 0.0f; scrollX_ = 0.0f; scrollTargetX_ = 0.0f;
        Rect box = desk.Inset(24.0f, 20.0f);
        g.FillRect(box, kWell);
        g.DrawRect(box, kSeam, 1.0f);
        DrawConsoleMark(g, box.Cx(), box.Cy() - 24.0f, 34.0f);
        g.DrawText(Tr(L"Aktif ses kanalı bekleniyor", L"Waiting for active audio channels"),
                   {box.x + 20.0f, box.Cy() + 12.0f, box.w - 40.0f, 24.0f}, kText, 15.0f, Weight::SemiBold, Align::Center, VAlign::Center);
        g.DrawText(Tr(L"Spotify, Discord, tarayıcı veya bir oyun ses ürettiğinde kanal şeridi\notomatik olarak bu konsolda görünecektir.",
                      L"Start playback in Spotify, Discord, your browser, or a game and its\nvertical hardware fader strip will appear here automatically."),
                   {box.x + 48.0f, box.Cy() + 40.0f, box.w - 96.0f, 40.0f}, kTextMuted, 12.0f, Weight::Regular, Align::Center, VAlign::Top, false, true, false);
        return;
    }

    // Compute maxScrollX_ BEFORE stripH so scrollbar clearance is always exact on frame 1!
    const float pad = 16.0f;
    const float stripGap = 10.0f;
    const float stripW = 168.0f;
    float totalW = pad * 2.0f + (float)snap_.sessions.size() * stripW +
                   (snap_.sessions.size() > 1 ? (float)(snap_.sessions.size() - 1) * stripGap : 0.0f);
    maxScrollX_ = std::max(0.0f, totalW - desk.w);
    const float stripH = std::max(280.0f, desk.h - pad * 2.0f - (maxScrollX_ > 0.0f ? 8.0f : 0.0f));
    scrollTargetX_ = std::max(0.0f, std::min(scrollTargetX_, maxScrollX_));
    scrollX_ = std::max(0.0f, std::min(scrollX_, maxScrollX_));

    g.PushClip(desk);
    float sx = desk.x + pad - scrollX_;
    for (size_t i = 0; i < snap_.sessions.size(); ++i) {
        const auto& s = snap_.sessions[i];
        Rect strip{sx, desk.y + pad, stripW, stripH};
        sx += stripW + stripGap;
        if (strip.Right() < desk.x - 4.0f || strip.x > desk.Right() + 4.0f) continue;

        AppRole role = RoleForApp(s.appKey);
        Color rCol = RoleColor(role);
        bool remembered = IsRemembered(s.appKey);
        bool isDucked = (role == AppRole::Duckable && ducker_.IsDuckingActive());
        bool stripHov = (hoverId_.rfind("app_", 0) == 0 && hoverIndex_ == (int)i);

        auto mIt = appMeters_.find(s.appKey);
        float dispLevel = (mIt != appMeters_.end()) ? mIt->second.level : (s.muted ? 0.0f : s.peak);
        float dispHold  = (mIt != appMeters_.end()) ? mIt->second.peakHold : dispLevel;
        float dispVol   = (mIt != appMeters_.end() && mIt->second.initialized) ? mIt->second.smoothVol : s.volume;

        // Channel strip chassis
        g.FillRoundRect(strip, 5.0f, stripHov ? kStripHover : kStripBg);
        g.DrawRoundRect(strip, 5.0f, isDucked ? kOrange.WithAlpha(0.65f)
                        : (role == AppRole::Priority && dispLevel >= cfg_.voiceThreshold ? kBrass.WithAlpha(0.65f) : kSeam), 1.0f);
        // Top hardware role bar
        Color topBarCol = isDucked ? kOrange : (role == AppRole::Priority ? kBrass : (role == AppRole::Duckable ? kOrange.WithAlpha(0.55f) : kSeamHi));
        g.FillRect({strip.x + 1.0f, strip.y + 1.0f, strip.w - 2.0f, 3.0f}, topBarCol);

        // Channel header: icon + title + exe
        Rect icoRc{strip.x + 12.0f, strip.y + 14.0f, 30.0f, 30.0f};
        g.FillRoundRect(icoRc, 4.0f, kWell);
        g.DrawRoundRect(icoRc, 4.0f, kSeam, 1.0f);
        auto iconIt = iconCache_.find(s.exePath);
        if (iconIt != iconCache_.end() && iconIt->second && iconIt->second->Valid()) {
            g.DrawImage(*iconIt->second, icoRc.Inset(4.0f));
        } else {
            std::wstring mono = s.displayName.empty() ? L"A" : s.displayName.substr(0, 2);
            for (auto& ch : mono) ch = (wchar_t)towupper(ch);
            g.DrawText(mono, icoRc, role == AppRole::Normal ? kTextMuted : rCol, 11.0f, Weight::Bold, Align::Center, VAlign::Center, true);
        }

        g.DrawText(s.displayName, {icoRc.Right() + 8.0f, strip.y + 13.0f, strip.Right() - icoRc.Right() - 18.0f, 17.0f},
                   kText, 12.2f, Weight::SemiBold);
        g.DrawText(isDucked ? Tr(L"Kısıldı", L"Ducked") : s.exeName,
                   {icoRc.Right() + 8.0f, strip.y + 30.0f, strip.Right() - icoRc.Right() - 18.0f, 14.0f},
                   isDucked ? kOrange : kTextDim, 9.6f, Weight::Regular, Align::Left, VAlign::Center, true);

        // Role & Pin row
        float rowY = strip.y + 54.0f;
        float btnHalf = (strip.w - 24.0f - 6.0f) * 0.5f;
        Rect roleRc{strip.x + 12.0f, rowY, btnHalf, 24.0f};
        float rt = HoverT("app_role", (int)i);
        g.FillRoundRect(roleRc, 3.0f, role == AppRole::Normal ? Color::Lerp(kBtn, kBtnHover, rt) : rCol.WithAlpha(0.16f + 0.12f * rt));
        g.DrawRoundRect(roleRc, 3.0f, role == AppRole::Normal ? kSeamHi : rCol.WithAlpha(0.65f), 1.0f);
        g.DrawText(RoleStamp(role, lang_), roleRc, role == AppRole::Normal ? kTextMuted : rCol, 9.5f, Weight::Bold, Align::Center, VAlign::Center, true);
        AddHit(recordHits, "app_role", IntersectRectF(roleRc, desk), (int)i, true, s.appKey);

        Rect pinRc{roleRc.Right() + 6.0f, rowY, btnHalf, 24.0f};
        float pt = HoverT("app_pin", (int)i);
        g.FillRoundRect(pinRc, 3.0f, remembered ? kMint.WithAlpha(0.16f + 0.10f * pt) : Color::Lerp(kBtn, kBtnHover, pt));
        g.DrawRoundRect(pinRc, 3.0f, remembered ? kMint.WithAlpha(0.60f) : kSeam, 1.0f);
        g.DrawText(remembered ? Tr(L"KAYITLI", L"PINNED") : Tr(L"HATIRLA", L"PIN"), pinRc,
                   remembered ? kMint : kTextDim, 9.2f, Weight::Bold, Align::Center, VAlign::Center, true);
        AddHit(recordHits, "app_pin", IntersectRectF(pinRc, desk), (int)i, true, s.appKey);

        g.DrawLine(strip.x + 12.0f, rowY + 32.0f, strip.Right() - 12.0f, rowY + 32.0f, kSeam, 1.0f);

        // Center Stage: Vertical Fader + Vertical 16-LED VU Meter!
        float faderTop = rowY + 46.0f;
        float faderBot = strip.Bottom() - 78.0f;
        float faderH = std::max(80.0f, faderBot - faderTop);

        Rect faderRc{strip.x + 28.0f, faderTop, 56.0f, faderH};
        Color capCol = s.muted ? kTextDim : (isDucked ? kOrange : (role == AppRole::Priority ? kBrass : kText));
        float ft = (dragId_ == "app_slider" && dragAppKey_ == s.appKey) ? 1.0f : HoverT("app_slider", (int)i);
        DrawVerticalFader(g, faderRc, dispVol, capCol, ft);
        AddHit(recordHits, "app_slider", IntersectRectF(faderRc.Inset(-6.0f, -8.0f), desk), (int)i, true, s.appKey, faderRc);

        Rect meterRc{strip.Right() - 38.0f, faderTop, 18.0f, faderH};
        DrawVerticalLedMeter(g, meterRc, s.muted ? 0.0f : dispLevel, s.muted ? 0.0f : dispHold, 16);

        // Bottom numeric readout + tactile Mute button
        g.DrawText(PctText(dispVol), {strip.x + 12.0f, strip.Bottom() - 66.0f, strip.w - 24.0f, 22.0f},
                   s.muted ? kTextDim : (isDucked ? kOrange : kText), 14.5f, Weight::Bold, Align::Center, VAlign::Center, true);

        Rect muteRc{strip.x + 12.0f, strip.Bottom() - 38.0f, strip.w - 24.0f, 26.0f};
        float mt = HoverT("app_mute", (int)i);
        g.FillRoundRect(muteRc, 4.0f, s.muted ? kClipRed.WithAlpha(0.24f) : Color::Lerp(kBtn, kBtnHover, mt));
        g.DrawRoundRect(muteRc, 4.0f, s.muted ? kClipRed : kSeamHi, 1.0f);
        g.FillCircle(muteRc.x + 14.0f, muteRc.Cy(), 3.2f, s.muted ? kClipRed : Color::FromHex(0x3A3E45));
        g.DrawText(s.muted ? Tr(L"SESSİZ", L"MUTED") : Tr(L"SUSTUR", L"MUTE"),
                   {muteRc.x + 18.0f, muteRc.y, muteRc.w - 24.0f, muteRc.h},
                   s.muted ? kClipRed : kTextMuted, 9.8f, Weight::Bold, Align::Center, VAlign::Center, true);
        AddHit(recordHits, "app_mute", IntersectRectF(muteRc, desk), (int)i, true, s.appKey);
    }
    g.PopClip();

    if (maxScrollX_ > 0.0f) {
        float ratio = desk.w / (desk.w + maxScrollX_);
        float thumbW = std::max(36.0f, desk.w * ratio);
        float thumbX = desk.x + (scrollX_ / maxScrollX_) * (desk.w - thumbW);
        g.FillRect({thumbX, desk.Bottom() - 5.0f, thumbW, 3.0f}, kSeamHi);
    }
}

void MainWindow::PaintToast(Graphics& g, float w, float h) {
    if (toastAnim_ <= 0.01f || toastText_.empty()) return;
    float tw = std::min(w - 60.0f, Engine::Get().MeasureTextWidth(toastText_, 11.8f, Weight::SemiBold) + 40.0f);
    float yOff = (1.0f - toastAnim_) * 14.0f;
    Rect rc{(w - tw) * 0.5f, h - 52.0f + yOff, tw, 34.0f};
    g.FillRoundRect(rc, 5.0f, Color::FromHex(0x1D2024, 0.96f * toastAnim_));
    g.DrawRoundRect(rc, 5.0f, toastColor_.WithAlpha(0.75f * toastAnim_), 1.0f);
    g.FillCircle(rc.x + 15.0f, rc.Cy(), 4.0f, toastColor_.WithAlpha(toastAnim_));
    g.DrawText(toastText_, {rc.x + 26.0f, rc.y, rc.w - 34.0f, rc.h}, kText.WithAlpha(toastAnim_), 11.8f, Weight::SemiBold, Align::Left, VAlign::Center);
}

void MainWindow::PaintQuickTour(Graphics& g, float w, float h, bool recordHits) {
    float a = tourFadeAnim_;
    g.FillRect({0, 0, w, h}, Color(0.04f, 0.04f, 0.05f, 0.72f * a));
    if (tourStep_ < 0) return;

    const wchar_t* title = L"";
    const wchar_t* body = L"";
    switch (tourStep_) {
        case 0:
            title = Tr(L"01 / 04  —  Mikrofon Nöbetçisi & Global Kısayol", L"01 / 04  —  Mic Sentinel & Global Hotkey");
            body = Tr(L"Mikrofonun canlı mı sessiz mi olduğunu yüzen göstergeden her ekranda izleyin. Global kısayol (Ctrl+Alt+M) ile tam ekran oyun veya toplantıda anında susturun.",
                      L"Monitor live mic status across any screen with the floating hardware pill. Toggle hard-mute from any full-screen game or call via your global hotkey (Ctrl+Alt+M).");
            break;
        case 1:
            title = Tr(L"02 / 04  —  Akıllı Otomatik Ses Kısma", L"02 / 04  —  Smart Auto-Ducker");
            body = Tr(L"PRI (Discord, Teams, Zoom) uygulamalarında konuşma başladığında DUCK (Spotify, tarayıcı) kanalları hedef seviyeye yumuşakça iner ve sessizlikte otomatik geri çıkar.",
                      L"When any PRI voice app speaks, DUCK media channels smoothly glide down to your target level and fade back to their exact original volume once speech pauses.");
            break;
        case 2:
            title = Tr(L"03 / 04  —  Dikey Konsol Faderları & Canlı VU", L"03 / 04  —  Vertical Console Faders & Live VU");
            body = Tr(L"Her uygulama kendi dikey fader şeridine ve ekran hızınızla uyumlu LED seviye ölçerine sahiptir. PIN ile ses seviyesini kalıcı yapın, PRI/DUCK/NRM rolünü tek tıkla değiştirin.",
                      L"Each active app gets a vertical studio fader and monitor-Hz ballistic LED meter. Click PIN to remember volumes across launches and cycle PRI/DUCK/NRM roles in one click.");
            break;
        default:
            title = Tr(L"04 / 04  —  Sistem Tepsisi & Ekran Hz Uyumlu", L"04 / 04  —  System Tray & Monitor-Hz Smooth");
            body = Tr(L"Pencereyi kapattığınızda ECHO sistem tepsisinde çalışmaya devam eder. Tüm fader ve VU animasyonları ekran tazeleme hızınıza (60–360 Hz) otomatik uyum sağlar.",
                      L"Closing the window minimizes ECHO quietly to the System Tray. All fader, switch, and VU animations adapt to your display's refresh rate (60–360 Hz) and idle at 0% CPU.");
            break;
    }

    if (tourSpotCur_.w > 4.0f) g.DrawRoundRect(tourSpotCur_, 5.0f, kOrange.WithAlpha(a), 1.8f);

    float cw = 468.0f, ch = 184.0f;
    Rect card{(w - cw) * 0.5f, (h - ch) * 0.5f + (1.0f - a) * 10.0f, cw, ch};
    g.FillRoundRect(card, 6.0f, kPlate.WithAlpha(a));
    g.FillRect({card.x, card.y, 3.0f, card.h}, kOrange.WithAlpha(a));
    g.DrawRoundRect(card, 6.0f, kSeamHi.WithAlpha(a), 1.0f);

    g.DrawText(title, {card.x + 20.0f, card.y + 18.0f, card.w - 40.0f, 22.0f}, kOrange.WithAlpha(a), 13.5f, Weight::Bold, Align::Left, VAlign::Center, true);
    g.DrawText(body, {card.x + 20.0f, card.y + 48.0f, card.w - 40.0f, 76.0f}, kText.WithAlpha(a), 12.2f, Weight::Regular, Align::Left, VAlign::Top, false, true, false);

    Rect nextRc{card.Right() - 118.0f, card.Bottom() - 46.0f, 98.0f, 30.0f};
    Rect skipRc{nextRc.x - 90.0f, card.Bottom() - 46.0f, 80.0f, 30.0f};
    g.FillRoundRect(nextRc, 4.0f, Color::Lerp(kOrange, kOrangeHi, HoverT("tour_next")).WithAlpha(a));
    g.DrawText(tourStep_ < 3 ? Tr(L"İleri →", L"Next →") : Tr(L"Başla", L"Finish"),
               nextRc, kChassis.WithAlpha(a), 11.8f, Weight::Bold, Align::Center, VAlign::Center);
    AddHit(recordHits, "tour_next", nextRc);

    g.FillRoundRect(skipRc, 4.0f, Color::Lerp(kBtn, kBtnHover, HoverT("tour_skip")).WithAlpha(a));
    g.DrawRoundRect(skipRc, 4.0f, kSeamHi.WithAlpha(a), 1.0f);
    g.DrawText(Tr(L"Atla", L"Skip"), skipRc, kTextMuted.WithAlpha(a), 11.5f, Weight::Medium, Align::Center, VAlign::Center);
    AddHit(recordHits, "tour_skip", skipRc);
}

void MainWindow::HandleDragAt(float x, float y) {
    if (dragId_.empty()) return;
    if (dragId_ == "duck_slider" && dragSliderRc_.w > 1.0f) {
        float norm = Clamp01((x - dragSliderRc_.x) / dragSliderRc_.w);
        cfg_.duckLevel = 0.10f + norm * 0.60f;
        Invalidate();
    } else if (dragId_ == "master_slider" && dragSliderRc_.w > 1.0f) {
        float norm = Clamp01((x - dragSliderRc_.x) / dragSliderRc_.w);
        snap_.master.volume = norm;
        audio_.SetMasterVolume(norm);
        Invalidate();
    } else if (dragId_ == "app_slider" && dragSliderRc_.h > 1.0f) {
        // Vertical fader: bottom = 0%, top = 100%!
        float norm = Clamp01((dragSliderRc_.Bottom() - y) / dragSliderRc_.h);
        AudioSessionInfo* s = FindSession(dragAppKey_);
        if (!s) return;
        AppRole role = RoleForApp(s->appKey);
        s->volume = norm;
        appMeters_[s->appKey].smoothVol = norm;
        appMeters_[s->appKey].initialized = true;
        audio_.SetAppVolume(s->appKey, norm);
        ducker_.OnUserSetVolume(s->appKey, role, norm);
        auto it = cfg_.apps.find(s->appKey);
        if (it != cfg_.apps.end() && it->second.rememberVolume) {
            it->second.targetVolume = ducker_.BaseVolumeFor(s->appKey, norm);
        }
        Invalidate();
    }
}

void MainWindow::OnMouseMove(float x, float y) {
    if (!dragId_.empty()) { HandleDragAt(x, y); return; }
    const HitItem* h = HitAt(x, y);
    std::string nid = (h && h->enabled) ? h->id : "";
    int nidx = (h && h->enabled) ? h->index : -1;
    if (nid != hoverId_ || nidx != hoverIndex_) {
        hoverId_ = nid;
        hoverIndex_ = nidx;
        SetCursorHand(!hoverId_.empty());
        RequestAnimation();
    }
}

void MainWindow::OnMouseLeave() {
    if (!dragId_.empty()) {
        if (dragId_ == "duck_slider" || dragId_ == "app_slider") SaveConfig(cfg_);
        dragId_.clear();
        dragAppKey_.clear();
    }
    if (!hoverId_.empty() || hoverIndex_ != -1) {
        hoverId_.clear();
        hoverIndex_ = -1;
        SetCursorHand(false);
        RequestAnimation();
    }
    pressedId_.clear();
    pressedAppKey_.clear();
}

void MainWindow::OnMouseDown(float x, float y, int) {
    const HitItem* h = HitAt(x, y);
    if (h && h->enabled) {
        if (h->id == "duck_slider" || h->id == "master_slider" || h->id == "app_slider") {
            dragId_ = h->id;
            dragAppKey_ = h->appKey;
            dragSliderRc_ = h->trackRc;
            HandleDragAt(x, y);
            return;
        }
        pressedId_ = h->id;
        pressedAppKey_ = h->appKey;
    } else {
        pressedId_.clear();
        pressedAppKey_.clear();
    }
}

void MainWindow::OnMouseUp(float x, float y, int) {
    if (!dragId_.empty()) {
        HandleDragAt(x, y);
        if (dragId_ == "duck_slider" || dragId_ == "app_slider") SaveConfig(cfg_);
        dragId_.clear();
        dragAppKey_.clear();
        // Re-evaluate hover & cursor cleanly after drag release (prevents sticky hover/IDC_HAND!)
        const HitItem* nh = HitAt(x, y);
        hoverId_ = (nh && nh->enabled) ? nh->id : "";
        hoverIndex_ = (nh && nh->enabled) ? nh->index : -1;
        SetCursorHand(!hoverId_.empty());
        RequestAnimation();
        return;
    }
    std::string pid = pressedId_;
    std::wstring pkey = pressedAppKey_;
    pressedId_.clear();
    pressedAppKey_.clear();
    if (pid.empty()) return;
    const HitItem* h = HitAt(x, y);
    if (h && h->enabled && h->id == pid && h->appKey == pkey) {
        TriggerAction(pid, pkey);
    }
}

void MainWindow::OnMouseWheel(float x, float y, float delta) {
    if (tourStep_ >= 0) return;
    // Wheel over an app fader nudges that app's volume smoothly by 5%; otherwise scrolls desk horizontally!
    const HitItem* h = HitAt(x, y);
    if (h && h->id == "app_slider") {
        AudioSessionInfo* s = FindSession(h->appKey);
        if (s) {
            float nv = Clamp01(s->volume + delta * 0.05f);
            AppRole role = RoleForApp(s->appKey);
            s->volume = nv;
            audio_.SetAppVolume(s->appKey, nv);
            ducker_.OnUserSetVolume(s->appKey, role, nv);
            auto it = cfg_.apps.find(s->appKey);
            if (it != cfg_.apps.end() && it->second.rememberVolume) {
                it->second.targetVolume = ducker_.BaseVolumeFor(s->appKey, nv);
                SaveConfig(cfg_);
            }
            RequestAnimation();
            return;
        }
    }
    if (deskViewport_.Contains(x, y) && maxScrollX_ > 0.0f) {
        scrollTargetX_ = std::max(0.0f, std::min(maxScrollX_, scrollTargetX_ - delta * 90.0f));
        RequestAnimation();
    }
}

void MainWindow::OnKeyDown(UINT vk) {
    if (tourStep_ >= 0) {
        if (vk == VK_ESCAPE) FinishQuickTour();
        else if (vk == VK_LEFT && tourStep_ > 0) { --tourStep_; RequestAnimation(); }
        else if (vk == VK_RETURN || vk == VK_SPACE || vk == VK_RIGHT) {
            if (tourStep_ < 3) { ++tourStep_; RequestAnimation(); }
            else FinishQuickTour();
        }
    }
}

void MainWindow::OnTimer(UINT_PTR id) {
    if (id == kTimerAudio) {
        PollAudioStep();
    } else if (id == kTimerToast) {
        if (GetTickCount64() > toastUntilTick_) {
            KillTimer(Handle(), kTimerToast);
            RequestAnimation();
        }
    }
}

void MainWindow::OnResize(float, float) {
    scrollTargetX_ = std::max(0.0f, std::min(scrollTargetX_, maxScrollX_));
    scrollX_ = std::max(0.0f, std::min(scrollX_, maxScrollX_));
    if (tourStep_ >= 0) RequestAnimation();
}

bool MainWindow::OnCustomMessage(UINT msg, WPARAM wp, LPARAM lp, LRESULT& out) {
    if (msg == WM_HOTKEY && (int)wp == kHotkeyMic) {
        TriggerAction("mic_mute", L"");
        out = 0;
        return true;
    }
    if (msg == WM_ENDSESSION && wp == TRUE) {
        auto restores = ducker_.BuildRestoreAll();
        for (const auto& cmd : restores) audio_.SetAppVolume(cmd.appKey, cmd.newVolume);
        out = 0;
        return true;
    }
    if (msgTaskbarCreated_ != 0 && msg == msgTaskbarCreated_) {
        trayAdded_ = false;
        SetupTrayIcon();
        out = 0;
        return true;
    }
    if (msg == kMsgTray) {
        if (lp == WM_LBUTTONUP || lp == WM_LBUTTONDBLCLK) {
            Show(IsIconic(Handle()) ? SW_RESTORE : SW_SHOW);
            SetForegroundWindow(Handle());
        } else if (lp == WM_RBUTTONUP) {
            ShowTrayMenu();
        }
        out = 0;
        return true;
    }
    return false;
}

void MainWindow::TriggerAction(const std::string& id, const std::wstring& appKey) {
    if (id == "win_close") { if (OnCloseRequested()) Close(); return; }
    if (id == "app_quit") { RestoreDuckingAndExit(); return; }
    if (id == "win_min") { ShowWindow(Handle(), SW_MINIMIZE); return; }
    if (id == "win_max") { ShowWindow(Handle(), IsZoomed(Handle()) ? SW_RESTORE : SW_MAXIMIZE); return; }
    if (id == "tour") { StartQuickTour(); return; }
    if (id == "tour_skip") { FinishQuickTour(); return; }
    if (id == "tour_next") {
        if (tourStep_ < 3) { ++tourStep_; RequestAnimation(); }
        else FinishQuickTour();
        return;
    }
    if (id == "lang") {
        lang_ = (lang_ == Lang::Tr) ? Lang::En : Lang::Tr;
        cfg_.language = (lang_ == Lang::Tr) ? L"tr" : L"en";
        SaveConfig(cfg_);
        if (micPill_) micPill_->UpdateState(snap_.mic.available, snap_.mic.muted, snap_.mic.peak, ducker_.IsDuckingActive(), lang_);
        Invalidate();
        return;
    }
    if (id == "scale_down" || id == "scale_up" || id == "scale_reset") {
        float ns = id == "scale_reset" ? 1.0f : (UiScale() + (id == "scale_up" ? 0.10f : -0.10f));
        ns = ClampUiScale(roundf(ns * 10.0f) / 10.0f);
        cfg_.uiScale = ns;
        SaveConfig(cfg_);
        SetUiScale(ns);
        return;
    }
    if (id == "mic_mute") {
        bool newMuted = false;
        if (audio_.ToggleMicMute(&newMuted)) {
            snap_.mic.muted = newMuted;
            if (micPill_) micPill_->UpdateState(snap_.mic.available, snap_.mic.muted, snap_.mic.peak, ducker_.IsDuckingActive(), lang_);
            SetToast(newMuted ? Tr(L"Mikrofon susturuldu.", L"Microphone muted.")
                              : Tr(L"Mikrofon açıldı (CANLI).", L"Microphone unmuted (LIVE)."),
                     newMuted ? kClipRed : kMint);
        }
        return;
    }
    if (id == "cycle_hotkey") {
        const auto& list = HotkeyPresets();
        size_t idx = 0;
        for (size_t i = 0; i < list.size(); ++i) {
            if (_wcsicmp(list[i].id, cfg_.micHotkeyId.c_str()) == 0) { idx = i; break; }
        }
        cfg_.micHotkeyId = list[(idx + 1) % list.size()].id;
        SaveConfig(cfg_);
        RegisterMicHotkey();
        std::wstring lbl = FindHotkeyPreset(cfg_.micHotkeyId).label;
        SetToast(hotkeyOk_ ? (std::wstring(Tr(L"Mikrofon kısayolu: ", L"Mic hotkey: ")) + lbl)
                           : (std::wstring(Tr(L"Kısayol kullanımda: ", L"Hotkey already in use: ")) + lbl),
                 hotkeyOk_ ? kBrass : kOrange);
        Invalidate();
        return;
    }
    if (id == "toggle_pill") {
        cfg_.micPillVisible = !cfg_.micPillVisible;
        SaveConfig(cfg_);
        if (micPill_) {
            if (cfg_.micPillVisible) {
                micPill_->UpdateState(snap_.mic.available, snap_.mic.muted, snap_.mic.peak, ducker_.IsDuckingActive(), lang_);
                micPill_->Show(SW_SHOWNOACTIVATE);
            } else {
                micPill_->Hide();
            }
        }
        RequestAnimation();
        return;
    }
    if (id == "toggle_duck") {
        cfg_.duckEnabled = !cfg_.duckEnabled;
        SaveConfig(cfg_);
        if (!cfg_.duckEnabled) {
            auto restores = ducker_.BuildRestoreAll();
            for (const auto& cmd : restores) {
                audio_.SetAppVolume(cmd.appKey, cmd.newVolume);
                for (auto& s : snap_.sessions) if (s.appKey == cmd.appKey) s.volume = cmd.newVolume;
            }
        }
        SetToast(cfg_.duckEnabled ? Tr(L"Auto-Duck etkinleştirildi.", L"Auto-Ducking enabled.")
                                  : Tr(L"Auto-Duck kapatıldı; sesler geri yüklendi.", L"Auto-Ducking disabled; volumes restored."),
                 cfg_.duckEnabled ? kOrange : kTextMuted);
        RequestAnimation();
        return;
    }
    if (id == "toggle_remember") {
        cfg_.rememberEnabled = !cfg_.rememberEnabled;
        SaveConfig(cfg_);
        RequestAnimation();
        return;
    }
    if (id == "master_mute") {
        if (audio_.ToggleMasterMute()) {
            snap_.master.muted = !snap_.master.muted;
            RequestAnimation();
        }
        return;
    }

    AudioSessionInfo* s = FindSession(appKey);
    if (!s) return;

    if (id == "app_mute") {
        bool next = !s->muted;
        if (audio_.SetAppMute(s->appKey, next)) {
            s->muted = next;
            RequestAnimation();
        }
    } else if (id == "app_role") {
        AppProfile& ap = cfg_.apps[s->appKey];
        if (ap.role == AppRole::Normal) ap.role = AppRole::Priority;
        else if (ap.role == AppRole::Priority) ap.role = AppRole::Duckable;
        else ap.role = AppRole::Normal;
        SaveConfig(cfg_);
        SetToast(s->displayName + L" → " + RoleStamp(ap.role, lang_), RoleColor(ap.role));
        RequestAnimation();
    } else if (id == "app_pin") {
        AppProfile& ap = cfg_.apps[s->appKey];
        ap.rememberVolume = !ap.rememberVolume;
        float baseVol = ducker_.BaseVolumeFor(s->appKey, s->volume);
        ap.targetVolume = baseVol;
        SaveConfig(cfg_);
        SetToast(ap.rememberVolume
                     ? (s->displayName + Tr(L" ses seviyesi kaydedildi (", L" volume pinned (") + PctText(baseVol) + L")")
                     : (s->displayName + Tr(L" ses hafızası kaldırıldı.", L" volume pin removed.")),
                 ap.rememberVolume ? kMint : kTextMuted);
        Invalidate();
    }
}

bool MainWindow::RenderDemoPreview(const std::wstring& outPngPath) {
    MainWindow demo;
    demo.lang_ = Lang::En;
    demo.hotkeyOk_ = true;
    demo.cfg_.duckEnabled = true;
    demo.cfg_.duckLevel = 0.25f;
    demo.cfg_.rememberEnabled = true;
    demo.cfg_.micPillVisible = true;
    demo.cfg_.micHotkeyId = L"ctrl_alt_m";
    demo.pillSwAnim_ = 1.0f;
    demo.duckSwAnim_ = 1.0f;
    demo.remSwAnim_ = 1.0f;
    demo.cfg_.apps[L"discord.exe"]  = {AppRole::Priority, true, 0.92f};
    demo.cfg_.apps[L"spotify.exe"]  = {AppRole::Duckable, true, 0.72f};
    demo.cfg_.apps[L"chrome.exe"]   = {AppRole::Duckable, false, 0.80f};
    demo.cfg_.apps[L"valorant.exe"] = {AppRole::Normal, true, 0.65f};
    demo.cfg_.apps[L"obs64.exe"]    = {AppRole::Priority, false, 0.85f};
    demo.cfg_.apps[L"vlc.exe"]      = {AppRole::Duckable, false, 0.56f};

    demo.snap_.mic = {true, L"HyperX QuadCast S", 0.88f, 0.64f, false};
    demo.snap_.master = {true, L"Realtek HD Audio", 0.74f, 0.68f, false};
    demo.micMeter_ = {0.64f, 0.78f, 0.4f, 0.88f, true};
    demo.masterMeter_ = {0.68f, 0.82f, 0.4f, 0.74f, true};

    auto makeApp = [&](const wchar_t* k, const wchar_t* d, const wchar_t* e, float vol, float pk, float hold, bool muted = false) {
        AudioSessionInfo s;
        s.appKey = k; s.displayName = d; s.exeName = e;
        s.volume = vol; s.peak = pk; s.muted = muted; s.active = true;
        demo.appMeters_[k] = {pk, hold, 0.3f, vol, true};
        return s;
    };

    demo.snap_.sessions = {
        makeApp(L"discord.exe",  L"Discord",  L"Discord.exe",  0.92f, 0.76f, 0.88f),
        makeApp(L"spotify.exe",  L"Spotify",  L"Spotify.exe",  0.18f, 0.28f, 0.42f),
        makeApp(L"chrome.exe",   L"Chrome",   L"chrome.exe",   0.20f, 0.18f, 0.30f),
        makeApp(L"valorant.exe", L"VALORANT", L"VALORANT.exe", 0.65f, 0.58f, 0.74f),
        makeApp(L"obs64.exe",    L"OBS",      L"obs64.exe",    0.85f, 0.44f, 0.56f),
        makeApp(L"vlc.exe",      L"VLC",      L"vlc.exe",      0.14f, 0.00f, 0.00f, true)
    };

    std::vector<SessionDuckInput> in = {
        {L"discord.exe", AppRole::Priority, 0.92f, 0.76f, false},
        {L"spotify.exe", AppRole::Duckable, 0.72f, 0.28f, false},
        {L"chrome.exe",  AppRole::Duckable, 0.80f, 0.18f, false}
    };
    for (int i = 0; i < 8; ++i) demo.ducker_.Step(in, true, 0.25f, 0.025f, 0.065f);
    demo.tourStep_ = -1;

    return Graphics::RenderToPng(outPngPath, 1090, 620, [&](Graphics& g, float w, float h) {
        demo.PaintScene(g, w, h, false);
    });
}

}} // namespace echo::ui
