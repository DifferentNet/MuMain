// MapSoundSlots: the sound slots a world change releases (CMapManager::LoadWorld, ReleaseSoundsOfLeftMap).

#include "App/stdafx.h"

#include <algorithm>
#include <vector>

#include "doctest.h"

#include "Audio/MapSoundSlots.h"

namespace
{
bool Holds(const std::vector<ESound>& slots, ESound slot)
{
    return std::find(slots.begin(), slots.end(), slot) != slots.end();
}

// One map's load: the slots it loads, and the slots the change to it releases.
std::vector<ESound> LoadMap(Audio::MapSoundSlots& slots, const std::vector<ESound>& loads)
{
    slots.BeginMapLoad();
    for (const ESound slot : loads)
    {
        slots.NoteLoad(slot);
    }
    return slots.EndMapLoad();
}
} // namespace

TEST_CASE("MapSoundSlots: the first map releases nothing")
{
    Audio::MapSoundSlots slots;
    CHECK(LoadMap(slots, {SOUND_WIND01, SOUND_RAIN01}).empty());
}

TEST_CASE("MapSoundSlots: a world change releases the old map's slots the new map doesn't load")
{
    Audio::MapSoundSlots slots;
    (void)LoadMap(slots, {SOUND_WIND01, SOUND_RAIN01});

    const std::vector<ESound> released = LoadMap(slots, {SOUND_RAIN01, SOUND_FOREST01});
    CHECK(released.size() == 1);
    CHECK(Holds(released, SOUND_WIND01));

    const std::vector<ESound> releasedNext = LoadMap(slots, {});
    CHECK(releasedNext.size() == 2);
    CHECK(Holds(releasedNext, SOUND_RAIN01));
    CHECK(Holds(releasedNext, SOUND_FOREST01));
}

TEST_CASE("MapSoundSlots: a slot released once is not released again")
{
    Audio::MapSoundSlots slots;
    (void)LoadMap(slots, {SOUND_WIND01});
    CHECK(LoadMap(slots, {}).size() == 1);
    CHECK(LoadMap(slots, {}).empty());
}

TEST_CASE("MapSoundSlots: a slot also loaded outside a map's load stays")
{
    Audio::MapSoundSlots slots;
    slots.NoteLoad(SOUND_DUNGEON01);
    (void)LoadMap(slots, {SOUND_DUNGEON01, SOUND_WIND01});

    const std::vector<ESound> released = LoadMap(slots, {});
    CHECK(released.size() == 1);
    CHECK(Holds(released, SOUND_WIND01));
}

TEST_CASE("MapSoundSlots: the siege skills' sounds, played on every map, stay")
{
    Audio::MapSoundSlots slots;
    (void)LoadMap(slots, {SOUND_BCS_RUSH, SOUND_BMS_STUN, SOUND_DEATH_BUBBLE});
    CHECK(LoadMap(slots, {}).empty());
}

TEST_CASE("MapSoundSlots: Crywolf's Dark Elf and the third class quest's fire pillar, played on other maps, stay")
{
    Audio::MapSoundSlots slots;
    (void)LoadMap(slots, {SOUND_CRY1ST_DARKELF_MOVE1, SOUND_CRY1ST_DARKELF_SKILL2, SOUND_CRY1ST_BALGAS_MOVE1});
    const std::vector<ESound> released = LoadMap(slots, {SOUND_3RD_CHANGE_UP_BG_FIREPILLAR});
    CHECK(released.size() == 1);
    CHECK(Holds(released, SOUND_CRY1ST_BALGAS_MOVE1));
    CHECK(LoadMap(slots, {}).empty());
}

TEST_CASE("MapSoundSlots: MAX_BUFFER, no slot, is left out")
{
    Audio::MapSoundSlots slots;
    (void)LoadMap(slots, {MAX_BUFFER});
    CHECK(LoadMap(slots, {}).empty());
}
