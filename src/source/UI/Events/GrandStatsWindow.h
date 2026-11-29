#pragma once

#include "GameLogic/Character/GrandStatsWindowState.h"
#include "UI/Core/WindowObject.h"
#include "UI/Core/WindowManager.h"
#include "UI/Events/GrandStatsRmlModel.h"
#include "UI/RmlBridge/RmlStackingOrder.h"
#include "UI/RmlBridge/RmlThemedView.h"

#include <chrono>
#include <string>

namespace Rml
{
class ElementDocument;
} // namespace Rml

namespace mu::ui::window
{
// The Grand stat points window (MU Skynet, ghinzuro 2026-11-28), opened only by the chat command /grstats (the server
// answers a client with the window "#GRW|1|..."): the Grand Resets and the points per Grand Reset, the total and the
// free points; a row per stat (command only for the Dark Lord) with the points put in, a field for the points to add and
// +100, +1000 and "all" buttons; Apply sends one "/grstats win str 100 agi 50" line, "Reset all" asks first and sends
// "/grstats win reset". Then the server's answer (green or red) and why changes are off here, and a button to the Grand
// Reset shop (/grshop). The client checks the sum against the free points; the server checks again and decides. The
// lines stay out of the chat (GameLogic/Character/GrandStatsWindowLink.h). Docked right like the NPC windows;
// grand_stats.rml draws it.
class CGrandStatsWindow : public CObject
{
public:
    enum eLAYOUT
    {
        // The widths the texts are fitted to (reference px; the theme places them), as grand_stats.rcss lays them out.
        WINDOW_WIDTH = 360,
        CONTENT_WIDTH = 336,
        STAT_NAME_WIDTH = 76,
        INVESTED_WIDTH = 60,
        SMALL_BUTTON_WIDTH = 40,
        WIDE_BUTTON_WIDTH = 44,
        BUTTON_WIDTH = 104,
        SHOP_BUTTON_WIDTH = 120,
        // On a phone the panel is wider and the buttons are bigger for a finger (grand_stats.rcss's phone block), so
        // the window, the content, the stat names and the +100 / +1000 / "all" buttons get more room; the others stay.
        PHONE_WINDOW_WIDTH = 420,
        PHONE_CONTENT_WIDTH = 396,
        PHONE_STAT_NAME_WIDTH = 92,
        PHONE_SMALL_BUTTON_WIDTH = 48,
        PHONE_WIDE_BUTTON_WIDTH = 52,
        // On a phone the hint and why changes are off share this many lines (one each when both show), which is all
        // the room left between the Apply / Reset row and the shop button (grand_stats.rcss's phone block).
        PHONE_FOOT_LINES = 2,
        // The add field takes at most this many digits (999,999,999 fits an int).
        MAX_ADD_DIGITS = 9,
    };

    static constexpr float LayerDepth = UI::RmlBridge::ForegroundPanelLayerDepth;

    CGrandStatsWindow();
    ~CGrandStatsWindow() override;

    bool Create(CManager* pNewUIMng);
    void Release();

    bool UpdateMouseEvent() override;
    Rml::ElementDocument* GetPlacedDocument() const override { return m_RmlView.Document(); }
    bool UpdateKeyEvent() override;
    bool Update() override;
    bool Render() override;

    float GetLayerDepth() override;
    float GetKeyEventOrder() override;

    void OpenningProcess();
    void ClosingProcess();

private:
    enum class Click
    {
        None,
        Exit,
        Plus100,
        Plus1000,
        All,
        Apply,
        Reset,
        Shop,
    };

    void BindRmlModel(Rml::DataModelConstructor& c, GrandStatsRmlModel& model);
    void SyncRmlModel();
    void SyncContent();
    // The hint and why changes are off (whyNot: the server's reason, empty while changes are allowed).
    void SyncFoot(GrandStatsRmlModel& updated, const std::wstring& whyNot) const;
    void PublishModel(GrandStatsRmlModel& updated);

    void HandleClick(Click click, int stat);
    void Apply();
    void AskToReset();
    void TakeAnswers();
    // The points typed in the add fields (0 for an empty or too long one).
    GameLogic::GrandStatsWindow::StatValues TypedAdd() const;
    void SetTyped(int stat, int value);
    void ClearTyped();
    void SetHint(const std::wstring& text, int kind);

    CManager* m_pNewUIMng = nullptr;
    Click m_pendingClick = Click::None;
    int m_pendingStat = -1;
    // The window's own hint (the client's check), or the last answer while it is still the one to show.
    std::wstring m_hintText;
    int m_hintKind = 0;
    int m_seenAnswers = 0;
    std::chrono::steady_clock::time_point m_openedAt{};
    GameLogic::GrandStatsWindow::SafeZoneWatch m_safeZoneWatch;

    UI::RmlBridge::ThemedView<GrandStatsRmlModel> m_RmlView{"grand_stats",
        [this](Rml::DataModelConstructor& c, GrandStatsRmlModel& model) { BindRmlModel(c, model); },
        {{"Data/Interface/RmlUi/grand_stats.rml"}}};
};
} // namespace mu::ui::window
