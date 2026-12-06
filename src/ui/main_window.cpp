// ECHO — main Direct2D Acoustic Studio window implementation.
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

// Midnight Cyan / Acoustic Studio palette
constexpr Color kBgRoot      = Color::FromHex(0x090C11);
constexpr Color kBgRail      = Color::FromHex(0x0D1119);
constexpr Color kBgSurface   = Color::FromHex(0x121823);
constexpr Color kBgCard      = Color::FromHex(0x171F2E);
constexpr Color kBgCardHover = Color::FromHex(0x1C2638);
constexpr Color kBgBtn       = Color::FromHex(0x1A2334);
constexpr Color kBgBtnHover  = Color::FromHex(0x233047);
constexpr Color kBorder      = Color::FromHex(0x222E44);
constexpr Color kBorderHi    = Color::FromHex(0x324361);
constexpr Color kText        = Color::FromHex(0xF1F5F9);
constexpr Color kTextMuted   = Color::FromHex(0x94A3B8);
constexpr Color kTextDim     = Color::FromHex(0x64748B);
constexpr Color kCyan        = Color::FromHex(0x38BDF8);
constexpr Color kTeal        = Color::FromHex(0x2DD4BF);
constexpr Color kEmerald     = Color::FromHex(0x22C55E);
constexpr Color kAmber       = Color::FromHex(0xF59E0B);
constexpr Color kCrimson     = Color::FromHex(0xEF4444);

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

std::wstring RoleLabel(AppRole r, Lang lang) {
    switch (r) {
        case AppRole::Priority: return T(lang, L"ÖNCELİK", L"PRIORITY");
        case AppRole::Duckable: return T(lang, L"KISILIR", L"DUCK");
        default:                return T(lang, L"NORMAL", L"NORMAL");
    }
}

Color RoleColor(AppRole r) {
    switch (r) {
        case AppRole::Priority: return kCyan;
        case AppRole::Duckable: return kAmber;
        default:                return kTextDim;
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
    SetCaptionHeight(46.0f);
    SetMinSize(860, 580);
    SetUiScale(cfg_.uiScale);
    msgTaskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");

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
                    Invalidate();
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

    if (!cfg_.tutorialSeen) tourStep_ = 0;
    Invalidate();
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
    AppendMenuW(menu, MF_STRING, kTrayOpen, Tr(L"ECHO Penceresini Aç", L"Open ECHO"));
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
        case kTrayMicToggle:
            TriggerAction("mic_mute", L"", 0);
            break;
        case kTrayPillToggle:
            TriggerAction("toggle_pill", L"", 0);
            break;
        case kTrayDuckToggle:
            TriggerAction("toggle_duck", L"", 0);
            break;
        case kTrayExit:
            RestoreDuckingAndExit();
            break;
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
    // Minimize cleanly to System Tray if tray icon is active; close exits when tray unavailable
    if (trayAdded_) {
        Hide();
        return false;
    }
    return true;
}

void MainWindow::SetToast(const std::wstring& msg, Color accent) {
    toastText_ = msg;
    toastColor_ = accent;
    toastUntilTick_ = GetTickCount64() + 3000ULL;
    if (Handle()) SetTimer(Handle(), kTimerToast, 250, nullptr);
    Invalidate();
}

void MainWindow::StartQuickTour() {
    tourStep_ = 0;
    hoverId_.clear();
    hoverIndex_ = -1;
    Invalidate();
}

void MainWindow::FinishQuickTour() {
    tourStep_ = -1;
    hoverId_.clear();
    hoverIndex_ = -1;
    if (!cfg_.tutorialSeen) {
        cfg_.tutorialSeen = true;
        SaveConfig(cfg_);
    }
    Invalidate();
}

void MainWindow::ApplyRememberedVolumes() {
    // Prune exited sessions so relaunching a pinned app restores its volume cleanly!
    for (auto it = appliedInitialVol_.begin(); it != appliedInitialVol_.end(); ) {
        bool stillPresent = false;
        for (const auto& s : snap_.sessions) {
            if (s.appKey == it->first) { stillPresent = true; break; }
        }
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
    for (auto& kv : iconCache_) {
        if (kv.second) kv.second->DropDeviceResource();
    }
}

void MainWindow::PollAudioStep() {
    ULONGLONG now = GetTickCount64();
    float dt = (float)(now - lastTickMs_) / 1000.0f;
    lastTickMs_ = now;
    if (dt < 0.01f || dt > 0.5f) dt = 0.065f;

    snap_ = audio_.Poll();
    ApplyRememberedVolumes();
    RefreshIcons();

    std::vector<SessionDuckInput> inputs;
    inputs.reserve(snap_.sessions.size());
    for (const auto& s : snap_.sessions) {
        inputs.push_back({s.appKey, RoleForApp(s.appKey), s.volume, s.peak, s.muted});
    }
    std::wstring skipKey = (dragId_ == "app_slider") ? dragAppKey_ : L"";
    auto cmds = ducker_.Step(inputs, cfg_.duckEnabled, cfg_.duckLevel, cfg_.voiceThreshold, dt, skipKey);
    for (const auto& cmd : cmds) {
        audio_.SetAppVolume(cmd.appKey, cmd.newVolume);
        for (auto& s : snap_.sessions) {
            if (s.appKey == cmd.appKey) s.volume = cmd.newVolume;
        }
    }

    if (micPill_) {
        micPill_->UpdateState(snap_.mic.available, snap_.mic.muted, snap_.mic.peak, ducker_.IsDuckingActive(), lang_);
    }
    if (Handle() && IsWindowVisible(Handle())) Invalidate();
}

void MainWindow::AddHit(bool record, const std::string& id, Rect rc, int index, bool enabled, const std::wstring& appKey) {
    if (!record || rc.w <= 0.0f || rc.h <= 0.0f) return;
    hits_.push_back({id, rc, index, appKey, enabled});
}

AudioSessionInfo* MainWindow::FindSession(const std::wstring& appKey) {
    if (appKey.empty()) return nullptr;
    for (auto& s : snap_.sessions) {
        if (s.appKey == appKey) return &s;
    }
    return nullptr;
}

const MainWindow::HitItem* MainWindow::HitAt(float x, float y) const {
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        if (it->rc.Contains(x, y)) return &(*it);
    }
    return nullptr;
}

bool MainWindow::OnIsInteractiveCaptionPoint(float x, float y) const {
    if (y > 46.0f) return false;
    if (tourStep_ >= 0) return true;
    return HitAt(x, y) != nullptr;
}

void MainWindow::DrawWaveMark(Graphics& g, float cx, float cy, float sz) {
    const float offsets[5] = {-0.38f, -0.19f, 0.0f, 0.19f, 0.38f};
    const float heights[5] = { 0.32f,  0.66f, 0.88f, 0.56f, 0.34f};
    float bw = std::max(2.0f, sz * 0.11f);
    for (int i = 0; i < 5; ++i) {
        float bh = sz * heights[i];
        float bx = cx + offsets[i] * sz - bw * 0.5f;
        Color c = (i < 2) ? kCyan : (i == 2 ? Color::FromHex(0x67E8F9) : kTeal);
        g.FillRoundRect({bx, cy - bh * 0.5f, bw, bh}, bw * 0.5f, c);
    }
}

void MainWindow::DrawMeterBar(Graphics& g, Rect rc, float peak, Color c0, Color c1) {
    g.FillRoundRect(rc, rc.h * 0.5f, Color::FromHex(0x0B0F17));
    float lvl = Clamp01(peak);
    if (lvl > 0.01f) {
        Rect fill{rc.x, rc.y, std::max(rc.h, rc.w * lvl), rc.h};
        g.FillLinearGradient(fill, rc.h * 0.5f, c0, c1, true);
    }
}

void MainWindow::DrawSlider(Graphics& g, Rect rc, float val, Color fill, bool hovered) {
    float v = Clamp01(val);
    float trackH = 6.0f;
    Rect track{rc.x, rc.Cy() - trackH * 0.5f, rc.w, trackH};
    g.FillRoundRect(track, 3.0f, Color::FromHex(0x0B0F17));
    if (v > 0.005f) {
        Rect active{track.x, track.y, std::max(6.0f, track.w * v), trackH};
        g.FillRoundRect(active, 3.0f, fill);
    }
    float kx = track.x + track.w * v;
    float kr = hovered ? 7.5f : 6.2f;
    g.FillCircle(kx, rc.Cy(), kr, Color::FromHex(0xF8FAFC));
    g.DrawCircle(kx, rc.Cy(), kr, fill, 1.8f);
}

void MainWindow::OnPaint(Graphics& g) {
    PaintScene(g, Width(), Height(), true);
}

void MainWindow::PaintScene(Graphics& g, float w, float h, bool recordHits) {
    if (recordHits) hits_.clear();
    bool bgHits = recordHits && (tourStep_ < 0);

    g.Clear(kBgRoot);
    g.FillLinearGradient({0, 0, w, 130.0f}, 0.0f, kCyan.WithAlpha(0.06f), kBgRoot.WithAlpha(0.0f));

    PaintTitleBar(g, w, bgHits);

    float railW = 266.0f;
    Rect railRc{0, 46.0f, railW, h - 46.0f};
    Rect mixerRc{railW, 46.0f, w - railW, h - 46.0f};

    PaintSidebar(g, railRc, bgHits);
    PaintMixerArea(g, mixerRc, bgHits);
    PaintToast(g, w, h);

    if (tourStep_ >= 0) PaintQuickTour(g, w, h, recordHits);

    g.DrawRoundRect({0, 0, w, h}, 0.0f, kBorder, 1.0f);
}

void MainWindow::PaintTitleBar(Graphics& g, float w, bool recordHits) {
    g.FillRect({0, 0, w, 46.0f}, kBgRail);
    g.DrawLine(0, 46.0f, w, 46.0f, kBorder, 1.0f);

    g.FillRoundRect({14.0f, 10.0f, 26.0f, 26.0f}, 7.0f, kBgCard);
    g.DrawRoundRect({14.0f, 10.0f, 26.0f, 26.0f}, 7.0f, kCyan.WithAlpha(0.45f), 1.0f);
    DrawWaveMark(g, 27.0f, 23.0f, 17.0f);

    g.DrawText(L"ECHO", {48.0f, 9.0f, 70.0f, 18.0f}, kText, 13.5f, Weight::Bold, Align::Left, VAlign::Center);
    g.DrawText(Tr(L"SES MİKSERİ & MİKROFON NÖBETÇİSİ", L"AUDIO MIXER & MIC SENTINEL"),
               {48.0f, 24.0f, 210.0f, 15.0f}, kTextDim, 9.0f, Weight::SemiBold, Align::Left, VAlign::Center);

    // Window controls (right)
    float bx = w - 40.0f;
    auto drawWinBtn = [&](const std::string& id, const wchar_t* glyph, bool isClose) {
        Rect rc{bx, 7.0f, 32.0f, 32.0f};
        bool hov = (hoverId_ == id);
        if (hov) g.FillRoundRect(rc, 7.0f, isClose ? kCrimson : kBgBtnHover);
        g.DrawText(glyph, rc, hov ? Color::FromHex(0xFFFFFF) : kTextMuted, 11.5f, Weight::Medium, Align::Center, VAlign::Center);
        AddHit(recordHits, id, rc);
        bx -= 34.0f;
    };
    drawWinBtn("win_close", L"\u2715", true);
    drawWinBtn("win_max", Handle() && IsZoomed(Handle()) ? L"\u2750" : L"\u25A1", false);
    drawWinBtn("win_min", L"\u2013", false);

    // Explicit Quit button (since X minimizes to tray)
    bx -= 8.0f;
    Rect quitRc{bx - 28.0f, 10.0f, 56.0f, 26.0f};
    g.FillRoundRect(quitRc, 7.0f, hoverId_ == "app_quit" ? kCrimson.WithAlpha(0.22f) : kBgBtn);
    g.DrawRoundRect(quitRc, 7.0f, hoverId_ == "app_quit" ? kCrimson : kBorder, 1.0f);
    g.DrawText(Tr(L"Çıkış", L"Quit"), quitRc, hoverId_ == "app_quit" ? kCrimson : kTextMuted,
               10.8f, Weight::SemiBold, Align::Center, VAlign::Center);
    AddHit(recordHits, "app_quit", quitRc);

    // Quick Tour "?"
    Rect helpRc{quitRc.x - 36.0f, 10.0f, 28.0f, 26.0f};
    g.FillRoundRect(helpRc, 7.0f, hoverId_ == "tour" ? kBgBtnHover : kBgBtn);
    g.DrawRoundRect(helpRc, 7.0f, hoverId_ == "tour" ? kCyan : kBorder, 1.0f);
    g.DrawText(L"?", helpRc, hoverId_ == "tour" ? kCyan : kText, 12.0f, Weight::Bold, Align::Center, VAlign::Center);
    AddHit(recordHits, "tour", helpRc);

    // Scale group
    float sRight = helpRc.x - 8.0f;
    Rect plusRc{sRight - 24.0f, 10.0f, 24.0f, 26.0f};
    Rect pctRc{plusRc.x - 42.0f, 10.0f, 42.0f, 26.0f};
    Rect minusRc{pctRc.x - 24.0f, 10.0f, 24.0f, 26.0f};
    Rect scaleGroup{minusRc.x, 10.0f, 90.0f, 26.0f};
    tourScaleRc_ = scaleGroup;

    g.FillRoundRect(scaleGroup, 7.0f, kBgBtn);
    g.DrawRoundRect(scaleGroup, 7.0f, kBorder, 1.0f);
    if (hoverId_ == "scale_down") g.FillRoundRect(minusRc, 6.0f, kBgBtnHover);
    if (hoverId_ == "scale_reset") g.FillRoundRect(pctRc, 5.0f, kBgBtnHover);
    if (hoverId_ == "scale_up") g.FillRoundRect(plusRc, 6.0f, kBgBtnHover);
    g.DrawText(L"-", minusRc, kTextMuted, 13.0f, Weight::Bold, Align::Center, VAlign::Center);
    g.DrawText(std::to_wstring((int)(UiScale() * 100.0f + 0.5f)) + L"%", pctRc, kText, 10.6f, Weight::SemiBold, Align::Center, VAlign::Center, true);
    g.DrawText(L"+", plusRc, kTextMuted, 13.0f, Weight::Bold, Align::Center, VAlign::Center);
    AddHit(recordHits, "scale_down", minusRc);
    AddHit(recordHits, "scale_reset", pctRc);
    AddHit(recordHits, "scale_up", plusRc);

    // Language pill
    Rect langRc{minusRc.x - 58.0f, 10.0f, 50.0f, 26.0f};
    g.FillRoundRect(langRc, 7.0f, hoverId_ == "lang" ? kBgBtnHover : kBgBtn);
    g.DrawRoundRect(langRc, 7.0f, hoverId_ == "lang" ? kCyan.WithAlpha(0.7f) : kBorder, 1.0f);
    g.DrawText(lang_ == Lang::Tr ? L"TR" : L"EN", langRc, kCyan, 11.0f, Weight::Bold, Align::Center, VAlign::Center, true);
    AddHit(recordHits, "lang", langRc);
}

void MainWindow::PaintSidebar(Graphics& g, Rect area, bool recordHits) {
    g.FillRect(area, kBgRail);
    g.DrawLine(area.Right(), area.y, area.Right(), area.Bottom(), kBorder, 1.0f);

    float pad = 14.0f;
    float x = area.x + pad;
    float bw = area.w - pad * 2;
    float y = area.y + 14.0f;

    // 1. MIC SENTINEL CARD
    Rect micCard{x, y, bw, 188.0f};
    tourMicRc_ = micCard;
    Color micAccent = !snap_.mic.available ? kTextDim : (snap_.mic.muted ? kCrimson : kEmerald);
    g.FillRoundRect(micCard, 12.0f, kBgSurface);
    g.DrawRoundRect(micCard, 12.0f, micAccent.WithAlpha(0.50f), 1.1f);

    g.DrawText(Tr(L"MİKROFON NÖBETÇİSİ", L"MIC SENTINEL"), {micCard.x + 12.0f, micCard.y + 10.0f, 130.0f, 16.0f},
               kTextDim, 9.6f, Weight::Bold);
    std::wstring micBadge = !snap_.mic.available ? Tr(L"YOK", L"NONE")
                          : (snap_.mic.muted ? Tr(L"SESSİZ", L"MUTED") : Tr(L"CANLI", L"LIVE"));
    Rect mPill{micCard.Right() - 68.0f, micCard.y + 8.0f, 56.0f, 19.0f};
    g.FillRoundRect(mPill, 9.5f, micAccent.WithAlpha(0.18f));
    g.DrawText(micBadge, mPill, micAccent, 9.2f, Weight::Bold, Align::Center, VAlign::Center, true);

    std::wstring micName = snap_.mic.available ? snap_.mic.deviceName
                                               : Tr(L"Varsayılan mikrofon bulunamadı", L"No capture device detected");
    g.DrawText(micName, {micCard.x + 12.0f, micCard.y + 30.0f, micCard.w - 24.0f, 17.0f},
               kText, 11.5f, Weight::Medium);

    DrawMeterBar(g, {micCard.x + 12.0f, micCard.y + 53.0f, micCard.w - 24.0f, 7.0f},
                 snap_.mic.muted ? 0.0f : snap_.mic.peak, kEmerald, kTeal);

    // Big Mic Mute Toggle Button
    Rect muteBtn{micCard.x + 12.0f, micCard.y + 69.0f, micCard.w - 24.0f, 36.0f};
    bool mHov = (hoverId_ == "mic_mute");
    Color btnCol = snap_.mic.muted ? kCrimson : kEmerald;
    g.FillRoundRect(muteBtn, 9.0f, !snap_.mic.available ? kBgCard
                    : (mHov ? btnCol : btnCol.WithAlpha(0.88f)));
    g.DrawText(snap_.mic.muted ? Tr(L"Mikrofonu Aç", L"Unmute Microphone")
                               : Tr(L"Mikrofonu Sustur", L"Mute Microphone"),
               muteBtn, snap_.mic.available ? Color::FromHex(0x090C11) : kTextDim,
               12.2f, Weight::Bold, Align::Center, VAlign::Center);
    AddHit(recordHits, "mic_mute", muteBtn, -1, snap_.mic.available);

    // Global Hotkey Selector Row
    HotkeyPreset hp = FindHotkeyPreset(cfg_.micHotkeyId);
    Rect hkRc{micCard.x + 12.0f, micCard.y + 114.0f, micCard.w - 24.0f, 28.0f};
    g.FillRoundRect(hkRc, 7.0f, hoverId_ == "cycle_hotkey" ? kBgBtnHover : kBgCard);
    g.DrawRoundRect(hkRc, 7.0f, kBorder, 1.0f);
    g.DrawText(Tr(L"Kısayol:", L"Hotkey:"), {hkRc.x + 9.0f, hkRc.y, 64.0f, hkRc.h}, kTextDim, 10.5f, Weight::Medium);
    g.DrawText(hp.label, {hkRc.x + 64.0f, hkRc.y, hkRc.w - 73.0f, hkRc.h},
               hotkeyOk_ ? kCyan : kAmber, 10.6f, Weight::Bold, Align::Right, VAlign::Center, true);
    AddHit(recordHits, "cycle_hotkey", hkRc);

    // Floating Mic Pill Toggle Row
    Rect pillRow{micCard.x + 12.0f, micCard.y + 149.0f, micCard.w - 24.0f, 28.0f};
    g.FillRoundRect(pillRow, 7.0f, hoverId_ == "toggle_pill" ? kBgBtnHover : kBgCard);
    g.DrawText(Tr(L"Yüzen Gösterge", L"Floating Pill"), {pillRow.x + 9.0f, pillRow.y, 130.0f, pillRow.h},
               kTextMuted, 11.0f, Weight::Medium);
    Rect sw1{pillRow.Right() - 38.0f, pillRow.y + 5.0f, 30.0f, 18.0f};
    g.FillRoundRect(sw1, 9.0f, cfg_.micPillVisible ? kCyan : Color::FromHex(0x283347));
    g.FillCircle(cfg_.micPillVisible ? (sw1.Right() - 9.0f) : (sw1.x + 9.0f), sw1.Cy(), 6.2f, kBgRoot);
    AddHit(recordHits, "toggle_pill", pillRow);

    y = micCard.Bottom() + 12.0f;

    // 2. AUTO-DUCKER CARD
    Rect duckCard{x, y, bw, 170.0f};
    tourDuckRc_ = duckCard;
    bool duckingNow = ducker_.IsDuckingActive();
    Color duckAccent = duckingNow ? kAmber : (cfg_.duckEnabled ? kCyan : kBorder);
    g.FillRoundRect(duckCard, 12.0f, kBgSurface);
    g.DrawRoundRect(duckCard, 12.0f, duckAccent.WithAlpha(duckingNow ? 0.75f : 0.40f), 1.1f);

    g.DrawText(Tr(L"OTOMATİK SES KISMA", L"AUTO-DUCKER"), {duckCard.x + 12.0f, duckCard.y + 10.0f, 138.0f, 16.0f},
               kTextDim, 9.6f, Weight::Bold);
    Rect dPill{duckCard.Right() - 78.0f, duckCard.y + 8.0f, 66.0f, 19.0f};
    g.FillRoundRect(dPill, 9.5f, (duckingNow ? kAmber : (cfg_.duckEnabled ? kTeal : kTextDim)).WithAlpha(0.18f));
    g.DrawText(duckingNow ? Tr(L"KISILIYOR", L"DUCKING") : (cfg_.duckEnabled ? Tr(L"HAZIR", L"ARMED") : Tr(L"KAPALI", L"OFF")),
               dPill, duckingNow ? kAmber : (cfg_.duckEnabled ? kTeal : kTextDim),
               9.0f, Weight::Bold, Align::Center, VAlign::Center, true);

    // Enable Auto-Duck toggle
    Rect duckToggle{duckCard.x + 12.0f, duckCard.y + 34.0f, duckCard.w - 24.0f, 28.0f};
    g.FillRoundRect(duckToggle, 7.0f, hoverId_ == "toggle_duck" ? kBgBtnHover : kBgCard);
    g.DrawText(Tr(L"Sesli Sohbette Müziği Kıs", L"Duck Media on Voice"),
               {duckToggle.x + 9.0f, duckToggle.y, duckToggle.w - 50.0f, duckToggle.h}, kText, 11.0f, Weight::Medium);
    Rect sw2{duckToggle.Right() - 38.0f, duckToggle.y + 5.0f, 30.0f, 18.0f};
    g.FillRoundRect(sw2, 9.0f, cfg_.duckEnabled ? kTeal : Color::FromHex(0x283347));
    g.FillCircle(cfg_.duckEnabled ? (sw2.Right() - 9.0f) : (sw2.x + 9.0f), sw2.Cy(), 6.2f, kBgRoot);
    AddHit(recordHits, "toggle_duck", duckToggle);

    // Duck Level Slider (10% .. 70%)
    g.DrawText(Tr(L"Kısma Hedefi", L"Duck Target Level"), {duckCard.x + 12.0f, duckCard.y + 70.0f, 140.0f, 16.0f},
               kTextMuted, 10.5f, Weight::Medium);
    g.DrawText(PctText(cfg_.duckLevel), {duckCard.Right() - 62.0f, duckCard.y + 70.0f, 50.0f, 16.0f},
               kAmber, 10.8f, Weight::Bold, Align::Right, VAlign::Center, true);

    Rect duckSlider{duckCard.x + 14.0f, duckCard.y + 90.0f, duckCard.w - 28.0f, 22.0f};
    float duckNorm = (cfg_.duckLevel - 0.10f) / 0.60f;
    DrawSlider(g, duckSlider, duckNorm, kAmber, hoverId_ == "duck_slider" || dragId_ == "duck_slider");
    AddHit(recordHits, "duck_slider", duckSlider);

    // Remember per-app volumes toggle
    Rect remToggle{duckCard.x + 12.0f, duckCard.y + 126.0f, duckCard.w - 24.0f, 30.0f};
    g.FillRoundRect(remToggle, 7.0f, hoverId_ == "toggle_remember" ? kBgBtnHover : kBgCard);
    g.DrawText(Tr(L"Uygulama Seslerini Hatırla", L"Remember App Volumes"),
               {remToggle.x + 9.0f, remToggle.y, remToggle.w - 50.0f, remToggle.h}, kTextMuted, 10.8f, Weight::Medium);
    Rect sw3{remToggle.Right() - 38.0f, remToggle.y + 6.0f, 30.0f, 18.0f};
    g.FillRoundRect(sw3, 9.0f, cfg_.rememberEnabled ? kCyan : Color::FromHex(0x283347));
    g.FillCircle(cfg_.rememberEnabled ? (sw3.Right() - 9.0f) : (sw3.x + 9.0f), sw3.Cy(), 6.2f, kBgRoot);
    AddHit(recordHits, "toggle_remember", remToggle);

    y = duckCard.Bottom() + 12.0f;

    // 3. MASTER OUTPUT CARD
    float remH = std::max(114.0f, area.Bottom() - y - 14.0f);
    Rect masterCard{x, y, bw, std::min(134.0f, remH)};
    g.FillRoundRect(masterCard, 12.0f, kBgSurface);
    g.DrawRoundRect(masterCard, 12.0f, kBorder, 1.0f);

    g.DrawText(Tr(L"ANA ÇIKIŞ", L"MASTER OUTPUT"), {masterCard.x + 12.0f, masterCard.y + 10.0f, 120.0f, 16.0f},
               kTextDim, 9.6f, Weight::Bold);
    g.DrawText(snap_.master.muted ? Tr(L"SESSİZ", L"MUTED") : PctText(snap_.master.volume),
               {masterCard.Right() - 68.0f, masterCard.y + 10.0f, 56.0f, 16.0f},
               snap_.master.muted ? kCrimson : kCyan, 11.2f, Weight::Bold, Align::Right, VAlign::Center, true);

    std::wstring outName = snap_.master.available ? snap_.master.deviceName
                                                  : Tr(L"Çıkış cihazı yok", L"No output device");
    g.DrawText(outName, {masterCard.x + 12.0f, masterCard.y + 29.0f, masterCard.w - 24.0f, 17.0f},
               kText, 11.2f, Weight::Medium);

    DrawMeterBar(g, {masterCard.x + 12.0f, masterCard.y + 52.0f, masterCard.w - 24.0f, 7.0f},
                 snap_.master.muted ? 0.0f : snap_.master.peak, kCyan, kTeal);

    Rect mMuteBtn{masterCard.x + 12.0f, masterCard.y + 72.0f, 58.0f, 26.0f};
    g.FillRoundRect(mMuteBtn, 7.0f, snap_.master.muted ? kCrimson.WithAlpha(0.22f)
                    : (hoverId_ == "master_mute" ? kBgBtnHover : kBgCard));
    g.DrawRoundRect(mMuteBtn, 7.0f, snap_.master.muted ? kCrimson : kBorder, 1.0f);
    g.DrawText(snap_.master.muted ? Tr(L"Aç", L"Unmute") : Tr(L"Sustur", L"Mute"), mMuteBtn,
               snap_.master.muted ? kCrimson : kTextMuted, 10.5f, Weight::SemiBold, Align::Center, VAlign::Center);
    AddHit(recordHits, "master_mute", mMuteBtn, -1, snap_.master.available);

    Rect mSlider{mMuteBtn.Right() + 10.0f, masterCard.y + 74.0f, masterCard.Right() - mMuteBtn.Right() - 22.0f, 22.0f};
    DrawSlider(g, mSlider, snap_.master.volume, snap_.master.muted ? kTextDim : kCyan,
               hoverId_ == "master_slider" || dragId_ == "master_slider");
    AddHit(recordHits, "master_slider", mSlider, -1, snap_.master.available);
}

void MainWindow::PaintMixerArea(Graphics& g, Rect area, bool recordHits) {
    Rect inner = area.Inset(20.0f, 16.0f);
    tourMixerRc_ = inner;

    // Header row
    std::wstring hdr = Tr(L"UYGULAMA SES MİKSERİ", L"PER-APP AUDIO MIXER");
    std::wstring countTxt = std::to_wstring(snap_.sessions.size()) +
                            Tr(L" aktif oturum", L" active session(s)");
    g.DrawText(hdr, {inner.x, inner.y, 260.0f, 22.0f}, kText, 15.5f, Weight::Bold);
    g.DrawText(countTxt, {inner.x, inner.y + 23.0f, 220.0f, 16.0f}, kTextDim, 10.8f, Weight::Regular);

    // Role legend pills (top right)
    std::wstring leg = Tr(L"Rol:  ÖNCELİK (tetikler)  ·  KISILIR (müzik)  ·  NORMAL",
                          L"Role:  PRIORITY (triggers duck)  ·  DUCK (media)  ·  NORMAL");
    g.DrawText(leg, {inner.x + 210.0f, inner.y + 4.0f, inner.w - 210.0f, 18.0f},
               kTextDim, 10.2f, Weight::Regular, Align::Right, VAlign::Center);

    if (ducker_.IsDuckingActive()) {
        std::wstring banner = Tr(L"Otomatik kısma aktif — medya sesleri yumuşakça kısıldı (",
                                 L"Auto-ducking active — media smoothly lowered (") +
                              PctText(ducker_.CurrentGain()) + L")";
        float bw = Engine::Get().MeasureTextWidth(banner, 10.2f, Weight::SemiBold) + 22.0f;
        Rect bRc{inner.Right() - bw, inner.y + 23.0f, bw, 20.0f};
        g.FillRoundRect(bRc, 10.0f, kAmber.WithAlpha(0.16f));
        g.DrawRoundRect(bRc, 10.0f, kAmber.WithAlpha(0.55f), 1.0f);
        g.DrawText(banner, bRc, kAmber, 10.0f, Weight::SemiBold, Align::Center, VAlign::Center);
    }

    Rect clipRc{inner.x, inner.y + 50.0f, inner.w, std::max(60.0f, inner.Bottom() - (inner.y + 50.0f))};
    listViewport_ = clipRc;

    if (snap_.sessions.empty()) {
        g.FillRoundRect(clipRc, 14.0f, kBgSurface);
        g.DrawRoundRect(clipRc, 14.0f, kBorder, 1.0f);
        DrawWaveMark(g, clipRc.Cx(), clipRc.Cy() - 26.0f, 36.0f);
        g.DrawText(Tr(L"Şu anda aktif ses oturumu yok", L"No active audio sessions right now"),
                   {clipRc.x + 24.0f, clipRc.Cy() + 10.0f, clipRc.w - 48.0f, 24.0f},
                   kText, 15.0f, Weight::SemiBold, Align::Center, VAlign::Center);
        g.DrawText(Tr(L"Herhangi bir uygulamada (Spotify, Discord, tarayıcı, oyun) ses çalmaya başladığında\nburada anında canlı seviye çubuğuyla birlikte görünecektir.",
                      L"Start playing audio in any app (Spotify, Discord, browser, game) and it will\nappear here automatically with live meters and per-app controls."),
                   {clipRc.x + 48.0f, clipRc.Cy() + 38.0f, clipRc.w - 96.0f, 44.0f},
                   kTextMuted, 12.2f, Weight::Regular, Align::Center, VAlign::Top, false, true, false);
        return;
    }

    const float cardH = 92.0f;
    const float gap = 10.0f;
    float contentH = (float)snap_.sessions.size() * (cardH + gap) - gap;
    maxScroll_ = std::max(0.0f, contentH - clipRc.h + 8.0f);
    scrollY_ = std::max(0.0f, std::min(scrollY_, maxScroll_));

    g.PushClip(clipRc);
    float y = clipRc.y - scrollY_;
    for (size_t i = 0; i < snap_.sessions.size(); ++i) {
        const auto& s = snap_.sessions[i];
        Rect card{clipRc.x, y, clipRc.w - (maxScroll_ > 0 ? 10.0f : 0.0f), cardH};
        y += cardH + gap;
        if (card.Bottom() < clipRc.y - 4.0f || card.y > clipRc.Bottom() + 4.0f) continue;

        AppRole role = RoleForApp(s.appKey);
        Color rc = RoleColor(role);
        bool remembered = IsRemembered(s.appKey);
        bool isDucked = (role == AppRole::Duckable && ducker_.IsDuckingActive());
        bool cardHov = (hoverId_.rfind("app_", 0) == 0 && hoverIndex_ == (int)i);

        g.FillRoundRect(card, 12.0f, cardHov ? kBgCardHover : kBgCard);
        g.DrawRoundRect(card, 12.0f, isDucked ? kAmber.WithAlpha(0.55f)
                        : (role == AppRole::Priority && s.peak >= cfg_.voiceThreshold ? kCyan.WithAlpha(0.60f) : kBorder), 1.0f);

        // App icon
        Rect icoRc{card.x + 14.0f, card.y + 16.0f, 40.0f, 40.0f};
        g.FillRoundRect(icoRc, 10.0f, kBgSurface);
        g.DrawRoundRect(icoRc, 10.0f, kBorder, 1.0f);
        auto it = iconCache_.find(s.exePath);
        if (it != iconCache_.end() && it->second && it->second->Valid()) {
            g.DrawImage(*it->second, icoRc.Inset(5.0f));
        } else {
            std::wstring mono = s.displayName.empty() ? L"A" : s.displayName.substr(0, 2);
            for (auto& ch : mono) ch = (wchar_t)towupper(ch);
            g.DrawText(mono, icoRc, role == AppRole::Normal ? kCyan : rc, 13.5f, Weight::Bold, Align::Center, VAlign::Center, true);
        }

        // Top row right controls: [Role Pill] [Pin Volume] [Mute]
        float rx = card.Right() - 12.0f;
        float topY = card.y + 14.0f;

        // Mute button
        Rect muteRc{rx - 66.0f, topY, 66.0f, 26.0f};
        bool mHov = (hoverId_ == "app_mute" && hoverIndex_ == (int)i);
        g.FillRoundRect(muteRc, 7.0f, s.muted ? kCrimson.WithAlpha(0.22f) : (mHov ? kBgBtnHover : kBgBtn));
        g.DrawRoundRect(muteRc, 7.0f, s.muted ? kCrimson : kBorder, 1.0f);
        g.DrawText(s.muted ? Tr(L"Sessiz", L"Muted") : Tr(L"Sustur", L"Mute"), muteRc,
                   s.muted ? kCrimson : kTextMuted, 10.6f, Weight::SemiBold, Align::Center, VAlign::Center);
        AddHit(recordHits, "app_mute", IntersectRectF(muteRc, clipRc), (int)i, true, s.appKey);
        rx = muteRc.x - 7.0f;

        // Remember Pin button
        std::wstring pinLbl = remembered ? Tr(L"Kayıtlı", L"Pinned") : Tr(L"Hatırla", L"Pin Vol");
        float pinW = 68.0f;
        Rect pinRc{rx - pinW, topY, pinW, 26.0f};
        bool pHov = (hoverId_ == "app_pin" && hoverIndex_ == (int)i);
        g.FillRoundRect(pinRc, 7.0f, remembered ? kTeal.WithAlpha(0.18f) : (pHov ? kBgBtnHover : kBgBtn));
        g.DrawRoundRect(pinRc, 7.0f, remembered ? kTeal.WithAlpha(0.60f) : kBorder, 1.0f);
        g.DrawText(pinLbl, pinRc, remembered ? kTeal : kTextDim, 10.4f, Weight::SemiBold, Align::Center, VAlign::Center);
        AddHit(recordHits, "app_pin", IntersectRectF(pinRc, clipRc), (int)i, true, s.appKey);
        rx = pinRc.x - 7.0f;

        // Role cycle pill (NORMAL -> PRIORITY -> DUCK)
        std::wstring rLbl = RoleLabel(role, lang_);
        float rW = 86.0f;
        Rect roleRc{rx - rW, topY, rW, 26.0f};
        bool rHov = (hoverId_ == "app_role" && hoverIndex_ == (int)i);
        g.FillRoundRect(roleRc, 13.0f, role == AppRole::Normal ? (rHov ? kBgBtnHover : kBgBtn) : rc.WithAlpha(rHov ? 0.28f : 0.18f));
        g.DrawRoundRect(roleRc, 13.0f, role == AppRole::Normal ? kBorder : rc.WithAlpha(0.65f), 1.0f);
        g.DrawText(rLbl, roleRc, role == AppRole::Normal ? kTextMuted : rc, 9.6f, Weight::Bold, Align::Center, VAlign::Center, true);
        AddHit(recordHits, "app_role", IntersectRectF(roleRc, clipRc), (int)i, true, s.appKey);

        // App name + exe subtitle
        float tx = icoRc.Right() + 12.0f;
        float tw = std::max(80.0f, roleRc.x - tx - 10.0f);
        g.DrawText(s.displayName, {tx, card.y + 12.0f, tw, 21.0f}, kText, 14.0f, Weight::SemiBold);
        std::wstring sub = s.exeName + (s.active ? Tr(L"  ·  Ses çalıyor", L"  ·  Playing") : Tr(L"  ·  Beklemede", L"  ·  Idle"));
        if (isDucked) sub += Tr(L"  ·  Kısıldı", L"  ·  Ducked");
        g.DrawText(sub, {tx, card.y + 33.0f, tw, 16.0f}, isDucked ? kAmber : kTextDim, 10.4f, Weight::Regular,
                   Align::Left, VAlign::Center, true);

        // Bottom row: Volume slider + live percentage + live peak meter
        float botY = card.y + 58.0f;
        float pctW = 46.0f;
        float meterW = std::min(180.0f, card.w * 0.24f);
        Rect sliderRc{tx, botY, std::max(100.0f, card.Right() - tx - pctW - meterW - 34.0f), 22.0f};
        Color sCol = s.muted ? kTextDim : (isDucked ? kAmber : (role == AppRole::Priority ? kCyan : kTeal));
        bool sHov = (hoverId_ == "app_slider" && hoverIndex_ == (int)i) || (dragId_ == "app_slider" && dragAppKey_ == s.appKey);
        DrawSlider(g, sliderRc, s.volume, sCol, sHov);
        AddHit(recordHits, "app_slider", IntersectRectF(sliderRc, clipRc), (int)i, true, s.appKey);

        g.DrawText(PctText(s.volume), {sliderRc.Right() + 8.0f, botY, pctW, 22.0f},
                   s.muted ? kTextDim : kText, 11.4f, Weight::Bold, Align::Right, VAlign::Center, true);

        Rect meterRc{card.Right() - 14.0f - meterW, botY + 7.0f, meterW, 8.0f};
        DrawMeterBar(g, meterRc, s.muted ? 0.0f : s.peak,
                     role == AppRole::Priority ? kCyan : kTeal,
                     role == AppRole::Duckable ? kAmber : kEmerald);
    }
    g.PopClip();

    if (maxScroll_ > 0.0f) {
        float ratio = clipRc.h / (clipRc.h + maxScroll_);
        float thumbH = std::max(28.0f, clipRc.h * ratio);
        float thumbY = clipRc.y + (scrollY_ / maxScroll_) * (clipRc.h - thumbH);
        g.FillRoundRect({clipRc.Right() - 5.0f, thumbY, 4.0f, thumbH}, 2.0f, kBorderHi);
    }
}

void MainWindow::PaintToast(Graphics& g, float w, float h) {
    if (toastText_.empty()) return;
    if (Handle() && GetTickCount64() > toastUntilTick_) return;
    float tw = std::min(w - 60.0f, Engine::Get().MeasureTextWidth(toastText_, 12.0f, Weight::SemiBold) + 42.0f);
    Rect rc{(w - tw) * 0.5f, h - 52.0f, tw, 34.0f};
    g.FillRoundRect(rc, 10.0f, Color::FromHex(0x131A26, 0.96f));
    g.DrawRoundRect(rc, 10.0f, toastColor_.WithAlpha(0.75f), 1.2f);
    g.FillCircle(rc.x + 15.0f, rc.Cy(), 4.2f, toastColor_);
    g.DrawText(toastText_, {rc.x + 26.0f, rc.y, rc.w - 34.0f, rc.h}, kText, 11.8f, Weight::SemiBold, Align::Left, VAlign::Center);
}

void MainWindow::PaintQuickTour(Graphics& g, float w, float h, bool recordHits) {
    g.FillRect({0, 0, w, h}, Color(0.02f, 0.04f, 0.07f, 0.72f));

    Rect spot{};
    const wchar_t* title = L"";
    const wchar_t* body = L"";
    switch (tourStep_) {
        case 0:
            spot = tourMicRc_.w > 10 ? tourMicRc_ : Rect{14, 60, 238, 188};
            title = Tr(L"1 / 4  ·  Mikrofon Nöbetçisi & Global Kısayol", L"1 / 4  ·  Mic Sentinel & Global Hotkey");
            body = Tr(L"Mikrofonunuzun açık mı kapalı mı olduğunu yüzen göstergeyle her ekranda görün. Ctrl+Alt+M (veya seçtiğiniz kısayol) ile oyun veya toplantı ortasında anında mikrofonu susturun.",
                      L"Always know if your mic is LIVE or MUTED with the floating pill. Press Ctrl+Alt+M (or your chosen preset) from any full-screen app or game to hard-mute instantly.");
            break;
        case 1:
            spot = tourDuckRc_.w > 10 ? tourDuckRc_ : Rect{14, 260, 238, 170};
            title = Tr(L"2 / 4  ·  Akıllı Otomatik Ses Kısma (Auto-Ducker)", L"2 / 4  ·  Smart Auto-Ducking");
            body = Tr(L"Discord, Teams veya Zoom'da biri konuştuğunda Spotify ve tarayıcı müziği yumuşakça kısılır, konuşma bitince otomatik geri yükselir. Kısma oranını kaydırıcıyla ayarlayın.",
                      L"When Discord, Teams, or Zoom plays voice audio, Spotify and browser media smoothly duck down and automatically fade back up once the conversation pauses.");
            break;
        case 2:
            spot = tourMixerRc_.w > 10 ? tourMixerRc_ : Rect{286, 62, w - 306, h - 80};
            title = Tr(L"3 / 4  ·  Uygulama Bazlı Mikser & Ses Hafızası", L"3 / 4  ·  Per-App Mixer & Remembered Profiles");
            body = Tr(L"Her uygulamanın rolünü (ÖNCELİK / KISILIR / NORMAL) tek tıkla değiştirin, canlı seviye çubuklarını izleyin ve 'Hatırla' ile sevdiğiniz ses seviyesini kalıcı yapın.",
                      L"Cycle any app's role (PRIORITY / DUCK / NORMAL) in one click, watch live WASAPI peak meters, and click 'Pin Vol' so ECHO remembers your preferred level next launch.");
            break;
        default:
            spot = tourScaleRc_.w > 10 ? tourScaleRc_ : Rect{w - 260, 10, 90, 26};
            title = Tr(L"4 / 4  ·  Sistem Tepsisi, TR/EN ve Ölçekleme", L"4 / 4  ·  System Tray, TR/EN & UI Scale");
            body = Tr(L"Pencereyi kapattığınızda ECHO sistem tepsisinde sessizce çalışmaya devam eder. Üst çubuktan TR/EN dil ve %80–%130 ölçek ayarını dilediğiniz zaman değiştirebilirsiniz.",
                      L"Closing the window minimizes ECHO quietly to the System Tray so Auto-Ducking and your mic hotkey stay active. Use Quit or the tray menu to restore all volumes and exit.");
            break;
    }

    g.DrawRoundRect(spot, 12.0f, kCyan, 2.0f);

    float cw = 468.0f, ch = 188.0f;
    Rect card{(w - cw) * 0.5f, (h - ch) * 0.5f, cw, ch};
    g.FillRoundRect(card, 14.0f, kBgSurface);
    g.FillRect({card.x, card.y, card.w, 3.0f}, kCyan);
    g.DrawRoundRect(card, 14.0f, kCyan.WithAlpha(0.65f), 1.2f);

    g.DrawText(title, {card.x + 22.0f, card.y + 18.0f, card.w - 44.0f, 24.0f}, kCyan, 14.5f, Weight::Bold);
    g.DrawText(body, {card.x + 22.0f, card.y + 50.0f, card.w - 44.0f, 78.0f}, kText, 12.4f, Weight::Regular,
               Align::Left, VAlign::Top, false, true, false);

    Rect nextRc{card.Right() - 122.0f, card.Bottom() - 48.0f, 100.0f, 32.0f};
    Rect skipRc{nextRc.x - 94.0f, card.Bottom() - 48.0f, 84.0f, 32.0f};
    g.FillRoundRect(nextRc, 8.0f, hoverId_ == "tour_next" ? kTeal : kCyan);
    g.DrawText(tourStep_ < 3 ? Tr(L"İleri →", L"Next →") : Tr(L"Başla", L"Finish"),
               nextRc, kBgRoot, 12.2f, Weight::Bold, Align::Center, VAlign::Center);
    AddHit(recordHits, "tour_next", nextRc);

    g.FillRoundRect(skipRc, 8.0f, hoverId_ == "tour_skip" ? kBgBtnHover : kBgBtn);
    g.DrawRoundRect(skipRc, 8.0f, kBorder, 1.0f);
    g.DrawText(Tr(L"Atla", L"Skip"), skipRc, kTextMuted, 12.0f, Weight::Medium, Align::Center, VAlign::Center);
    AddHit(recordHits, "tour_skip", skipRc);
}

void MainWindow::HandleDragAt(float x) {
    if (dragId_.empty() || dragSliderRc_.w <= 1.0f) return;
    float norm = Clamp01((x - dragSliderRc_.x) / dragSliderRc_.w);
    if (dragId_ == "duck_slider") {
        cfg_.duckLevel = 0.10f + norm * 0.60f;
        Invalidate();
    } else if (dragId_ == "master_slider") {
        snap_.master.volume = norm;
        audio_.SetMasterVolume(norm);
        Invalidate();
    } else if (dragId_ == "app_slider") {
        AudioSessionInfo* s = FindSession(dragAppKey_);
        if (!s) return;
        AppRole role = RoleForApp(s->appKey);
        s->volume = norm;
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
    if (!dragId_.empty()) {
        HandleDragAt(x);
        return;
    }
    const HitItem* h = HitAt(x, y);
    std::string nid = (h && h->enabled) ? h->id : "";
    int nidx = (h && h->enabled) ? h->index : -1;
    if (nid != hoverId_ || nidx != hoverIndex_) {
        hoverId_ = nid;
        hoverIndex_ = nidx;
        SetCursorHand(!hoverId_.empty());
        Invalidate();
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
        Invalidate();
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
            dragSliderRc_ = h->rc;
            HandleDragAt(x);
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
        HandleDragAt(x);
        if (dragId_ == "duck_slider" || dragId_ == "app_slider") SaveConfig(cfg_);
        dragId_.clear();
        dragAppKey_.clear();
        return;
    }
    std::string pid = pressedId_;
    std::wstring pkey = pressedAppKey_;
    pressedId_.clear();
    pressedAppKey_.clear();
    if (pid.empty()) return;
    const HitItem* h = HitAt(x, y);
    if (h && h->enabled && h->id == pid && h->appKey == pkey) {
        TriggerAction(pid, pkey, x);
    }
}

void MainWindow::OnMouseWheel(float x, float y, float delta) {
    if (tourStep_ >= 0) return;
    if (listViewport_.Contains(x, y) && maxScroll_ > 0.0f) {
        scrollY_ = std::max(0.0f, std::min(maxScroll_, scrollY_ - delta * 48.0f));
        hoverId_.clear();
        hoverIndex_ = -1;
        Invalidate();
    }
}

void MainWindow::OnKeyDown(UINT vk) {
    if (tourStep_ >= 0) {
        if (vk == VK_ESCAPE) FinishQuickTour();
        else if (vk == VK_LEFT && tourStep_ > 0) { --tourStep_; Invalidate(); }
        else if (vk == VK_RETURN || vk == VK_SPACE || vk == VK_RIGHT) {
            if (tourStep_ < 3) { ++tourStep_; Invalidate(); }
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
            toastText_.clear();
            Invalidate();
        }
    }
}

void MainWindow::OnResize(float, float) {
    scrollY_ = std::max(0.0f, std::min(scrollY_, maxScroll_));
}

bool MainWindow::OnCustomMessage(UINT msg, WPARAM wp, LPARAM lp, LRESULT& out) {
    if (msg == WM_HOTKEY && (int)wp == kHotkeyMic) {
        TriggerAction("mic_mute", L"", 0);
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

void MainWindow::TriggerAction(const std::string& id, const std::wstring& appKey, float) {
    if (id == "win_close") {
        if (OnCloseRequested()) Close();
        return;
    }
    if (id == "app_quit") { RestoreDuckingAndExit(); return; }
    if (id == "win_min") { ShowWindow(Handle(), SW_MINIMIZE); return; }
    if (id == "win_max") { ShowWindow(Handle(), IsZoomed(Handle()) ? SW_RESTORE : SW_MAXIMIZE); return; }
    if (id == "tour") { StartQuickTour(); return; }
    if (id == "tour_skip") { FinishQuickTour(); return; }
    if (id == "tour_next") {
        if (tourStep_ < 3) { ++tourStep_; Invalidate(); }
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
                     newMuted ? kCrimson : kEmerald);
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
        SetToast(hotkeyOk_ ? (std::wstring(Tr(L"Mikrofon kısayolu: ", L"Mic hotkey set to: ")) + lbl)
                           : (std::wstring(Tr(L"Kısayol başka uygulama tarafından kullanılıyor: ", L"Hotkey already in use: ")) + lbl),
                 hotkeyOk_ ? kCyan : kAmber);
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
        Invalidate();
        return;
    }
    if (id == "toggle_duck") {
        cfg_.duckEnabled = !cfg_.duckEnabled;
        SaveConfig(cfg_);
        if (!cfg_.duckEnabled) {
            auto restores = ducker_.BuildRestoreAll();
            for (const auto& cmd : restores) audio_.SetAppVolume(cmd.appKey, cmd.newVolume);
        }
        SetToast(cfg_.duckEnabled ? Tr(L"Otomatik kısma etkinleştirildi.", L"Auto-Ducking enabled.")
                                  : Tr(L"Otomatik kısma kapatıldı; sesler geri yüklendi.", L"Auto-Ducking disabled; volumes restored."),
                 cfg_.duckEnabled ? kTeal : kTextMuted);
        Invalidate();
        return;
    }
    if (id == "toggle_remember") {
        cfg_.rememberEnabled = !cfg_.rememberEnabled;
        SaveConfig(cfg_);
        Invalidate();
        return;
    }
    if (id == "master_mute") {
        if (audio_.ToggleMasterMute()) {
            snap_.master.muted = !snap_.master.muted;
            Invalidate();
        }
        return;
    }

    // Per-app strip actions (resolved by stable appKey)
    AudioSessionInfo* s = FindSession(appKey);
    if (!s) return;

    if (id == "app_mute") {
        bool next = !s->muted;
        if (audio_.SetAppMute(s->appKey, next)) {
            s->muted = next;
            Invalidate();
        }
    } else if (id == "app_role") {
        AppProfile& ap = cfg_.apps[s->appKey];
        if (ap.role == AppRole::Normal) ap.role = AppRole::Priority;
        else if (ap.role == AppRole::Priority) ap.role = AppRole::Duckable;
        else ap.role = AppRole::Normal;
        SaveConfig(cfg_);
        SetToast(s->displayName + L" → " + RoleLabel(ap.role, lang_), RoleColor(ap.role));
        Invalidate();
    } else if (id == "app_pin") {
        AppProfile& ap = cfg_.apps[s->appKey];
        ap.rememberVolume = !ap.rememberVolume;
        float baseVol = ducker_.BaseVolumeFor(s->appKey, s->volume);
        ap.targetVolume = baseVol;
        SaveConfig(cfg_);
        SetToast(ap.rememberVolume
                     ? (s->displayName + Tr(L" ses seviyesi kaydedildi (", L" volume pinned (") + PctText(baseVol) + L")")
                     : (s->displayName + Tr(L" ses hafızası kaldırıldı.", L" volume pin removed.")),
                 ap.rememberVolume ? kTeal : kTextMuted);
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
    demo.cfg_.apps[L"discord.exe"] = {AppRole::Priority, true, 0.92f};
    demo.cfg_.apps[L"spotify.exe"] = {AppRole::Duckable, true, 0.72f};
    demo.cfg_.apps[L"chrome.exe"]  = {AppRole::Duckable, false, 0.80f};
    demo.cfg_.apps[L"valorant.exe"] = {AppRole::Normal, true, 0.65f};

    demo.snap_.mic = {true, L"HyperX QuadCast S (USB Audio)", 0.88f, 0.54f, false};
    demo.snap_.master = {true, L"Realtek HD Audio Speakers", 0.74f, 0.62f, false};

    AudioSessionInfo s1;
    s1.appKey = L"discord.exe"; s1.displayName = L"Discord Voice"; s1.exeName = L"Discord.exe";
    s1.volume = 0.92f; s1.peak = 0.74f; s1.active = true;

    AudioSessionInfo s2;
    s2.appKey = L"spotify.exe"; s2.displayName = L"Spotify"; s2.exeName = L"Spotify.exe";
    s2.volume = 0.18f; s2.peak = 0.28f; s2.active = true;

    AudioSessionInfo s3;
    s3.appKey = L"chrome.exe"; s3.displayName = L"Google Chrome"; s3.exeName = L"chrome.exe";
    s3.volume = 0.20f; s3.peak = 0.16f; s3.active = true;

    AudioSessionInfo s4;
    s4.appKey = L"valorant.exe"; s4.displayName = L"VALORANT"; s4.exeName = L"VALORANT.exe";
    s4.volume = 0.65f; s4.peak = 0.42f; s4.active = true;

    demo.snap_.sessions = {s1, s2, s3, s4};

    // Advance ducker so it displays real live "DUCKING" state!
    std::vector<SessionDuckInput> in = {
        {L"discord.exe", AppRole::Priority, 0.92f, 0.74f, false},
        {L"spotify.exe", AppRole::Duckable, 0.72f, 0.28f, false},
        {L"chrome.exe",  AppRole::Duckable, 0.80f, 0.16f, false}
    };
    for (int i = 0; i < 8; ++i) demo.ducker_.Step(in, true, 0.25f, 0.025f, 0.065f);
    demo.tourStep_ = -1;

    return Graphics::RenderToPng(outPngPath, 1120, 680, [&](Graphics& g, float w, float h) {
        demo.PaintScene(g, w, h, false);
    });
}

}} // namespace echo::ui
