#include "PreRTS.h"

#include "GameClient/MainMenuClassic.h"

#include "gamespy/ghttp/ghttp.h"

#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/NameKeyGenerator.h"
#include "Common/UserPreferences.h"
#include "GameClient/CampaignManager.h"
#include "GameClient/Display.h"
#include "GameClient/GameClient.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/Gadget.h"
#include "GameClient/HotKey.h"
#include "GameClient/InGameUI.h"
#include "GameClient/MapUtil.h"
#include "GameClient/ExtendedMessageBox.h"
#include "GameClient/MessageBox.h"
#include "GameClient/Mouse.h"
#include "GameClient/Shell.h"
#include "GameClient/ShellHooks.h"
#include "GameClient/WindowLayout.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/ScriptEngine.h"
#include "GameNetwork/DownloadManager.h"
#include "GameNetwork/GameSpy/MainMenuUtils.h"
#include "GameNetwork/GameSpy/PeerDefs.h"
#include "GameNetwork/GameSpy/PeerThread.h"
#include "GameNetwork/GameSpyOverlay.h"

#include "GameClient/CDCheck.h"

void DownloadMenuUpdate(WindowLayout *layout, void *userData);

namespace MainMenuClassicState
{
enum
{
	DROPDOWN_NONE = 0,
	DROPDOWN_SINGLE,
	DROPDOWN_MULTIPLAYER,
	DROPDOWN_MAIN,
	DROPDOWN_LOADREPLAY,
	DROPDOWN_DIFFICULTY,
	DROPDOWN_COUNT
};

enum
{
	SHOW_NONE = 0,
	SHOW_TRAINING,
	SHOW_USA,
	SHOW_GLA,
	SHOW_CHINA
};

static Bool raiseMessageBoxes = TRUE;
static Bool campaignSelected = FALSE;
static Bool buttonPushed = FALSE;
static Bool isShuttingDown = FALSE;
static Bool startGame = FALSE;
static Bool launchChallengeMenu = FALSE;
static Bool notShown = TRUE;
static Bool justEntered = FALSE;
static Bool FirstTimeRunningTheGame = TRUE;
static Bool dontAllowTransitions = FALSE;
static Int initialGadgetDelay = 210;
static Int showSide = SHOW_NONE;

static NameKeyType mainMenuID = NAMEKEY_INVALID;
static NameKeyType skirmishID = NAMEKEY_INVALID;
static NameKeyType onlineID = NAMEKEY_INVALID;
static NameKeyType networkID = NAMEKEY_INVALID;
static NameKeyType optionsID = NAMEKEY_INVALID;
static NameKeyType exitID = NAMEKEY_INVALID;
static NameKeyType worldBuilderID = NAMEKEY_INVALID;
static NameKeyType getUpdateID = NAMEKEY_INVALID;
static NameKeyType buttonChallengeID = NAMEKEY_INVALID;
static NameKeyType buttonUSAID = NAMEKEY_INVALID;
static NameKeyType buttonGLAID = NAMEKEY_INVALID;
static NameKeyType buttonChinaID = NAMEKEY_INVALID;
static NameKeyType buttonSinglePlayerID = NAMEKEY_INVALID;
static NameKeyType buttonMultiPlayerID = NAMEKEY_INVALID;
static NameKeyType buttonMultiBackID = NAMEKEY_INVALID;
static NameKeyType buttonSingleBackID = NAMEKEY_INVALID;
static NameKeyType buttonLoadReplayBackID = NAMEKEY_INVALID;
static NameKeyType buttonReplayID = NAMEKEY_INVALID;
static NameKeyType buttonLoadReplayID = NAMEKEY_INVALID;
static NameKeyType buttonLoadID = NAMEKEY_INVALID;
static NameKeyType buttonCreditsID = NAMEKEY_INVALID;
static NameKeyType buttonEasyID = NAMEKEY_INVALID;
static NameKeyType buttonMediumID = NAMEKEY_INVALID;
static NameKeyType buttonHardID = NAMEKEY_INVALID;
static NameKeyType buttonDiffBackID = NAMEKEY_INVALID;

static GameWindow *parentMainMenu = NULL;
static GameWindow *buttonSkirmish = NULL;
static GameWindow *buttonCredits = NULL;
static GameWindow *buttonReplay = NULL;
static GameWindow *buttonLoad = NULL;
static GameWindow *buttonLoadReplay = NULL;
static GameWindow *buttonChallenge = NULL;
static GameWindow *buttonUSA = NULL;
static GameWindow *buttonGLA = NULL;
static GameWindow *buttonChina = NULL;
static GameWindow *buttonOnline = NULL;
static GameWindow *buttonNetwork = NULL;
static GameWindow *buttonExit = NULL;
static GameWindow *buttonOptions = NULL;
static GameWindow *buttonWorldBuilder = NULL;
static GameWindow *getUpdate = NULL;

static GameWindow *dropDownWindows[DROPDOWN_COUNT];

static void shutdownComplete(WindowLayout *layout)
{
	isShuttingDown = FALSE;
	layout->hide(TRUE);
	TheShell->shutdownComplete(layout);
}

static void quitCallback(void)
{
	buttonPushed = TRUE;
	TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_EXIT_SELECTED]);
	TheShell->pop();
	TheGameEngine->setQuitting(TRUE);
	if (TheGameLogic->isInGame())
		TheMessageStream->appendMessage(GameMessage::MSG_CLEAR_GAME_DATA);
}

static void setupGameStart(AsciiString mapName, GameDifficulty diff)
{
	TheCampaignManager->setGameDifficulty(diff);
	if (launchChallengeMenu)
	{
		campaignSelected = TRUE;
		TheShell->push(AsciiString("Menus/ChallengeMenu.wnd"));
		TheTransitionHandler->reverse("MainMenuDifficultyMenuTraining");
		return;
	}
	startGame = TRUE;
	TheWritableGlobalData->m_pendingFile = mapName;
	TheShell->reverseAnimatewindow();
	TheTransitionHandler->setGroup("FadeWholeScreen");
}

static MessageBoxReturnType cancelStartBecauseOfNoCD(void *) { return MB_RETURN_CLOSE; }
static MessageBoxReturnType checkCDCallback(void *userData)
{
	if (!IsFirstCDPresent())
		return MB_RETURN_KEEPOPEN;
	OptionPreferences pref;
	pref.setCampaignDifficulty((GameDifficulty)(Int)(intptr_t)userData);
	pref.write();
	TheScriptEngine->setGlobalDifficulty((GameDifficulty)(Int)(intptr_t)userData);
	buttonPushed = FALSE;
	setupGameStart(TheCampaignManager->getCurrentMap(), (GameDifficulty)(Int)(intptr_t)userData);
	return MB_RETURN_CLOSE;
}

static void checkCDBeforeCampaign(GameDifficulty diff)
{
	if (!IsFirstCDPresent())
	{
		ExMessageBoxOkCancel(TheGameText->fetch("GUI:InsertCDPrompt"), TheGameText->fetch("GUI:InsertCDMessage"),
			(void *)diff, checkCDCallback, cancelStartBecauseOfNoCD);
	}
	else
	{
		checkCDCallback((void *)diff);
	}
}

static void doGameStart(void)
{
	startGame = FALSE;
	if (TheGameLogic->isInGame())
		TheGameLogic->clearGameData();
	GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_NEW_GAME);
	msg->appendIntegerArgument(GAME_SINGLE_PLAYER);
	msg->appendIntegerArgument(TheCampaignManager->getGameDifficulty());
	msg->appendIntegerArgument(TheCampaignManager->getRankPoints());
	GameEngine_appendNewGameRates(msg, TheGlobalData->m_missionGameSpeedPercent);
	InitRandom(0);
	isShuttingDown = TRUE;
}

static void initialHide(void)
{
	GameWindow *win = NULL;
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionGLA"));
	if (win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionChina"));
	if (win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionUS"));
	if (win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinGrowMarker"));
	if (win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionTraining"));
	if (win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionTrainingSmall"));
	if (win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionTrainingMedium"));
	if (win)
		win->winHide(TRUE);

	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionSkirmish"));
	if (win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionSkirmishSmall"));
	if (win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionSkirmishMedium"));
	if (win)
		win->winHide(TRUE);

	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionUS"));
	if (win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionUSSmall"));
	if (win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionUSMedium"));
	if (win)
		win->winHide(TRUE);

	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionGLA"));
	if (win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionGLASmall"));
	if (win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionGLAMedium"));
	if (win)
		win->winHide(TRUE);

	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionChina"));
	if (win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionChinaSmall"));
	if (win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionChinaMedium"));
	if (win)
		win->winHide(TRUE);
}

static void showSelectiveButtons(Int show)
{
	GameWindow *win;
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonUSARecentSave")));
	if (win)
		win->winHide(!(show == SHOW_USA));
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonUSALoadGame")));
	if (win)
		win->winHide(!(show == SHOW_USA));
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonGLARecentSave")));
	if (win)
		win->winHide(!(show == SHOW_GLA));
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonGLALoadGame")));
	if (win)
		win->winHide(!(show == SHOW_GLA));
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonChinaRecentSave")));
	if (win)
		win->winHide(!(show == SHOW_CHINA));
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonChinaLoadGame")));
	if (win)
		win->winHide(!(show == SHOW_CHINA));
}

static void diffReverseSide(void)
{
	switch (showSide)
	{
	case SHOW_TRAINING:
		TheTransitionHandler->reverse("MainMenuDifficultyMenuTrainingBack");
		TheTransitionHandler->setGroup("MainMenuSinglePlayerTrainingMenuFromDiff");
		break;
	case SHOW_USA:
		TheTransitionHandler->reverse("MainMenuDifficultyMenuUSBack");
		TheTransitionHandler->setGroup("MainMenuSinglePlayerUSAMenuFromDiff");
		break;
	case SHOW_GLA:
		TheTransitionHandler->reverse("MainMenuDifficultyMenuGLABack");
		TheTransitionHandler->setGroup("MainMenuSinglePlayerGLAMenuFromDiff");
		break;
	case SHOW_CHINA:
		TheTransitionHandler->reverse("MainMenuDifficultyMenuChinaBack");
		TheTransitionHandler->setGroup("MainMenuSinglePlayerChinaMenuFromDiff");
		break;
	}
}
} // namespace MainMenuClassicState

using namespace MainMenuClassicState;

void MainMenuClassicInit(WindowLayout *layout, void *)
{
	TheWritableGlobalData->m_breakTheMovie = FALSE;
	TheShell->showShellMap(TRUE);
	TheMouse->setVisibility(TRUE);
	buttonPushed = FALSE;
	isShuttingDown = FALSE;
	startGame = FALSE;
	campaignSelected = FALSE;
	launchChallengeMenu = FALSE;
	dontAllowTransitions = FALSE;
	notShown = TRUE;
	justEntered = FALSE;
	for (Int i = 0; i < DROPDOWN_COUNT; ++i)
		dropDownWindows[i] = NULL;

	mainMenuID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:MainMenuParent"));
	skirmishID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonSkirmish"));
	onlineID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonOnline"));
	networkID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonNetwork"));
	optionsID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonOptions"));
	exitID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonExit"));
	worldBuilderID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonWorldBuilder"));
	getUpdateID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonGetUpdate"));
	buttonChallengeID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonChallenge"));
	buttonUSAID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonUSA"));
	buttonGLAID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonGLA"));
	buttonChinaID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonChina"));
	buttonSinglePlayerID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonSinglePlayer"));
	buttonMultiPlayerID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonMultiplayer"));
	buttonMultiBackID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonMultiBack"));
	buttonSingleBackID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonSingleBack"));
	buttonLoadReplayBackID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonLoadReplayBack"));
	buttonReplayID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonReplay"));
	buttonLoadReplayID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonLoadReplay"));
	buttonLoadID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonLoadGame"));
	buttonCreditsID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonCredits"));
	buttonEasyID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonEasy"));
	buttonMediumID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonMedium"));
	buttonHardID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonHard"));
	buttonDiffBackID = TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:ButtonDiffBack"));

	parentMainMenu = TheWindowManager->winGetWindowFromId(NULL, mainMenuID);
	buttonSkirmish = TheWindowManager->winGetWindowFromId(parentMainMenu, skirmishID);
	buttonOnline = TheWindowManager->winGetWindowFromId(parentMainMenu, onlineID);
	buttonNetwork = TheWindowManager->winGetWindowFromId(parentMainMenu, networkID);
	buttonOptions = TheWindowManager->winGetWindowFromId(parentMainMenu, optionsID);
	buttonExit = TheWindowManager->winGetWindowFromId(parentMainMenu, exitID);
	buttonWorldBuilder = TheWindowManager->winGetWindowFromId(parentMainMenu, worldBuilderID);
	buttonReplay = TheWindowManager->winGetWindowFromId(parentMainMenu, buttonReplayID);
	buttonLoadReplay = TheWindowManager->winGetWindowFromId(parentMainMenu, buttonLoadReplayID);
	buttonLoad = TheWindowManager->winGetWindowFromId(parentMainMenu, buttonLoadID);
	buttonCredits = TheWindowManager->winGetWindowFromId(parentMainMenu, buttonCreditsID);
	buttonChallenge = TheWindowManager->winGetWindowFromId(parentMainMenu, buttonChallengeID);
	buttonUSA = TheWindowManager->winGetWindowFromId(parentMainMenu, buttonUSAID);
	buttonGLA = TheWindowManager->winGetWindowFromId(parentMainMenu, buttonGLAID);
	buttonChina = TheWindowManager->winGetWindowFromId(parentMainMenu, buttonChinaID);
	getUpdate = TheWindowManager->winGetWindowFromId(parentMainMenu, getUpdateID);

	dropDownWindows[DROPDOWN_SINGLE] = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:MapBorder")));
	dropDownWindows[DROPDOWN_MULTIPLAYER] = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:MapBorder1")));
	dropDownWindows[DROPDOWN_MAIN] = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:MapBorder2")));
	dropDownWindows[DROPDOWN_LOADREPLAY] = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:MapBorder3")));
	dropDownWindows[DROPDOWN_DIFFICULTY] = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey(AsciiString("MainMenu.wnd:MapBorder4")));
	for (Int i = 1; i < DROPDOWN_COUNT; ++i)
		if (dropDownWindows[i] != NULL)
			dropDownWindows[i]->winHide(TRUE);

	initialHide();
	showSelectiveButtons(SHOW_NONE);

	layout->hide(FALSE);
	if (TheGameSpyPeerMessageQueue && !TheGameSpyPeerMessageQueue->isConnected())
		TearDownGameSpy();
	if (TheMapCache)
		TheMapCache->updateCache();

	TheShell->loadScheme("MainMenu");
	raiseMessageBoxes = TRUE;
	if (FirstTimeRunningTheGame)
	{
		TheMouse->setVisibility(FALSE);
		TheTransitionHandler->reverse("FadeWholeScreen");
		FirstTimeRunningTheGame = FALSE;
	}
	else
	{
		justEntered = TRUE;
		initialGadgetDelay = 2;
	}
	layout->bringForward();
	TheWindowManager->winSetFocus(parentMainMenu);
}

void MainMenuClassicShutdown(WindowLayout *layout, void *userData)
{
	if (!startGame)
		isShuttingDown = TRUE;
	CancelPatchCheckCallback();
	Bool popImmediate = *(Bool *)userData;
	if (popImmediate)
	{
		shutdownComplete(layout);
		return;
	}
	if (!startGame)
		TheShell->reverseAnimatewindow();
}

void MainMenuClassicUpdate(WindowLayout *layout, void *userData)
{
	if (TheGameLogic->isInGame() && !TheGameLogic->isInShellGame())
		return;
	if (TheDownloadManager && !TheDownloadManager->isDone())
	{
		TheDownloadManager->update();
		DownloadMenuUpdate(layout, userData);
	}
	if (justEntered)
	{
		if (initialGadgetDelay == 1)
		{
			TheTransitionHandler->setGroup("MainMenuDefaultMenuLogoFade");
			TheWindowManager->winSetFocus(parentMainMenu);
			initialGadgetDelay = 2;
			justEntered = FALSE;
		}
		else
			initialGadgetDelay--;
	}
	if (dontAllowTransitions && TheTransitionHandler->isFinished())
		dontAllowTransitions = FALSE;
	if (raiseMessageBoxes)
	{
		RaiseGSMessageBox();
		raiseMessageBoxes = FALSE;
	}
	HTTPThinkWrapper();
	GameSpyUpdateOverlays();
	if (startGame && TheShell->isAnimFinished() && TheTransitionHandler->isFinished())
		doGameStart();
	if (isShuttingDown && TheShell->isAnimFinished() && TheTransitionHandler->isFinished())
		shutdownComplete(layout);
}

WindowMsgHandledType MainMenuClassicInput(GameWindow *, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2)
{
	if (!notShown)
		return MSG_IGNORED;
	if (msg == GWM_CHAR)
	{
		initialGadgetDelay = 1;
		if (dropDownWindows[DROPDOWN_MAIN] != NULL)
			dropDownWindows[DROPDOWN_MAIN]->winHide(FALSE);
		TheTransitionHandler->setGroup("MainMenuFade", TRUE);
		TheTransitionHandler->setGroup("MainMenuDefaultMenu");
		TheMouse->setVisibility(TRUE);
		notShown = FALSE;
		return MSG_HANDLED;
	}
	if (msg == GWM_MOUSE_POS)
	{
		const Int x = mData1 & 0xFFFF;
		const Int y = mData1 >> 16;
		static Int lastX = x, lastY = y;
		if (abs(x - lastX) > 20 || abs(y - lastY) > 20)
		{
			lastX = x;
			lastY = y;
			initialGadgetDelay = 1;
			if (dropDownWindows[DROPDOWN_MAIN] != NULL)
				dropDownWindows[DROPDOWN_MAIN]->winHide(FALSE);
			TheTransitionHandler->setGroup("MainMenuFade", TRUE);
			TheTransitionHandler->setGroup("MainMenuDefaultMenu");
			TheMouse->setVisibility(TRUE);
			notShown = FALSE;
			return MSG_HANDLED;
		}
	}
	return MSG_IGNORED;
}

WindowMsgHandledType MainMenuClassicSystem(GameWindow *, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2)
{
	switch (msg)
	{
	case GWM_CREATE:
		ghttpStartup();
		return MSG_HANDLED;
	case GWM_DESTROY:
		ghttpCleanup();
		TearDownGameSpy();
		StopAsyncDNSCheck();
		return MSG_HANDLED;
	case GWM_INPUT_FOCUS:
		if (mData1 == TRUE)
			*(Bool *)mData2 = TRUE;
		return MSG_HANDLED;
	case GBM_SELECTED:
		break;
	default:
		return MSG_IGNORED;
	}

	GameWindow *control = (GameWindow *)mData1;
	if (buttonPushed || control == NULL)
		return MSG_HANDLED;
	const Int controlID = control->winGetWindowId();
	if (controlID == buttonSinglePlayerID)
	{
		dontAllowTransitions = TRUE;
		buttonPushed = FALSE;
		if (dropDownWindows[DROPDOWN_SINGLE] != NULL) dropDownWindows[DROPDOWN_SINGLE]->winHide(FALSE);
		TheTransitionHandler->remove("MainMenuDefaultMenu");
		TheTransitionHandler->reverse("MainMenuDefaultMenuBack");
		TheTransitionHandler->setGroup("MainMenuSinglePlayerMenu");
	}
	else if (controlID == buttonSingleBackID)
	{
		if (!campaignSelected && !dontAllowTransitions)
		{
			showSelectiveButtons(SHOW_NONE);
			buttonPushed = FALSE;
			if (dropDownWindows[DROPDOWN_MAIN] != NULL) dropDownWindows[DROPDOWN_MAIN]->winHide(FALSE);
			TheTransitionHandler->remove("MainMenuSinglePlayerMenu");
			TheTransitionHandler->reverse("MainMenuSinglePlayerMenuBack");
			TheTransitionHandler->setGroup("MainMenuDefaultMenu");
			dontAllowTransitions = TRUE;
		}
	}
	else if (controlID == buttonMultiPlayerID)
	{
		dontAllowTransitions = TRUE;
		if (dropDownWindows[DROPDOWN_MULTIPLAYER] != NULL) dropDownWindows[DROPDOWN_MULTIPLAYER]->winHide(FALSE);
		TheTransitionHandler->remove("MainMenuDefaultMenu");
		TheTransitionHandler->reverse("MainMenuDefaultMenuBack");
		TheTransitionHandler->setGroup("MainMenuMultiPlayerMenu");
	}
	else if (controlID == buttonMultiBackID)
	{
		dontAllowTransitions = TRUE;
		if (dropDownWindows[DROPDOWN_MAIN] != NULL) dropDownWindows[DROPDOWN_MAIN]->winHide(FALSE);
		TheTransitionHandler->remove("MainMenuMultiPlayerMenu");
		TheTransitionHandler->reverse("MainMenuMultiPlayerMenuReverse");
		TheTransitionHandler->setGroup("MainMenuDefaultMenu");
	}
	else if (controlID == buttonLoadReplayID)
	{
		dontAllowTransitions = TRUE;
		if (dropDownWindows[DROPDOWN_LOADREPLAY] != NULL) dropDownWindows[DROPDOWN_LOADREPLAY]->winHide(FALSE);
		TheTransitionHandler->remove("MainMenuDefaultMenu");
		TheTransitionHandler->reverse("MainMenuDefaultMenuBack");
		TheTransitionHandler->setGroup("MainMenuLoadReplayMenu");
	}
	else if (controlID == buttonLoadReplayBackID)
	{
		dontAllowTransitions = TRUE;
		if (dropDownWindows[DROPDOWN_MAIN] != NULL) dropDownWindows[DROPDOWN_MAIN]->winHide(FALSE);
		TheTransitionHandler->remove("MainMenuLoadReplayMenu");
		TheTransitionHandler->reverse("MainMenuLoadReplayMenuBack");
		TheTransitionHandler->setGroup("MainMenuDefaultMenu");
	}
	else if (controlID == buttonLoadID)
	{
		dontAllowTransitions = TRUE;
		buttonPushed = TRUE;
		TheTransitionHandler->reverse("MainMenuLoadReplayMenuBackTransition");
		TheShell->push(AsciiString("Menus/SaveLoad.wnd"));
	}
	else if (controlID == buttonReplayID)
	{
		dontAllowTransitions = TRUE;
		buttonPushed = TRUE;
		TheTransitionHandler->reverse("MainMenuLoadReplayMenuBackTransition");
		TheShell->push(AsciiString("Menus/ReplayMenu.wnd"));
	}
	else if (controlID == skirmishID)
	{
		extern Bool skirmishDirectStrike;
		extern Bool skirmishApocalypse;
		skirmishDirectStrike = FALSE;
		skirmishApocalypse = FALSE;
		buttonPushed = TRUE;
		campaignSelected = TRUE;
		TheTransitionHandler->reverse("MainMenuSinglePlayerMenuBackSkirmish");
		TheShell->push(AsciiString("Menus/SkirmishGameOptionsMenu.wnd"));
		TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_SKIRMISH_SELECTED]);
	}
	else if (controlID == networkID)
	{
		dontAllowTransitions = TRUE;
		buttonPushed = TRUE;
		TheTransitionHandler->reverse("MainMenuMultiPlayerMenuTransitionToNext");
		TheShell->push(AsciiString("Menus/LanLobbyMenu.wnd"));
		TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_NETWORK_SELECTED]);
	}
	else if (controlID == onlineID)
	{
		dontAllowTransitions = TRUE;
		buttonPushed = TRUE;
		TheTransitionHandler->reverse("MainMenuMultiPlayerMenuTransitionToNext");
		StartPatchCheck();
	}
	else if (controlID == optionsID)
	{
		TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_OPTIONS_SELECTED]);
		WindowLayout *optLayout = TheShell->getOptionsLayout(TRUE);
		if (optLayout != NULL)
		{
			optLayout->runInit();
			optLayout->hide(FALSE);
			optLayout->bringForward();
		}
	}
	else if (controlID == buttonCreditsID)
	{
		dontAllowTransitions = TRUE;
		buttonPushed = TRUE;
		TheTransitionHandler->reverse("MainMenuDefaultMenu");
		TheShell->push("Menus/CreditsMenu.wnd");
	}
	else if (controlID == buttonChallengeID || controlID == buttonUSAID || controlID == buttonGLAID || controlID == buttonChinaID)
	{
		if (!campaignSelected && !dontAllowTransitions)
		{
			campaignSelected = TRUE;
			if (controlID == buttonChallengeID)
			{
				showSide = SHOW_TRAINING;
				launchChallengeMenu = TRUE;
				TheTransitionHandler->setGroup("MainMenuDifficultyMenuTraining");
			}
			else
			{
				if (controlID == buttonUSAID) { TheCampaignManager->setCampaign("USA"); showSide = SHOW_USA; showSelectiveButtons(showSide); TheTransitionHandler->setGroup("MainMenuDifficultyMenuUS"); }
				if (controlID == buttonGLAID) { TheCampaignManager->setCampaign("GLA"); showSide = SHOW_GLA; showSelectiveButtons(showSide); TheTransitionHandler->setGroup("MainMenuDifficultyMenuGLA"); }
				if (controlID == buttonChinaID) { TheCampaignManager->setCampaign("China"); showSide = SHOW_CHINA; showSelectiveButtons(showSide); TheTransitionHandler->setGroup("MainMenuDifficultyMenuChina"); }
			}
		}
	}
	else if (controlID == buttonEasyID)
	{
		checkCDBeforeCampaign(DIFFICULTY_EASY);
	}
	else if (controlID == buttonMediumID)
	{
		checkCDBeforeCampaign(DIFFICULTY_NORMAL);
	}
	else if (controlID == buttonHardID)
	{
		checkCDBeforeCampaign(DIFFICULTY_HARD);
	}
	else if (controlID == buttonDiffBackID)
	{
		TheCampaignManager->setCampaign(AsciiString::TheEmptyString);
		diffReverseSide();
		showSelectiveButtons(SHOW_NONE);
		campaignSelected = FALSE;
	}
	else if (controlID == worldBuilderID && buttonWorldBuilder != NULL)
	{
#if defined(_DEBUG)
		if (_spawnl(_P_NOWAIT, "WorldBuilderD.exe", "WorldBuilderD.exe", NULL) < 0)
			MessageBoxOk(TheGameText->fetch("GUI:WorldBuilder"), TheGameText->fetch("GUI:WorldBuilderLoadFailed"), NULL);
#elif defined(_INTERNAL)
		if (_spawnl(_P_NOWAIT, "WorldBuilderI.exe", "WorldBuilderI.exe", NULL) < 0)
			MessageBoxOk(TheGameText->fetch("GUI:WorldBuilder"), TheGameText->fetch("GUI:WorldBuilderLoadFailed"), NULL);
#else
		if (_spawnl(_P_NOWAIT, "WorldBuilder.exe", "WorldBuilder.exe", NULL) < 0)
			MessageBoxOk(TheGameText->fetch("GUI:WorldBuilder"), TheGameText->fetch("GUI:WorldBuilderLoadFailed"), NULL);
#endif
	}
	else if (controlID == getUpdateID && getUpdate != NULL)
	{
		StartDownloadingPatches();
	}
	else if (controlID == exitID && buttonExit != NULL)
	{
		if (TheGlobalData->m_windowed)
		{
			quitCallback();
		}
		else
		{
			QuitMessageBoxYesNo(TheGameText->fetch("GUI:QuitPopupTitle"), TheGameText->fetch("GUI:QuitPopupMessage"), quitCallback, NULL);
		}
	}
	return MSG_HANDLED;
}
