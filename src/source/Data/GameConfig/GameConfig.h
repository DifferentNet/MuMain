#pragma once

#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <vector>
#include "Core/Platform/WinCompat.h"
#include "Data/GameConfig/GameConfigValidation.h"

class GameConfig
{
public:
    static GameConfig& GetInstance();

    void Load();
    void Save();

    // config.ini beside the executable. Its [EnhancedTuning] section is read and written on its own
    // (Data/GameConfig/PersonalTuning.h); Save() leaves it as it is.
    const std::filesystem::path& GetConfigPath() const
    {
        return m_configPath;
    }

    // Window
    int  GetWindowWidth()  const { return m_windowWidth; }
    int  GetWindowHeight() const { return m_windowHeight; }
    bool GetWindowMode()   const { return m_windowMode; }

    void SetWindowSize(int width, int height);
    void SetWindowMode(bool windowed);

    // Audio — volume 0 = off, >0 = on. No separate Enabled flag.
    int  GetSoundVolume()  const { return m_soundVolume; }
    int  GetMusicVolume()  const { return m_musicVolume; }

    void SetSoundVolume(int level);
    void SetMusicVolume(int level);

    // Login
    bool GetRememberMe() const { return m_rememberMe; }
    void SetRememberMe(bool remember);

    // Whether the password (not just the username) may be persisted. Off by
    // default: "remember me" saves only the username unless the player opts in
    // on a machine they trust.
    bool GetSavePassword() const { return m_savePassword; }
    void SetSavePassword(bool save);

    // Drops the saved username and password from config.ini and revokes the
    // save-password consent. Used when the player edits the credentials.
    void ClearCredentials();

    std::wstring GetLanguageSelection() const { return m_languageSelection; }
    void SetLanguageSelection(const std::wstring& lang);

    void SetEncryptedUsername(const std::wstring& encryptedUsername);
    std::wstring GetEncryptedUsername() const { return m_encryptedUsername; }

    // Name of the character last taken into the game. Character select
    // preselects it. Written to config.ini right away.
    std::wstring GetLastCharacter() const { return m_lastCharacter; }
    void SetLastCharacter(const std::wstring& name);

    void SetEncryptedPassword(const std::wstring& encryptedPassword);
    std::wstring GetEncryptedPassword() const { return m_encryptedPassword; }

    // Connection
    std::wstring GetServerIP() const { return m_serverIP; }
    int GetServerPort() const { return m_serverPort; }

    void SetServerIP(const std::wstring& ip);
    void SetServerPort(int port);

    // UI — I18N locale code ("en", "de", ...) for the typed translation
    // accessors. Distinct from GetLanguageSelection above, which is the
    // legacy "Eng"/"Por"/"Spn" data-dir prefix used by .bmd asset loaders.
    std::wstring GetUILocale() const { return m_uiLocale; }
    void SetUILocale(const std::wstring& locale);

    // UI font family name (GDI face name). Empty = platform default.
    std::wstring GetFontSelection() const { return m_fontSelection; }
    void SetFontSelection(const std::wstring& font);

    // Active RmlUi theme name ("legacy"/"modern") -- see UI::RmlBridge::RmlTheme.
    std::wstring GetRmlTheme() const { return m_rmlTheme; }
    void SetRmlTheme(const std::wstring& theme);

    // Global RmlUi UI scale, as a percentage (100 = normal). Drives RmlUiRuntime's
    // Context::SetDensityIndependentPixelRatio() call; only RCSS authored in `dp` responds. The
    // setter clamps to [CfgDefaults::CfgMinUIScalePercent, CfgDefaults::CfgMaxUIScalePercent];
    // a value read from disk is taken as-is, so a hand-edited config.ini stays authoritative
    // until something writes the setting back.
    int GetUIScalePercent() const { return m_uiScalePercent; }
    void SetUIScalePercent(int percent);

    // Names over the heads of players and of NPCs (UI::OverheadNames).
    bool GetOverheadPlayerNames() const { return m_overheadPlayerNames; }
    void SetOverheadPlayerNames(bool shown) { m_overheadPlayerNames = shown; }
    bool GetOverheadNpcNames() const { return m_overheadNpcNames; }
    void SetOverheadNpcNames(bool shown) { m_overheadNpcNames = shown; }
    // Title plates over the players (UI::TitlePlates).
    bool GetOverheadTitles() const { return m_overheadTitles; }
    void SetOverheadTitles(bool shown) { m_overheadTitles = shown; }
    // The title plates' effects (UI::TitlePlates::Effects).
    bool GetTitleEffects() const { return m_titleEffects; }
    void SetTitleEffects(bool shown) { m_titleEffects = shown; }
    // Other players' battle pass echoes (Render::Effects::SeasonEcho); empty until the player sets it, which means
    // the device's default.
    const std::optional<bool>& GetOtherEchoes() const { return m_otherEchoes; }
    void SetOtherEchoes(bool shown) { m_otherEchoes = shown; }
    // The live HUD's animation (UI::HUD::LiveHud::Inputs::effects).
    bool GetHudEffects() const
    {
        return m_hudEffects;
    }
    void SetHudEffects(bool on)
    {
        m_hudEffects = on;
    }
    bool GetBackgroundSound() const { return m_backgroundSound; }
    void SetBackgroundSound(bool on) { m_backgroundSound = on; }
    bool GetTitlesTownsOnly() const { return m_titlesTownsOnly; }
    void SetTitlesTownsOnly(bool townsOnly) { m_titlesTownsOnly = townsOnly; }
    bool GetDeclineInvitations() const { return m_declineInvitations; }
    void SetDeclineInvitations(bool on) { m_declineInvitations = on; }

    // The loot highlight filter's raw settings; GameLogic::Items::LootFilterRuntime turns them into rules.
    bool GetLootFilterEnabled() const { return m_lootFilterEnabled; }
    void SetLootFilterEnabled(bool on) { m_lootFilterEnabled = on; }
    bool GetLootFilterMarker() const { return m_lootFilterMarker; }
    void SetLootFilterMarker(bool on) { m_lootFilterMarker = on; }
    bool GetLootFilterSound() const { return m_lootFilterSound; }
    void SetLootFilterSound(bool on) { m_lootFilterSound = on; }
    const std::wstring& GetLootFilterCategories() const { return m_lootFilterCategories; }
    void SetLootFilterCategories(const std::wstring& digits) { m_lootFilterCategories = digits; }
    int GetLootFilterRarity() const { return m_lootFilterRarity; }
    void SetLootFilterRarity(int mask) { m_lootFilterRarity = mask; }
    int GetLootFilterMinLevel() const { return m_lootFilterMinLevel; }
    void SetLootFilterMinLevel(int level) { m_lootFilterMinLevel = level; }
    int GetLootFilterZenMin() const { return m_lootFilterZenMin; }
    void SetLootFilterZenMin(int zen) { m_lootFilterZenMin = zen; }
    const std::vector<std::wstring>& GetLootFilterNames() const { return m_lootFilterNames; }
    void SetLootFilterNames(const std::vector<std::wstring>& names) { m_lootFilterNames = names; }

    // One action's key name in [KeyBindings] ("" when the line is missing); Core::Input::KeyBindingsRuntime turns
    // them into the table. SetKeyBinding writes at once; an empty key name removes the line.
    std::wstring GetKeyBinding(const wchar_t* action);
    void SetKeyBinding(const wchar_t* action, const std::wstring& keyName);

    // The chat macro of a slot (0..9 = Alt+1..Alt+0) in [ChatMacros]. HasChatMacros says whether the section was
    // ever written (the old Data\Macro.txt is read once while it was not). SetChatMacro writes at once; an empty
    // text stays as an empty line so the section keeps saying it was written. The text is kept %-encoded UTF-8
    // (UI::Chat::Macros::EncodeForIni), so spaces at the ends, quotes and any language come back as typed.
    bool HasChatMacros();
    std::wstring GetChatMacro(int slot);
    void SetChatMacro(int slot, const std::wstring& text);

    // One character's junk marks in [Junk], keyed by the character's name (UI::Inventory::JunkSale); "" when none.
    // SetJunkMarks writes at once; empty marks remove the line.
    std::wstring GetJunkMarks(const std::wstring& character);
    void SetJunkMarks(const std::wstring& character, const std::wstring& marks);

    // Round 34: whether one character's phone skill buttons were last turned to their upper page (hotkeys 6-9 and
    // 0) with the page button, in [TouchSkillPage] keyed by the character's name (UI/HUD/TouchControls). The set
    // writes at once; the lower page, the default, removes the line.
    bool GetTouchSkillUpperPage(const std::wstring& character);
    void SetTouchSkillUpperPage(const std::wstring& character, bool upper);

    // The phone or PC layout and the controls, as config.ini words (UI::Mobile::InterfaceMode).
    const std::wstring& GetInterfaceView() const { return m_interfaceView; }
    void SetInterfaceView(const std::wstring& view) { m_interfaceView = view; }
    const std::wstring& GetControls() const { return m_controls; }
    void SetControls(const std::wstring& controls) { m_controls = controls; }
    // The on-screen controls' size in percent (UI::Mobile::TouchUnit).
    int GetTouchButtonSize() const { return m_touchButtonSize; }
    void SetTouchButtonSize(int percent);
    // Whether the phone's top row of buttons is open (UI/HUD/TouchControls).
    bool GetTouchTopRow() const { return m_touchTopRow; }
    void SetTouchTopRow(bool open) { m_touchTopRow = open; }
    // Whether the browser client warms the windows up after entering the world (UI/Core/WindowWarmUp).
    bool GetWarmUpWindows() const { return m_warmUpWindows; }
    // Whether the game reads a gamepad (Core::Input::Gamepad::SetEnabled).
    bool GetGamepad() const { return m_gamepad; }
    void SetGamepad(bool enabled) { m_gamepad = enabled; }
    // Whether the pad vibrates on hits and on death (Core::Input::Gamepad::SetRumble).
    bool GetGamepadRumble() const { return m_gamepadRumble; }
    void SetGamepadRumble(bool on) { m_gamepadRumble = on; }
    // The sticks' dead zone in percent of their throw (Core::Input::Gamepad::SetStickDeadZone).
    int GetGamepadDeadZone() const { return m_gamepadDeadZone; }
    void SetGamepadDeadZone(int percent);
    // The pad pointer's speed in percent of the usual one (Core::Input::Gamepad::Pointer::SetSpeed).
    int GetGamepadPointerSpeed() const { return m_gamepadPointerSpeed; }
    void SetGamepadPointerSpeed(int percent);
    // The button glyphs: 0 Auto, 1 Xbox, 2 PlayStation, 3 Nintendo (Core::Input::Gamepad::GlyphChoice).
    int GetGamepadGlyphs() const { return m_gamepadGlyphs; }
    void SetGamepadGlyphs(int choice);
    // Whether the pad's controls card showed once by itself (UI/HUD/PadCard).
    bool GetGamepadCardSeen() const { return m_gamepadCardSeen; }
    void SetGamepadCardSeen(bool seen) { m_gamepadCardSeen = seen; }
    // Whether a tap of A starts an attack that goes on until the next tap (else A attacks while held).
    bool GetGamepadAttackToggle() const { return m_gamepadAttackToggle; }
    void SetGamepadAttackToggle(bool on) { m_gamepadAttackToggle = on; }
    // Whether a tap of RT switches the skill page (else the page shows while RT is held).
    bool GetGamepadPageToggle() const { return m_gamepadPageToggle; }
    void SetGamepadPageToggle(bool on) { m_gamepadPageToggle = on; }
    // The one-time pad hints that showed already, one bit each (UI/HUD/PadHints).
    int GetGamepadHintsSeen() const { return m_gamepadHintsSeen; }
    void SetGamepadHintsSeen(int bits) { m_gamepadHintsSeen = bits; }
    // The pad's button layout: 0 Standard, 1 Left-handed, 2 Bumpers/triggers swapped
    // (Core::Input::Gamepad::Layout).
    int GetGamepadLayout() const { return m_gamepadLayout; }
    void SetGamepadLayout(int layout);
    // Whether pad and touch players take the zen they walk over (GameLogic::Touch::TakeZenUnderfoot).
    bool GetZenWalkPickup() const { return m_zenWalkPickup; }
    void SetZenWalkPickup(bool on) { m_zenWalkPickup = on; }

    // Chat commands - the favourites and the named templates of the command
    // window. They belong to the installation, not to a character.
    // A template is stored as "name|command|value|value|...".
    const std::vector<std::wstring>& GetChatCommandFavourites() const
    {
        return m_chatCommandFavourites;
    }
    void SetChatCommandFavourites(const std::vector<std::wstring>& favourites);

    const std::vector<std::wstring>& GetChatCommandTemplates() const
    {
        return m_chatCommandTemplates;
    }
    void SetChatCommandTemplates(const std::vector<std::wstring>& templates);

    // The game master panel's saved items (its Items tab), as "group|number|level|...|name"
    // (GmPanelWindow's ItemDraft). They belong to the installation, not to a character.
    const std::vector<std::wstring>& GetGmItemFavourites() const { return m_gmItemFavourites; }
    void SetGmItemFavourites(const std::vector<std::wstring>& favourites);

    // Camera
    int GetZoom() const { return m_zoom; }
    void SetZoom(int zoom);
    // What F9, F10 and the wheel left, for the next start and the next entry into the game.
    // 0 = the default camera, 1 = the orbital one (CameraMode).
    int GetCameraMode() const { return m_cameraMode; }
    void SetCameraMode(int mode) { m_cameraMode = mode; }
    bool GetZoomLock() const { return m_zoomLock; }
    void SetZoomLock(bool locked) { m_zoomLock = locked; }
    // The default camera's step on its zoom ladder (DefaultCamera).
    int GetZoomLevel() const { return m_zoomLevel; }
    void SetZoomLevel(int level) { m_zoomLevel = level; }
    // The orbital camera's turn and tilt from the default view, in whole degrees.
    int GetOrbitYaw() const { return m_orbitYaw; }
    int GetOrbitPitch() const { return m_orbitPitch; }
    void SetOrbit(int yaw, int pitch)
    {
        m_orbitYaw = yaw;
        m_orbitPitch = pitch;
    }
    // Writes the [Camera] section alone: cheap enough for every wheel tick. In the browser
    // index.html copies config.ini into the page's storage a few seconds later.
    void SaveCamera();

    // Render
    bool GetSortParticleDraws() const { return m_sortParticleDraws; }
    // [Render] PreloadMonsters: load the map's monster types behind the loading screen. Manual
    // config.ini edit only, like GetSortParticleDraws(): no setter, no options-window exposure.
    bool GetPreloadMonsters() const { return m_preloadMonsters; }
    bool GetVSyncEnabled() const { return m_vsyncEnabled; }
    void SetVSyncEnabled(bool enabled);
    // The look preset ([Render] Look).
    LookPreset GetLook() const
    {
        return m_look;
    }
    void SetLook(LookPreset look);
    int GetAnisotropy() const
    {
        return m_anisotropy;
    }
    void SetAnisotropy(int anisotropy);
    // Samples per pixel: 0 (off), 2, 4 or 8.
    int GetAntialiasing() const
    {
        return m_antialiasing;
    }
    void SetAntialiasing(int samples);
    // [Render] GraphicsPreset, Fxaa (on/off) and Sharpen (0 to 100 percent).
    GraphicsPreset GetGraphicsPreset() const { return m_graphicsPreset; }
    // Whether config.ini already had a [Render] Look key when it was read: false on a new install only.
    bool HadSavedLook() const { return m_hadSavedLook; }
    void SetGraphicsPreset(GraphicsPreset preset) { m_graphicsPreset = preset; }
    bool GetFxaa() const { return m_fxaa; }
    void SetFxaa(bool enabled) { m_fxaa = enabled; }
    // [Render] HdTextures: load the upscaled copies from Data/HD where there is one (after a restart).
    bool GetHdTextures() const { return m_hdTextures; }
    void SetHdTextures(bool enabled) { m_hdTextures = enabled; }
    // [Render] HdTextureSize: how large the HD textures load, 0 by the machine, 1 full, 2 half
    // (clamped; after a restart; Render/Textures/HdTextureSize.h).
    int GetHdTextureSize() const { return m_hdTextureSize; }
    void SetHdTextureSize(int size);
    // [Render] SmoothModels: with HD textures on, how many times each model triangle is split when
    // it loads (0 = off, 1, 2; Render/Models/ModelSmoothing.h).
    int GetSmoothModels() const { return m_smoothModels; }
    // [Render] TerrainDetail: with HD textures on, grain on the ground near the camera, 0 off,
    // 1 self-detail, 2 noise; TerrainDetailStrength in percent (both clamped; after a restart).
    int GetTerrainDetail() const { return m_terrainDetail; }
    int GetTerrainDetailStrength() const { return m_terrainDetailStrength; }
    // [Render] TerrainVariation: with HD textures on, breaks the ground textures' repeat, 0 off,
    // 1 macro colour, 2 macro colour + mirrored blocks (Render/Terrain/TerrainVariation.h);
    // TerrainVariationStrength in percent (both clamped; after a restart).
    int GetTerrainVariation() const { return m_terrainVariation; }
    int GetTerrainVariationStrength() const { return m_terrainVariationStrength; }
    // [Render] TerrainWater: with HD textures on, ripples, a sun highlight and a sky tint on the
    // terrain's water tiles (terrain_water.frag; Enhanced lighting), 0 off, 1 on; TerrainWaterStrength
    // in percent (both clamped; after a restart).
    int GetTerrainWater() const { return m_terrainWater; }
    int GetTerrainWaterStrength() const { return m_terrainWaterStrength; }
    // [Render] Ssao: with HD textures on, soft contact shadows in creases and where models meet the
    // ground (Render/PostProcessing/SsaoSetting.h; Enhanced lighting and post-processing), 0 off, 1 on;
    // SsaoStrength in percent (both clamped; Options > Graphics applies them at once).
    int GetSsao() const { return m_ssao; }
    int GetSsaoStrength() const { return m_ssaoStrength; }
    void SetSsao(int ssao);
    void SetSsaoStrength(int percent);
    // [Render] Wind: with HD textures on, grass, bushes and tree crowns sway in the wind
    // (Render/Models/WindSway.h), 0 off, 1 on; WindStrength in percent (both clamped; Options >
    // Graphics applies them at once).
    int GetWind() const { return m_wind; }
    int GetWindStrength() const { return m_windStrength; }
    void SetWind(int wind);
    void SetWindStrength(int percent);
    // [Render] SmoothAnimation: in the Remaster PC client, smoother character animation
    // (Render/Models/AnimationSmoothing.h), 0 off, 1 on; AnimationFadeMs the fade between actions
    // (both clamped; Options > Graphics applies the first at once, the second is set by hand).
    int GetSmoothAnimation() const { return m_smoothAnimation; }
    int GetAnimationFadeMs() const { return m_animationFadeMs; }
    void SetSmoothAnimation(int smoothAnimation);
    void SetAnimationFadeMs(int fadeMs);
    // [Render] SkillLightPools, SoftParticles, FlipbookBlending: in the Remaster PC client, the skill
    // effect looks (Render/Effects/SkillFx.h), 0 off, 1 on (clamped; set by hand or with $fx).
    int GetSkillLightPools() const { return m_skillLightPools; }
    int GetSoftParticles() const { return m_softParticles; }
    int GetFlipbookBlending() const { return m_flipbookBlending; }
    void SetSkillLightPools(int enabled);
    void SetSoftParticles(int enabled);
    void SetFlipbookBlending(int enabled);
    // [Render] SmoothTrails: in the Remaster PC client, smooth skill and swing trails (SkillFx.h), 0 off,
    // 1 on (clamped; set by hand or with $fx trails).
    int GetSmoothTrails() const { return m_smoothTrails; }
    void SetSmoothTrails(int enabled);
    // [Render] SkillGroundMarks: in the Remaster PC client, fading ground marks of skills (SkillFx.h), 0 off,
    // 1 on (clamped; set by hand or with $fx decals).
    int GetSkillGroundMarks() const { return m_skillGroundMarks; }
    void SetSkillGroundMarks(int enabled);
    // [Render] SkillHotCores: in the Remaster PC client, white-hot centres of bright effect piles (SkillFx.h),
    // 0 off, 1 on (clamped; set by hand or with $fx cores).
    int GetSkillHotCores() const { return m_skillHotCores; }
    void SetSkillHotCores(int enabled);
    // [Render] Haze: with HD textures on, distance haze and low ground fog over the world
    // (Render/PostProcessing/HazeSetting.h), 0 off, 1 on; HazeStrength in percent (both clamped;
    // Options > Graphics applies them at once).
    int GetHaze() const { return m_haze; }
    int GetHazeStrength() const { return m_hazeStrength; }
    void SetHaze(int haze);
    void SetHazeStrength(int percent);
    // [Render] Particles: with HD textures on, ambient air particles on some maps
    // (Render/Effects/ParticlesSetting.h), 0 off, 1 on; ParticlesStrength (their density) in percent
    // (both clamped; Options > Graphics applies them at once).
    int GetParticles() const { return m_particles; }
    int GetParticlesStrength() const { return m_particlesStrength; }
    void SetParticles(int particles);
    void SetParticlesStrength(int percent);
    // [Render] TorchLights: with HD textures on, the map lights near the hero drawn on the ground as
    // smooth round pools (Render/Terrain/TorchLights.h), 0 off, 1 on; TorchLightsStrength in percent
    // (both clamped; Options > Graphics applies them at once).
    int GetTorchLights() const { return m_torchLights; }
    int GetTorchLightsStrength() const { return m_torchLightsStrength; }
    void SetTorchLights(int torchLights);
    void SetTorchLightsStrength(int percent);
    // [Render] FoliageSmoothing: with HD textures on, the maps' cut-out textures (grass, leaves, fences)
    // shimmer less (Render/Textures/FoliageSmoothing.h), 0 off, 1 on; FoliageSmoothingStrength in
    // percent (both clamped; Options > Graphics applies them at once).
    int GetFoliageSmoothing() const { return m_foliageSmoothing; }
    int GetFoliageSmoothingStrength() const { return m_foliageSmoothingStrength; }
    void SetFoliageSmoothing(int foliageSmoothing);
    void SetFoliageSmoothingStrength(int percent);
    // [Render] SunShadowSoftEdges: with HD textures and sun shadows on, the sun shadows' edges soften
    // away from what casts them (Render/Lighting/SunShadowSoftEdges.h), 0 off, 1 on;
    // SunShadowSoftEdgesStrength in percent (both clamped; Options > Graphics applies them at once).
    int GetSunShadowSoftEdges() const { return m_sunShadowSoftEdges; }
    int GetSunShadowSoftEdgesStrength() const { return m_sunShadowSoftEdgesStrength; }
    void SetSunShadowSoftEdges(int sunShadowSoftEdges);
    void SetSunShadowSoftEdgesStrength(int percent);
    // [Render] SunShadows: 0 off, 1 medium, 2 high (clamped).
    int GetSunShadows() const { return m_sunShadows; }
    void SetSunShadows(int level);
    int GetSharpen() const { return m_sharpen; }
    void SetSharpen(int percent);
    // [Render] LowFpsHint (offer a lower preset when the game runs really slowly) and LowFpsHintKept (the preset the
    // player chose to keep; none when the line is missing). Scenes/LowFpsHint.h.
    bool GetLowFpsHint() const { return m_lowFpsHint; }
    void SetLowFpsHint(bool enabled) { m_lowFpsHint = enabled; }
    const std::optional<GraphicsPreset>& GetLowFpsHintKept() const { return m_lowFpsHintKept; }
    void SetLowFpsHintKept(std::optional<GraphicsPreset> preset) { m_lowFpsHintKept = preset; }
    // [Render] ClassicGraphicsReset: the Classic client already turned FXAA, sharpening and sun shadows off once.
    bool GetClassicGraphicsReset() const { return m_classicGraphicsReset; }
    void SetClassicGraphicsReset(bool done) { m_classicGraphicsReset = done; }
    bool GetEnhancedLighting() const { return m_enhancedLighting; }
    void SetEnhancedLighting(bool enabled) { m_enhancedLighting = enabled; }
    bool GetDynamicLights() const { return m_dynamicLights; }
    void SetDynamicLights(bool enabled) { m_dynamicLights = enabled; }
    bool GetLightMood() const { return m_lightMood; }
    void SetLightMood(bool enabled) { m_lightMood = enabled; }
    bool GetPostProcessing() const { return m_postProcessing; }
    void SetPostProcessing(bool enabled) { m_postProcessing = enabled; }

    // DXP-23's per-system effect-cost toggles, promoted from console-only ($effects ...)
    // diagnostics to persisted, in-game-options-exposed settings -- see MainScene.h's
    // SetDisableEffects/SetDisableParticles/SetDisableSkillEffectModels/SetDisableBoids/
    // SetDisableWingShadow for what each one actually gates.
    bool GetDisableEffects() const { return m_disableEffects; }
    void SetDisableEffects(bool disabled);
    bool GetDisableParticles() const { return m_disableParticles; }
    void SetDisableParticles(bool disabled);
    bool GetDisableSkillEffectModels() const { return m_disableSkillEffectModels; }
    void SetDisableSkillEffectModels(bool disabled);
    bool GetDisableBoids() const { return m_disableBoids; }
    void SetDisableBoids(bool disabled);
    bool GetDisableWingShadow() const { return m_disableWingShadow; }
    void SetDisableWingShadow(bool disabled);
    bool GetDisableBodyShadows() const { return m_disableBodyShadows; }
    void SetDisableBodyShadows(bool disabled);
    // [Render] SoftShadows: soft body shadows; only the browser build draws them.
    bool GetSoftShadows() const { return m_softShadows; }
    void SetSoftShadows(bool enabled) { m_softShadows = enabled; }

    // User-chosen FPS cap when VSync is off; -1 = uncapped. Same promotion story as the toggles
    // above, this time for the console-only `$fps <N>` diagnostic (SceneManager::SetTargetFps).
    int GetFpsCap() const { return m_fpsCap; }
    void SetFpsCap(int fps);

    // [Render] EffectLevel (0..4, 4 = everything) and FullEffects: Options' effect bar and its
    // "Render full effects" checkbox.
    int GetEffectLevel() const { return m_effectLevel; }
    void SetEffectLevel(int level);
    bool GetFullEffects() const { return m_fullEffects; }
    void SetFullEffects(bool enabled) { m_fullEffects = enabled; }

    // GPU backend override -- "default"/"vulkan"/"direct3d12"/"metal". Manual config.ini edit
    // only, same as GetSortParticleDraws() above: no setter, no in-game options-window exposure.
    std::wstring GetRenderBackend() const { return m_renderBackend; }

    // [UI] EnableAnimationTaskPool: "auto", "0"/"off" or "1"/"on" as written (see
    // Engine::Object::AnimationThreads::ParseMode). Manual config.ini edit only, like the two above.
    std::wstring GetEnableAnimationTaskPool() const { return m_enableAnimationTaskPool; }
    // [UI] ReuseCharacterBones: manual config.ini edit only.
    bool GetReuseCharacterBones() const { return m_reuseCharacterBones; }

    // Helpers
    static std::wstring BinaryToHex(const BYTE* data, DWORD size);
    static std::vector<BYTE> HexToBinary(const std::wstring& hex);

    void DecryptCredentials(wchar_t* outUser, wchar_t* outPass, size_t userBufSize, size_t passBufSize);
    void EncryptAndSaveCredentials(const wchar_t* user, const wchar_t* pass);

private:
    GameConfig();
    GameConfig(const GameConfig&) = delete;
    GameConfig& operator=(const GameConfig&) = delete;

    std::filesystem::path m_configPath;

    int  m_windowWidth;
    int  m_windowHeight;
    bool m_windowMode;

    int  m_soundVolume;
    int  m_musicVolume;

    std::vector<std::wstring> m_chatCommandFavourites;
    std::vector<std::wstring> m_chatCommandTemplates;
    std::vector<std::wstring> m_gmItemFavourites;

    bool m_rememberMe;
    bool m_savePassword;
    std::wstring m_languageSelection;
    std::wstring m_encryptedUsername;
    std::wstring m_encryptedPassword;
    std::wstring m_lastCharacter;

    std::wstring m_serverIP;
    int m_serverPort;

    std::wstring m_uiLocale;
    std::wstring m_fontSelection;
    std::wstring m_rmlTheme;
    int m_uiScalePercent;
    bool m_overheadPlayerNames = true;
    bool m_overheadNpcNames = false;
    bool m_overheadTitles = true;
    bool m_titleEffects = true;
    std::optional<bool> m_otherEchoes;
    bool m_hudEffects = true;
    bool m_titlesTownsOnly = true;
    bool m_declineInvitations = false;
    bool m_lootFilterEnabled = true;
    bool m_lootFilterMarker = true;
    bool m_lootFilterSound = false;
    std::wstring m_lootFilterCategories;
    int m_lootFilterRarity = 3;
    int m_lootFilterMinLevel = 9;
    int m_lootFilterZenMin = 0;
    std::vector<std::wstring> m_lootFilterNames;
    bool m_backgroundSound = true;
    std::wstring m_interfaceView;
    std::wstring m_controls;
    int m_touchButtonSize = 100;
    bool m_touchTopRow = false;
    bool m_warmUpWindows = true;
    bool m_gamepad = true;
    bool m_gamepadRumble = true;
    int m_gamepadDeadZone = 25;
    int m_gamepadPointerSpeed = 100;
    int m_gamepadGlyphs = 0;
    bool m_gamepadCardSeen = false;
    bool m_gamepadAttackToggle = false;
    bool m_gamepadPageToggle = false;
    int m_gamepadHintsSeen = 0;
    int m_gamepadLayout = 0;
    bool m_zenWalkPickup = true;
    std::wstring m_enableAnimationTaskPool;
    bool m_reuseCharacterBones = true;

    int m_zoom;
    int m_cameraMode = 0;
    bool m_zoomLock = true;
    int m_zoomLevel = 3;
    int m_orbitYaw = 0;
    int m_orbitPitch = 0;
    bool m_sortParticleDraws;
    bool m_preloadMonsters = true;
    bool m_vsyncEnabled;
    LookPreset m_look;
    int m_anisotropy;
    int m_antialiasing;
    bool m_enhancedLighting;
    bool m_dynamicLights;
    bool m_lightMood;
    bool m_postProcessing;
    GraphicsPreset m_graphicsPreset = GraphicsPreset::Auto;
    bool m_hadSavedLook = false;
    bool m_fxaa = false;
    bool m_hdTextures = false;
    int m_hdTextureSize = 0;
    int m_smoothModels = 1;
    int m_terrainDetail = 1;
    int m_terrainDetailStrength = 60;
    int m_terrainVariation = 2;
    int m_terrainVariationStrength = 100;
    int m_terrainWater = 1;
    int m_terrainWaterStrength = 100;
    int m_ssao = 1;
    int m_ssaoStrength = 100;
    int m_wind = 1;
    int m_windStrength = 100;
    int m_smoothAnimation = 1;
    int m_animationFadeMs = 160;
    int m_skillLightPools = 1;
    int m_softParticles = 1;
    int m_flipbookBlending = 1;
    int m_smoothTrails = 1;
    int m_skillGroundMarks = 1;
    int m_skillHotCores = 1;
    int m_haze = 1;
    int m_hazeStrength = 70;
    int m_particles = 1;
    int m_particlesStrength = 70;
    int m_torchLights = 1;
    int m_torchLightsStrength = 70;
    int m_foliageSmoothing = 1;
    int m_foliageSmoothingStrength = 70;
    int m_sunShadowSoftEdges = 1;
    int m_sunShadowSoftEdgesStrength = 70;
    int m_sunShadows = 0;
    int m_sharpen = 0;
    bool m_lowFpsHint = true;
    bool m_classicGraphicsReset = false;
    std::optional<GraphicsPreset> m_lowFpsHintKept;
    std::wstring m_renderBackend;
    bool m_disableEffects;
    bool m_disableParticles;
    bool m_disableSkillEffectModels;
    bool m_disableBoids;
    bool m_disableWingShadow;
    bool m_disableBodyShadows;
    bool m_softShadows = true;
    int m_fpsCap;
    int m_effectLevel = 4;
    bool m_fullEffects = true;

    int ReadInt(const wchar_t* section, const wchar_t* key, int defaultValue) const;
    void WriteInt(const wchar_t* section, const wchar_t* key, int value);

    bool ReadBool(const wchar_t* section, const wchar_t* key, bool defaultValue) const;
    void WriteBool(const wchar_t* section, const wchar_t* key, bool value);

    // Reads at most maxCount entries, whatever <prefix>Count says.
    std::vector<std::wstring> ReadStringList(const wchar_t* section, const wchar_t* keyPrefix,
                                             int maxCount = (std::numeric_limits<int>::max)());
    void LoadLootFilter();
    void SaveLootFilter();
    void SaveLowFpsHint();
    void WriteStringList(const wchar_t* section, const wchar_t* keyPrefix, const std::vector<std::wstring>& values);
    std::wstring ReadString(const wchar_t* section, const wchar_t* key, const std::wstring& defaultValue);
    void WriteString(const wchar_t* section, const wchar_t* key, const std::wstring& value);

    void RemoveObsoleteKey(const wchar_t* section, const wchar_t* key);
    void RemoveObsoleteSection(const wchar_t* section);

    std::wstring DecryptSetting(const std::wstring& hexInput);
    std::wstring EncryptSetting(const wchar_t* input);
};

// The [Render] Look of a config.ini as GameConfig::Load reads it.
LookPreset ReadLookPreset(const std::filesystem::path& configFile);
bool HasSavedLook(const std::filesystem::path& configFile);
