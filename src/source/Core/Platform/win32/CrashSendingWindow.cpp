#include "Core/Platform/win32/CrashSendingWindow.h"

#include <windows.h>

namespace Core::Platform::CrashReport::SendingWindow
{
namespace
{

constexpr wchar_t kClassName[] = L"MuSkynetCrashSending";
constexpr wchar_t kTitle[] = L"MU Skynet";
constexpr wchar_t kText[] = L"Отправляем отчёт разработчикам…\nSending the report to the developers…";
constexpr int kWidth = 420;
constexpr int kHeight = 120;
constexpr int kMargin = 16;
constexpr int kTextControlId = 1;

// IDC_WAIT is a TCHAR resource name (the game builds with UNICODE, the test probe without), so
// the TCHAR form of LoadCursor.
HCURSOR WaitCursor()
{
    return LoadCursor(nullptr, IDC_WAIT);
}

// Not closable: the upload ends on its own within its timeout.
LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_CLOSE)
        return 0;
    return DefWindowProcW(window, message, wParam, lParam);
}

bool RegisterWindowClass(HINSTANCE instance)
{
    WNDCLASSEXW windowClass = {};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WindowProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = WaitCursor();
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    windowClass.lpszClassName = kClassName;
    return RegisterClassExW(&windowClass) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

HFONT CreateMessageFont()
{
    NONCLIENTMETRICSW metrics = {};
    metrics.cbSize = sizeof(metrics);
    if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0))
        return nullptr;
    return CreateFontIndirectW(&metrics.lfMessageFont);
}

// Centred on the primary screen's work area, above other windows.
HWND CreateSendingWindow(HINSTANCE instance, HFONT font)
{
    RECT workArea = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    const int left = workArea.left + (workArea.right - workArea.left - kWidth) / 2;
    const int top = workArea.top + (workArea.bottom - workArea.top - kHeight) / 2;
    HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_DLGMODALFRAME, kClassName, kTitle, WS_POPUP | WS_CAPTION,
                                  left, top, kWidth, kHeight, nullptr, nullptr, instance, nullptr);
    if (window == nullptr)
        return nullptr;
    RECT client = {};
    GetClientRect(window, &client);
    HWND text = CreateWindowExW(0, L"STATIC", kText, WS_CHILD | WS_VISIBLE | SS_CENTER, kMargin, kMargin,
                                client.right - 2 * kMargin, client.bottom - 2 * kMargin, window,
                                reinterpret_cast<HMENU>(static_cast<INT_PTR>(kTextControlId)), instance, nullptr);
    if (text != nullptr && font != nullptr)
        SendMessageW(text, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    ShowWindow(window, SW_SHOWNORMAL);
    UpdateWindow(window);
    SetForegroundWindow(window);
    SetCursor(WaitCursor());
    return window;
}

DWORD WINAPI RunJob(LPVOID parameter)
{
    (*static_cast<const std::function<void()>*>(parameter))();
    return 0;
}

// Keeps the window painted and moving while the worker runs.
void PumpUntilDone(HANDLE worker)
{
    for (;;)
    {
        const DWORD woke = MsgWaitForMultipleObjects(1, &worker, FALSE, INFINITE, QS_ALLINPUT);
        if (woke != WAIT_OBJECT_0 + 1)
            return;
        MSG message = {};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
}

} // namespace

void RunWhileShown(const std::function<void()>& job)
{
    HINSTANCE instance = GetModuleHandleW(nullptr);
    HFONT font = CreateMessageFont();
    HWND window = RegisterWindowClass(instance) ? CreateSendingWindow(instance, font) : nullptr;
    HANDLE worker = window != nullptr
                        ? CreateThread(nullptr, 0, RunJob, const_cast<std::function<void()>*>(&job), 0, nullptr)
                        : nullptr;
    if (worker != nullptr)
    {
        PumpUntilDone(worker);
        WaitForSingleObject(worker, INFINITE);
        CloseHandle(worker);
    }
    else
    {
        job();
    }
    if (window != nullptr)
        DestroyWindow(window);
    if (font != nullptr)
        DeleteObject(font);
}

} // namespace Core::Platform::CrashReport::SendingWindow
