#include "GameLogic/Events/GrandShopClassFilter.h"

namespace GameLogic::GrandShop
{
namespace
{
// The game's base classes (CLASS_TYPE) the filter needs.
constexpr int WizardClass = 0;
constexpr int KnightClass = 1;
constexpr int ElfClass = 2;
constexpr int GladiatorClass = 3;
constexpr int LordClass = 4;
} // namespace

bool Fits(const ClassRequirements& required, ClassFilter filter)
{
    switch (filter)
    {
    case ClassFilter::All:
        return true;
    case ClassFilter::Wizard:
        return required[WizardClass] != 0;
    case ClassFilter::Knight:
        return required[KnightClass] != 0;
    case ClassFilter::Elf:
        return required[ElfClass] != 0;
    case ClassFilter::MagicGladiator:
        return required[GladiatorClass] != 0 || (required[WizardClass] != 0 && required[KnightClass] != 0);
    case ClassFilter::DarkLord:
        return required[LordClass] != 0;
    default:
        return false;
    }
}
} // namespace GameLogic::GrandShop
