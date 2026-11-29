#pragma once

// The kind of potion bound to a touch potion button (Q, W, E, R): the button is tinted by it in the phone
// view (touch_controls.rcss), so the button says what it holds without its key letter.

namespace UI::Mobile
{
// The values are the model fields potion_q_kind .. potion_r_kind in touch_controls.rml.
enum class PotionKind : int
{
    None = 0,
    Heal = 1,
    Mana = 2,
    Shield = 3,
    Complex = 4,
    // Something else bound to the button (an antidote, an elixir...): no tint.
    Other = 5,
};

// The kind from what the item type was found to be (GameLogic::Items::Is...PotionType); `bound` is
// false for an empty button. A complex potion heals and restores shield at once, so it wins over the
// single kinds; shield wins over healing and mana.
constexpr PotionKind ClassifyPotion(bool bound, bool heal, bool mana, bool shield, bool complex)
{
    if (!bound)
        return PotionKind::None;
    if (complex)
        return PotionKind::Complex;
    if (shield)
        return PotionKind::Shield;
    if (heal)
        return PotionKind::Heal;
    if (mana)
        return PotionKind::Mana;
    return PotionKind::Other;
}

// Round 34: the phone HUD shows the spare potion buttons E and R (above Q and W) only while their hotkey
// holds an item (`count`, what the bag has of the bound kind), so an empty one takes no room: a bound one
// run out hides too, where Q and W stay, dimmed.
constexpr bool ShowsSparePotion(PotionKind kind, int count)
{
    return kind != PotionKind::None && count > 0;
}

// How far above Q's and W's bottom the spare row E and R stands, in finger units (touch_controls.rcss,
// mobile-hud, #tc_potion_e.spare): a button (48) and the room for Q's count under E, 18 units at 100 %
// and above (the count's 2 + 14 and 2 clear), 100 / percent times that below 100 %, where the labels keep
// their size on the screen (body.size-60 .. size-90).
constexpr float SpareRowLiftUnits(int percent)
{
    const float labelScale = percent > 0 && percent < 100 ? 100.f / static_cast<float>(percent) : 1.f;
    return 48.f + 18.f * labelScale;
}

// Whether the spare row fits above Q and W, under the hero frame (window pixels): Q's top less the lift
// (one unit is `unitPx`) less `clearPx` stays below the hero frame's bottom. Else E and R stand beside Q
// and W, right of them on the same row ("beside"): at the larger Button sizes Q and W already reach up to
// the hero frame.
constexpr bool SpareRowFitsAbove(float heroBottom, float potionsTop, float unitPx, int percent, float clearPx)
{
    return potionsTop - SpareRowLiftUnits(percent) * unitPx - clearPx >= heroBottom;
}
} // namespace UI::Mobile
