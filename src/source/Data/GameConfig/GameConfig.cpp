#include "stdafx.h"
#include "GameConfig.h"

#ifdef _WIN32
#include <imagehlp.h>
#endif

#include <algorithm>
#include <array>

#include "GameConfigConstants.h"
#include "GameConfigValidation.h"
#include "Core/Platform/WinCompat.h"
#include "Core/Platform/WinIni.h"  // private-profile (.ini) API
#include "Core/Platform/Dpapi.h"   // Legacy credential format migration
#include "Core/Platform/PlatformCrypto.h"
#include "UI/Chat/ChatMacroFile.h"

GameConfig& GameConfig::GetInstance()
{
    static GameConfig instance;
    return instance;
}

GameConfig::GameConfig()
{
    // Get executable directory and construct config path
    wchar_t exePath[MAX_PATH];
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);

    // Find the last path separator to get the directory. GetModuleFileNameW
    // returns backslashes on Windows but forward slashes on Linux (issue #462),
    // so accept either; truncating on the wrong one leaves the whole exe path
    // glued to "config.ini", and the file is silently never found (every
    // setting then falls back to its default).
    wchar_t* lastBackslash = wcsrchr(exePath, L'\\');
    wchar_t* lastForwardSlash = wcsrchr(exePath, L'/');
    // Relational comparison of pointers into different arrays (or with null) is
    // undefined behavior, and on Linux one of these is always null, so pick the
    // later separator only when both exist.
    wchar_t* lastSlash = nullptr;
    if (lastBackslash && lastForwardSlash)
        lastSlash = (lastBackslash > lastForwardSlash) ? lastBackslash : lastForwardSlash;
    else
        lastSlash = lastBackslash ? lastBackslash : lastForwardSlash;
    if (lastSlash)
    {
        *(lastSlash + 1) = L'\0';  // Keep the trailing separator
    }

    m_configPath = exePath;
    m_configPath += L"config.ini";

    Load();
}

void GameConfig::Load()
{
    using namespace CfgSections;
    using namespace CfgKeys;
    using namespace CfgDefaults;

    m_windowWidth  = ReadInt(CfgSectionWindow, CfgKeyWidth, CfgDefaultWindowWidth);
    m_windowHeight = ReadInt(CfgSectionWindow, CfgKeyHeight, CfgDefaultWindowHeight);
    m_windowMode   = ReadBool(CfgSectionWindow, CfgKeyWindowed, CfgDefaultWindowed);

    m_soundVolume  = ReadInt(CfgSectionAudio, CfgKeySoundVolume, CfgDefaultSoundVolume);
    m_musicVolume  = ReadInt(CfgSectionAudio, CfgKeyMusicVolume, CfgDefaultMusicVolume);
    m_backgroundSound = ReadBool(CfgSectionAudio, CfgKeyBackgroundSound, CfgDefaultBackgroundSound);

    m_rememberMe        = ReadBool(CfgSectionLogin, CfgKeyRememberMe, CfgDefaultRememberMe);
    m_savePassword      = ReadBool(CfgSectionLogin, CfgKeySavePassword, CfgDefaultSavePassword);
    m_languageSelection = ReadString(CfgSectionLogin, CfgKeyLanguage, CfgDefaultLanguage);
    m_encryptedUsername = ReadString(CfgSectionLogin, CfgKeyEncryptedUsername, CfgDefaultEncryptedUsername);
    m_encryptedPassword = ReadString(CfgSectionLogin, CfgKeyEncryptedPassword, CfgDefaultEncryptedPassword);
    m_lastCharacter     = ReadString(CfgSectionLogin, CfgKeyLastCharacter, L"");

    m_serverIP = GameConfigValidation::ValidateServerIP(
        ReadString(CfgSectionConnectionSettings, CfgKeyServerIP, CfgDefaultServerIP), CfgDefaultServerIP);
    m_serverPort = GameConfigValidation::ValidateServerPort(
        ReadInt(CfgSectionConnectionSettings, CfgKeyServerPort, CfgDefaultServerPort), CfgDefaultServerPort);

    m_chatCommandFavourites = ReadStringList(L"ChatCommands", L"Favourite");
    m_chatCommandTemplates = ReadStringList(L"ChatCommands", L"Template");
    m_gmItemFavourites = ReadStringList(L"GmPanel", L"Item");

    m_uiLocale = ReadString(CfgSectionUI, CfgKeyUILocale, CfgDefaultUILocale);
    m_fontSelection = ReadString(CfgSectionUI, CfgKeyFont, CfgDefaultFont);
    m_rmlTheme = ReadString(CfgSectionUI, CfgKeyRmlTheme, CfgDefaultRmlTheme);
    m_uiScalePercent = std::clamp(ReadInt(CfgSectionUI, CfgKeyUIScalePercent, CfgDefaultUIScalePercent),
                                  CfgDefaults::CfgMinUIScalePercent, CfgDefaults::CfgMaxUIScalePercent);
    m_overheadPlayerNames = ReadBool(CfgSectionUI, CfgKeyOverheadPlayerNames, CfgDefaultOverheadPlayerNames);
    m_overheadNpcNames = ReadBool(CfgSectionUI, CfgKeyOverheadNpcNames, CfgDefaultOverheadNpcNames);
    m_overheadTitles = ReadBool(CfgSectionUI, CfgKeyOverheadTitles, CfgDefaultOverheadTitles);
    m_titleEffects = ReadBool(CfgSectionUI, CfgKeyTitleEffects, CfgDefaultTitleEffects);
    // -1: no key, the device decides (Render::Effects::SeasonEcho::OtherEchoesOn).
    if (const int otherEchoes = ReadInt(CfgSectionUI, CfgKeyOtherEchoes, -1); otherEchoes >= 0)
        m_otherEchoes = otherEchoes != 0;
    else
        m_otherEchoes.reset();
    m_hudEffects = ReadBool(CfgSectionUI, CfgKeyHudEffects, CfgDefaultHudEffects);
    m_titlesTownsOnly = ReadBool(CfgSectionUI, CfgKeyTitlesTownsOnly, CfgDefaultTitlesTownsOnly);
    m_declineInvitations = ReadBool(CfgSectionUI, CfgKeyDeclineInvitations, CfgDefaultDeclineInvitations);
    LoadLootFilter();
    m_interfaceView = ReadString(CfgSectionUI, CfgKeyInterfaceView, CfgDefaultInterfaceView);
    m_controls = ReadString(CfgSectionUI, CfgKeyControls, CfgDefaultControls);
    SetTouchButtonSize(ReadInt(CfgSectionUI, CfgKeyTouchButtonSize, CfgDefaultTouchButtonSize));
    m_touchTopRow = ReadBool(CfgSectionUI, CfgKeyTouchTopRow, CfgDefaultTouchTopRow);
    m_warmUpWindows = ReadBool(CfgSectionUI, CfgKeyWarmUpWindows, CfgDefaultWarmUpWindows);
    m_gamepad = ReadBool(CfgSectionUI, CfgKeyGamepad, CfgDefaultGamepad);
    m_gamepadRumble = ReadBool(CfgSectionUI, CfgKeyGamepadRumble, CfgDefaultGamepadRumble);
    SetGamepadDeadZone(ReadInt(CfgSectionUI, CfgKeyGamepadDeadZone, CfgDefaultGamepadDeadZone));
    SetGamepadPointerSpeed(ReadInt(CfgSectionUI, CfgKeyGamepadPointerSpeed, CfgDefaultGamepadPointerSpeed));
    SetGamepadGlyphs(ReadInt(CfgSectionUI, CfgKeyGamepadGlyphs, CfgDefaultGamepadGlyphs));
    m_gamepadCardSeen = ReadBool(CfgSectionUI, CfgKeyGamepadCardSeen, CfgDefaultGamepadCardSeen);
    m_gamepadAttackToggle = ReadBool(CfgSectionUI, CfgKeyGamepadAttackToggle, CfgDefaultGamepadAttackToggle);
    m_gamepadPageToggle = ReadBool(CfgSectionUI, CfgKeyGamepadPageToggle, CfgDefaultGamepadPageToggle);
    m_gamepadHintsSeen = ReadInt(CfgSectionUI, CfgKeyGamepadHintsSeen, CfgDefaultGamepadHintsSeen);
    SetGamepadLayout(ReadInt(CfgSectionUI, CfgKeyGamepadLayout, CfgDefaultGamepadLayout));
    m_zenWalkPickup = ReadBool(CfgSectionUI, CfgKeyZenWalkPickup, CfgDefaultZenWalkPickup);
    m_enableAnimationTaskPool =
        ReadString(CfgSectionUI, CfgKeyEnableAnimationTaskPool, CfgDefaultEnableAnimationTaskPool);
    m_reuseCharacterBones = ReadBool(CfgSectionUI, CfgKeyReuseCharacterBones, CfgDefaultReuseCharacterBones);

    m_zoom = ReadInt(CfgSectionCamera, CfgKeyZoom, CfgDefaultZoom);
    m_cameraMode = ReadInt(CfgSectionCamera, CfgKeyCameraMode, CfgDefaultCameraMode);
    m_zoomLock = ReadBool(CfgSectionCamera, CfgKeyZoomLock, CfgDefaultZoomLock);
    m_zoomLevel = ReadInt(CfgSectionCamera, CfgKeyZoomLevel, CfgDefaultZoomLevel);
    m_orbitYaw = ReadInt(CfgSectionCamera, CfgKeyOrbitYaw, 0);
    m_orbitPitch = ReadInt(CfgSectionCamera, CfgKeyOrbitPitch, 0);
    m_sortParticleDraws = ReadBool(CfgSectionRender, CfgKeySortParticleDraws, CfgDefaultSortParticleDraws);
    m_preloadMonsters = ReadBool(CfgSectionRender, CfgKeyPreloadMonsters, CfgDefaultPreloadMonsters);
    m_vsyncEnabled = ReadBool(CfgSectionRender, CfgKeyVSync, CfgDefaultVSync);
    m_look = ReadLookPreset(m_configPath);
    m_hadSavedLook = HasSavedLook(m_configPath);
    m_anisotropy =
        GameConfigValidation::ValidateAnisotropy(ReadInt(CfgSectionRender, CfgKeyAnisotropy, CfgDefaultAnisotropy));
    m_antialiasing = GameConfigValidation::ValidateAntialiasing(
        ReadInt(CfgSectionRender, CfgKeyAntialiasing, CfgDefaultAntialiasing));
    m_enhancedLighting = ReadBool(CfgSectionRender, CfgKeyEnhancedLighting, CfgDefaultEnhancedLighting);
    m_dynamicLights = ReadBool(CfgSectionRender, CfgKeyDynamicLights, CfgDefaultDynamicLights);
    m_lightMood = ReadBool(CfgSectionRender, CfgKeyLightMood, CfgDefaultLightMood);
    m_postProcessing = ReadBool(CfgSectionRender, CfgKeyPostProcessing, CfgDefaultPostProcessing);
    m_graphicsPreset = GameConfigValidation::ValidateGraphicsPreset(
        ReadString(CfgSectionRender, CfgKeyGraphicsPreset, CfgDefaultGraphicsPreset));
    m_fxaa = ReadBool(CfgSectionRender, CfgKeyFxaa, CfgDefaultFxaa);
    m_hdTextures = ReadBool(CfgSectionRender, CfgKeyHdTextures, CfgDefaultHdTextures);
    SetHdTextureSize(ReadInt(CfgSectionRender, CfgKeyHdTextureSize, CfgDefaultHdTextureSize));
    m_smoothModels = std::clamp(ReadInt(CfgSectionRender, CfgKeySmoothModels, CfgDefaultSmoothModels), 0, 2);
    m_terrainDetail = std::clamp(ReadInt(CfgSectionRender, CfgKeyTerrainDetail, CfgDefaultTerrainDetail),
                                 CfgMinTerrainDetail, CfgMaxTerrainDetail);
    m_terrainDetailStrength =
        std::clamp(ReadInt(CfgSectionRender, CfgKeyTerrainDetailStrength, CfgDefaultTerrainDetailStrength),
                   CfgMinTerrainDetailStrength, CfgMaxTerrainDetailStrength);
    m_terrainVariation = std::clamp(ReadInt(CfgSectionRender, CfgKeyTerrainVariation, CfgDefaultTerrainVariation),
                                    CfgMinTerrainVariation, CfgMaxTerrainVariation);
    m_terrainVariationStrength =
        std::clamp(ReadInt(CfgSectionRender, CfgKeyTerrainVariationStrength, CfgDefaultTerrainVariationStrength),
                   CfgMinTerrainVariationStrength, CfgMaxTerrainVariationStrength);
    m_terrainWater =
        std::clamp(ReadInt(CfgSectionRender, CfgKeyTerrainWater, CfgDefaultTerrainWater), CfgMinTerrainWater,
                   CfgMaxTerrainWater);
    m_terrainWaterStrength =
        std::clamp(ReadInt(CfgSectionRender, CfgKeyTerrainWaterStrength, CfgDefaultTerrainWaterStrength),
                   CfgMinTerrainWaterStrength, CfgMaxTerrainWaterStrength);
    m_ssao = std::clamp(ReadInt(CfgSectionRender, CfgKeySsao, CfgDefaultSsao), CfgMinSsao, CfgMaxSsao);
    m_ssaoStrength = std::clamp(ReadInt(CfgSectionRender, CfgKeySsaoStrength, CfgDefaultSsaoStrength),
                                CfgMinSsaoStrength, CfgMaxSsaoStrength);
    m_wind = std::clamp(ReadInt(CfgSectionRender, CfgKeyWind, CfgDefaultWind), CfgMinWind, CfgMaxWind);
    m_windStrength = std::clamp(ReadInt(CfgSectionRender, CfgKeyWindStrength, CfgDefaultWindStrength),
                                CfgMinWindStrength, CfgMaxWindStrength);
    m_smoothAnimation = std::clamp(ReadInt(CfgSectionRender, CfgKeySmoothAnimation, CfgDefaultSmoothAnimation),
                                   CfgMinSmoothAnimation, CfgMaxSmoothAnimation);
    m_animationFadeMs = std::clamp(ReadInt(CfgSectionRender, CfgKeyAnimationFadeMs, CfgDefaultAnimationFadeMs),
                                   CfgMinAnimationFadeMs, CfgMaxAnimationFadeMs);
    m_skillLightPools =
        std::clamp(ReadInt(CfgSectionRender, CfgKeySkillLightPools, CfgDefaultSkillFx), CfgMinSkillFx, CfgMaxSkillFx);
    m_softParticles =
        std::clamp(ReadInt(CfgSectionRender, CfgKeySoftParticles, CfgDefaultSkillFx), CfgMinSkillFx, CfgMaxSkillFx);
    m_flipbookBlending =
        std::clamp(ReadInt(CfgSectionRender, CfgKeyFlipbookBlending, CfgDefaultSkillFx), CfgMinSkillFx, CfgMaxSkillFx);
    m_smoothTrails =
        std::clamp(ReadInt(CfgSectionRender, CfgKeySmoothTrails, CfgDefaultSkillFx), CfgMinSkillFx, CfgMaxSkillFx);
    m_skillGroundMarks = std::clamp(ReadInt(CfgSectionRender, CfgKeySkillGroundMarks, CfgDefaultSkillFx),
                                    CfgMinSkillFx, CfgMaxSkillFx);
    m_skillHotCores =
        std::clamp(ReadInt(CfgSectionRender, CfgKeySkillHotCores, CfgDefaultSkillFx), CfgMinSkillFx, CfgMaxSkillFx);
    m_haze = std::clamp(ReadInt(CfgSectionRender, CfgKeyHaze, CfgDefaultHaze), CfgMinHaze, CfgMaxHaze);
    m_hazeStrength = std::clamp(ReadInt(CfgSectionRender, CfgKeyHazeStrength, CfgDefaultHazeStrength),
                                CfgMinHazeStrength, CfgMaxHazeStrength);
    m_particles =
        std::clamp(ReadInt(CfgSectionRender, CfgKeyParticles, CfgDefaultParticles), CfgMinParticles, CfgMaxParticles);
    m_particlesStrength =
        std::clamp(ReadInt(CfgSectionRender, CfgKeyParticlesStrength, CfgDefaultParticlesStrength),
                   CfgMinParticlesStrength, CfgMaxParticlesStrength);
    m_torchLights = std::clamp(ReadInt(CfgSectionRender, CfgKeyTorchLights, CfgDefaultTorchLights), CfgMinTorchLights,
                               CfgMaxTorchLights);
    m_torchLightsStrength =
        std::clamp(ReadInt(CfgSectionRender, CfgKeyTorchLightsStrength, CfgDefaultTorchLightsStrength),
                   CfgMinTorchLightsStrength, CfgMaxTorchLightsStrength);
    m_foliageSmoothing = std::clamp(ReadInt(CfgSectionRender, CfgKeyFoliageSmoothing, CfgDefaultFoliageSmoothing),
                                    CfgMinFoliageSmoothing, CfgMaxFoliageSmoothing);
    m_foliageSmoothingStrength =
        std::clamp(ReadInt(CfgSectionRender, CfgKeyFoliageSmoothingStrength, CfgDefaultFoliageSmoothingStrength),
                   CfgMinFoliageSmoothingStrength, CfgMaxFoliageSmoothingStrength);
    m_sunShadowSoftEdges =
        std::clamp(ReadInt(CfgSectionRender, CfgKeySunShadowSoftEdges, CfgDefaultSunShadowSoftEdges),
                   CfgMinSunShadowSoftEdges, CfgMaxSunShadowSoftEdges);
    m_sunShadowSoftEdgesStrength =
        std::clamp(ReadInt(CfgSectionRender, CfgKeySunShadowSoftEdgesStrength, CfgDefaultSunShadowSoftEdgesStrength),
                   CfgMinSunShadowSoftEdgesStrength, CfgMaxSunShadowSoftEdgesStrength);
    m_sunShadows = GameConfigValidation::ValidateSunShadows(
        ReadInt(CfgSectionRender, CfgKeySunShadows, CfgDefaultSunShadows));
    m_sharpen = GameConfigValidation::ValidateSharpen(ReadInt(CfgSectionRender, CfgKeySharpen, CfgDefaultSharpen));
    m_lowFpsHint = ReadBool(CfgSectionRender, CfgKeyLowFpsHint, CfgDefaultLowFpsHint);
    m_lowFpsHintKept =
        GameConfigValidation::ParseGraphicsPreset(ReadString(CfgSectionRender, CfgKeyLowFpsHintKept, L""));
    m_classicGraphicsReset = ReadBool(CfgSectionRender, CfgKeyClassicGraphicsReset, CfgDefaultClassicGraphicsReset);

    m_renderBackend = GameConfigValidation::ValidateRenderBackend(
        ReadString(CfgSectionRender, CfgKeyRenderBackend, CfgDefaultRenderBackend), CfgDefaultRenderBackend);
    m_disableEffects = ReadBool(CfgSectionRender, CfgKeyDisableEffects, CfgDefaultDisableEffects);
    m_disableParticles = ReadBool(CfgSectionRender, CfgKeyDisableParticles, CfgDefaultDisableParticles);
    m_disableSkillEffectModels =
        ReadBool(CfgSectionRender, CfgKeyDisableSkillEffectModels, CfgDefaultDisableSkillEffectModels);
    m_disableBoids = ReadBool(CfgSectionRender, CfgKeyDisableBoids, CfgDefaultDisableBoids);
    m_disableWingShadow = ReadBool(CfgSectionRender, CfgKeyDisableWingShadow, CfgDefaultDisableWingShadow);
    m_disableBodyShadows = ReadBool(CfgSectionRender, CfgKeyDisableBodyShadows, CfgDefaultDisableBodyShadows);
    m_softShadows = ReadBool(CfgSectionRender, CfgKeySoftShadows, CfgDefaultSoftShadows);
    m_fpsCap = ReadInt(CfgSectionRender, CfgKeyFpsCap, CfgDefaultFpsCap);
    m_effectLevel = std::clamp(ReadInt(CfgSectionRender, CfgKeyEffectLevel, CfgDefaultEffectLevel),
                               CfgMinEffectLevel, CfgMaxEffectLevel);
    m_fullEffects = ReadBool(CfgSectionRender, CfgKeyFullEffects, CfgDefaultFullEffects);

    // Strip keys/sections we used to write but no longer use, so user config
    // files don't accumulate orphans. Append one line per retired key — no
    // central registry of valid keys to keep in sync.
    RemoveObsoleteKey(CfgSectionGraphics, L"RenderTextType");
    RemoveObsoleteKey(CfgSectionGraphics, L"ColorDepth");      // 16/32bpp toggle, dead since fullscreen uses GetDesktopBitsPerPel
    RemoveObsoleteKey(CfgSectionAudio,    L"SoundEnabled");   // replaced by SoundVolume==0
    RemoveObsoleteKey(CfgSectionAudio,    L"MusicEnabled");   // replaced by MusicVolume==0
    RemoveObsoleteKey(CfgSectionAudio,    L"VolumeLevel");    // legacy single-volume key
    RemoveObsoleteKey(CfgSectionLogin,    L"Version");        // launcher metadata, never read by client
    RemoveObsoleteKey(CfgSectionLogin,    L"TestVersion");    // launcher metadata, never read by client
    RemoveObsoleteKey(CfgSectionRender,   L"CoreProfile");    // OpenGL context flag, unused since SDL GPU
    RemoveObsoleteSection(CfgSectionGraphics);                // empty after RenderTextType + ColorDepth removal
    RemoveObsoleteSection(L"PARTITION");                      // launcher metadata, never read by client
}

void GameConfig::Save()
{
    using namespace CfgSections;
    using namespace CfgKeys;

    WriteInt(CfgSectionWindow, CfgKeyWidth, m_windowWidth);
    WriteInt(CfgSectionWindow, CfgKeyHeight, m_windowHeight);
    WriteBool(CfgSectionWindow, CfgKeyWindowed, m_windowMode);

    WriteInt(CfgSectionAudio, CfgKeySoundVolume, m_soundVolume);
    WriteInt(CfgSectionAudio, CfgKeyMusicVolume, m_musicVolume);
    WriteBool(CfgSectionAudio, CfgKeyBackgroundSound, m_backgroundSound);

    WriteBool(CfgSectionLogin, CfgKeyRememberMe, m_rememberMe);
    WriteBool(CfgSectionLogin, CfgKeySavePassword, m_savePassword);
    WriteString(CfgSectionLogin, CfgKeyLanguage, m_languageSelection);
    WriteString(CfgSectionLogin, CfgKeyEncryptedUsername, m_encryptedUsername);
    WriteString(CfgSectionLogin, CfgKeyEncryptedPassword, m_encryptedPassword);

    WriteString(CfgSectionConnectionSettings, CfgKeyServerIP, m_serverIP);
    WriteInt(CfgSectionConnectionSettings, CfgKeyServerPort, m_serverPort);

    WriteStringList(L"ChatCommands", L"Favourite", m_chatCommandFavourites);
    WriteStringList(L"ChatCommands", L"Template", m_chatCommandTemplates);
    WriteStringList(L"GmPanel", L"Item", m_gmItemFavourites);

    WriteString(CfgSectionUI, CfgKeyUILocale, m_uiLocale);
    WriteString(CfgSectionUI, CfgKeyFont, m_fontSelection);
    WriteString(CfgSectionUI, CfgKeyRmlTheme, m_rmlTheme);
    WriteInt(CfgSectionUI, CfgKeyUIScalePercent, m_uiScalePercent);
    WriteBool(CfgSectionUI, CfgKeyOverheadPlayerNames, m_overheadPlayerNames);
    WriteBool(CfgSectionUI, CfgKeyOverheadNpcNames, m_overheadNpcNames);
    WriteBool(CfgSectionUI, CfgKeyOverheadTitles, m_overheadTitles);
    WriteBool(CfgSectionUI, CfgKeyTitleEffects, m_titleEffects);
    if (m_otherEchoes.has_value())
        WriteBool(CfgSectionUI, CfgKeyOtherEchoes, *m_otherEchoes);
    else
        RemoveObsoleteKey(CfgSectionUI, CfgKeyOtherEchoes);
    WriteBool(CfgSectionUI, CfgKeyHudEffects, m_hudEffects);
    WriteBool(CfgSectionUI, CfgKeyTitlesTownsOnly, m_titlesTownsOnly);
    WriteBool(CfgSectionUI, CfgKeyDeclineInvitations, m_declineInvitations);
    SaveLootFilter();
    WriteString(CfgSectionUI, CfgKeyInterfaceView, m_interfaceView);
    WriteString(CfgSectionUI, CfgKeyControls, m_controls);
    WriteInt(CfgSectionUI, CfgKeyTouchButtonSize, m_touchButtonSize);
    WriteBool(CfgSectionUI, CfgKeyTouchTopRow, m_touchTopRow);
    WriteBool(CfgSectionUI, CfgKeyWarmUpWindows, m_warmUpWindows);
    WriteBool(CfgSectionUI, CfgKeyGamepad, m_gamepad);
    WriteBool(CfgSectionUI, CfgKeyGamepadRumble, m_gamepadRumble);
    WriteInt(CfgSectionUI, CfgKeyGamepadDeadZone, m_gamepadDeadZone);
    WriteInt(CfgSectionUI, CfgKeyGamepadPointerSpeed, m_gamepadPointerSpeed);
    WriteInt(CfgSectionUI, CfgKeyGamepadGlyphs, m_gamepadGlyphs);
    WriteBool(CfgSectionUI, CfgKeyGamepadCardSeen, m_gamepadCardSeen);
    WriteBool(CfgSectionUI, CfgKeyGamepadAttackToggle, m_gamepadAttackToggle);
    WriteBool(CfgSectionUI, CfgKeyGamepadPageToggle, m_gamepadPageToggle);
    WriteInt(CfgSectionUI, CfgKeyGamepadHintsSeen, m_gamepadHintsSeen);
    WriteInt(CfgSectionUI, CfgKeyGamepadLayout, m_gamepadLayout);
    WriteBool(CfgSectionUI, CfgKeyZenWalkPickup, m_zenWalkPickup);

    SaveCamera();
    WriteBool(CfgSectionRender, CfgKeyVSync, m_vsyncEnabled);
    WriteString(CfgSectionRender, CfgKeyLook, GameConfigValidation::FormatLook(m_look));
    WriteInt(CfgSectionRender, CfgKeyAnisotropy, m_anisotropy);
    WriteInt(CfgSectionRender, CfgKeyAntialiasing, m_antialiasing);
    WriteBool(CfgSectionRender, CfgKeyEnhancedLighting, m_enhancedLighting);
    WriteBool(CfgSectionRender, CfgKeyDynamicLights, m_dynamicLights);
    WriteBool(CfgSectionRender, CfgKeyLightMood, m_lightMood);
    WriteBool(CfgSectionRender, CfgKeyPostProcessing, m_postProcessing);
    WriteString(CfgSectionRender, CfgKeyGraphicsPreset, GameConfigValidation::FormatGraphicsPreset(m_graphicsPreset));
    WriteBool(CfgSectionRender, CfgKeyFxaa, m_fxaa);
    WriteBool(CfgSectionRender, CfgKeyHdTextures, m_hdTextures);
    WriteInt(CfgSectionRender, CfgKeyHdTextureSize, m_hdTextureSize);
    WriteInt(CfgSectionRender, CfgKeySmoothModels, m_smoothModels);
    WriteInt(CfgSectionRender, CfgKeyTerrainDetail, m_terrainDetail);
    WriteInt(CfgSectionRender, CfgKeyTerrainDetailStrength, m_terrainDetailStrength);
    WriteInt(CfgSectionRender, CfgKeyTerrainVariation, m_terrainVariation);
    WriteInt(CfgSectionRender, CfgKeyTerrainVariationStrength, m_terrainVariationStrength);
    WriteInt(CfgSectionRender, CfgKeyTerrainWater, m_terrainWater);
    WriteInt(CfgSectionRender, CfgKeyTerrainWaterStrength, m_terrainWaterStrength);
    WriteInt(CfgSectionRender, CfgKeySsao, m_ssao);
    WriteInt(CfgSectionRender, CfgKeySsaoStrength, m_ssaoStrength);
    WriteInt(CfgSectionRender, CfgKeyWind, m_wind);
    WriteInt(CfgSectionRender, CfgKeyWindStrength, m_windStrength);
    WriteInt(CfgSectionRender, CfgKeySmoothAnimation, m_smoothAnimation);
    WriteInt(CfgSectionRender, CfgKeyAnimationFadeMs, m_animationFadeMs);
    WriteInt(CfgSectionRender, CfgKeySkillLightPools, m_skillLightPools);
    WriteInt(CfgSectionRender, CfgKeySoftParticles, m_softParticles);
    WriteInt(CfgSectionRender, CfgKeyFlipbookBlending, m_flipbookBlending);
    WriteInt(CfgSectionRender, CfgKeySmoothTrails, m_smoothTrails);
    WriteInt(CfgSectionRender, CfgKeySkillGroundMarks, m_skillGroundMarks);
    WriteInt(CfgSectionRender, CfgKeySkillHotCores, m_skillHotCores);
    WriteInt(CfgSectionRender, CfgKeyHaze, m_haze);
    WriteInt(CfgSectionRender, CfgKeyHazeStrength, m_hazeStrength);
    WriteInt(CfgSectionRender, CfgKeyParticles, m_particles);
    WriteInt(CfgSectionRender, CfgKeyParticlesStrength, m_particlesStrength);
    WriteInt(CfgSectionRender, CfgKeyTorchLights, m_torchLights);
    WriteInt(CfgSectionRender, CfgKeyTorchLightsStrength, m_torchLightsStrength);
    WriteInt(CfgSectionRender, CfgKeyFoliageSmoothing, m_foliageSmoothing);
    WriteInt(CfgSectionRender, CfgKeyFoliageSmoothingStrength, m_foliageSmoothingStrength);
    WriteInt(CfgSectionRender, CfgKeySunShadowSoftEdges, m_sunShadowSoftEdges);
    WriteInt(CfgSectionRender, CfgKeySunShadowSoftEdgesStrength, m_sunShadowSoftEdgesStrength);
    WriteInt(CfgSectionRender, CfgKeySunShadows, m_sunShadows);
    WriteInt(CfgSectionRender, CfgKeySharpen, m_sharpen);
    SaveLowFpsHint();
    // Only the Classic client ever sets it: the Remaster's config.ini never gets the line.
    if (m_classicGraphicsReset)
    {
        WriteBool(CfgSectionRender, CfgKeyClassicGraphicsReset, true);
    }
    WriteBool(CfgSectionRender, CfgKeyDisableEffects, m_disableEffects);
    WriteBool(CfgSectionRender, CfgKeyDisableParticles, m_disableParticles);
    WriteBool(CfgSectionRender, CfgKeyDisableSkillEffectModels, m_disableSkillEffectModels);
    WriteBool(CfgSectionRender, CfgKeyDisableBoids, m_disableBoids);
    WriteBool(CfgSectionRender, CfgKeyDisableWingShadow, m_disableWingShadow);
    WriteBool(CfgSectionRender, CfgKeyDisableBodyShadows, m_disableBodyShadows);
    WriteBool(CfgSectionRender, CfgKeySoftShadows, m_softShadows);
    WriteInt(CfgSectionRender, CfgKeyFpsCap, m_fpsCap);
    WriteInt(CfgSectionRender, CfgKeyEffectLevel, m_effectLevel);
    WriteBool(CfgSectionRender, CfgKeyFullEffects, m_fullEffects);
}

void GameConfig::SaveCamera()
{
    using namespace CfgSections;
    using namespace CfgKeys;

    WriteInt(CfgSectionCamera, CfgKeyZoom, m_zoom);
    WriteInt(CfgSectionCamera, CfgKeyCameraMode, m_cameraMode);
    WriteBool(CfgSectionCamera, CfgKeyZoomLock, m_zoomLock);
    WriteInt(CfgSectionCamera, CfgKeyZoomLevel, m_zoomLevel);
    WriteInt(CfgSectionCamera, CfgKeyOrbitYaw, m_orbitYaw);
    WriteInt(CfgSectionCamera, CfgKeyOrbitPitch, m_orbitPitch);
}

LookPreset ReadLookPreset(const std::filesystem::path& configFile)
{
    std::array<wchar_t, 32> buffer{};
    GetPrivateProfileStringW(CfgSections::CfgSectionRender, CfgKeys::CfgKeyLook, L"", buffer.data(),
                             static_cast<DWORD>(buffer.size()), configFile.wstring().c_str());
    return GameConfigValidation::ValidateLook(buffer.data());
}

bool HasSavedLook(const std::filesystem::path& configFile)
{
    std::array<wchar_t, 32> buffer{};
    GetPrivateProfileStringW(CfgSections::CfgSectionRender, CfgKeys::CfgKeyLook, L"", buffer.data(),
                             static_cast<DWORD>(buffer.size()), configFile.wstring().c_str());
    return buffer[0] != L'\0';
}

void GameConfig::LoadLootFilter()
{
    using namespace CfgSections;
    using namespace CfgKeys;
    using namespace CfgDefaults;

    m_lootFilterEnabled = ReadBool(CfgSectionLootFilter, CfgKeyLootFilterEnabled, CfgDefaultLootFilterEnabled);
    m_lootFilterMarker = ReadBool(CfgSectionLootFilter, CfgKeyLootFilterMarker, CfgDefaultLootFilterMarker);
    m_lootFilterSound = ReadBool(CfgSectionLootFilter, CfgKeyLootFilterSound, CfgDefaultLootFilterSound);
    m_lootFilterCategories =
        ReadString(CfgSectionLootFilter, CfgKeyLootFilterCategories, CfgDefaultLootFilterCategories);
    m_lootFilterRarity = ReadInt(CfgSectionLootFilter, CfgKeyLootFilterRarity, CfgDefaultLootFilterRarity);
    m_lootFilterMinLevel = ReadInt(CfgSectionLootFilter, CfgKeyLootFilterMinLevel, CfgDefaultLootFilterMinLevel);
    m_lootFilterZenMin = ReadInt(CfgSectionLootFilter, CfgKeyLootFilterZenMin, CfgDefaultLootFilterZenMin);
    m_lootFilterNames = ReadStringList(CfgSectionLootFilter, CfgKeyLootFilterNamePrefix, CfgMaxLootFilterNames);
}

void GameConfig::SaveLootFilter()
{
    using namespace CfgSections;
    using namespace CfgKeys;

    WriteBool(CfgSectionLootFilter, CfgKeyLootFilterEnabled, m_lootFilterEnabled);
    WriteBool(CfgSectionLootFilter, CfgKeyLootFilterMarker, m_lootFilterMarker);
    WriteBool(CfgSectionLootFilter, CfgKeyLootFilterSound, m_lootFilterSound);
    WriteString(CfgSectionLootFilter, CfgKeyLootFilterCategories, m_lootFilterCategories);
    WriteInt(CfgSectionLootFilter, CfgKeyLootFilterRarity, m_lootFilterRarity);
    WriteInt(CfgSectionLootFilter, CfgKeyLootFilterMinLevel, m_lootFilterMinLevel);
    WriteInt(CfgSectionLootFilter, CfgKeyLootFilterZenMin, m_lootFilterZenMin);
    WriteStringList(CfgSectionLootFilter, CfgKeyLootFilterNamePrefix, m_lootFilterNames);
}

void GameConfig::SaveLowFpsHint()
{
    WriteBool(CfgSections::CfgSectionRender, CfgKeys::CfgKeyLowFpsHint, m_lowFpsHint);
    if (!m_lowFpsHintKept.has_value())
    {
        RemoveObsoleteKey(CfgSections::CfgSectionRender, CfgKeys::CfgKeyLowFpsHintKept);
        return;
    }
    WriteString(CfgSections::CfgSectionRender, CfgKeys::CfgKeyLowFpsHintKept,
                GameConfigValidation::FormatGraphicsPreset(*m_lowFpsHintKept));
}

std::wstring GameConfig::GetKeyBinding(const wchar_t* action)
{
    return ReadString(CfgSections::CfgSectionKeyBindings, action, L"");
}

void GameConfig::SetKeyBinding(const wchar_t* action, const std::wstring& keyName)
{
    if (keyName.empty())
    {
        RemoveObsoleteKey(CfgSections::CfgSectionKeyBindings, action);
        return;
    }
    WriteString(CfgSections::CfgSectionKeyBindings, action, keyName);
}

namespace
{
std::wstring ChatMacroKey(int slot)
{
    return std::wstring(CfgKeys::CfgKeyChatMacroPrefix) + std::to_wstring(slot + 1);
}
} // namespace

bool GameConfig::HasChatMacros()
{
    // A missing line reads back as the default; typed chat text never holds a control character.
    const std::wstring missing = L"\x01";
    return ReadString(CfgSections::CfgSectionChatMacros, ChatMacroKey(0).c_str(), missing) != missing;
}

std::wstring GameConfig::GetChatMacro(int slot)
{
    return UI::Chat::Macros::DecodeFromIni(
        ReadString(CfgSections::CfgSectionChatMacros, ChatMacroKey(slot).c_str(), L""));
}

void GameConfig::SetChatMacro(int slot, const std::wstring& text)
{
    WriteString(CfgSections::CfgSectionChatMacros, ChatMacroKey(slot).c_str(), UI::Chat::Macros::EncodeForIni(text));
}

std::wstring GameConfig::GetJunkMarks(const std::wstring& character)
{
    return ReadString(CfgSections::CfgSectionJunk, character.c_str(), L"");
}

void GameConfig::SetJunkMarks(const std::wstring& character, const std::wstring& marks)
{
    if (marks.empty())
    {
        RemoveObsoleteKey(CfgSections::CfgSectionJunk, character.c_str());
        return;
    }
    WriteString(CfgSections::CfgSectionJunk, character.c_str(), marks);
}

bool GameConfig::GetTouchSkillUpperPage(const std::wstring& character)
{
    return !character.empty() && ReadInt(CfgSections::CfgSectionTouchSkillPage, character.c_str(), 0) == 1;
}

void GameConfig::SetTouchSkillUpperPage(const std::wstring& character, bool upper)
{
    if (character.empty())
        return;
    if (!upper)
    {
        RemoveObsoleteKey(CfgSections::CfgSectionTouchSkillPage, character.c_str());
        return;
    }
    WriteInt(CfgSections::CfgSectionTouchSkillPage, character.c_str(), 1);
}

std::vector<std::wstring> GameConfig::ReadStringList(const wchar_t* section, const wchar_t* keyPrefix, int maxCount)
{
    std::vector<std::wstring> result;
    const auto count = std::min(ReadInt(section, (std::wstring(keyPrefix) + L"Count").c_str(), 0), maxCount);
    for (int i = 0; i < count; ++i)
    {
        auto entry = ReadString(section, (std::wstring(keyPrefix) + std::to_wstring(i)).c_str(), L"");
        if (!entry.empty())
        {
            result.push_back(std::move(entry));
        }
    }

    return result;
}

void GameConfig::WriteStringList(const wchar_t* section, const wchar_t* keyPrefix,
                                 const std::vector<std::wstring>& values)
{
    WriteInt(section, (std::wstring(keyPrefix) + L"Count").c_str(), static_cast<int>(values.size()));
    for (size_t i = 0; i < values.size(); ++i)
    {
        WriteString(section, (std::wstring(keyPrefix) + std::to_wstring(i)).c_str(), values[i]);
    }
}

void GameConfig::SetChatCommandFavourites(const std::vector<std::wstring>& favourites)
{
    m_chatCommandFavourites = favourites;
    Save();
}

void GameConfig::SetChatCommandTemplates(const std::vector<std::wstring>& templates)
{
    m_chatCommandTemplates = templates;
    Save();
}

void GameConfig::SetGmItemFavourites(const std::vector<std::wstring>& favourites)
{
    m_gmItemFavourites = favourites;
    Save();
}

void GameConfig::SetWindowSize(int width, int height)
{
    m_windowWidth = width;
    m_windowHeight = height;
}

void GameConfig::SetWindowMode(bool windowed)
{
    m_windowMode = windowed;
}

void GameConfig::SetSoundVolume(int level)
{
    m_soundVolume = level;
}

void GameConfig::SetMusicVolume(int level)
{
    m_musicVolume = level;
}

void GameConfig::SetVSyncEnabled(bool enabled)
{
    m_vsyncEnabled = enabled;
}

void GameConfig::SetLook(LookPreset look)
{
    m_look = look;
}

void GameConfig::SetAnisotropy(int anisotropy)
{
    m_anisotropy = GameConfigValidation::ValidateAnisotropy(anisotropy);
}

void GameConfig::SetHdTextureSize(int size)
{
    m_hdTextureSize = size < CfgDefaults::CfgMinHdTextureSize || size > CfgDefaults::CfgMaxHdTextureSize
                          ? CfgDefaults::CfgDefaultHdTextureSize
                          : size;
}

void GameConfig::SetSunShadows(int level)
{
    m_sunShadows = GameConfigValidation::ValidateSunShadows(level);
}

void GameConfig::SetSsao(int ssao)
{
    m_ssao = std::clamp(ssao, CfgDefaults::CfgMinSsao, CfgDefaults::CfgMaxSsao);
}

void GameConfig::SetSsaoStrength(int percent)
{
    m_ssaoStrength = std::clamp(percent, CfgDefaults::CfgMinSsaoStrength, CfgDefaults::CfgMaxSsaoStrength);
}

void GameConfig::SetWind(int wind)
{
    m_wind = std::clamp(wind, CfgDefaults::CfgMinWind, CfgDefaults::CfgMaxWind);
}

void GameConfig::SetWindStrength(int percent)
{
    m_windStrength = std::clamp(percent, CfgDefaults::CfgMinWindStrength, CfgDefaults::CfgMaxWindStrength);
}

void GameConfig::SetSmoothAnimation(int smoothAnimation)
{
    m_smoothAnimation =
        std::clamp(smoothAnimation, CfgDefaults::CfgMinSmoothAnimation, CfgDefaults::CfgMaxSmoothAnimation);
}

void GameConfig::SetAnimationFadeMs(int fadeMs)
{
    m_animationFadeMs = std::clamp(fadeMs, CfgDefaults::CfgMinAnimationFadeMs, CfgDefaults::CfgMaxAnimationFadeMs);
}

void GameConfig::SetSkillLightPools(int enabled)
{
    m_skillLightPools = std::clamp(enabled, CfgDefaults::CfgMinSkillFx, CfgDefaults::CfgMaxSkillFx);
}

void GameConfig::SetSoftParticles(int enabled)
{
    m_softParticles = std::clamp(enabled, CfgDefaults::CfgMinSkillFx, CfgDefaults::CfgMaxSkillFx);
}

void GameConfig::SetFlipbookBlending(int enabled)
{
    m_flipbookBlending = std::clamp(enabled, CfgDefaults::CfgMinSkillFx, CfgDefaults::CfgMaxSkillFx);
}

void GameConfig::SetSmoothTrails(int enabled)
{
    m_smoothTrails = std::clamp(enabled, CfgDefaults::CfgMinSkillFx, CfgDefaults::CfgMaxSkillFx);
}

void GameConfig::SetSkillGroundMarks(int enabled)
{
    m_skillGroundMarks = std::clamp(enabled, CfgDefaults::CfgMinSkillFx, CfgDefaults::CfgMaxSkillFx);
}

void GameConfig::SetSkillHotCores(int enabled)
{
    m_skillHotCores = std::clamp(enabled, CfgDefaults::CfgMinSkillFx, CfgDefaults::CfgMaxSkillFx);
}

void GameConfig::SetHaze(int haze)
{
    m_haze = std::clamp(haze, CfgDefaults::CfgMinHaze, CfgDefaults::CfgMaxHaze);
}

void GameConfig::SetHazeStrength(int percent)
{
    m_hazeStrength = std::clamp(percent, CfgDefaults::CfgMinHazeStrength, CfgDefaults::CfgMaxHazeStrength);
}

void GameConfig::SetParticles(int particles)
{
    m_particles = std::clamp(particles, CfgDefaults::CfgMinParticles, CfgDefaults::CfgMaxParticles);
}

void GameConfig::SetParticlesStrength(int percent)
{
    m_particlesStrength =
        std::clamp(percent, CfgDefaults::CfgMinParticlesStrength, CfgDefaults::CfgMaxParticlesStrength);
}

void GameConfig::SetTorchLights(int torchLights)
{
    m_torchLights = std::clamp(torchLights, CfgDefaults::CfgMinTorchLights, CfgDefaults::CfgMaxTorchLights);
}

void GameConfig::SetTorchLightsStrength(int percent)
{
    m_torchLightsStrength =
        std::clamp(percent, CfgDefaults::CfgMinTorchLightsStrength, CfgDefaults::CfgMaxTorchLightsStrength);
}

void GameConfig::SetFoliageSmoothing(int foliageSmoothing)
{
    m_foliageSmoothing =
        std::clamp(foliageSmoothing, CfgDefaults::CfgMinFoliageSmoothing, CfgDefaults::CfgMaxFoliageSmoothing);
}

void GameConfig::SetFoliageSmoothingStrength(int percent)
{
    m_foliageSmoothingStrength =
        std::clamp(percent, CfgDefaults::CfgMinFoliageSmoothingStrength, CfgDefaults::CfgMaxFoliageSmoothingStrength);
}

void GameConfig::SetSunShadowSoftEdges(int sunShadowSoftEdges)
{
    m_sunShadowSoftEdges =
        std::clamp(sunShadowSoftEdges, CfgDefaults::CfgMinSunShadowSoftEdges, CfgDefaults::CfgMaxSunShadowSoftEdges);
}

void GameConfig::SetSunShadowSoftEdgesStrength(int percent)
{
    m_sunShadowSoftEdgesStrength = std::clamp(percent, CfgDefaults::CfgMinSunShadowSoftEdgesStrength,
                                              CfgDefaults::CfgMaxSunShadowSoftEdgesStrength);
}

void GameConfig::SetAntialiasing(int samples)
{
    m_antialiasing = GameConfigValidation::ValidateAntialiasing(samples);
}

void GameConfig::SetSharpen(int percent)
{
    m_sharpen = GameConfigValidation::ValidateSharpen(percent);
}

void GameConfig::SetDisableEffects(bool disabled)
{
    m_disableEffects = disabled;
}

void GameConfig::SetDisableParticles(bool disabled)
{
    m_disableParticles = disabled;
}

void GameConfig::SetDisableSkillEffectModels(bool disabled)
{
    m_disableSkillEffectModels = disabled;
}

void GameConfig::SetDisableBoids(bool disabled)
{
    m_disableBoids = disabled;
}

void GameConfig::SetDisableWingShadow(bool disabled)
{
    m_disableWingShadow = disabled;
}

void GameConfig::SetDisableBodyShadows(bool disabled)
{
    m_disableBodyShadows = disabled;
}

void GameConfig::SetFpsCap(int fps)
{
    m_fpsCap = fps;
}

void GameConfig::SetEffectLevel(int level)
{
    m_effectLevel = std::clamp(level, CfgDefaults::CfgMinEffectLevel, CfgDefaults::CfgMaxEffectLevel);
}

void GameConfig::SetRememberMe(bool remember)
{
    m_rememberMe = remember;
}

void GameConfig::SetSavePassword(bool save)
{
    m_savePassword = save;
}

void GameConfig::ClearCredentials()
{
    m_encryptedUsername.clear();
    m_encryptedPassword.clear();
    m_savePassword = false;
    Save();
}

void GameConfig::SetLanguageSelection(const std::wstring& lang)
{
    m_languageSelection = lang;
}

void GameConfig::SetUILocale(const std::wstring& locale)
{
    m_uiLocale = locale;
}

void GameConfig::SetFontSelection(const std::wstring& font)
{
    m_fontSelection = font;
}

void GameConfig::SetRmlTheme(const std::wstring& theme)
{
    m_rmlTheme = theme;
}

void GameConfig::SetUIScalePercent(int percent)
{
    // Clamped, not validated-and-rejected: every writer (the options window's UI-scale row, the
    // console command) is a user-facing dial, and silently keeping the previous value would look
    // like the control did nothing. See CfgMinUIScalePercent's own comment for the bounds.
    m_uiScalePercent = std::clamp(percent, CfgDefaults::CfgMinUIScalePercent, CfgDefaults::CfgMaxUIScalePercent);
}

void GameConfig::SetTouchButtonSize(int percent)
{
    m_touchButtonSize = std::clamp(percent, CfgDefaults::CfgMinTouchButtonSize, CfgDefaults::CfgMaxTouchButtonSize);
}

void GameConfig::SetGamepadDeadZone(int percent)
{
    m_gamepadDeadZone = std::clamp(percent, CfgDefaults::CfgMinGamepadDeadZone, CfgDefaults::CfgMaxGamepadDeadZone);
}

void GameConfig::SetGamepadPointerSpeed(int percent)
{
    m_gamepadPointerSpeed =
        std::clamp(percent, CfgDefaults::CfgMinGamepadPointerSpeed, CfgDefaults::CfgMaxGamepadPointerSpeed);
}

void GameConfig::SetGamepadGlyphs(int choice)
{
    m_gamepadGlyphs = std::clamp(choice, 0, CfgDefaults::CfgMaxGamepadGlyphs);
}

void GameConfig::SetGamepadLayout(int layout)
{
    // A hand-edited number out of range is the standard layout, not the nearest one.
    const bool known = layout >= 0 && layout <= CfgDefaults::CfgMaxGamepadLayout;
    m_gamepadLayout = known ? layout : CfgDefaults::CfgDefaultGamepadLayout;
}

void GameConfig::SetEncryptedUsername(const std::wstring& encryptedUsername)
{
    m_encryptedUsername = encryptedUsername;
}

void GameConfig::SetEncryptedPassword(const std::wstring& encryptedPassword)
{
    m_encryptedPassword = encryptedPassword;
}

void GameConfig::SetLastCharacter(const std::wstring& name)
{
    if (name == m_lastCharacter)
    {
        return;
    }

    m_lastCharacter = name;
    WriteString(CfgSections::CfgSectionLogin, CfgKeys::CfgKeyLastCharacter, m_lastCharacter);
}

void GameConfig::SetServerIP(const std::wstring& ip)
{
    m_serverIP = GameConfigValidation::ValidateServerIP(ip, CfgDefaults::CfgDefaultServerIP);
}

void GameConfig::SetServerPort(int port)
{
    m_serverPort = GameConfigValidation::ValidateServerPort(port, CfgDefaults::CfgDefaultServerPort);
}

void GameConfig::SetZoom(int zoom)
{
    m_zoom = zoom;
}

// Helper function to convert binary data to hex string
std::wstring GameConfig::BinaryToHex(const BYTE* data, DWORD size)
{
    std::wstring hex;
    hex.reserve(size * 2);

    const wchar_t hexChars[] = L"0123456789ABCDEF";
    for (DWORD i = 0; i < size; ++i)
    {
        hex += hexChars[(data[i] >> 4) & 0x0F];
        hex += hexChars[data[i] & 0x0F];
    }

    return hex;
}

// Helper function to convert hex string to binary data
std::vector<BYTE> GameConfig::HexToBinary(const std::wstring& hex)
{
    std::vector<BYTE> binary;

    if (hex.empty() || hex.length() % 2 != 0)
        return binary;

    binary.reserve(hex.length() / 2);

    auto hex_char_to_byte = [](wchar_t c) -> BYTE {
        if (c >= L'0' && c <= L'9') return (c - L'0');
        if (c >= L'a' && c <= L'f') return (c - L'a' + 10);
        return (c - L'A' + 10);
    };

    for (size_t i = 0; i < hex.length(); i += 2)
    {
        wchar_t high = hex[i];
        wchar_t low = hex[i + 1];

        if (!iswxdigit(high) || !iswxdigit(low))
        {
            // Invalid hex character detected, return empty vector
            return {};
        }

        binary.push_back((hex_char_to_byte(high) << 4) | hex_char_to_byte(low));
    }

    return binary;
}

void GameConfig::DecryptCredentials(wchar_t* outUser, wchar_t* outPass, size_t userBufSize, size_t passBufSize)
{
    // Start empty so a missing username/password never leaves stale text behind.
    if (outUser && userBufSize) outUser[0] = L'\0';
    if (outPass && passBufSize) outPass[0] = L'\0';

    // Decrypt Username
    std::wstring user = DecryptSetting(GetEncryptedUsername());
    if (!user.empty() && outUser && userBufSize) {
        wcsncpy_s(outUser, userBufSize, user.c_str(), _TRUNCATE);
    }

    // Decrypt Password only when the player consented to storing it; otherwise
    // only the username is remembered.
    if (m_savePassword) {
        std::wstring pass = DecryptSetting(GetEncryptedPassword());
        if (!pass.empty() && outPass && passBufSize) {
            wcsncpy_s(outPass, passBufSize, pass.c_str(), _TRUNCATE);
        }
    }
}

// Helper functions using Windows INI API
int GameConfig::ReadInt(const wchar_t* section, const wchar_t* key, int defaultValue) const
{
    return GetPrivateProfileIntW(section, key, defaultValue, m_configPath.wstring().c_str());
}

void GameConfig::WriteInt(const wchar_t* section, const wchar_t* key, int value)
{
    wchar_t buffer[32];
    swprintf_s(buffer, L"%d", value);

    WritePrivateProfileStringW(section, key, buffer, m_configPath.wstring().c_str());
}

bool GameConfig::ReadBool(const wchar_t* section, const wchar_t* key, bool defaultValue) const
{
    return GetPrivateProfileIntW(section, key, defaultValue ? 1 : 0, m_configPath.wstring().c_str()) != 0;
}

void GameConfig::WriteBool(const wchar_t* section, const wchar_t* key, bool value)
{
    WritePrivateProfileStringW(section, key, value ? L"1" : L"0", m_configPath.wstring().c_str());
}

std::wstring GameConfig::ReadString(const wchar_t* section, const wchar_t* key, const std::wstring& defaultValue)
{
    std::vector<wchar_t> buffer(2048);
    while (true)
    {
        DWORD charsRead = GetPrivateProfileStringW(section, key, defaultValue.c_str(), buffer.data(), static_cast<DWORD>(buffer.size()), m_configPath.wstring().c_str());
        if (charsRead < buffer.size() - 1)
        {
            return std::wstring(buffer.data());
        }
        buffer.resize(buffer.size() * 2);
    }
}

void GameConfig::WriteString(const wchar_t* section, const wchar_t* key, const std::wstring& value)
{
    WritePrivateProfileStringW(section, key, value.c_str(), m_configPath.wstring().c_str());
}

void GameConfig::RemoveObsoleteKey(const wchar_t* section, const wchar_t* key)
{
    // Passing nullptr as the value deletes the key (Windows INI API).
    WritePrivateProfileStringW(section, key, nullptr, m_configPath.wstring().c_str());
}

void GameConfig::RemoveObsoleteSection(const wchar_t* section)
{
    // Passing nullptr as the key deletes the entire section.
    WritePrivateProfileStringW(section, nullptr, nullptr, m_configPath.wstring().c_str());
}

std::wstring GameConfig::DecryptSetting(const std::wstring& hexInput)
{
    if (hexInput.empty()) return L"";

    // Convert Hex String back to Binary Blob
    std::vector<BYTE> encryptedData = HexToBinary(hexInput);
    if (encryptedData.empty()) return L"";

    std::vector<std::uint8_t> decryptedData;
    if (mu_decrypt_blob(encryptedData.data(), encryptedData.size(), decryptedData))
    {
        std::wstring result(reinterpret_cast<const wchar_t*>(decryptedData.data()), decryptedData.size() / sizeof(wchar_t));
        if (!result.empty() && result.back() == L'\0') {
            result.pop_back();
        }
        return result;
    }

    DATA_BLOB dataIn = { static_cast<DWORD>(encryptedData.size()), encryptedData.data() };
    DATA_BLOB dataOut = {};
    if (CryptUnprotectData(&dataIn, nullptr, nullptr, nullptr, nullptr, 0, &dataOut))
    {
        std::wstring result(reinterpret_cast<wchar_t*>(dataOut.pbData), dataOut.cbData / sizeof(wchar_t));
        LocalFree(dataOut.pbData);
        if (!result.empty() && result.back() == L'\0') result.pop_back();
        return result;
    }

    return L"";
}

std::wstring GameConfig::EncryptSetting(const wchar_t* input)
{
    if (!input || wcslen(input) == 0) return L"";

    const std::size_t inputSize = (wcslen(input) + 1) * sizeof(wchar_t);
    std::vector<std::uint8_t> encryptedData;
    if (mu_encrypt_blob(input, inputSize, encryptedData))
    {
        return BinaryToHex(encryptedData.data(), static_cast<DWORD>(encryptedData.size()));
    }
    return L"";
}

void GameConfig::EncryptAndSaveCredentials(const wchar_t* user, const wchar_t* pass)
{
    std::wstring encUser = EncryptSetting(user);
    if (encUser.empty())
    {
        // No username to remember; leave any prior credentials untouched.
        return;
    }

    SetEncryptedUsername(encUser);

    // The password is persisted only with explicit consent. Without it, clear
    // any previously stored password so it never lingers in config.ini.
    if (m_savePassword)
    {
        std::wstring encryptedPassword = EncryptSetting(pass);
        if (encryptedPassword.empty())
        {
            g_ErrorReport.Write(L"Failed to encrypt saved credentials.\r\n");
            return;
        }
        SetEncryptedPassword(encryptedPassword);
    }
    else
    {
        SetEncryptedPassword(L"");
    }

    Save(); // Actually write to the .ini file
}
