# Web build (MU Moldova)

MuMain compiled to WebAssembly, playable in desktop Chrome or Edge: Emscripten with JSPI (the
game's blocking main loop suspends to hand the browser a turn), SDL3's experimental WebGPU GPU
backend, the game data on the web server, and the game protocol over WebSockets. MU Moldova runs it
at https://skynet-mu.net/play/ since 2026-10-23.

In the MU Moldova repository: `scripts/build-web.sh` builds it into `out/build/web/src`, and
`scripts/serve-web.py` (which runs `server/web/serve-web.py`) serves that folder with the headers it
needs and bridges WebSockets to the local OpenMU; open http://localhost:8090/.
`scripts/publish-web.py` uploads a build to the VPS, where the same `serve-web.py` runs in a
container behind Caddy (`server/README.md`, "Browser client").

## Toolchain

- **emsdk 6.0.13** (`EMSDK_DIR`, default `F:/trench/toolchain/emsdk`).
- **SDL with the WebGPU backend**: https://github.com/TheeStickmahn/SDL_wgpu at commit
  `09026288bffe2bf9d7451255b766256a34bd8963` (libsdl-org/SDL#16020) plus `patches/sdl-webgpu.patch`
  (`git apply` in the checkout). `MU_SDL_SOURCE_DIR` points CMake at it; the web build requires it, and configuring stops when that tree does not carry the patch as it is in this repo (`git apply --reverse --check`).
- **naga-wasm 30.2.0** (npm) for the shader conversion below. Only needed after shader changes.

## How the pieces fit

| Piece | Where | What it does |
| --- | --- | --- |
| Page | `src/web/index.html` | Its head carries the title, description, canonical address (https://skynet-mu.net/play/) and link preview (`og:`, the site's `og-image.jpg`) for search engines and shared links; once the game runs it sets the tab's title itself. Its own texts show in one language, English, Russian, Romanian, Brazilian Portuguese or Latin American Spanish (`TEXT`, `pageLang`; `<html lang>` pt-BR, es-419): the site's `?lang=ru`, `ro`, `pt` or `es`, kept in the browser (`mu-page-lang`; an iPhone's home-screen app has its own storage, so it starts with the phone's language), else the browser's, else English. The game's own language (config.ini `[UI] Locale`, `Core/Platform/FirstVisitLocale.*` called from `WebFileSystem.cpp`): on a browser's first visit the site's language when the game has it (en, ru, pt, es), else the first of the browser's languages it has (Japanese and traditional Chinese wait for Options: their font comes after the first map), else English; later visits keep the one chosen in Options until the site's language changes (`mu-web/game-site-lang` keeps the last one), then the game picks again the same way. Checks WebGPU, JSPI and cross-origin isolation; reads `startup.json` and downloads the startup pack's parts while the code loads (both as gzip copies it unpacks itself); log panel. `?profile` samples the page's code (`muProfileTop()` in the console), `?heartbeat` logs whether the browser gets idle time, `?packets` logs every packet sent and received, unencrypted (`WebNetwork.cpp`). Phones and tablets (Device, below): the game fills the screen, the footer's buttons open from the ⋮ button, Play opens it fullscreen and locks landscape ("Stay in the browser" keeps the address bar), held upright it asks to turn the phone, nothing zooms or scrolls; `manifest.webmanifest` and `icon-192/512.png` make the installed game open fullscreen and sideways. While the game runs there, Back (the gesture or Android's button) is the game's Esc and doesn't leave the page, even pressed again and again, until the game stops (`Module.muBack`, `Core/Platform/web/WebScreen.cpp`; `docs/touch-controls.md`). Install (the Play card and the ⋮ menu on phones, the footer on a computer whose browser offers it) asks Chrome or Edge to install it (`beforeinstallprompt`); where the browser offers nothing (iPhone, Firefox, Samsung Internet) it shows the steps in the browser's own menu. Hidden once the game runs installed. Copy log (the footer, the ⋮ menu on phones, the crash panel) copies a bug report to the clipboard: the release, the browser, the graphics card and the screen, the kept error lines, then the last 300 log lines; it leaves out the packet log and the account a login names, and nothing typed into the game is logged. Ctrl+V (Cmd+V on a Mac) pastes into the game's text fields as typed text, and their Ctrl+C / Ctrl+X go to the browser's clipboard too, never out of a password field (`window.muClipboard`, `Core/Platform/web/WebClipboard.*`). When the browser says the network is back, the reconnect window tries at once instead of waiting for its countdown, and says "No network" while there is none (`ReconnectManager.cpp`, `Core/Platform/web/WebServerProbe.*`). |
| Files | `Core/Platform/web/WebFileSystem.*`, `src/web/fetch-backend.js` | `/game` in memory: the startup pack's files, links to a WasmFS fetch mount (`/server`) for the rest, which download on first read (one request each, `?v=<hash>` where `startup.json` has one), and writable copies of `config.ini` and friends. The Chinese and Korean fonts (Noto Sans TC, Nanum Gothic, 10.7 MB packed) aren't in the startup pack: the first map in the game starts their download into the service worker's store (`DownloadLateFonts`), and the next map load writes them into `/game` and attaches them to SDL_ttf and RmlUi under its loading screen (`BundledFonts.h` `IsLateFallbackFont`); until then such text shows boxes. A busy web server (HTTP 429 or 503 with `Retry-After`: `serve-web.py` caps the file requests it answers at a time, per player address and in all) is asked again after the time it names, and at least 1 s doubling up to 8 s, for up to 30 s; only then does the read fail (`fetch-backend.js` `askWhenFree`). The game waits for each read, so once one has given up the next ones get 3 s until the server answers something else; a range the service worker cuts from a kept file carries `X-Mu-Kept: 1` and doesn't count as the server answering. The files' hashes come from the page's own `startup.json` (`Module.muReleaseIndexText`, the release the running code belongs to), so a game the device keeps is read from the device even while the server refuses; only where the page has none does the file system ask for its own, the same way, and again at the next read where it stayed busy (not while reads are on the short 3 s, so a read doesn't wait twice). The page does the same for its own downloads (`index.html` `fetchWhenFree`: `startup.json`, `files.txt`, the packs and map indexes, `Main.wasm`, the background downloads) and asks for `Main.js` three more times; a busy `Main.wasm.gz` is never answered with the unpacked `Main.wasm`. The service worker asks again for the game threads' `Main.js` (`sw.js` `fetchWhenFree`), which nothing else retries, once for all the threads starting together (`threadScript`); on a first visit before it controls the page, a refused thread script still stops the game. The fetch mount keeps the 1 MiB chunks it read up to 16 MiB in all (`fetch-backend.js` `KEPT_MOST_BYTES`, round 34; a music track alone is 4-6 MB): past that the chunks read longest ago are dropped, never those of a file being read (`whileReading`), and asked for again if the game reads them again, which the service worker answers from the device where it keeps the file. The log says so once (`Web files: the files read keep 16 MiB at most here; ...`). |
| Startup pack | `tools/web/make_startup_pack.py`, `src/web/startup-files.txt` | The ~3,900 files the game reads up to character selection, in one download (166 MB, 115 packed) instead of thousands of requests. Regenerate the list from a run of `serve-web.py --access-log`. The pack comes in parts, one per folder (`packs/startup-data-player.pack.gz` …, small folders share `startup-misc`), three downloading at once; the game writes each into `/game` as it arrives. The browser keeps each part in its storage (`mu-web/startup-pack`) under its hash in `startup.json`, so the next visit loads it from the device and a release downloads only the parts that changed; `?nostore` skips that. Where the browser refuses a part (or a map pack or index) for room, its older copies go first and it is stored once more (`index.html` `storeMakingRoom`: an update needed room for both before); refused again, the log says so and, once the loading lines are done, the page says for a few seconds that the device has no room to keep the game, so it downloads again at each visit (`sayNoRoom`, round 33). Map packs (`packs/worldN.pack.gz` and `.json`) come the same way when the game enters a map (`mu-web/map-packs`); `startup.json` `maps` holds each pack's hash, so a map without one (the login and character scenes, whose files are in the startup pack) asks for nothing, and a pack the device keeps reads with its index kept beside it (`packs/worldN.json?v=<hash>` in the same storage) without a request first. Leaving a map for a scene without a pack keeps its files in place, so a relog into the same map installs nothing (`Web file system: map folder N, its pack is in place already`). Packs and `Main.wasm.gz` (5 MB instead of 21) are gzip files the page unpacks itself: the web server sends files as they are. `startup.json` also holds the hashes of Main.js and Main.wasm and of every file the game downloads one by one (`versions`). The late pack (`packs/startup-late.pack.gz`, `src/web/late-files.txt`, `startup.json` `late`): item, armour, skill, effect and window textures the game lists at the start but loads on first use (`GlobalBitmap.h` `BeginDeferredLoads`), 23 MB packed of the 73.5 MB startup download (2026-11-03). The page downloads it after the startup pack, while the player logs in, and keeps it with the parts; the game writes it into `/game` between frames, at most 3.5 ms of files a frame (`InstallLatePack`; the log line gives the total, the frames and the longest frame's share), and until then downloads a file it needs by itself. The sounds and music (`Data/Sound`, `Data/Music`: 15 MB packed of the 51 MB startup download, 2026-11-12) are deferred parts (`startup.json` part `deferred`, same names and hashes as before, so a device that kept them keeps them): the game doesn't wait for them, the page downloads them right after the other parts, alongside the late pack (a failed download is tried once more after 2 s), except a part whose volume (`SoundVolume`, `MusicVolume`) is 0 in config.ini when the page starts: that one waits until the game turns the volume up (`MiniAudioBackend.cpp` calls `WebFileSystem.cpp` `WantDeferredPart`, the page's `Module.muWantDeferred`) or the player picks the full download, so a game played silent downloads no sounds or music (a part the device keeps reads at once; round 30), and the game writes each into `/game` between frames, 3.5 ms of files a frame like the late pack (`InstallDeferredParts`), a sound loading as soon as its file is in. Until then the sounds the game loads and the track it plays wait (`MiniAudioBackend.cpp` `WaitForSoundFile`, `WaitForMusicFile`) and load a few a frame, at most 3.5 ms of it, once the files are here, so the login screen may be silent for its first seconds (`Module.muWaitingSounds` in the browser console counts the sounds still waiting, and the log says `Web audio: N sounds that waited for their files loaded in M frames` once none waits); where a part fails, the game reads its files one by one. The Modern theme (`Data/Interface/RmlUi/themes/modern`, about 1 MB of the interface's files) is a part of its own, `startup-modern-theme` (`startup.json` part `desktop`): a computer downloads and waits for it as before, a phone or tablet, which always plays the legacy theme, leaves it out; its `theme.ini`, `tokens.ini` and `base.rcss`, which the theme list reads, stay in the interface's part. A pack's download (the startup parts, the late pack, the map packs and their indexes) that gets no byte for 20 s (`index.html` `PACK_STALL_MS`; a wait the busy server asked for and a time the page was held, a hidden tab or a frozen phone page, don't count) stops and is read once more, the loading line saying "Slow network, trying again" (round 31): a phone's weak line could stop delivering without closing the connection, and the loading screen stayed up for good. |
| Map extras, model groups | `tools/web/make_map_files.py`, `tools/web/model_textures.py`, `src/web/map-files.txt`, `src/web/model-files.txt` | Against freezes on phones (2026-11-10): the game waits for every file no pack holds, so a monster seen for the first time cost about 20 downloads in a row. `map-files.txt` (`<pack number> <path>`) names what a map needs outside its own folders: the models, textures and sounds of the monsters and NPCs the server spawns there, the minimap, the map name image and the colour grading. `make_startup_pack.py --maps` puts them into `packs/worldN`; a file in more than 12 packs belongs in `late-files.txt` instead (the script prints those). `model-files.txt` (`<the model's path> <a file's path>`) becomes `startup.json` `groups`: for a model that comes from the network after all (events, summons), `fetch-backend.js` starts all its files together at the first read (Chromium; the page-thread reads of iPhone do not use it). Both lists are generated, like this: export the spawns (query in the docstring of `make_map_files.py`), build with `-DMU_WEB_FILE_TRACE` in `WebFileSystem.cpp`, enter the game, call `WebAssembly.promising(wasmExports.MuWeb_TraceMonster)(type)` for every monster number (it returns the model index and the opened paths, one a line) and save `{type: [model, path, …]}` as JSON, then run `make_map_files.py --root <Data parent> --spawns … --trace … --out src/web/map-files.txt --models-out src/web/model-files.txt`. Monsters that open nothing outside their own map get their model and its textures from the BMD file. Rerun it when spawns or monster models change; a stale list only means those files download one by one again. The same run with `--monsters-out src/bin/Data/Local/MapMonsters.txt` also writes the monster preload list (in the startup pack, `src/web/startup-files.txt`: the browser client preloads on a computer, not on a phone or tablet, `UI::Mobile::IsHandheld`; `<map> <monster>`, the spawns without types whose model file is missing; `git add -f`, `src/.gitignore` skips `*.txt`): on a map change `Engine/Monsters/MonsterPreload.cpp` creates and at once deletes each of the map's types under a key the server never sends, so their models, textures and sounds load behind the loading screen instead of the first time one shows (up to 1.5 s there, the rest one type a frame during the loading countdown; at most 40 types and 256 MiB of textures a map). `config.ini` `[Render] PreloadMonsters=0` turns it off; the log (`data`) has a `Monster preload: map N, …` line a map and a `late model load: <model> X ms` line for every model that still loaded in the game. |
| Sounds | `Core/Platform/Audio/MiniAudioBackend.cpp`, `Audio/MapSoundSlots.*` | The browser loads a sound effect at its first play, not when the game asks for it (`LoadsAtFirstPlay`, round 34): many are never played, and each one decoded keeps its samples in the page's memory. The interface's clicks and the hero's swings and hits (`EagerSounds`, 18 sounds) load at once, so the first click or blow is never late, and so does a sound whose file only the web server has (in no pack), so its first play doesn't wait for a download. A put-off sound whose file is still on the server by its first play (its deferred part failed) waits instead and loads between frames like the sounds waiting for their part (`WaitForServerCopy`); that play isn't heard. The first sound loaded at its play says so in the log (`Web audio: <file> loaded at its first play (playing)`); `Module.muSoundFilesLoaded` and `Module.muSoundLoadsPutOff` in the browser console count the loads that read their file and those put off (login scene: 18 and 189, was 207 and 0). A world change unloads the sounds the old map loaded for itself that the new one doesn't load (`MapSoundSlots`, from `MapManager.cpp` `LoadWorld`; `UnloadUntilPlayed`): their samples go and each waits for its next play again, as after its first load, so a monster whose sounds another map's load loads still sounds on the new map (Kanturu's in the Refinery Tower, the Dark Elf's in Balgass' Refuge, Devil Square's from other maps); the ones the game plays on other maps too (the siege skills, Crywolf's Dark Elf, the third class quest's fire pillar, ...: `SharedMapSlots`) and the ones loaded at once (the eager ones, a file only the web server has) stay. The PC loads every sound when asked and keeps them all, as before. Effects skip miniaudio's pitch stage, and a 2D one also its spatializer on mono or stereo output (`SoundEffectFlags`). |
| Service worker | `src/web/sw.js` | Keeps the game's files on the device: Main.js, Main.wasm and the files the game downloads one by one are asked for as `path?v=<hash>` (the page, `fetch-backend.js`), which it answers from the browser's storage (`mu-web/files`) once downloaded, cutting the game's byte ranges from the whole file; a release that changes a file changes its URL. Packs and everything else go to the network as they would without it. With no connection the page shows a short note. `?nosw` removes it and its files. "Download the whole game" (footer, ⋮ menu on phones) says in its title how many of the game's files the device keeps (no percent on the button while idle: a PC takes a map's pack only on entering the map, so it stayed at 98 %), shows a percent while it runs, and downloads the rest at once on any network; the choice is kept (`mu-web/full-download`), so later visits fetch a release's new files at the start, and a tap while it runs stops it. Phones and tablets also choose on the Play card, beside Install: Lite (as before) or Full (the files and every map's pack, `mu-web/map-packs`); the installed app shows that choice once, until it is made. Without it, computers download everything in the background and phones only on Wi-Fi and only what comes into sight (`index.html` `downloadRestInBackground`). |
| Device | `index.html` `detectDevice`, `Core/Platform/web/WebDevice.*` | Phone, tablet or computer, decided before the page is drawn: the browser's own word (client hints "mobile"), the user agent (iPhone, Android with or without "Mobile", iPad), an iPad that calls itself a Mac, or a touch screen with no mouse (a phone below 600 CSS px on the short side). Phones and tablets get the touch page and the game reads `Module.muDevice` from its first frame (`mu::web::IsTouchDevice()`), for its touch controls. Both logs say which and why ("Device: phone (…)", "Browser device: phone, played by touch"). `?phone`, `?tablet` or `?desktop` decides it on any device. |
| File list | `cmake/WriteWebFileList.cmake` | `files.txt`, every file the browser may read; `make_startup_pack.py` adds the packs it writes. |
| Network | `Core/Platform/web/WebNetwork.*`, `WebPacketWriting.h` | The C# ClientLibrary's exports in C++: WebSocket connections to `ws/<port>` beside the page (`/play/ws/<port>` for a page at `/play/`), the hand-written sends, and the `Send<Packet>` functions generated by `tools/web/gen_web_packets.py` from OpenMU's packet XML (checked against `source/Dotnet/PacketBindings_*.h`). `PlatformLibrary.cpp` hands them out for "MUnique.Client.Library". |
| Encryption | `Core/Platform/web/MuPacketCrypto.*` | Xor32 and SimpleModulus as OpenMU's network library does them; `crypto-test/` checks it byte for byte. |
| Packet test | `tools/web/packet-test/` | Checks every generated `Send<Packet>` byte for byte against the desktop library's (`run.sh`, about 15 s; see its README). |
| Shaders | `src/shaders/compiled/*.wgsl`, `Core/Platform/web/RmlUiShadersWgsl.h` | WGSL from the SPIR-V blobs (see below). |
| RmlUi shaders | `Core/Platform/web/RmlUiGpuShaders.cpp` | RmlUi's SDL_GPU renderer asks for SPIR-V; the build redirects its two calls here, which hand out the WGSL version by the SPIR-V's hash. |
| Desktop-only libraries | `Core/Platform/web/include`, `TurboJpegShim.cpp`, `CurlFileDownloaderWeb.cpp`, `PlatformCryptoWeb.cpp` | libjpeg-turbo through SDL_image; no downloads. The saved login (Remember me, Save password) is encrypted with a key of its own in the browser's storage (`mu-web/login-key`), see `PlatformCryptoWeb.cpp`. |
| Resolution | `index.html` `muDisplay`, `Core/Platform/web/WebDisplay.*`, `Winmain.cpp` `MuWebFollowPageSize`, `MuWebDisplayResolutions` | Options has "Auto" first, the default: the game takes the game area's size in the screen's real pixels (devicePixelRatio), so the picture is drawn 1:1, and draws its interface that many times larger (the content scale, as on a desktop display at 125 or 150 %). It follows window resizes, Fullscreen and browser zoom; while a window is being resized the canvas follows at once and the game's size once the size holds still (120 ms on a computer, 200 ms on a phone), as each new size rebuilds the game's frame buffers. The footer's Quality caps the pixels: High 2560x1440 (phones 1.5 million), Medium 1920x1080 (0.75 M), Low 1280x720 (0.4 M); never below 640x480. Lowest has Low's pixels and also turns Options' six effect and shadow settings and the Sun shadows off (`Winmain.cpp` `MuWebFollowLowestQuality`); the player's own come back with another quality (kept meanwhile in `mu-web/effects-before-lowest`). Weak phones start at Lowest until a quality is picked: ARM Mali Bifrost or Midgard, Adreno 5xx or older, PowerVR, or 2 GB of memory or less (`index.html` `weakPhoneGpu`; `?weakphone` tries it anywhere). `?q=high\|medium\|low\|lowest` sets it, `?dpr=N` stands in for the screen's ratio, `?reset` forgets both. A size picked in Options (the usual sizes up to the screen's pixels, plus the one that fills the window exactly) turns "Auto" off and is scaled to the window, keeping its shape; the browser keeps the choice (`mu-web/resolution`, `mu-web/quality`). |
| Settings | `index.html` `saveConfig`, `WebFileSystem.cpp` `MuWeb_MergeSavedConfig` | config.ini (resolution, volume, …) is kept in the browser's storage (`mu-web/config.ini`) and comes back on the next visit, with the server copy's `[CONNECTION SETTINGS]`. |
| Frame pacing | `Winmain.cpp` `WaitForBrowserFrame`, `SceneCore.cpp` `WaitForNextActivity` | After each frame the game hands the browser a turn and keeps to about 60 frames a second (no cap while loading). `sleep_for` and `yield` would spin without letting the browser deliver network messages. Options' FPS Limit offers 25, 30 and 60 in the browser (never under 25, the game's reference rate: an old saved 24 runs as 25). A page in the background, or a phone upright under "Turn your phone sideways" (`Module.muCovered`), runs at 25 and draws nothing (the log says `Not drawn while hidden: N frames` or `... covered ...` when it is seen again); a phone or tablet in the world nobody touched for 30 s runs at 30 (a finger or pad button held down, however still, counts as a touch; `Idle: 30 fps`, `Idle ended`; `Module.muFramePace.idle`), and the page's automatic Quality leaves such times out of its measure. |
| Threads | `src/CMakeLists.txt` `-sPTHREAD_POOL_SIZE=8`, `Core/Platform/web/WebThreads.*` | The page starts 8 thread workers with the game, so a thread the game starts gets one at once. `Module.muThreadWorkers` in the browser console gives the workers running, the unused ones and the most running at once so far (a phone's login scene: 2, 6 and 2; Lorencia and Devias the same), and the log a `Web threads: N running, M unused (most running at once so far: P)` line when that changes, at most once a minute. The pool stays at 8 although 2 run at once: the in-game shop's script download (`GameShop` `ListManager` `FileDownLoad`) starts a thread and waits for it on the game's thread, and a worker created only then can't start while that thread waits. |

## Shaders

The renderer's SPIR-V blobs become WGSL with naga; the SDL WebGPU backend's binding layout differs
from SDL's SPIR-V one, so `wgsl-convert.mjs` renumbers the bindings first and drops naga's Y flip.
It also declares storage buffers as plain arrays instead of naga's one-member struct around the
array: Safari couldn't compile the bone shaders with that struct (Safari 27, Mac, 2026-10-29).

```bash
node tools/web/spirv-to-wgsl.mjs <naga-wasm folder> src/shaders/compiled src/shaders/compiled/*.spv
node tools/web/rmlui-shaders-to-wgsl.mjs <naga-wasm folder>   # writes RmlUiShadersWgsl.h
```

RmlUi's blur shaders use array varyings naga rejects; `rmlui-wgsl/` holds hand-written versions.

Desktop-only shaders (`MU_DESKTOP_ONLY_SHADER_STAGE_NAMES` in `CMakeLists.txt`: ambient particles, torch lights)
have no WGSL and the web build doesn't copy them; leave their `.spv` out of the command above (naga can't convert
`terrain_lights_shadow.frag`). A new shader the browser never loads goes on that list.

Soft clip: the world shaders cut off what is nearer than one unit with a clip distance, a WebGPU
feature ARM Mali phones (the Pixel 9) don't have. `spirv-to-wgsl.mjs` also writes a `*_softclip`
copy of the three vertex shaders that write it and of the three fragment shaders paired with them
(`wgsl-soft-clip.mjs`): the vertex shader hands the clip value on as a varying and the fragment shader
drops the pixel where it's below zero. The page tells the game whether the card has the feature
(`Module.muClipDistances`), and the renderer loads the copies without it (`SoftClipShaders.*`,
the log says "clip distances: no, soft clip shaders"). `index.html?softclip` takes them on any card.
To rewrite only the copies from the checked-in WGSL:

```bash
node tools/web/wgsl-soft-clip.mjs src/shaders/compiled
```

Depth clamp: the pipelines clamp depth, as on every other platform, where the card has WebGPU's
`depth-clip-control`. ARM Mali Bifrost phones (a Galaxy Note 10 Lite, 2026-10-30) don't, and the game clips
depth there instead, as the original OpenGL game did (`Module.muDepthClamp`; the log says "depth clamp: no,
depth clipped"). `index.html?nodepthclamp` clips it on any card.

iPhone and iPad: every browser there is Safari's WebKit, and the game needs iOS 27 or later (JSPI came with
Safari 27; WebGPU with iOS 26). Their Safari still says "iPhone OS 18_…" in the user agent on iOS 27, so the
page tells iOS users to update by what the browser lacks, not by that number. iPhones have no WebGPU
`float32-filterable` (an iPhone 13 on iOS 27.2, 2026-10-30), which the game doesn't need (the SDL patch below).

## The SDL patch

`patches/sdl-webgpu.patch` (MU Moldova changes to the fork; each is commented in place):

- Prefer the canvas's own format (RGBA8) for the swapchain, so pipelines and passes agree.
- `WEBGPU_Cancel` implemented (it asserted).
- Frames draw into a backbuffer that Submit copies into the canvas: a canvas texture is only valid
  until the page yields, and the game yields mid-frame.
- Texture uploads honour `pixels_per_row`/`rows_per_layer`: the game pads rows to 256 bytes, and
  textures whose width isn't a multiple of 64 (most of the interface) came out scrambled.
- GPU waits yield through a `MessageChannel` message instead of a timer, which browsers stretch to
  4 ms or more: texture loading went from 18 s to 1.4 s. After 100 ms a wait falls back to timers.
- A window without area (a hidden page laid out at 0x0) skips frames instead of creating 0x0
  textures, and `WaitAndAcquireSwapchainTexture` no longer waits forever for one.
- A key event claims keyboard focus when SDL lost it, or typed text was dropped.
- `DepthClipControl` is optional: requested where the adapter has it and the app leaves
  `FEATURE_DEPTH_CLAMPING` on; without it pipelines clip depth (ARM Mali Bifrost phones lack it).
- `Float32Filterable` is optional too: iPhones don't have it (an iPhone 13 on iOS 27.2, 2026-10-30), and the
  game makes no 32-bit float texture (bloom is 16-bit float, which every card filters). Without it SDL
  can't filter or blend RGBA32Float, which the game never asks for.
- Fewer calls into the page per frame (each WebGPU call costs; a phone feels it most). Measured in Lorencia on
  2026-10-29: 915 draws a frame set 4 bind groups each (3,660 calls) and wrote 736 uniform blocks one call each.
  - A draw sets only the bind groups whose bindings changed, and not when the same group and offsets are
    already set in the pass; the same for vertex and index buffers.
  - Uniform data pushed into a command buffer is collected per uniform buffer and written with one call each
    at submit, instead of a `malloc` and a `writeBuffer` per push.
  - Mapping a transfer buffer with `cycle` no longer clears the whole buffer: the game maps one with `cycle`
    for each upload, and the clearing took a few per cent of every frame.
  - The bind group cache hashes its key (64 ids) a word at a time instead of a byte at a time: 512 steps per
    lookup took 5 % of a phone's frame (2026-11-03).
- Bind groups match the shader (the sun shadows came out black, 2026-11-08):
  - A group holds only the textures and buffers its shader declares. A texture the game left bound in slot 1
    for an earlier draw made the group for a one-texture shader fail.
  - The cache key includes the layout, so two shaders with the same bindings but different layouts don't share
    a group.
- Blend constants are passed as {r, g, b, a} (they were {a, r, g, b}). The game doesn't use them yet.
- Fences (Enhanced graphics crashed or froze the tab, 2026-10-22; found with AddressSanitizer, see below):
  - `SubmitAndAcquireFence` read the queue from the command buffer that Submit had just freed.
  - `GenerateMipmaps` freed its temporary texture while the command buffer still tracked it.
  - The work-done callback wrote through the fence pointer it kept, after the fence could be freed. It does nothing now: `QueryFence` takes the state from WaitAny's `completed` flag.
  - A frame's fence is registered after its submit, so it can't signal early.
  - `WaitForGPUIdle` uses a fence of its own instead of one re-registered on every submit, which left registrations pending forever.
  - Waiting for several fences counts each one once.

The game itself builds all mip chains on the CPU in the browser (`GlobalBitmapLoad.cpp` `PlanMipLevels`). With the GPU path the heap still got corrupted where AddressSanitizer couldn't see it; Emscripten's WebGPU port isn't instrumented.

To check memory safety, build a second tree with AddressSanitizer: `-fsanitize=address` in the C, C++ and linker flags, plus `-sINITIAL_MEMORY=1GB` for the linker, in its own build folder. Then serve it with `serve-web.py --root <its src folder> --port 8091`. It runs many times slower, but reports the first bad access with the stacks of the allocation and the free.

## Gameplay checked in Chrome (2026-10-22)

Against the throwaway server, two tabs at once (test2 and test3, characters made GMs for `/teleport`):
login, character selection, walking, warps through the M window (Lorencia → Noria, the new map's files load in a few
seconds), combat and kills with experience, the wizard's Energy Ball, MU Helper (Home; settings on Z), zen and item drops,
an NPC shop (Potion Girl Amy: buying an apple took 20 zen and grew the stack), public chat in English and Russian,
whispers between the tabs, sound (the audio context runs after the first click; the login music measured RMS 0.07).
Then, with the server add-on loaded: MU Helper picking up zen and an item (each pickup answered, the item in its
inventory slot), a party (`/party` with the other player one tile away, accepted in the other tab, both party lists
shown), and moving an item in the inventory (the server confirmed the move).
On 2026-10-23, rebased onto the deploy 11 client (`mu-moldova` fbbd471) and against the live add-on and rules: the
character window's advanced stats tab, the jewel bank (deposit of 8 Jewels of Bless), and MU Helper combat with pickups.

Driving the game from a script has limits that real players don't hit:
- The game reads keys once per frame, so a key pressed and released within one frame is missed: hold keys ~150 ms.
- Synthetic `mousemove`/`pointermove` events don't move the game's cursor (Chrome DevTools-protocol mouse events, as the
  Claude in Chrome extension sends them, do), so hovering and selecting players or NPCs needs real mouse events.
- A synthetic `pointerdown`/`pointerup` pair walks the character but doesn't reach the inventory: picking up and
  placing items needs DevTools-protocol clicks.
- The extension types non-Latin text in a way that doesn't reach SDL; `keypress` events with a `charCode` do.
- The throwaway server needs the MU Moldova add-on: `season3.sql` switches off OpenMU's pickup, NPC dialog and buff
  handlers that the add-on replaces. Without it the client sends pickups and nothing answers.

## When the game fails in the browser

`index.html` catches a WebAssembly error, shows "The game stopped" with Reload and "Reset settings and reload", and stops calling into the game. A failure can leave a lock taken, and the next call from the page (saving settings, a key, a network message) would wait for it forever and freeze the tab. `?reset` clears the settings saved in the browser.

The game also sets `SDL_PROP_GPU_DEVICE_CREATE_WEBGPU_PSEUDOMAP_BUFFERS_SMALLER_THAN_N_MB` to 256 MB
(the backend reads it in bytes), so its vertex stream is written through the queue instead of
mapped, which waited for the GPU every frame.
The stream's buffers start at 4 MB in the browser (64 MB on desktop) and double when a frame needs more:
the backend keeps a CPU copy of the transfer buffer and cycles several GPU instances of both buffers, and
six of 64 MB took 384 MB of GPU memory for the 0.6 MB a frame in Lorencia stages (2026-11-09).

## Running from a folder (https://skynet-mu.net/play/)

The page works from any folder: its files, the startup pack and the bridge (`ws/<port>`) are all
found beside the page. Emscripten's fetch backend resolves a relative base against the site's root,
so `WebFileSystem.cpp` gives it the page's folder as an absolute URL; with "." a page at `/play/`
fetched `/Data/...`.

Chrome may keep a page the player left frozen in its back/forward cache, sockets open, and the
browser still answers WebSocket pings for it: the character stayed "already connected". The page
closes its sockets on `pagehide` and reloads if Chrome brings it back. MU Moldova's server side
(`server/web/serve-web.py`) pings every 20 s and drops a connection after a minute without an
answer (a lost network); OpenMU itself drops a client that stops sending its heartbeat.

## Known gaps

- Every browser player reaches OpenMU from the bridge's address, so per-address limits and bans
  apply to all of them at once.
- The friend list's chat windows connect to the chat server on 45980 (`ChatServerPort` in
  `UI/Social/SocialWindowManager.cpp`; 55980 until 2026-11-21, where nothing listens). MU Moldova's
  bridge relays it since then (`--ports` in the server's `docker-compose.signup.yml`); with an older
  list a room says the chat server is unavailable and locks its line. Whispers and the normal chat
  use the game server.
- Phones: iOS browsers all use WebKit, which has no JSPI, so iPhones can't run it. Android Chrome
  has what the game needs (Mali cards through the soft clip shaders) and the page is laid out for
  phones in landscape, but there are no touch controls yet (right-click, hotkeys) and the interface
  is drawn for 1024x768.
- Files outside the packs (monsters, sounds) still download one by one when first read; the service
  worker keeps them on the device afterwards.
- Saved passwords and the in-game downloader are off in the browser.
- A synthetic click (down and up in the same frame) doesn't walk; a real mouse press does.
