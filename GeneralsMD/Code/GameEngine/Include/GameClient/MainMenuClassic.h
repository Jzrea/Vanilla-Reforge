#pragma once

#include "GameClient/GameWindow.h"

void MainMenuClassicInit(WindowLayout *layout, void *userData);
void MainMenuClassicShutdown(WindowLayout *layout, void *userData);
void MainMenuClassicUpdate(WindowLayout *layout, void *userData);
WindowMsgHandledType MainMenuClassicInput(GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2);
WindowMsgHandledType MainMenuClassicSystem(GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2);