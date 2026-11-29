#include "stdafx.h"
#include <doctest.h>

#include "RmlLayoutFixture.h"
#include "UI/Events/GrandStatsWindow.h"
#include "UI/Events/TierMapsWindow.h"
#include <RmlUi/Core/ElementUtilities.h>

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

// The phone view's windows (round 34): the legacy theme's (theme: mobile) blocks give the Tier Maps list a scrolling
// pane with Enter beside the exit button, Kundun's Lair and the Grand stat points window rows and buttons a finger can
// take, the Grand shop's class filter a taller row, and the character window a Grand button with Grand Resets. The
// PC layout of the same documents stays as it was. The documents load without their models (RmlLayoutFixture strips
// the bindings), so the tests fill in the rows and texts the models would, at --root-scale 1 (reference px) and the
// phone's 11 px text.

namespace
{
constexpr float PanelHeight = 432.f;
constexpr float PhoneTextPx = 11.f;
// The smallest dock scale the phone view gives a docked window (821x294, test_phone_hud_fit.cpp): the 11 px text is
// then the most reference px it gets.
constexpr float SmallestDockScale = 0.6125f;

struct Box
{
    float left = 0.f;
    float top = 0.f;
    float width = 0.f;
    float height = 0.f;
    float Right() const { return left + width; }
    float Bottom() const { return top + height; }
};

// An element's box in its panel's reference px (the panel unscaled, --root-scale 1).
Box BoxIn(Rml::Element* panel, Rml::Element* element, Rml::BoxArea area = Rml::BoxArea::Border)
{
    const Rml::Vector2f origin = panel->GetAbsoluteOffset(Rml::BoxArea::Border);
    const Rml::Vector2f offset = element->GetAbsoluteOffset(area);
    const Rml::Vector2f size = element->GetBox().GetSize(area);
    return {offset.x - origin.x, offset.y - origin.y, size.x, size.y};
}

bool Shown(Rml::Element* element)
{
    return element->GetComputedValues().display() != Rml::Style::Display::None;
}

Rml::Element* First(Rml::Element* root, const std::string& selector)
{
    Rml::Element* element = root->QuerySelector(selector);
    CAPTURE(selector);
    REQUIRE(element != nullptr);
    return element;
}

// The panel as the game places it at scale 1, with the phone's text size on the given layers.
Rml::Element* Prepare(Rml::ElementDocument* document, const std::vector<std::string>& textLayers)
{
    Rml::Element* panel = document->GetElementById("panel");
    REQUIRE(panel != nullptr);
    panel->SetProperty("--root-scale", "1");
    for (const auto& id : textLayers)
        First(document, "#" + id)->SetProperty("font-size", std::to_string(static_cast<int>(PhoneTextPx)) + "px");
    return panel;
}

// `count` copies of the first `selector` element in all, the copies right after it, each text set by `text(i)`.
void Repeat(Rml::ElementDocument* document, const std::string& selector, int count,
            const std::function<void(Rml::Element*, int)>& text)
{
    Rml::Element* first = First(document, selector);
    Rml::Element* parent = first->GetParentNode();
    Rml::Element* next = first->GetNextSibling();
    text(first, 0);
    for (int i = 1; i < count; ++i)
    {
        Rml::Element* copy =
            next != nullptr ? parent->InsertBefore(first->Clone(), next) : parent->AppendChild(first->Clone());
        text(copy, i);
    }
}

// Ten tiers (the first one picked, with its detail line), the note, the members title and five members, as
// CTierMapsWindow fills them for a party of five.
void FillTierMaps(Rml::ElementDocument* document)
{
    Repeat(document, ".tm-tier", 10, [](Rml::Element* tier, int i) {
        First(tier, ".tm-tier-cp")->SetInnerRML(std::to_string(10 + i * 10) + "k");
        First(tier, ".tm-tier-title")->SetInnerRML("Tier " + std::to_string(i + 1) + ": Ice Fortress");
        First(tier, ".tm-tier-detail")->SetInnerRML(i == 0 ? "CP 20,000, HP 5%, record 3:12" : "");
    });
    First(document, ".tm-note")->SetInnerRML("The party needs 12,000 more Combat Power");
    First(document, ".tm-members-title")->SetInnerRML("Party");
    Repeat(document, ".tm-member", 5,
           [](Rml::Element* member, int i) { member->SetInnerRML("Member " + std::to_string(i + 1) + " ready"); });
    First(document, ".tm-hint")->SetInnerRML("Pick a tier and press Enter");
    First(document, ".tm-enter-label")->SetInnerRML("Enter");
}
} // namespace

TEST_CASE("phone Tier Maps: ten tiers and a party of five scroll, fitted lines stay on one line, Enter stays beside "
          "the exit button [ui][phone]")
{
    UI::Tests::RmlLayoutFixture fixture;
    fixture.context->ActivateTheme("mobile", true);
    auto* document = fixture.Load("legacy", "tier_maps");
    Rml::Element* panel = Prepare(document, {"tm_list"});
    FillTierMaps(document);
    fixture.Refresh();

    Rml::Element* rows = First(document, "#tm_rows");
    CHECK(rows->GetScrollHeight() > rows->GetClientHeight());
    const Box enter = BoxIn(panel, First(document, "#tm_enter"));
    const Box exit = BoxIn(panel, First(document, "#btn_exit"));
    CHECK(enter.height == doctest::Approx(42.f));
    CHECK(enter.Bottom() <= PanelHeight);
    CHECK(enter.top >= BoxIn(panel, rows).Bottom());
    // Right of the exit button's phone hit box (its border box: the padding round the sprite).
    CHECK(enter.left >= exit.Right());
    CHECK(enter.Right() <= BoxIn(panel, First(document, "#tm_list")).Right() + 0.5f);

    // The tier's detail and the member lines CTierMapsWindow fits to its phone widths, with the scroll bar showing:
    // each box is at least that wide, and a text built up to just under the width stays on one line.
    using TierMaps = mu::ui::window::CTierMapsWindow;
    const auto staysOnOneLine = [&](const std::string& selector, int fitted) {
        CAPTURE(selector);
        Rml::Element* element = First(document, selector);
        CHECK(BoxIn(panel, element, Rml::BoxArea::Content).width + 0.5f >= static_cast<float>(fitted));
        std::string text = "CP 20,000, HP 5%, record ";
        for (const char* piece : {"0", "."})
            while (Rml::ElementUtilities::GetStringWidth(element, text + piece) <= fitted - 1)
                text += piece;
        element->SetInnerRML(text);
        fixture.Refresh();
        CHECK(element->GetBox().GetSize().y <= PhoneTextPx * 1.12f + 1.f);
    };
    staysOnOneLine(".tm-tier-detail", TierMaps::ROW_WIDTH - TierMaps::SCROLLBAR_ROOM);
    staysOnOneLine(".tm-member", TierMaps::CONTENT_WIDTH - TierMaps::SCROLLBAR_ROOM);
    CHECK(rows->GetScrollHeight() > rows->GetClientHeight());
    document->Close();

    // PCs: one list as before, no fixed height, Enter as wide as the list right under the hint.
    fixture.context->ActivateTheme("mobile", false);
    document = fixture.Load("legacy", "tier_maps");
    panel = Prepare(document, {"tm_list"});
    FillTierMaps(document);
    fixture.Refresh();
    rows = First(document, "#tm_rows");
    CHECK(rows->GetScrollHeight() == doctest::Approx(rows->GetClientHeight()));
    const Box pcEnter = BoxIn(panel, First(document, "#tm_enter"));
    CHECK(pcEnter.width == doctest::Approx(166.f));
    CHECK(pcEnter.height == doctest::Approx(29.f));
    CHECK(pcEnter.left == doctest::Approx(12.f));
    document->Close();
}

TEST_CASE("phone Kundun's Lair: rows at least 36 px, 26 px check boxes, long lines wrap, Enter clear of the exit "
          "button [ui][phone]")
{
    UI::Tests::RmlLayoutFixture fixture;
    fixture.context->ActivateTheme("mobile", true);
    auto* document = fixture.Load("legacy", "solo_kalima");
    Rml::Element* panel = Prepare(document, {"sk_list", "sk_foot"});
    First(document, ".sk-tier-title")->SetInnerRML("Tier 8");
    First(document, ".sk-curse-text")->SetInnerRML("Monsters hit harder and come back faster (+40% reward)");
    First(document, ".sk-record")->SetInnerRML("Server record: Somebody, 3 minutes 12 seconds, tier 10 with curses");
    fixture.Refresh();

    Rml::Element* list = First(document, "#sk_list");
    CHECK(BoxIn(panel, First(document, ".sk-tier")).height >= 36.f);
    const Box curse = BoxIn(panel, First(document, ".sk-curse"));
    CHECK(curse.height >= 36.f);
    const Box check = BoxIn(panel, First(document, ".sk-check"));
    CHECK(check.width >= 24.f);
    CHECK(check.width <= 28.f);
    CHECK(check.height == doctest::Approx(check.width));
    const float listRight = BoxIn(panel, list, Rml::BoxArea::Content).Right() + 0.5f;
    CHECK(BoxIn(panel, First(document, ".sk-curse-text")).Right() <= listRight);
    CHECK(BoxIn(panel, First(document, ".sk-record")).Right() <= listRight);
    // Enter: 42 px tall, right of the exit button's phone hit box (its border box), inside the foot.
    const Box enter = BoxIn(panel, First(document, "#sk_enter"));
    CHECK(enter.height == doctest::Approx(42.f));
    CHECK(enter.left >= BoxIn(panel, First(document, "#btn_exit")).Right());
    CHECK(enter.Right() <= BoxIn(panel, First(document, "#sk_foot")).Right() + 0.5f);
    document->Close();

    // PCs: Enter as before.
    fixture.context->ActivateTheme("mobile", false);
    document = fixture.Load("legacy", "solo_kalima");
    panel = Prepare(document, {"sk_list", "sk_foot"});
    fixture.Refresh();
    const Box pcEnter = BoxIn(panel, First(document, "#sk_enter"));
    CHECK(pcEnter.width == doctest::Approx(126.f));
    CHECK(pcEnter.height == doctest::Approx(29.f));
    CHECK(pcEnter.left == doctest::Approx(52.f));
    document->Close();
}

TEST_CASE("phone Grand stat points: 44 px rows, 40 px buttons 8 apart in the 396 px content, all above the shop "
          "button [ui][phone]")
{
    UI::Tests::RmlLayoutFixture fixture;
    fixture.context->ActivateTheme("mobile", true);
    auto* document = fixture.Load("legacy", "grand_stats");
    Rml::Element* panel = Prepare(document, {"gst_body"});
    // The worst case for the foot: a Dark Lord's five rows, a hint and a long reason, in the lines
    // CGrandStatsWindow leaves them on a phone (PHONE_FOOT_LINES between them, one for the hint), at the smallest
    // dock scale's text size.
    constexpr int footLines = mu::ui::window::CGrandStatsWindow::PHONE_FOOT_LINES;
    const std::string footPx = std::to_string(PhoneTextPx / SmallestDockScale) + "px";
    First(document, ".gst-hint")->SetInnerRML("Wolnych jest tylko 1 250 punktów.");
    First(document, ".gst-hint")->SetProperty("font-size", footPx);
    Repeat(document, ".gst-why", footLines - 1, [&footPx](Rml::Element* why, int) {
        why->SetInnerRML("Grand-Punkte lassen sich nur in einer sicheren Zone und nicht im Kampf ändern.");
        why->SetProperty("font-size", footPx);
    });
    Rml::ElementList names;
    document->QuerySelectorAll(names, ".gst-row .gst-name");
    for (Rml::Element* name : names)
        name->SetInnerRML("Командование");
    fixture.Refresh();

    CHECK(panel->GetBox().GetSize(Rml::BoxArea::Border).x == doctest::Approx(420.f));
    CHECK_FALSE(Shown(First(document, ".gst-head")));
    const Box body = BoxIn(panel, First(document, "#gst_body"));
    CHECK(body.width == doctest::Approx(396.f));

    Rml::ElementList rows;
    document->QuerySelectorAll(rows, ".gst-row");
    int statRows = 0;
    for (Rml::Element* row : rows)
    {
        if (row->IsClassSet("gst-head"))
            continue;
        ++statRows;
        CHECK(BoxIn(panel, row).height == doctest::Approx(44.f));
        Rml::ElementList buttons;
        row->QuerySelectorAll(buttons, ".gst-btn");
        REQUIRE(buttons.size() == 3);
        CHECK(BoxIn(panel, buttons[0]).width == doctest::Approx(48.f));
        CHECK(BoxIn(panel, buttons[1]).width == doctest::Approx(52.f));
        CHECK(BoxIn(panel, buttons[2]).width == doctest::Approx(48.f));
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            const Box button = BoxIn(panel, buttons[i]);
            CHECK(button.height == doctest::Approx(40.f));
            if (i > 0)
            {
                CHECK(button.left - BoxIn(panel, buttons[i - 1]).Right() == doctest::Approx(8.f));
            }
        }
        CHECK(BoxIn(panel, buttons.back()).Right() <= body.Right() + 0.5f);
        // The longest stat name fits its column.
        Rml::Element* name = First(row, ".gst-name");
        CHECK(Rml::ElementUtilities::GetStringWidth(name, "Командование") <= BoxIn(panel, name).width);
    }
    CHECK(statRows == 5);
    Rml::ElementList actions;
    document->QuerySelectorAll(actions, ".gst-btn-action");
    REQUIRE(actions.size() == 2);
    for (Rml::Element* action : actions)
        CHECK(BoxIn(panel, action).height == doctest::Approx(42.f));
    const Box shop = BoxIn(panel, First(document, "#gst_shop"));
    CHECK(shop.Right() <= 420.f - 12.f + 0.5f);
    // The foot's last line ends above the shop button and the exit button's phone hit box (its border box).
    const float footRoom = std::min(shop.top, BoxIn(panel, First(document, "#btn_exit")).top);
    Rml::ElementList whyLines;
    document->QuerySelectorAll(whyLines, ".gst-why");
    REQUIRE(whyLines.size() == static_cast<size_t>(footLines - 1));
    CHECK(BoxIn(panel, First(document, ".gst-hint")).Bottom() <= BoxIn(panel, whyLines.front()).top + 0.5f);
    CHECK(BoxIn(panel, whyLines.back()).Bottom() <= footRoom);

    // Without a hint the reason takes all the lines; they end at the same place.
    First(document, ".gst-hint")->SetProperty("display", "none");
    Rml::Element* extra = whyLines.back()->GetParentNode()->AppendChild(whyLines.back()->Clone());
    fixture.Refresh();
    CHECK(BoxIn(panel, extra).Bottom() <= footRoom);
    document->Close();
    fixture.context->ActivateTheme("mobile", false);
}

TEST_CASE("phone Grand shop: a 34 px class filter, the panes and the icons' target under it [ui][phone]")
{
    UI::Tests::RmlLayoutFixture fixture;
    fixture.context->ActivateTheme("mobile", true);
    auto* document = fixture.Load("legacy", "grand_shop");
    Rml::Element* panel = Prepare(document, {"gs_filters", "gs_sets", "gs_pieces", "gs_note"});
    fixture.Refresh();

    const Box filter = BoxIn(panel, First(document, ".gs-filter"));
    CHECK(filter.height == doctest::Approx(34.f));
    const Box items = BoxIn(panel, First(document, "#gs_items"));
    const Box pieces = BoxIn(panel, First(document, "#gs_pieces"));
    const Box sets = BoxIn(panel, First(document, "#gs_sets"));
    const Box note = BoxIn(panel, First(document, "#gs_note"));
    for (const Box& pane : {items, pieces, sets})
    {
        CHECK(pane.top >= filter.Bottom());
        CHECK(pane.Bottom() <= note.top);
    }
    // C++ crops the icons to #gs_items: it covers the pieces' pane.
    CHECK(items.top == doctest::Approx(pieces.top));
    CHECK(items.height == doctest::Approx(pieces.height));
    document->Close();
    fixture.context->ActivateTheme("mobile", false);
}

TEST_CASE("phone character window: the Grand button with Grand Resets, in the row and clear of the others, never on "
          "PCs [ui][phone]")
{
    UI::Tests::RmlLayoutFixture fixture;
    const std::vector<std::string> rowButtons = {"btn_exit",     "btn_quest",  "btn_pet",
                                                 "btn_advstats", "btn_titles", "btn_grand"};
    for (const bool pet : {true, false})
    {
        CAPTURE(pet);
        fixture.context->ActivateTheme("mobile", true);
        auto* document = fixture.Load("legacy", "character_info");
        Rml::Element* panel = Prepare(document, {});
        panel->SetClass("no-pet", !pet);
        panel->SetClass("grand", true);
        First(document, ".info-btn-grand-text")->SetProperty("font-size", "11px");
        First(document, ".info-btn-grand-text span")->SetInnerRML("Grand");
        fixture.Refresh();

        const float panelWidth = panel->GetBox().GetSize(Rml::BoxArea::Border).x;
        std::vector<Box> shown;
        for (const auto& id : rowButtons)
        {
            Rml::Element* button = First(document, "#" + id);
            if (Shown(button))
                shown.push_back(BoxIn(panel, button, Rml::BoxArea::Content));
        }
        CHECK(shown.size() == (pet ? 6u : 5u));
        std::sort(shown.begin(), shown.end(), [](const Box& a, const Box& b) { return a.left < b.left; });
        for (size_t i = 0; i < shown.size(); ++i)
        {
            CHECK(shown[i].width >= 40.f);
            CHECK(shown[i].height >= 34.f);
            if (i > 0)
            {
                CHECK(shown[i].left >= shown[i - 1].Right());
            }
        }
        CHECK(shown.front().left >= 10.f);
        CHECK(shown.back().Right() <= panelWidth - 10.f);
        // The Grand button is the last one.
        const Box grand = BoxIn(panel, First(document, "#btn_grand"), Rml::BoxArea::Content);
        CHECK(grand.left == doctest::Approx(shown.back().left));
        document->Close();

        // Without Grand Resets the phone row is as before.
        document = fixture.Load("legacy", "character_info");
        panel = Prepare(document, {});
        panel->SetClass("no-pet", !pet);
        fixture.Refresh();
        CHECK_FALSE(Shown(First(document, "#btn_grand")));
        CHECK(BoxIn(panel, First(document, "#btn_quest"), Rml::BoxArea::Content).left == doctest::Approx(73.f));
        document->Close();
    }

    fixture.context->ActivateTheme("mobile", false);
    for (const char* theme : {"legacy", "modern"})
    {
        CAPTURE(theme);
        auto* document = fixture.Load(theme, "character_info");
        Rml::Element* panel = Prepare(document, {});
        panel->SetClass("grand", true);
        fixture.Refresh();
        CHECK_FALSE(Shown(First(document, "#btn_grand")));
        document->Close();
    }
}
