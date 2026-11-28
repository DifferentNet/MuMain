#pragma once

// The crash dialog, shown by a second copy of the game (Main.exe --crash-notice <txt> <dmp>) after
// a crash: it asks the player whether to send the report to the developers (Yes), to open its
// folder to send the files by hand (No) or to just close (Cancel), sends it and says how that went.
namespace Core::Platform::CrashReport::Notice
{

// textPath empty: the report could not be written, the dialog only says so.
void Run(const wchar_t* textPath, const wchar_t* dumpPath);

} // namespace Core::Platform::CrashReport::Notice
