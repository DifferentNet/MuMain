#pragma once

// Web build only. The page's thread workers: Emscripten's pool of -sPTHREAD_POOL_SIZE workers
// (src/CMakeLists.txt), started before main, each one running a thread or waiting unused.
namespace mu::web
{
// Starts watching the workers: the most running a thread at once is noted at each thread's start, and once a
// minute at most, where the counts changed, the page's log says "Web threads: <n> running, <m> unused (most
// running at once so far: <p>)", so a session's log shows how many the pool needs. Module.muThreadWorkers holds
// the latest counts and that peak for the browser console. Call it once, on the page's thread, before the
// game starts its threads.
void WatchThreadWorkers();
} // namespace mu::web
