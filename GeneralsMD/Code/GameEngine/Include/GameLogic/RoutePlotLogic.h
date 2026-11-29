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

// RoutePlotLogic.h /////////////////////////////////////////////////////////////////////////////
// Shared patrol-loop validation and progression helpers for waypoint planning (client + logic).
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once
#ifndef __ROUTEPLOTLOGIC_H__
#define __ROUTEPLOTLOGIC_H__

#include "Common/GameCommon.h"
#include "Common/MessageStream.h"
#include "Lib/BaseType.h"

#include <vector>

class QueuedOrder;

//-------------------------------------------------------------------------------------------------
/** One drafted or committed leg of a plotted route (mirrors a queued order message). */
//-------------------------------------------------------------------------------------------------
struct RoutePlotNode
{
	RoutePlotNode( void ) : orderType( GameMessage::MSG_INVALID ), targetID( INVALID_ID ) { position.zero(); screen.x = 0; screen.y = 0; }

	GameMessage::Type	orderType;
	Coord3D						position;
	ObjectID					targetID;		///< INVALID_ID for position-only orders
	ICoord2D					screen;			///< client draft marker only; not serialized on commit
};

enum RoutePlotAdvanceResult
{
	ROUTE_PLOT_ADVANCE_STAY = 0,
	ROUTE_PLOT_ADVANCE_NEXT,
	ROUTE_PLOT_ADVANCE_FINISHED,
	ROUTE_PLOT_ADVANCE_ABORT
};

static const Real ROUTE_PLOT_SAME_POSITION_EPSILON = 1.0f;
static const Int ROUTE_PLOT_MARKER_HIT_RADIUS_PX = 14;
/** Matches AIUpdate::MAX_WAYPOINTS — bound for committed patrol/open route length (contract §14). */
static const Int ROUTE_PLOT_MAX_NODES = 16;

Bool routePlotIsNavigableMovementNode( GameMessage::Type type );
Bool routePlotIsEntityAttackNode( GameMessage::Type type );
Bool routePlotSameNavigablePosition( const Coord3D& a, const Coord3D& b );

/** Screen-space hit test on draft markers (0-based index, or -1). */
Int routePlotHitTestDraftMarker( const std::vector<RoutePlotNode>& draft, const ICoord2D& click, Int radiusPx = ROUTE_PLOT_MARKER_HIT_RADIUS_PX );

/** Contract §4.2: loop segment must have ≥2 distinct navigable position nodes and no entity attacks in the loop. */
Bool routePlotValidLoop( const std::vector<RoutePlotNode>& nodes, size_t loopStart );
Bool routePlotValidLoopFromQueued( const std::vector<QueuedOrder>& nodes, size_t loopStart );

/** Reference advanceRoute: once per terminal leg; bounded failed-leg abort inside the loop segment. */
RoutePlotAdvanceResult routePlotAdvancePatrolIndex( size_t index, size_t nodeCount, Int loopStart,
		Bool legArrived, Bool legFailed, UnsignedInt& consecutiveFailures );

Bool routePlotIsSupportedCommitNode( GameMessage::Type type );
Bool routePlotCoordLooksFinite( const Coord3D& pos );

class Player;

/** Authoritative receiver validation for MSG_DO_COMMIT_ROUTE (N02): all-or-nothing, no partial chains. */
Bool routePlotTryBuildCommit( const GameMessage *msg, Player *owner,
		std::vector<ObjectID> *outMembers, std::vector<QueuedOrder> *outNodes, Int *outLoopStart );

#endif // __ROUTEPLOTLOGIC_H__