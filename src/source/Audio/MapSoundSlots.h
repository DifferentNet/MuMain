#pragma once

#include "Audio/DSPlaySound.h"

#include <bitset>
#include <vector>

namespace Audio
{
// The sound slots a map loads for itself (CMapManager::Load), so that a world change can unload the ones
// the new map doesn't load (UnloadMapSound: on the web they load again at their next play, since the new
// map may still play them): nothing else does, and each stayed decoded until the game closed. A slot the
// game also loads outside a map's load (OpenSounds' thunder, say), and the map slots other maps play too
// (SharedMapSlots), are never unloaded here.
class MapSoundSlots
{
public:
    [[nodiscard]] static MapSoundSlots& Instance();

    MapSoundSlots();

    // The loads from here to EndMapLoad are the slots of the map being loaded.
    void BeginMapLoad();
    // A slot loaded (LoadWaveFile): the map's between BeginMapLoad and EndMapLoad, the game's own otherwise.
    void NoteLoad(ESound slot);
    // Ends the map's loads: the slots the previous map loaded that this one didn't, to unload (UnloadMapSound).
    [[nodiscard]] std::vector<ESound> EndMapLoad();

private:
    using Slots = std::bitset<MAX_BUFFER>;

    Slots m_mapSlots;     // the current map's
    Slots m_loadingSlots; // loaded since BeginMapLoad
    Slots m_keptSlots;    // never released: SharedMapSlots and the slots loaded outside a map's load
    bool m_loading = false;
};
} // namespace Audio
