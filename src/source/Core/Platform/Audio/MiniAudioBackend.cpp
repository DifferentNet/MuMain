#include "stdafx.h"

// MuAudio Abstraction Layer
// Implementation of MiniAudioBackend — miniaudio-based platform audio backend.
// See IPlatformAudio.h for the interface contract.

#include "MiniAudioBackend.h"
#include "Core/Platform/PathResolve.h"
#include "Core/Utilities/Log/MuLogger.h"
#include "Core/Platform/WinCompat.h"
#include "Core/Globals/_struct.h" // OBJECT forward decl — needed for void* → OBJECT* casts
#ifdef __EMSCRIPTEN__
#include "Core/Platform/web/WebFileSystem.h"

#include <emscripten.h>

#include <chrono>
#include <cstdio>
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <utility>

// S_OK, S_FALSE are now provided by PlatformTypes.h (via PCH)
#ifndef E_INVALIDARG
#define E_INVALIDARG 0x80070057L
#endif

namespace
{
std::string AudioPathToUtf8(const wchar_t* text)
{
#ifdef _WIN32
    if (text == nullptr)
    {
        return {};
    }

    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1)
    {
        return {};
    }

    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), size, nullptr, nullptr);
    result.pop_back();
    return result;
#else
    return mu_wchar_to_utf8(text);
#endif
}

// Asset paths (SFX filenames, MUSIC_* constants) use Windows-style backslashes.
void NormalizeSeparators(std::string& path)
{
    std::replace(path.begin(), path.end(), '\\', '/');
}

// The path miniaudio opens for a sound effect's file name: UTF-8 (miniaudio takes narrow char*), forward
// slashes (the names use Windows backslashes, e.g. L"Data\\Sound\\nBlackSmith.wav", which
// mu_wchar_to_utf8() keeps; on Windows forward slashes work the same) and, off Windows, the file's own
// spelling (MuResolvePath).
std::string SoundFilePath(const wchar_t* filename)
{
    std::string path = AudioPathToUtf8(filename);
    NormalizeSeparators(path);
#ifndef _WIN32
    path = MuResolvePath(path.c_str());
#endif
    return path;
}

// The sounds loaded as soon as the game asks, where the others wait for their first play
// (MiniAudioBackend::m_putOffUntilPlayed): the interface's clicks and the hero's own swings and hits, so
// that the first click or blow is never late.
constexpr std::array<ESound, 18> EagerSounds = {
    SOUND_CLICK01,
    SOUND_ERROR01,
    SOUND_MENU01,
    SOUND_INTERFACE01,
    SOUND_BRANDISH_SWORD01,
    SOUND_BRANDISH_SWORD02,
    SOUND_BRANDISH_SWORD03,
    SOUND_BOW01,
    SOUND_CROSSBOW01,
    SOUND_ATTACK_MELEE_HIT1,
    SOUND_ATTACK_MELEE_HIT2,
    SOUND_ATTACK_MELEE_HIT3,
    SOUND_ATTACK_MELEE_HIT4,
    SOUND_ATTACK_MELEE_HIT5,
    SOUND_ATTACK_MISSILE_HIT1,
    SOUND_ATTACK_MISSILE_HIT2,
    SOUND_ATTACK_MISSILE_HIT3,
    SOUND_ATTACK_MISSILE_HIT4,
};

bool IsEagerSound(int buf)
{
    return std::find(EagerSounds.begin(), EagerSounds.end(), static_cast<ESound>(buf)) != EagerSounds.end();
}

// A 2D sound plays at the listener, where miniaudio's spatializer changes nothing on mono or stereo output
// (no distance, no panning) but still costs a pass per voice; on more channels it spreads stereo
// differently from the plain channel conversion, so it stays there.
constexpr ma_uint32 MostChannelsWithoutSpatializer = 2;

// The flags of a sound effect's slots: decoded up front for low latency, and without miniaudio's pitch
// stage, as the game sets no pitch (miniaudio still resamples a sound whose rate differs from the engine's,
// ma_engine_node_init). Without the spatializer for a 2D sound (MostChannelsWithoutSpatializer).
ma_uint32 SoundEffectFlags(bool enable3D, ma_uint32 outputChannels)
{
    ma_uint32 flags = MA_SOUND_FLAG_DECODE | MA_SOUND_FLAG_NO_PITCH;
    if (!enable3D && outputChannels <= MostChannelsWithoutSpatializer)
    {
        flags |= MA_SOUND_FLAG_NO_SPATIALIZATION;
    }
    return flags;
}

// Same-track guard shared by PlayMusic()/StopMusic(). m_currentMusicName holds
// the separators-normalized track name, NOT the filesystem-resolved path: the
// guard runs every frame for many tracks from ManageBackgroundMusic(), so it
// compares against the raw name with the same normalization applied on the fly,
// without allocating or touching the filesystem.
bool IsSameMusicTrack(const std::string& identity, const char* name)
{
    size_t i = 0;
    for (; name[i] != '\0'; ++i)
    {
        const char c = (name[i] == '\\') ? '/' : name[i];
        if (i >= identity.size() || identity[i] != c)
        {
            return false;
        }
    }
    return i == identity.size();
}

#ifdef __EMSCRIPTEN__
// The page's count of the sounds that wait for their files: Module.muWaitingSounds in the browser
// console (0 where none waits or none ever did).
EM_JS(void, MuWeb_NoteWaitingSounds, (int count), { Module["muWaitingSounds"] = count; });

// The page's counts of the sound loads that read and decoded their file and of those put off until the
// sound's first play (MiniAudioBackend::LoadSound), for the browser console.
EM_JS(void, MuWeb_NoteSoundLoads, (double loaded, double putOff), {
    Module["muSoundFilesLoaded"] = loaded;
    Module["muSoundLoadsPutOff"] = putOff;
});
#endif
} // namespace

// ---------------------------------------------------------------------------
// Global backend pointer — nullptr until the game initialises audio, then set to
// new mu::MiniAudioBackend() and Initialize() called during game startup (MuMain.cpp).
// ---------------------------------------------------------------------------
mu::IPlatformAudio* g_platformAudio = nullptr;

namespace mu
{

// ---------------------------------------------------------------------------
// Destructor — ensure resources are released even if Shutdown() was not called
// ---------------------------------------------------------------------------
MiniAudioBackend::~MiniAudioBackend()
{
    if (m_initialized)
    {
        Shutdown();
    }
}

// ---------------------------------------------------------------------------
// Initialize — start the miniaudio engine
// Returns false (and logs) if ma_engine_init fails (e.g., no audio device on CI)
// ---------------------------------------------------------------------------
bool MiniAudioBackend::Initialize()
{
    if (m_initialized)
    {
        return true;
    }

    ma_result result = ma_engine_init(nullptr, &m_engine);
    if (result != MA_SUCCESS)
    {
        mu::log::Get("audio")->error("AUDIO: MiniAudioBackend::Initialize -- ma_engine_init failed ({})",
                                     static_cast<int>(result));
        return false;
    }

    m_decodedSounds.Attach(&m_engine);
#ifdef __EMSCRIPTEN__
    m_notePutOffLoad = true; // the session's first sound loaded at its first play says so in the page's log
#endif
    m_initialized = true;
    return true;
}

// ---------------------------------------------------------------------------
// Shutdown — release all loaded sounds and uninit the engine
// ---------------------------------------------------------------------------
void MiniAudioBackend::Shutdown()
{
    if (!m_initialized)
    {
        return;
    }

    // Release all loaded sound effect slots
    for (int buf = 0; buf < static_cast<int>(MAX_BUFFER); ++buf)
    {
        UnloadSlot(buf);
        m_putOffSounds[buf] = {};
        // Clear per-slot OBJECT* tracking to prevent dangling
        // pointers if the backend is restarted. Safe even if slot was never loaded.
        SetSoundObject(buf, nullptr);
    }

    ReleaseMusicStream();
    m_failedMusicNames.clear();
    m_decodedSounds.ReleaseAll();
#ifdef __EMSCRIPTEN__
    m_waitingSounds.Clear();
    MuWeb_NoteWaitingSounds(0);
    m_deferredFilesAtLastLook = static_cast<std::size_t>(-1);
    m_waitedSoundsLoaded = 0;
    m_waitedSoundFrames = 0;
    m_waitingMusicName.clear();
    m_waitingMusicPath.clear();
    m_notePutOffLoad = false;
#endif

    ma_engine_uninit(&m_engine);
    m_initialized = false;
}

// ---------------------------------------------------------------------------
// LoadSound — load a WAV/OGG sound file into polyphonic slots
// Each ESound slot gets MAX_CHANNEL (4) duplicate ma_sound instances for polyphony.
// Sound effects are decoded to PCM up front for low latency (SoundEffectFlags).
// 3D sounds also enable spatialization per slot.
// At effect volume 0, and on the web for all but EagerSounds, the load is put off until the sound's
// first play (m_putOffSounds, LoadPutOffSound).
// ---------------------------------------------------------------------------
void MiniAudioBackend::LoadSound(ESound buffer, const wchar_t* filename, int channels, bool enable3D)
{
    LoadSlot(static_cast<int>(buffer), filename, channels, enable3D, false);
}

void MiniAudioBackend::LoadSlot(int bufIdx, const wchar_t* filename, int channels, bool enable3D, bool played)
{
    if (!m_initialized || bufIdx < 0 || bufIdx >= static_cast<int>(MAX_BUFFER))
    {
        return;
    }

    // Reset slot state unconditionally before the unload block so that a failed load of the same
    // slot (partial channels) leaves the slot in a consistent clean state rather than holding
    // stale values.
    m_activeChannel[bufIdx] = 0;
    m_sound3DEnabled[bufIdx] = false;

    // Unload previously loaded sound at this slot; this also clears its object pointer, so
    // Set3DSoundPosition() cannot dereference one that belonged to the previous load lifetime.
    UnloadSlot(bufIdx);
    m_putOffSounds[bufIdx] = {};

    // At effect volume 0 the sound is only remembered: reading and decoding it (on the web downloading it
    // too) would be for nothing until the volume rises, and many are never played. PlaySound loads it then.
    if (m_sfxVolume <= 0.0f)
    {
        PutOffLoad(bufIdx, filename, channels, enable3D, false);
        return;
    }

    const std::string utf8Path = SoundFilePath(filename);
    // A sound without a file name goes on to its load, which fails and says so in the log, as before.
    const bool named = filename != nullptr && filename[0] != L'\0';
    if (!played && named && LoadsAtFirstPlay(bufIdx, utf8Path))
    {
        PutOffLoad(bufIdx, filename, channels, enable3D, true);
        return;
    }
#ifdef __EMSCRIPTEN__
    if (WaitForSoundFile(bufIdx, filename, utf8Path, channels, enable3D))
    {
        return;
    }
#endif

    if (m_decodedSounds.Acquire(utf8Path))
    {
        m_decodedSoundPaths[bufIdx] = utf8Path;
    }

    // Clamp channels to the array dimension
    const int numChannels = (channels > 0 && channels <= MAX_CHANNEL) ? channels : MAX_CHANNEL;
    if (!InitSlotChannels(bufIdx, filename, utf8Path, numChannels, enable3D))
    {
        ReleaseDecodedSound(bufIdx);
        return;
    }

    m_soundLoaded[bufIdx] = true;
    m_sound3DEnabled[bufIdx] = enable3D;
    m_activeChannel[bufIdx] = 0;
    // Record how many slots were actually initialised so that
    // PlaySound/StopSound/AllStopSound never touch uninitialized ma_sound handles.
    m_loadedChannels[bufIdx] = numChannels;
    m_loadedSounds[bufIdx] = {named ? filename : L"", channels, enable3D, false, true};
    ++m_soundFilesLoaded;
    NoteSoundLoads();
}

// Where m_putOffSounds holds the loads (the web), all wait for their first play but EagerSounds and, on the
// web, a sound whose file is only on the web server (in no pack, or its map's pack failed): that one loads
// now as before, so that its first play doesn't wait for a download. One whose file is still on its way
// with the startup pack's sounds waits too: its first play then waits for the file (WaitForSoundFile).
bool MiniAudioBackend::LoadsAtFirstPlay(int bufIdx, const std::string& path) const
{
    if (!m_putOffUntilPlayed || IsEagerSound(bufIdx))
    {
        return false;
    }
#ifdef __EMSCRIPTEN__
    return mu::web::WaitsForDeferredPart(path) || !mu::web::ReadsFromServer(path);
#else
    (void)path;
    return true;
#endif
}

void MiniAudioBackend::PutOffLoad(int bufIdx, const wchar_t* filename, int channels, bool enable3D, bool untilPlayed)
{
#ifdef __EMSCRIPTEN__
    if (m_waitingSounds.Remove(bufIdx))
    {
        MuWeb_NoteWaitingSounds(static_cast<int>(m_waitingSounds.Size()));
    }
#endif
    if (filename == nullptr || filename[0] == L'\0')
    {
        return;
    }
    m_putOffSounds[bufIdx] = {filename, channels, enable3D, false, untilPlayed};
    ++m_soundLoadsPutOff;
    NoteSoundLoads();
}

bool MiniAudioBackend::InitSlotChannels(int bufIdx, const wchar_t* filename, const std::string& path, int channels,
                                        bool enable3D)
{
    const ma_uint32 flags = SoundEffectFlags(enable3D, ma_engine_get_channels(&m_engine));
    for (int ch = 0; ch < channels; ++ch)
    {
        ma_result result =
            ma_sound_init_from_file(&m_engine, path.c_str(), flags, nullptr, nullptr, &m_sounds[bufIdx][ch]);

        if (result != MA_SUCCESS)
        {
            mu::log::Get("audio")->error(
                "AUDIO: MiniAudioBackend::LoadSound -- ma_sound_init_from_file failed for '{}' "
                "channel {} ({})",
                AudioPathToUtf8(filename), ch, static_cast<int>(result));
            // Uninit any channels already loaded for this slot
            for (int prev = 0; prev < ch; ++prev)
            {
                ma_sound_uninit(&m_sounds[bufIdx][prev]);
            }
            return false;
        }

        if (enable3D)
        {
            ma_sound_set_spatialization_enabled(&m_sounds[bufIdx][ch], MA_TRUE);
        }
    }
    return true;
}

bool MiniAudioBackend::LoadPutOffSound(int buf, bool looped)
{
    PutOffSound& putOff = m_putOffSounds[buf];
    if (putOff.file.empty())
    {
        return false;
    }
    if (m_sfxVolume <= 0.0f)
    {
        putOff.loop = putOff.loop || looped;
        return false;
    }
    const PutOffSound load = std::exchange(putOff, {});
#ifdef __EMSCRIPTEN__
    const bool waitsForServerCopy =
        load.untilPlayed && WaitForServerCopy(buf, load.file, load.channels, load.enable3D, load.loop || looped);
#else
    constexpr bool waitsForServerCopy = false;
#endif
    if (!waitsForServerCopy)
    {
        LoadSlot(buf, load.file.c_str(), load.channels, load.enable3D, true);
    }
#ifdef __EMSCRIPTEN__
    // A looped play asked for (while it was put off, or now) of a sound whose file is still on its way: its
    // waiting load keeps it, and LoadWaitingSounds starts it once the sound loads. The Blood Castle and Chaos
    // Castle ambience is asked for once, and was lost when the volume rose before the sounds' part came.
    if ((load.loop || looped) && !m_soundLoaded[buf])
    {
        (void)m_waitingSounds.SetLoop(buf, true);
    }
    if (std::exchange(m_notePutOffLoad, false))
    {
        std::printf("Web audio: %s loaded at its first play (%s)\n", AudioPathToUtf8(load.file.c_str()).c_str(),
                    m_soundLoaded[buf] ? "playing" : "waiting for its file");
    }
#endif
    return m_soundLoaded[buf];
}

void MiniAudioBackend::StartPutOffLoops()
{
    for (int buf = 0; buf < static_cast<int>(MAX_BUFFER); ++buf)
    {
        if (m_putOffSounds[buf].loop)
        {
            (void)PlaySound(static_cast<ESound>(buf), nullptr, true);
        }
    }
}

void MiniAudioBackend::NoteSoundLoads() const
{
#ifdef __EMSCRIPTEN__
    MuWeb_NoteSoundLoads(static_cast<double>(m_soundFilesLoaded), static_cast<double>(m_soundLoadsPutOff));
#endif
}

// ---------------------------------------------------------------------------
// PlaySound — start playback of a sound effect using round-robin channel selection
// Mirrors DSPlaySound.h PlayBuffer() signature exactly.
// Returns S_FALSE (not S_OK) when !m_initialized to signal a no-op to callers, matching
// !m_soundLoaded behaviour. Applies the 3D world position from pObject BEFORE calling
// ma_sound_start(), configuring all properties before starting per the correct miniaudio
// pattern -- otherwise the first mix tick on the audio thread renders at the default origin
// (0,0,0) instead of the correct spatial position. Also stops the channel with ma_sound_stop()
// before ma_sound_seek_to_pcm_frame() to prevent seeking a currently-playing channel (round-robin
// reuse of looping SFX slots), avoiding a pop/click artifact from seeking mid-mix.
// ---------------------------------------------------------------------------
bool MiniAudioBackend::PlaySound(ESound buffer, const void* pObject, bool looped)
{
    if (!m_initialized)
    {
        return false;
    }

    const int bufIdx = static_cast<int>(buffer);
    if (bufIdx < 0 || bufIdx >= static_cast<int>(MAX_BUFFER))
    {
        return false;
    }

    if (!m_soundLoaded[bufIdx] && !LoadPutOffSound(bufIdx, looped))
    {
        return false;
    }

    // At effect volume 0 a sound played once would only be mixed and resampled unheard: it is not started
    // (like the editor's mute). Looped sounds still start, so they are heard once the volume rises.
    if (!looped && m_sfxVolume <= 0.0f)
    {
        return false;
    }

    // Dedupe ambient/positional SFX: when a caller passes a 3D-anchored
    // pObject (the standard pattern for per-frame ambient triggers like
    // MapProcess::MoveObject -> BaseMap::PlayObjectSound -> PlayBuffer
    // (SOUND_X, pObject, false)), ignore the call if any channel is
    // already playing this sound. Without this guard, uncapped SDL3 GPU
    // frame rate produces 60-200 stop-seek-restart cycles per second on
    // each ambient SFX (canonical reproducer: Lorencia anvil sounding
    // "hundreds of times" instead of once per hammer cycle).
    //
    // Single-channel buffers also rely on DirectSound's already-playing
    // no-op behavior. Multi-channel event SFX continue to overlap through
    // their round-robin slots.
    if (m_loadedChannels[bufIdx] == 1 || pObject != nullptr || looped)
    {
        for (int existingCh = 0; existingCh < m_loadedChannels[bufIdx]; ++existingCh)
        {
            if (ma_sound_is_playing(&m_sounds[bufIdx][existingCh]))
            {
                return true;
            }
        }
    }

    // Round-robin channel selection — clamp to loaded channel count.
    // m_loadedChannels[bufIdx] >= 1 is guaranteed by the m_soundLoaded guard above.
    const int ch = m_activeChannel[bufIdx];
    m_activeChannel[bufIdx] = (ch + 1) % m_loadedChannels[bufIdx];

    ma_sound* pSound = &m_sounds[bufIdx][ch];

    // Stop the channel before seeking to avoid a seek-during-play race.
    // When all MAX_CHANNEL slots are busy (e.g. looping SFX), the oldest channel
    // is reused. Stopping first prevents a pop/click from seeking mid-mix.
    ma_sound_stop(pSound);

    // Seek to start so reused channels always play from the beginning.
    ma_sound_seek_to_pcm_frame(pSound, 0);

    // Configure all sound properties BEFORE starting — miniaudio audio thread
    // begins mixing immediately on ma_sound_start(), so any property set after
    // start() is subject to a data race on the first mix tick.
    ma_sound_set_looping(pSound, looped ? MA_TRUE : MA_FALSE);

    // Set 3D position BEFORE start() so the audio thread
    // never renders at the default origin (0,0,0) for even one mix tick.
    // OBJECT::Position is vec3_t (float[3]): [0]=X, [1]=Y, [2]=Z.
    // pObject is void* — cast to OBJECT* for position access.
    if (m_sound3DEnabled[bufIdx] && pObject != nullptr)
    {
        const auto* pObj = static_cast<const OBJECT*>(pObject);
        ma_sound_set_position(pSound, pObj->Position[0], pObj->Position[1], pObj->Position[2]);
    }

    // Store the object pointer for per-frame position updates in Set3DSoundPosition(). Only
    // track for 3D-enabled slots — mono/stereo SFX do not need per-frame position updates.
    // pObject may be nullptr (checked in Set3DSoundPosition).
    if (m_sound3DEnabled[bufIdx])
    {
        SetSoundObject(bufIdx, pObject);
    }

    // Apply stored SFX volume to newly-started effect
    ma_sound_set_volume(pSound, m_sfxVolume);

    ma_sound_start(pSound);

    return true;
}

// ---------------------------------------------------------------------------
// StopSound — stop all channels for the given sound slot
// ---------------------------------------------------------------------------
void MiniAudioBackend::StopSound(ESound buffer, bool resetPosition)
{
    if (!m_initialized)
    {
        return;
    }

    const int bufIdx = static_cast<int>(buffer);
    if (bufIdx < 0 || bufIdx >= static_cast<int>(MAX_BUFFER))
    {
        return;
    }

    if (!m_soundLoaded[bufIdx])
    {
        m_putOffSounds[bufIdx].loop = false;
#ifdef __EMSCRIPTEN__
        (void)m_waitingSounds.SetLoop(bufIdx, false);
#endif
        return;
    }

    // Iterate only the channels actually initialised.
    for (int ch = 0; ch < m_loadedChannels[bufIdx]; ++ch)
    {
        ma_sound* sound = &m_sounds[bufIdx][ch];
        // Callers stop sounds every frame that mostly are not playing (per-frame cost): a channel that
        // is not playing needs no stop, and a seek only when it is not at the start already.
        if (!ma_sound_is_playing(sound))
        {
            ma_uint64 cursor = 0;
            if (resetPosition &&
                (ma_sound_get_cursor_in_pcm_frames(sound, &cursor) != MA_SUCCESS || cursor != 0))
            {
                ma_sound_seek_to_pcm_frame(sound, 0);
            }
            continue;
        }
        ma_sound_stop(sound);
        if (resetPosition)
        {
            ma_sound_seek_to_pcm_frame(sound, 0);
        }
    }

    // Clear stale object pointer after stopping so Set3DSoundPosition() cannot
    // dereference a pointer to an object that has since been deleted (e.g. NPC despawn).
    // The slot remains loaded — m_soundLoaded stays true — so the next PlaySound()
    // call can reuse the slot without reloading. Per-frame position updates simply
    // skip this slot (m_soundObjects[bufIdx] == nullptr guard) until PlaySound() fires.
    SetSoundObject(bufIdx, nullptr);
}

// ---------------------------------------------------------------------------
// AllStopSound — stop all sound effects across all slots
// ---------------------------------------------------------------------------
void MiniAudioBackend::AllStopSound()
{
    if (!m_initialized)
    {
        return;
    }

#ifdef __EMSCRIPTEN__
    m_waitingSounds.ClearLoops();
#endif
    for (int buf = 0; buf < static_cast<int>(MAX_BUFFER); ++buf)
    {
        m_putOffSounds[buf].loop = false;
        if (m_soundLoaded[buf])
        {
            // Iterate only the channels actually initialised.
            for (int ch = 0; ch < m_loadedChannels[buf]; ++ch)
            {
                ma_sound_stop(&m_sounds[buf][ch]);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// ReleaseSound — unload a previously loaded sound from all its polyphonic slots.
// Called by game code (e.g., ZzzOpenData.cpp) when switching maps to free NPC/monster sounds.
// Added to IPlatformAudio to replace legacy DirectSoundManager::ReleaseBuffer().
// ---------------------------------------------------------------------------
void MiniAudioBackend::ReleaseSound(ESound buffer)
{
    const int buf = static_cast<int>(buffer);
    if (buf < 0 || buf >= static_cast<int>(MAX_BUFFER) || !m_initialized)
    {
        return;
    }

#ifdef __EMSCRIPTEN__
    if (m_waitingSounds.Remove(buf))
    {
        MuWeb_NoteWaitingSounds(static_cast<int>(m_waitingSounds.Size()));
    }
#endif
    m_putOffSounds[buf] = {};
    UnloadSlot(buf);
}

// ---------------------------------------------------------------------------
// UnloadUntilPlayed -- a world change's release of a sound the old map loaded for itself (MapManager.cpp,
// Audio::MapSoundSlots). A loaded sound that would wait for its first play if it were loaded now
// (LoadsAtFirstPlay: on the web, all but EagerSounds and the files only the web server has) lets its
// samples go and waits again, so its next play loads it once more. A map's Load() loads sounds the next map
// may still play (Kanturu's monsters in the Refinery Tower, the Dark Elf's in Balgass' Refuge, Devil
// Square's from other maps), and ReleaseSound silenced them for good. A put-off or waiting sound stays as
// it is. The PC (no LoadsAtFirstPlay) keeps every sound loaded, as before.
// ---------------------------------------------------------------------------
void MiniAudioBackend::UnloadUntilPlayed(ESound buffer)
{
    const int buf = static_cast<int>(buffer);
    if (buf < 0 || buf >= static_cast<int>(MAX_BUFFER) || !m_initialized || !m_soundLoaded[buf])
    {
        return;
    }
    PutOffSound load = m_loadedSounds[buf];
    if (load.file.empty() || !LoadsAtFirstPlay(buf, SoundFilePath(load.file.c_str())))
    {
        return;
    }
    UnloadSlot(buf);
    m_putOffSounds[buf] = std::move(load);
}

// ---------------------------------------------------------------------------
// UnloadSlot -- uninit a loaded slot's channels (only those LoadSound() initialised), let its
// samples go and reset the slot. Nothing for a slot that isn't loaded.
// ---------------------------------------------------------------------------
void MiniAudioBackend::UnloadSlot(int buf)
{
    if (!m_soundLoaded[buf])
    {
        return;
    }

    for (int ch = 0; ch < m_loadedChannels[buf]; ++ch)
    {
        ma_sound_uninit(&m_sounds[buf][ch]);
    }
    ReleaseDecodedSound(buf);

    m_soundLoaded[buf] = false;
    m_activeChannel[buf] = 0;
    m_sound3DEnabled[buf] = false;
    m_loadedChannels[buf] = 0;
    m_loadedSounds[buf] = {};
    SetSoundObject(buf, nullptr);
}

void MiniAudioBackend::SetSoundObject(int buf, const void* pObject)
{
    m_soundObjects[buf] = pObject;
    int& index = m_attachedSlotIndex[buf];
    if (pObject != nullptr && index < 0)
    {
        index = static_cast<int>(m_attachedSlots.size());
        m_attachedSlots.push_back(buf);
    }
    else if (pObject == nullptr && index >= 0)
    {
        // The last slot of the list takes the place of the one leaving it.
        const int moved = m_attachedSlots.back();
        m_attachedSlots[index] = moved;
        m_attachedSlotIndex[moved] = index;
        m_attachedSlots.pop_back();
        index = -1;
    }
}

void MiniAudioBackend::ReleaseDecodedSound(int buf)
{
    std::string& path = m_decodedSoundPaths[buf];
    if (path.empty())
    {
        return;
    }
    m_decodedSounds.Release(path);
    path.clear();
}

// ---------------------------------------------------------------------------
// Set3DSoundPosition — update spatial positions for all 3D-enabled sounds
// Mirrors DSplaysound.cpp Set3DSoundPosition() behaviour.
// Called each frame from the game loop for sounds that have an attached game object.
//
// Full implementation using per-slot m_soundObjects[].
// PlaySound() stores the OBJECT* in m_soundObjects[bufIdx] for 3D-enabled slots.
// This loop reads that pointer each frame and calls ma_sound_set_position() for
// every actively-playing channel in the slot.
// Guard order: !m_soundLoaded → skip; !m_sound3DEnabled → skip;
//              m_soundObjects[buf] == nullptr → skip (safe — no object attached).
// OBJECT::Position is vec3_t (float[3]): [0]=X, [1]=Y, [2]=Z.
// Lifetime assumption: game engine guarantees the OBJECT outlives its attached sound
// during normal play (same contract as DirectSoundManager::attachedObjects).
// ---------------------------------------------------------------------------
void MiniAudioBackend::Set3DSoundPosition()
{
    if (!m_initialized)
    {
        return;
    }

    // Only slots with an attached object can pass the check below; the slots are independent, so their order
    // does not matter.
    for (const int buf : m_attachedSlots)
    {
        if (!m_soundLoaded[buf] || !m_sound3DEnabled[buf] || m_soundObjects[buf] == nullptr)
        {
            continue;
        }

        for (int ch = 0; ch < m_loadedChannels[buf]; ++ch)
        {
            if (!ma_sound_is_playing(&m_sounds[buf][ch]))
            {
                continue;
            }

            // Update 3D position from the stored object pointer set in PlaySound().
            // m_soundObjects[buf] is non-null (checked above); Position is vec3_t float[3].
            // m_soundObjects is const void* — cast to OBJECT* for position access.
            const auto* pObj = static_cast<const OBJECT*>(m_soundObjects[buf]);
            ma_sound_set_position(&m_sounds[buf][ch], pObj->Position[0], pObj->Position[1], pObj->Position[2]);
        }
    }
}

// ---------------------------------------------------------------------------
// SetVolume — set the volume of a sound effect slot
// DirectSound vol: -10000 (silent) to 0 (full) in 1/100ths of a dB.
// Converts to miniaudio linear 0.0..1.0 via 10^(vol/2000).
// ---------------------------------------------------------------------------
void MiniAudioBackend::SetVolume(ESound buffer, long vol)
{
    if (!m_initialized)
    {
        return;
    }

    const int bufIdx = static_cast<int>(buffer);
    if (bufIdx < 0 || bufIdx >= static_cast<int>(MAX_BUFFER))
    {
        return;
    }

    if (!m_soundLoaded[bufIdx])
    {
        return;
    }

    const float linear = DbToLinear(vol);
    for (int ch = 0; ch < m_loadedChannels[bufIdx]; ++ch)
    {
        ma_sound_set_volume(&m_sounds[bufIdx][ch], linear);
    }
}

// ---------------------------------------------------------------------------
// SetMasterVolume — set the master engine volume
// ---------------------------------------------------------------------------
void MiniAudioBackend::SetMasterVolume(long vol)
{
    if (!m_initialized)
    {
        return;
    }

    ma_engine_set_volume(&m_engine, DbToLinear(vol));
}

// ---------------------------------------------------------------------------
// PlayMusic -- start streaming a music track.
// Per-frame scene requests do no file I/O after success or failure. Enforced playback retries
// failed tracks; stopping music does not clear failures because scenes also stop tracks each frame.
// ---------------------------------------------------------------------------
void MiniAudioBackend::PlayMusic(const char* name, bool enforce)
{
    if (!m_initialized || name == nullptr || name[0] == '\0')
    {
        return;
    }
    if (!enforce && IsSameMusicTrack(m_currentMusicName, name))
    {
        return;
    }
#ifdef __EMSCRIPTEN__
    if (WaitForMusicFile(name, enforce))
    {
        return;
    }
#endif

    ReleaseMusicStream();
    if (!enforce && HasFailedMusicTrack(name))
    {
        return;
    }
    std::string identity(name);
    NormalizeSeparators(identity);
    if (!StartMusicStream(identity))
    {
        if (!HasFailedMusicTrack(identity.c_str()))
        {
            m_failedMusicNames.push_back(std::move(identity));
        }
        return;
    }

    std::erase(m_failedMusicNames, identity);
    m_currentMusicName = std::move(identity);
}

bool MiniAudioBackend::HasFailedMusicTrack(const char* name) const
{
    return std::any_of(m_failedMusicNames.begin(), m_failedMusicNames.end(),
        [name](const std::string& track) { return IsSameMusicTrack(track, name); });
}

bool MiniAudioBackend::StartMusicStream(const std::string& identity)
{
#ifdef _WIN32
    const std::string& filePath = identity;
#else
    const std::string filePath = MuResolvePath(identity.c_str());
#endif
#ifdef __EMSCRIPTEN__
    // miniaudio opens the stream on its job thread; in Safari the track is read here instead (see
    // ReadWholeAhead), and is then known to be there without a stat, which downloads its first 2 MB.
    const bool readAhead = mu::web::ReadWholeAhead(filePath.c_str());
#else
    const bool readAhead = false;
#endif
    std::error_code error;
    if (!readAhead && !std::filesystem::is_regular_file(std::filesystem::u8path(filePath), error))
    {
        mu::log::Get("audio")->error("AUDIO: MiniAudioBackend::PlayMusic -- unavailable music file '{}' ({})",
            filePath, error ? error.message() : "not a regular file");
        return false;
    }

    // Synchronous init keeps IsEndMusic() accurate while starting. Missing files never reach
    // the resource-manager job queue; decoder failures are remembered by PlayMusic().
    ma_result result = ma_sound_init_from_file(&m_engine, filePath.c_str(), MA_SOUND_FLAG_STREAM,
        nullptr, nullptr, &m_musicSound);
    if (result != MA_SUCCESS)
    {
        mu::log::Get("audio")->error("AUDIO: MiniAudioBackend::PlayMusic -- failed to init stream '{}' ({})",
            filePath, static_cast<int>(result));
        return false;
    }

    ma_sound_set_looping(&m_musicSound, MA_TRUE);
    ma_sound_set_volume(&m_musicSound, m_bgmVolume);
    // At music volume 0 the stream waits paused; ApplyMusicSilence() starts it when the volume rises.
    if (m_bgmVolume > 0.0f)
    {
        result = ma_sound_start(&m_musicSound);
        if (result != MA_SUCCESS)
        {
            ma_sound_uninit(&m_musicSound);
            mu::log::Get("audio")->error("AUDIO: MiniAudioBackend::PlayMusic -- failed to start stream '{}' ({})",
                filePath, static_cast<int>(result));
            return false;
        }
    }
    m_musicLoaded = true;
    m_musicPausedForSilence = m_bgmVolume <= 0.0f;
    return true;
}

void MiniAudioBackend::ApplyMusicSilence()
{
    if (!m_initialized || !m_musicLoaded)
    {
        return;
    }

    const bool silent = m_bgmVolume <= 0.0f;
    if (silent && !m_musicPausedForSilence)
    {
        // Only a stream that is playing is paused, so a resume never starts one that stopped otherwise.
        if (!ma_sound_is_playing(&m_musicSound))
        {
            return;
        }
        ma_sound_stop(&m_musicSound);
        m_musicPausedForSilence = true;
        return;
    }
    if (!silent && m_musicPausedForSilence)
    {
        ma_sound_start(&m_musicSound);
        m_musicPausedForSilence = false;
    }
}

void MiniAudioBackend::ReleaseMusicStream()
{
    if (m_musicLoaded)
    {
        ma_sound_stop(&m_musicSound);
        ma_sound_uninit(&m_musicSound);
        m_musicLoaded = false;
    }
    m_musicPausedForSilence = false;
    m_currentMusicName.clear();
}

// ---------------------------------------------------------------------------
// StopMusic — stop and release the current music stream
//
// Every stop releases the stream (file handle + decoder) and clears the current
// track name, like the old StopMp3() cleared Mp3FileName. Keeping the name after
// a stop would make the next PlayMusic() of the same track hit the same-track
// guard and stay silent (e.g. Lorencia -> Arena -> Lorencia).
//
// name semantics:
//   Non-null name + enforce=false: only stop if the named track is the current one.
//   nullptr       + enforce=false: stop the current track regardless of name.
//   name is ignored when enforce=true (always stops regardless).
// ---------------------------------------------------------------------------
void MiniAudioBackend::StopMusic(const char* name, bool enforce)
{
#ifdef __EMSCRIPTEN__
    ForgetWaitingMusic(name, enforce);
#endif
    if (!m_initialized || !m_musicLoaded)
    {
        return;
    }

    // If not enforced, only stop if the name matches the current track.
    // Same comparison as PlayMusic()'s guard — see IsSameMusicTrack().
    if (!enforce && name != nullptr && !m_currentMusicName.empty())
    {
        if (!IsSameMusicTrack(m_currentMusicName, name))
        {
            return;
        }
    }

    ReleaseMusicStream();
}

// ---------------------------------------------------------------------------
// IsEndMusic — returns true when no music is playing
// Mirrors wzAudioGetStreamOffsetRange() == 100 semantics from MuMain.cpp.
// Returns true when not initialized (safe default state for tests and pre-init).
// ---------------------------------------------------------------------------
bool MiniAudioBackend::IsEndMusic()
{
    if (!m_initialized || !m_musicLoaded)
    {
        return true;
    }
    if (m_musicPausedForSilence)
    {
        return false;
    }

    return !ma_sound_is_playing(&m_musicSound);
}

// ---------------------------------------------------------------------------
// GetMusicPosition — returns music playback position as 0..100 percentage
// Mirrors wzAudioGetStreamOffsetRange() return value from MuMain.cpp.
// Returns 0 when not initialized or no music loaded.
//
// Music is loaded with
// MA_SOUND_FLAG_STREAM | MA_SOUND_FLAG_ASYNC. For streaming sounds,
// ma_sound_get_length_in_pcm_frames() returns MA_RESULT indicating the length
// is unavailable while the stream is still opening — totalFrames stays 0.
// Fix: use ma_sound_get_cursor_in_seconds() for the cursor and
// ma_sound_get_length_in_seconds() for the total length. The seconds API uses
// the data-source length which streams can report even while decoding.
// If length is still unavailable (streaming not yet started), fall back to 0.
// ---------------------------------------------------------------------------
int MiniAudioBackend::GetMusicPosition()
{
    if (!m_initialized || !m_musicLoaded)
    {
        return 0;
    }

    // Get current playback position in seconds
    float cursorSeconds = 0.0f;
    ma_sound_get_cursor_in_seconds(&m_musicSound, &cursorSeconds);

    // Get total track length in seconds — works for streaming sounds unlike
    // ma_sound_get_length_in_pcm_frames() which returns 0 until fully decoded.
    float totalSeconds = 0.0f;
    ma_sound_get_length_in_seconds(&m_musicSound, &totalSeconds);

    if (totalSeconds <= 0.0f)
    {
        // Length not yet available (stream still opening) — return 0.
        // Callers checking for "IsEndMusic()" should use IsEndMusic() instead.
        return 0;
    }

    // Normalise to 0..100 to match wzAudioGetStreamOffsetRange() semantics
    const float ratio = cursorSeconds / totalSeconds;
    const int position = static_cast<int>(ratio * 100.0f);
    return (position < 0) ? 0 : (position > 100) ? 100 : position;
}

// ---------------------------------------------------------------------------
// DbToLinear — convert DirectSound dB*100 scale to linear 0.0..1.0
// DirectSound volume: -10000 (DSBVOLUME_MIN, silent) to 0 (full volume)
// Each unit = 1/100th of a dB, so vol / 2000.0f = dB / 20.0f (standard dB-to-linear)
//
// Clamp dsVol to <= 0 before
// conversion. The valid DirectSound range is DSBVOLUME_MIN (-10000) to 0.
// A positive dsVol would produce gain > 1.0, causing over-amplified distorted
// audio because miniaudio does not hard-clamp the volume internally.
// Clamping to 0 ensures full volume (1.0) is the maximum output, matching the
// DirectSound contract. Callers passing positive values get clamped silently.
// ---------------------------------------------------------------------------
float MiniAudioBackend::DbToLinear(long dsVol)
{
    // Clamp to valid DirectSound range: DSBVOLUME_MIN (-10000) to 0
    const float clampedVol = (dsVol > 0L) ? 0.0f : static_cast<float>(dsVol);
    return std::pow(10.0f, clampedVol / 2000.0f);
}

// ---------------------------------------------------------------------------
// SetBGMVolume — set BGM volume (linear 0.0 to 1.0), clamped.
// Stores the value unconditionally; applies to the active music sound only
// when the engine is initialized and music is loaded.
// ---------------------------------------------------------------------------
void MiniAudioBackend::SetBGMVolume(float level)
{
    m_bgmVolume = std::clamp(level, 0.0f, 1.0f);
#ifdef __EMSCRIPTEN__
    if (m_bgmVolume > 0.0f)
    {
        mu::web::WantDeferredPart("Data/Music/");
    }
#endif
    if (m_initialized && m_musicLoaded)
    {
        ma_sound_set_volume(&m_musicSound, m_bgmVolume);
    }
    ApplyMusicSilence();
}

// ---------------------------------------------------------------------------
// SetSFXVolume — set SFX volume (linear 0.0 to 1.0), clamped.
// Applies per-slot ma_sound_set_volume to all loaded SFX channels.
// Does NOT use ma_engine_set_volume (would also affect BGM).
// Rising from 0 it starts the looped sounds asked for while they were put off (LoadSound).
// ---------------------------------------------------------------------------
void MiniAudioBackend::SetSFXVolume(float level)
{
    const bool wasSilent = m_sfxVolume <= 0.0f;
    m_sfxVolume = std::clamp(level, 0.0f, 1.0f);
    const bool rose = wasSilent && m_sfxVolume > 0.0f;
#ifdef __EMSCRIPTEN__
    if (m_sfxVolume > 0.0f)
    {
        mu::web::WantDeferredPart("Data/Sound/");
    }
    if (rose && m_soundLoadsPutOff > 0)
    {
        std::printf("Web audio: effect volume up; %zu sound loads put off so far load at their first play (%zu "
                    "sound files loaded before)\n",
                    m_soundLoadsPutOff, m_soundFilesLoaded);
        m_notePutOffLoad = true;
    }
#endif
    if (!m_initialized)
    {
        return;
    }
    // Update all currently-loaded SFX slots
    for (int buf = 0; buf < static_cast<int>(MAX_BUFFER); ++buf)
    {
        if (!m_soundLoaded[buf])
        {
            continue;
        }
        for (int ch = 0; ch < m_loadedChannels[buf]; ++ch)
        {
            ma_sound_set_volume(&m_sounds[buf][ch], m_sfxVolume);
        }
    }
    if (rose)
    {
        StartPutOffLoops();
    }
}

// ---------------------------------------------------------------------------
// GetBGMVolume / GetSFXVolume — return stored volume level.
// ---------------------------------------------------------------------------
float MiniAudioBackend::GetBGMVolume() const
{
    return m_bgmVolume;
}

float MiniAudioBackend::GetSFXVolume() const
{
    return m_sfxVolume;
}

#ifdef __EMSCRIPTEN__
// ---------------------------------------------------------------------------
// Web build: the startup pack's sounds and music come after the game started (WebFileSystem.h
// InstallDeferredParts). A sound whose file is still on its way isn't read, which would download it
// alone: its load waits, the slot stays unloaded (PlaySound refuses it quietly, as any unloaded slot),
// and LoadWaitingSounds loads it once the file is here. Loading or releasing the slot meanwhile
// replaces or drops the waiting load. Looping ambient sounds the game asks to play every frame need
// nothing more. A looped sound asked for once (the Blood Castle and Chaos Castle ambience) before its
// part came stays silent until the game asks for it again: accepted, as the parts come seconds after
// the start, mostly before a player gets there. Not one put off at effect volume 0 and asked for looped:
// its waiting load keeps the loop (LoadPutOffSound), which LoadWaitingSounds starts.
// ---------------------------------------------------------------------------
bool MiniAudioBackend::WaitForSoundFile(int bufIdx, const wchar_t* filename, const std::string& utf8Path, int channels,
                                        bool enable3D)
{
    const bool waited = m_waitingSounds.Remove(bufIdx);
    const bool waits = mu::web::WaitsForDeferredPart(utf8Path);
    if (waits)
    {
        m_waitingSounds.Add({bufIdx, filename ? filename : L"", utf8Path, channels, enable3D, false});
    }
    if (waits || waited)
    {
        MuWeb_NoteWaitingSounds(static_cast<int>(m_waitingSounds.Size()));
    }
    return waits;
}

// A sound put off until its first play (m_putOffUntilPlayed) whose file was to come with a deferred part
// that failed, or wasn't written (InstallDeferredParts), is still a link to the web server's copy then:
// loaded now, it would download alone in the middle of the frame. It waits instead, and LoadWaitingSounds
// loads it between frames, as it loaded a sound asked for while its part was on its way. This play isn't
// heard, as for any sound still waiting; a looped one starts once the sound loads. True where it waits.
bool MiniAudioBackend::WaitForServerCopy(int bufIdx, const std::wstring& file, int channels, bool enable3D, bool loop)
{
    const std::string path = SoundFilePath(file.c_str());
    if (mu::web::WaitsForDeferredPart(path) || !mu::web::ReadsFromServer(path))
    {
        return false;
    }
    (void)m_waitingSounds.Remove(bufIdx);
    m_waitingSounds.Add({bufIdx, file, path, channels, enable3D, loop});
    // Its file is here (as a link) already: LoadWaitingSounds looks through the waiting sounds again even
    // where no part came or failed since its last look.
    m_deferredFilesAtLastLook = static_cast<std::size_t>(-1);
    MuWeb_NoteWaitingSounds(static_cast<int>(m_waitingSounds.Size()));
    return true;
}

// The track asked for while its file is on its way: the current one stops, as for any new track, and
// LoadWaitingSounds starts this one once the file is here; only the last one asked for waits. False
// (nothing waiting any more) where the track can play now.
bool MiniAudioBackend::WaitForMusicFile(const char* name, bool enforce)
{
    if (!m_waitingMusicName.empty() && IsSameMusicTrack(m_waitingMusicName, name))
    {
        m_waitingMusicEnforced = enforce;
        return true;
    }
    m_waitingMusicName.clear();
    m_waitingMusicPath.clear();
    if (mu::web::DeferredFilesWaiting() == 0)
    {
        return false;
    }
    std::string identity(name);
    NormalizeSeparators(identity);
    std::string path = MuResolvePath(identity.c_str());
    if (!mu::web::WaitsForDeferredPart(path))
    {
        return false;
    }
    ReleaseMusicStream();
    m_waitingMusicName = std::move(identity);
    m_waitingMusicPath = std::move(path);
    m_waitingMusicEnforced = enforce;
    return true;
}

// StopMusic's rules for the waiting track: a stop of it or of any track (no name, or enforced) forgets it.
void MiniAudioBackend::ForgetWaitingMusic(const char* name, bool enforce)
{
    if (m_waitingMusicName.empty() || (!enforce && name != nullptr && !IsSameMusicTrack(m_waitingMusicName, name)))
    {
        return;
    }
    m_waitingMusicName.clear();
    m_waitingMusicPath.clear();
}

void MiniAudioBackend::StartWaitingMusic()
{
    if (m_waitingMusicName.empty() || mu::web::WaitsForDeferredPart(m_waitingMusicPath))
    {
        return;
    }
    const std::string name = std::exchange(m_waitingMusicName, {});
    m_waitingMusicPath.clear();
    PlayMusic(name.c_str(), m_waitingMusicEnforced);
}

// Loads the waiting sounds whose files are here, in the order asked for, as many as `budgetMs` allows
// (one at least where it is above 0, none where it isn't: decoding the startup pack's 207 sounds in one
// frame would freeze the picture); the others keep waiting. Looks through them again only once another
// part came or failed (m_deferredFilesAtLastLook). Once none waits any more it says in the page's log how
// many it loaded and in how many frames.
void MiniAudioBackend::LoadWaitingSounds(double budgetMs)
{
    if (!m_initialized)
    {
        return;
    }
    StartWaitingMusic();
    const std::size_t filesWaiting = mu::web::DeferredFilesWaiting();
    if (m_waitingSounds.Empty() || filesWaiting == m_deferredFilesAtLastLook || !(budgetMs > 0))
    {
        return;
    }
    const std::chrono::duration<double, std::milli> budget{budgetMs};
    const auto here = [](const WaitingSoundLoad& load) { return !mu::web::WaitsForDeferredPart(load.path); };
    const auto start = std::chrono::steady_clock::now();
    bool outOfTime = false;
    std::size_t loaded = 0;
    while (std::optional<WaitingSoundLoad> load = m_waitingSounds.TakeFirstReady(here))
    {
        LoadSlot(load->slot, load->file.c_str(), load->channels, load->enable3D, true);
        if (load->loop)
        {
            // The looped play asked for while it waited (LoadPutOffSound) starts now; where the volume fell
            // to 0 again, the load is put off once more and PlaySound keeps the loop for the volume's rise.
            (void)PlaySound(static_cast<ESound>(load->slot), nullptr, true);
        }
        ++loaded;
        if (std::chrono::steady_clock::now() - start >= budget)
        {
            outOfTime = true; // the rest next frame, looking through them again
            break;
        }
    }
    if (loaded > 0)
    {
        m_waitedSoundsLoaded += loaded;
        ++m_waitedSoundFrames;
        MuWeb_NoteWaitingSounds(static_cast<int>(m_waitingSounds.Size()));
    }
    if (!outOfTime)
    {
        m_deferredFilesAtLastLook = filesWaiting;
    }
    // Checked after the loop, not only where it ran out of sounds: the frame that loads the last one
    // also often runs out of time.
    if (m_waitingSounds.Empty() && m_waitedSoundsLoaded > 0)
    {
        std::printf("Web audio: %zu sounds that waited for their files loaded in %zu frames\n", m_waitedSoundsLoaded,
                    m_waitedSoundFrames);
        m_waitedSoundsLoaded = 0;
        m_waitedSoundFrames = 0;
    }
}
#endif

// ---------------------------------------------------------------------------
// GetAudioDeviceNames — enumerate playback devices for error reporting.
// Isolated here to keep miniaudio.h out of ErrorReport.cpp.
// ---------------------------------------------------------------------------
std::vector<std::string> GetAudioDeviceNames()
{
    ma_context ctx;
    if (ma_context_init(nullptr, 0, nullptr, &ctx) != MA_SUCCESS)
    {
        return {};
    }

    ma_device_info* pPlayback = nullptr;
    ma_uint32 playbackCount = 0;
    if (ma_context_get_devices(&ctx, &pPlayback, &playbackCount, nullptr, nullptr) != MA_SUCCESS)
    {
        ma_context_uninit(&ctx);
        return {};
    }

    std::vector<std::string> names;
    for (ma_uint32 i = 0; i < playbackCount; ++i)
    {
        names.emplace_back(pPlayback[i].name);
    }

    ma_context_uninit(&ctx);
    return names;
}

} // namespace mu
