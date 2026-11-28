#pragma once

#include <functional>
#include <string>

// A small "Sending the report..." window with the wait cursor, shown by the crash dialog copy of
// the game (CrashNotice.cpp) while the report goes to the server, in the dialog's language.
namespace Core::Platform::CrashReport::SendingWindow
{

// Runs job on a worker thread and keeps the window up and answering until it returns. When the
// window or the thread can't be made, runs job here without a window.
void RunWhileShown(const std::wstring& text, const std::function<void()>& job);

} // namespace Core::Platform::CrashReport::SendingWindow
