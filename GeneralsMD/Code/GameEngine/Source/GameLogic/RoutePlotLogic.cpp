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

// RoutePlotLogic.cpp ///////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"

#include "GameLogic/RoutePlotLogic.h"
#include "GameLogic/OrderQueue.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "Common/Player.h"
#include <cmath>

//-------------------------------------------------------------------------------------------------
Bool routePlotIsNavigableMovementNode( GameMessage::Type type )
{
	switch( type )
	{
		case GameMessage::MSG_DO_MOVETO:
		case GameMessage::MSG_DO_ATTACKMOVETO:
		case GameMessage::MSG_DO_CRUSH_MOVE:
		case GameMessage::MSG_DO_REVERSE_MOVE:
			return TRUE;
		default:
			return FALSE;
	}
}

//-------------------------------------------------------------------------------------------------
Bool routePlotIsEntityAttackNode( GameMessage::Type type )
{
	switch( type )
	{
		case GameMessage::MSG_DO_ATTACK_OBJECT:
		case GameMessage::MSG_DO_FORCE_ATTACK_OBJECT:
			return TRUE;
		default:
			return FALSE;
	}
}

//-------------------------------------------------------------------------------------------------
Bool routePlotSameNavigablePosition( const Coord3D& a, const Coord3D& b )
{
	const Real dx = a.x - b.x;
	const Real dy = a.y - b.y;
	const Real dz = a.z - b.z;
	return ( dx * dx + dy * dy + dz * dz ) <= ROUTE_PLOT_SAME_POSITION_EPSILON * ROUTE_PLOT_SAME_POSITION_EPSILON;
}

//-------------------------------------------------------------------------------------------------
Int routePlotHitTestDraftMarker( const std::vector<RoutePlotNode>& draft, const ICoord2D& click, Int radiusPx )
{
	const Int radiusSq = radiusPx * radiusPx;
	Int best = -1;
	Int bestDistSq = radiusSq + 1;
	for( size_t i = 0; i < draft.size(); ++i )
	{
		const Int dx = draft[ i ].screen.x - click.x;
		const Int dy = draft[ i ].screen.y - click.y;
		const Int distSq = dx * dx + dy * dy;
		if( distSq <= radiusSq && distSq < bestDistSq )
		{
			bestDistSq = distSq;
			best = (Int)i;
		}
	}
	return best;
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
Bool routePlotValidLoopFromQueued( const std::vector<QueuedOrder>& nodes, size_t loopStart )
{
	std::vector<RoutePlotNode> draft;
	draft.reserve( nodes.size() );
	for( size_t i = 0; i < nodes.size(); ++i )
	{
		RoutePlotNode node;
		node.orderType = nodes[ i ].getType();
		node.targetID = nodes[ i ].getTargetID();
		if( !nodes[ i ].getDestination( &node.position ) )
			node.position.zero();
		draft.push_back( node );
	}
	return routePlotValidLoop( draft, loopStart );
}

//-------------------------------------------------------------------------------------------------
Bool routePlotValidLoop( const std::vector<RoutePlotNode>& nodes, size_t loopStart )
{
	if( loopStart >= nodes.size() || nodes.size() - loopStart < 2 )
		return FALSE;

	Bool distinct = FALSE;
	for( size_t i = loopStart; i < nodes.size(); ++i )
	{
		if( routePlotIsEntityAttackNode( nodes[ i ].orderType ) )
			return FALSE;
		if( !routePlotIsNavigableMovementNode( nodes[ i ].orderType ) )
			return FALSE;
		if( !routePlotSameNavigablePosition( nodes[ i ].position, nodes[ loopStart ].position ) )
			distinct = TRUE;
	}
	return distinct;
}

//-------------------------------------------------------------------------------------------------
RoutePlotAdvanceResult routePlotAdvancePatrolIndex( size_t index, size_t nodeCount, Int loopStart,
		Bool legArrived, Bool legFailed, UnsignedInt& consecutiveFailures )
{
	if( nodeCount == 0 || index >= nodeCount )
		return ROUTE_PLOT_ADVANCE_ABORT;

	if( !legArrived && !legFailed )
		return ROUTE_PLOT_ADVANCE_STAY;

	if( legArrived )
		consecutiveFailures = 0;
	else
		++consecutiveFailures;

	if( loopStart >= 0 && (Int)index >= loopStart
			&& consecutiveFailures >= (UnsignedInt)( nodeCount - (size_t)loopStart ) )
		return ROUTE_PLOT_ADVANCE_ABORT;

	if( index + 1 < nodeCount )
		return ROUTE_PLOT_ADVANCE_NEXT;

	if( loopStart < 0 )
		return ROUTE_PLOT_ADVANCE_FINISHED;

	return ROUTE_PLOT_ADVANCE_NEXT;
}

//-------------------------------------------------------------------------------------------------
Bool routePlotIsSupportedCommitNode( GameMessage::Type type )
{
	switch( type )
	{
		case GameMessage::MSG_DO_MOVETO:
		case GameMessage::MSG_DO_ATTACKMOVETO:
		case GameMessage::MSG_DO_CRUSH_MOVE:
		case GameMessage::MSG_DO_REVERSE_MOVE:
		case GameMessage::MSG_DO_ATTACK_OBJECT:
		case GameMessage::MSG_DO_FORCE_ATTACK_OBJECT:
			return TRUE;
		default:
			return FALSE;
	}
}

//-------------------------------------------------------------------------------------------------
Bool routePlotCoordLooksFinite( const Coord3D& pos )
{
	return pos.x == pos.x && pos.y == pos.y && pos.z == pos.z
			&& std::fabs( pos.x ) < 1.0e7f && std::fabs( pos.y ) < 1.0e7f && std::fabs( pos.z ) < 1.0e4f;
}

//-------------------------------------------------------------------------------------------------
Bool routePlotTryBuildCommit( const GameMessage *msg, Player *owner,
		std::vector<ObjectID> *outMembers, std::vector<QueuedOrder> *outNodes, Int *outLoopStart )
{
	if( outMembers == NULL || outNodes == NULL || outLoopStart == NULL || msg == NULL || owner == NULL )
		return FALSE;

	outMembers->clear();
	outNodes->clear();
	*outLoopStart = -1;

	if( msg->getArgumentCount() < 3 || msg->getArgumentDataType( 0 ) != ARGUMENTDATATYPE_INTEGER
			|| msg->getArgumentDataType( 1 ) != ARGUMENTDATATYPE_INTEGER )
		return FALSE;

	Int arg = 0;
	const Int loopStart = msg->getArgument( arg++ )->integer;
	if( loopStart < -1 )
		return FALSE;

	const Int memberCount = msg->getArgument( arg++ )->integer;
	if( memberCount <= 0 )
		return FALSE;

	const Int membersBegin = arg;
	if( membersBegin + memberCount >= msg->getArgumentCount() )
		return FALSE;
	for( Int m = 0; m < memberCount; ++m )
	{
		if( msg->getArgumentDataType( membersBegin + m ) != ARGUMENTDATATYPE_OBJECTID )
			return FALSE;
	}

	arg = membersBegin + memberCount;
	if( msg->getArgumentDataType( arg ) != ARGUMENTDATATYPE_INTEGER )
		return FALSE;
	const Int nodeCount = msg->getArgument( arg++ )->integer;
	if( nodeCount <= 0 || nodeCount > ROUTE_PLOT_MAX_NODES )
		return FALSE;

	if( arg + nodeCount * 3 > msg->getArgumentCount() )
		return FALSE;

	if( TheGameLogic == NULL )
		return FALSE;

	outMembers->reserve( (size_t)memberCount );
	for( Int m = 0; m < memberCount; ++m )
	{
		const ObjectID id = msg->getArgument( membersBegin + m )->objectID;
		const Object *obj = TheGameLogic->findObjectByID( id );
		if( obj == NULL || obj->isEffectivelyDead() || obj->getControllingPlayer() != owner )
			return FALSE;
		outMembers->push_back( id );
	}

	outNodes->reserve( (size_t)nodeCount );
	for( Int n = 0; n < nodeCount; ++n )
	{
		if( arg + 3 > msg->getArgumentCount() )
			return FALSE;
		if( msg->getArgumentDataType( arg ) != ARGUMENTDATATYPE_INTEGER
				|| msg->getArgumentDataType( arg + 1 ) != ARGUMENTDATATYPE_LOCATION
				|| msg->getArgumentDataType( arg + 2 ) != ARGUMENTDATATYPE_OBJECTID )
			return FALSE;

		const GameMessage::Type orderType = (GameMessage::Type)msg->getArgument( arg++ )->integer;
		const Coord3D dest = msg->getArgument( arg++ )->location;
		const ObjectID targetID = msg->getArgument( arg++ )->objectID;

		if( !routePlotIsSupportedCommitNode( orderType ) )
			return FALSE;
		if( !routePlotCoordLooksFinite( dest ) )
			return FALSE;
		if( routePlotIsEntityAttackNode( orderType ) )
		{
			if( targetID == INVALID_ID )
				return FALSE;
			const Object *target = TheGameLogic->findObjectByID( targetID );
			if( target == NULL || target->isEffectivelyDead() )
				return FALSE;
		}

		GameMessage *ghost = newInstance( GameMessage )( orderType );
		ghost->friend_setPlayerIndex( msg->getPlayerIndex() );
		if( routePlotIsEntityAttackNode( orderType ) )
			ghost->appendObjectIDArgument( targetID );
		else
			ghost->appendLocationArgument( dest );

		QueuedOrder queued;
		queued.copyFrom( ghost );
		outNodes->push_back( queued );
		ghost->deleteInstance();
	}

	if( outNodes->empty() )
		return FALSE;

	if( loopStart >= (Int)outNodes->size() )
		return FALSE;

	if( loopStart >= 0 && !routePlotValidLoopFromQueued( *outNodes, (size_t)loopStart ) )
		return FALSE;

	*outLoopStart = loopStart;
	return TRUE;
}