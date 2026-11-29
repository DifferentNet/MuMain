#include "App/stdafx.h"

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include "doctest.h"

#define private public
#include "Core/Platform/Audio/MiniAudioBackend.h"
#undef private

#include "Scenes/SceneCore.h"
#ifdef _EDITOR
#include "Audio/DSPlaySound.h"
#include "Audio/EditorSoundMute.h"
#include "Core/Platform/IPlatformAudio.h"
#endif

TEST_CASE("effect volume changes only the SFX gain [audio][volume]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    mu::IPlatformAudio* previousBackend = g_platformAudio;
    g_platformAudio = backend.get();

    SetEffectVolumeLevel(5);
    const float sfxVolume = backend->GetSFXVolume();
    const float bgmVolume = backend->GetBGMVolume();

    g_platformAudio = previousBackend;

    CHECK(sfxVolume == doctest::Approx(0.5f));
    CHECK(bgmVolume == doctest::Approx(1.0f));
}

TEST_CASE("maximum effect volume reaches full SFX gain [audio][volume]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    mu::IPlatformAudio* previousBackend = g_platformAudio;
    g_platformAudio = backend.get();

    SetEffectVolumeLevel(10);
    const float sfxVolume = backend->GetSFXVolume();

    g_platformAudio = previousBackend;

    CHECK(sfxVolume == doctest::Approx(1.0f));
}

TEST_CASE("an active one-channel sound is not restarted [audio][ambient]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();

    ma_engine_config engineConfig = ma_engine_config_init();
    engineConfig.noDevice = MA_TRUE;
    engineConfig.channels = 1;
    engineConfig.sampleRate = 48000;
    REQUIRE(ma_engine_init(&engineConfig, &backend->m_engine) == MA_SUCCESS);
    backend->m_initialized = true;

    constexpr ma_uint64 sourceFrameCount = 1024;
    std::array<float, sourceFrameCount> sourceFrames{};
    sourceFrames.fill(0.25f);

    ma_audio_buffer_config bufferConfig =
        ma_audio_buffer_config_init(ma_format_f32, 1, sourceFrameCount, sourceFrames.data(), nullptr);
    ma_audio_buffer audioBuffer{};
    REQUIRE(ma_audio_buffer_init(&bufferConfig, &audioBuffer) == MA_SUCCESS);

    constexpr ESound soundId = SOUND_CLICK01;
    const int soundIndex = static_cast<int>(soundId);
    REQUIRE(ma_sound_init_from_data_source(&backend->m_engine, reinterpret_cast<ma_data_source*>(&audioBuffer), 0,
                                           nullptr, &backend->m_sounds[soundIndex][0]) == MA_SUCCESS);

    backend->m_soundLoaded[soundIndex] = true;
    backend->m_loadedChannels[soundIndex] = 1;
    backend->m_activeChannel[soundIndex] = 0;

    REQUIRE(backend->PlaySound(soundId, nullptr, false));

    std::array<float, 128> mixedFrames{};
    ma_uint64 framesRead = 0;
    REQUIRE(ma_engine_read_pcm_frames(&backend->m_engine, mixedFrames.data(), mixedFrames.size(), &framesRead) ==
            MA_SUCCESS);
    REQUIRE(framesRead == mixedFrames.size());

    ma_uint64 cursorBeforeReplay = 0;
    REQUIRE(ma_sound_get_cursor_in_pcm_frames(&backend->m_sounds[soundIndex][0], &cursorBeforeReplay) == MA_SUCCESS);
    REQUIRE(cursorBeforeReplay > 0);

    REQUIRE(backend->PlaySound(soundId, nullptr, false));

    ma_uint64 cursorAfterReplay = 0;
    REQUIRE(ma_sound_get_cursor_in_pcm_frames(&backend->m_sounds[soundIndex][0], &cursorAfterReplay) == MA_SUCCESS);
    CHECK(cursorAfterReplay == cursorBeforeReplay);

    backend->Shutdown();
    ma_audio_buffer_uninit(&audioBuffer);
}

TEST_CASE("sound effects resolve Windows-spelled asset paths [audio][paths]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();

    ma_engine_config engineConfig = ma_engine_config_init();
    engineConfig.noDevice = MA_TRUE;
    engineConfig.channels = 1;
    engineConfig.sampleRate = 48000;
    REQUIRE(ma_engine_init(&engineConfig, &backend->m_engine) == MA_SUCCESS);
    backend->m_initialized = true;

    constexpr std::array<unsigned char, 46> wav = {
        'R',  'I',  'F',  'F',  0x26, 0x00, 0x00, 0x00, 'W',  'A',  'V',  'E',  'f',  'm',  't',  ' ',
        0x10, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x40, 0x1f, 0x00, 0x00, 0x80, 0x3e, 0x00, 0x00,
        0x02, 0x00, 0x10, 0x00, 'd',  'a',  't',  'a',  0x02, 0x00, 0x00, 0x00, 0x00, 0x00,
    };
    const auto timestamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path testDirectory =
        std::filesystem::temp_directory_path() / ("mu_audio_path_" + std::to_string(timestamp));
    const std::filesystem::path assetPath = testDirectory / "Data" / "Sound" / "iButtonClick.wav";
    REQUIRE(std::filesystem::create_directories(assetPath.parent_path()));
    {
        std::ofstream file(assetPath, std::ios::binary);
        REQUIRE(file.write(reinterpret_cast<const char*>(wav.data()), wav.size()).good());
    }

    const std::wstring wideAssetPath = (testDirectory / "data" / "sound" / "ibuttonclick.wav").wstring();
    backend->LoadSound(SOUND_CLICK01, wideAssetPath.c_str(), 1, false);

    CHECK(backend->m_soundLoaded[static_cast<int>(SOUND_CLICK01)]);
    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

namespace
{
// Initializes the backend on a device-less engine so music can be streamed without audio hardware.
void InitNoDeviceEngine(mu::MiniAudioBackend& backend)
{
    ma_engine_config engineConfig = ma_engine_config_init();
    engineConfig.noDevice = MA_TRUE;
    engineConfig.channels = 1;
    engineConfig.sampleRate = 48000;
    REQUIRE(ma_engine_init(&engineConfig, &backend.m_engine) == MA_SUCCESS);
    backend.m_initialized = true;
}

// Writes Data/Music/track.wav under a fresh temp directory and returns that directory.
std::filesystem::path CreateMusicAsset()
{
    constexpr std::array<unsigned char, 46> wav = {
        'R',  'I',  'F',  'F',  0x26, 0x00, 0x00, 0x00, 'W',  'A',  'V',  'E',  'f',  'm',  't',  ' ',
        0x10, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x40, 0x1f, 0x00, 0x00, 0x80, 0x3e, 0x00, 0x00,
        0x02, 0x00, 0x10, 0x00, 'd',  'a',  't',  'a',  0x02, 0x00, 0x00, 0x00, 0x00, 0x00,
    };
    const auto timestamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path testDirectory =
        std::filesystem::temp_directory_path() / ("mu_audio_music_" + std::to_string(timestamp));
    const std::filesystem::path assetPath = testDirectory / "Data" / "Music" / "track.wav";
    REQUIRE(std::filesystem::create_directories(assetPath.parent_path()));
    std::ofstream file(assetPath, std::ios::binary);
    REQUIRE(file.write(reinterpret_cast<const char*>(wav.data()), wav.size()).good());
    return testDirectory;
}
} // namespace

TEST_CASE("a named music stop matches a Windows-spelled track name [audio][music]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    const std::filesystem::path testDirectory = CreateMusicAsset();

    // Spelled like the MUSIC_* constants: backslashes and a case that differs from the file on disk.
    const std::string track = testDirectory.string() + "\\data\\music\\track.wav";
    backend->PlayMusic(track.c_str(), false);
    REQUIRE_FALSE(backend->IsEndMusic());

    backend->StopMusic(track.c_str(), false);
    CHECK(backend->IsEndMusic());

    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

TEST_CASE("a track stopped by name plays again when replayed [audio][music]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    const std::filesystem::path testDirectory = CreateMusicAsset();

    const std::string track = testDirectory.string() + "\\data\\music\\track.wav";
    backend->PlayMusic(track.c_str(), false);
    backend->StopMusic(track.c_str(), false);
    backend->PlayMusic(track.c_str(), false);
    CHECK_FALSE(backend->IsEndMusic());

    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

TEST_CASE("missing tracks stay suppressed across frame requests and stops [audio][music]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    const auto directory = CreateMusicAsset();
    const auto source = directory / "Data" / "Music" / "track.wav";
    const auto first = directory / "Data" / "Music" / "missing-one.wav";
    const auto second = directory / "Data" / "Music" / "missing-two.wav";
    const std::string firstName = first.generic_string();
    const std::string secondName = second.generic_string();
    const std::string firstWindowsName = directory.string() + "\\Data\\Music\\missing-one.wav";
    backend->PlayMusic(firstWindowsName.c_str(), false);
    backend->PlayMusic(secondName.c_str(), false);
    REQUIRE(backend->m_failedMusicNames.size() == 2);
    CHECK(backend->IsEndMusic());
    CHECK(backend->GetMusicPosition() == 0);

    // Make both files playable: any accidental retry now starts music instead of failing again.
    REQUIRE(std::filesystem::copy_file(source, first));
    REQUIRE(std::filesystem::copy_file(source, second));
    constexpr int frameRequests = 50000;
    for (int frame = 0; frame < frameRequests; ++frame)
    {
        const char* name = frame % 2 == 0 ? firstName.c_str() : secondName.c_str();
        backend->StopMusic(name, false);
        backend->StopMusic(nullptr, true);
        backend->PlayMusic(name, false);
    }
    CHECK(backend->IsEndMusic());
    CHECK(backend->m_currentMusicName.empty());
    CHECK(backend->m_failedMusicNames.size() == 2);

    backend->SetBGMVolume(0.25f);
    backend->PlayMusic(firstWindowsName.c_str(), true);
    CHECK_FALSE(backend->IsEndMusic());
    CHECK(backend->m_failedMusicNames.size() == 1);
    CHECK(ma_sound_get_volume(&backend->m_musicSound) == doctest::Approx(0.25f));
    backend->StopMusic(firstName.c_str(), false);
    backend->PlayMusic(firstName.c_str(), false);
    CHECK_FALSE(backend->IsEndMusic());
    backend->PlayMusic(secondName.c_str(), false);
    CHECK(backend->IsEndMusic());
    CHECK(backend->m_failedMusicNames.size() == 1);

    backend->Shutdown();
    std::filesystem::remove_all(directory);
}

TEST_CASE("decoder failures are suppressed until explicitly retried [audio][music]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    const auto directory = CreateMusicAsset();
    const auto source = directory / "Data" / "Music" / "track.wav";
    const auto corrupt = directory / "Data" / "Music" / "corrupt.wav";
    const std::string name = corrupt.generic_string();
    {
        std::ofstream file(corrupt, std::ios::binary);
        REQUIRE((file << "invalid audio").good());
    }
    backend->PlayMusic(name.c_str(), false);
    CHECK(backend->IsEndMusic());
    REQUIRE(backend->m_failedMusicNames.size() == 1);
    backend->PlayMusic(name.c_str(), true);
    CHECK(backend->m_failedMusicNames.size() == 1);

    REQUIRE(std::filesystem::copy_file(source, corrupt, std::filesystem::copy_options::overwrite_existing));
    backend->PlayMusic(name.c_str(), false);
    CHECK(backend->IsEndMusic());
    backend->PlayMusic(name.c_str(), true);
    CHECK_FALSE(backend->IsEndMusic());
    CHECK(backend->m_failedMusicNames.empty());

    backend->Shutdown();
    std::filesystem::remove_all(directory);
}

TEST_CASE("audio shutdown clears failed tracks even without a loaded stream [audio][music]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    const auto directory = CreateMusicAsset();
    const auto source = directory / "Data" / "Music" / "track.wav";
    const auto missing = directory / "Data" / "Music" / "missing.wav";
    const std::string name = missing.generic_string();
    backend->PlayMusic(name.c_str(), false);
    REQUIRE(backend->m_failedMusicNames.size() == 1);
    backend->Shutdown();
    CHECK(backend->m_failedMusicNames.empty());

    REQUIRE(std::filesystem::copy_file(source, missing));
    InitNoDeviceEngine(*backend);
    backend->PlayMusic(name.c_str(), false);
    CHECK_FALSE(backend->IsEndMusic());
    backend->Shutdown();
    std::filesystem::remove_all(directory);
}

TEST_CASE("music volume 0 pauses the track and a raised volume resumes it [audio][music]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    const std::filesystem::path testDirectory = CreateMusicAsset();
    const std::string track = (testDirectory / "Data" / "Music" / "track.wav").generic_string();

    backend->PlayMusic(track.c_str(), false);
    REQUIRE(ma_sound_is_playing(&backend->m_musicSound));

    backend->SetBGMVolume(0.0f);
    CHECK_FALSE(ma_sound_is_playing(&backend->m_musicSound));
    CHECK(backend->m_musicLoaded);
    // The game still sees the track as playing, as when it played silently.
    CHECK_FALSE(backend->IsEndMusic());

    backend->SetBGMVolume(0.5f);
    CHECK(ma_sound_is_playing(&backend->m_musicSound));
    CHECK_FALSE(backend->IsEndMusic());

    backend->StopMusic(nullptr, true);
    CHECK(backend->IsEndMusic());

    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

TEST_CASE("a track started at music volume 0 waits paused until the volume rises [audio][music]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    const std::filesystem::path testDirectory = CreateMusicAsset();
    const std::string track = (testDirectory / "Data" / "Music" / "track.wav").generic_string();

    backend->SetBGMVolume(0.0f);
    backend->PlayMusic(track.c_str(), true);
    REQUIRE(backend->m_musicLoaded);
    CHECK_FALSE(ma_sound_is_playing(&backend->m_musicSound));
    CHECK_FALSE(backend->IsEndMusic());

    backend->SetBGMVolume(1.0f);
    CHECK(ma_sound_is_playing(&backend->m_musicSound));

    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

TEST_CASE("at effect volume 0 a sound played once does not start and a looped one does [audio][volume]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);

    constexpr ma_uint64 sourceFrameCount = 1024;
    std::array<float, sourceFrameCount> sourceFrames{};
    sourceFrames.fill(0.25f);
    ma_audio_buffer_config bufferConfig =
        ma_audio_buffer_config_init(ma_format_f32, 1, sourceFrameCount, sourceFrames.data(), nullptr);
    ma_audio_buffer audioBuffer{};
    REQUIRE(ma_audio_buffer_init(&bufferConfig, &audioBuffer) == MA_SUCCESS);

    constexpr ESound soundId = SOUND_CLICK01;
    const int soundIndex = static_cast<int>(soundId);
    ma_sound* const sound = &backend->m_sounds[soundIndex][0];
    REQUIRE(ma_sound_init_from_data_source(&backend->m_engine, reinterpret_cast<ma_data_source*>(&audioBuffer), 0,
                                           nullptr, sound) == MA_SUCCESS);
    backend->m_soundLoaded[soundIndex] = true;
    backend->m_loadedChannels[soundIndex] = 1;
    backend->m_activeChannel[soundIndex] = 0;

    backend->SetSFXVolume(0.0f);
    CHECK_FALSE(backend->PlaySound(soundId, nullptr, false));
    CHECK_FALSE(ma_sound_is_playing(sound));

    // A looped sound starts silently, so it is heard when the volume rises.
    CHECK(backend->PlaySound(soundId, nullptr, true));
    CHECK(ma_sound_is_playing(sound));
    backend->StopSound(soundId, true);

    backend->SetSFXVolume(0.5f);
    CHECK(backend->PlaySound(soundId, nullptr, false));
    CHECK(ma_sound_is_playing(sound));

    backend->Shutdown();
    ma_audio_buffer_uninit(&audioBuffer);
}

TEST_CASE("at effect volume 0 a sound is not read until it is played with the volume up [audio][volume]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    const std::filesystem::path testDirectory = CreateMusicAsset();
    const std::wstring file = (testDirectory / "Data" / "Music" / "track.wav").wstring();
    constexpr ESound soundId = SOUND_CLICK01;
    const int soundIndex = static_cast<int>(soundId);

    backend->SetSFXVolume(0.0f);
    backend->LoadSound(soundId, file.c_str(), 1, false);
    CHECK_FALSE(backend->m_soundLoaded[soundIndex]);
    CHECK(backend->m_soundFilesLoaded == 0);
    CHECK(backend->m_soundLoadsPutOff == 1);

    CHECK_FALSE(backend->PlaySound(soundId, nullptr, false));
    CHECK_FALSE(backend->m_soundLoaded[soundIndex]);

    backend->SetSFXVolume(0.5f);
    CHECK_FALSE(backend->m_soundLoaded[soundIndex]);
    CHECK(backend->PlaySound(soundId, nullptr, false));
    CHECK(backend->m_soundLoaded[soundIndex]);
    CHECK(backend->m_soundFilesLoaded == 1);
    CHECK(ma_sound_is_playing(&backend->m_sounds[soundIndex][0]));

    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

TEST_CASE("a looped sound asked for at effect volume 0 starts when the volume rises, unless stopped "
          "[audio][volume]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    const std::filesystem::path testDirectory = CreateMusicAsset();
    const std::wstring file = (testDirectory / "Data" / "Music" / "track.wav").wstring();
    constexpr ESound loopedId = SOUND_CLICK01;
    constexpr ESound stoppedId = SOUND_WIND01;

    backend->SetSFXVolume(0.0f);
    backend->LoadSound(loopedId, file.c_str(), 1, false);
    backend->LoadSound(stoppedId, file.c_str(), 1, false);
    CHECK_FALSE(backend->PlaySound(loopedId, nullptr, true));
    CHECK_FALSE(backend->PlaySound(stoppedId, nullptr, true));
    backend->StopSound(stoppedId, true);

    backend->SetSFXVolume(1.0f);
    REQUIRE(backend->m_soundLoaded[static_cast<int>(loopedId)]);
    CHECK(ma_sound_is_playing(&backend->m_sounds[static_cast<int>(loopedId)][0]));
    CHECK(ma_sound_is_looping(&backend->m_sounds[static_cast<int>(loopedId)][0]));
    CHECK_FALSE(backend->m_soundLoaded[static_cast<int>(stoppedId)]);

    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

TEST_CASE("a sound put off at effect volume 0 and released is not loaded later [audio][volume]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    const std::filesystem::path testDirectory = CreateMusicAsset();
    const std::wstring file = (testDirectory / "Data" / "Music" / "track.wav").wstring();
    constexpr ESound soundId = SOUND_CLICK01;

    backend->SetSFXVolume(0.0f);
    backend->LoadSound(soundId, file.c_str(), 1, false);
    backend->ReleaseSound(soundId);

    backend->SetSFXVolume(1.0f);
    CHECK_FALSE(backend->PlaySound(soundId, nullptr, false));
    CHECK_FALSE(backend->m_soundLoaded[static_cast<int>(soundId)]);
    CHECK(backend->m_soundFilesLoaded == 0);

    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

TEST_CASE("the PC loads a sound when asked and the web at its first play [audio][load]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
#ifdef __EMSCRIPTEN__
    CHECK(backend->m_putOffUntilPlayed);
#else
    CHECK_FALSE(backend->m_putOffUntilPlayed);
#endif
}

TEST_CASE("a sound put off until its first play loads and starts when played [audio][load]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    backend->m_putOffUntilPlayed = true;
    const std::filesystem::path testDirectory = CreateMusicAsset();
    const std::wstring file = (testDirectory / "Data" / "Music" / "track.wav").wstring();
    constexpr ESound soundId = SOUND_WIND01;
    const int soundIndex = static_cast<int>(soundId);

    backend->LoadSound(soundId, file.c_str(), 1, false);
    CHECK_FALSE(backend->m_soundLoaded[soundIndex]);
    CHECK(backend->m_soundFilesLoaded == 0);
    CHECK(backend->m_soundLoadsPutOff == 1);

    CHECK(backend->PlaySound(soundId, nullptr, false));
    CHECK(backend->m_soundLoaded[soundIndex]);
    CHECK(backend->m_soundFilesLoaded == 1);
    CHECK(backend->m_soundLoadsPutOff == 1);
    CHECK(ma_sound_is_playing(&backend->m_sounds[soundIndex][0]));

    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

TEST_CASE("a looped sound put off until its first play loops once played [audio][load]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    backend->m_putOffUntilPlayed = true;
    const std::filesystem::path testDirectory = CreateMusicAsset();
    const std::wstring file = (testDirectory / "Data" / "Music" / "track.wav").wstring();
    constexpr ESound soundId = SOUND_WIND01;
    const int soundIndex = static_cast<int>(soundId);

    backend->LoadSound(soundId, file.c_str(), 1, false);
    CHECK(backend->PlaySound(soundId, nullptr, true));
    REQUIRE(backend->m_soundLoaded[soundIndex]);
    CHECK(ma_sound_is_playing(&backend->m_sounds[soundIndex][0]));
    CHECK(ma_sound_is_looping(&backend->m_sounds[soundIndex][0]));

    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

TEST_CASE("the interface's clicks and the hero's hits load when asked where the others wait for their play "
          "[audio][load]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    backend->m_putOffUntilPlayed = true;
    const std::filesystem::path testDirectory = CreateMusicAsset();
    const std::wstring file = (testDirectory / "Data" / "Music" / "track.wav").wstring();

    backend->LoadSound(SOUND_CLICK01, file.c_str(), 1, false);
    backend->LoadSound(SOUND_ATTACK_MELEE_HIT1, file.c_str(), 1, false);
    backend->LoadSound(SOUND_WIND01, file.c_str(), 1, false);
    CHECK(backend->m_soundLoaded[static_cast<int>(SOUND_CLICK01)]);
    CHECK(backend->m_soundLoaded[static_cast<int>(SOUND_ATTACK_MELEE_HIT1)]);
    CHECK_FALSE(backend->m_soundLoaded[static_cast<int>(SOUND_WIND01)]);
    CHECK(backend->m_soundFilesLoaded == 2);
    CHECK(backend->m_soundLoadsPutOff == 1);

    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

TEST_CASE("a sound put off until its first play and released is not loaded later [audio][load]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    backend->m_putOffUntilPlayed = true;
    const std::filesystem::path testDirectory = CreateMusicAsset();
    const std::wstring file = (testDirectory / "Data" / "Music" / "track.wav").wstring();
    constexpr ESound soundId = SOUND_WIND01;

    backend->LoadSound(soundId, file.c_str(), 1, false);
    backend->ReleaseSound(soundId);
    CHECK_FALSE(backend->PlaySound(soundId, nullptr, false));
    CHECK_FALSE(backend->m_soundLoaded[static_cast<int>(soundId)]);
    CHECK(backend->m_soundFilesLoaded == 0);

    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

TEST_CASE("a map sound unloaded on a world change loads again at its next play on the web [audio][load]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    backend->m_putOffUntilPlayed = true;
    const std::filesystem::path testDirectory = CreateMusicAsset();
    const std::wstring file = (testDirectory / "Data" / "Music" / "track.wav").wstring();
    constexpr ESound soundId = SOUND_WIND01;
    const int soundIndex = static_cast<int>(soundId);

    backend->LoadSound(soundId, file.c_str(), 2, true);
    CHECK(backend->PlaySound(soundId, nullptr, false));
    REQUIRE(backend->m_soundLoaded[soundIndex]);
    CHECK(backend->m_soundFilesLoaded == 1);

    backend->UnloadUntilPlayed(soundId);
    CHECK_FALSE(backend->m_soundLoaded[soundIndex]);
    CHECK(backend->m_loadedChannels[soundIndex] == 0);
    CHECK(backend->m_putOffSounds[soundIndex].file == file);

    // Another map's monster with this sound comes on the new map: it still sounds, loaded with its old settings.
    CHECK(backend->PlaySound(soundId, nullptr, false));
    REQUIRE(backend->m_soundLoaded[soundIndex]);
    CHECK(backend->m_soundFilesLoaded == 2);
    CHECK(backend->m_loadedChannels[soundIndex] == 2);
    CHECK(backend->m_sound3DEnabled[soundIndex]);
    CHECK(ma_sound_is_playing(&backend->m_sounds[soundIndex][0]));

    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

TEST_CASE("a map sound put off and never played stays put off on a world change [audio][load]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    backend->m_putOffUntilPlayed = true;
    const std::filesystem::path testDirectory = CreateMusicAsset();
    const std::wstring file = (testDirectory / "Data" / "Music" / "track.wav").wstring();
    constexpr ESound soundId = SOUND_WIND01;
    const int soundIndex = static_cast<int>(soundId);

    backend->LoadSound(soundId, file.c_str(), 1, false);
    backend->UnloadUntilPlayed(soundId);
    CHECK(backend->m_putOffSounds[soundIndex].file == file);
    CHECK(backend->PlaySound(soundId, nullptr, false));
    CHECK(backend->m_soundLoaded[soundIndex]);

    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

TEST_CASE("the PC and the eager sounds keep a map sound loaded on a world change [audio][load]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    const std::filesystem::path testDirectory = CreateMusicAsset();
    const std::wstring file = (testDirectory / "Data" / "Music" / "track.wav").wstring();

    backend->m_putOffUntilPlayed = false;
    backend->LoadSound(SOUND_WIND01, file.c_str(), 1, false);
    REQUIRE(backend->m_soundLoaded[static_cast<int>(SOUND_WIND01)]);
    backend->UnloadUntilPlayed(SOUND_WIND01);
    CHECK(backend->m_soundLoaded[static_cast<int>(SOUND_WIND01)]);

    backend->m_putOffUntilPlayed = true;
    backend->LoadSound(SOUND_CLICK01, file.c_str(), 1, false);
    REQUIRE(backend->m_soundLoaded[static_cast<int>(SOUND_CLICK01)]);
    backend->UnloadUntilPlayed(SOUND_CLICK01);
    CHECK(backend->m_soundLoaded[static_cast<int>(SOUND_CLICK01)]);

    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

TEST_CASE("a map sound unloaded on a world change and then released is not loaded later [audio][load]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    backend->m_putOffUntilPlayed = true;
    const std::filesystem::path testDirectory = CreateMusicAsset();
    const std::wstring file = (testDirectory / "Data" / "Music" / "track.wav").wstring();
    constexpr ESound soundId = SOUND_WIND01;

    backend->LoadSound(soundId, file.c_str(), 1, false);
    CHECK(backend->PlaySound(soundId, nullptr, false));
    backend->UnloadUntilPlayed(soundId);
    backend->ReleaseSound(soundId);
    CHECK_FALSE(backend->PlaySound(soundId, nullptr, false));
    CHECK_FALSE(backend->m_soundLoaded[static_cast<int>(soundId)]);

    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

TEST_CASE("a 2D sound skips the spatializer and the pitch stage, a 3D one keeps the spatializer [audio][flags]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    InitNoDeviceEngine(*backend);
    const std::filesystem::path testDirectory = CreateMusicAsset();
    const std::wstring file = (testDirectory / "Data" / "Music" / "track.wav").wstring();
    constexpr ESound flatId = SOUND_WIND01;
    constexpr ESound placedId = SOUND_RAIN01;

    backend->LoadSound(flatId, file.c_str(), 2, false);
    backend->LoadSound(placedId, file.c_str(), 2, true);
    REQUIRE(backend->m_soundLoaded[static_cast<int>(flatId)]);
    REQUIRE(backend->m_soundLoaded[static_cast<int>(placedId)]);
    for (int channel = 0; channel < 2; ++channel)
    {
        const ma_sound& flat = backend->m_sounds[static_cast<int>(flatId)][channel];
        const ma_sound& placed = backend->m_sounds[static_cast<int>(placedId)][channel];
        CHECK_FALSE(ma_sound_is_spatialization_enabled(&flat));
        CHECK(ma_sound_is_spatialization_enabled(&placed));
        // The file is decoded to the engine's rate, so miniaudio keeps the pitch stage off.
        CHECK(flat.engineNode.isPitchDisabled);
        CHECK(placed.engineNode.isPitchDisabled);
    }

    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

TEST_CASE("on more than two output channels a 2D sound keeps the spatializer [audio][flags]")
{
    auto backend = std::make_unique<mu::MiniAudioBackend>();
    ma_engine_config engineConfig = ma_engine_config_init();
    engineConfig.noDevice = MA_TRUE;
    engineConfig.channels = 6;
    engineConfig.sampleRate = 48000;
    REQUIRE(ma_engine_init(&engineConfig, &backend->m_engine) == MA_SUCCESS);
    backend->m_initialized = true;
    const std::filesystem::path testDirectory = CreateMusicAsset();
    const std::wstring file = (testDirectory / "Data" / "Music" / "track.wav").wstring();
    constexpr ESound flatId = SOUND_WIND01;

    backend->LoadSound(flatId, file.c_str(), 1, false);
    REQUIRE(backend->m_soundLoaded[static_cast<int>(flatId)]);
    const ma_sound& flat = backend->m_sounds[static_cast<int>(flatId)][0];
    CHECK(ma_sound_is_spatialization_enabled(&flat));
    CHECK(flat.engineNode.isPitchDisabled);

    backend->Shutdown();
    std::filesystem::remove_all(testDirectory);
}

#ifdef _EDITOR
namespace
{
// An audio backend that counts the sound effects started and stopped.
class CountingAudio final : public mu::IPlatformAudio
{
public:
    int played = 0;
    int playedLooped = 0;
    int stopped = 0;

    bool Initialize() override
    {
        return true;
    }
    void Shutdown() override {}
    void LoadSound(ESound, const wchar_t*, int, bool) override {}
    bool PlaySound(ESound, const void*, bool looped) override
    {
        ++(looped ? playedLooped : played);
        return true;
    }
    void StopSound(ESound, bool) override
    {
        ++stopped;
    }
    void AllStopSound() override {}
    void ReleaseSound(ESound) override {}
    void Set3DSoundPosition() override {}
    void SetVolume(ESound, long) override {}
    void SetMasterVolume(long) override {}
    void PlayMusic(const char*, bool) override {}
    void StopMusic(const char*, bool) override {}
    bool IsEndMusic() override
    {
        return true;
    }
    int GetMusicPosition() override
    {
        return 0;
    }
    void SetBGMVolume(float) override {}
    void SetSFXVolume(float) override {}
    float GetBGMVolume() const override
    {
        return 1.0f;
    }
    float GetSFXVolume() const override
    {
        return 1.0f;
    }
};
} // namespace

TEST_CASE("the editor's mute starts no sound effect played once, and lets looped ones and stops through "
          "[audio][editor]")
{
    CountingAudio audio;
    mu::IPlatformAudio* const previous = g_platformAudio;
    g_platformAudio = &audio;

    Audio::EditorMute::SetMuted(true);
    PlayBuffer(SOUND_CLICK01, nullptr, FALSE);
    PlayBuffer(SOUND_CLICK01, nullptr, TRUE);
    StopBuffer(SOUND_CLICK01, TRUE);
    CHECK(audio.played == 0);
    CHECK(audio.playedLooped == 1);
    CHECK(audio.stopped == 1);

    Audio::EditorMute::SetMuted(false);
    PlayBuffer(SOUND_CLICK01, nullptr, FALSE);
    CHECK(audio.played == 1);

    g_platformAudio = previous;
}
#endif // _EDITOR
