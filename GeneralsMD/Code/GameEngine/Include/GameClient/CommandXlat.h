/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/
// Modified 2025-2026 by Olcay Seygan for Zero Hour Reforged; see the git history.
// Modified 2026 by İlyas Akın for the macOS/Linux port; see NOTICE.md and the git history.

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// FILE: CommandXlat.h ///////////////////////////////////////////////////////////
// Author: Steven Johnson, Dec 2001

#pragma once

#ifndef _H_CommandXlat
#define _H_CommandXlat

#include "GameClient/InGameUI.h"
#include "Common/GameType.h"

enum GUICommandType : Int;

//-----------------------------------------------------------------------------
class CommandTranslator : public GameMessageTranslator
{
public:

	CommandTranslator();
	~CommandTranslator();

	enum CommandEvaluateType { DO_COMMAND, DO_HINT, EVALUATE_ONLY };


	GameMessage::Type evaluateForceAttack( Drawable *draw, const Coord3D *pos, CommandEvaluateType type );
	GameMessage::Type evaluateContextCommand( Drawable *draw, const Coord3D *pos, CommandEvaluateType type );

private:

	Int m_objective;
	Bool m_teamExists;				///< is there a currently selected "team"?

	// these are for determining if a drag occurred or it wasjust a sloppy click
	ICoord2D m_mouseRightDragAnchor;		// the location of a possible mouse drag start
	ICoord2D m_mouseRightDragLift;			// the location of a possible mouse drag end
	UnsignedInt m_mouseRightDown;	// when the mouse down happened
	UnsignedInt m_mouseRightUp;		// when the mouse up happened
	// No camera term here on purpose: a right click issued while the map is edge-scrolling is
	// still an order, and weighing the camera's travel turned those into drags and lost them.
	// The deselect path in SelectionXlat does weigh it, which is where it belongs.

	// latched the moment the button goes down: whether this drag is drawing a formation line.
	// Latched rather than asked again, so a selection that changes mid-drag cannot abandon a line
	// the player is already dragging.  With attack move or guard armed only the left button draws
	// one, otherwise only the right, and the anchor is wherever the drawing button went down.
	Bool m_formationDragArmed;
	Bool m_formationDragForceLine;		///< latched with it: the line was begun under the Force Attack hold and shift
	Bool m_formationDragRight;				///< latched with it: the right button draws this line, so its release finishes it
	ICoord2D m_formationDragAnchor;

	Bool m_formationFacingDragArmed;	///< latched press: timed facing drag on the order button, not a spread line
	Bool m_formationFacingDragRight;	///< which button finishes the facing drag
	ICoord2D m_facingDragAnchor;

	Bool m_combatDropParachuteFacingDragArmed;	///< left press while Alt Combat Drop is pending
	ICoord2D m_combatDropParachuteFacingDragAnchor;

	Bool m_flightPathAimArmed;								///< left press while an aircraft support power is pending
	ICoord2D m_flightPathAimAnchor;

	// Timed move gesture on the order-drag button: early drag pans; hold 0.2s then facing drag.
	Bool m_moveGestureArmed;
	Bool m_moveGestureRight;
	ICoord2D m_moveGestureAnchor;
	UnsignedInt m_moveGestureDownTime;	///< Clock_Milliseconds() at press (1 ms wall)
	Bool m_moveGesturePanLatched;
	Bool m_moveGestureFacingReady;

	void armFormationDrag( const ICoord2D& press, Bool rightButton );
	void armMoveGesture( const ICoord2D& press, Bool rightButton );
	void clearMoveGesture( void );
	void updateMoveGesture( const ICoord2D& here );
	void handleMoveGestureRelease( const ICoord2D& lift );
	void updateFormationFacingDragPosition( const ICoord2D& here );
	void finishFormationDrag( const ICoord2D& lift );
	void finishFormationFacingDrag( const ICoord2D& lift );
	void updateCombatDropParachuteFacingDragPosition( const ICoord2D& here );
	void finishCombatDropParachuteFacingDrag( const ICoord2D& lift );
	void cancelCombatDropParachuteTargeting( void );
	void updateFlightPathAimPosition( const ICoord2D& here );
	void finishFlightPathAim( const ICoord2D& lift );
	void cancelFlightPathAim( void );

	GameMessage::Type createMoveToLocationMessage( Drawable *draw, const Coord3D *dest, CommandEvaluateType commandType );
	GameMessage::Type createAttackMessage( Drawable *draw, Drawable *other, CommandEvaluateType commandType );
	GameMessage::Type createEnterMessage( Drawable *enter, CommandEvaluateType commandType );
	GameMessage::Type issueMoveToLocationCommand( const Coord3D *pos, Drawable *drawableInWay, CommandEvaluateType commandType );
	GameMessage::Type issueAttackCommand( Drawable *target, CommandEvaluateType commandType, GUICommandType command = (GUICommandType)0 );
	GameMessage::Type issueSpecialPowerCommand( const CommandButton *command, CommandEvaluateType commandType, Drawable *target, const Coord3D *pos, Object* ignoreSelObj, Real angle = INVALID_ANGLE );
	GameMessage::Type issueFireWeaponCommand( const CommandButton *command, CommandEvaluateType commandType, Drawable *target, const Coord3D *pos );
	GameMessage::Type issueCombatDropCommand( const CommandButton *command, CommandEvaluateType commandType, Drawable *target, const Coord3D *pos,
		Real parachuteHeading = 0.0f, Bool parachuteDrop = FALSE );

	virtual GameMessageDisposition translateGameMessage(const GameMessage *msg);
};


enum FilterTypes : Int
{
	FT_NULL_FILTER=0,
	// The following are screen filter shaders, that modify the rendered viewport after it is drawn.
	FT_VIEW_BW_FILTER,		//filter to apply a black & white filter to the screen.
	FT_VIEW_MOTION_BLUR_FILTER, //filter to apply motion blur filter to screen.
	FT_VIEW_CROSSFADE,				///<filter to apply a cross blend between previous/current views.
	FT_VIEW_DEFAULT,				///<default filter mode for default filter.
	FT_MAX
};

enum FilterModes : Int
{
	FM_NULL_MODE = 0,

	// These apply to FT_VIEW_BW_FILTER
	FM_VIEW_BW_BLACK_AND_WHITE, // BW Filter to black & white
	FM_VIEW_BW_RED_AND_WHITE, // BW Filter to red & white
	FM_VIEW_BW_GREEN_AND_WHITE, // BW Filter to green & white

	// These apply to FT_VIEW_CROSSFADE
	FM_VIEW_CROSSFADE_CIRCLE,	// Fades from previous to current view using expanding circle.
	FM_VIEW_CROSSFADE_FB_MASK,	// Fades from previous to current using mask stored in framebuffer alpha.

	// These apply to FT_VIEW_MOTION_BLUR_FILTER 
	FM_VIEW_MB_IN_AND_OUT_ALPHA, // Motion blur filter in and out alpha blur
	FM_VIEW_MB_IN_AND_OUT_SATURATE, // Motion blur filter in and out saturated blur
	FM_VIEW_MB_IN_ALPHA, // Motion blur filter in alpha blur
	FM_VIEW_MB_OUT_ALPHA, // Motion blur filter out alpha blur
	FM_VIEW_MB_IN_SATURATE, // Motion blur filter in saturated blur
	FM_VIEW_MB_OUT_SATURATE, // Motion blur filter out saturated blur
	FM_VIEW_MB_END_PAN_ALPHA, // Moton blur on screen pan (for camera tracks object mode)

	FM_VIEW_DEFAULT,	//Default filter that's enabled when all others are off.
	
	// NOTE: This has to be the last entry in this enum.
	// Add new entries before this one.  jba.
	FM_VIEW_MB_PAN_ALPHA, // Moton blur on screen pan (for camera tracks object mode)

};

class PickAndPlayInfo
{
public:
	PickAndPlayInfo(); //INITIALIZE THE CONSTRUCTOR IN CPP

	Bool						m_air;					//Are we attacking an airborned target?
	Drawable				*m_drawTarget;	//Do we have an override draw target?
	WeaponSlotType	*m_weaponSlot;	//Are we forcing a specific weapon slot? NULL if unspecified.
	SpecialPowerType m_specialPowerType; //Which special power are use using? SPECIAL_INVALID if unspecified.
};

extern void pickAndPlayUnitVoiceResponse( const DrawableList *list, GameMessage::Type msgType, PickAndPlayInfo *info = NULL );

///< does the stop key cancel a building that is going up, rather than stopping a unit?
extern Bool Command_stopMeansCancelConstruction( Int selectionCount, Bool locallyControlled, Bool underConstruction );

/** Does this left-button press, made with a line order armed, start a formation line?  setting is TheGlobalData->m_formationDrag. */
extern Bool Command_formationDragArmed( Bool setting, Bool haveMovableSelection,
																				Bool guiCommandPending );

/** User formation: facing drag; otherwise the formation line spread when formation drag is on. */
extern Bool Command_prefersFormationFacingDrag( Bool selectionIsUserFormation );

/** LookAtXlat: suppress right pan while the order-drag button draws a move line. */
extern Bool Command_suppressRightPanForFacing( Bool orderDragButton, Bool wantsDragLine );

/** armFormationDrag facing branch: wants facing, movable selection, no GUI command waiting. */
extern Bool Command_formationFacingDragArmed( Bool wantsFacing, Bool haveMovable, Bool guiPending );

/** Timed move gesture: 0.2s hold on the order-drag button before facing arms (wall ms at press). */
extern const UnsignedInt MOVE_FACING_HOLD_MS;

enum MoveGestureMode
{
	MOVE_GESTURE_NONE = 0,
	MOVE_GESTURE_PAN,
	MOVE_GESTURE_FACING
};

extern MoveGestureMode Command_moveGestureMode( Bool armed, Bool panLatched, Bool pastTolerance,
																								UnsignedInt elapsedMs, UnsignedInt holdMs );

/** Which signal a SIGNAL_* meta key drops; SIGNAL_KIND_COUNT for every other message. */
extern SignalKind Command_signalKindForMeta( GameMessage::Type meta );

/** What a signal asks of the computer allies, an AITeamRequestKind; -1 for one that asks nothing. */
extern Int Command_teamRequestForSignal( SignalKind kind );

class Player;
/** Single-player test hook: make this player the one at the keyboard, throwing away any AI behind
  * it first.  FALSE if that player cannot be played (yourself, neutral, observer, beaten) or this
  * is not a single-player game.  Bound to Shift-Ctrl-T, and to clicking a base nobody is driving. */
extern Bool takeControlOfPlayer( Player *p );

#endif
