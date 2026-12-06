// ECHO — entry point (GUI, single-instance guard, --toggle-mic, --selftest, --render-preview, --help).
#include "core/common.h"
#include "core/config.h"
#include "core/audio_engine.h"
#include "core/selftest.h"
#include "ui/d2d_renderer.h"
#include "ui/main_window.h"
#include <shellapi.h>

namespace {

void WriteCliOut(const std::string& text) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (hOut && hOut != INVALID_HANDLE_VALUE) {
        if (GetConsoleMode(hOut, &mode)) {
            std::wstring w = echo::FromUtf8(text);
            DWORD written = 0;
            WriteConsoleW(hOut, w.c_str(), (DWORD)w.size(), &written, nullptr);
            return;
        }
        DWORD type = GetFileType(hOut);
        if (type == FILE_TYPE_PIPE || type == FILE_TYPE_DISK) {
            DWORD written = 0;
            WriteFile(hOut, text.data(), (DWORD)text.size(), &written, nullptr);
            return;
        }
    }
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        HANDLE hCon = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (hCon != INVALID_HANDLE_VALUE) {
            std::wstring w = echo::FromUtf8(text);
            DWORD written = 0;
            WriteConsoleW(hCon, w.c_str(), (DWORD)w.size(), &written, nullptr);
            CloseHandle(hCon);
        }
        FreeConsole();
    }
}

void PrintUsage() {
    WriteCliOut(
        "ECHO — Native Windows Per-App Audio Mixer, Auto-Ducker & Mic Sentinel\n"
        "Usage:\n"
        "  ECHO.exe                         Open GUI (with Mic Sentinel & System Tray)\n"
        "  ECHO.exe --toggle-mic            Toggle default microphone mute headlessly\n"
        "  ECHO.exe --selftest <dir>        Run automated self-test suite\n"
        "  ECHO.exe --render-preview <png>  Render Direct2D preview screenshot\n");
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int nCmdShow) {
    echo::ui::Engine::Get().EnablePerMonitorDpi();

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc >= 2) {
        std::wstring arg1 = argv[1];
        if (arg1 == L"--selftest") {
            std::wstring outDir = (argc >= 3) ? argv[2] : L".";
            int rc = echo::RunSelfTest(outDir);
            LocalFree(argv);
            echo::ui::Engine::Get().Shutdown();
            return rc;
        }
        if (arg1 == L"--render-preview") {
            bool ok = (argc >= 3) && echo::ui::MainWindow::RenderDemoPreview(argv[2]);
            LocalFree(argv);
            echo::ui::Engine::Get().Shutdown();
            return ok ? 0 : 2;
        }
        if (arg1 == L"--toggle-mic") {
            LocalFree(argv);
            HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            int rc = 1;
            {
                echo::AudioEngine eng;
                bool muted = false;
                if (eng.Init() && eng.ToggleMicMute(&muted)) {
                    WriteCliOut(muted ? "[ECHO] Microphone MUTED\n" : "[ECHO] Microphone LIVE\n");
                    rc = 0;
                } else {
                    WriteCliOut("[ECHO] No default microphone available.\n");
                }
            }
            if (SUCCEEDED(hrCo)) CoUninitialize();
            return rc;
        }
        if (arg1 == L"--help" || arg1 == L"-h" || arg1 == L"/?") {
            PrintUsage();
            LocalFree(argv);
            return 0;
        }
        WriteCliOut("[ECHO] Unknown option: " + echo::ToUtf8(arg1) + "\n");
        PrintUsage();
        LocalFree(argv);
        return 2;
    }
    if (argv) LocalFree(argv);

    // Single-instance guard so tray & hotkeys never collide
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\qu3zel_ECHO_SingleInstance_V1");
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(L"ECHO_FramelessWindow_V1", L"ECHO — Audio Mixer & Mic Sentinel");
        if (existing) {
            ShowWindow(existing, IsIconic(existing) ? SW_RESTORE : SW_SHOW);
            SetForegroundWindow(existing);
        }
        CloseHandle(hMutex);
        return 0;
    }

    if (!echo::ui::Engine::Get().Init()) {
        if (hMutex) CloseHandle(hMutex);
        return 1;
    }

    // Scope MainWindow so all WASAPI/WIC/Direct2D COM objects release BEFORE Engine::Shutdown() / CoUninitialize()!
    {
        echo::ui::MainWindow win;
        if (!win.Create(L"ECHO — Audio Mixer & Mic Sentinel", 1060, 660, nullptr, true, false)) {
            echo::ui::Engine::Get().Shutdown();
            if (hMutex) CloseHandle(hMutex);
            return 1;
        }
        win.Initialize();
        win.Show(nCmdShow);

        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    echo::ui::Engine::Get().Shutdown();
    if (hMutex) CloseHandle(hMutex);
    return 0;
}
