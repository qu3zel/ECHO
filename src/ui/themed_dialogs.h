// ECHO — custom Direct2D Acoustic Studio themed modal dialogs.
#pragma once
#include "d2d_renderer.h"

namespace echo { namespace ui {

enum class DialogTone { Info, Success, Warning, Danger };

void ShowMessageDialog(HWND owner, float uiScale, const std::wstring& title,
                       const std::wstring& message, DialogTone tone = DialogTone::Info,
                       const std::wstring& okLabel = L"OK");

}} // namespace echo::ui
