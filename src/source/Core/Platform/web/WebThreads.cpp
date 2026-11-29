// Web build only: see WebThreads.h.

#include "Core/Platform/web/WebThreads.h"

#include <emscripten.h>

namespace
{
// How often the counts are looked at, and the least time between two log lines.
constexpr int LookMs = 1000;
constexpr int LogMs = 60000;

// PThread (Emscripten's runtime) keeps the running workers by thread (pthreads) and the waiting ones
// (unusedWorkers). A thread asks the pool for its worker in getNewWorker, before it is listed as running:
// wrapped, it notes the peak at every start, so a thread living less than LookMs still counts.
// Every thread start goes through the wrapper, so it is put in only when the runtime has all three, and the
// counting never throws: whatever happens to it, the real getNewWorker runs.
EM_JS(void, MuWeb_WatchThreadWorkers, (int lookMs, int logMs), {
    if (typeof PThread === "undefined" || Module["muThreadWorkers"])
        return;
    if (typeof PThread.getNewWorker !== "function" || !PThread.pthreads || !Array.isArray(PThread.unusedWorkers))
    {
        out("Web threads: not counted (this runtime keeps its workers in other fields)");
        return;
    }
    const state = {running : 0, unused : 0, mostRunning : 0};
    Module["muThreadWorkers"] = state;
    const look = (starting) => {
        try
        {
            state.running = Object.keys(PThread.pthreads).length;
            state.unused = PThread.unusedWorkers.length;
            state.mostRunning = Math.max(state.mostRunning, state.running + starting);
        }
        catch (e)
        {
        }
    };
    const getNewWorker = PThread.getNewWorker;
    PThread.getNewWorker = function() {
        look(1);
        return getNewWorker.apply(this, arguments);
    };
    let logged = "";
    let loggedAt = -Infinity;
    const note = () => {
        try
        {
            look(0);
            const line = state.running + " running, " + state.unused + " unused (most running at once so far: " +
                         state.mostRunning + ")";
            if (line === logged || performance.now() - loggedAt < logMs)
                return;
            logged = line;
            loggedAt = performance.now();
            out("Web threads: " + line);
        }
        catch (e)
        {
        }
    };
    note();
    setInterval(note, lookMs);
});
} // namespace

void mu::web::WatchThreadWorkers()
{
    MuWeb_WatchThreadWorkers(LookMs, LogMs);
}
