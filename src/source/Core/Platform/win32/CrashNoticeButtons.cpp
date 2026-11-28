#include "Core/Platform/win32/CrashNoticeButtons.h"

#include <cwchar>

namespace Core::Platform::CrashReport::Notice::Buttons
{
namespace
{

// MessageBoxW's buttons for MB_YESNOCANCEL, left to right.
constexpr std::array<int, kCount> kButtonIds = {IDYES, IDNO, IDCANCEL};
constexpr wchar_t kDialogClass[] = L"#32770";
constexpr int kClassNameCapacity = 16;
// The room on either side of a label, in dialog units: they follow the dialog's font and so the screen's scale.
constexpr int kLabelPaddingDialogUnits = 5;
// When the dialog can't say what a dialog unit is.
constexpr int kFallbackPaddingPixels = 8;

// The question being shown: the hook has nowhere else to find its labels.
struct Pending
{
    HHOOK hook = nullptr;
    const Labels* labels = nullptr;
};

Pending s_pending;

void Unhook()
{
    if (s_pending.hook != nullptr)
        UnhookWindowsHookEx(s_pending.hook);
    s_pending = Pending();
}

bool IsQuestionBox(HWND window)
{
    wchar_t className[kClassNameCapacity] = {};
    if (GetClassNameW(window, className, kClassNameCapacity) == 0 || std::wcscmp(className, kDialogClass) != 0)
        return false;
    for (const int id : kButtonIds)
    {
        if (GetDlgItem(window, id) == nullptr)
            return false;
    }
    return true;
}

Box BoxIn(HWND dialog, HWND control)
{
    RECT rect = {};
    GetWindowRect(control, &rect);
    MapWindowPoints(nullptr, dialog, reinterpret_cast<POINT*>(&rect), 2);
    return {rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top};
}

int LabelWidth(HWND button, const std::wstring& label)
{
    HDC context = GetDC(button);
    if (context == nullptr)
        return 0;
    const auto font = reinterpret_cast<HFONT>(SendMessageW(button, WM_GETFONT, 0, 0));
    HGDIOBJ previous = font != nullptr ? SelectObject(context, font) : nullptr;
    SIZE size = {};
    GetTextExtentPoint32W(context, label.c_str(), static_cast<int>(label.size()), &size);
    if (previous != nullptr)
        SelectObject(context, previous);
    ReleaseDC(button, context);
    return size.cx;
}

int LabelPadding(HWND dialog)
{
    RECT padding = {0, 0, kLabelPaddingDialogUnits, 0};
    return MapDialogRect(dialog, &padding) ? padding.right : kFallbackPaddingPixels;
}

// Wider by `grow`, still centred where it was.
void Widen(HWND dialog, int grow)
{
    RECT rect = {};
    GetWindowRect(dialog, &rect);
    SetWindowPos(dialog, nullptr, rect.left - grow / 2, rect.top, rect.right - rect.left + grow, rect.bottom - rect.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

void Relabel(HWND dialog, const Labels& labels)
{
    std::array<HWND, kCount> buttons = {};
    std::array<Box, kCount> boxes = {};
    std::array<int, kCount> widths = {};
    for (std::size_t i = 0; i < kCount; ++i)
    {
        buttons[i] = GetDlgItem(dialog, kButtonIds[i]);
        SetWindowTextW(buttons[i], labels[i].c_str());
        boxes[i] = BoxIn(dialog, buttons[i]);
        widths[i] = LabelWidth(buttons[i], labels[i]);
    }
    RECT client = {};
    GetClientRect(dialog, &client);
    const Layout layout = Fit(boxes, widths, LabelPadding(dialog), client.right - client.left);
    if (layout.grow > 0)
        Widen(dialog, layout.grow);
    for (std::size_t i = 0; i < kCount; ++i)
    {
        const Box& box = layout.buttons[i];
        SetWindowPos(buttons[i], nullptr, box.left, box.top, box.width, box.height, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

// The box's controls exist when it is about to be activated, before it shows. Once it is found the hook goes.
LRESULT CALLBACK OnWindowEvent(int code, WPARAM wParam, LPARAM lParam)
{
    if (code == HCBT_ACTIVATE && s_pending.labels != nullptr)
    {
        const auto window = reinterpret_cast<HWND>(wParam);
        if (IsQuestionBox(window))
        {
            const Labels& labels = *s_pending.labels;
            Unhook();
            Relabel(window, labels);
        }
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

int NotNegative(int value)
{
    return value > 0 ? value : 0;
}

int Gap(const Box& left, const Box& right)
{
    return NotNegative(right.left - (left.left + left.width));
}

// Each button at least as wide as its label and the padding on either side; true when one had to grow.
bool WidenForLabels(std::array<Box, kCount>& buttons, const std::array<int, kCount>& labelWidths, int padding)
{
    bool widened = false;
    for (std::size_t i = 0; i < kCount; ++i)
    {
        const int needed = labelWidths[i] + 2 * padding;
        if (needed > buttons[i].width)
        {
            buttons[i].width = needed;
            widened = true;
        }
    }
    return widened;
}

// The row of `buttons` with the gaps between the `original` ones.
int RowWidth(const std::array<Box, kCount>& buttons, const std::array<Box, kCount>& original)
{
    int width = buttons[0].width;
    for (std::size_t i = 1; i < kCount; ++i)
        width += Gap(original[i - 1], original[i]) + buttons[i].width;
    return width;
}

void PlaceRow(std::array<Box, kCount>& buttons, const std::array<Box, kCount>& original, int left)
{
    buttons[0].left = left;
    for (std::size_t i = 1; i < kCount; ++i)
        buttons[i].left = buttons[i - 1].left + buttons[i - 1].width + Gap(original[i - 1], original[i]);
}

} // namespace

Layout Fit(const std::array<Box, kCount>& buttons, const std::array<int, kCount>& labelWidths, int padding,
           int clientWidth)
{
    Layout layout{buttons, 0};
    if (!WidenForLabels(layout.buttons, labelWidths, padding))
        return layout;
    const Box& last = buttons[kCount - 1];
    const int rightMargin = NotNegative(clientWidth - (last.left + last.width));
    const int leftMargin = NotNegative(buttons[0].left);
    const int margin = leftMargin < rightMargin ? leftMargin : rightMargin;
    int left = clientWidth - rightMargin - RowWidth(layout.buttons, buttons);
    if (left < margin)
    {
        layout.grow = margin - left;
        left = margin;
    }
    PlaceRow(layout.buttons, buttons, left);
    return layout;
}

int Ask(const std::wstring& text, const wchar_t* title, UINT style, const Labels& labels)
{
    s_pending.labels = &labels;
    s_pending.hook = SetWindowsHookExW(WH_CBT, OnWindowEvent, nullptr, GetCurrentThreadId());
    if (s_pending.hook == nullptr)
        s_pending = Pending();
    const int pressed = MessageBoxW(nullptr, text.c_str(), title, style);
    Unhook();
    return pressed;
}

} // namespace Core::Platform::CrashReport::Notice::Buttons
