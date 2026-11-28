#pragma once

#include <array>
#include <cstddef>
#include <string>

#include <windows.h>

// The crash dialog's question (CrashNotice.cpp) is a MessageBoxW with Yes, No and Cancel. Windows labels those in
// its own language, which need not be the game's, so the dialog labels them itself ("Send", "Open folder",
// "Close") and widens them, and the window when needed, so each label fits.
namespace Core::Platform::CrashReport::Notice::Buttons
{

inline constexpr std::size_t kCount = 3;

// Yes, No and Cancel, left to right.
using Labels = std::array<std::wstring, kCount>;

// A button in the window's client area.
struct Box
{
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
};

struct Layout
{
    std::array<Box, kCount> buttons;
    int grow = 0;  // how much wider the window must get for them
};

// buttons as they stand, left to right; labelWidths: each label's width in the button's font; padding: the room
// wanted on either side of a label; clientWidth: the window's client area. A button only grows. When none has
// to, nothing moves. Otherwise the row keeps its right edge and the gaps between the buttons, and the window
// grows when the row would come closer to its left edge than the row's smaller margin.
Layout Fit(const std::array<Box, kCount>& buttons, const std::array<int, kCount>& labelWidths, int padding,
           int clientWidth);

// MessageBoxW(nullptr, text, title, style) for a style with MB_YESNOCANCEL, the buttons labelled `labels`. When
// the labels can't be set (no hook), the box shows Windows' own. Returns what MessageBoxW returns.
int Ask(const std::wstring& text, const wchar_t* title, UINT style, const Labels& labels);

} // namespace Core::Platform::CrashReport::Notice::Buttons
