#include "stdafx.h"
#include "GameLogic/Character/GrandStatsWindowLink.h"

#include "GameLogic/Events/EndlessTowerLines.h"
#include "Network/Server/HiddenChatLines.h"

namespace GameLogic::GrandStatsWindow
{
// The tower's chat command helpers serve this window too.
using GameLogic::EndlessTower::CanSendCommand;
using GameLogic::EndlessTower::SendCommand;

namespace
{
constexpr std::wstring_view ShowCommand = L"/grstats";
} // namespace

State& Window()
{
    static State state;
    return state;
}

void SendApply(const StatValues& add)
{
    auto& state = Window();
    const auto now = State::Clock::now();
    if (state.IsBusy(now) || !state.HasInfo() || !CanSendCommand())
        return;

    const std::wstring command = ApplyCommand(add, state.GetInfo().canCommand);
    if (command.empty())
        return;

    state.Sent(now);
    SendCommand(command);
}

void SendReset()
{
    auto& state = Window();
    const auto now = State::Clock::now();
    if (state.IsBusy(now) || !CanSendCommand())
        return;

    state.Sent(now);
    SendCommand(std::wstring(ResetCommand));
}

void OpenShop()
{
    if (CanSendCommand())
        SendCommand(std::wstring(ShopCommand));
}

void OpenWindow()
{
    if (CanSendCommand())
        SendCommand(std::wstring(ShowCommand));
}

bool RefreshWindow()
{
    if (!CanSendCommand())
        return false;
    SendCommand(std::wstring(RefreshCommand));
    return true;
}

namespace
{
// The window's lines stay out of the chat (Network/Server/HiddenChatLines.h).
[[maybe_unused]] const bool Registered = Network::HiddenChatLines::Register({
    .name = L"GrandStatsWindow",
    .prefixes = {InfoPrefix, AnswerPrefix},
    .take = [](const std::wstring& text) { return Window().Take(text); },
    // "/grstats" answers a client with the window with "#GRW|1|...", which opens it.
    .takeOpenRequest = [] { return Window().TakeOpenRequest(); },
    .window = mu::ui::window::INTERFACE_GRAND_STATS,
    .enteredWorld = [] { Window().Reset(); },
});
} // namespace
} // namespace GameLogic::GrandStatsWindow
