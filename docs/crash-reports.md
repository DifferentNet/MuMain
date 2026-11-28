# Crash reports

When the Windows client crashes, it leaves a report the player can send us, and closes.

## What the player sees

The game closes at once (it does not stay connected to the server). A second copy, `Main.exe --crash-notice <txt>
<dmp>`, shows a dialog in one language (see below): the game closed because of an error (after a lost GPU device
also: update the graphics driver), and the question whether to send the report to the developers, with what that
means: the error's description and a snapshot of the game's memory go, the snapshot may hold the player's login
details, the report is kept for 14 days and only admins see it. Then one line per button, starting with its label,
and the report's folder and file names.

- **Send** (Отправить; MessageBox's Yes) sends the report. While it travels, a small window "Sending the report to
  the developers…" with the wait cursor stays on top (it can't be closed; the upload gives up by itself after 10
  seconds without a connection or 60 seconds in all). Then a second window: "The report has been sent, thank you!"
  with the server's report number (and a note when the dump was left out), or "The report could not be sent:
  <reason>", which names both files, after which the folder opens in Explorer with the report selected, to send both
  files to an admin by hand in a private Discord message. The reasons: no connection to the server, no answer in
  time, the secure connection failed, busy (429: the server is busy right now or many reports came from this address
  recently; try again later), reception off (503 `off`), no room on the server (503 `full`), the report too large
  (413), or the server refused it with its code (also a redirect, and a 200 that isn't the server's own answer).
  The server may refuse a report with a large dump before the dump has all arrived. It answers at once and then
  closes slowly, reading what still comes, so libcurl reads the answer and stops sending. If the connection still
  breaks, the player sees the server's reason once the answer's status line has arrived; a reset that comes before
  it still ends as "network error". A 200 whose answer breaks off stays a network error: without the whole answer
  the report doesn't count as sent.
- **Open folder** (Открыть папку; No) opens the folder, as before: the player sends the files by hand.
- **Close** (Закрыть; Cancel, also Esc and the window's close box) closes the dialog.

Open folder is the default button, so a key pressed by chance while the game closes never sends the dump. When the
report could not be written at all, or the command line names no report of the game, the dialog only says so (OK).

### Language and buttons

Every window of the dialog copy speaks one language, picked when it starts (`CrashNoticeLanguage.cpp`, `Pick`):

1. `[UI] Locale` of `config.ini` next to `Main.exe`, the language chosen in the game's Options, read with
   `GetPrivateProfileStringW` (the dialog copy doesn't start the game's config). Taken when the dialog has texts in it
   and it isn't `en`: `en` is what the game ships with, so it means "not chosen".
2. Else the first of Windows' display languages (`GetUserPreferredUILanguages`, or `GetUserDefaultUILanguage`) the
   dialog has texts in. Tags map as the game's first visit to /play maps a browser's (`GameLocaleForTag` in
   `Core/Platform/FirstVisitLocale.cpp`: `pt-BR` is `pt`, `fil` is `tl`, `zh-TW`, `zh-HK`, `zh-MO` and `zh-Hant` are
   `zh-TW`, simplified Chinese isn't there); `ro`, `ro-RO`, `ro-MD` and `mo` are Romanian.
3. Else English.

The languages: the game's own (en, de, es, id, ja, pl, pt, ru, tl, uk, zh-TW; Spanish as in Latin America and
Brazilian Portuguese, as on the site) and Romanian. The texts (`CrashNoticeText.cpp`) are one table per language;
the build fails when a language lacks a text or a placeholder, when a button's label holds a `&`, or when a button's
line in the question doesn't start with that button's label and a colon.

MessageBox labels its buttons Yes/No/Cancel in the language of Windows, so the dialog relabels them
(`CrashNoticeButtons.cpp`): a `WH_CBT` hook on its own thread sees the box at `HCBT_ACTIVATE`, before it is shown,
removes itself, sets the three labels and, where a label is wider than its button (measured with the button's own
font, `WM_GETFONT`, plus 5 dialog units on either side, so it follows the screen's scale), widens that button; the
row keeps its right edge and gaps, and the box grows when the row would no longer fit. A button never gets narrower.
When the hook can't be set the box still works, with Windows' own labels. `TaskDialogIndirect` would have its own
buttons, but `Main.exe` has no common controls 6 manifest, so it isn't there. The OK-only windows keep Windows' OK.

The dialog takes only a report the game writes: `crash-*.txt` and `crash-*.dmp` in the `CrashReports` folder next to
`Main.exe` or in `%LOCALAPPDATA%\MuSkynet\CrashReports` (the paths made absolute first, so `..` leads nowhere else).
For any other files on its command line it only says "The crash report was not found": nothing is sent and no folder
opens.

The dialog: `Core/Platform/win32/CrashNotice.cpp`; its language: `CrashNoticeLanguage.cpp`; its texts:
`CrashNoticeText.cpp`; its buttons' labels: `CrashNoticeButtons.cpp`; which files it takes: `CrashReportFiles.cpp`;
the upload: `CrashReportUpload.cpp`; the wait window: `CrashSendingWindow.cpp`.

## What is sent and where

`POST https://skynet-mu.net/crash-report`, the website's endpoint (server repository, `server/signup/app.py` and
`server/docs/website.md` "Crash reports"), as `multipart/form-data` with a `Content-Length` (never chunked), the
`User-Agent` `MuSkynet-CrashReport/1`, no cookie and no login:

- part `txt`: the `.txt` (at most 64 KiB; a larger one is not sent at all);
- part `dmp`: the `.dmp`, when there is one and it has at most 16 MiB. A larger dump stays behind, the text goes
  alone and the thanks window says so.

The answers: 200 `{"ok": true, "id": "..."}` (the id is shown), 429 busy or the limit, 503 with `full` no room, any
other 503 reception off, 413 too large, anything else refused with its code. A 200 without `"ok": true` and an id (a
captive portal, a proxy's page) counts as refused, and so does a redirect, which is not followed.

The upload uses libcurl, which the game already has for the shop's downloads (`libcurl.dll` next to `Main.exe`, no
new file). Its TLS is Windows' own Schannel: the certificate must chain to a root Windows trusts and name the host;
revocation is checked where Windows can (a revocation server out of reach doesn't fail the upload). Only the address's
own scheme is used and no redirect is followed. libcurl doesn't read Windows' proxy settings, only the usual
`https_proxy` / `HTTPS_PROXY` / `NO_PROXY` variables.

## Where the report is

`CrashReports\` next to `Main.exe`. When the player can't write there (the game installed under Program Files), it
goes to `%LOCALAPPDATA%\MuSkynet\CrashReports\` instead. Each crash writes a pair with the same name:

- `crash-YYYYMMDD-HHMMSS.txt`: what crashed (exception, address, for an uncaught C++ exception its type), the
  module and offset of the faulting code, the build (configuration, commit, `Main.exe` link stamp), the Windows
  version and the call stack as module + offset.
- `crash-YYYYMMDD-HHMMSS.dmp`: a small minidump (a few MB): every thread's stack and registers and the memory they
  point to.

The newest 10 reports stay; older ones are removed at the next start.

## What is caught

Access violations, stack overflows, uncaught C++ exceptions, heap corruption, `abort()`, `std::terminate()`, pure
virtual calls and invalid parameters to C runtime functions, on any thread. A lost GPU device (a driver reset, the
device removed) is caught too: when the GPU refuses every frame (no command buffer, no swapchain image or a failed
submit; a minimized window is no failure) for at least 30 frames and 3 seconds in a row (30 seconds when only
the swapchain refuses with an error that doesn't name a lost device, which may be the lock screen or a resume),
the renderer writes the report itself, cause "GPU device lost: ..." with SDL's error, and the dialog also asks the player to update the
graphics driver (`Render/Renderer/GpuLossWatch.h`). Not caught: the process being killed, and fast-fail checks (`/GS` buffer overruns, `__fastfail`), which Windows
ends without running any handler; those still appear in Windows' own error reporting. `std::terminate()` on a thread
other than the main one ends in `abort()`, so its report says "abort() was called".

The text is written by a thread started with the game, which sleeps until a crash. The dump is written by a second
copy, `Main.exe --crash-dump <pid> <thread> <pointers> <dmp>`, which reads the crashed game from outside, so it takes
no lock the game holds; the `.txt` says "Dump: written by a second copy of the game". Only when that copy can't be
started is the dump written inside the game ("written inside the game"). The second copy gives up after 15 seconds
and then ends the crashed game too. When the writer can't finish (the crashed thread held the heap lock, inside
`malloc` on a damaged heap), the game closes without the dialog and with the `.txt` only ("Dump: not written"):
after 5 seconds when not even the text got written (the crashed thread then writes it itself), after 30 seconds when
the dump hung (its half-written `.dmp` is removed). A `CrashReports` folder deleted while the game ran is made again.

While the dialog is open, the launcher closes it (the dialog copy holds the event `Local\MuSkynet-CrashNotice-<pid>`)
instead of counting it as a running game.

## Reading a report

The `.txt` link stamp matches the release's symbols, which `scripts/publish-client.py` of the server repository keeps
for every publish (server `docs/release.md`, "Crash report symbols"). Open the `.dmp` in Visual Studio or WinDbg with
that `Main.pdb`; without it, look up the call stack offsets in `Main.map`.

## Tests and automated runs

`MU_CRASH_REPORT_NO_DIALOG=1` writes the report without showing the dialog; a client started with `MU_CONTROL_SOCKET`
(the in-game tests) shows none either. `MU_TEST_GPU_LOST=1` makes the game's renderer fail every frame as on a lost
device, to see the whole path in the game.

The dialog copy (`--crash-notice`) reads:

- `MU_CRASH_REPORT_NOTICE_LOG=<file>`: show no window and start no Explorer; instead write what would happen to that
  file (UTF-16, once at the end: beside it, then renamed, so a file that is there is complete). Each entry is a
  `[label]` line and its value: `[language]` the dialog's language (`ru`, `zh-TW`, ...), `[window]` each window's text,
  `[buttons]` the question's labels, Yes, No and Cancel, between ` | `, `[answer]` `yes`, `no` or `cancel`,
  `[sending]` the wait window's text, `[upload]` the
  outcome (`sent`, `rate-limited`, `storage-full`, `reception-off`, `server-unreachable`, `secure-connection-failed`,
  `bad-address`, ...), the HTTP status, the id and whether the dump went, then the server's answer or libcurl's error,
  then libcurl's version (it names the TLS: `Schannel`), `[open folder]` the file Explorer would select.
- `MU_CRASH_REPORT_NOTICE_ANSWER=yes|no|cancel`: the answer to the first window, only together with the log (without
  it the answer is `cancel`).
- `MU_CRASH_REPORT_NOTICE_LANGUAGES=<tag>;<tag>...`: Windows' display languages, most wanted first (`ro-MD;fr-FR`),
  only together with the log; without it, Windows' own. `config.ini` is read next to the exe as always.
- `MU_CRASH_REPORT_URL=<address>`: where to send instead of `https://skynet-mu.net/crash-report`, also in the real
  game (a test server). The address is parsed as libcurl reads it: `https` to any host, or plain `http` only to the
  host `127.0.0.1`, in either case without a user name or password (`http://127.0.0.1:1@elsewhere/` would go to
  `elsewhere`); the scheme's case doesn't matter. Anything else fails as `bad-address` before connecting.

The `crash_report` test (`tests/platform/test_crash_report.py`) crashes `crash_report_probe` each of the ways above and
checks the files, then checks that each dump was written by the second copy and holds the exception, also for an
exception escaping a thread and for a `CrashReports` folder deleted before the crash. Then it crashes it with the
dialog wanted and no answer, and once more as a lost GPU, whose dialog has the driver hint: the second copy names the
report and Cancel does nothing else. Then the upload, against a server of its own on `127.0.0.1`: Yes after a real
crash posts both files (path, `Content-Length` = the body, no chunks, the `User-Agent`, no cookie, the parts equal to
the files) over Schannel and thanks with the id. Then the dialog copy alone on that report:

- answers: 429, 503 `full`, 503 `off`, 413, 400, a 302 (one request, the redirect not followed), 200 without `ok`,
  without the id or not JSON (refused), nothing listening (no connection, the folder opens), a dump over 16 MiB (the
  text goes alone), No (the folder, no request), Cancel (nothing);
- refusals of a report with an 8 MiB dump, from a server that answers after the request's head: 429 and 503 `off`
  in full, then it reads the rest to the end; 429 and 503 `full` with the answer cut short and the connection reset
  (the reason shows, not "network error"); a 200 cut short the same way, the id already in it (network error);
- addresses refused before connecting: `http://127.0.0.1:<port>@localhost:<port>/`, https with a user and password,
  plain http elsewhere, `localhost` by name, `127.0.0.1.example.invalid`; `HTTP://127.0.0.1` in capitals is taken;
- files: in `%LOCALAPPDATA%\MuSkynet\CrashReports` (with `LOCALAPPDATA` pointed at a scratch folder) and through
  `CrashReports\..\CrashReports` they go; in another folder named `CrashReports`, not named `crash-*`, a dump from
  elsewhere, `CrashReports\..\crash-*.txt` and a stream name (`crash-*.txt:hidden`) they don't, and the dialog only
  says the report was not found;
- languages, with a `config.ini` the test writes next to the probe (one found there waits as
  `config.ini.before-crash-test` until the end): config `ru` (Russian), config `en` with Windows `ro-MD` (Romanian),
  no config with Windows `fr-FR` (English), config `de`, config `zh-TW`, Windows `mo-MD` (Romanian), config `fr` with
  Windows `fr-FR;uk-UA` (Ukrainian), Windows `en-US;ru-RU` (English), a report sent in Romanian and one refused in
  English, each with its `[language]`, texts and `[buttons]`;
- every language picked by `config.ini`: the question has a line starting with each button's label and a colon, it
  names the report's files, the thanks has the id, the refusal the code and the files, no window has a `{`
  placeholder left, and no two languages share a question.

The other checks read the Russian texts (`MU_CRASH_REPORT_NOTICE_LANGUAGES=ru-RU`, no `config.ini`).
`crash_report_probe notice-self-test` checks the language rule and the buttons' layout (`Pick` and `Fit`) on their
own, without a window. `crash_report_probe notice-hook-test` shows the real question box through `Buttons::Ask` in
every language, on a desktop of its own that is never switched to, so nothing appears on the screen. It checks that
the buttons have the language's labels, lie inside the box without overlapping and are wider than their labels, that
No is the default, that the close box and Esc answer Cancel and Enter No, and that a plain `MessageBoxW` after them
has the same labels as one before (`Ask` leaves no hook behind). If Windows gives it no such desktop
(`CreateDesktop` or `SetThreadDesktop` fails), the check is skipped and named with the reason, not counted as passed.

It ends with "N of N checks passed", or "N of M checks passed, 1 skipped".

`windows-x64` builds no tests (`BUILD_TESTING` is off). To run this one by hand after a client build, from a
Developer PowerShell for VS (x64), in the repository's root:

```powershell
$vcpkg = "out\build\windows-x64\vcpkg_installed\x64-windows"
$win32 = "src\source\Core\Platform\win32"
mkdir out\crash-probe -Force | Out-Null
cl /nologo /utf-8 /W4 /EHsc /std:c++20 /O2 /MD /Isrc\source "/I$vcpkg\include" tests\platform\crash_report_probe.cpp `
   $win32\CrashNotice.cpp $win32\CrashNoticeButtons.cpp $win32\CrashNoticeLanguage.cpp $win32\CrashNoticeText.cpp `
   src\source\Core\Platform\FirstVisitLocale.cpp $win32\CrashReport.cpp $win32\CrashReportFiles.cpp `
   $win32\CrashReportUpload.cpp `
   $win32\CrashReportWriter.cpp $win32\CrashSendingWindow.cpp /Foout\crash-probe\ /Fe:out\crash-probe\crash_report_probe.exe `
   /link "/LIBPATH:$vcpkg\lib" libcurl.lib user32.lib shell32.lib gdi32.lib imm32.lib
copy "$vcpkg\bin\libcurl.dll", "$vcpkg\bin\z.dll" out\crash-probe
python tests\platform\test_crash_report.py out\crash-probe\crash_report_probe.exe
```
