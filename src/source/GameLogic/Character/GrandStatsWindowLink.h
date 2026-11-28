#pragma once

#include "GameLogic/Character/GrandStatsWindowState.h"

// The Grand stat points window's link to the server (GrandStatsWindowState.h has the lines): the one state, kept out of
// the chat and opened by the server's "#GRW|1|..." (Network/Server/HiddenChatLines.h), and the window's commands, sent
// as chat lines like typed commands.
namespace GameLogic::GrandStatsWindow
{
State& Window();

// "/grstats win str 100 agi 50 ..." for the stats to add; nothing while an answer is awaited or nothing is added.
void SendApply(const StatValues& add);

// "/grstats win reset"; nothing while an answer is awaited.
void SendReset();

// "/grshop": the server opens the Grand Reset shop.
void OpenShop();

// "/grstats": a client with the window gets "#GRW|1|..." and the window opens.
void OpenWindow();

// "/grstats win" for an open window (SafeZoneWatch): the fresh "#GRW|0|..." updates it and never opens it. False when
// it could not go out.
bool RefreshWindow();
} // namespace GameLogic::GrandStatsWindow
