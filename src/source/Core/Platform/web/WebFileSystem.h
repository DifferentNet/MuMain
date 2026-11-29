#pragma once

#include <cstddef>
#include <string>

// Web build only. In the browser the game's files (Data/, fonts/, shaders/, config.ini ...) stay on
// the web server. The files the game reads before it can be played come in one download,
// startup.pack (tools/web/make_startup_pack.py), which the page fetches while the game's code loads;
// the others download through a WasmFS fetch mount, in chunks, the first time the game reads them.
namespace mu::web
{
// Puts the startup pack's files and links to all other files listed in the server's files.txt
// (written by the build) into /game, and makes it the game's working directory. Blocks until that's
// done, yielding to the browser meanwhile. Returns false when the file list can't be read.
bool MountGameFiles();

// Brings the files of the map folders Data/World<world> and Data/Object<world> in one download (the
// map's pack, packs/world<world>, tools/web/make_startup_pack.py) before the game reads them, instead of
// a request per file. Call it before loading a map; blocks until done, yielding to the browser meanwhile.
// Without a pack, or where it failed to load, the files still download one by one as the game opens them.
// Each call starts a map entry for the page's log line about those (fetch-backend.js, MuWeb_MapEntries).
void LoadWorldFiles(int world);

// Starts reading the pack of map folder `world` (LoadWorldFiles' number) as soon as the map the game is
// about to enter is known: a gate stepped on, a warp asked for, a character picked. LoadWorldFiles for the
// same world then takes that read instead of starting its own; another world drops it, and the page drops
// one left unused for 10 s. Writes nothing into /game. Does not block.
void PrefetchWorldFiles(int world);

// The map folder (LoadWorldFiles' number) the character `name` (UTF-8) was last in, kept in the browser's
// storage for the character select screen; 0 where it isn't known.
void RememberCharacterWorld(const std::string& name, int world);
int RememberedCharacterWorld(const std::string& name);

// Starts downloading the Chinese and Korean fallback fonts (BundledFonts.h IsLateFallbackFont) in the
// background, into the service worker's store, so that opening them later reads the device. Call it
// once the game is in a map, so they don't share the line with the startup pack or a map's pack. Does
// nothing while a download runs or after one finished; a failed one starts again at the next call.
void DownloadLateFonts();

// True once DownloadLateFonts finished.
bool LateFontsReady();

// The most time a frame spends on the files that come after the game started: InstallLatePack,
// InstallDeferredParts and IPlatformAudio::LoadWaitingSounds together, in that order, each getting what
// the ones before it left and waiting for the next frame where nothing is left. The late pack's 1,538
// files in one go froze a phone's frame for 150-400 ms. A file not written yet keeps its link to /server,
// so the game can still read it meanwhile.
constexpr double FrameFileBudgetMs = 3.5;

// Once the page downloaded the late pack (packs/startup-late.pack, tools/web/make_startup_pack.py:
// textures the game reads only once it is played), writes its files into /game in place of their links,
// as the startup pack's are, over several frames: as many as `budgetMs` allows (at least one file where
// it is above 0, none where it isn't), the rest at the next calls. Call it between frames, where no file
// of the game is open; it returns at once until the pack is here, and does nothing after it was taken.
// Returns the milliseconds it spent.
double InstallLatePack(double budgetMs);

// True once the late pack's files are in /game (InstallLatePack): from then on reading one of its textures
// doesn't download it alone. False where there is none or its download failed.
bool LatePackInstalled();

// The deferred parts of the startup pack (tools/web/make_startup_pack.py: the sounds and music), which the
// game starts without: writes the files of each part the page downloaded into /game in place of their
// links, as the late pack's, over several frames within `budgetMs` the same way; a part that failed
// leaves its files to download one by one. Call it between frames, where no sound file is open;
// MountGameFiles calls it once too, without a limit. Returns the milliseconds it spent.
double InstallDeferredParts(double budgetMs);

// True while the file at `path` (as the game opens it, below /game, after MuResolvePath) belongs to a
// deferred part that hasn't come or failed yet: reading it now would download it alone, the part's
// copy coming anyway (MiniAudioBackend waits for it instead).
bool WaitsForDeferredPart(const std::string& path);

// How many files of the deferred parts haven't come or failed yet: 0 once they all did.
std::size_t DeferredFilesWaiting();

// True where the file at `path` (as the game opens it, below /game, after MuResolvePath) is still a link to
// the web server's copy: no pack brought it (yet), so reading it downloads it alone.
bool ReadsFromServer(const std::string& path);

// The page holds back a deferred part whose sounds or music are off (volume 0 in config.ini) when it starts,
// so a game played silent downloads nothing for them; its files wait meanwhile (WaitsForDeferredPart). The
// audio asks for it once their volume is up: `folder` is "Data/Sound/" or "Data/Music/". Asking again, or
// for a part the page didn't hold back, does nothing.
void WantDeferredPart(const char* folder);

// Where the page's thread downloads the game's files (Safari), reads the file at `path` whole now, the
// game waiting for it the way it waits for a frame, through the service worker, which keeps it on the
// device; the next fopen of it, on any thread, gets it from memory. For a file another thread opens:
// miniaudio opens a music stream on its own, and there the file came by synchronous requests on the
// page's thread, a stat's 2 MB and then 1 MB parts as it played, each one stopping the game. One such
// file waits at a time. False where it didn't read it (other browsers, a file not in the mount, a failed
// download): open it as usual.
bool ReadWholeAhead(const char* path);
} // namespace mu::web
