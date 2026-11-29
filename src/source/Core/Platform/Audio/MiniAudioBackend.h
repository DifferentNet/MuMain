#pragma once

// Story 5.1.1: MuAudio Abstraction Layer [VS1-AUDIO-ABSTRACT-CORE]
// Concrete miniaudio backend implementing IPlatformAudio.
// Uses ma_engine for mixing and ma_sound for individual sound/music playback.
//
// INCLUDE ISOLATION NOTE (MEDIUM-2 fix, code-review-finalize 2026-03-19):
// miniaudio.h (95k lines) is included directly in this header because ma_engine
// and ma_sound require full type definitions for stack-allocated private members.
// A true PIMPL pattern (std::unique_ptr<Impl>) would isolate the include but
// requires heap allocation. That refactor is deferred to Story 5.2.x (future).
// Current workaround: MiniAudioImpl.cpp (Story 5.1.1) isolates MINIAUDIO_IMPLEMENTATION
// via SKIP_PRECOMPILE_HEADERS ON so the 95k-line implementation block is not
// included by the PCH. The header include below is intentional and known.
// Do NOT add #include "miniaudio.h" to callers of MiniAudioBackend.h.

#include "Core/Platform/IPlatformAudio.h"
#include "Core/Platform/Audio/DecodedSoundStore.h"
#ifdef __EMSCRIPTEN__
#include "Core/Platform/Audio/WaitingSoundLoads.h"
#endif

// miniaudio.h required for ma_engine and ma_sound full type definitions.
// See isolation note above — this include is the known limitation tracked for 5.2.x.
#include "miniaudio.h"

#include <array>
#include <string>
#include <vector>

namespace mu
{

// [Story 7-6-7: AC-6] Enumerate playback device names via miniaudio.
// Isolated here to keep miniaudio.h out of ErrorReport.cpp.
std::vector<std::string> GetAudioDeviceNames();

class MiniAudioBackend : public IPlatformAudio
{
public:
    MiniAudioBackend() = default;
    ~MiniAudioBackend() override;

    // Lifecycle
    [[nodiscard]] bool Initialize() override;
    void Shutdown() override;

    // Sound effects
    void LoadSound(ESound buffer, const wchar_t* filename, int channels = MAX_CHANNEL, bool enable3D = false) override;
    [[nodiscard]] bool PlaySound(ESound buffer, const void* pObject = nullptr, bool looped = false) override;
    void StopSound(ESound buffer, bool resetPosition) override;
    void AllStopSound() override;
    void ReleaseSound(ESound buffer) override;
    void UnloadUntilPlayed(ESound buffer) override;
    void Set3DSoundPosition() override;
    void SetVolume(ESound buffer, long vol) override;
    void SetMasterVolume(long vol) override;

    // Music
    void PlayMusic(const char* name, bool enforce) override;
    void StopMusic(const char* name, bool enforce) override;
    [[nodiscard]] bool IsEndMusic() override;
    [[nodiscard]] int GetMusicPosition() override;

    // Volume controls (Story 5.4.1)
    void SetBGMVolume(float level) override;
    void SetSFXVolume(float level) override;
    [[nodiscard]] float GetBGMVolume() const override;
    [[nodiscard]] float GetSFXVolume() const override;

#ifdef __EMSCRIPTEN__
    void LoadWaitingSounds(double budgetMs) override;
#endif

private:
    // Convert DirectSound volume (dB * 100, range -10000..0) to linear 0.0..1.0
    static float DbToLinear(long dsVol);

    bool HasFailedMusicTrack(const char* name) const;
    bool StartMusicStream(const std::string& identity);
    void ReleaseMusicStream();
    // Pauses the music stream while the music volume is 0 and resumes it when it rises: a silent
    // stream would still be decoded and resampled every audio callback.
    void ApplyMusicSilence();
    void UnloadSlot(int buf);
    void ReleaseDecodedSound(int buf);
    // LoadSound, and the loads put off until now (`played`: LoadPutOffSound, LoadWaitingSounds), which only
    // effect volume 0 puts off again.
    void LoadSlot(int bufIdx, const wchar_t* filename, int channels, bool enable3D, bool played);
    // Whether the sound at `path` (SoundFilePath) for slot `bufIdx` waits for its first play instead of loading
    // now (m_putOffUntilPlayed).
    [[nodiscard]] bool LoadsAtFirstPlay(int bufIdx, const std::string& path) const;
    // Remembers the load in m_putOffSounds instead of reading the file, and drops one waiting for its file.
    // `untilPlayed`: put off by m_putOffUntilPlayed, not by effect volume 0.
    void PutOffLoad(int bufIdx, const wchar_t* filename, int channels, bool enable3D, bool untilPlayed);
    // Sets up `channels` sounds of the file at `path` in `bufIdx` (SoundEffectFlags); false, with none set up
    // and the failure logged, where one fails.
    [[nodiscard]] bool InitSlotChannels(int bufIdx, const wchar_t* filename, const std::string& path, int channels,
                                        bool enable3D);
    // Loads the sound LoadSound() put off into `buf` once the effect volume is up (PlaySound); at volume 0 it
    // only remembers a looped play asked for. True where the slot is loaded now.
    bool LoadPutOffSound(int buf, bool looped);
    // Starts the looped sounds asked for while they were put off at effect volume 0 (SetSFXVolume, when the
    // volume rises from 0).
    void StartPutOffLoops();
    // The counters below in the page (Module.muSoundFilesLoaded, Module.muSoundLoadsPutOff); nothing on PC.
    void NoteSoundLoads() const;
#ifdef __EMSCRIPTEN__
    bool WaitForSoundFile(int bufIdx, const wchar_t* filename, const std::string& utf8Path, int channels, bool enable3D);
    bool WaitForServerCopy(int bufIdx, const std::wstring& file, int channels, bool enable3D, bool loop);
    bool WaitForMusicFile(const char* name, bool enforce);
    void ForgetWaitingMusic(const char* name, bool enforce);
    void StartWaitingMusic();
#endif

    ma_engine m_engine{};

    // Per-sound polyphonic slots: [ESound index][channel index]
    // MAX_BUFFER is the last ESound enum entry — used as the array size.
    std::array<std::array<ma_sound, MAX_CHANNEL>, MAX_BUFFER> m_sounds{};
    std::array<bool, MAX_BUFFER> m_soundLoaded{};
    std::array<int, MAX_BUFFER> m_activeChannel{};
    std::array<bool, MAX_BUFFER> m_sound3DEnabled{};
    // CRITICAL-1 fix: tracks how many polyphonic slots were actually initialised by
    // LoadSound(). PlaySound/StopSound/AllStopSound must iterate only these slots —
    // iterating all MAX_CHANNEL slots when numChannels < MAX_CHANNEL calls miniaudio
    // APIs on uninitialized ma_sound handles (UB).
    std::array<int, MAX_BUFFER> m_loadedChannels{};

    // The slots' sounds as 16-bit samples, and the file each slot holds there (empty where
    // miniaudio decoded the file itself).
    DecodedSoundStore m_decodedSounds;
    std::array<std::string, MAX_BUFFER> m_decodedSoundPaths{};

    // Per-slot object pointer for per-frame 3D position updates (Story 5.2.2).
    // Stores the most recent pObject passed to PlaySound() for each 3D-enabled buffer slot.
    // Lifetime: game engine guarantees object outlives the attached sound (same assumption
    // as DirectSoundManager::attachedObjects in DSplaysound.cpp). Raw pointer is intentional —
    // adding lifetime management here would require an engine-wide refactor.
    // nullptr = no object attached to this slot (safe — Set3DSoundPosition() checks before deref).
    // Story 7.8.1: Changed from const OBJECT* to const void* for cross-platform portability.
    // Cast back to const OBJECT* in Set3DSoundPosition() when accessing position data.
    // Written only through SetSoundObject(), which keeps m_attachedSlots in step.
    std::array<const void*, MAX_BUFFER> m_soundObjects{};
    // The slots whose m_soundObjects entry is not nullptr, in no order, and where each stands in that list
    // (-1 for none): Set3DSoundPosition() visits only them instead of every slot each frame.
    std::vector<int> m_attachedSlots;
    std::array<int, MAX_BUFFER> m_attachedSlotIndex = MakeDetachedSlotIndex();
    static std::array<int, MAX_BUFFER> MakeDetachedSlotIndex()
    {
        std::array<int, MAX_BUFFER> index{};
        index.fill(-1);
        return index;
    }
    void SetSoundObject(int buf, const void* pObject);

    float m_bgmVolume = 1.0f; // BGM volume: 0.0 (mute) to 1.0 (full) — Story 5.4.1
    float m_sfxVolume = 1.0f; // SFX volume: 0.0 (mute) to 1.0 (full) — Story 5.4.1

    // A sound LoadSound() was asked for at effect volume 0, or on the web before its first play
    // (m_putOffUntilPlayed): only remembered, neither read nor decoded (on the web not downloaded either), and
    // loaded when it is first played with the volume up. `loop`: a looped play was asked for meanwhile at
    // volume 0 (the Blood Castle ambience, say), started when the volume rises; a stop forgets it. An empty
    // file where the slot has none.
    struct PutOffSound
    {
        std::wstring file;
        int channels = 0;
        bool enable3D = false;
        bool loop = false;
        // Put off until its first play (m_putOffUntilPlayed), not at effect volume 0: on the web its file was
        // in a pack or on its way with a deferred part (WaitForServerCopy).
        bool untilPlayed = false;
    };
    std::array<PutOffSound, MAX_BUFFER> m_putOffSounds{};
    // The load of each loaded slot (`loop` false, `untilPlayed` true), so that UnloadUntilPlayed can put it
    // off again; empty where the slot isn't loaded.
    std::array<PutOffSound, MAX_BUFFER> m_loadedSounds{};
    // Loads that read and decoded their file, and loads put off until the sound's first play, since the start.
    std::size_t m_soundFilesLoaded = 0;
    std::size_t m_soundLoadsPutOff = 0;
    // The web puts every sound's load off until its first play (LoadsAtFirstPlay), not only at effect volume
    // 0: many are never played, and each one decoded holds its samples in the page's memory. The PC loads
    // them at once.
#ifdef __EMSCRIPTEN__
    bool m_putOffUntilPlayed = true;
#else
    bool m_putOffUntilPlayed = false;
#endif

    ma_sound m_musicSound{};
    bool m_musicLoaded = false;
    // The loaded stream is paused by ApplyMusicSilence() (music volume 0); IsEndMusic() still reports it
    // as playing, as it was while it played silently.
    bool m_musicPausedForSilence = false;
    // Separators-normalized track name, not the resolved path — see IsSameMusicTrack().
    std::string m_currentMusicName;
    // Session failures survive stop calls and track changes; enforced playback retries them.
    std::vector<std::string> m_failedMusicNames;
    bool m_initialized = false;

#ifdef __EMSCRIPTEN__
    // The sounds asked for while their files were on their way (WebFileSystem.h WaitsForDeferredPart).
    WaitingSoundLoads m_waitingSounds;
    // DeferredFilesWaiting when LoadWaitingSounds last found no waiting sound's file here.
    std::size_t m_deferredFilesAtLastLook = static_cast<std::size_t>(-1);
    // Sounds loaded by LoadWaitingSounds and the frames it spent on them, since its last log line.
    std::size_t m_waitedSoundsLoaded = 0;
    std::size_t m_waitedSoundFrames = 0;
    // The last track asked for while its file was on its way (separators-normalized, as
    // m_currentMusicName), its path, and whether it was enforced; empty without one. A stop forgets it.
    std::string m_waitingMusicName;
    std::string m_waitingMusicPath;
    bool m_waitingMusicEnforced = false;
    // Set when the effect volume rose from 0: the next sound loaded at its first play says so in the page's log.
    bool m_notePutOffLoad = false;
#endif
};

} // namespace mu
