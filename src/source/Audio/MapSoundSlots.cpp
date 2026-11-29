#include "stdafx.h"

#include "MapSoundSlots.h"

#include <array>

namespace
{
// Slots a map loads for itself that the game plays on other maps too: the siege skills' sounds (castle
// siege map, the skills used anywhere), the Phoenix Soul Star's swing (Empire Guardian), Hellas' death
// bubble particle, Crywolf's Dark Elf (also in the third class quest's maps, GM3rdChangeUp.cpp) and that
// quest's fire pillar (also in Empire Guardian, GMEmpireGuardian2.cpp). Each stays loaded once its map
// loaded it, as before.
constexpr std::array<ESound, 23> SharedMapSlots = {
    SOUND_BMS_STUN,
    SOUND_BMS_STUN_REMOVAL,
    SOUND_BMS_MANA,
    SOUND_BMS_INVISIBLE,
    SOUND_BMS_VISIBLE,
    SOUND_BMS_MAGIC_REMOVAL,
    SOUND_BCS_RUSH,
    SOUND_BCS_JAVELIN,
    SOUND_BCS_DEEP_IMPACT,
    SOUND_BCS_DEATH_CANON,
    SOUND_BCS_ONE_FLASH,
    SOUND_BCS_SPACE_SPLIT,
    SOUND_BCS_BRAND_OF_SKILL,
    SOUND_EMPIREGUARDIAN_DEFENDER_ATTACK02,
    SOUND_DEATH_BUBBLE,
    SOUND_CRY1ST_DARKELF_MOVE1,
    SOUND_CRY1ST_DARKELF_MOVE2,
    SOUND_CRY1ST_DARKELF_ATTACK1,
    SOUND_CRY1ST_DARKELF_ATTACK2,
    SOUND_CRY1ST_DARKELF_DIE,
    SOUND_CRY1ST_DARKELF_SKILL1,
    SOUND_CRY1ST_DARKELF_SKILL2,
    SOUND_3RD_CHANGE_UP_BG_FIREPILLAR,
};

bool IsSlot(ESound slot)
{
    const int index = static_cast<int>(slot);
    return index >= 0 && index < static_cast<int>(MAX_BUFFER);
}
} // namespace

namespace Audio
{
MapSoundSlots& MapSoundSlots::Instance()
{
    static MapSoundSlots slots;
    return slots;
}

MapSoundSlots::MapSoundSlots()
{
    for (const ESound slot : SharedMapSlots)
    {
        m_keptSlots.set(slot);
    }
}

void MapSoundSlots::BeginMapLoad()
{
    m_loadingSlots.reset();
    m_loading = true;
}

void MapSoundSlots::NoteLoad(ESound slot)
{
    if (!IsSlot(slot))
    {
        return;
    }
    if (m_loading)
    {
        m_loadingSlots.set(slot);
    }
    else
    {
        m_keptSlots.set(slot);
    }
}

std::vector<ESound> MapSoundSlots::EndMapLoad()
{
    const Slots leaving = m_mapSlots & ~m_loadingSlots & ~m_keptSlots;
    m_mapSlots = m_loadingSlots;
    m_loadingSlots.reset();
    m_loading = false;

    std::vector<ESound> release;
    release.reserve(leaving.count());
    for (int slot = 0; slot < static_cast<int>(MAX_BUFFER); ++slot)
    {
        if (leaving.test(static_cast<std::size_t>(slot)))
        {
            release.push_back(static_cast<ESound>(slot));
        }
    }
    return release;
}
} // namespace Audio
