// Installs the crash reporter (Core/Platform/CrashReport.h) and crashes the way argv[1] names,
// for test_crash_report.py. Exits 0 only when asked to not crash. "notice-self-test" checks the
// crash dialog's choice of language and its button layout instead and exits 1 when one is wrong;
// "notice-hook-test" shows the real question box, on a desktop of its own that is never on screen,
// and checks its buttons (exit 1: wrong, 2: skipped, no such desktop here).
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>
#include <imm.h>

#include "Core/Platform/CrashReport.h"
#include "Core/Platform/win32/CrashNoticeButtons.h"
#include "Core/Platform/win32/CrashNoticeLanguage.h"
#include "Core/Platform/win32/CrashNoticeText.h"

namespace
{

namespace Language = Core::Platform::CrashReport::Notice::Language;
namespace Buttons = Core::Platform::CrashReport::Notice::Buttons;
namespace Text = Core::Platform::CrashReport::Notice::Text;
using Language::Code;

struct PickCase
{
    const wchar_t* config;               // [UI] Locale of config.ini
    std::vector<std::wstring> windows;  // Windows' display languages
    Code expected;
};

const PickCase kPickCases[] = {
    {L"ru", {L"en-US"}, Code::Russian},
    {L"en", {L"ro-MD", L"ru-RU"}, Code::Romanian},  // "en" is what the game ships with: Windows decides
    {L"", {L"fr-FR"}, Code::English},
    {L"", {}, Code::English},
    {L"de", {L"ru-RU"}, Code::German},
    {L"zh-TW", {L"ru-RU"}, Code::ChineseTraditional},
    {L"EN", {L"uk-UA"}, Code::Ukrainian},
    {L"fr", {L"pl-PL"}, Code::Polish},       // no texts in the config's language: Windows decides
    {L"", {L"en-US", L"ru-RU"}, Code::English},  // the first of Windows' languages with texts
    {L"", {L"fr-FR", L"pt-BR"}, Code::Portuguese},
    {L"", {L"es-MX"}, Code::Spanish},
    {L"", {L"es-419"}, Code::Spanish},
    {L"", {L"id-ID"}, Code::Indonesian},
    {L"", {L"ja-JP"}, Code::Japanese},
    {L"", {L"fil-PH"}, Code::Tagalog},
    {L"tl", {}, Code::Tagalog},
    {L"", {L"zh-CN", L"de-DE"}, Code::German},  // simplified Chinese: no texts
    {L"", {L"zh-Hant-TW"}, Code::ChineseTraditional},
    {L"", {L"zh-HK"}, Code::ChineseTraditional},
    {L"", {L"ro"}, Code::Romanian},
    {L"", {L"ro-RO"}, Code::Romanian},
    {L"", {L"RO-md"}, Code::Romanian},
    {L"", {L"mo"}, Code::Romanian},
    {L"", {L"mo-MD"}, Code::Romanian},
    {L"ro", {L"en-US"}, Code::Romanian},
    {L"", {L"rom-RO"}, Code::English},  // Romani is not Romanian
    {L"", {L"rö"}, Code::English},  // not a language tag
};

int CheckPick()
{
    int failures = 0;
    for (const PickCase& test : kPickCases)
    {
        const Code picked = Language::Pick(test.config, test.windows);
        if (picked == test.expected)
            continue;
        std::printf("Pick(\"%ls\", %zu languages, first \"%ls\") gave %.*s, expected %.*s\n", test.config,
                    test.windows.size(), test.windows.empty() ? L"" : test.windows[0].c_str(),
                    static_cast<int>(Language::Name(picked).size()), Language::Name(picked).data(),
                    static_cast<int>(Language::Name(test.expected).size()), Language::Name(test.expected).data());
        ++failures;
    }
    return failures;
}

struct FitCase
{
    const char* name;
    std::array<Buttons::Box, Buttons::kCount> buttons;
    std::array<int, Buttons::kCount> labelWidths;
    int padding;
    int clientWidth;
    std::array<int, Buttons::kCount> lefts;   // expected
    std::array<int, Buttons::kCount> widths;  // expected
    int grow;                                 // expected
};

// Windows' message box: buttons 88 wide, 8 apart, 14 from the right edge of a 400 wide box.
constexpr std::array<Buttons::Box, Buttons::kCount> kRow = {
    {{106, 50, 88, 26}, {202, 50, 88, 26}, {298, 50, 88, 26}}};
// Wine's: the row in the middle.
constexpr std::array<Buttons::Box, Buttons::kCount> kCentredRow = {
    {{60, 50, 80, 24}, {150, 50, 80, 24}, {240, 50, 80, 24}}};

// Buttons never get narrower; the row keeps its right edge and gaps; the box grows only when the row
// would come closer to its left edge than the smaller of the two old margins.
const FitCase kFitCases[] = {
    {"labels fit", kRow, {40, 70, 50}, 8, 400, {106, 202, 298}, {88, 88, 88}, 0},
    {"one label wider", kRow, {10, 100, 10}, 8, 400, {78, 174, 298}, {88, 116, 88}, 0},
    {"every label wider", kRow, {80, 80, 80}, 8, 400, {82, 186, 290}, {96, 96, 96}, 0},
    {"row wider than the box", kRow, {200, 200, 100}, 8, 400, {14, 238, 462}, {216, 216, 116}, 192},
    {"centred row", kCentredRow, {70, 80, 70}, 6, 380, {60, 152, 254}, {82, 92, 82}, 16},
};

int CheckFit()
{
    int failures = 0;
    for (const FitCase& test : kFitCases)
    {
        const Buttons::Layout layout = Buttons::Fit(test.buttons, test.labelWidths, test.padding, test.clientWidth);
        bool right = layout.grow == test.grow;
        for (std::size_t i = 0; i < Buttons::kCount; ++i)
        {
            const Buttons::Box& box = layout.buttons[i];
            right = right && box.left == test.lefts[i] && box.width == test.widths[i] &&
                    box.top == test.buttons[i].top && box.height == test.buttons[i].height;
        }
        if (right)
            continue;
        std::printf("Fit %s: grow %d, buttons %d+%d %d+%d %d+%d\n", test.name, layout.grow, layout.buttons[0].left,
                    layout.buttons[0].width, layout.buttons[1].left, layout.buttons[1].width, layout.buttons[2].left,
                    layout.buttons[2].width);
        ++failures;
    }
    return failures;
}

int RunNoticeSelfTest()
{
    const int failures = CheckPick() + CheckFit();
    std::printf("%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}

// notice-hook-test. A hook of the test's own, called after Buttons::Ask's, gives each box a window procedure that
// looks at it and closes it on a message posted when it is activated, so from the box's own loop, once it is up.
constexpr int kHookTestWrong = 1;
constexpr int kHookTestSkipped = 2;
// As CrashNotice.cpp asks.
constexpr UINT kQuestionStyle = MB_YESNOCANCEL | MB_DEFBUTTON2 | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND;
constexpr wchar_t kBoxTitle[] = L"MU Skynet";
constexpr wchar_t kBoxClass[] = L"#32770";
constexpr int kClassNameCapacity = 16;
constexpr int kLabelCapacity = 128;
constexpr UINT kLookAtBox = WM_APP + 1;
constexpr DWORD kHookTestTimeoutMs = 120000;
constexpr std::array<int, Buttons::kCount> kButtonIds = {IDYES, IDNO, IDCANCEL};
constexpr wchar_t kReportText[] = L"C:\\Games\\MU Skynet\\CrashReports\\crash-20261128-120000.txt";
constexpr wchar_t kReportDump[] = L"C:\\Games\\MU Skynet\\CrashReports\\crash-20261128-120000.dmp";

enum class Closing
{
    CloseBox,  // WM_CLOSE, as the window's close box
    Escape,
    Enter,
};

struct Closer
{
    Closing closing;
    int expected;  // what the box returns
    const char* name;
};

constexpr std::array<Closer, 3> kClosers = {{
    {Closing::CloseBox, IDCANCEL, "the close box"},
    {Closing::Escape, IDCANCEL, "Esc"},
    {Closing::Enter, IDNO, "Enter"},  // the default button
}};

// What the test found in the box being shown.
struct Seen
{
    Closing closing = Closing::CloseBox;
    bool found = false;
    Buttons::Labels labels;
    std::vector<std::string> problems;
};

Seen s_seen;
WNDPROC s_boxProcedure = nullptr;  // the box's own, while the test's stands in front of it
std::vector<std::string> s_hookProblems;
std::string s_skipReason;

bool IsBox(HWND window)
{
    wchar_t className[kClassNameCapacity] = {};
    return GetClassNameW(window, className, kClassNameCapacity) > 0 && std::wcscmp(className, kBoxClass) == 0;
}

RECT RectIn(HWND box, HWND control)
{
    RECT rect = {};
    GetWindowRect(control, &rect);
    MapWindowPoints(nullptr, box, reinterpret_cast<POINT*>(&rect), 2);
    return rect;
}

LONG TextWidth(HWND button, const std::wstring& text)
{
    HDC context = GetDC(button);
    const auto font = reinterpret_cast<HFONT>(SendMessageW(button, WM_GETFONT, 0, 0));
    HGDIOBJ previous = font != nullptr ? SelectObject(context, font) : nullptr;
    SIZE size = {};
    GetTextExtentPoint32W(context, text.c_str(), static_cast<int>(text.size()), &size);
    if (previous != nullptr)
        SelectObject(context, previous);
    ReleaseDC(button, context);
    return size.cx;
}

void LookAt(HWND box)
{
    RECT client = {};
    GetClientRect(box, &client);
    std::array<RECT, Buttons::kCount> rects = {};
    for (std::size_t i = 0; i < Buttons::kCount; ++i)
    {
        HWND button = GetDlgItem(box, kButtonIds[i]);
        if (button == nullptr)
        {
            s_seen.problems.push_back("button " + std::to_string(i) + " is missing");
            return;
        }
        wchar_t label[kLabelCapacity] = {};
        GetWindowTextW(button, label, kLabelCapacity);
        s_seen.labels[i] = label;
        rects[i] = RectIn(box, button);
        const RECT& rect = rects[i];
        if (rect.left < client.left || rect.top < client.top || rect.right > client.right ||
            rect.bottom > client.bottom)
            s_seen.problems.push_back("button " + std::to_string(i) + " is not inside the box");
        if (TextWidth(button, s_seen.labels[i]) >= rect.right - rect.left)
            s_seen.problems.push_back("button " + std::to_string(i) + " is narrower than its label");
    }
    for (std::size_t i = 0; i < Buttons::kCount; ++i)
    {
        for (std::size_t j = i + 1; j < Buttons::kCount; ++j)
        {
            RECT overlap = {};
            if (IntersectRect(&overlap, &rects[i], &rects[j]))
                s_seen.problems.push_back("buttons " + std::to_string(i) + " and " + std::to_string(j) + " overlap");
        }
    }
    const LRESULT defaultId = SendMessageW(box, DM_GETDEFID, 0, 0);
    if (HIWORD(defaultId) != DC_HASDEFID || LOWORD(defaultId) != IDNO)
        s_seen.problems.push_back("the default button is not No");
}

void Close(HWND box)
{
    if (s_seen.closing == Closing::CloseBox)
    {
        PostMessageW(box, WM_CLOSE, 0, 0);
        return;
    }
    // As a key the player presses: through the box's own loop (IsDialogMessage).
    HWND focus = GetFocus();
    HWND target = focus != nullptr && IsChild(box, focus) ? focus : box;
    const WPARAM key = s_seen.closing == Closing::Escape ? VK_ESCAPE : VK_RETURN;
    PostMessageW(target, WM_KEYDOWN, key, 0);
    PostMessageW(target, WM_KEYUP, key, 0);
}

LRESULT CALLBACK BoxProcedure(HWND box, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message != kLookAtBox)
        return CallWindowProcW(s_boxProcedure, box, message, wParam, lParam);
    s_seen.found = true;
    LookAt(box);
    Close(box);
    return 0;
}

// Installed before any Ask, so Ask's own hook (the newer one) has relabelled the box when this one sees it.
LRESULT CALLBACK OnTestWindowEvent(int code, WPARAM wParam, LPARAM lParam)
{
    const auto window = reinterpret_cast<HWND>(wParam);
    if (code == HCBT_ACTIVATE && s_boxProcedure == nullptr && IsBox(window))
    {
        s_boxProcedure = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(BoxProcedure)));
        PostMessageW(window, kLookAtBox, 0, 0);
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

// Shows one box (relabelled by Buttons::Ask when labels are given, else a plain MessageBoxW) and closes it.
int ShowBox(const std::wstring& text, const Buttons::Labels* labels, Closing closing)
{
    s_seen = Seen();
    s_seen.closing = closing;
    s_boxProcedure = nullptr;
    return labels != nullptr ? Buttons::Ask(text, kBoxTitle, kQuestionStyle, *labels)
                             : MessageBoxW(nullptr, text.c_str(), kBoxTitle, kQuestionStyle);
}

void Expect(bool right, const std::string& what)
{
    if (!right)
        s_hookProblems.push_back(what);
}

std::string NameOf(Code language)
{
    return std::string(Language::Name(language));
}

// Every language's question with each way to close it, between two plain boxes: the second plain box has
// Windows' own labels again, so Ask left no hook behind.
void CheckBoxes()
{
    const std::wstring plainText = L"MU Skynet";
    ShowBox(plainText, nullptr, Closing::CloseBox);
    const Buttons::Labels windowsLabels = s_seen.labels;
    Expect(s_seen.found && s_seen.problems.empty(), "the plain box before the questions is not as Windows makes it");
    for (std::size_t i = 0; i < Language::kCount; ++i)
    {
        const auto language = static_cast<Code>(i);
        const Buttons::Labels labels = Text::ButtonLabels(language);
        Expect(labels != windowsLabels,
               NameOf(language) + ": the labels are Windows' own, the check would pass anyway");
        const std::wstring question = Text::Question(language, kReportText, kReportDump, true);
        for (const Closer& closer : kClosers)
        {
            const int pressed = ShowBox(question, &labels, closer.closing);
            const std::string what = NameOf(language) + ", " + closer.name + ": ";
            Expect(s_seen.found, what + "no box was found");
            Expect(s_seen.labels == labels, what + "the buttons don't have the language's labels");
            for (const std::string& problem : s_seen.problems)
                s_hookProblems.push_back(what + problem);
            Expect(pressed == closer.expected,
                   what + "answered " + std::to_string(pressed) + ", expected " + std::to_string(closer.expected));
        }
        // A short text: the box is as narrow as its buttons, so wider labels make it grow.
        const int pressed = ShowBox(plainText, &labels, Closing::Escape);
        const std::string what = NameOf(language) + ", short text: ";
        Expect(s_seen.found && s_seen.labels == labels, what + "the buttons don't have the language's labels");
        for (const std::string& problem : s_seen.problems)
            s_hookProblems.push_back(what + problem);
        Expect(pressed == IDCANCEL, what + "answered " + std::to_string(pressed));
    }
    const int pressed = ShowBox(plainText, nullptr, Closing::Escape);
    Expect(s_seen.found && s_seen.labels == windowsLabels, "the plain box after the questions has other labels");
    Expect(pressed == IDCANCEL, "the plain box after the questions answered " + std::to_string(pressed));
}

DWORD WINAPI RunHookChecks(LPVOID desktop)
{
    // Before this thread makes any window or hook: then its boxes are on that desktop only.
    if (!SetThreadDesktop(static_cast<HDESK>(desktop)))
    {
        s_skipReason = "SetThreadDesktop failed (error " + std::to_string(GetLastError()) + ")";
        return kHookTestSkipped;
    }
    // Also before the first window. With the input method on, every box after the first two holds about 2 s
    // before its loop runs, on the first desktop a process makes (measured 2026-11-28); the boxes look the same.
    ImmDisableIME(0);
    HHOOK hook = SetWindowsHookExW(WH_CBT, OnTestWindowEvent, nullptr, GetCurrentThreadId());
    if (hook == nullptr)
    {
        s_hookProblems.push_back("the test's own hook could not be set (error " + std::to_string(GetLastError()) + ")");
        return kHookTestWrong;
    }
    CheckBoxes();
    UnhookWindowsHookEx(hook);
    return s_hookProblems.empty() ? 0 : kHookTestWrong;
}

int RunNoticeHookTest()
{
    // A desktop that is never switched to: nothing shows on the user's screen.
    const std::wstring name = L"MuSkynetCrashButtons-" + std::to_wstring(GetCurrentProcessId());
    HDESK desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (desktop == nullptr)
    {
        std::printf("skipped: CreateDesktop failed (error %lu)\n", GetLastError());
        return kHookTestSkipped;
    }
    HANDLE worker = CreateThread(nullptr, 0, RunHookChecks, desktop, 0, nullptr);
    if (worker == nullptr)
    {
        std::printf("CreateThread failed (error %lu)\n", GetLastError());
        CloseDesktop(desktop);
        return kHookTestWrong;
    }
    if (WaitForSingleObject(worker, kHookTestTimeoutMs) != WAIT_OBJECT_0)
    {
        // A box that never closed; its thread can't be waited for.
        std::printf("a box did not close within %lu seconds\n", kHookTestTimeoutMs / 1000);
        std::fflush(stdout);
        TerminateProcess(GetCurrentProcess(), kHookTestWrong);
    }
    DWORD result = kHookTestWrong;
    GetExitCodeThread(worker, &result);
    CloseHandle(worker);
    CloseDesktop(desktop);
    if (result == kHookTestSkipped)
    {
        std::printf("skipped: %s\n", s_skipReason.c_str());
        return kHookTestSkipped;
    }
    for (const std::string& problem : s_hookProblems)
        std::printf("%s\n", problem.c_str());
    std::printf("%zu failures\n", s_hookProblems.size());
    return static_cast<int>(result);
}

struct Base
{
    Base() { CallPure(); }
    virtual ~Base() = default;
    virtual void Pure() = 0;
    void CallPure() { Pure(); }
};

struct Derived : Base
{
    void Pure() override {}
};

int Recurse(volatile int depth)
{
    volatile char padding[4096];
    padding[0] = static_cast<char>(depth);
    return Recurse(depth + 1) + padding[0];
}

// Frees one block twice on a heap that ends the process on corruption (STATUS_HEAP_CORRUPTION).
void CorruptHeap()
{
    HANDLE heap = HeapCreate(0, 0, 0);
    HeapSetInformation(heap, HeapEnableTerminationOnCorruption, nullptr, 0);
    void* block = HeapAlloc(heap, 0, 64);
    HeapFree(heap, 0, block);
    HeapFree(heap, 0, block);
}

void ThrowFromNoexcept() noexcept
{
    throw std::runtime_error("from a noexcept function");
}

} // namespace

int main(int argc, char** argv)
{
    if (Core::Platform::CrashReport::RunNoticeIfAsked())
        return 0;
    const char* kind = argc > 1 ? argv[1] : "none";
    if (std::strcmp(kind, "notice-self-test") == 0)
        return RunNoticeSelfTest();
    if (std::strcmp(kind, "notice-hook-test") == 0)
        return RunNoticeHookTest();
    Core::Platform::CrashReport::Install();

    if (std::strcmp(kind, "access-violation") == 0)
        *static_cast<volatile int*>(nullptr) = 1;
    else if (std::strcmp(kind, "stack-overflow") == 0)
        std::printf("%d\n", Recurse(0));
    else if (std::strcmp(kind, "cpp-exception") == 0)
        throw std::runtime_error("uncaught");
    else if (std::strcmp(kind, "abort") == 0)
        std::abort();
    else if (std::strcmp(kind, "pure-call") == 0)
        Derived derived;
    else if (std::strcmp(kind, "terminate") == 0)
        ThrowFromNoexcept();
    else if (std::strcmp(kind, "heap-corruption") == 0)
        CorruptHeap();
    else if (std::strcmp(kind, "heap-locked") == 0)
    {
        // A crash while this thread holds the heap lock (inside malloc on a damaged heap).
        HeapLock(GetProcessHeap());
        *static_cast<volatile int*>(nullptr) = 1;
    }
    else if (std::strcmp(kind, "thread-exception") == 0)
    {
        // An exception that escapes a thread: std::terminate() on that thread, not the main one.
        std::thread([] { throw std::runtime_error("from a thread"); }).join();
    }
    else if (std::strcmp(kind, "gpu-lost") == 0)
    {
        // What the renderer reports when the GPU keeps refusing frames.
        char text[64];
        std::snprintf(text, sizeof(text), "%s: test", Core::Platform::CrashReport::kGpuLostMarker);
        Core::Platform::CrashReport::ReportFailure(text);
    }
    else if (std::strcmp(kind, "folder-gone") == 0)
    {
        // The player deleted CrashReports while the game ran (it is empty in the test).
        wchar_t exe[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring folder(exe);
        folder.resize(folder.find_last_of(L'\\') + 1);
        RemoveDirectoryW((folder + L"CrashReports").c_str());
        *static_cast<volatile int*>(nullptr) = 1;
    }
    return 0;
}
