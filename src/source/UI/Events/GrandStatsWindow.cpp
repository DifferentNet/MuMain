#include "stdafx.h"
#include "I18N/All.h"

#include "UI/Events/GrandStatsWindow.h"

#include "Audio/DSPlaySound.h"
#include "GameLogic/Character/GrandStatsWindowLink.h"
#include "UI/Core/WindowSystem.h"
#include "UI/Dialogs/ConfirmRequest.h"

#include "Core/Text/TextLineWrap.h"
#include "Core/Utilities/StringUtils.h"
#include "Render/RmlUi/RmlUiRuntime.h"
#include "Render/Text/CUIRenderText.h"
#include "UI/Mobile/InterfaceMode.h"
#include "UI/RmlBridge/RmlDocumentVisibility.h"
#include "UI/RmlBridge/RmlNativeTextSize.h"
#include "UI/RmlBridge/RmlNumericInputFilter.h"
#include "UI/RmlBridge/RmlPointer.h"
#include "UI/RmlBridge/RmlSyncField.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>

#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdlib>
#include <cwchar>
#include <utility>

using namespace SEASON3B;
using namespace mu::ui::window;
namespace Stats = GameLogic::GrandStatsWindow;

namespace
{
// Without an answer this long after asking, the server does not send the Grand stat points.
constexpr auto AnswerTimeout = std::chrono::seconds(5);
constexpr size_t MaxHintLines = 3;
constexpr size_t MaxWhyNotLines = 2;
constexpr int Step100 = 100;
constexpr int Step1000 = 1000;

enum eHINT_KIND
{
    HINT_INFO = 0,
    HINT_GOOD = 1,
    HINT_BAD = 2,
};

// The add fields' model members and names, in the order of the stats (GameLogic::GrandStatsWindow::Stat).
constexpr std::array<Rml::String GrandStatsRmlModel::*, Stats::StatCount> AddFields = {
    &GrandStatsRmlModel::add0Text, &GrandStatsRmlModel::add1Text, &GrandStatsRmlModel::add2Text,
    &GrandStatsRmlModel::add3Text, &GrandStatsRmlModel::add4Text};
constexpr std::array<const char*, Stats::StatCount> AddFieldNames = {"add0_text", "add1_text", "add2_text", "add3_text",
                                                                     "add4_text"};

int MeasureInReferenceUnits(const std::wstring& text)
{
    return g_pRenderText->MeasureText(text.c_str(), static_cast<int>(text.size())).cx;
}

// 5000000 -> "5,000,000".
std::wstring Thousands(long long value)
{
    std::wstring digits = std::to_wstring(value < 0 ? -value : value);
    for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3)
        digits.insert(static_cast<size_t>(i), L",");
    return value < 0 ? L"-" + digits : digits;
}

std::wstring Printf(const wchar_t* format, ...)
{
    wchar_t text[512] = {};
    va_list args;
    va_start(args, format);
    std::vswprintf(text, std::size(text), format, args);
    va_end(args);
    return text;
}

// A line of the window's own text, at the size the native renderer would have shrunk it to for its box.
GrandStatsLine MakeLine(const std::wstring& text, int width, bool bold = false)
{
    if (text.empty())
        return {};
    g_pRenderText->SetFont(bold ? g_hFontBold : g_hFont);
    const auto role = bold ? UI::Scaling::FontRole::Bold : UI::Scaling::FontRole::Normal;
    return {StringUtils::WideToNarrow(text.c_str()),
            UI::RmlBridge::NativeTextPxInBox(role, static_cast<float>(MeasureInReferenceUnits(text)),
                                             static_cast<float>(width))};
}

// The widths the texts are fitted to: the PC ones, or on a phone the wider panel's (grand_stats.rcss's phone block).
struct LayoutWidths
{
    int window;
    int content;
    int statName;
    int invested;
    int smallButton;
    int wideButton;
    int button;
    int shopButton;
};

LayoutWidths CurrentWidths()
{
    if (UI::Mobile::IsPhoneView())
        return {CGrandStatsWindow::PHONE_WINDOW_WIDTH,       CGrandStatsWindow::PHONE_CONTENT_WIDTH,
                CGrandStatsWindow::PHONE_STAT_NAME_WIDTH,    CGrandStatsWindow::INVESTED_WIDTH,
                CGrandStatsWindow::PHONE_SMALL_BUTTON_WIDTH, CGrandStatsWindow::PHONE_WIDE_BUTTON_WIDTH,
                CGrandStatsWindow::BUTTON_WIDTH,             CGrandStatsWindow::SHOP_BUTTON_WIDTH};
    return {CGrandStatsWindow::WINDOW_WIDTH,       CGrandStatsWindow::CONTENT_WIDTH,
            CGrandStatsWindow::STAT_NAME_WIDTH,    CGrandStatsWindow::INVESTED_WIDTH,
            CGrandStatsWindow::SMALL_BUTTON_WIDTH, CGrandStatsWindow::WIDE_BUTTON_WIDTH,
            CGrandStatsWindow::BUTTON_WIDTH,       CGrandStatsWindow::SHOP_BUTTON_WIDTH};
}

// The text on lines of the content's width, maxLines at most (the last one takes the rest, shrunk to fit).
std::vector<GrandStatsLine> MakeWrapped(const std::wstring& text, size_t maxLines, int width)
{
    if (text.empty())
        return {};
    g_pRenderText->SetFont(g_hFont);
    auto parts = WrapTextToWidth(text, width, [](const wchar_t* part, size_t length)
                                 { return g_pRenderText->MeasureText(part, static_cast<int>(length)).cx; });
    while (parts.size() > maxLines && parts.size() >= 2)
    {
        parts[parts.size() - 2] += L" " + parts.back();
        parts.pop_back();
    }
    std::vector<GrandStatsLine> lines;
    for (const auto& part : parts)
        lines.push_back(MakeLine(part, width));
    return lines;
}

// The points typed in a field: 0 when it's empty or longer than the field takes.
int TypedPoints(const Rml::String& text)
{
    const Rml::String digits = UI::RmlBridge::KeepDigitsOnly(text);
    if (digits.empty() || digits.size() > static_cast<size_t>(CGrandStatsWindow::MAX_ADD_DIGITS))
        return 0;
    return std::atoi(digits.c_str());
}

const wchar_t* StatName(int stat)
{
    switch (stat)
    {
    case Stats::Strength:
        return I18N::Game::GrandStatsStrength;
    case Stats::Agility:
        return I18N::Game::GrandStatsAgility;
    case Stats::Vitality:
        return I18N::Game::GrandStatsVitality;
    case Stats::Energy:
        return I18N::Game::GrandStatsEnergy;
    default:
        return I18N::Game::GrandStatsCommand;
    }
}

// Whether the hero stands in a safe zone, as the client sees it (the server decides what the window may do).
bool HeroInSafeZone()
{
    return Hero != nullptr && Hero->SafeZone;
}

long long InvestedSum(const Stats::Info& info)
{
    long long sum = 0;
    for (const int points : info.invested)
        sum += points;
    return sum;
}

void BindLineStructs(Rml::DataModelConstructor& c)
{
    auto lineType = c.RegisterStruct<GrandStatsLine>();
    lineType.RegisterMember("text", &GrandStatsLine::text);
    lineType.RegisterMember("text_px", &GrandStatsLine::textPx);
    c.RegisterArray<std::vector<GrandStatsLine>>();

    auto rowType = c.RegisterStruct<GrandStatsRow>();
    rowType.RegisterMember("name", &GrandStatsRow::name);
    rowType.RegisterMember("invested", &GrandStatsRow::invested);
    c.RegisterArray<std::vector<GrandStatsRow>>();
}
} // namespace

mu::ui::window::CGrandStatsWindow::CGrandStatsWindow() = default;

mu::ui::window::CGrandStatsWindow::~CGrandStatsWindow()
{
    Release();
}

bool mu::ui::window::CGrandStatsWindow::Create(CManager* pNewUIMng)
{
    if (pNewUIMng == nullptr)
        return false;

    m_pNewUIMng = pNewUIMng;
    m_pNewUIMng->AddUIObj(mu::ui::window::INTERFACE_GRAND_STATS, this);
    // The add fields take digits only; a theme switch builds the document again.
    m_RmlView.SetAfterBuild([this] { UI::RmlBridge::AttachNumericInputFilter(m_RmlView.Document()); });
    m_RmlView.Ensure();
    Show(false);
    return true;
}

void mu::ui::window::CGrandStatsWindow::Release()
{
    if (m_pNewUIMng)
    {
        m_pNewUIMng->RemoveUIObj(this);
        m_pNewUIMng = nullptr;
    }

    m_RmlView.Release();
}

float mu::ui::window::CGrandStatsWindow::GetLayerDepth()
{
    return LayerDepth;
}

float mu::ui::window::CGrandStatsWindow::GetKeyEventOrder()
{
    return 10.f;
}

void mu::ui::window::CGrandStatsWindow::OpenningProcess()
{
    m_openedAt = std::chrono::steady_clock::now();
    m_seenAnswers = Stats::Window().Answers();
    m_hintText.clear();
    m_hintKind = HINT_INFO;
    ClearTyped();
    m_safeZoneWatch.Start(HeroInSafeZone());
    // Opened otherwise than by the server's answer to /grstats (the control socket): ask for the points.
    if (!Stats::Window().HasInfo())
        Stats::OpenWindow();
}

void mu::ui::window::CGrandStatsWindow::ClosingProcess()
{
    if (Rml::ElementDocument* document = m_RmlView.Document())
    {
        if (Rml::Element* focused = document->GetFocusLeafNode(); focused != nullptr && focused != document)
            focused->Blur();
    }
}

bool mu::ui::window::CGrandStatsWindow::UpdateMouseEvent()
{
    // The fields, the buttons and the corner close are RmlUi's (see Update()); a click on the window stops here.
    return !UI::RmlBridge::IsPointerOver(m_RmlView.Document());
}

bool mu::ui::window::CGrandStatsWindow::UpdateKeyEvent()
{
    if (!g_pNewUISystem->IsVisible(mu::ui::window::INTERFACE_GRAND_STATS))
        return true;

    if (IsPress(VK_ESCAPE))
    {
        g_pNewUISystem->Hide(mu::ui::window::INTERFACE_GRAND_STATS);
        PlayBuffer(SOUND_CLICK01);
        return false;
    }

    // Enter in an add field applies.
    Rml::ElementDocument* document = m_RmlView.Document();
    const bool typing = document != nullptr && RmlUiRuntime::Instance().GetKeyOwningDocument() == document;
    if (typing && IsPress(VK_RETURN))
    {
        m_pendingClick = Click::Apply;
        return false;
    }

    return true;
}

bool mu::ui::window::CGrandStatsWindow::Update()
{
    const Click click = std::exchange(m_pendingClick, Click::None);
    const int stat = std::exchange(m_pendingStat, -1);
    if (IsVisible())
    {
        TakeAnswers();
        if (click != Click::None)
            HandleClick(click, stat);
        // Walked into or out of a safe zone: the server says again what the buttons may do.
        auto& state = Stats::Window();
        const auto now = Stats::State::Clock::now();
        if (m_safeZoneWatch.Update(HeroInSafeZone(), state.HasInfo() && !state.IsBusy(now), state.Infos(), now)
            && Stats::RefreshWindow())
            state.RefreshSent(now);
    }

    SyncRmlModel();
    return true;
}

bool mu::ui::window::CGrandStatsWindow::Render()
{
    // Nothing native: the frame, the lines, the fields and the buttons are RmlUi. Kept because CObject requires it.
    return true;
}

void mu::ui::window::CGrandStatsWindow::HandleClick(Click click, int stat)
{
    if (click == Click::Exit)
    {
        g_pNewUISystem->Hide(mu::ui::window::INTERFACE_GRAND_STATS);
        PlayBuffer(SOUND_CLICK01);
        return;
    }

    if (click == Click::Shop)
    {
        PlayBuffer(SOUND_CLICK01);
        Stats::OpenShop();
        return;
    }

    auto& state = Stats::Window();
    // The buttons are off while the points can't change, but the click is checked here all the same.
    if (!state.HasInfo() || !state.GetInfo().canChange || state.IsBusy(Stats::State::Clock::now()))
        return;

    const auto& info = state.GetInfo();
    switch (click)
    {
    case Click::Plus100:
    case Click::Plus1000:
    case Click::All:
    {
        if (stat < 0 || stat >= Stats::StatCount || (stat == Stats::Command && !info.canCommand))
            return;
        const auto typed = TypedAdd();
        const int limit = Stats::AllFor(typed, static_cast<Stats::Stat>(stat), info.free, info.canCommand);
        int value = limit;
        if (click != Click::All)
        {
            const long long step = click == Click::Plus100 ? Step100 : Step1000;
            // A field typed over the free points stays as it is; the check on Apply says so.
            const int current = typed[static_cast<size_t>(stat)];
            value = std::max(current, static_cast<int>(std::min<long long>(current + step, limit)));
        }
        SetTyped(stat, value);
        m_hintText.clear();
        PlayBuffer(SOUND_CLICK01);
        return;
    }
    case Click::Apply:
        PlayBuffer(SOUND_CLICK01);
        Apply();
        return;
    case Click::Reset:
        AskToReset();
        return;
    default:
        return;
    }
}

void mu::ui::window::CGrandStatsWindow::Apply()
{
    const auto& info = Stats::Window().GetInfo();
    const auto typed = TypedAdd();
    switch (Stats::CheckAdd(typed, info.free, info.canCommand))
    {
    case Stats::AddCheck::Nothing:
        SetHint(I18N::Game::GrandStatsNothing, HINT_INFO);
        return;
    case Stats::AddCheck::TooMany:
        SetHint(Printf(I18N::Game::GrandStatsTooMany, Thousands(info.free).c_str()), HINT_BAD);
        return;
    case Stats::AddCheck::Ok:
        break;
    }

    m_hintText.clear();
    Stats::SendApply(typed);
}

void mu::ui::window::CGrandStatsWindow::AskToReset()
{
    const long long invested = InvestedSum(Stats::Window().GetInfo());
    if (invested <= 0)
        return;

    PlayBuffer(SOUND_CLICK01);
    UI::Dialogs::ConfirmRequest request;
    request.lines.push_back({Printf(I18N::Game::GrandStatsResetConfirm, Thousands(invested).c_str()), false});
    request.acceptLabel = I18N::Game::GrandStatsResetAccept;
    request.cancellable = true;
    request.onAccept = [] { Stats::SendReset(); };
    request.tag = "grand_stats_reset";
    m_hintText.clear();
    UI::Dialogs::ShowConfirm(std::move(request));
}

void mu::ui::window::CGrandStatsWindow::TakeAnswers()
{
    const auto& state = Stats::Window();
    if (state.Answers() == m_seenAnswers)
        return;

    m_seenAnswers = state.Answers();
    SetHint(state.LastAnswerText(), state.LastAnswerSucceeded() ? HINT_GOOD : HINT_BAD);
    // The points went in (or came back): the fields start again.
    if (state.LastAnswerSucceeded())
        ClearTyped();
}

Stats::StatValues mu::ui::window::CGrandStatsWindow::TypedAdd() const
{
    const auto& model = m_RmlView.GetModel();
    Stats::StatValues typed{};
    for (size_t i = 0; i < typed.size(); ++i)
        typed[i] = TypedPoints(model.*AddFields[i]);
    return typed;
}

void mu::ui::window::CGrandStatsWindow::SetTyped(int stat, int value)
{
    if (stat < 0 || stat >= Stats::StatCount)
        return;
    SyncField(m_RmlView.Binder(), AddFields[static_cast<size_t>(stat)], AddFieldNames[static_cast<size_t>(stat)],
              value > 0 ? Rml::String(std::to_string(value)) : Rml::String());
}

void mu::ui::window::CGrandStatsWindow::ClearTyped()
{
    for (int i = 0; i < Stats::StatCount; ++i)
        SetTyped(i, 0);
}

void mu::ui::window::CGrandStatsWindow::SetHint(const std::wstring& text, int kind)
{
    m_hintText = text;
    m_hintKind = kind;
}

void mu::ui::window::CGrandStatsWindow::BindRmlModel(Rml::DataModelConstructor& c, GrandStatsRmlModel& model)
{
    BindLineStructs(c);
    c.Bind("title", &model.title);
    c.Bind("counts", &model.counts);
    c.Bind("points", &model.points);
    c.Bind("has_info", &model.hasInfo);
    c.Bind("has_command", &model.hasCommand);
    c.Bind("can_change", &model.canChange);
    c.Bind("can_reset", &model.canReset);
    c.Bind("head_stat", &model.headStat);
    c.Bind("head_invested", &model.headInvested);
    c.Bind("head_add", &model.headAdd);
    // The RML names rows[0] .. rows[4]: keep all five there from the start, so no lookup misses before the first answer.
    model.rows.resize(Stats::StatCount);
    c.Bind("rows", &model.rows);
    for (int i = 0; i < Stats::StatCount; ++i)
        c.Bind(AddFieldNames[static_cast<size_t>(i)], &(model.*AddFields[static_cast<size_t>(i)]));
    c.Bind("plus100_label", &model.plus100Label);
    c.Bind("plus1000_label", &model.plus1000Label);
    c.Bind("all_label", &model.allLabel);
    c.Bind("apply_label", &model.applyLabel);
    c.Bind("reset_label", &model.resetLabel);
    c.Bind("shop_label", &model.shopLabel);
    c.Bind("hint", &model.hint);
    c.Bind("hint_kind", &model.hintKind);
    c.Bind("why_not", &model.whyNot);
    c.Bind("field_px", &model.fieldPx);
    c.Bind("exit_tooltip", &model.exitTooltip);

    // The buttons' clicks, queued for Update(); the stat buttons carry the stat.
    struct Button
    {
        const char* name;
        Click click;
    };
    static constexpr Button Buttons[] = {{"grand_stats_exit", Click::Exit}, {"grand_stats_apply", Click::Apply},
                                         {"grand_stats_reset", Click::Reset}, {"grand_stats_shop", Click::Shop}};
    static constexpr Button StatButtons[] = {{"grand_stats_plus100", Click::Plus100},
                                             {"grand_stats_plus1000", Click::Plus1000}, {"grand_stats_all", Click::All}};
    for (const Button& button : Buttons)
    {
        c.BindEventCallback(button.name,
                            [this, click = button.click](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&)
                            { m_pendingClick = click; });
    }
    for (const Button& button : StatButtons)
    {
        c.BindEventCallback(button.name,
                            [this, click = button.click](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args)
                            {
                                if (args.size() != 1)
                                    return;
                                m_pendingClick = click;
                                m_pendingStat = args[0].Get<int>(-1);
                            });
    }

    wchar_t closeText[256] = {};
    mu_swprintf_s(closeText, I18N::Game::CloseS, L"Esc");
    model.exitTooltip = StringUtils::WideToNarrow(closeText);
}

void mu::ui::window::CGrandStatsWindow::SyncRmlModel()
{
    m_RmlView.Ensure();
    Rml::ElementDocument* document = m_RmlView.Document();
    if (!document)
        return;

    // Layer depth UI::RmlBridge::ForegroundPanelLayerDepth: over the HUD and its logs.
    UI::RmlBridge::SyncDocumentVisibilityInFront(document, IsVisible());
    if (!IsVisible())
        return;

    SyncContent();
}

void mu::ui::window::CGrandStatsWindow::SyncContent()
{
    const auto& state = Stats::Window();
    const LayoutWidths widths = CurrentWidths();
    GrandStatsRmlModel updated;
    std::wstring whyNot;
    updated.title = MakeLine(I18N::Game::GrandStatsTitle, widths.window, true);
    updated.shopLabel = MakeLine(I18N::Game::GrandStatsShop, widths.shopButton, true);
    updated.hasInfo = state.HasInfo();
    updated.rows.resize(Stats::StatCount);
    if (updated.hasInfo)
    {
        const auto& info = state.GetInfo();
        const bool busy = state.IsBusy(Stats::State::Clock::now());
        updated.counts = MakeLine(Printf(I18N::Game::GrandStatsCounts, info.grandResets,
                                         Thousands(info.pointsPerGrandReset).c_str()),
                                  widths.content, true);
        updated.points = MakeLine(Printf(I18N::Game::GrandStatsPoints, Thousands(info.total).c_str(),
                                         Thousands(info.free).c_str()),
                                  widths.content);
        updated.hasCommand = info.canCommand;
        updated.canChange = info.canChange && !busy;
        updated.canReset = updated.canChange && InvestedSum(info) > 0;
        updated.headStat = MakeLine(I18N::Game::GrandStatsHeadStat, widths.statName);
        updated.headInvested = MakeLine(I18N::Game::GrandStatsHeadInvested, widths.invested);
        updated.headAdd = MakeLine(I18N::Game::GrandStatsHeadAdd, widths.content - widths.statName - widths.invested);
        for (int i = 0; i < Stats::StatCount; ++i)
            updated.rows[static_cast<size_t>(i)] = {
                MakeLine(StatName(i), widths.statName),
                MakeLine(Thousands(info.invested[static_cast<size_t>(i)]), widths.invested, true)};
        updated.plus100Label = MakeLine(L"+100", widths.smallButton, true);
        updated.plus1000Label = MakeLine(L"+1000", widths.wideButton, true);
        updated.allLabel = MakeLine(I18N::Game::GrandStatsAll, widths.smallButton, true);
        updated.applyLabel = MakeLine(I18N::Game::GrandStatsApply, widths.button, true);
        updated.resetLabel = MakeLine(I18N::Game::GrandStatsResetAll, widths.button, true);
        if (!info.canChange)
            whyNot = info.whyNot;
    }
    else
    {
        const bool waiting = std::chrono::steady_clock::now() - m_openedAt < AnswerTimeout;
        updated.counts =
            MakeLine(waiting ? I18N::Game::GrandShopAsking : I18N::Game::GrandStatsNoAnswer, widths.content);
    }
    updated.fieldPx = UI::RmlBridge::NativeTextPx(UI::Scaling::FontRole::Normal);
    SyncFoot(updated, whyNot);
    PublishModel(updated);
}

void mu::ui::window::CGrandStatsWindow::SyncFoot(GrandStatsRmlModel& updated, const std::wstring& whyNot) const
{
    const auto& state = Stats::Window();
    std::wstring text;
    int kind = HINT_INFO;
    if (state.IsBusy(Stats::State::Clock::now()))
    {
        text = I18N::Game::GrandShopWorking;
    }
    else if (!m_hintText.empty())
    {
        text = m_hintText;
        kind = m_hintKind;
    }

    // On a phone both share PHONE_FOOT_LINES: why changes are off keeps a line for the hint when there is one, and the
    // hint takes the lines left (MakeWrapped shrinks a longer text onto its last line).
    const int width = CurrentWidths().content;
    if (UI::Mobile::IsPhoneView())
    {
        constexpr size_t footLines = PHONE_FOOT_LINES;
        updated.whyNot = MakeWrapped(whyNot, text.empty() ? footLines : footLines - 1, width);
        updated.hint = MakeWrapped(text, footLines - updated.whyNot.size(), width);
    }
    else
    {
        updated.whyNot = MakeWrapped(whyNot, MaxWhyNotLines, width);
        updated.hint = MakeWrapped(text, MaxHintLines, width);
    }
    updated.hintKind = kind;
}

void mu::ui::window::CGrandStatsWindow::PublishModel(GrandStatsRmlModel& updated)
{
    auto& binder = m_RmlView.Binder();
    SyncFieldFrom(binder, &GrandStatsRmlModel::title, "title", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::counts, "counts", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::points, "points", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::hasInfo, "has_info", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::hasCommand, "has_command", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::canChange, "can_change", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::canReset, "can_reset", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::headStat, "head_stat", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::headInvested, "head_invested", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::headAdd, "head_add", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::rows, "rows", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::plus100Label, "plus100_label", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::plus1000Label, "plus1000_label", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::allLabel, "all_label", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::applyLabel, "apply_label", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::resetLabel, "reset_label", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::shopLabel, "shop_label", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::hint, "hint", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::hintKind, "hint_kind", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::whyNot, "why_not", updated);
    SyncFieldFrom(binder, &GrandStatsRmlModel::fieldPx, "field_px", updated);
}
