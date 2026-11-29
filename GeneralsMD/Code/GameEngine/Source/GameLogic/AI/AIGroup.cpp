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

// AIGroup.cpp
// Encapsulation of a simple group of AI agents
// Author: Michael S. Booth, January 2002
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine
#include "Lib/Clock.h"


#include "Common/ActionManager.h"
#include "Common/BuildAssistant.h"
#include "Common/CRCDebug.h"
#include "Common/GameCommon.h"
#include "Common/GlobalData.h"
#include "Lib/Trig.h"
#include "Common/Player.h"
#include "Common/SpecialPower.h"
#include "Common/ThingTemplate.h"
#include "Common/TunnelTracker.h"
#include "Common/Upgrade.h"
#include "Common/Xfer.h"
#include "Common/XferCRC.h"

#include "GameClient/ControlBar.h"
#include "GameClient/Drawable.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Line2D.h"

#include "GameLogic/AI.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/FormationController.h"
#include "GameLogic/CrowdModel.h"
#include "GameLogic/Locomotor.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/JetAIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/PhysicsUpdate.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/OverchargeBehavior.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameLogic/Module/SpawnBehavior.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/Module/StealthUpdate.h"
#include "GameLogic/Module/SpecialPowerUpdateModule.h"
#include "GameLogic/ObjectIter.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

static void applyFormationFacingToObject( Object *obj, Real newFacing );
static void applyFormationAutoTravelFacingOnID( FormationID id, const Player *owner, Real travelFacing );
static Bool AI_formationMembersAreAllAirborne( const std::vector< Object * > &members );
static Bool AI_tryRequestAirborneControllerMove( FormationID id, const Player *owner, const Coord3D *dest );

/**
 * NOTE: Only AI objects (ie: having an AIUpdate module) can be in
 * AIGroups.  It is ASSUMED that an object cannot morph from having
 * an AIUpdate module to not having one... (MSB)

	NOTE: This comment has been wrong for about ten years now.  Any Object can be in an AIGroup
 */

/**
 * Constructor
 */
AIGroup::AIGroup( void )
{
//	DEBUG_LOG(("***AIGROUP %x is being constructed.\n", this));
	m_groundPath = NULL;
	m_speed = 0.0f;
	m_dirty = false;
	m_id = TheAI->getNextGroupID();
	m_memberListSize = 0;
	m_memberList.clear();
	m_preserveFormationFacingForMove = FALSE;
	//DEBUG_LOG(( "AIGroup #%d created\n", m_id ));
}

/**
 * Destructor
 */
AIGroup::~AIGroup()
{
//	DEBUG_LOG(("***AIGROUP %x is being destructed.\n", this));
	// disassociate each member from the group
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); /* empty */ )
	{
		Object *member = *i;
		if (member)
		{
			member->leaveGroup();
			i = m_memberList.begin();	// jump back to the beginning, cause ai->leaveGroup will remove this element. 
		}
		else
		{
			i = m_memberList.erase(i);
		}
	}
	if (m_groundPath) {
		m_groundPath->deleteInstance();
		m_groundPath = NULL;
	}
	//DEBUG_LOG(( "AIGroup #%d destroyed\n", m_id ));
}

/**
 * Return this group's unique ID
 */
UnsignedInt AIGroup::getID( void )
{
	return m_id;
}

/**
 * Return the group IDs for every member in this group
 */
const VecObjectID& AIGroup::getAllIDs( void ) const
{
	m_lastRequestedIDList.clear();
	for (std::list<Object *>::const_iterator cit = m_memberList.begin(); cit != m_memberList.end(); ++cit)
	{
		if ((*cit) == NULL)
			continue;

		m_lastRequestedIDList.push_back((*cit)->getID());
	}

	return m_lastRequestedIDList;
}


/**
 * Return the speed of the group's slowest member
 */
Real AIGroup::getSpeed( void )
{
	if (m_dirty)
		recompute();

	return m_speed;
}

/**
 * Return true if object is in this group
 */
Bool AIGroup::isMember( Object *obj )
{
	std::list<Object *>::iterator i = std::find( m_memberList.begin(), m_memberList.end(), obj );

	if (i == m_memberList.end())
		return false;

	return true;
}

/**
 * Whether add() takes the object.
 * Only allow AI agents into the group.
 */
static Bool canJoinGroup( Object *obj )
{
	if (obj->getAIUpdateInterface() != NULL)
		return TRUE;

	//If this object doesn't have an AIUpdateInterface, then
	//don't add it to the group UNLESS it is a structure! Structures
	//with AIUpdateInterfaces also issue similar commands, but those
	//commands don't need AI updates... they are instant commands like
	//evacuate or triggering certain special powers...
	KindOfMaskType validNonAIKindofs;
	validNonAIKindofs.set(KINDOF_STRUCTURE);
	validNonAIKindofs.set(KINDOF_ALWAYS_SELECTABLE);
	return obj->isAnyKindOf( validNonAIKindofs );
}

/**
 * A mob member whose nexus is in this group too.  A move order handed to the nexus and its members
 * alike sent each member to the goal down a path of its own, so round anything in the way the mob
 * came apart.  The nexus takes a move and the members take
 * their places around it, which MobMemberSlavedUpdate does the moment it is told (onSlaverOrdered).
 * A stinger site's soldiers are slaves too, but not of a nexus, so they still take orders themselves.
 */
static Bool followsNexusInGroup( Object *obj, AIGroup *group )
{
	SlavedUpdateInterface *slaved = obj->getSlavedUpdateInterface();
	if (slaved == NULL)
		return FALSE;
	Object *slaver = TheGameLogic->findObjectByID( slaved->getSlaverID() );
	return slaver != NULL && slaver->isKindOf( KINDOF_MOB_NEXUS ) && slaver->getGroup() == group;
}

/** Every member that followsNexusInGroup left out of a move: follow the nexus now. */
static void orderNexusFollowers( std::list<Object *> &members, AIGroup *group )
{
	for (std::list<Object *>::iterator i = members.begin(); i != members.end(); ++i)
	{
		if (followsNexusInGroup( *i, group ))
			(*i)->getSlavedUpdateInterface()->onSlaverOrdered();
	}
}

/**
 * Add object to group.
 */
void AIGroup::add( Object *obj )
{
//	DEBUG_LOG(("***AIGROUP %x is adding Object %x (%s).\n", this, obj, obj->getTemplate()->getName().str()));
	DEBUG_ASSERTCRASH(obj != NULL, ("trying to add null obj to AIGroup"));
	if (obj == NULL)
		return;

	if (!canJoinGroup( obj ))
		return;

	// add to group's list of objects
	m_memberList.push_back( obj );
	++m_memberListSize;
//	DEBUG_LOG(("***AIGROUP %x has size %u now.\n", this, m_memberListSize));

	obj->enterGroup( this );

	// list has changed, properties need recomputation
	m_dirty = true;
}

/**
 * Add every member of the team, as calling add() on each in team order does.
 *
 * A team moving as a group is rebuilt into a fresh group on every update of every member
 * (AIFollowWaypointPathState::update), so it nearly always arrives here as exactly the group it was
 * put in last time: the same objects in the same order and nobody else.  Then the list nodes move
 * across instead of each one being freed from the old group and allocated in this one, and the
 * members, their order, both groups' counts and dirty bits and the old group's destruction come out
 * as the add() loop leaves them.
 */
void AIGroup::addTeam( Team *team )
{
	AIGroup *from = NULL;
	ListObjectPtrIt fromIt;
	UnsignedInt count = 0;
	Bool exact = m_memberList.empty();
	for (DLINK_ITERATOR<Object> iter = team->iterate_TeamMemberList(); exact && !iter.done(); iter.advance())
	{
		Object *obj = iter.cur();
		if (obj == NULL || !canJoinGroup( obj ))
			continue;
		if (from == NULL)
		{
			from = obj->getGroup();
			if (from == NULL || from == this)
				break;
			fromIt = from->m_memberList.begin();
		}
		exact = obj->getGroup() == from && fromIt != from->m_memberList.end() && *fromIt == obj;
		if (exact)
		{
			++fromIt;
			++count;
		}
	}

	if (exact && from != NULL && from != this && fromIt == from->m_memberList.end())
	{
		m_memberList.splice( m_memberList.end(), from->m_memberList );
		m_memberListSize += count;
		// each leaves 'from', whose list is already empty, so its remove() finds nothing to do
		for (ListObjectPtrIt it = m_memberList.begin(); it != m_memberList.end(); ++it)
			(*it)->enterGroup( this );
		m_dirty = true;
		// the add() loop destroys it on the last member, as remove() does any group it empties
		TheAI->destroyGroup( from );
		return;
	}

	for (DLINK_ITERATOR<Object> iter = team->iterate_TeamMemberList(); !iter.done(); iter.advance())
	{
		if (iter.cur())
			add( iter.cur() );
	}
}

/**
 * Remove object from group
 */
Bool AIGroup::remove( Object *obj )
{
//	DEBUG_LOG(("***AIGROUP %x is removing Object %x (%s).\n", this, obj, obj->getTemplate()->getName().str()));
	std::list<Object *>::iterator i = std::find( m_memberList.begin(), m_memberList.end(), obj );

	// make sure object is actually in the group
	if (i == m_memberList.end())
		return FALSE;

	// remove it
	m_memberList.erase( i );
	--m_memberListSize;
//	DEBUG_LOG(("***AIGROUP %x has size %u now.\n", this, m_memberListSize));

	// tell object to forget about group
	obj->leaveGroup();

	// list has changed, properties need recomputation
	m_dirty = true;

	// if the group is empty, no-one is using it any longer, so destroy it
	if (isEmpty()) {
		TheAI->destroyGroup( this );
		return TRUE;
	}

	return FALSE;
}

/**
 * If the group contains any objects not owned by ownerPlayer, return TRUE.
 */
Bool AIGroup::containsAnyObjectsNotOwnedByPlayer( const Player *ownerPlayer )
{
	ListObjectPtrIt it;

	for (it = m_memberList.begin(); it != m_memberList.end(); ++it) {
		Object *obj = (*it);
		if (!obj) {
			continue;
		}

		if (obj->getControllingPlayer() != ownerPlayer) {
			return TRUE;
		}
	}

	return FALSE;
}

/**
 * Remove any objects that aren't owned by the player, and return true if the group was destroyed due to emptiness
 */
Bool AIGroup::removeAnyObjectsNotOwnedByPlayer( const Player *ownerPlayer )
{
	ListObjectPtrIt it;

	for (it = m_memberList.begin(); it != m_memberList.end(); /* empty */) {
		Object *obj = (*it);
		if (!obj) {
			++it;			// the increment is in the body of this loop, so skipping it spins forever
			continue;
		}

		if (obj->getControllingPlayer() != ownerPlayer) {
			// Advance the iterator first, its about to become invalid.
			++it;

			if (remove(obj)) {
				return TRUE;
			}
			continue;
		}

		++it;
	}

	return FALSE;
}


/**
 * Compute the centroid of the group
 */
Bool AIGroup::getCenter( Coord3D *center )
{
	Int count = 0;
	center->x = 0.0f;
	center->y = 0.0f;
	center->z = 0.0f;

	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{													 
		if( (*i)->isDisabledByType( DISABLED_HELD) ) 
		{
			continue; // don't bother counting riders in the center calculation.
		}
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			const Coord3D *objPos = (*i)->getPosition();
			center->x += objPos->x;
			center->y += objPos->y;
			center->z += objPos->z;
			++count;
		}
	}

	if (count == 0 && !m_memberList.empty())
	{
		/*
			if there are no AIs (eg, the team consists of a faction bldg), we can get here.

			This was originally used to offset the centers of objects moving (still used for that) and non-ais can't move.  
			So if you have a mix of ai's & not ai's, you want just the ais.
			But it seems reasonable that if there are no ai's, it returns the center of the other stuff.  Cause they won't be moving anyway.
		*/
		for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
		{
			if( (*i)->isDisabledByType( DISABLED_HELD) ) 
			{
				continue; // don't bother counting riders in the center calculation.
			}
			const Coord3D *objPos = (*i)->getPosition();
			center->x += objPos->x;
			center->y += objPos->y;
			center->z += objPos->z;
			++count;
		}
	}

	center->x /= count;
	center->y /= count;
	center->z /= count;

	return count > 0;
}

Bool AIGroup::getMinMaxAndCenter( Coord2D *min, Coord2D *max, Coord3D *center )
{
	Int count = 0;
	min->x = 1e10f;
	max->x = -1e10f;
	min->y = 1e10f;
	max->y = -1e10f;
	center->x = 0.0f;
	center->y = 0.0f;
	center->z = 0.0f;

	std::list<Object *>::iterator i;
	FormationID id= NO_FORMATION_ID;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		if( (*i)->isDisabledByType( DISABLED_HELD) ) 
		{
			continue; // don't bother counting riders in the center calculation.
		}
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			const Coord3D *objPos = (*i)->getPosition();
			center->x += objPos->x;
			center->y += objPos->y;
			center->z += objPos->z;

			//Calculate the bounding coordinates of all units
			min->x = min->x > objPos->x ? objPos->x : min->x;
			max->x = max->x < objPos->x ? objPos->x : max->x;
			min->y = min->y > objPos->y ? objPos->y : min->y;
			max->y = max->y < objPos->y ? objPos->y : max->y;
			FormationID curID = (*i)->getFormationID() ;
			if (count==0) {
				id = curID;
			} else if (curID != id) {
				// a formation only if every member is in the same one; this compared id with itself,
				// so the first member alone decided it
				id = NO_FORMATION_ID;
			}

			count++;
		}
	}

	center->x /= count;
	center->y /= count;
	center->z /= count;
	Bool isFormation = (id!=NO_FORMATION_ID);
	if (count<2) isFormation = false;
	return isFormation;
}


/**
 * Compute the speed of the team (its slowest member's speed),
 * and find the leader (closest to center of group).
 */
void AIGroup::recompute( void )
{
	Real closeDist = 999999999.9f;
	Real dx, dy, dist;
	const Coord3D *objPos;
	Coord3D center;

	getCenter( &center );

	if (m_groundPath) {
		m_groundPath->deleteInstance();
		m_groundPath = NULL;
	}

	m_speed = 9999999999.9f;

	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		// don't consider immobile things for leadership
		if ((*i)->isKindOf(KINDOF_IMMOBILE))
			continue;

		if( (*i)->isDisabledByType( DISABLED_HELD) ) 
		{
			continue; // don't bother counting riders in the max speed calculation.
		}
		Object *obj = (*i);
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if (ai)
		{

			//
			// speed is slowest speed ... we won't consider slow speeds from objects that
			// are being penalized by their damage state, if we did the whole group would slow
			// down to that slowest penalized speed, instead only those objects that are penalized
			// will fall out of "formation" ... bummer for them!
			//
			Real maxSpeed = ai->getCurLocomotorSpeed();
			if( m_speed > maxSpeed &&
				  IS_CONDITION_BETTER( obj->getBodyModule()->getDamageState(), TheGlobalData->m_movementPenaltyDamageState ) )
				m_speed = maxSpeed;

			// leader is closest to the group's center
			objPos = obj->getPosition();
			dx = objPos->x - center.x;
			dy = objPos->y - center.y;
			dist = dx*dx + dy*dy;
			if (dist < closeDist)
			{
				closeDist = dist;
			}
		}
	}
	// clear "dirty bit" - data is up-to-date
	m_dirty = false;
}

/**
 * Return the number of objects in the group
 */
Int AIGroup::getCount( void )
{
	return m_memberListSize;
}

/**
 * Returns true if the group has no members
 */
Bool AIGroup::isEmpty( void ) const
{
	return m_memberList.empty();
}

/**
 * Given a destination location, compute the destination position for
 * this object such that it keeps its relative position with the group.
 */
void AIGroup::computeIndividualDestination( Coord3D *dest, const Coord3D *groupDest, 
																					 Object *obj, const Coord3D *center, Bool isFormation )
{
	Coord2D v;

	// compute vector from "group center" to self
	const Coord3D *pos = obj->getPosition();
	if (isFormation) {
		obj->getFormationOffset(&v);
	}	else {
		v.x = pos->x - center->x;
		v.y = pos->y - center->y;
	}
	Real length = v.length();
	if (length > 6*obj->getGeometryInfo().getBoundingCircleRadius()) {
		length = 6*obj->getGeometryInfo().getBoundingCircleRadius();
	}
	v.normalize();
	v.x *= length;
	v.y *= length;
	PathfindLayerEnum layer = TheTerrainLogic->getLayerForDestination(groupDest);

	// move to same offset at destination
	/// @todo use fast int->real type cast here later
	dest->x = groupDest->x + v.x;
	dest->y = groupDest->y + v.y;
	dest->z = TheTerrainLogic->getLayerHeight( dest->x, dest->y, layer );
	AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if (ai && ai->isDoingGroundMovement()) {
		if (isFormation) {
			TheAI->pathfinder()->adjustDestination(obj, ai->getLocomotorSet(), dest, NULL);
		}	else {
			TheAI->pathfinder()->adjustDestination(obj, ai->getLocomotorSet(), dest, groupDest);
		}
		TheAI->pathfinder()->updateGoal(obj, dest, LAYER_GROUND);
	}

}

static const Int PATH_DIAMETER_IN_CELLS = 6;

//-------------------------------------------------------------------------------------------------
// Internal function for moving a group of infantry as a column.
//

/**
 * Move to given position(s)
 */
Bool AIGroup::friend_computeGroundPath( const Coord3D *pos, CommandSourceType cmdSource )

{

	if (m_dirty)
		recompute();

	std::list<Object *>::iterator i;
	// compute current centroid of the team
	Coord3D center;
	Coord2D min;
	Coord2D max;
	Real dx, dy;

	if (TheGlobalData->m_debugAI==AI_DEBUG_TERRAIN) return false;

	Bool closeEnough = false;
	getMinMaxAndCenter( &min, &max, &center );
	Real distSqr = 4*sqr(TheAI->getAiData()->m_distanceRequiresGroup);

	Int numInfantry = 0;
	Int numVehicles = 0; 
	Object *centerVehicle = NULL;
	Real distSqrCenterVeh = distSqr*10;
	/* The trunk is planned from the member that is ALREADY closest to the destination, not from
		 the one nearest the middle of the group.  Starting it in the middle makes every unit that
		 is ahead of the middle drive backwards to join the route, straight across the main body,
		 and jam the very column it is trying to join. */
	Object *leadVehicle = NULL;
	Real distSqrLeadVeh = 0.0f;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *obj = (*i);
		TheAI->pathfinder()->removeGoal(obj);
		if (obj->isDisabledByType( DISABLED_HELD ) ) 
		{
			continue; // don't bother telling the occupants to move.
		}
		if( obj->getAI()==NULL )
		{	
			continue;
		}	 
		if( obj->isKindOf( KINDOF_INFANTRY ) )
		{	
 			numInfantry++;
		} else if (obj->isKindOf( KINDOF_VEHICLE)) {
			if (obj->isKindOf(KINDOF_AIRCRAFT)) {
				continue;
			}
			numVehicles++;
		} else {
			continue;
		}
		// Note - we are getting the closest of ANY type of unit for later testing intentionally. jba.
		Coord3D unitPos = *((*i)->getPosition());

		dx = unitPos.x-pos->x;
		dy = unitPos.y-pos->y;
		if (dx*dx+dy*dy<distSqr) {
			distSqr = dx*dx+dy*dy;
		}

		// find the object closest to where the group has been told to go.
		if (leadVehicle==NULL || dx*dx+dy*dy<distSqrLeadVeh) {
			leadVehicle = (*i);
			distSqrLeadVeh = dx*dx+dy*dy;
		}

		// find object closest to the center.
		dx = unitPos.x-center.x;
		dy = unitPos.y-center.y;
 		if (centerVehicle==NULL || dx*dx+dy*dy<distSqrCenterVeh) {
			centerVehicle = (*i);
			distSqrCenterVeh = dx*dx+dy*dy;
		}
	}

	if(centerVehicle==NULL) return false;
	center = *centerVehicle->getPosition();

	dx = max.x - min.x;
	dy = max.y - min.y;
	if (dx*dx + dy*dy > sqr(TheAI->getAiData()->m_distanceRequiresGroup)) {
		distSqr = dx*dx+dy*dy;
	}
	if (distSqr < sqr(TheAI->getAiData()->m_minDistanceForGroup)) {
		return false;
	}
	if (distSqr>sqr(TheAI->getAiData()->m_distanceRequiresGroup)) {
		closeEnough = true;
	}
	if (numInfantry>6) {
		closeEnough = true;
	}
	if (numVehicles>4) {
		closeEnough = true;
	}

	if (!closeEnough) {
		Bool isPassable = true;
		// see if all units have an unobstructed path to the center.  
		// If so, then they are close enough.
		for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
		{
			Object *obj = (*i);
			if (!obj->isKindOf(KINDOF_INFANTRY)) {
				continue;
			}
			AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
			if (ai)
			{
				if (!TheAI->pathfinder()->isLinePassable(obj, 
								ai->getLocomotorSet().getValidSurfaces(), obj->getLayer(), *obj->getPosition(), 
								center, false, true)) {
					isPassable = false;
				}
			}
		}
		if (isPassable) closeEnough = true;
	}
	if (!closeEnough) return false;
	
	Coord3D trunkStart = (leadVehicle != NULL) ? *leadVehicle->getPosition() : center;
	m_groundPath = TheAI->pathfinder()->findGroundPath(&trunkStart, pos, PATH_DIAMETER_IN_CELLS, false);
	return m_groundPath!=NULL;

}

static void clampToMap(Coord3D *dest, PlayerType pt)
// Clamps to the player's current visible map area. jba. [8/28/2003] 
{
	Region3D extent;
	if (pt==PLAYER_COMPUTER) {
		// AI gets to operate inside the pathable shrouded area. [8/28/2003]
		TheTerrainLogic->getMaximumPathfindExtent(&extent);
	} else {
		// Human player has to stay within the visible map.
		TheTerrainLogic->getExtent(&extent);
	}

	extent.hi.x -= PATHFIND_CELL_SIZE_F;
	extent.hi.y -= PATHFIND_CELL_SIZE_F;
	extent.lo.x += PATHFIND_CELL_SIZE_F;
	extent.lo.y += PATHFIND_CELL_SIZE_F;
	if (!extent.isInRegionNoZ(dest)) {
		// clamp to in region. [8/28/2003]	
		if (dest->x < extent.lo.x) {
			dest->x = extent.lo.x;
		}
		if (dest->y < extent.lo.y) {
			dest->y = extent.lo.y;
		}
		if (dest->x > extent.hi.x) {
			dest->x = extent.hi.x;
		}
		if (dest->y > extent.hi.y) {
			dest->y = extent.hi.y;
		}
	}
}

//-------------------------------------------------------------------------------------------------
// Internal function for moving a group of infantry as a column.
//

/**
 * Move to given position(s)
 */
Bool AIGroup::friend_moveInfantryToPos( const Coord3D *pos, CommandSourceType cmdSource )

{
	if (m_groundPath==NULL) return false;

	Int numColumns = 3;
	Int halfNumColumns = numColumns/2;
	Real dx, dy;
	Coord3D center;
	if (!getCenter( &center )) return false;

	// Get the start & end vectors for the path.
	Coord3D startPoint = *m_groundPath->getFirstNode()->getPosition();
	Real farEnoughSqr = sqr(PATH_DIAMETER_IN_CELLS*PATHFIND_CELL_SIZE_F);
	PathNode *startNode = NULL;
	PathNode *node;
	for (node = m_groundPath->getFirstNode(); node; node=node->getNextOptimized()) {
		dx = node->getPosition()->x - startPoint.x;	
		dy = node->getPosition()->y - startPoint.y;
		if (dx*dx+dy*dy>farEnoughSqr) {
			startNode = node;
			break;
		}
	}
	Coord3D endPoint = *m_groundPath->getLastNode()->getPosition();
	PathNode *endNode = NULL;		
	for (node = m_groundPath->getFirstNode(); node; node=node->getNextOptimized()) {
		Real dx = node->getPosition()->x - endPoint.x;	
		Real dy = node->getPosition()->y - endPoint.y;
		if (dx*dx+dy*dy>farEnoughSqr) {
			endNode = node;
		}
	}
	if (startNode==NULL || endNode==NULL) {
		m_groundPath->deleteInstance();
		m_groundPath = NULL;
		return false;
	}
	
	Coord2D startVector;
	startVector.x = startNode->getPosition()->x - startPoint.x;
	startVector.y = startNode->getPosition()->y - startPoint.y;
	startVector.normalize();

	Coord2D endVector;
	endVector.x = endPoint.x - endNode->getPosition()->x;
	endVector.y = endPoint.y - endNode->getPosition()->y;
	endVector.normalize();

	Coord2D startVectorNormal;
	startVectorNormal.x = -startVector.y;
	startVectorNormal.y = startVector.x;
	startVectorNormal.normalize();

	Coord2D endVectorNormal;
	endVectorNormal.x = -endVector.y;
	endVectorNormal.y = endVector.x;
	endVectorNormal.normalize();

	Bool useEndVector = false;
	Int unitsToPath = 0;
	// Move.
	MemoryPoolObjectHolder iterHolder;
	SimpleObjectIterator *iter = newInstance(SimpleObjectIterator);
	iterHolder.hold(iter);
	MemoryPoolObjectHolder iterHolder2;
	SimpleObjectIterator *iter2 = newInstance(SimpleObjectIterator);
	iterHolder2.hold(iter2);
	std::list<Object *>::iterator i;
	PlayerType controllingPlayerType = PLAYER_COMPUTER;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )	
	{
		if ((*i)->isDisabledByType( DISABLED_HELD ) ) 
		{
			continue; // don't bother telling the occupants to move.
		}
		if( !(*i)->isKindOf( KINDOF_INFANTRY ) )
		{	
			continue;
		}
		if( (*i)->getAI()==NULL )
		{	
			continue;
		}
		if ( (*i)->isKindOf( KINDOF_MOB_NEXUS ) )
		{
			return FALSE;// means I did NOT do a column group pathfind, 
			//so the nexus will have a far-away goal position for the mobsters to aim at
		}
		if ((*i)->getControllingPlayer()) {
			controllingPlayerType = (*i)->getControllingPlayer()->getPlayerType();
		}
		Coord3D unitPos = *((*i)->getPosition());
		TheAI->pathfinder()->removeGoal(*i);
		dx = unitPos.x - center.x;
		dy = unitPos.y - center.y;
		// Sort by the dot product of normal.
		iter->insert((*i), dx*startVectorNormal.x+dy*startVectorNormal.y);
		unitsToPath++;

		// If units are closer to the end vector than the start vector, use the end vector.
		Real distToEndSqr;
		Real distToStartSqr;
		dx = unitPos.x - endPoint.x;
		dy = unitPos.y - endPoint.y;
		distToEndSqr = dx*dx + dy*dy;
		dx = unitPos.x - startPoint.x;
		dy = unitPos.y - startPoint.y;
		distToStartSqr = dx*dx + dy*dy;
		if (distToStartSqr>distToEndSqr) {
			useEndVector = true;
		}

	}
	if (unitsToPath<TheAI->getAiData()->m_minInfantryForGroup) {
		return false;
	}

	Object *theUnit;
	if (useEndVector) {
		// resort unsing the end vector.
		startVector = endVector;
		startVectorNormal =	endVectorNormal;
		for (theUnit = iter->first(); theUnit; theUnit = iter->next()) iter2->insert(theUnit);
		iter->makeEmpty();
		for (theUnit = iter2->first(); theUnit; theUnit = iter2->next())
		{
			Coord3D unitPos = *(theUnit->getPosition());
			dx = unitPos.x - center.x;
			dy = unitPos.y - center.y;
			// Sort by the dot product of normal.
			iter->insert(theUnit, dx*startVectorNormal.x+dy*startVectorNormal.y);
		}
		iter2->makeEmpty();
	}


	iter->sort(ITER_SORTED_FAR_TO_NEAR);
	Int curIndex = 0;
	for (theUnit = iter->first(); theUnit; theUnit = iter->next())
	{
		AIUpdateInterface *ai = theUnit->getAIUpdateInterface();
		Int divisor = ((unitsToPath+1)/numColumns);
		if (divisor<1) divisor=1;
		Int columnDelta = 1-(curIndex/divisor);  // 1, 0, -1 from left to right across column. jba.
		if (columnDelta<-halfNumColumns) columnDelta=-halfNumColumns;
		divisor = ((unitsToPath+3)/5);
		if (divisor<1) divisor=1;
		Int fiveColumnDelta = 2-(curIndex/divisor);  // 2, 1, 0, -1, -2 from left to right across column. jba.
		if (fiveColumnDelta<-2) fiveColumnDelta=-2;
		if (unitsToPath<16) {
			fiveColumnDelta = columnDelta;
		}

		ai->setTmpValue( (fiveColumnDelta<<16)|(columnDelta&0x00ffff));
		// Sort next pass by the dot product of start vector.
		dx, dy;
		dx = theUnit->getPosition()->x - center.x;
		dy = theUnit->getPosition()->y - center.y;
		Int adjust = 0;
		LocomotorPriority movePriority = LOCO_MOVES_FRONT;
		if (ai->getCurLocomotor()) {
			movePriority = ai->getCurLocomotor()->getMovePriority();
			if (movePriority == LOCO_MOVES_MIDDLE) {
				adjust = -100*PATHFIND_CELL_SIZE_F;
			} else if (movePriority == LOCO_MOVES_BACK) {
				adjust = -200*PATHFIND_CELL_SIZE_F;
			}
		}
		iter2->insert(theUnit, adjust + dx*startVector.x + dy*startVector.y);
		curIndex++;

	}

	iter2->sort(ITER_SORTED_FAR_TO_NEAR);
	// Even out columns by priority.
	Int group;
	Int column3[3] = {0,0,0};	
	Int column5[5] = {0,0,0,0,0};	
	for (group = LOCO_MOVES_FRONT; group>=LOCO_MOVES_BACK; group--) {
		for (theUnit = iter2->first(); theUnit; theUnit = iter2->next())
		{
			AIUpdateInterface *ai = theUnit->getAIUpdateInterface();
			Int tmp = ai->getTmpValue();
			LocomotorPriority movePriority = LOCO_MOVES_MIDDLE;
			if (ai->getCurLocomotor()) {
				movePriority = ai->getCurLocomotor()->getMovePriority();
			}
			if (group!=movePriority) continue;
			Int fiveColumnDelta = tmp>>16;
			Int columnDelta = (Short)(tmp & 0xFFFF);

			Int i;
			Int min3 = 10000;
			Int min5 = 10000;
			for (i=0; i<3; i++) if (column3[i]<min3) min3 = column3[i];
			for (i=0; i<5; i++) if (column5[i]<min5) min5 = column5[i];
			Int delta = 10000;
			Int best = -1;
			for (i=0; i<3; i++) {
				if (column3[i]==min3) {
					Int dx = (1+columnDelta)-i;
					if (dx<0) dx = -dx;
					if (dx<delta) {
						delta = dx;
						best = i;
					}
				}
			}
			if (best >= 0) {
				column3[best]++;
				columnDelta = best-1;
			}

			delta = 10000;
			best = -1;
			for (i=0; i<5; i++) {
				if (column5[i]==min5) {
					Int dx = (2+fiveColumnDelta)-i;
					if (dx<0) dx = -dx;
					if (dx<delta) {
						delta = dx;
						best = i;
					}
				}
			}
			if (best >= 0) {
				column5[best]++;
				fiveColumnDelta = best-2;
			}

			if (unitsToPath<16) {
				fiveColumnDelta = columnDelta;
			}
			ai->setTmpValue( (fiveColumnDelta<<16)|(columnDelta&0x00ffff));
		}
	}

	curIndex = 0;
	Int columnFactor[5] = {0,0,0,0,0};
	PathfindLayerEnum layer = TheTerrainLogic->getLayerForDestination(pos);
	for (theUnit = iter2->first(); theUnit; theUnit = iter2->next())
	{
		AIUpdateInterface *ai = theUnit->getAIUpdateInterface();
		Int tmp = ai->getTmpValue();
		Int fiveColumnDelta = tmp>>16;
		Int columnDelta = (Short)(tmp & 0xFFFF);
 		Int factor = columnFactor[fiveColumnDelta+2];
		columnFactor[fiveColumnDelta+2] = factor+1;

		std::vector<Coord3D> path;
		PathNode *node = startNode;
		PathNode *previousNode = m_groundPath->getFirstNode();
		Coord3D prevPos = *theUnit->getPosition();
		while (node) {
			Coord3D dest = *node->getPosition();
			PathNode *tmpNode;
			PathNode *nextNode=NULL;
			for (tmpNode = node->getNextOptimized(); tmpNode; tmpNode=tmpNode->getNextOptimized()) {
				Real dx = tmpNode->getPosition()->x - dest.x;	
				Real dy = tmpNode->getPosition()->y - dest.y;
				if (dx*dx+dy*dy>farEnoughSqr) {
					nextNode = tmpNode;
					break;
				}
			}
			if (nextNode==NULL) break;
			Coord2D cornerVectorNormal;
			cornerVectorNormal.y = nextNode->getPosition()->x - previousNode->getPosition()->x;
			cornerVectorNormal.x = -(nextNode->getPosition()->y - previousNode->getPosition()->y);
			cornerVectorNormal.normalize();

			Coord2D cornerVector;
			cornerVector.x = nextNode->getPosition()->x - previousNode->getPosition()->x;
			cornerVector.y = nextNode->getPosition()->y - previousNode->getPosition()->y;

			Real offset = PATHFIND_CELL_SIZE_F*2.1f/halfNumColumns;
			dest.x += offset * columnDelta * cornerVectorNormal.x;
			dest.y += offset * columnDelta * cornerVectorNormal.y;
 			if (factor&1) {
				dest.x += 0.5f*PATHFIND_CELL_SIZE_F * cornerVectorNormal.x;
				dest.y += 0.5f*PATHFIND_CELL_SIZE_F * cornerVectorNormal.y;
			} else {
				dest.x -= 0.5f*PATHFIND_CELL_SIZE_F * cornerVectorNormal.x;
				dest.y -= 0.5f*PATHFIND_CELL_SIZE_F * cornerVectorNormal.y;
			}

			Coord2D curVector;
			curVector.x = dest.x-prevPos.x;
			curVector.y = dest.y-prevPos.y;

			clampToMap(&dest, controllingPlayerType);
			// Make sure that this dest is going in the same direction as the vector.
			if (cornerVector.x*curVector.x + cornerVector.y*curVector.y > 0) {
				path.push_back( dest );
				prevPos = dest;
			}
			node=node->getNextOptimized();

			for (tmpNode = previousNode->getNextOptimized(); tmpNode && tmpNode!=node; tmpNode=tmpNode->getNextOptimized()) {
				Real dx = tmpNode->getPosition()->x - node->getPosition()->x;	
				Real dy = tmpNode->getPosition()->y - node->getPosition()->y;
				if (dx*dx+dy*dy>farEnoughSqr) {
					previousNode = tmpNode;
				}
			}
		}

		Coord3D dest = *pos;
		if (fiveColumnDelta<-2) fiveColumnDelta=-2;
		if (fiveColumnDelta>2) fiveColumnDelta=2;
		Real offset = PATHFIND_CELL_SIZE_F*2.2f;

		dest.x += offset * fiveColumnDelta * endVectorNormal.x;
		dest.y += offset * fiveColumnDelta * endVectorNormal.y;
		if (factor&1) {
			dest.x += PATHFIND_CELL_SIZE_F * endVectorNormal.x;
			dest.y += PATHFIND_CELL_SIZE_F * endVectorNormal.y;
		}

		LocomotorPriority movePriority = LOCO_MOVES_MIDDLE;
		if (ai->getCurLocomotor()) {
			movePriority = ai->getCurLocomotor()->getMovePriority();
		}
		Int delta = movePriority - LOCO_MOVES_FRONT;
		dest.x += delta*PATHFIND_CELL_SIZE_F*endVector.x;
		dest.y += delta*PATHFIND_CELL_SIZE_F*endVector.y;

		dest.x -= factor*offset*endVector.x;
		dest.y -= factor*offset*endVector.y;
		dest.z = TheTerrainLogic->getLayerHeight( dest.x, dest.y, layer );

		while (path.size()>0) {
			Coord2D curVector;
			prevPos = path[path.size()-1];
			curVector.x = dest.x-prevPos.x;
			curVector.y = dest.y-prevPos.y;

			// Make sure that this dest is going in the same direction as the vector.
			if (endVector.x*curVector.x + endVector.y*curVector.y <= 0) {
				path.pop_back();
			}	else {
				break;
			}
		}
		clampToMap(&dest, controllingPlayerType);
		TheAI->pathfinder()->adjustDestination(theUnit, ai->getLocomotorSet(), &dest, NULL);
		TheAI->pathfinder()->updateGoal(theUnit, &dest, LAYER_GROUND);
		path.push_back(dest);
		ai->aiFollowPath( &path, NULL, cmdSource );
	}
	return true;
}

/**
 * Move to given position(s)
 */
static Bool AI_formationMoveMemberAirborneType( const Object *obj, Bool *isJetOut, Bool *isHeliOut )
{
	if( isJetOut )
		*isJetOut = FALSE;
	if( isHeliOut )
		*isHeliOut = FALSE;
	if( obj == NULL || obj->isDisabledByType( DISABLED_HELD ) )
		return FALSE;
	if( obj->getFormationID() == NO_FORMATION_ID )
		return FALSE;
	if( !AI_objectQualifiesForAirborneFormation( obj ) )
		return FALSE;
	const AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if( ai == NULL )
		return FALSE;
	const Locomotor *loco = ai->getCurLocomotor();
	if( loco == NULL )
		return FALSE;
	if( loco->isJet( obj ) )
	{
		if( isJetOut )
			*isJetOut = TRUE;
		return TRUE;
	}
	if( loco->isHelicopter( obj ) )
	{
		if( isHeliOut )
			*isHeliOut = TRUE;
		return TRUE;
	}
	return FALSE;
}

static Object *AI_pickFormationMoveLeaderNearCenter( const std::vector< Object * > &members, const Coord3D *center )
{
	if( members.empty() )
		return NULL;
	if( center == NULL )
		return members.front();

	Object *best = members.front();
	Real bestDistSqr = 1.0e30f;
	for( size_t i = 0; i < members.size(); ++i )
	{
		const Coord3D *pos = members[ i ]->getPosition();
		const Real dx = pos->x - center->x;
		const Real dy = pos->y - center->y;
		const Real distSqr = dx * dx + dy * dy;
		if( distSqr < bestDistSqr )
		{
			bestDistSqr = distSqr;
			best = members[ i ];
		}
	}
	return best;
}

// Homogeneous jet/heli formation move: pick one leader so mates use the shared MOVE escort
// core (offsets, escort pace, soft retarget) via startFormationEscort — not a parallel system.
static Bool AI_tryPickAirborneBankEscortLeader( const std::list< Object * > &members, const Coord3D *center,
	Object **leaderOut )
{
	if( leaderOut )
		*leaderOut = NULL;

	Int moverCount = 0;
	Int airborneCount = 0;
	Bool sawJet = FALSE;
	Bool sawHeli = FALSE;
	std::vector< Object * > airborneMembers;
	for( std::list< Object * >::const_iterator gi = members.begin(); gi != members.end(); ++gi )
	{
		Object *obj = *gi;
		if( obj->isDisabledByType( DISABLED_HELD ) )
			continue;
		if( obj->getAIUpdateInterface() == NULL )
			continue;

		++moverCount;
		Bool isJet = FALSE;
		Bool isHeli = FALSE;
		if( !AI_formationMoveMemberAirborneType( obj, &isJet, &isHeli ) )
			return FALSE;

		++airborneCount;
		airborneMembers.push_back( obj );
		if( isJet )
			sawJet = TRUE;
		if( isHeli )
			sawHeli = TRUE;
	}

	if( airborneCount < 2 || moverCount != airborneCount || sawJet == sawHeli )
		return FALSE;

	if( leaderOut )
		*leaderOut = AI_pickFormationMoveLeaderNearCenter( airborneMembers, center );
	return leaderOut != NULL && *leaderOut != NULL;
}

void AIGroup::friend_moveFormationToPos( const Coord3D *pos, CommandSourceType cmdSource )
{
	Real dx, dy;
	Coord3D center;
	if (!getCenter( &center )) return;


	PathNode *startNode = NULL;
	PathNode *endNode = NULL;
	Coord3D endPoint = *pos;
	if (m_groundPath) {	
		// Get the start & end vectors for the path.
		Coord3D startPoint = *m_groundPath->getFirstNode()->getPosition();
		Real farEnoughSqr = sqr(PATH_DIAMETER_IN_CELLS*PATHFIND_CELL_SIZE_F);
		PathNode *node;
		for (node = m_groundPath->getFirstNode(); node; node=node->getNextOptimized()) {
			dx = node->getPosition()->x - startPoint.x;	
			dy = node->getPosition()->y - startPoint.y;
			if (dx*dx+dy*dy>farEnoughSqr) {
				startNode = node;
				break;
			}
		}
		endPoint = *m_groundPath->getLastNode()->getPosition();
		for (node = m_groundPath->getFirstNode(); node; node=node->getNextOptimized()) {
			dx = node->getPosition()->x - endPoint.x;	
			dy = node->getPosition()->y - endPoint.y;
			if (dx*dx+dy*dy>farEnoughSqr) {
				endNode = node;
			}
		}
		PathNode *tmpNode = endNode;
		while (tmpNode) {
			if (tmpNode == startNode) {
				endNode = NULL;
			}
			tmpNode = tmpNode->getNextOptimized();
		}
		if (startNode==NULL || endNode==NULL) {
			m_groundPath->deleteInstance();
			m_groundPath = NULL;
			startNode = NULL;
			endNode = NULL;
		}
	}

	if( !getPreserveFormationFacingForMove() )
	{
		dx = endPoint.x - center.x;
		dy = endPoint.y - center.y;
		const Real travelDistSqr = dx * dx + dy * dy;
		if( AI_formationTravelFacingLongEnough( travelDistSqr ) )
		{
			const Real travelFacing = AI_formationTravelFacing( &center, &endPoint );
			FormationID sharedFormationId = NO_FORMATION_ID;
			const Player *formationOwner = NULL;
			Bool oneSharedFormation = TRUE;
			std::list<Object *>::iterator facingIter;
			for( facingIter = m_memberList.begin(); facingIter != m_memberList.end(); ++facingIter )
			{
				Object *obj = *facingIter;
				if( obj == NULL )
					continue;
				if( obj->getFormationID() == NO_FORMATION_ID )
					continue;
				if( sharedFormationId == NO_FORMATION_ID )
				{
					sharedFormationId = obj->getFormationID();
					formationOwner = obj->getControllingPlayer();
				}
				else if( obj->getFormationID() != sharedFormationId )
				{
					oneSharedFormation = FALSE;
					break;
				}
			}
			if( oneSharedFormation && sharedFormationId != NO_FORMATION_ID && formationOwner != NULL )
				applyFormationAutoTravelFacingOnID( sharedFormationId, formationOwner, travelFacing );
			else
			{
				for( facingIter = m_memberList.begin(); facingIter != m_memberList.end(); ++facingIter )
				{
					Object *obj = *facingIter;
					if( obj == NULL )
						continue;
					if( obj->getFormationID() == NO_FORMATION_ID )
						continue;
					applyFormationFacingToObject( obj, travelFacing );
				}
			}
		}
	}

	FormationID airborneControllerId = NO_FORMATION_ID;
	const Player *airborneControllerOwner = NULL;
	for( std::list<Object *>::iterator acIter = m_memberList.begin(); acIter != m_memberList.end(); ++acIter )
	{
		Object *obj = *acIter;
		if( obj == NULL || obj->isEffectivelyDead() )
			continue;
		if( obj->getFormationID() == NO_FORMATION_ID )
			continue;
		if( airborneControllerId == NO_FORMATION_ID )
		{
			airborneControllerId = obj->getFormationID();
			airborneControllerOwner = obj->getControllingPlayer();
		}
		else if( obj->getFormationID() != airborneControllerId )
		{
			airborneControllerId = NO_FORMATION_ID;
			airborneControllerOwner = NULL;
			break;
		}
	}
	if( airborneControllerId != NO_FORMATION_ID && airborneControllerOwner != NULL )
		AI_tryRequestAirborneControllerMove( airborneControllerId, airborneControllerOwner, &endPoint );

	// Homogeneous jet/heli MOVE: mates use shared FORMATION_ESCORT_MOVE (live slots + facing sync).
	// Ground / mixed packs keep parallel offset waypoints (waypoint-pace).
	Object *airborneBankEscortLeader = NULL;
	const Bool useAirborneBankEscort = AI_tryPickAirborneBankEscortLeader( m_memberList, &center,
		&airborneBankEscortLeader );

	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )	
	{
		Object *theUnit = *i;
		if( theUnit == NULL || theUnit->isEffectivelyDead() )
			continue;
		if( theUnit->isDisabledByType( DISABLED_HELD ) )
			continue; // don't bother telling the occupants to move.
		AIUpdateInterface *ai = theUnit->getAIUpdateInterface();
		// a group can hold things that do not steer themselves - a formation move means nothing to them
		if (ai == NULL)
		{
			continue;
		}

		// Airborne bank escort: FORMATION_ESCORT_MOVE on shared updateFormationEscort path.
		if( useAirborneBankEscort && theUnit != airborneBankEscortLeader )
		{
			ai->startFormationEscort( airborneBankEscortLeader->getID(), FORMATION_ESCORT_MOVE, GUARDMODE_NORMAL );
			continue;
		}

		Bool isDifferentFormation = false;
		Coord2D offset;
		if (isDifferentFormation) {
			Coord3D pos = *theUnit->getPosition();
			offset.x = pos.x - center.x;
			offset.y = pos.y - center.y;
			theUnit->setFormationOffset(offset);
		}
		theUnit->getFormationOffset(&offset);
		const Bool alreadyMoving = ai->isMoving() || ai->isWaitingForPath();
		if (startNode) {
			std::vector<Coord3D> path;
			PathNode *node = startNode;
			while (node) {
				Coord3D dest = *node->getPosition();
				dest.x += offset.x;
				dest.y += offset.y;
				dest.z = AI_formationAirborneDestZ( theUnit,
					TheTerrainLogic->getGroundHeight( dest.x, dest.y ) );

				path.push_back( dest );
				if (node==endNode) break;
				node=node->getNextOptimized();
			}

			Coord3D dest = endPoint;
			dest.x += offset.x;
			dest.y += offset.y;
			dest.z = AI_formationAirborneDestZ( theUnit,
				TheTerrainLogic->getGroundHeight( dest.x, dest.y ) );

			TheAI->pathfinder()->adjustDestination(theUnit, ai->getLocomotorSet(), &dest, NULL);
			TheAI->pathfinder()->updateGoal(theUnit, &dest, LAYER_GROUND);
			path.push_back(dest);
			AI_issueFormationGroundMove( theUnit, ai, &dest, path.empty() ? NULL : &path.front(),
				(Int)path.size(), cmdSource, alreadyMoving );
		}	else {
			Coord3D dest = endPoint;
			dest.x += offset.x;
			dest.y += offset.y;
			dest.z = AI_formationAirborneDestZ( theUnit,
				TheTerrainLogic->getGroundHeight( dest.x, dest.y ) );
			AI_issueFormationGroundMove( theUnit, ai, &dest, NULL, 0, cmdSource, alreadyMoving );
		}

	}
}
//-------------------------------------------------------------------------------------------------
// Internal function for moving a group of vehicles as a column.
//

/**
 * Move to given position(s)
 */
Bool AIGroup::friend_moveVehicleToPos( const Coord3D *pos, CommandSourceType cmdSource )

{

	if (m_groundPath==NULL) return false;

	Real dx, dy;
	Coord3D center;
	if (!getCenter( &center )) return false;

	if (!m_groundPath) {
		return false;
	}

	Int numColumns = 2;


	// Get the start & end vectors for the path.
	Coord3D startPoint = *m_groundPath->getFirstNode()->getPosition();
	Real farEnoughSqr = sqr(PATH_DIAMETER_IN_CELLS*PATHFIND_CELL_SIZE_F);
	PathNode *startNode = NULL;
	PathNode *node;
	for (node = m_groundPath->getFirstNode(); node; node=node->getNextOptimized()) {
		Real dx = node->getPosition()->x - startPoint.x;	
		Real dy = node->getPosition()->y - startPoint.y;
		if (dx*dx+dy*dy>farEnoughSqr) {
			startNode = node;
			break;
		}
	}
	Coord3D endPoint = *m_groundPath->getLastNode()->getPosition();
	PathNode *endNode = NULL;		
	for (node = m_groundPath->getFirstNode(); node; node=node->getNextOptimized()) {
		Real dx = node->getPosition()->x - endPoint.x;	
		Real dy = node->getPosition()->y - endPoint.y;
		if (dx*dx+dy*dy>farEnoughSqr) {
			endNode = node;
		}
	}
	if (endNode == m_groundPath->getFirstNode()) {
		endNode = NULL;
	}
	if (startNode==NULL || endNode==NULL) {
		m_groundPath->deleteInstance();
		m_groundPath = NULL;
		return false;
	}
	
	Coord2D startVector;
	startVector.x = startNode->getPosition()->x - startPoint.x;
	startVector.y = startNode->getPosition()->y - startPoint.y;
	startVector.normalize();

	Coord2D endVector;
	endVector.x = endPoint.x - endNode->getPosition()->x;
	endVector.y = endPoint.y - endNode->getPosition()->y;
	endVector.normalize();

	Coord2D startVectorNormal;
	startVectorNormal.x = -startVector.y;
	startVectorNormal.y = startVector.x;
	startVectorNormal.normalize();

	Coord2D endVectorNormal;
	endVectorNormal.x = -endVector.y;
	endVectorNormal.y = endVector.x;
	endVectorNormal.normalize();

	Int unitsToPath = 0;
	Bool useEndVector = false;
	// Move.
	MemoryPoolObjectHolder iterHolder;
	SimpleObjectIterator *iter = newInstance(SimpleObjectIterator);
	iterHolder.hold(iter);
	MemoryPoolObjectHolder iterHolder2;
	SimpleObjectIterator *iter2 = newInstance(SimpleObjectIterator);
	iterHolder2.hold(iter2);
	PlayerType controllingPlayerType = PLAYER_COMPUTER;
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )	
	{
		if ((*i)->isDisabledByType( DISABLED_HELD ) ) 
		{
			continue; // don't bother telling the occupants to move.
		}
		if( !(*i)->isKindOf( KINDOF_VEHICLE ) )
		{	
			continue;
		}
		if( (*i)->getAI()==NULL )
		{	
			continue;
		}
		if( !(*i)->getAI()->isDoingGroundMovement() )
		{	
			continue;
		}	 
		if ((*i)->getControllingPlayer()) {
			controllingPlayerType = (*i)->getControllingPlayer()->getPlayerType();
		}
		Coord3D unitPos = *((*i)->getPosition());
		TheAI->pathfinder()->removeGoal(*i);
		Real dx, dy;
		dx = unitPos.x - center.x;
		dy = unitPos.y - center.y;
		// Sort by the dot product of normal.
		iter->insert((*i), dx*startVectorNormal.x+dy*startVectorNormal.y);
		unitsToPath++;

		// If units are closer to the end vector than the start vector, use the end vector.
		Real distToEndSqr;
		Real distToStartSqr;
		dx = unitPos.x - endPoint.x;
		dy = unitPos.y - endPoint.y;
		distToEndSqr = dx*dx + dy*dy;
		dx = unitPos.x - startPoint.x;
		dy = unitPos.y - startPoint.y;
		distToStartSqr = dx*dx + dy*dy;
		if (distToStartSqr>distToEndSqr) {
			useEndVector = true;
		}
	}

	if (unitsToPath<TheAI->getAiData()->m_minVehiclesForGroup) {
		return false;
	}

	Object *theUnit;
	if (useEndVector) {
		// resort unsing the end vector.
		startVector = endVector;
		startVectorNormal =	endVectorNormal;
		for (theUnit = iter->first(); theUnit; theUnit = iter->next()) iter2->insert(theUnit);
		iter->makeEmpty();
		for (theUnit = iter2->first(); theUnit; theUnit = iter2->next())
		{
			Coord3D unitPos = *(theUnit->getPosition());
			dx = unitPos.x - center.x;
			dy = unitPos.y - center.y;
			// Sort by the dot product of normal.
			iter->insert(theUnit, dx*startVectorNormal.x+dy*startVectorNormal.y);
		}
		iter2->makeEmpty();
	}

	iter->sort(ITER_SORTED_FAR_TO_NEAR);
	Int curIndex = 0;
	for (theUnit = iter->first(); theUnit; theUnit = iter->next())
	{
		AIUpdateInterface *ai = theUnit->getAIUpdateInterface();
		Int divisor = ((unitsToPath+1)/numColumns);
		if (divisor<1) divisor=1;
		Int columnDelta = 1-(curIndex/divisor);  // 0, 1 from left to right across column. jba.
		if (columnDelta==0) columnDelta=-1;
		divisor = ((unitsToPath+1)/3);
		if (divisor<1) divisor=1;
		Int threeColumnDelta = (curIndex/divisor);  // 0, 1, 2 from left to right across column. jba.
		threeColumnDelta = 1-threeColumnDelta; // 1, 0, -1
		if (threeColumnDelta<-1) threeColumnDelta=-1;
		if (unitsToPath<5) {
			threeColumnDelta = columnDelta;
		}

		ai->setTmpValue( (threeColumnDelta<<16)|(columnDelta&0x00ffff));
		// Sort next pass by the dot product of start vector.
		Real dx, dy;
		dx = theUnit->getPosition()->x - center.x;
		dy = theUnit->getPosition()->y - center.y;
		Int adjust = 0;
#if 0
		LocomotorPriority movePriority = LOCO_MOVES_FRONT;
		if (ai->getCurLocomotor()) {
			movePriority = ai->getCurLocomotor()->getMovePriority();
			if (movePriority == LOCO_MOVES_MIDDLE) {
				adjust = -100*PATHFIND_CELL_SIZE_F;
			} else if (movePriority == LOCO_MOVES_BACK) {
				adjust = -200*PATHFIND_CELL_SIZE_F;
			}
		}
#endif 
		iter2->insert(theUnit, adjust + dx*startVector.x + dy*startVector.y);
		curIndex++;

	}

	iter2->sort(ITER_SORTED_FAR_TO_NEAR);
	// Even out columns by priority.
	Int group;
	Int column2[3] = {0,0,0};	
	Int column3[3] = {0,0,0};	
	for (group = LOCO_MOVES_FRONT; group>=LOCO_MOVES_BACK; group--) {
		for (theUnit = iter2->first(); theUnit; theUnit = iter2->next())
		{
			AIUpdateInterface *ai = theUnit->getAIUpdateInterface();
			Int tmp = ai->getTmpValue();
#if 0
			LocomotorPriority movePriority = LOCO_MOVES_MIDDLE;
			if (ai->getCurLocomotor()) {
				movePriority = ai->getCurLocomotor()->getMovePriority();
			}
			if (group!=movePriority) continue;	
#endif 
			Int threeColumnDelta = tmp>>16;
			Int columnDelta = (Short)(tmp & 0xFFFF);

			Int i;
			Int min2 = 10000;
			Int min3 = 10000;
			for (i=0; i<3; i+=2) if (column2[i]<min2) min2 = column2[i];
			for (i=0; i<3; i++) if (column3[i]<min3) min3 = column3[i];
			Int delta = 10000;
			Int best = -1;
			for (i=0; i<3; i+=2) {
				if (column2[i]==min2) {
					Int dx = (1+columnDelta)-i;
					if (dx<0) dx = -dx;
					if (dx<delta) {
						delta = dx;
						best = i;
					}
				}
			}
			if (best >= 0) {
				column2[best]++;
				columnDelta = best-1;
			}

			delta = 10000;
			best = -1;
			for (i=0; i<3; i++) {
				if (column3[i]==min3) {
					Int dx = (1+threeColumnDelta)-i;
					if (dx<0) dx = -dx;
					if (dx<delta) {
						delta = dx;
						best = i;
					}
				}
			}
			if (best >= 0) {
				column3[best]++;
				threeColumnDelta = best-1;
			}

			if (unitsToPath<5) {
				threeColumnDelta = columnDelta;
			}
			ai->setTmpValue( (threeColumnDelta<<16)|(columnDelta&0x00ffff));
		}
	}




	curIndex = 0;
	Int columnFactor[5] = {0,0,0,0,0};
	PathfindLayerEnum layer = TheTerrainLogic->getLayerForDestination(pos);
	for (theUnit = iter2->first(); theUnit; theUnit = iter2->next())
	{
		AIUpdateInterface *ai = theUnit->getAIUpdateInterface();
		Int tmp = ai->getTmpValue();
		Int threeColumnDelta = tmp>>16;
		Int columnDelta = (Short)(tmp & 0xFFFF);
 		Int factor = columnFactor[threeColumnDelta+2];
		columnFactor[threeColumnDelta+2] = factor+1;

		std::vector<Coord3D> path;
		PathNode *node = startNode;
		PathNode *previousNode = m_groundPath->getFirstNode();
		Coord3D prevPos = *theUnit->getPosition();
		while (node) {
			Coord3D dest = *node->getPosition();
			PathNode *tmpNode;
			PathNode *nextNode=NULL;
			for (tmpNode = node->getNextOptimized(); tmpNode; tmpNode=tmpNode->getNextOptimized()) {
				Real dx = tmpNode->getPosition()->x - dest.x;	
				Real dy = tmpNode->getPosition()->y - dest.y;
				if (dx*dx+dy*dy>farEnoughSqr) {
					nextNode = tmpNode;
					break;
				}
			}
			if (nextNode==NULL) break;
			Coord2D cornerVectorNormal;
			cornerVectorNormal.y = nextNode->getPosition()->x - previousNode->getPosition()->x;
			cornerVectorNormal.x = -(nextNode->getPosition()->y - previousNode->getPosition()->y);
			cornerVectorNormal.normalize();

			Coord2D cornerVector;
			cornerVector.x = nextNode->getPosition()->x - previousNode->getPosition()->x;
			cornerVector.y = nextNode->getPosition()->y - previousNode->getPosition()->y;

			Real offset = PATHFIND_CELL_SIZE_F*1.5f;
			dest.x += offset * columnDelta * cornerVectorNormal.x;
			dest.y += offset * columnDelta * cornerVectorNormal.y;
 			if (factor&1) {
				dest.x += 0.5f*PATHFIND_CELL_SIZE_F * cornerVectorNormal.x;
				dest.y += 0.5f*PATHFIND_CELL_SIZE_F * cornerVectorNormal.y;
			} else {
				dest.x -= 0.5f*PATHFIND_CELL_SIZE_F * cornerVectorNormal.x;
				dest.y -= 0.5f*PATHFIND_CELL_SIZE_F * cornerVectorNormal.y;
			}

			Coord2D curVector;
			curVector.x = dest.x-prevPos.x;
			curVector.y = dest.y-prevPos.y;
			clampToMap(&dest, controllingPlayerType);
			// Make sure that this dest is going in the same direction as the vector.
			if (cornerVector.x*curVector.x + cornerVector.y*curVector.y > 0) {
				path.push_back( dest );
				prevPos = dest;
			}

			node=node->getNextOptimized();

			for (tmpNode = previousNode->getNextOptimized(); tmpNode && tmpNode!=node; tmpNode=tmpNode->getNextOptimized()) {
				Real dx = tmpNode->getPosition()->x - node->getPosition()->x;	
				Real dy = tmpNode->getPosition()->y - node->getPosition()->y;
				if (dx*dx+dy*dy>farEnoughSqr) {
					previousNode = tmpNode;
				}
			}
		}

		Coord3D dest = *pos;
		if (threeColumnDelta<-3) threeColumnDelta=-3;
		if (threeColumnDelta>3) threeColumnDelta=3;
		Real offset = PATHFIND_CELL_SIZE_F*3.2f;
		if (unitsToPath<5) {
			offset = PATHFIND_CELL_SIZE_F*1.5f;
		}
		dest.x += offset * threeColumnDelta * endVectorNormal.x;
		dest.y += offset * threeColumnDelta * endVectorNormal.y;
		if (factor&1) {
			dest.x += PATHFIND_CELL_SIZE_F * endVectorNormal.x;
			dest.y += PATHFIND_CELL_SIZE_F * endVectorNormal.y;
		}
#if 0
		LocomotorPriority movePriority = LOCO_MOVES_MIDDLE;
		if (ai->getCurLocomotor()) {
			movePriority = ai->getCurLocomotor()->getMovePriority();
		}
		Int delta = movePriority - LOCO_MOVES_FRONT;
		dest.x += delta*PATHFIND_CELL_SIZE_F*endVector.x;
		dest.y += delta*PATHFIND_CELL_SIZE_F*endVector.y;
#endif
		dest.x -= factor*offset*endVector.x;
		dest.y -= factor*offset*endVector.y;
		dest.z = TheTerrainLogic->getLayerHeight( dest.x, dest.y, layer );

		while (path.size()>0) {
			Coord2D curVector;
			prevPos = path[path.size()-1];
			curVector.x = dest.x-prevPos.x;
			curVector.y = dest.y-prevPos.y;

			// Make sure that this dest is going in the same direction as the vector.
			if (endVector.x*curVector.x + endVector.y*curVector.y <= 0) {
				path.pop_back();
			}	else {
				break;
			}
		}
		clampToMap(&dest, controllingPlayerType);
		TheAI->pathfinder()->adjustDestination(theUnit, ai->getLocomotorSet(), &dest, NULL);
		TheAI->pathfinder()->updateGoal(theUnit, &dest, LAYER_GROUND);
		path.push_back(dest);
		ai->aiFollowPath( &path, NULL, cmdSource );
	}
	return true;
}

//-------------------------------------------------------------------------------------------------
// AI Command Interface implementation for AIGroup
//
const Int STD_WAYPOINT_CLAMP_MARGIN = ( PATHFIND_CELL_SIZE_F * 4.0f );
const Int STD_AIRCRAFT_EXTRA_MARGIN = ( PATHFIND_CELL_SIZE_F * 10.0f );

void clampWaypointPosition( Coord3D &position, Int margin )
{
	Region3D mapExtent;
	TheTerrainLogic->getExtent(&mapExtent);
  
  // trim some fat off of all sides,
  mapExtent.hi.x -= margin;
  mapExtent.hi.y -= margin;
  mapExtent.lo.x += margin;
  mapExtent.lo.y += margin;

	if ( mapExtent.isInRegionNoZ( &position ) == FALSE )
  {
    if ( position.x > mapExtent.hi.x )
      position.x = mapExtent.hi.x;
    else if ( position.x < mapExtent.lo.x )
      position.x = mapExtent.lo.x;

    if ( position.y > mapExtent.hi.y )
      position.y = mapExtent.hi.y;
    else if ( position.y < mapExtent.lo.y )
      position.y = mapExtent.lo.y;

    position.z = TheTerrainLogic->getGroundHeight( position.x, position.y );
  }
}


/** One member of a group being handed a lane, and where it stands across the direction the group is
		about to travel in.  Only groupMoveToPosition builds these, and only for as long as it takes to
		sort them. */
struct LaneSeed
{
	Object*	obj;
	Real		lat;
};

/** Sort members left to right across the group.  Object id breaks a tie, so two units standing on
		exactly the same line still get the same two lanes on every machine in a network game - the
		positions are identical everywhere but the order they arrive in is not. */
static Bool laneSeedIsLeftOf( const LaneSeed& a, const LaneSeed& b )
{
	if (a.lat != b.lat)
		return a.lat < b.lat;
	return a.obj->getID() < b.obj->getID();
}

/** How many lanes the road under a group actually carries, and where the middle of them sits.

		The count used to come from a fixed reference width - the widest answer the probe can give,
		regardless of the ground - and it was wrong in both directions.  On a lane road it handed a
		dozen tanks a dozen lanes, every one of them wider than the road, and the band then cut every
		one of them back to the same two edges: a group pressed into two files against the verges with
		nothing down the middle.  On open country it stopped at whatever the reference happened to be
		while the field went on.  Two probes at the group's own feet, one each side, cost sixteen cell
		lookups apiece and are taken once per order.

		`bias` comes back as the offset of the middle of the drivable span from the centre line, which
		is what keeps a route running along a wall from spreading into the wall: the room is measured
		separately on the two sides and the lanes are laid out in the room that exists. */
/** Ground members take their goals from one flood out of the clicked cell.  Airborne ones used to
		take the click itself, every one of them, and nothing pushes two hovering helicopters apart:
		six Comanches sent to one point ended up rotor inside rotor.  They are laid out on rings round
		the click instead, one in the middle and six to a ring after that, spaced by the widest body
		among them so the discs clear each other.  The member nearest the click takes the middle and
		the rest fill outwards, so the one already there does not cross the group to reach a ring. */
static void spreadAirborneGoals( const Coord3D& clicked, const std::vector<Object *>& members,
																 std::vector<Coord3D>& goals )
{
	// A helicopter's rotor disc is wider than the body its geometry describes, so the clearance is
	// measured in bodies and taken from the picture: at 2.4 the fuselages cleared and the discs still
	// cut through each other, at 4 six Comanches sit apart.
	const Real AIRBORNE_BODY_CLEARANCE = 4.0f;
	const Int AIRBORNE_SLOTS_PER_RING = 6;

	const Int count = (Int)members.size();
	goals.assign( count, clicked );
	if (count < 2)
		return;

	Real spacing = 0.0f;
	for (Int i = 0; i < count; i++)
	{
		const Real body = members[ i ]->getGeometryInfo().getBoundingCircleRadius();
		if (body > spacing)
			spacing = body;
	}
	spacing *= AIRBORNE_BODY_CLEARANCE;
	if (spacing < 1.0f)
		return;

	// nearest the click first, so the slot in the middle goes to whoever has least distance to give up
	std::vector<LaneSeed> order;
	for (Int i = 0; i < count; i++)
	{
		LaneSeed seed;
		seed.obj = members[ i ];
		const Coord3D *at = members[ i ]->getPosition();
		// squared: this is only ever sorted on, and the order is the same either way
		seed.lat = sqr( at->x - clicked.x ) + sqr( at->y - clicked.y );
		order.push_back( seed );
	}
	std::sort( order.begin(), order.end(), laneSeedIsLeftOf );

	for (Int placed = 0; placed < count; placed++)
	{
		Int ring = 0;
		Int taken = 1;												// the middle slot
		Int firstOfRing = 0;
		while (placed >= taken)
		{
			++ring;
			firstOfRing = taken;
			taken += AIRBORNE_SLOTS_PER_RING * ring;
		}

		Coord3D goal = clicked;
		if (ring > 0)
		{
			const Int slots = AIRBORNE_SLOTS_PER_RING * ring;
			const Real angle = 2.0f * PI * (Real)(placed - firstOfRing) / (Real)slots;
			goal.x += Cos( angle ) * spacing * (Real)ring;
			goal.y += Sin( angle ) * spacing * (Real)ring;
		}

		for (Int i = 0; i < count; i++)
		{
			if (members[ i ] == order[ placed ].obj)
			{
				goals[ i ] = goal;
				break;
			}
		}
	}
}

static Int crowdRoadLanes( Object *probe, const Coord3D& center, const Coord2D& dir, Real spacing,
													 Real *bias )
{
	Coord3D from = center;
	from.z = TheTerrainLogic->getGroundHeight( from.x, from.y );

	Coord2D left, right;
	left.x = -dir.y;	left.y = dir.x;
	right.x = dir.y;	right.y = -dir.x;

	Pathfinder *pf = TheAI->pathfinder();
	const LocomotorSet& locoSet = probe->getAIUpdateInterface()->getLocomotorSet();
	const PathfindLayerEnum layer = probe->getLayer();
	const Real leftRoom = pf->laneExtent( probe, locoSet, layer, &from, &left );
	const Real rightRoom = pf->laneExtent( probe, locoSet, layer, &from, &right );

	*bias = (leftRoom - rightRoom) * 0.5f;

	// the cap is CROWD_MAX_LANES and it is not the ground's opinion: see the comment on it
	return Crowd_laneCount( leftRoom + rightRoom, spacing, 0 );
}

/** Take a member out of the crowd march.  A slot survives a repath - that is the whole point of it,
		or a group that repaths mid-march loses its formation for the rest of the trip - so the only
		thing that ends one is the next order, and this is where an order that hands out no lanes says
		so.  Without it a unit ordered somewhere on its own would still be riding a lane it was given
		as part of a group that no longer exists. */
static void crowdClearLanes( std::list<Object *>& members )
{
	for (std::list<Object *>::iterator it = members.begin(); it != members.end(); ++it)
	{
		AIUpdateInterface *ai = (*it)->getAIUpdateInterface();
		if (ai != NULL)
			ai->clearCrowdLane();
	}
}

/** Hand every member of a group the distance it should sit off the centre of the road, for the
		crowd model only.

		groupMoveToPosition does the same arithmetic inline because it also has to feed the older
		lane share (setPendingLane).  Everything else that marches a group - tighten, attack-move,
		and the waypoint follow a wave actually leaves on - comes through here.  A unit with no lane
		is a unit crowdSteer returns out of on its first line. */
static void crowdSeedLanes( std::list<Object *>& members, const Coord3D& center, const Coord3D *pos )
{
	crowdClearLanes( members );		// whatever this order hands out replaces the last one entirely

	Coord2D dir;
	dir.x = pos->x - center.x;
	dir.y = pos->y - center.y;
	if (dir.length() <= 1.0f)
		return;					// a group already standing on its destination has no direction to spread across
	dir.normalize();

	std::vector<LaneSeed> across;
	Real spacing = 0.0f;
	Object *widest = NULL;
	for (std::list<Object *>::iterator it = members.begin(); it != members.end(); ++it)
	{
		Object *o = *it;
		if (o->getAIUpdateInterface() == NULL || o->isKindOf( KINDOF_IMMOBILE ))
			continue;

		LaneSeed seed;
		seed.obj = o;
		seed.lat = (o->getPosition()->x - center.x) * -dir.y
						 + (o->getPosition()->y - center.y) * dir.x;
		across.push_back( seed );

		const Real body = 2.0f * o->getGeometryInfo().getBoundingCircleRadius();
		if (body > spacing)
		{
			spacing = body;
			widest = o;			// the road is measured for the biggest body in the group, not an average one
		}
	}

	spacing *= 1.15f;

	const Int count = (Int)across.size();
	if (count < 2 || spacing < 0.001f)
		return;

	std::sort( across.begin(), across.end(), laneSeedIsLeftOf );

	Real bias = 0.0f;
	Int lanes = crowdRoadLanes( widest, center, dir, spacing, &bias );
	if (lanes > count) lanes = count;		// never more lanes than bodies to put in them

	for (Int i = 0; i < count; i++)
	{
		const Int lane = (i * lanes) / count;
		const Real offset = bias + ((Real)lane - (Real)(lanes - 1) * 0.5f) * spacing;
		across[i].obj->getAIUpdateInterface()->setPendingCrowdLat( offset );
		across[i].obj->getAIUpdateInterface()->setPendingCrowdLane( i, count, spacing );
	}

	if (TheGlobalData->m_showLanes)
		DEBUG_LOG(("SHOWLANES crowdSeedLanes: members=%d lanes=%d spacing=%.1f bias=%.1f\n",
			count, lanes, spacing, bias));
}

/** Where a waypoint-follow should spread across.  doWaves parks the team, then asks for the closest
		point on the approach path, which is often under their feet: crowdSeedLanes then sees no
		direction and hands nobody a lane.  The first link is the next point they will actually drive
		at. */
static const Coord3D *crowdWaypointAim( const Coord3D& center, const Waypoint *way )
{
	if (way == NULL)
		return NULL;
	const Coord3D *pos = way->getLocation();
	Coord2D d;
	d.x = pos->x - center.x;
	d.y = pos->y - center.y;
	if (d.length() > 1.0f)
		return pos;
	if (way->getNumLinks() > 0)
	{
		const Waypoint *next = way->getLink( 0 );
		if (next != NULL)
			return next->getLocation();
	}
	return pos;
}

static void crowdSeedLanesAlongWaypoint( AIGroup *group, std::list<Object *>& members, const Waypoint *way )
{
	if (group == NULL || way == NULL)
		return;
	/* A waypoint path in a mission is a route a scripter drew, down a road between what the cinematic
		 puts on either side of it.  With a lane each, China's parade fanned out 80 feet across the road and
		 off it, so the team drives its own offsets, as in EA's game. */
	if (TheGameLogic->isInSinglePlayerGame())
		return;
	Coord2D min, max;
	Coord3D center;
	group->getMinMaxAndCenter( &min, &max, &center );
	crowdSeedLanes( members, center, crowdWaypointAim( center, way ) );
}

/** The member whose feet decide a tunnel shortcut for the group (TunnelTracker::findTunnelShortcut):
		the first that moves at all, since a selection can hold a structure. */
static const Object *tunnelWalker( const std::list<Object *> &members )
{
	for( std::list<Object *>::const_iterator it = members.begin(); it != members.end(); ++it )
		if( (*it)->getAI() != NULL && !(*it)->isKindOf( KINDOF_IMMOBILE ) )
			return *it;
	return NULL;
}

static Int countLivingFormationMembers( FormationID id, const Player *owner )
{
	if( id == NO_FORMATION_ID || owner == NULL )
		return 0;

	Int count = 0;
	for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
	{
		if( obj->getFormationID() != id )
			continue;
		if( obj->getControllingPlayer() != owner )
			continue;
		if( obj->isEffectivelyDead() )
			continue;
		if( obj->getAIUpdateInterface() == NULL )
			continue;
		count++;
	}
	return count;
}

struct PlayerFormationContext
{
	FormationID sharedId;
	Player *owner;
	Int livingCount;
	Int selectedInFormation;
	Bool isFullFormation;
};

static Bool buildPlayerFormationContext( const std::list<Object *> &members, PlayerFormationContext *out )
{
	if( out == NULL )
		return FALSE;

	out->sharedId = NO_FORMATION_ID;
	out->owner = NULL;
	out->livingCount = 0;
	out->selectedInFormation = 0;
	out->isFullFormation = FALSE;

	std::vector<FormationID> ids;
	for( std::list<Object *>::const_iterator gi = members.begin(); gi != members.end(); ++gi )
	{
		Object *obj = *gi;
		if( obj->isDisabledByType( DISABLED_HELD ) )
			continue;
		if( obj->getAIUpdateInterface() == NULL )
			continue;
		if( out->owner == NULL )
			out->owner = obj->getControllingPlayer();
		ids.push_back( obj->getFormationID() );
	}

	out->sharedId = AI_sharedFormationID( ids.empty() ? NULL : &ids.front(), (Int)ids.size() );
	if( out->sharedId == NO_FORMATION_ID || out->owner == NULL )
		return FALSE;

	out->livingCount = countLivingFormationMembers( out->sharedId, out->owner );
	for( std::list<Object *>::const_iterator gi = members.begin(); gi != members.end(); ++gi )
	{
		Object *obj = *gi;
		if( obj->isDisabledByType( DISABLED_HELD ) )
			continue;
		if( obj->getAIUpdateInterface() == NULL )
			continue;
		if( obj->getFormationID() == out->sharedId )
			out->selectedInFormation++;
	}

	out->isFullFormation = ( out->livingCount > 0 && out->selectedInFormation >= out->livingCount );
	return TRUE;
}

static Object *pickFormationPrimaryNearClick( const std::list<Object *> &members, FormationID sharedId,
	const Coord3D *click )
{
	Object *primary = NULL;
	Real bestDistSqr = 0.0f;
	for( std::list<Object *>::const_iterator gi = members.begin(); gi != members.end(); ++gi )
	{
		Object *obj = *gi;
		if( obj->isDisabledByType( DISABLED_HELD ) )
			continue;
		if( obj->getFormationID() != sharedId )
			continue;
		if( obj->getAIUpdateInterface() == NULL )
			continue;
		const Coord3D unitPos = *obj->getPosition();
		const Real dx = unitPos.x - click->x;
		const Real dy = unitPos.y - click->y;
		const Real distSqr = dx * dx + dy * dy;
		if( primary == NULL || distSqr < bestDistSqr )
		{
			primary = obj;
			bestDistSqr = distSqr;
		}
	}
	return primary;
}

static void formationDestAtPrimaryClick( const Coord3D *click, Object *primary, Object *unit, Coord3D *destOut )
{
	Coord2D primaryOffset;
	Coord2D mateOffset;
	primary->getFormationOffset( &primaryOffset );
	unit->getFormationOffset( &mateOffset );
	Real facing = primary->getFormationFacing();
	AI_formationDestFromPrimary( click, &primaryOffset, &mateOffset, facing, destOut );
	destOut->z = AI_formationAirborneDestZ( unit,
		TheTerrainLogic->getGroundHeight( destOut->x, destOut->y ) );
}

static void maybeApplyFormationTravelFacingAtClick( FormationID sharedId, Player *owner, const Coord3D *click )
{
	if( sharedId == NO_FORMATION_ID || owner == NULL || click == NULL )
		return;

	Coord3D center;
	if( !AI_formationImpliedCenter( sharedId, owner, &center ) )
	{
		Int count = 0;
		center.zero();
		for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
		{
			if( obj->getFormationID() != sharedId )
				continue;
			if( obj->getControllingPlayer() != owner )
				continue;
			if( obj->isEffectivelyDead() )
				continue;
			const Coord3D *pos = obj->getPosition();
			center.x += pos->x;
			center.y += pos->y;
			center.z += pos->z;
			++count;
		}
		if( count == 0 )
			return;
		center.x /= count;
		center.y /= count;
		center.z /= count;
	}

	const Real dx = click->x - center.x;
	const Real dy = click->y - center.y;
	if( !AI_formationTravelFacingLongEnough( dx * dx + dy * dy ) )
		return;

	applyFormationAutoTravelFacingOnID( sharedId, owner, AI_formationTravelFacing( &center, click ) );
}

static void startFormationEscortOnUnselectedMates( AIGroup *group, const PlayerFormationContext *ctx,
	Object *primary, FormationEscortKind kind, GuardMode guardMode )
{
	if( primary == NULL || ctx == NULL )
		return;

	for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
	{
		if( obj == primary )
			continue;
		if( obj->getFormationID() != ctx->sharedId )
			continue;
		if( obj->getControllingPlayer() != ctx->owner )
			continue;
		if( obj->isEffectivelyDead() )
			continue;
		if( group->isMember( obj ) )
			continue;

		AIUpdateInterface *mateAI = obj->getAIUpdateInterface();
		if( mateAI )
			mateAI->startFormationEscort( primary->getID(), kind, guardMode );
	}
}

static void issueLivingFormationMembersAtPrimaryClick( FormationID sharedId, Player *owner, const Coord3D *click,
	Object *primary, CommandSourceType cmdSource )
{
	AI_tryRequestAirborneControllerMove( sharedId, owner, click );

	for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
	{
		if( obj->getFormationID() != sharedId )
			continue;
		if( obj->getControllingPlayer() != owner )
			continue;
		if( obj->isEffectivelyDead() )
			continue;
		if( obj->isDisabledByType( DISABLED_HELD ) )
			continue;
		if( obj->isKindOf( KINDOF_IMMOBILE ) )
			continue;
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai == NULL )
			continue;

		TheAI->pathfinder()->removeGoal( obj );

		Coord3D dest = *click;
		if( obj != primary )
			formationDestAtPrimaryClick( click, primary, obj, &dest );
		TheAI->pathfinder()->adjustDestination( obj, ai->getLocomotorSet(), &dest, NULL );

		const Bool alreadyMoving = ai->isMoving() || ai->isWaitingForPath();
		AI_issueFormationGroundMove( obj, ai, &dest, NULL, 0, cmdSource, alreadyMoving );
	}
}

/** Alt/queued path-append for Create Formation: offset dests for every living mate; keep FormationID. */
static void issueLivingFormationMembersWaypointAppend( FormationID sharedId, Player *owner, const Coord3D *click,
	Object *primary, CommandSourceType cmdSource )
{
	for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
	{
		if( obj->getFormationID() != sharedId )
			continue;
		if( obj->getControllingPlayer() != owner )
			continue;
		if( obj->isEffectivelyDead() )
			continue;
		if( obj->isDisabledByType( DISABLED_HELD ) )
			continue;
		if( obj->isKindOf( KINDOF_IMMOBILE ) )
			continue;
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai == NULL )
			continue;

		Coord3D dest = *click;
		if( obj != primary )
			formationDestAtPrimaryClick( click, primary, obj, &dest );
		TheAI->pathfinder()->adjustDestination( obj, ai->getLocomotorSet(), &dest, NULL );
		ai->aiFollowPathAppend( &dest, cmdSource );
	}
}

static void issueDestToSelectedFormationMembers( const std::list<Object *> &members, FormationID sharedId,
	const Coord3D *click, Object *primary, CommandSourceType cmdSource, Bool attackMove, Int maxShotsToFire )
{
	for( std::list<Object *>::const_iterator gi = members.begin(); gi != members.end(); ++gi )
	{
		Object *obj = *gi;
		if( obj == NULL || obj->isEffectivelyDead() )
			continue;
		if( obj->isDisabledByType( DISABLED_HELD ) )
			continue;
		if( obj->isKindOf( KINDOF_IMMOBILE ) )
			continue;
		if( obj->getFormationID() != sharedId )
			continue;
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai == NULL )
			continue;

		TheAI->pathfinder()->removeGoal( obj );

		Coord3D dest = *click;
		if( obj != primary )
			formationDestAtPrimaryClick( click, primary, obj, &dest );
		TheAI->pathfinder()->adjustDestination( obj, ai->getLocomotorSet(), &dest, NULL );

		const Bool alreadyMoving = ai->isMoving() || ai->isWaitingForPath();
		if( attackMove && obj->isAbleToAttack() )
			ai->aiAttackMoveToPosition( &dest, maxShotsToFire, cmdSource );
		else
			AI_issueFormationGroundMove( obj, ai, &dest, NULL, 0, cmdSource, alreadyMoving );
	}
}

static Bool issuePartialFormationPlayerOrder( AIGroup *group, std::list<Object *> &members,
	const Coord3D *click, CommandSourceType cmdSource, Bool attackMove, Int maxShotsToFire, Bool asGuard,
	GuardMode guardMode )
{
	PlayerFormationContext ctx;
	if( !buildPlayerFormationContext( members, &ctx ) || ctx.isFullFormation )
		return FALSE;

	Object *primary = pickFormationPrimaryNearClick( members, ctx.sharedId, click );
	if( primary == NULL )
		return FALSE;

	crowdClearLanes( members );

	if( attackMove )
	{
		// Fixed-point attack-move: offset dests for every living mate (no FORMATION_ESCORT_MOVE).
		for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
		{
			if( obj->getFormationID() != ctx.sharedId )
				continue;
			if( obj->getControllingPlayer() != ctx.owner )
				continue;
			if( obj->isEffectivelyDead() )
				continue;
			if( obj->isDisabledByType( DISABLED_HELD ) )
				continue;
			if( obj->isKindOf( KINDOF_IMMOBILE ) )
				continue;
			AIUpdateInterface *ai = obj->getAIUpdateInterface();
			if( ai == NULL )
				continue;

			TheAI->pathfinder()->removeGoal( obj );
			Coord3D dest = *click;
			if( obj != primary )
				formationDestAtPrimaryClick( click, primary, obj, &dest );
			TheAI->pathfinder()->adjustDestination( obj, ai->getLocomotorSet(), &dest, NULL );
			if( obj->isAbleToAttack() )
				ai->aiAttackMoveToPosition( &dest, maxShotsToFire, cmdSource );
			else
			{
				const Bool alreadyMoving = ai->isMoving() || ai->isWaitingForPath();
				AI_issueFormationGroundMove( obj, ai, &dest, NULL, 0, cmdSource, alreadyMoving );
			}
		}
	}
	else if( asGuard )
	{
		for( std::list<Object *>::const_iterator gi = members.begin(); gi != members.end(); ++gi )
		{
			Object *obj = *gi;
			if( obj->isDisabledByType( DISABLED_HELD ) )
				continue;
			if( obj->getFormationID() != ctx.sharedId )
				continue;
			AIUpdateInterface *ai = obj->getAIUpdateInterface();
			if( ai == NULL )
				continue;

			Coord3D dest = *click;
			if( obj != primary )
				formationDestAtPrimaryClick( click, primary, obj, &dest );
			ai->aiGuardPosition( &dest, guardMode, cmdSource );
		}
		startFormationEscortOnUnselectedMates( group, &ctx, primary, FORMATION_ESCORT_GUARD, guardMode );
	}
	else
	{
		if( !group->getPreserveFormationFacingForMove() )
			maybeApplyFormationTravelFacingAtClick( ctx.sharedId, ctx.owner, click );
		issueLivingFormationMembersAtPrimaryClick( ctx.sharedId, ctx.owner, click, primary, cmdSource );
	}

	orderNexusFollowers( members, group );
	return TRUE;
}

static void issueFullFormationMembersAtClick( FormationID sharedId, Player *owner, const Coord3D *click,
	CommandSourceType cmdSource, Bool attackMove, Int maxShotsToFire, Bool asGuard, GuardMode guardMode )
{
	maybeApplyFormationTravelFacingAtClick( sharedId, owner, click );

	for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
	{
		if( obj->getFormationID() != sharedId )
			continue;
		if( obj->getControllingPlayer() != owner )
			continue;
		if( obj->isEffectivelyDead() )
			continue;
		if( obj->isDisabledByType( DISABLED_HELD ) )
			continue;
		if( obj->isKindOf( KINDOF_IMMOBILE ) )
			continue;
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai == NULL )
			continue;

		Coord2D offset;
		obj->getFormationOffset( &offset );
		Coord3D dest = *click;
		dest.x += offset.x;
		dest.y += offset.y;
		dest.z = AI_formationAirborneDestZ( obj, TheTerrainLogic->getGroundHeight( dest.x, dest.y ) );
		TheAI->pathfinder()->adjustDestination( obj, ai->getLocomotorSet(), &dest, NULL );

		const Bool alreadyMoving = ai->isMoving() || ai->isWaitingForPath();
		if( asGuard )
			ai->aiGuardPosition( &dest, guardMode, cmdSource );
		else if( attackMove && obj->isAbleToAttack() )
			ai->aiAttackMoveToPosition( &dest, maxShotsToFire, cmdSource );
		else
			AI_issueFormationGroundMove( obj, ai, &dest, NULL, 0, cmdSource, alreadyMoving );
	}
}

/**
 * Move to given position(s)
 */
void AIGroup::groupMoveToPosition( const Coord3D *p_posIn, Bool addWaypoint, CommandSourceType cmdSource )
{

  Coord3D position = *p_posIn;
  Coord3D *pos = &position;

	Bool didInfantry = false;
	Bool didVehicles = false;
	// compute current centroid of the team
	Coord3D center;
	Coord2D min;
	Coord2D max;
	Coord3D dest;
	Bool tightenGroup = FALSE;
	Bool forceFormationMove = FALSE;

	if( cmdSource == CMD_FROM_PLAYER && addWaypoint )
	{
		PlayerFormationContext pfCtx;
		if( buildPlayerFormationContext( m_memberList, &pfCtx ) )
		{
			Object *primary = pickFormationPrimaryNearClick( m_memberList, pfCtx.sharedId, pos );
			if( primary != NULL )
			{
				issueLivingFormationMembersWaypointAppend( pfCtx.sharedId, pfCtx.owner, pos, primary, cmdSource );
				orderNexusFollowers( m_memberList, this );
				return;
			}
		}
	}

	if( cmdSource == CMD_FROM_PLAYER && !addWaypoint )
	{
		PlayerFormationContext pfCtx;
		if( buildPlayerFormationContext( m_memberList, &pfCtx ) )
		{
			if( !pfCtx.isFullFormation )
			{
				if( issuePartialFormationPlayerOrder( this, m_memberList, pos, cmdSource, FALSE, 0, FALSE,
							GUARDMODE_NORMAL ) )
					return;
			}
			else
			{
				forceFormationMove = TRUE;
			}
		}
	}

	Bool isFormation = getMinMaxAndCenter( &min, &max, &center ) || forceFormationMove;
	// a queued waypoint moves the members by their own offsets, which holds the shape anyway, so the
	// formation the player made survives it instead of being dropped by the first alt-click.
	// Belt: single-select still carries FormationID even when getMinMaxAndCenter returns false (count<2).
	Bool anySelectedFormed = FALSE;
	if( addWaypoint && !isFormation )
	{
		for( std::list<Object *>::const_iterator fi = m_memberList.begin(); fi != m_memberList.end(); ++fi )
		{
			if( *fi != NULL && (*fi)->getFormationID() != NO_FORMATION_ID )
			{
				anySelectedFormed = TRUE;
				break;
			}
		}
	}
	const Bool keepFormation = addWaypoint && ( isFormation || anySelectedFormed );
	if (addWaypoint)
  {
    isFormation = false;
  }

	//
	// A player's move order means "everybody go there", and with a big selection the group
	// machinery was answering a different question. friend_moveInfantryToPos walks the group down
	// one shared path in three or five columns, and computeIndividualDestination keeps each
	// member's offset from the group centroid (normalized to a fixed radius, so a wide selection
	// lands strung out on an arc): two hundred units asked to attack-move drew a line instead of
	// arriving, and with three hundred most of them never got a workable goal cell at all.
	//
	// So the point itself is the goal for every member. Pathfinder::floodGroupGoals hands out the
	// free cells round it, the middle to whoever gets there first and the edge to the slow, and stops
	// at a cliff; a member it cannot place falls back to its move state's own spiral. They pile onto
	// the spot instead of holding a shape. Explicit formations - the ones the player asked for by name - still keep
	// theirs, and the AI still moves its teams the old way.
	//
	// A queued waypoint (alt-click) is the exception, and it has to be: the whole thing rests on the
	// move state finding a free cell near the spot, and AIFollowPathState only adjusts the *last*
	// point of the path - every point before it is driven at exactly as given
	// (setAdjustsDestination(false), AIStates.cpp:3398). Handing a dozen tanks the same intermediate
	// cell means eleven of them never arrive at it and the queue stops there, which is a group that
	// walks to the first waypoint and stands. So a queued point keeps each member's own offset.
	const Bool gatherOnPoint = ( cmdSource == CMD_FROM_PLAYER && !isFormation && !addWaypoint );

	/* The group path and the orders that ride on it, timed: it is one search plus a move order for
		 every member, all of it inside the one logic frame the order arrives on, and a skirmish AI
		 team taking an approach path is the slowest frame left in a four-player match. */
#ifdef DEBUG_LOGGING
	Int64 corridorStart, corridorEnd, corridorFreq;
	corridorStart = Clock_Ticks();
#endif
	if (!addWaypoint && !isFormation && !gatherOnPoint) {
		friend_computeGroundPath(pos, cmdSource);
		didInfantry = friend_moveInfantryToPos(pos, cmdSource);
		didVehicles = friend_moveVehicleToPos(pos, cmdSource);
	}
#ifdef DEBUG_LOGGING
	corridorEnd = Clock_Ticks();
	corridorFreq = Clock_Ticks_Per_Second();
	const Real corridorMS = corridorFreq > 0
		? (Real)((double)(corridorEnd - corridorStart) * 1000.0 / (double)corridorFreq) : 0.0f;
#endif
	if (m_dirty)
		recompute();

	std::list<Object *>::iterator i;
	if( !isFormation && !gatherOnPoint && cmdSource == CMD_FROM_PLAYER && TheGlobalData->m_groupMoveClickToGatherFactor > 0.0f )
	{
		ScaleRect2D( &min, &max, TheGlobalData->m_groupMoveClickToGatherFactor );

		if( Coord3DInsideRect2D( pos, &min, &max ) )
		{
			tightenGroup = TRUE;
		}
	}

  Real extraMargin = 0.0f;

	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )	
	{
    const Object *groupMember = (*i);

    if ( groupMember->isKindOf( KINDOF_PRODUCED_AT_HELIPAD ) )//helicopter
    {
      if( !forceFormationMove )
        isFormation = FALSE;
      extraMargin = MAX( extraMargin, groupMember->getGeometryInfo().getMajorRadius() );
    }
    else if ( groupMember->isKindOf( KINDOF_AIRCRAFT ) )// fixed wing aircraft only
    {
			if ( groupMember->getAI() && groupMember->getAI()->isDoingGroundMovement() == FALSE ) //if unit is airborne
      {
				tightenGroup = FALSE;	// Don't tighten aircraft.  It is a bad idea. jba.
				if( !forceFormationMove )
					isFormation = FALSE;//then keep spread formation after move
      }

      extraMargin = MAX( extraMargin, STD_AIRCRAFT_EXTRA_MARGIN );
		}
	} 
  
  Int margin = STD_WAYPOINT_CLAMP_MARGIN + extraMargin;
  clampWaypointPosition( position, margin );

  


	if (tightenGroup)
	{
		isFormation = false;
		if (!addWaypoint) {
			Int dx = (max.x-min.x)/PATHFIND_CELL_SIZE_F;
			Int dy = (max.x-min.x)/PATHFIND_CELL_SIZE_F;	// retail typo kept on purpose: fixing it gathers groups far more often, which players read as wrong paths
			Int cells = (dx*dy);
			if (cells<2000) {
				groupTightenToPosition(pos, false, cmdSource);
				return;
			}
		}
	}

	if (isFormation) {
		friend_computeGroundPath(pos, cmdSource);
		friend_moveFormationToPos(pos, cmdSource);
		return;
	}

	// Move.
	MemoryPoolObjectHolder iterHolder;
	SimpleObjectIterator *iter = newInstance(SimpleObjectIterator);
	iterHolder.hold(iter);
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )	
	{
		Real dx, dy;
		if ((*i)->isDisabledByType( DISABLED_HELD ) ) 
		{
			continue; // don't bother telling the occupants to move.
		}
		if( (*i)->isKindOf( KINDOF_IMMOBILE ) )
		{	
			continue;
		}
		if( (*i)->getAI()==NULL )
		{	
			continue;
		}
		if ((*i)->isKindOf(KINDOF_INFANTRY) && didInfantry) {
			continue;
		}
		if (followsNexusInGroup( *i, this ))
		{
			continue;		// it walks its place around the nexus, ordered after the loop below
		}
		if ((*i)->isKindOf(KINDOF_VEHICLE) && didVehicles) 
		{
			if( (*i)->getAI()->isDoingGroundMovement() )
			{	
				Object *obj = (*i);
				if( !obj->isKindOf( KINDOF_CLIFF_JUMPER ) )
				{
					//Not a cliff-jumper-offer unit.
					continue;
				}
			}	 
		}
		Coord3D unitPos = *((*i)->getPosition());
		TheAI->pathfinder()->removeGoal(*i);
		dx = unitPos.x - pos->x;
		dy = unitPos.y - pos->y;
		// adjust so units are sorted first by move priority.
		Real adjust = 0;
#if 0	 // Nope.  jba.
		LocomotorPriority movePriority = LOCO_MOVES_FRONT;
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai->getCurLocomotor()) {
			movePriority = ai->getCurLocomotor()->getMovePriority();
			if (movePriority == LOCO_MOVES_MIDDLE) {
				adjust = 100*100*PATHFIND_CELL_SIZE_F*PATHFIND_CELL_SIZE_F;
			} else if (movePriority == LOCO_MOVES_BACK) {
				adjust = 200*200*PATHFIND_CELL_SIZE_F*PATHFIND_CELL_SIZE_F;
			}
		}
#endif 
		iter->insert((*i), adjust + dx*dx+dy*dy);
	}

	Coord3D goalPos = *pos;
	iter->sort(ITER_SORTED_NEAR_TO_FAR);

	/* Where each member rides across its route.  Every unit is handed its own route starting under
		 its own tracks, so measured against that route each of them is dead centre and none of them
		 has any reason to prefer a side - which is how a selection ends up in single file.  The order
		 the members sit in across the group is the only shape there is at this point, and it is the
		 shape the player just drew a box round.

		 The lane is a distance, not a share of the group.  The first version divided each member's
		 offset by the group's own half width, and a selection standing in a tight blob has almost no
		 half width, so twenty-five tanks were spread across thirty feet - less than two of them.  Now
		 members are sorted across the direction of travel and spaced by the size of the largest body
		 in the group, which is the only spacing that means anything to a tank.

		 The band cannot hold an arbitrary number of them, so the count of lanes is capped at what the
		 widest possible band fits and the rest of the group queues behind: members are cut into that
		 many blocks in order, so whoever was on the left is still on the left and the ones sharing a
		 lane simply follow each other.  A narrow road squeezes all of it - laneOffset scales by the
		 room actually measured, so half a band is half the offset, and a doorway is single file
		 again without anybody deciding to queue. */
	Coord2D groupDir;
	groupDir.x = pos->x - center.x;
	groupDir.y = pos->y - center.y;
	const Coord3D groupCenter = center;
	Bool spreadLanes = groupDir.length() > 1.0f;
	crowdClearLanes( m_memberList );	// this order replaces the last one, spread or no spread

	if (spreadLanes)
	{
		groupDir.normalize();

		std::vector<LaneSeed> across;
		Real spacing = 0.0f;
		Object *widest = NULL;
		for (Object *o = iter->first(); o; o = iter->next())
		{
			if (o->getAIUpdateInterface() == NULL)
				continue;

			LaneSeed seed;
			seed.obj = o;
			seed.lat = (o->getPosition()->x - groupCenter.x) * -groupDir.y
							 + (o->getPosition()->y - groupCenter.y) * groupDir.x;
			across.push_back( seed );

			Real body = 2.0f * o->getGeometryInfo().getBoundingCircleRadius();
			if (body > spacing)
			{
				spacing = body;
				widest = o;
			}
		}

		// a little air between bodies, or the lanes are exactly touching and the collision push
		// undoes the spread the frame it is applied
		spacing *= 1.15f;

		Int count = across.size();
		if (count > 1 && spacing > 0.001f)
		{
			std::sort( across.begin(), across.end(), laneSeedIsLeftOf );

			// the lane count is the road's, measured here
			Real bias = 0.0f;
			Int lanes = crowdRoadLanes( widest, groupCenter, groupDir, spacing, &bias );
			if (lanes > count) lanes = count;

			for (Int i = 0; i < count; i++)
			{
				// blocks, not round-robin: whoever was left of somebody stays left of them, and a
				// group with more members than lanes puts the extra ones behind rather than beside
				Int lane = (i * lanes) / count;
				Real offset = bias + ((Real)lane - (Real)(lanes - 1) * 0.5f) * spacing;
				Real u = Pathfinder_groupLane( offset );
				across[i].obj->getAIUpdateInterface()->setPendingLane( u );

				/* The crowd model takes the offset as it stands.  The old model had to turn it into a
					 share of a width guessed here and re-measured somewhere else, and the two never agreed:
					 the conversion is where the spacing this loop just worked out was thrown away. */
				across[i].obj->getAIUpdateInterface()->setPendingCrowdLat( offset );
				/* And the slot the offset came from, which is the part that survives.  The offset is
					 measured here, once, on the ground the group happens to be standing on; the slot is
					 re-fitted to the band every frame, so the group is as many abreast as the road under
					 it carries rather than as many as its car park did. */
				across[i].obj->getAIUpdateInterface()->setPendingCrowdLane( i, count, spacing );

				if (TheGlobalData->m_showLanes)
				{
					DEBUG_LOG(("SHOWLANES   unit %d lat=%.1f lane %d/%d offset=%.1f u=%.2f\n",
						across[i].obj->getID(), across[i].lat, lane, lanes, offset, u));
				}
			}
		}
		else
		{
			spreadLanes = FALSE;
		}

		/* The overlay draws what happened on the ground; this says whether this function is where it
			 happened at all.  A player order that never reaches here hands nobody a lane, and from the
			 camera that looks exactly like an order that reached here and was refused. */
		if (TheGlobalData->m_showLanes)
		{
			DEBUG_LOG(("SHOWLANES groupMoveToPosition: spread=%d members=%d spacing=%.1f\n",
				spreadLanes ? 1 : 0, count, spacing));
		}
	}

	/* A player's gather takes every ground member's goal from one flood out of the clicked cell, so a
		 click on the lip of a cliff keeps the group on top of it (Pathfinder::floodGroupGoals). The
		 members go in iterator order, which is the order the loop below walks, so it reads them back
		 with a cursor. */
	std::vector<Object *> floodMembers;
	std::vector<Coord3D> floodGoals;
	std::vector<Object *> airMembers;
	std::vector<Coord3D> airGoals;
	if (gatherOnPoint)
	{
		for (Object *o = iter->first(); o; o = iter->next())
		{
			if (o->getAIUpdateInterface()->isDoingGroundMovement())
				floodMembers.push_back( o );
			else
				airMembers.push_back( o );
		}
		TheAI->pathfinder()->floodGroupGoals( &goalPos, floodMembers, floodGoals );
		spreadAirborneGoals( goalPos, airMembers, airGoals );

		/* No group trunk.  Every vehicle used to drive a lane laid along one wide search from the
			 middle member, so a tank on the flank first closed sideways onto its lane and then followed
			 the middle tank round rocks it would never have met: 46% of the sideways travel off each
			 member's line to the click in PathLab.  Each member searches its own route now and keeps its
			 place across the road as its crowdSteer band. */
	}
	Int floodCursor = 0;
	Int airCursor = 0;

	// through the tunnel network when that is shorter; see TunnelTracker::findTunnelShortcut
	Object *tunnelEntrance = NULL;
	const Object *walker = gatherOnPoint ? tunnelWalker( m_memberList ) : NULL;
	if (walker != NULL)
	{
		const Real walkX = goalPos.x - groupCenter.x;
		const Real walkY = goalPos.y - groupCenter.y;
		tunnelEntrance = TunnelTracker::findTunnelShortcut( walker, &groupCenter, &goalPos,
			(Real)sqrt( walkX * walkX + walkY * walkY ) );
	}

	// Works better if you let the near units get the first paths... jba.
	// Move the ones nearest the goal first.  Reduces collision problems later.
	Object *theUnit;
	Bool firstUnit = true;
	for (theUnit = iter->first(); theUnit; theUnit = iter->next())
	{
		// Belt: never peel a still-formed unit on path-append even if keepFormation was false.
		const Bool keepThis = keepFormation
			|| ( addWaypoint && theUnit->getFormationID() != NO_FORMATION_ID );
		if( !keepThis )
			theUnit->setFormationID(NO_FORMATION_ID);
		AIUpdateInterface *ai = theUnit->getAIUpdateInterface();

		if (firstUnit) {
			if (isFormation) {
				Coord2D v;
				theUnit->getFormationOffset(&v);
				goalPos.x -= v.x;
				goalPos.y -= v.y;
			}	else {
				center = *theUnit->getPosition();	
			}
			firstUnit = false;
		}
		if (gatherOnPoint)
		{
			dest = goalPos;
			if (floodCursor < (Int)floodMembers.size() && floodMembers[floodCursor] == theUnit)
				dest = floodGoals[floodCursor++];
			else if (airCursor < (Int)airMembers.size() && airMembers[airCursor] == theUnit)
				dest = airGoals[airCursor++];

			if (tunnelEntrance != NULL && ai->takeTunnelTrip( tunnelEntrance, &dest, TUNNEL_TRIP_MOVE, cmdSource ))
			{
				ai->clearCrowdLane();
				continue;
			}
		}
		else
			computeIndividualDestination( &dest, &goalPos, theUnit, &center, isFormation );

		if( cmdSource == CMD_FROM_PLAYER && theUnit->getStatusBits().test( OBJECT_STATUS_CAN_STEALTH ) && ai->canAutoAcquire() )
		{
			//When ordering a combat stealth unit to move, there is a single special case we want to handle.
			//When a stealth unit is currently not stealthed and doesn't autoacquire while stealthed,
			//then when the player specifically orders the unit to stop, we want to not autoacquire until
			//he is able to stealth again. Of course, if he's detected, then don't bother trying.
			if( !theUnit->getStatusBits().test( OBJECT_STATUS_STEALTHED ) && !theUnit->getStatusBits().test( OBJECT_STATUS_DETECTED ) )
			{
				//Not stealthed, not detected -- so do auto-acquire while stealthed?
				if( !ai->canAutoAcquireWhileStealthed() )
				{
          StealthUpdate *stealth = theUnit->getStealth();
					if( stealth )
					{
						//Delay the mood check time (for autoacquire) until after the unit can stealth again.
						UnsignedInt stealthFrames = stealth->getStealthDelay();
						//Skew it a little due to having a large group selected.
						UnsignedInt randomFrames = GameLogicRandomValue( 0, LOGICFRAMES_PER_GAME_SECOND );
						ai->setNextMoodCheckTime( TheGameLogic->getFrame() + stealthFrames + randomFrames );
					}
				}
			}
		}

		if( !addWaypoint )
		{
			ai->aiMoveToPosition( &dest, cmdSource );
		}
		else
		{
			ai->aiFollowPathAppend(&dest, cmdSource);
		}
	}
	orderNexusFollowers( m_memberList, this );

	/* Where a slow group order actually went. The corridor above is one search for everybody; this
		 loop is the part that scales with the selection, because a member the corridor did not take
		 care of gets its own destination adjusted and its own path. */
#ifdef DEBUG_LOGGING
	Int64 ordersEnd;
	ordersEnd = Clock_Ticks();
	if( corridorFreq > 0 )
	{
		const Real ordersMS =
			(Real)((double)(ordersEnd - corridorEnd) * 1000.0 / (double)corridorFreq);
		if( corridorMS + ordersMS > 5.0f )
			DEBUG_LOG(("SLOW GROUPMOVE: %d members, corridor %.1fms, orders %.1fms\n",
				m_memberListSize, corridorMS, ordersMS));
	}
#endif
}

//-------------------------------------------------------------------------------------------------
// AI Command Interface implementation for AIGroup
//

/**
 * Scatter
 */
void AIGroup::groupScatter( CommandSourceType cmdSource )
{
	if (m_dirty)
		recompute();

	std::list<Object *>::iterator i;
	// compute current centroid of the team
	Coord3D center;
	Coord2D min;
	Coord2D max;
	Coord3D dest;

	getMinMaxAndCenter( &min, &max, &center );

	// Move.
	MemoryPoolObjectHolder iterHolder;
	SimpleObjectIterator *iter = newInstance(SimpleObjectIterator);
	iterHolder.hold(iter);
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )	
	{
		Real dx, dy;
		if ((*i)->isDisabledByType( DISABLED_HELD ) ) 
		{
			continue; // don't bother telling the occupants to move.
		}
		if( (*i)->isKindOf( KINDOF_IMMOBILE ) )
		{	
			continue;
		}
		if( (*i)->getAI()==NULL )
		{	
			continue;
		}
		Coord3D unitPos = *((*i)->getPosition());
		TheAI->pathfinder()->removeGoal(*i);
		dx = unitPos.x - center.x;
		dy = unitPos.y - center.y;
		iter->insert((*i), dx*dx+dy*dy);
	}

	iter->sort(ITER_SORTED_FAR_TO_NEAR);
	Object *theUnit;
	for (theUnit = iter->first(); theUnit; theUnit = iter->next())
	{
		center.x -= 0.01f;
		AIUpdateInterface *ai = theUnit->getAIUpdateInterface();
		Coord3D unitPos = *theUnit->getPosition();
		Coord2D delta;
		dest = unitPos;
		delta.x = unitPos.x - center.x;
		delta.y = unitPos.y - center.y;
		delta.normalize();
		dest.x += delta.x*4*theUnit->getGeometryInfo().getBoundingCircleRadius();
		dest.y += delta.y*4*theUnit->getGeometryInfo().getBoundingCircleRadius();
		ai->aiMoveToPosition( &dest, cmdSource );
	}
}


const Real CIRCLE = ( 2.0f * PI );

void getHelicopterOffset( Coord3D& posOut, Int idx )
{
  if (idx == 0)
    return;
  
  Real assumedHeliDiameter = 70.0f;
  Real radius = assumedHeliDiameter;
  Real circumference = radius * CIRCLE;
  Real angle = 0;
  Real angleBetweenEachChopper = assumedHeliDiameter / circumference * CIRCLE;
  for (Int h = 1; h < idx; ++h )
  {
    angle += angleBetweenEachChopper;

    if ( angle > CIRCLE )
    {
      radius += assumedHeliDiameter;
      circumference = radius * CIRCLE;
      angleBetweenEachChopper = assumedHeliDiameter / circumference * CIRCLE;
      angle -= CIRCLE;
    }
  }

  Coord3D tempCtr = posOut;
  posOut.x = tempCtr.x + (Sin(angle) * radius);
  posOut.y = tempCtr.y + (Cos(angle) * radius);

}


/**
 * Move to given position(s), tightening the formation
 */
void AIGroup::groupTightenToPosition( const Coord3D *pos, Bool addWaypoint, CommandSourceType cmdSource )
{		
	//Kris: Disabled (because its not used to make a logical difference)
	//Bool outsideOfBounds = true;
	Coord3D center;
	Coord2D min;
	Coord2D max;
	if( cmdSource == CMD_FROM_PLAYER && TheGlobalData->m_groupMoveClickToGatherFactor > 0.0f )
	{
		getMinMaxAndCenter( &min, &max, &center );
		//Kris: Disabled (because its not used to make a logical difference)
		//if( Coord3DInsideRect2D( pos, &min, &max ) )
		//{
		//	outsideOfBounds = FALSE;
		//}
	}
	/* The computer's armies come through here rather than groupMoveToPosition, so this is where they
		 are handed their lanes. */
	if (!addWaypoint)
	{
		Coord2D tMin, tMax;
		Coord3D tCenter;
		getMinMaxAndCenter( &tMin, &tMax, &tCenter );
		crowdSeedLanes( m_memberList, tCenter, pos );
	}

	// Tighten.
	MemoryPoolObjectHolder iterHolder;
	SimpleObjectIterator *iter = newInstance(SimpleObjectIterator);
	iterHolder.hold(iter);

	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )	{
		Real dx, dy;
		Coord3D unitPos = *((*i)->getPosition());
		if ((*i)->isDisabledByType( DISABLED_HELD ) ) 
		{
			continue; // don't bother telling the occupants to move.
		}
		if( (*i)->isKindOf( KINDOF_IMMOBILE ) )
		{	
			continue;
		}
		if( (*i)->getAI()==NULL )
		{
			continue;
		}
		if (followsNexusInGroup( *i, this ))
		{
			continue;		// see groupMoveToPosition
		}
		dx = unitPos.x - pos->x;
		dy = unitPos.y - pos->y;
		iter->insert((*i), dx*dx+dy*dy);
	}

	iter->sort(ITER_SORTED_NEAR_TO_FAR);
	// Works better if you let the near units get the first paths... jba.

  // Need a special case for helicopters, which do tighten when in groups
  // but who do not reserve ground when they pathfind
  // so we will send each new helicopter found in this list to a discrete
  // offset from 'pos' from the s_helicopterFormation table
  // a more elegant solution should have been added to AIPathfind, but given
  // the late date, this is much safer.

  Int heliIdx = 0;
	Object *theUnit;
	for (theUnit = iter->first(); theUnit; theUnit = iter->next())
	{
		AIUpdateInterface *ai = theUnit->getAIUpdateInterface();
		if( !addWaypoint )
		{
      if ( theUnit->isKindOf( KINDOF_PRODUCED_AT_HELIPAD ) ) //NEW
      {
        Coord3D heliOffs = *pos;
        getHelicopterOffset( heliOffs, heliIdx++ );
        ai->aiTightenToPosition( &heliOffs, CMD_FROM_AI );//NEW
      }
      else
  			ai->aiTightenToPosition( pos, cmdSource );
		}
		else
		{
			ai->aiFollowPathAppend(pos, cmdSource);
		}
	}

	for (theUnit = iter->first(); theUnit; theUnit = iter->next())
	{
		Coord3D unitPos = *theUnit->getPosition();
		TheAI->pathfinder()->updatePos(theUnit, &unitPos);
	}
	orderNexusFollowers( m_memberList, this );
}




/**
 * Start following the path from the given point
 */
void AIGroup::groupFollowWaypointPath( const Waypoint *way, CommandSourceType cmdSource )
{
	crowdSeedLanesAlongWaypoint( this, m_memberList, way );
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai && !followsNexusInGroup( *i, this ))		// see groupMoveToPosition
		{
			ai->aiFollowWaypointPath( way, cmdSource );
		}
	}
	orderNexusFollowers( m_memberList, this );
}

/**
 * Start following the path from the given point
 */
void AIGroup::groupFollowWaypointPathExact( const Waypoint *way, CommandSourceType cmdSource )
{
	crowdSeedLanesAlongWaypoint( this, m_memberList, way );
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai && !followsNexusInGroup( *i, this ))
		{
			ai->aiFollowWaypointPathExact( way, cmdSource );
		}
	}
	orderNexusFollowers( m_memberList, this );
}

/**
 * Move to given position and unload transports.
 */
void AIGroup::groupMoveToAndEvacuate( const Coord3D *pos, CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiMoveToAndEvacuate( pos, cmdSource );
		}
	}
}

/**
 * Move to given position and unload transports.
 * transport returns and deletes itself.
 */
void AIGroup::groupMoveToAndEvacuateAndExit( const Coord3D *pos, CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiMoveToAndEvacuateAndExit( pos, cmdSource );
		}
	}
}

/**
 * Start following the path from the given point
 */
void AIGroup::groupFollowWaypointPathAsTeam( const Waypoint *way, CommandSourceType cmdSource )
{
	/* A wave leaves on this order, not on groupMoveToPosition.  Without a lane every member drives
		 the centre of the same road, which is the single file the crowd model was written to stop. */
	crowdSeedLanesAlongWaypoint( this, m_memberList, way );
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai && !followsNexusInGroup( *i, this ))
		{
			ai->aiFollowWaypointPathAsTeam( way, cmdSource );
		}
	}
	orderNexusFollowers( m_memberList, this );
}

/**
 * Start following the path from the given point
 */
void AIGroup::groupFollowWaypointPathAsTeamExact( const Waypoint *way, CommandSourceType cmdSource )
{
	crowdSeedLanesAlongWaypoint( this, m_memberList, way );
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai && !followsNexusInGroup( *i, this ))
		{
			ai->aiFollowWaypointPathExactAsTeam( way, cmdSource );
		}
	}
	orderNexusFollowers( m_memberList, this );
}

//Callback for groupIdle -- contained buildings.
void makeMemberStop( Object *obj, void* userData )
{
	CommandSourceType cmdSource = *((CommandSourceType*)userData);
	if( obj )
	{
		AIUpdateInterface *ai = obj->getAI();
		if( ai )
		{
			ai->aiIdle( cmdSource );
		}
	}
}

/**
 * Enter the idle state.
 */
void AIGroup::groupIdle(CommandSourceType cmdSource)
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *obj = *i;
		
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if (ai)
		{
			ai->aiIdle(cmdSource);

			if( cmdSource == CMD_FROM_PLAYER && obj->getStatusBits().test( OBJECT_STATUS_CAN_STEALTH ) && ai->canAutoAcquire() )
			{
				//When ordering a combat stealth unit to stop, there is a single special case we want to handle.
				//When a stealth unit is currently not stealthed and doesn't autoacquire while stealthed,
				//then when the player specifically orders the unit to stop, we want to not autoacquire until
				//he is able to stealth again. Of course, if he's detected, then don't bother trying.
				if( !obj->getStatusBits().test( OBJECT_STATUS_STEALTHED ) && !obj->getStatusBits().test( OBJECT_STATUS_DETECTED ) )
				{
					//Not stealthed, not detected -- so do auto-acquire while stealthed?
					if( !ai->canAutoAcquireWhileStealthed() )
					{
            StealthUpdate *stealth = obj->getStealth();
						if( stealth )
						{
							//Delay the mood check time (for autoacquire) until after the unit can stealth again.
							UnsignedInt stealthFrames = stealth->getStealthDelay();
							//Skew it a little due to having a large group selected.
							UnsignedInt randomFrames = GameLogicRandomValue( 0, LOGICFRAMES_PER_GAME_SECOND );
							ai->setNextMoodCheckTime( TheGameLogic->getFrame() + stealthFrames + randomFrames );
						}
					}
				}
			}
		}
		else
		{
			//Handle garrisoned buildings.  Stop is for the ones shooting out of them: passengers who
			//may not fire are there for the building's own job, and stopping them ended the hacking in
			//an Internet Center until every hacker was taken out and put back.
			ContainModuleInterface *contain = obj->getContain();
			if( contain && contain->isPassengerAllowedToFire() )
			{
				contain->iterateContained( makeMemberStop, &cmdSource, false );
			}
		}

		//Also handle slaves. If we have slaves, then order them to stop too!
		SpawnBehaviorInterface *spawnInterface = obj->getSpawnBehaviorInterface();
		if( spawnInterface )
		{
			spawnInterface->orderSlavesToGoIdle( cmdSource );
			//Do we need to delay mood check?
		}

	}
}

/**
 * Follow the path defined by the given array of points
 */
void AIGroup::groupFollowPath( const std::vector<Coord3D>* path, Object *ignoreObject, CommandSourceType cmdSource )
{
}

/**
 * Order one unit (and its garrisoned passengers / slaved spawn) to attack victim.
 */
static void issueAttackOnUnit( Object *theUnit, Bool forced, Object *victim, Int maxShotsToFire, CommandSourceType cmdSource )
{
	if( theUnit == NULL || victim == NULL || theUnit == victim )
		return;

	ContainModuleInterface *contain = theUnit->getContain();
	if( contain && contain->isPassengerAllowedToFire() )
	{
		const ContainedItemsList* items = contain->getContainedItemsList();
		if( items )
		{
			for( ContainedItemsList::const_iterator it = items->begin(); it != items->end(); ++it )
			{
				Object* garrisonedMember = *it;
				CanAttackResult result = garrisonedMember->getAbleToAttackSpecificObject( forced ? ATTACK_NEW_TARGET_FORCED : ATTACK_NEW_TARGET, victim, cmdSource );
				if( result == ATTACKRESULT_POSSIBLE || result == ATTACKRESULT_POSSIBLE_AFTER_MOVING )
				{
					AIUpdateInterface *memberAI = garrisonedMember->getAI();
					if( memberAI )
					{
						if( forced )
							memberAI->aiForceAttackObject( victim, maxShotsToFire, cmdSource );
						else
							memberAI->aiAttackObject( victim, maxShotsToFire, cmdSource );
					}
				}
			}
		}
	}

	SpawnBehaviorInterface *spawnInterface = theUnit->getSpawnBehaviorInterface();
	if( spawnInterface && !spawnInterface->doSlavesHaveFreedom() )
	{
		spawnInterface->orderSlavesToAttackTarget( victim, maxShotsToFire, cmdSource );
	}

	AIUpdateInterface *ai = theUnit->getAIUpdateInterface();
	if( ai )
	{
		if( forced )
			ai->aiForceAttackObject( victim, maxShotsToFire, cmdSource );
		else
			ai->aiAttackObject( victim, maxShotsToFire, cmdSource );
	}
}

/**
 * Attack given object
 */
/**
 * Attack given object
 */
void AIGroup::groupAttackObjectPrivate( Bool forced, Object *victim, Int maxShotsToFire, CommandSourceType cmdSource )
{
	if (!victim) {
		// Hard to kill em if they're already dead.  jba
		return;
	}

	// Create Formation player attacks: partial = selected only; mates escort with live offsets.
	if( cmdSource == CMD_FROM_PLAYER )
	{
		std::vector<FormationID> ids;
		Player *owner = NULL;
		for( std::list<Object *>::iterator gi = m_memberList.begin(); gi != m_memberList.end(); ++gi )
		{
			Object *obj = *gi;
			if( obj->isDisabledByType( DISABLED_HELD ) )
				continue;
			if( obj->getAIUpdateInterface() == NULL )
				continue;
			if( owner == NULL )
				owner = obj->getControllingPlayer();
			ids.push_back( obj->getFormationID() );
		}

		const FormationID sharedId = AI_sharedFormationID( ids.empty() ? NULL : &ids.front(), (Int)ids.size() );
		if( sharedId != NO_FORMATION_ID && owner != NULL )
		{
			const Int livingCount = countLivingFormationMembers( sharedId, owner );
			Int selectedInFormation = 0;
			for( std::list<Object *>::iterator gi = m_memberList.begin(); gi != m_memberList.end(); ++gi )
			{
				Object *obj = *gi;
				if( obj->isDisabledByType( DISABLED_HELD ) )
					continue;
				if( obj->getAIUpdateInterface() == NULL )
					continue;
				if( obj->getFormationID() == sharedId )
					selectedInFormation++;
			}

			const Bool fullAttack = ( livingCount > 0 && selectedInFormation >= livingCount );

			Coord3D victimPos = *victim->getPosition();
			Object *primary = NULL;
			Real bestDistSqr = 0.0f;
			for( std::list<Object *>::iterator gi = m_memberList.begin(); gi != m_memberList.end(); ++gi )
			{
				Object *obj = *gi;
				if( obj->isDisabledByType( DISABLED_HELD ) )
					continue;
				if( obj->getFormationID() != sharedId )
					continue;
				Coord3D unitPos = *obj->getPosition();
				const Real dx = unitPos.x - victimPos.x;
				const Real dy = unitPos.y - victimPos.y;
				const Real distSqr = dx * dx + dy * dy;
				if( primary == NULL || distSqr < bestDistSqr )
				{
					primary = obj;
					bestDistSqr = distSqr;
				}
			}

			if( fullAttack )
			{
				// Full-formation attack: every living member attacks; skip escort so OOR may peel.
				for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
				{
					if( obj->getFormationID() != sharedId )
						continue;
					if( obj->getControllingPlayer() != owner )
						continue;
					if( obj->isEffectivelyDead() )
						continue;
					issueAttackOnUnit( obj, forced, victim, maxShotsToFire, cmdSource );
				}
			}
			else
			{
				for( std::list<Object *>::iterator gi = m_memberList.begin(); gi != m_memberList.end(); ++gi )
				{
					Object *obj = *gi;
					if( obj->isDisabledByType( DISABLED_HELD ) )
						continue;
					if( obj->getFormationID() != sharedId )
						continue;
					issueAttackOnUnit( obj, forced, victim, maxShotsToFire, cmdSource );
				}

				// Partial attack: non-selected living mates keep formation via live-slot escort.
				if( primary != NULL )
				{
					for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
					{
						if( obj == primary )
							continue;
						if( obj->getFormationID() != sharedId )
							continue;
						if( obj->getControllingPlayer() != owner )
							continue;
						if( obj->isEffectivelyDead() )
							continue;
						if( isMember( obj ) )
							continue;

						AIUpdateInterface *mateAI = obj->getAIUpdateInterface();
						if( mateAI )
							mateAI->startFormationEscort( primary->getID(), FORMATION_ESCORT_ATTACK );
					}
				}
			}

			return;
		}
	}

	Coord3D victimPos = *victim->getPosition();
	MemoryPoolObjectHolder iterHolder;
	SimpleObjectIterator *iter = newInstance(SimpleObjectIterator);
	iterHolder.hold(iter);

	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )	{
		Real dx, dy;
		Coord3D unitPos = *((*i)->getPosition());
		dx = unitPos.x - victimPos.x;
		dy = unitPos.y - victimPos.y;
		iter->insert((*i), dx*dx+dy*dy);
	}

	iter->sort(ITER_SORTED_NEAR_TO_FAR);
	Object *theUnit;
	for (theUnit = iter->first(); theUnit; theUnit = iter->next())
	{
		issueAttackOnUnit( theUnit, forced, victim, maxShotsToFire, cmdSource );
	}
}

/**
 * Attack the given team
 */
void AIGroup::groupAttackTeam( const Team *team, Int maxShotsToFire, CommandSourceType cmdSource )
{
	if (!team) {
		// Hard to kill em if they're already dead.  jba
		return;
	}
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiAttackTeam( team, maxShotsToFire, cmdSource );
		}
	}
}

/**
 * Attack given spot
 */
void AIGroup::groupAttackPosition( const Coord3D *pos, Int maxShotsToFire, CommandSourceType cmdSource )
{
	Coord3D attackPos;
	if( pos )
	{
		attackPos = *pos;
	}
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		if( !pos )
		{
			//If you specify a NULL position, it means you are attacking your own location.
			attackPos.set( (*i)->getPosition() );
		}

		//This code allows garrisoned buildings to force attack a ground position
		//-----------------------------------------------------------------------
		//Determine if this object is a garrisoned container capable of firing! 
		//If so, order everyone inside to attack as well!
		ContainModuleInterface *contain = (*i)->getContain();
		if( contain && contain->isPassengerAllowedToFire() )
		{
			//Loop through each member and order them to attack the same target (if possible)
			const ContainedItemsList* items = contain->getContainedItemsList();
			if (items)
			{
				for( ContainedItemsList::const_iterator it = items->begin(); it != items->end(); ++it )
				{
					Object* garrisonedMember = *it;
					CanAttackResult result = garrisonedMember->getAbleToUseWeaponAgainstTarget( ATTACK_NEW_TARGET, NULL, &attackPos, cmdSource ) ;
					if( result == ATTACKRESULT_POSSIBLE || result == ATTACKRESULT_POSSIBLE_AFTER_MOVING )
					{
						AIUpdateInterface *memberAI = garrisonedMember->getAI();
						if( memberAI )
						{
							memberAI->aiAttackPosition( &attackPos, maxShotsToFire, cmdSource );
						}
					}
				}
			}
		}

		//Also handle slaves. If we have slaves, then order them to stop too!
		SpawnBehaviorInterface *spawnInterface = (*i)->getSpawnBehaviorInterface();
		if( spawnInterface && !spawnInterface->doSlavesHaveFreedom() )
		{
			spawnInterface->orderSlavesToAttackPosition( &attackPos, maxShotsToFire, cmdSource );
		}

		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiAttackPosition( &attackPos, maxShotsToFire, cmdSource );
		}
	}
}

/**
 * The Direct Strike wave order, shared by the lanemarch scenario verb and the DirectStrikeDirector.  The group
 * becomes one formation, and each member attack-moves dx along x from where it stands, on its own y,
 * so nothing bends the wave towards one shared point.  A member with a FormationID takes its group's
 * slowest member speed every time AIMoveToState::onEnter sets it moving, after a fight too, so the
 * group has to be kept alive rather than destroyed; it lives until its last member leaves it, and a
 * dead member leaves it, so the wave speeds up to the slowest still standing.
 */
void AIGroup::groupLaneMarch( Real dx, Int maxShotsToFire, CommandSourceType cmdSource )
{
	groupCreateFormation( cmdSource );
	for( std::list<Object *>::iterator i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *obj = *i;
		AIUpdateInterface *ai = obj->getAI();
		if( ai == NULL )
			continue;

		Coord3D goal = *obj->getPosition();
		goal.x += dx;
		goal.z = TheTerrainLogic->getGroundHeight( goal.x, goal.y );
		if( obj->isAbleToAttack() )
			ai->aiAttackMoveToPosition( &goal, maxShotsToFire, cmdSource );
		else
			ai->aiMoveToPosition( &goal, cmdSource );
	}
}

/**
 * Crush-through move to a location (fork): eligible members only.
 */
void AIGroup::groupCrushMoveToPosition( const Coord3D *pos, CommandSourceType cmdSource )
{
	if( m_dirty )
		recompute();

	Coord3D goalPos = *pos;
	for( std::list<Object *>::iterator i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *member = *i;
		if( member == NULL || member->isDisabledByType( DISABLED_HELD ) )
			continue;
		if( member->isKindOf( KINDOF_IMMOBILE ) )
			continue;
		if( !AI_hasCrushMoveCapability( member ) )
			continue;
		if( followsNexusInGroup( member, this ) )
			continue;

		AIUpdateInterface *ai = member->getAIUpdateInterface();
		if( ai == NULL )
			continue;

		TheAI->pathfinder()->removeGoal( member );
		ai->aiCrushMoveToPosition( &goalPos, cmdSource );
	}
	orderNexusFollowers( m_memberList, this );
}

static void issueLivingFormationMembersReverseAtPrimaryClick( FormationID sharedId, Player *owner,
	const Coord3D *click, Object *primary, CommandSourceType cmdSource )
{
	for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
	{
		if( obj->getFormationID() != sharedId )
			continue;
		if( obj->getControllingPlayer() != owner )
			continue;
		if( obj->isEffectivelyDead() || obj->isDisabledByType( DISABLED_HELD ) || obj->isKindOf( KINDOF_IMMOBILE ) )
			continue;
		if( !AI_hasReverseMoveCapability( obj ) )
			continue;
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai == NULL )
			continue;

		TheAI->pathfinder()->removeGoal( obj );

		Coord3D dest = *click;
		if( obj != primary )
			formationDestAtPrimaryClick( click, primary, obj, &dest );
		TheAI->pathfinder()->adjustDestination( obj, ai->getLocomotorSet(), &dest, NULL );
		ai->aiReverseMoveToPosition( &dest, cmdSource );
	}
}

static void issueFullFormationMembersReverseAtClick( FormationID sharedId, Player *owner, const Coord3D *click,
	CommandSourceType cmdSource )
{
	maybeApplyFormationTravelFacingAtClick( sharedId, owner, click );

	for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
	{
		if( obj->getFormationID() != sharedId )
			continue;
		if( obj->getControllingPlayer() != owner )
			continue;
		if( obj->isEffectivelyDead() || obj->isDisabledByType( DISABLED_HELD ) || obj->isKindOf( KINDOF_IMMOBILE ) )
			continue;
		if( !AI_hasReverseMoveCapability( obj ) )
			continue;
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai == NULL )
			continue;

		Coord2D offset;
		obj->getFormationOffset( &offset );
		Coord3D dest = *click;
		dest.x += offset.x;
		dest.y += offset.y;
		dest.z = AI_formationAirborneDestZ( obj, TheTerrainLogic->getGroundHeight( dest.x, dest.y ) );
		TheAI->pathfinder()->adjustDestination( obj, ai->getLocomotorSet(), &dest, NULL );
		ai->aiReverseMoveToPosition( &dest, cmdSource );
	}
}

static Bool issuePartialFormationPlayerReverseOrder( AIGroup *group, std::list<Object *> &members,
	const Coord3D *click, CommandSourceType cmdSource )
{
	PlayerFormationContext ctx;
	if( !buildPlayerFormationContext( members, &ctx ) || ctx.isFullFormation )
		return FALSE;

	Object *primary = pickFormationPrimaryNearClick( members, ctx.sharedId, click );
	if( primary == NULL )
		return FALSE;

	crowdClearLanes( members );
	if( !group->getPreserveFormationFacingForMove() )
		maybeApplyFormationTravelFacingAtClick( ctx.sharedId, ctx.owner, click );
	issueLivingFormationMembersReverseAtPrimaryClick( ctx.sharedId, ctx.owner, click, primary, cmdSource );
	orderNexusFollowers( members, group );
	return TRUE;
}

/**
 * Forced reverse move to a location (fork): reverse-capable members only.
 */
void AIGroup::groupReverseMoveToPosition( const Coord3D *pos, CommandSourceType cmdSource )
{
	if( m_dirty )
		recompute();

	Coord3D goalPos = *pos;
	if( cmdSource == CMD_FROM_PLAYER )
	{
		PlayerFormationContext pfCtx;
		if( buildPlayerFormationContext( m_memberList, &pfCtx ) )
		{
			if( !pfCtx.isFullFormation )
			{
				if( issuePartialFormationPlayerReverseOrder( this, m_memberList, pos, cmdSource ) )
					return;
			}
			else
			{
				issueFullFormationMembersReverseAtClick( pfCtx.sharedId, pfCtx.owner, pos, cmdSource );
				orderNexusFollowers( m_memberList, this );
				return;
			}
		}
	}

	for( std::list<Object *>::iterator i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *member = *i;
		if( member == NULL || member->isDisabledByType( DISABLED_HELD ) )
			continue;
		if( member->isKindOf( KINDOF_IMMOBILE ) )
			continue;
		if( !AI_hasReverseMoveCapability( member ) )
			continue;
		if( followsNexusInGroup( member, this ) )
			continue;

		AIUpdateInterface *ai = member->getAIUpdateInterface();
		if( ai == NULL )
			continue;

		TheAI->pathfinder()->removeGoal( member );
		ai->aiReverseMoveToPosition( &goalPos, cmdSource );
	}
	orderNexusFollowers( m_memberList, this );
}

/**
 * Attack move to a location
 */
void AIGroup::groupAttackMoveToPosition( const Coord3D *pos, Int maxShotsToFire, CommandSourceType cmdSource )
{
	//
	// This used to hand every member the same single coordinate, so a group attack move arrived as
	// a queue rather than a group: everyone pathed to one point, at their own top speed.  Spread the
	// destination the way groupMoveToPosition does (each member keeps its offset from the group
	// centroid).
	//

	if( cmdSource == CMD_FROM_PLAYER )
	{
		PlayerFormationContext pfCtx;
		if( buildPlayerFormationContext( m_memberList, &pfCtx ) )
		{
			if( !pfCtx.isFullFormation )
			{
				if( issuePartialFormationPlayerOrder( this, m_memberList, pos, cmdSource, TRUE, maxShotsToFire,
							FALSE, GUARDMODE_NORMAL ) )
					return;
			}
			else
			{
				issueFullFormationMembersAtClick( pfCtx.sharedId, pfCtx.owner, pos, cmdSource, TRUE, maxShotsToFire,
					FALSE, GUARDMODE_NORMAL );
				orderNexusFollowers( m_memberList, this );
				return;
			}
		}
	}

	if (m_dirty)
		recompute();

	Coord3D center;
	Coord2D min;
	Coord2D max;
	getMinMaxAndCenter( &min, &max, &center );

	/* An attack move is a march that expects to be interrupted, which is exactly the order that
		 wants the crowd model and was not getting it: nothing here handed out a lane, and a unit with
		 no lane is one crowdSteer returns out of on its first line.  So a group told to fight its way
		 across a map drove there in single file while the same group told to walk there spread out. */
	crowdSeedLanes( m_memberList, center, pos );

	// through the tunnel network when that is shorter, and fighting again from the far mouth; see
	// TunnelTracker::findTunnelShortcut.  A player's order or a computer's, never a script's: a mission
	// script sends its units the way the mission was written for.
	Object *tunnelEntrance = NULL;
	const Object *walker = (cmdSource == CMD_FROM_PLAYER || cmdSource == CMD_FROM_AI) ? tunnelWalker( m_memberList ) : NULL;
	if (walker != NULL)
	{
		const Real walkX = pos->x - center.x;
		const Real walkY = pos->y - center.y;
		tunnelEntrance = TunnelTracker::findTunnelShortcut( walker, &center, pos,
			(Real)sqrt( walkX * walkX + walkY * walkY ) );
	}

	// path the members closest to the goal first; it leaves fewer of them to collide on arrival.
	MemoryPoolObjectHolder iterHolder;
	SimpleObjectIterator *iter = newInstance(SimpleObjectIterator);
	iterHolder.hold(iter);
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *member = *i;
		if (member->isDisabledByType( DISABLED_HELD ))
			continue;			// don't bother telling the occupants to move
		if (member->isKindOf( KINDOF_IMMOBILE ))
			continue;
		if (member->getAIUpdateInterface() == NULL)
			continue;
		if (followsNexusInGroup( member, this ))
			continue;			// see groupMoveToPosition

		TheAI->pathfinder()->removeGoal( member );
		Real dx = member->getPosition()->x - pos->x;
		Real dy = member->getPosition()->y - pos->y;
		iter->insert( member, dx*dx + dy*dy );
	}
	iter->sort( ITER_SORTED_NEAR_TO_FAR );

	Coord3D goalPos = *pos;
	Bool firstUnit = true;
	Object *theUnit;
	for( theUnit = iter->first(); theUnit; theUnit = iter->next() )
	{
		AIUpdateInterface *ai = theUnit->getAIUpdateInterface();
		if (firstUnit)
		{
			// the member nearest the goal defines the shape; everyone else keeps its offset from it.
			center = *theUnit->getPosition();
			firstUnit = false;
		}

		//
		// As with a plain move (see groupMoveToPosition): a player's attack move sends everyone to
		// the point and lets each unit take the nearest free cell to it, rather than holding the
		// selection's shape on the way in - which a large group could only do by spreading along
		// an arc.
		//
		Coord3D dest;
		if (cmdSource == CMD_FROM_PLAYER)
			dest = goalPos;
		else
			computeIndividualDestination( &dest, &goalPos, theUnit, &center, FALSE );

		const TunnelTripEnd tripEnd = theUnit->isAbleToAttack() ? TUNNEL_TRIP_ATTACK_MOVE : TUNNEL_TRIP_MOVE;
		if (tunnelEntrance != NULL && ai->takeTunnelTrip( tunnelEntrance, &dest, tripEnd, cmdSource ))
		{
			ai->clearCrowdLane();
			continue;
		}

		// the speed of the slowest member is picked up by AIAttackMoveToState::onEnter, which runs
		// inside this order - the move state resets the desired speed, so it cannot be set here.
		if (theUnit->isAbleToAttack())
			ai->aiAttackMoveToPosition( &dest, maxShotsToFire, cmdSource );
		else
			ai->aiMoveToPosition( &dest, cmdSource );
	}
	orderNexusFollowers( m_memberList, this );
}

/**
 * Begin "seek and destroy"
 */
void AIGroup::groupHunt( CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiHunt( cmdSource );
		}
	}
}


/**
 * Repair the given object
 */
void AIGroup::groupRepair( Object *obj, CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiRepair( obj, cmdSource );
		}
	}
}

/**
	* Resume construction on object
	*/
void AIGroup::groupResumeConstruction( Object *obj, CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiResumeConstruction( obj, cmdSource );
		}
	}
}

/**
 * Get healed at the heal depot
 */
void AIGroup::groupGetHealed( Object *healDepot, CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiGetHealed( healDepot, cmdSource );
		}
	}
}

/**
 * Get repaired at the repair depot
 */
void AIGroup::groupGetRepaired( Object *repairDepot, CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiGetRepaired( repairDepot, cmdSource );
		}
	}
}

/**
 * Enter the given object
 */
void AIGroup::groupEnter( Object *obj, CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiEnter( obj, cmdSource );
		}
	}
}

/**
 * Get near given object and wait for enter clearance
 */
void AIGroup::groupDock( Object *obj, CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiDock( obj, cmdSource );
		}
	}
}

/**
 * Get out of whatever it is inside of
 */
void AIGroup::groupExit( Object *objectToExit,  CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiExit( objectToExit, cmdSource );
		}
	}
}

/**
 * A vehicle transport, on the ground or in the air: its Evacuate asks for a spot (ControlBar::
 * processCommandUI).  Buildings, bunkers and garrisons are no VEHICLE, the Overlord's bunker is no
 * TRANSPORT and the railed ferry, which takes no move from a player, is no VEHICLE.  One that cannot
 * move now (a Battle Bus gone bunker, a Chinook on its ropes, an EMP) empties where it stands, since
 * privateMoveToAndEvacuate would drop the order.
 */
Bool AIGroup::unloadsWhereSent( const Object *obj )
{
	return obj->isKindOf( KINDOF_VEHICLE ) && obj->isKindOf( KINDOF_TRANSPORT ) && obj->getContain() != NULL
		&& obj->isMobile();
}

/**
 * Empty its contents.  With at, the spot the Evacuate button was pointed at: a vehicle transport
 * drives or flies there, lands if it flies, and unloads; everything else empties where it stands.
 */
void AIGroup::groupEvacuate( CommandSourceType cmdSource, const Coord3D *at )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			const Bool goThere = at && unloadsWhereSent( *i );
			if( goThere || ( (*i)->isKindOf( KINDOF_AIRCRAFT ) && (*i)->isAirborneTarget() ) )
			{
				//Calculate the highest point on the ground to drop off troops (chinook or other air transports)
				Coord3D pos = goThere ? *at : *((*i)->getPosition());
				PathfindLayerEnum layerAtDest = TheTerrainLogic->getHighestLayerForDestination( &pos );
				pos.z = TheTerrainLogic->getLayerHeight( pos.x, pos.y, layerAtDest );
				ai->aiMoveToAndEvacuate( &pos, cmdSource );
			}
			else
			{
				ai->aiEvacuate( FALSE, cmdSource );
			}
		}
		else if( (*i)->isKindOf( KINDOF_STRUCTURE ) )
		{
			//Buildings don't normally have AIUpdateInterfaces. In this special
			//case, simple call the function directly. Special powers work in a similar
			//manner.
			ContainModuleInterface *contain = (*i)->getContain();
			if( contain )
			{
				contain->orderAllPassengersToExit( cmdSource, FALSE );
			}
		}
	}
}

/**
	* Execute railed transport behavior
	*/
void AIGroup::groupExecuteRailedTransport( CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;

	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();

		if( ai )
			ai->aiExecuteRailedTransport( cmdSource );

	}  // end for i

}  // end groupExecuteRailedTransport

///< life altering state change, if this AI can do it
void AIGroup::groupGoProne( const DamageInfo *damageInfo, CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiGoProne( damageInfo, cmdSource );
		}
	}
}

/**
 * Guard the given spot
 */
void AIGroup::groupGuardPosition( const Coord3D *pos, GuardMode guardMode, CommandSourceType cmdSource )
{
	if (!pos) {
		return;
	}

	if( cmdSource == CMD_FROM_PLAYER )
	{
		PlayerFormationContext pfCtx;
		if( buildPlayerFormationContext( m_memberList, &pfCtx ) )
		{
			if( !pfCtx.isFullFormation )
			{
				if( issuePartialFormationPlayerOrder( this, m_memberList, pos, cmdSource, FALSE, 0, TRUE, guardMode ) )
					return;
			}
			else
			{
				issueFullFormationMembersAtClick( pfCtx.sharedId, pfCtx.owner, pos, cmdSource, FALSE, 0, TRUE,
					guardMode );
				return;
			}
		}
	}

	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiGuardPosition( pos, guardMode, cmdSource );
		}
	}
}

/**
 * Guard the given object
 */
void AIGroup::groupGuardObject( Object *objToGuard, GuardMode guardMode, CommandSourceType cmdSource )
{
	if (!objToGuard) {
		return;
	}

	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiGuardObject( objToGuard, guardMode, cmdSource );
		}
	}
}

/**
 * Guard the given area
 */
void AIGroup::groupGuardArea( const PolygonTrigger *areaToGuard, GuardMode guardMode, CommandSourceType cmdSource )
{
	if (!areaToGuard) {
		return;
	}

	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiGuardArea( areaToGuard, guardMode, cmdSource );
		}
	}
}

/**
 * Attack the given area
 */
void AIGroup::groupAttackArea( const PolygonTrigger *areaToGuard, CommandSourceType cmdSource )
{
	if (!areaToGuard) {
		return;
	}
	
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiAttackArea( areaToGuard, cmdSource );
		}
	}
}

void AIGroup::groupHackInternet( CommandSourceType cmdSource )				///< Begin hacking the internet for free cash from the heavens.
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiHackInternet( cmdSource );
		}
	}
}

//-----------------------------------------------------------------------------
/**
 * Shared Create Formation id across a list, or NO_FORMATION_ID if empty / mixed / any unformed.
 * Object-free so test_gameengine can link to it; expandToFullUserFormation uses the same gate.
 */
FormationID AI_sharedFormationID( const FormationID *ids, Int count )
{
	if( ids == NULL || count <= 0 )
		return NO_FORMATION_ID;

	const FormationID id = ids[0];
	if( id == NO_FORMATION_ID )
		return NO_FORMATION_ID;

	for( Int i = 1; i < count; ++i )
	{
		if( ids[i] != id )
			return NO_FORMATION_ID;
	}
	return id;
}

//-----------------------------------------------------------------------------
/**
 * Rotate a formation offset by deltaRadians about the origin. Object-free so test_gameengine
 * can link to it; groupSetFormationFacing uses the same rotation when a drag sets a new shared facing.
 */
void AI_rotateFormationOffset( Coord2D *offset, Real deltaRadians )
{
	if( offset == NULL )
		return;

	const Real ox = offset->x;
	const Real oy = offset->y;
	const Real c = Cos( deltaRadians );
	const Real s = Sin( deltaRadians );
	offset->x = ox * c - oy * s;
	offset->y = ox * s + oy * c;
}

//-----------------------------------------------------------------------------
/**
 * Average a list of unit facings the same way groupCreateFormation does before it writes
 * formationFacing on each member. Object-free so test_gameengine can link to it.
 */
Real AI_averageFormationFacing( const Real *angles, Int count )
{
	if( angles == NULL || count <= 0 )
		return 0.0f;

	Real sinSum = 0.0f;
	Real cosSum = 0.0f;
	for( Int i = 0; i < count; ++i )
	{
		sinSum += Sin( angles[i] );
		cosSum += Cos( angles[i] );
	}
	return ATan2( sinSum, cosSum );
}

//-----------------------------------------------------------------------------
/**
 * World centroid of the selected units for hold-to-direct. Object-free so test_gameengine can link.
 */
Bool AI_facingDragSelectionCenter( const Coord3D *positions, Int count, Coord3D *centerOut )
{
	if( positions == NULL || centerOut == NULL || count <= 0 )
		return FALSE;

	centerOut->zero();
	for( Int i = 0; i < count; ++i )
	{
		centerOut->x += positions[ i ].x;
		centerOut->y += positions[ i ].y;
		centerOut->z += positions[ i ].z;
	}
	const Real invCount = 1.0f / (Real)count;
	centerOut->x *= invCount;
	centerOut->y *= invCount;
	centerOut->z *= invCount;
	return TRUE;
}

//-----------------------------------------------------------------------------
/**
 * Hold-to-direct move goal: one selected unit -> dest; multi -> dest + rotated offset from
 * selection centroid. Object-free so test_gameengine can link.
 */
void AI_facingDragGoalFromSelection( const Coord3D *dest, Real newFacing, const Coord3D *positions,
																		const Real *baselineFacings, Int count, Int index, Coord3D *goalOut )
{
	if( dest == NULL || positions == NULL || baselineFacings == NULL || goalOut == NULL || count <= 0 )
		return;
	if( index < 0 || index >= count )
		return;

	if( count == 1 )
	{
		*goalOut = *dest;
		return;
	}

	Coord3D center;
	if( !AI_facingDragSelectionCenter( positions, count, &center ) )
		return;

	Coord2D offset;
	offset.x = positions[ index ].x - center.x;
	offset.y = positions[ index ].y - center.y;
	const Real avgBaseline = AI_averageFormationFacing( baselineFacings, count );
	const Real delta = normalizeAngle( newFacing - avgBaseline );
	AI_rotateFormationOffset( &offset, delta );

	goalOut->x = dest->x + offset.x;
	goalOut->y = dest->y + offset.y;
	goalOut->z = dest->z;
}

//-----------------------------------------------------------------------------
/** World drag length from destination to cursor (RA3 hold-to-direct line width). */
Real AI_facingDragWorldDragLength( const Coord3D *dest, const Coord3D *cursorWorld )
{
	if( dest == NULL || cursorWorld == NULL )
		return 0.0f;
	const Real dx = cursorWorld->x - dest->x;
	const Real dy = cursorWorld->y - dest->y;
	return sqrt( dx * dx + dy * dy );
}

//-----------------------------------------------------------------------------
/** Project cursor–dest delta onto facing axes (unit tests / legacy; not live hold-to-direct input). */
void AI_facingDragWidthDepthFromDelta( const Coord3D *dest, const Coord3D *cursorWorld, Real facing,
																		 Real *widthOut, Real *depthOut )
{
	if( widthOut )
		*widthOut = PATHFIND_CELL_SIZE_F;
	if( depthOut )
		*depthOut = PATHFIND_CELL_SIZE_F;
	if( dest == NULL || cursorWorld == NULL )
		return;

	const Real forwardX = Cos( facing );
	const Real forwardY = Sin( facing );
	const Real perpX = -Sin( facing );
	const Real perpY = Cos( facing );
	const Real deltaX = cursorWorld->x - dest->x;
	const Real deltaY = cursorWorld->y - dest->y;

	Real width = 2.0f * fabs( deltaX * perpX + deltaY * perpY );
	Real depth = 2.0f * fabs( deltaX * forwardX + deltaY * forwardY );
	if( width < PATHFIND_CELL_SIZE_F )
		width = PATHFIND_CELL_SIZE_F;
	if( depth < PATHFIND_CELL_SIZE_F )
		depth = PATHFIND_CELL_SIZE_F;

	if( widthOut )
		*widthOut = width;
	if( depthOut )
		*depthOut = depth;
}

//-----------------------------------------------------------------------------
/** Size-aware pitch: S = 2×max major radius + padding (padding<0 → 0.15×body, lane spread convention). */
Real AI_facingDragAutoFormationSpacing( const Real *radiiMajor, Int count, Real padding )
{
	Real maxRadius = 0.0f;
	if( radiiMajor != NULL )
	{
		for( Int i = 0; i < count; ++i )
			maxRadius = MAX( maxRadius, radiiMajor[ i ] );
	}
	if( maxRadius < 0.001f )
		maxRadius = PATHFIND_CELL_SIZE_F * 0.5f;

	if( padding < 0.0f )
		padding = 0.15f * ( 2.0f * maxRadius );

	Real spacing = 2.0f * maxRadius + padding;
	if( spacing < PATHFIND_CELL_SIZE_F )
		spacing = PATHFIND_CELL_SIZE_F;
	return spacing;
}

//-----------------------------------------------------------------------------
/** Cols = clamp(round(|D| / S), 1, N). */
Int AI_facingDragAutoFormationCols( Real widthEnvelope, Real spacing, Int count )
{
	if( count <= 0 || spacing <= 0.0f )
		return 1;

	Int cols = (Int)( widthEnvelope / spacing + 0.5f );
	if( cols < 1 )
		cols = 1;
	if( cols > count )
		cols = count;
	return cols;
}

//-----------------------------------------------------------------------------
Int AI_facingDragAutoFormationRows( Int count, Int cols )
{
	if( count <= 0 || cols <= 0 )
		return 0;
	return ( count + cols - 1 ) / cols;
}

//-----------------------------------------------------------------------------
/** Legacy cols API for unit tests (ignores depth). */
Int AI_facingDragAutoFormationColsLegacy( Real width, Real depth, Int count, Real spacing )
{
	(void)depth;
	return AI_facingDragAutoFormationCols( width, spacing, count );
}

//-----------------------------------------------------------------------------
Int AI_facingDragAutoFormationRoleWeightValue( Int roleWeight )
{
	if( roleWeight < 0 )
		return 50;
	return roleWeight;
}

//-----------------------------------------------------------------------------
Int AI_facingDragAutoFormationRoleWeight( const Object *obj )
{
	if( obj == NULL )
		return 50;

	if( obj->isKindOf( KINDOF_AIRCRAFT ) )
		return 100;
	if( obj->isKindOf( KINDOF_HEAL_PAD ) || obj->isKindOf( KINDOF_REPAIR_PAD ) || obj->isKindOf( KINDOF_HARVESTER ) )
		return 90;
	if( obj->isKindOf( KINDOF_HUGE_VEHICLE ) || obj->isKindOf( KINDOF_ARMOR_SALVAGER ) )
		return 0;
	if( obj->isKindOf( KINDOF_VEHICLE ) && !obj->isKindOf( KINDOF_DONT_AUTO_CRUSH_INFANTRY ) )
		return 10;
	if( obj->isKindOf( KINDOF_INFANTRY ) )
		return 30;
	return 50;
}

//-----------------------------------------------------------------------------
void AI_facingDragAutoFormationSortOrder( const Real *weaponRanges, const Int *roleWeights, Int count, Int orderOut[] )
{
	if( weaponRanges == NULL || roleWeights == NULL || orderOut == NULL || count <= 0 )
		return;

	for( Int i = 0; i < count; ++i )
		orderOut[ i ] = i;

	for( Int i = 1; i < count; ++i )
	{
		const Int idx = orderOut[ i ];
		const Real keyRange = weaponRanges[ idx ];
		const Int keyRole = AI_facingDragAutoFormationRoleWeightValue( roleWeights[ idx ] );
		Int j = i;
		while( j > 0 )
		{
			const Int prev = orderOut[ j - 1 ];
			const Real prevRange = weaponRanges[ prev ];
			const Int prevRole = AI_facingDragAutoFormationRoleWeightValue( roleWeights[ prev ] );
			if( prevRange < keyRange || ( prevRange == keyRange && prevRole <= keyRole ) )
				break;
			orderOut[ j ] = orderOut[ j - 1 ];
			--j;
		}
		orderOut[ j ] = idx;
	}
}

//-----------------------------------------------------------------------------
/** P_slot = P_target + Offset_X×R + Offset_Y×F ; row 0 = front (Offset_Y = 0). */
void AI_facingDragAutoFormationSlotGoal( const Coord3D *dest, Real facing, Real spacing, Int cols, Int row, Int col,
																					Coord3D *goalOut )
{
	if( dest == NULL || goalOut == NULL || spacing <= 0.0f || cols < 1 )
		return;

	const Real forwardX = Cos( facing );
	const Real forwardY = Sin( facing );
	const Real perpX = -Sin( facing );
	const Real perpY = Cos( facing );

	const Real offsetX = ( (Real)col - (Real)( cols - 1 ) * 0.5f ) * spacing;
	const Real offsetY = -(Real)row * spacing;

	goalOut->x = dest->x + perpX * offsetX + forwardX * offsetY;
	goalOut->y = dest->y + perpY * offsetX + forwardY * offsetY;
	goalOut->z = dest->z;
}

//-----------------------------------------------------------------------------
Bool AI_facingDragAutoFormationPackGoals( const Coord3D *dest, Real facing, Real widthEnvelope,
																					const Coord3D *positions, const Real *weaponRanges, const Int *roleWeights,
																					const Real *majorRadii, Int count, Coord3D *goalsOut )
{
	if( dest == NULL || positions == NULL || weaponRanges == NULL || roleWeights == NULL || majorRadii == NULL
			|| goalsOut == NULL || count <= 0 )
		return FALSE;

	if( count == 1 )
	{
		goalsOut[ 0 ] = *dest;
		return TRUE;
	}

	const Real spacing = AI_facingDragAutoFormationSpacing( majorRadii, count, -1.0f );
	const Int cols = AI_facingDragAutoFormationCols( widthEnvelope, spacing, count );
	const Int rows = AI_facingDragAutoFormationRows( count, cols );

	Coord3D centroid;
	if( !AI_facingDragSelectionCenter( positions, count, &centroid ) )
		return FALSE;

	const Real perpX = -Sin( facing );
	const Real perpY = Cos( facing );

	std::vector< Int > sortOrder( count );
	AI_facingDragAutoFormationSortOrder( weaponRanges, roleWeights, count, &sortOrder.front() );

	std::vector< Int > slotRow( count, 0 );
	std::vector< Int > slotCol( count, 0 );

	for( Int row = 0; row < rows; ++row )
	{
		const Int chunkBegin = row * cols;
		const Int chunkEnd = MIN( chunkBegin + cols, count );
		const Int chunkSize = chunkEnd - chunkBegin;
		if( chunkSize <= 0 )
			break;

		std::vector< Int > chunk;
		chunk.reserve( chunkSize );
		for( Int k = chunkBegin; k < chunkEnd; ++k )
			chunk.push_back( sortOrder[ k ] );

		std::vector< Real > lateral( chunkSize );
		for( Int i = 0; i < chunkSize; ++i )
		{
			const Int unit = chunk[ i ];
			const Real dx = positions[ unit ].x - centroid.x;
			const Real dy = positions[ unit ].y - centroid.y;
			lateral[ i ] = dx * perpX + dy * perpY;
		}

		for( Int i = 1; i < chunkSize; ++i )
		{
			const Int idx = chunk[ i ];
			const Real key = lateral[ i ];
			Int j = i;
			while( j > 0 && lateral[ j - 1 ] > key )
			{
				chunk[ j ] = chunk[ j - 1 ];
				lateral[ j ] = lateral[ j - 1 ];
				--j;
			}
			chunk[ j ] = idx;
			lateral[ j ] = key;
		}

		for( Int col = 0; col < chunkSize; ++col )
		{
			const Int unit = chunk[ col ];
			slotRow[ unit ] = row;
			slotCol[ unit ] = col;
		}
	}

	for( Int i = 0; i < count; ++i )
		AI_facingDragAutoFormationSlotGoal( dest, facing, spacing, cols, slotRow[ i ], slotCol[ i ], &goalsOut[ i ] );

	return TRUE;
}

//-----------------------------------------------------------------------------
void AI_facingDragAutoFormationPackForMovers( const Coord3D *dest, Real facing, Real widthEnvelope, Object **movers,
																							Int count, Coord3D *goalsOut )
{
	if( movers == NULL || goalsOut == NULL || count <= 0 )
		return;

	std::vector< Coord3D > positions( count );
	std::vector< Real > weaponRanges( count );
	std::vector< Int > roleWeights( count );
	std::vector< Real > majorRadii( count );

	for( Int i = 0; i < count; ++i )
	{
		Object *obj = movers[ i ];
		if( obj == NULL )
		{
			positions[ i ].zero();
			weaponRanges[ i ] = 0.0f;
			roleWeights[ i ] = 50;
			majorRadii[ i ] = PATHFIND_CELL_SIZE_F * 0.5f;
			continue;
		}

		positions[ i ] = *obj->getPosition();
		weaponRanges[ i ] = obj->getLargestWeaponRange();
		roleWeights[ i ] = AI_facingDragAutoFormationRoleWeight( obj );
		Real major = obj->getGeometryInfo().getMajorRadius();
		if( obj->getGeometryInfo().getGeomType() == GEOMETRY_BOX )
		{
			const Real minor = obj->getGeometryInfo().getMinorRadius();
			major = ( major + minor ) * 0.5f;
		}
		if( major < 0.001f )
			major = PATHFIND_CELL_SIZE_F * 0.5f;
		majorRadii[ i ] = major;
	}

	AI_facingDragAutoFormationPackGoals( dest, facing, widthEnvelope, &positions.front(), &weaponRanges.front(),
																				&roleWeights.front(), &majorRadii.front(), count, goalsOut );
}

//-----------------------------------------------------------------------------
void AI_facingDragApplyUnformedMovePace( Object **movers, Int count )
{
	if( movers == NULL || count < 2 )
		return;

	std::vector< Real > speeds;
	speeds.reserve( count );
	for( Int i = 0; i < count; ++i )
	{
		Object *obj = movers[ i ];
		if( obj == NULL )
			continue;
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai == NULL || ai->getCurLocomotor() == NULL )
			continue;
		speeds.push_back( ai->getCurLocomotor()->getMaxSpeedForCondition( BODY_PRISTINE ) );
	}
	if( speeds.empty() )
		return;

	const Real pace = AI_formationLivingPaceFromSpeeds( &speeds.front(), (Int)speeds.size() );
	for( Int i = 0; i < count; ++i )
	{
		Object *obj = movers[ i ];
		if( obj == NULL )
			continue;
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai == NULL )
			continue;
		ai->setDesiredSpeed( pace );
	}
}

//-----------------------------------------------------------------------------
/** Legacy cell-grid test helper; not used on live hold-to-direct path. */
void AI_facingDragAutoFormationGoal( const Coord3D *dest, Real facing, Real width, Real depth, Int count,
																	 Int rankIndex, Coord3D *goalOut )
{
	(void)depth;
	if( dest == NULL || goalOut == NULL || count <= 0 )
		return;
	if( rankIndex < 0 || rankIndex >= count )
		return;

	const Real packSpacing = PATHFIND_CELL_SIZE_F;
	const Int cols = AI_facingDragAutoFormationColsLegacy( width, 0.0f, count, packSpacing );
	const Int col = rankIndex % cols;
	const Int row = rankIndex / cols;

	AI_facingDragAutoFormationSlotGoal( dest, facing, packSpacing, cols, row, col, goalOut );
}

//-----------------------------------------------------------------------------
/** Unformed multi: rank along left perpendicular to facing, centered on dest. */
void AI_facingDragAutoLineGoal( const Coord3D *dest, Real facing, Real width, Int count, Int rankIndex,
																Coord3D *goalOut )
{
	if( dest == NULL || goalOut == NULL || count <= 0 )
		return;
	if( rankIndex < 0 || rankIndex >= count )
		return;

	Real spacing = width / (Real)( count > 1 ? count - 1 : 1 );
	if( spacing < PATHFIND_CELL_SIZE_F )
		spacing = PATHFIND_CELL_SIZE_F;

	const Real perpX = -Sin( facing );
	const Real perpY = Cos( facing );
	const Real centerOffset = ( (Real)rankIndex - (Real)( count - 1 ) * 0.5f ) * spacing;

	goalOut->x = dest->x + perpX * centerOffset;
	goalOut->y = dest->y + perpY * centerOffset;
	goalOut->z = dest->z;
}

//-----------------------------------------------------------------------------
/** Stable sort selected positions by projection on the line perpendicular to facing. */
void AI_facingDragRankByLateral( const Coord3D *positions, Int count, Real facing, Int rankOut[] )
{
	if( positions == NULL || rankOut == NULL || count <= 0 )
		return;

	const Real perpX = -Sin( facing );
	const Real perpY = Cos( facing );

	std::vector<Int> order( count );
	std::vector<Real> proj( count );
	for( Int i = 0; i < count; ++i )
	{
		order[ i ] = i;
		proj[ i ] = positions[ i ].x * perpX + positions[ i ].y * perpY;
	}

	for( Int i = 1; i < count; ++i )
	{
		const Int idx = order[ i ];
		const Real key = proj[ idx ];
		Int j = i;
		while( j > 0 && proj[ order[ j - 1 ] ] > key )
		{
			order[ j ] = order[ j - 1 ];
			--j;
		}
		order[ j ] = idx;
	}

	for( Int rank = 0; rank < count; ++rank )
		rankOut[ order[ rank ] ] = rank;
}

//-----------------------------------------------------------------------------
/** Formed unit: rotate stored formation offset by newFacing - baselineFacing, add to dest. */
void AI_facingDragGoalFromFormationOffset( const Coord3D *dest, Real newFacing, const Coord2D *storedOffset,
																					 Real baselineFacing, Coord3D *goalOut )
{
	if( dest == NULL || storedOffset == NULL || goalOut == NULL )
		return;

	Coord2D offset = *storedOffset;
	const Real delta = normalizeAngle( newFacing - baselineFacing );
	AI_rotateFormationOffset( &offset, delta );

	goalOut->x = dest->x + offset.x;
	goalOut->y = dest->y + offset.y;
	goalOut->z = dest->z;
}

//-----------------------------------------------------------------------------
/**
 * Formation travel facing: direction from the group's origin toward the move goal
 * (opposite of where the formation came from). Object-free so test_gameengine can link.
 */
Real AI_formationTravelFacing( const Coord3D *from, const Coord3D *to )
{
	if( from == NULL || to == NULL )
		return 0.0f;

	const Real dx = to->x - from->x;
	const Real dy = to->y - from->y;
	return ATan2( dy, dx );
}

//-----------------------------------------------------------------------------
Bool AI_formationTravelFacingLongEnough( Real distSqr )
{
	return distSqr >= sqr( PATHFIND_CELL_SIZE_F );
}

//-----------------------------------------------------------------------------
Bool AI_formationEscortNeedsHardRetarget( const Coord3D *currentGoal, const Coord3D *newSlot )
{
	if( currentGoal == NULL || newSlot == NULL )
		return TRUE;

	const Real dx = newSlot->x - currentGoal->x;
	const Real dy = newSlot->y - currentGoal->y;
	return ( dx * dx + dy * dy ) > sqr( PATHFIND_CELL_SIZE_F );
}

//-----------------------------------------------------------------------------
Bool AI_formationTravelFacingDeltaNeedsDefer( Real oldFacing, Real newFacing )
{
	return fabs( normalizeAngle( newFacing - oldFacing ) ) > ( PI / 8.0f );
}

//-----------------------------------------------------------------------------
Bool AI_formationDepartFacingNeeded( Real unitOrient, Real formationFacing )
{
	const Real REL_THRESH = 0.035f;
	return fabs( normalizeAngle( formationFacing - unitOrient ) ) > REL_THRESH;
}

//-----------------------------------------------------------------------------
Bool AI_formationShouldBankNotDepartFace( Bool alreadyMoving )
{
	return alreadyMoving;
}

//-----------------------------------------------------------------------------
Bool AI_formationTrackedPreferReverse( Real goalCos )
{
	const Real VEHICLE_REVERSE_COS = -0.34f;
	return goalCos < VEHICLE_REVERSE_COS;
}

//-----------------------------------------------------------------------------
Bool AI_trackedShouldReverseToGoal( Real goalCos, Real goalSin, Real dist, Real turnRate, Real maxSpeed )
{
	/* Rear hemisphere only. Steep-behind used to require cos < -0.34 (~110 deg), which forced a
		 pivot for short slots just behind the beam. Reverse wins when the trip at 45% speed is
		 quicker than pivoting at half TurnRate then driving at full speed — same product as
		 Locomotor::moveTowardsPositionVehicle. TurnRate 0 cannot pivot, so it always reverses. */
	if( goalCos >= 0.0f )
		return FALSE;
	if( turnRate <= 0.0f )
		return TRUE;

	const Real VEHICLE_REVERSE_SHARE = 0.45f;
	const Real TREAD_PIVOT_SHARE = 0.5f;
	const Real turnAround = ATan2( fabs( goalSin ), goalCos );
	return dist * ( 1.0f - VEHICLE_REVERSE_SHARE ) * TREAD_PIVOT_SHARE * turnRate
		< turnAround * VEHICLE_REVERSE_SHARE * maxSpeed;
}

//-----------------------------------------------------------------------------
Int AI_formationPivotDepartFaceMode( Bool onPivotSlot, Bool canTurnInPlace )
{
	if( !onPivotSlot )
		return FORMATION_PIVOT_DEPART_DEFER_FACE;
	(void)canTurnInPlace;
	return FORMATION_PIVOT_DEPART_ALIGN_DRIVE;
}

//-----------------------------------------------------------------------------
Real AI_formationPivotSlotCenterSlack( void )
{
	return PATHFIND_CELL_SIZE_F;
}

//-----------------------------------------------------------------------------
Bool AI_formationWithinPivotSlotCenter( const Coord3D *matePos, const Coord3D *slotPos )
{
	if( matePos == NULL || slotPos == NULL )
		return FALSE;

	const Real dx = matePos->x - slotPos->x;
	const Real dy = matePos->y - slotPos->y;
	const Real slack = AI_formationPivotSlotCenterSlack();
	return ( dx * dx + dy * dy ) <= slack * slack;
}

//-----------------------------------------------------------------------------
void AI_armFormationMoveFacingPending( Object *obj, AIUpdateInterface *ai, Real facing, Bool alreadyMoving )
{
	if( ai == NULL )
		return;

	ai->setPendingFormationFacing( facing );
	if( AI_formationShouldBankNotDepartFace( alreadyMoving ) )
		ai->clearPendingFormationDepartFacing();
	else if( obj != NULL && !AI_formationMemberIsFormationJet( obj ) )
		ai->setPendingFormationDepartFacing( facing );
	else
		ai->clearPendingFormationDepartFacing();
}

//-----------------------------------------------------------------------------
Bool AI_formationMemberCountsForPivotPack( const Object *obj )
{
	if( obj == NULL )
		return FALSE;
	if( obj->isEffectivelyDead() )
		return FALSE;
	if( obj->isDisabledByType( DISABLED_HELD ) )
		return FALSE;
	if( obj->isKindOf( KINDOF_IMMOBILE ) )
		return FALSE;
	if( AI_formationMemberIsFormationJet( obj ) )
		return FALSE;
	const AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if( ai == NULL || !ai->isDoingGroundMovement() )
		return FALSE;
	return TRUE;
}

//-----------------------------------------------------------------------------
static void AI_formationPivotAlignDrivePos( const Coord3D *slot, const Coord3D *unitPos,
	Real unitForward, Real departFacing, Real sign, Coord3D *alignPosOut )
{
	if( slot == NULL || unitPos == NULL || alignPosOut == NULL )
		return;

	const Real alignDist = 2.0f * PATHFIND_CELL_SIZE_F;
	alignPosOut->x = slot->x + Cos( departFacing ) * alignDist * sign;
	alignPosOut->y = slot->y + Sin( departFacing ) * alignDist * sign;
	alignPosOut->z = unitPos->z;

	Real dx = alignPosOut->x - unitPos->x;
	Real dy = alignPosOut->y - unitPos->y;
	const Real dist = sqrt( dx * dx + dy * dy );
	if( dist <= 0.1f )
		return;

	const Real fwdX = Cos( unitForward );
	const Real fwdY = Sin( unitForward );
	const Real goalCos = (fwdX * dx + fwdY * dy) / dist;
	if( AI_formationTrackedPreferReverse( goalCos ) )
	{
		alignPosOut->x = slot->x - Cos( departFacing ) * alignDist * sign;
		alignPosOut->y = slot->y - Sin( departFacing ) * alignDist * sign;
	}
}

//-----------------------------------------------------------------------------
Bool AI_formationPivotAlignDriveReady( const Coord3D *unitPos, const Coord3D *slot,
	Real unitForward, Real departFacing, Real slotSlack )
{
	if( unitPos == NULL || slot == NULL )
		return FALSE;

	Coord3D alignPosForward;
	Coord3D alignPosReverse;
	AI_formationPivotAlignDrivePos( slot, unitPos, unitForward, departFacing, 1.0f, &alignPosForward );
	AI_formationPivotAlignDrivePos( slot, unitPos, unitForward, departFacing, -1.0f, &alignPosReverse );
	const Real dxForward = unitPos->x - alignPosForward.x;
	const Real dyForward = unitPos->y - alignPosForward.y;
	if( dxForward * dxForward + dyForward * dyForward <= sqr( slotSlack ) )
		return TRUE;

	const Real dxReverse = unitPos->x - alignPosReverse.x;
	const Real dyReverse = unitPos->y - alignPosReverse.y;
	return dxReverse * dxReverse + dyReverse * dyReverse <= sqr( slotSlack );
}

//-----------------------------------------------------------------------------
Bool AI_formationMemberPivotReadyAtCenter( const Object *obj, const Coord3D *impliedCenter )
{
	if( !AI_formationMemberCountsForPivotPack( obj ) )
		return TRUE;

	const AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if( ai == NULL )
		return TRUE;
	if( !ai->hasFormationPivotTranslatePending() )
		return TRUE;
	if( ai->hasPendingFormationDepartFacing() )
		return FALSE;

	Coord2D offset;
	obj->getFormationOffset( &offset );
	Coord3D slot;
	AI_formationWorldSlot( impliedCenter, &offset, &slot );
	if( AI_formationWithinPivotSlotCenter( obj->getPosition(), &slot ) )
		return TRUE;

	/* Pivot-ready uses the tighter red-box center or the short align endpoint; entering the
		 orange slot-slack ring alone must not release the translate. */
	if( ai->hasFormationPivotTranslatePending() )
	{
		const Locomotor *loco = ai->getCurLocomotor();
		const Bool canTurnInPlace = loco ? loco->getMinSpeed() == 0.0f : false;
		if( !canTurnInPlace )
		{
			if( AI_formationPivotAlignDriveReady( obj->getPosition(), &slot, obj->getOrientation(),
					ai->getPendingFormationDepartFacing(), AI_formationPivotSlotCenterSlack() ) )
				return TRUE;
		}
	}

	return FALSE;
}

//-----------------------------------------------------------------------------
Bool AI_formationPivotReady( FormationID id, const Player *owner, const Coord3D *impliedCenter )
{
	if( id == NO_FORMATION_ID || owner == NULL || impliedCenter == NULL )
		return FALSE;

	for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
	{
		if( obj->getFormationID() != id )
			continue;
		if( obj->getControllingPlayer() != owner )
			continue;
		if( !AI_formationMemberPivotReadyAtCenter( obj, impliedCenter ) )
			return FALSE;
	}
	return TRUE;
}

//-----------------------------------------------------------------------------
Bool AI_formationAllyImmobilePathBlocker( const Object *self, const Object *other )
{
	if( self == NULL || other == NULL )
		return FALSE;
	if( self->getRelationship( other ) != ALLIES )
		return FALSE;
	if( other->isEffectivelyDead() )
		return FALSE;

	if( other->isKindOf( KINDOF_IMMOBILE ) )
		return TRUE;
	if( other->isDisabledByType( DISABLED_PARALYZED )
			|| other->isDisabledByType( DISABLED_EMP )
			|| other->isDisabledByType( DISABLED_SUBDUED )
			|| other->isDisabledByType( DISABLED_HELD )
			|| other->isDisabledByType( DISABLED_UNMANNED )
			|| other->isDisabledByType( DISABLED_HACKED ) )
		return TRUE;

	const AIUpdateInterface *aiOther = other->getAI();
	if( aiOther == NULL )
		return TRUE;

	return FALSE;
}

//-----------------------------------------------------------------------------
Bool AI_formationSolidPathBlocker( const Object *self, const Object *other )
{
	if( self == NULL || other == NULL || other == self )
		return FALSE;
	if( other->isEffectivelyDead() )
		return FALSE;

	if( AI_formationAllyImmobilePathBlocker( self, other ) )
		return TRUE;

	if( other->isKindOf( KINDOF_IMMOBILE ) )
		return TRUE;
	if( self->canCrushOrSquish( const_cast< Object * >( other ), TEST_CRUSH_OR_SQUISH ) )
		return FALSE;
	if( other->isKindOf( KINDOF_STRUCTURE ) || other->isKindOf( KINDOF_OBSTACLE )
			|| other->isKindOf( KINDOF_SHRUBBERY ) || other->isKindOf( KINDOF_OPTIMIZED_TREE ) )
		return TRUE;

	const AIUpdateInterface *aiOther = other->getAI();
	if( aiOther == NULL )
		return TRUE;
	if( !aiOther->isDoingGroundMovement() )
		return FALSE;

	return FALSE;
}

//-----------------------------------------------------------------------------
Bool AI_formationReformingMatePass( const Coord3D *myPos, const Coord3D *myGoal, Bool myPivotPhase,
	Bool myOffSlot, const Coord3D *otherPos, const Coord3D *otherGoal, Bool otherPivotPhase, Bool otherOffSlot )
{
	if( myPivotPhase || otherPivotPhase || myOffSlot || otherOffSlot )
		return TRUE;
	return AI_formationNeedsMatePass( myPos, myGoal, otherPos, otherGoal );
}

//-----------------------------------------------------------------------------
static ObjectID AI_formationPivotTranslateGateID( FormationID id, const Player *owner )
{
	ObjectID gate = INVALID_ID;
	for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
	{
		if( obj->getFormationID() != id )
			continue;
		if( obj->getControllingPlayer() != owner )
			continue;
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai == NULL || !ai->hasFormationPivotTranslatePending() )
			continue;
		const ObjectID oid = obj->getID();
		if( gate == INVALID_ID || oid < gate )
			gate = oid;
	}
	return gate;
}

//-----------------------------------------------------------------------------
static void AI_issueFormationPivotTranslateToMember( Object *obj, AIUpdateInterface *ai,
	CommandSourceType cmdSource )
{
	const Coord3D translateDest = ai->getFormationPivotTranslateDest();
	const Int pathCount = ai->getFormationPivotTranslatePathCount();
	std::vector< Coord3D > path;
	if( pathCount > 0 )
	{
		path.reserve( pathCount );
		const Coord3D *stored = ai->getFormationPivotTranslatePath();
		for( Int i = 0; i < pathCount; ++i )
			path.push_back( stored[ i ] );
	}
	ai->clearFormationPivotTranslate();

	if( !path.empty() )
	{
		TheAI->pathfinder()->adjustDestination( obj, ai->getLocomotorSet(), &path.back(), NULL );
		ai->aiFollowPath( &path, NULL, cmdSource );
	}
	else
	{
		Coord3D dest = translateDest;
		TheAI->pathfinder()->adjustDestination( obj, ai->getLocomotorSet(), &dest, NULL );
		ai->aiMoveToPosition( &dest, cmdSource );
	}
}

//-----------------------------------------------------------------------------
void AI_tryFormationPivotTranslate( Object *obj, AIUpdateInterface *ai, CommandSourceType cmdSource )
{
	if( obj == NULL || ai == NULL || !ai->hasFormationPivotTranslatePending() )
		return;

	const FormationID id = obj->getFormationID();
	if( id == NO_FORMATION_ID )
	{
		AI_issueFormationPivotTranslateToMember( obj, ai, cmdSource );
		return;
	}

	const Player *owner = obj->getControllingPlayer();
	Coord3D center;
	if( !AI_formationImpliedCenter( id, owner, &center ) )
		return;
	if( !AI_formationPivotReady( id, owner, &center ) )
		return;
	if( obj->getID() != AI_formationPivotTranslateGateID( id, owner ) )
		return;

	for( Object *member = TheGameLogic->getFirstObject(); member != NULL; member = member->getNextObject() )
	{
		if( member->getFormationID() != id )
			continue;
		if( member->getControllingPlayer() != owner )
			continue;
		AIUpdateInterface *memberAI = member->getAIUpdateInterface();
		if( memberAI == NULL || !memberAI->hasFormationPivotTranslatePending() )
			continue;
		AI_issueFormationPivotTranslateToMember( member, memberAI, cmdSource );
	}
}

//-----------------------------------------------------------------------------
void AI_issueFormationGroundMove( Object *obj, AIUpdateInterface *ai, const Coord3D *translateDest,
	const Coord3D *path, Int pathCount, CommandSourceType cmdSource, Bool alreadyMoving )
{
	if( obj == NULL || ai == NULL || translateDest == NULL )
		return;

	const Bool usePivot = obj->getFormationID() != NO_FORMATION_ID
		&& !AI_formationShouldBankNotDepartFace( alreadyMoving )
		&& AI_formationMemberCountsForPivotPack( obj );

	if( !usePivot )
	{
		ai->clearFormationPivotTranslate();
		if( path != NULL && pathCount > 0 )
		{
			std::vector< Coord3D > pathVec;
			pathVec.reserve( pathCount );
			for( Int i = 0; i < pathCount; ++i )
				pathVec.push_back( path[ i ] );
			Coord3D tail = pathVec.back();
			TheAI->pathfinder()->adjustDestination( obj, ai->getLocomotorSet(), &tail, NULL );
			ai->aiFollowPath( &pathVec, NULL, cmdSource );
		}
		else
		{
			Coord3D dest = *translateDest;
			TheAI->pathfinder()->adjustDestination( obj, ai->getLocomotorSet(), &dest, NULL );
			ai->aiMoveToPosition( &dest, cmdSource );
		}
		if( obj->getFormationID() != NO_FORMATION_ID )
			AI_armFormationMoveFacingPending( obj, ai, obj->getFormationFacing(), alreadyMoving );
		return;
	}

	Coord3D center;
	if( !AI_formationImpliedCenter( obj->getFormationID(), obj->getControllingPlayer(), &center ) )
	{
		Coord3D dest = *translateDest;
		TheAI->pathfinder()->adjustDestination( obj, ai->getLocomotorSet(), &dest, NULL );
		ai->aiMoveToPosition( &dest, cmdSource );
		AI_armFormationMoveFacingPending( obj, ai, obj->getFormationFacing(), alreadyMoving );
		return;
	}

	Coord2D offset;
	obj->getFormationOffset( &offset );
	Coord3D pivotSlot;
	AI_formationWorldSlot( &center, &offset, &pivotSlot );
	pivotSlot.z = AI_formationAirborneDestZ( obj,
		TheTerrainLogic->getGroundHeight( pivotSlot.x, pivotSlot.y ) );

	ai->setFormationPivotTranslate( translateDest, path, pathCount );
	TheAI->pathfinder()->adjustDestination( obj, ai->getLocomotorSet(), &pivotSlot, NULL );
	ai->aiMoveToPosition( &pivotSlot, cmdSource );
	AI_armFormationMoveFacingPending( obj, ai, obj->getFormationFacing(), FALSE );
}

//-----------------------------------------------------------------------------
Bool AI_formationSlotApproachShouldSlowNotReverse( Real unitForward, const Coord2D *toSlot, Bool mateAhead )
{
	if( !mateAhead || toSlot == NULL )
		return FALSE;

	const Real fwdX = Cos( unitForward );
	const Real fwdY = Sin( unitForward );
	const Real dot = toSlot->x * fwdX + toSlot->y * fwdY;
	return dot < 0.0f;
}

//-----------------------------------------------------------------------------
/**
 * Escort slot goal: leader anchor plus mate world delta relative to leader offset.
 * Same convention as AI_formationWorldSlot and friend_moveFormationToPos (stored offsets
 * are already world displacements from formation center). formationFacing is unused here;
 * callers keep it for turn-damping via AI_formationEscortAheadSpeedFactor.
 * Object-free so test_gameengine can link to it.
 */
void AI_formationEscortSlotPos( const Coord3D *leaderPos, const Coord2D *leaderOffset, const Coord2D *mateOffset,
																	Real formationFacing, Coord3D *goalOut )
{
	if( leaderPos == NULL || leaderOffset == NULL || mateOffset == NULL || goalOut == NULL )
		return;

	(void)formationFacing;

	Coord2D rel;
	rel.x = mateOffset->x - leaderOffset->x;
	rel.y = mateOffset->y - leaderOffset->y;

	goalOut->x = leaderPos->x + rel.x;
	goalOut->y = leaderPos->y + rel.y;
	goalOut->z = leaderPos->z;
}

//-----------------------------------------------------------------------------
void AI_formationDestFromPrimary( const Coord3D *click, const Coord2D *primaryOffset, const Coord2D *mateOffset,
																	Real formationFacing, Coord3D *mateDestOut )
{
	AI_formationEscortSlotPos( click, primaryOffset, mateOffset, formationFacing, mateDestOut );
}

//-----------------------------------------------------------------------------
Real AI_formationAirborneDestZ( const Object *unit, Real groundZAtDest )
{
	if( unit == NULL )
		return groundZAtDest;

	const AIUpdateInterface *ai = unit->getAIUpdateInterface();
	if( ai == NULL || ai->isDoingGroundMovement() )
		return groundZAtDest;

	const Locomotor *loco = ai->getCurLocomotor();
	if( loco != NULL && loco->getPreferredHeight() != 0.0f )
		return groundZAtDest + loco->getPreferredHeight();

	return unit->getPosition()->z;
}

//-----------------------------------------------------------------------------
Real AI_formationAirborneSlotZ( const Object *unit, const Object *leader, Real groundZAtSlot )
{
	if( unit == NULL )
		return groundZAtSlot;

	const AIUpdateInterface *ai = unit->getAIUpdateInterface();
	if( ai == NULL || ai->isDoingGroundMovement() )
		return groundZAtSlot;

	if( leader != NULL )
	{
		const AIUpdateInterface *leaderAI = leader->getAIUpdateInterface();
		if( leaderAI != NULL && !leaderAI->isDoingGroundMovement() )
			return leader->getPosition()->z;
	}

	return AI_formationAirborneDestZ( unit, groundZAtSlot );
}

static Bool AI_collectLivingFormationMembers( FormationID id, const Player *owner, std::vector< Object * > *out );
static Bool AI_tryRequestAirborneControllerMove( FormationID id, const Player *owner, const Coord3D *dest );

//-----------------------------------------------------------------------------
Real AI_formationLivingPaceFromSpeeds( const Real *speeds, Int count )
{
	if( speeds == NULL || count <= 0 )
		return 9999999999.9f;

	Real pace = 9999999999.9f;
	for( Int i = 0; i < count; ++i )
	{
		if( pace > speeds[ i ] )
			pace = speeds[ i ];
	}
	return pace;
}

//-----------------------------------------------------------------------------
Real AI_formationLivingPace( FormationID id, const Player *owner )
{
	if( id == NO_FORMATION_ID || owner == NULL )
		return 9999999999.9f;

	std::vector< Object * > members;
	if( !AI_collectLivingFormationMembers( id, owner, &members ) )
		return 9999999999.9f;

	Real pace = 9999999999.9f;
	for( size_t i = 0; i < members.size(); ++i )
	{
		Object *member = members[ i ];
		if( member->isKindOf( KINDOF_IMMOBILE ) )
			continue;

		AIUpdateInterface *memberAI = member->getAIUpdateInterface();
		if( memberAI == NULL )
			continue;

		const Real maxSpeed = memberAI->getCurLocomotorSpeed();
		if( pace > maxSpeed
				&& IS_CONDITION_BETTER( member->getBodyModule()->getDamageState(),
					TheGlobalData->m_movementPenaltyDamageState ) )
			pace = maxSpeed;
	}
	return pace;
}

//-----------------------------------------------------------------------------
Real AI_formationSlotSlack( void )
{
	return PATHFIND_CELL_SIZE_F * 2.0f;
}

//-----------------------------------------------------------------------------
Bool AI_formationWithinSlotSlack( const Coord3D *matePos, const Coord3D *slotPos )
{
	if( matePos == NULL || slotPos == NULL )
		return FALSE;

	const Real dx = matePos->x - slotPos->x;
	const Real dy = matePos->y - slotPos->y;
	const Real slack = AI_formationSlotSlack();
	return ( dx * dx + dy * dy ) <= slack * slack;
}

//-----------------------------------------------------------------------------
Bool AI_formationSkipCrowdThrottle( const Coord3D *myPos, const Coord3D *myGoal, const Coord3D *otherPos,
																		const Coord3D *otherGoal )
{
	if( myPos == NULL || myGoal == NULL || otherPos == NULL || otherGoal == NULL )
		return FALSE;

	return AI_formationWithinSlotSlack( myPos, myGoal )
			&& AI_formationWithinSlotSlack( otherPos, otherGoal );
}

//-----------------------------------------------------------------------------
Real AI_formationMateAlongRelativeSlot( const Coord3D *matePos, const Coord3D *slotPos, Real formationFacing )
{
	if( matePos == NULL || slotPos == NULL )
		return 0.0f;

	const Real forwardX = Cos( formationFacing );
	const Real forwardY = Sin( formationFacing );
	const Real relX = matePos->x - slotPos->x;
	const Real relY = matePos->y - slotPos->y;
	return relX * forwardX + relY * forwardY;
}

//-----------------------------------------------------------------------------
static Real AI_formationPrimaryWaitFactorOneMate( Real along )
{
	if( along >= 0.0f )
		return 1.0f;

	const Real behind = -along;
	const Real slack = AI_formationSlotSlack();
	if( behind <= slack )
		return 1.0f;

	const Real excess = behind - slack;
	Real factor = 1.0f - excess / ( PATHFIND_CELL_SIZE_F * 4.0f );
	if( factor < 0.35f )
		factor = 0.35f;
	return factor;
}

//-----------------------------------------------------------------------------
Real AI_formationPrimaryWaitFactor( const Real *mateAlongValues, Int count )
{
	if( mateAlongValues == NULL || count <= 0 )
		return 1.0f;

	Real wait = 1.0f;
	for( Int i = 0; i < count; ++i )
	{
		const Real factor = AI_formationPrimaryWaitFactorOneMate( mateAlongValues[ i ] );
		if( factor < wait )
			wait = factor;
	}
	return wait;
}

//-----------------------------------------------------------------------------
Real AI_formationPackRemainXY( const Coord3D *pos, const Coord3D *goal )
{
	if( pos == NULL || goal == NULL )
		return 0.0f;

	const Real dx = pos->x - goal->x;
	const Real dy = pos->y - goal->y;
	return (Real)sqrt( dx * dx + dy * dy );
}

//-----------------------------------------------------------------------------
Real AI_formationPackMedianRemain( const Real *remains, Int count )
{
	if( remains == NULL || count <= 0 )
		return 0.0f;

	std::vector< Real > sorted( remains, remains + count );
	for( Int i = 0; i < count - 1; ++i )
	{
		for( Int j = i + 1; j < count; ++j )
		{
			if( sorted[ j ] < sorted[ i ] )
			{
				const Real tmp = sorted[ i ];
				sorted[ i ] = sorted[ j ];
				sorted[ j ] = tmp;
			}
		}
	}
	return sorted[ count / 2 ];
}

//-----------------------------------------------------------------------------
Real AI_formationPackProgressSpeedFactor( Real remain, Real medianRemain )
{
	const Real delta = remain - medianRemain;
	const Real slack = AI_formationSlotSlack();
	if( delta >= -slack )
		return 1.0f;

	const Real excess = ( -delta ) - slack;
	Real factor = 1.0f - excess / ( PATHFIND_CELL_SIZE_F * 4.0f );
	if( factor < 0.35f )
		factor = 0.35f;
	return factor;
}

//-----------------------------------------------------------------------------
static Bool AI_formationPaceMemberGoal( Object *obj, AIUpdateInterface *ai, Coord3D *out )
{
	if( obj == NULL || ai == NULL || out == NULL )
		return FALSE;
	if( !ai->isMoving() && !ai->isWaitingForPath() )
		return FALSE;

	Path *path = ai->getPath();
	if( path != NULL )
	{
		PathNode *last = path->getLastNode();
		if( last != NULL )
		{
			*out = *last->getPosition();
			return TRUE;
		}
	}

	const Coord3D *goal = ai->getGoalPosition();
	if( goal != NULL )
	{
		*out = *goal;
		return TRUE;
	}

	*out = *ai->friend_getRequestedDestination();
	return TRUE;
}

//-----------------------------------------------------------------------------
void AI_refreshFormationMovePace( Object *obj, AIUpdateInterface *ai )
{
	if( obj == NULL || ai == NULL )
		return;
	if( ai->hasFormationPivotTranslatePending() )
		AI_tryFormationPivotTranslate( obj, ai, CMD_FROM_PLAYER );
	if( obj->getFormationID() == NO_FORMATION_ID )
		return;
	// Escort mates use updateFormationEscort catch-up (behind → FAST_AS_POSSIBLE); do not cap here.
	if( ai->isFormationEscorting() )
		return;
	if( !ai->isMoving() )
		return;

	const FormationID id = obj->getFormationID();
	const Player *owner = obj->getControllingPlayer();
	const Real pace = AI_formationLivingPace( id, owner );

	Coord3D myGoal;
	if( !AI_formationPaceMemberGoal( obj, ai, &myGoal ) )
		return;
	const Real myRemain = AI_formationPackRemainXY( obj->getPosition(), &myGoal );

	std::vector< Object * > members;
	std::vector< Real > remains;
	if( AI_collectLivingFormationMembers( id, owner, &members ) )
	{
		for( size_t i = 0; i < members.size(); ++i )
		{
			Object *mate = members[ i ];
			AIUpdateInterface *mateAI = mate->getAIUpdateInterface();
			if( mateAI == NULL )
				continue;

			Coord3D mateGoal;
			if( !AI_formationPaceMemberGoal( mate, mateAI, &mateGoal ) )
				continue;
			remains.push_back( AI_formationPackRemainXY( mate->getPosition(), &mateGoal ) );
		}
	}

	Real target = pace;
	if( !remains.empty() )
	{
		const Real median = AI_formationPackMedianRemain( &remains.front(), (Int)remains.size() );
		const Real delta = myRemain - median;
		const Real slack = AI_formationSlotSlack();
		if( delta > slack )
			target = FAST_AS_POSSIBLE;
		else
			target = pace * AI_formationPackProgressSpeedFactor( myRemain, median );
	}

	ai->setDesiredSpeed( target );
}

//-----------------------------------------------------------------------------
/**
 * Assemble throttle when a mate is ahead of its implied-center slot (no heading damp).
 * Object-free so test_gameengine can link to it.
 */
Real AI_formationAssembleSpeedFactor( const Coord3D *matePos, const Coord3D *slotPos, Real formationFacing )
{
	if( matePos == NULL || slotPos == NULL )
		return 1.0f;

	const Real forwardX = Cos( formationFacing );
	const Real forwardY = Sin( formationFacing );
	const Real relX = matePos->x - slotPos->x;
	const Real relY = matePos->y - slotPos->y;
	const Real along = relX * forwardX + relY * forwardY;

	if( along < 0.0f )
		return 1.0f;
	const Real slack = AI_formationSlotSlack();
	if( along > slack )
	{
		const Real ahead = along - slack;
		Real factor = 1.0f - ahead / ( PATHFIND_CELL_SIZE_F * 4.0f );
		if( factor < 0.35f )
			factor = 0.35f;
		return factor;
	}

	return 1.0f;
}

//-----------------------------------------------------------------------------
/**
 * Speed damping when a mate is ahead of its slot or turning too fast relative to formation facing.
 * Object-free so test_gameengine can link to it.
 */
Real AI_formationEscortAheadSpeedFactor( const Coord3D *matePos, const Coord3D *slotPos, Real formationFacing,
																							Real mateHeading )
{
	if( matePos == NULL || slotPos == NULL )
		return 1.0f;

	const Real forwardX = Cos( formationFacing );
	const Real forwardY = Sin( formationFacing );
	const Real relX = matePos->x - slotPos->x;
	const Real relY = matePos->y - slotPos->y;
	const Real along = relX * forwardX + relY * forwardY;

	Real factor = 1.0f;
	if( along < 0.0f )
		return 1.0f;
	const Real slack = AI_formationSlotSlack();
	if( along > slack )
	{
		const Real ahead = along - slack;
		factor = 1.0f - ahead / ( PATHFIND_CELL_SIZE_F * 4.0f );
		if( factor < 0.35f )
			factor = 0.35f;
	}

	const Real headingErr = fabs( normalizeAngle( mateHeading - formationFacing ) );
	if( headingErr > PI / 8.0f )
	{
		Real turnScale = 1.0f - ( headingErr - PI / 8.0f ) / PI;
		if( turnScale < factor )
			factor = turnScale;
		if( factor < 0.35f )
			factor = 0.35f;
	}

	return factor;
}

//-----------------------------------------------------------------------------
/**
 * Escort mate desired speed from leader pace, slot along-axis, and ahead damp factor.
 * More than slack behind → uncapped catch-up; on/near/slightly behind or ahead → leaderSpeed * aheadFactor.
 */
Real AI_formationEscortDesiredSpeed( Real leaderSpeed, Real alongSlot, Real aheadFactor )
{
	const Real slack = AI_formationSlotSlack();
	if( alongSlot < -slack )
		return FAST_AS_POSSIBLE;
	return leaderSpeed * aheadFactor;
}

//-----------------------------------------------------------------------------
/** Idle MOVE escort: jet/heli leaders keep escort even when pathfinder still has a stale goal. */
Bool AI_formationIdleLeaderHoldMoveEscort( Bool jetKeeps, Bool heliKeeps )
{
	return jetKeeps || heliKeeps;
}

//-----------------------------------------------------------------------------
/** Airborne MOVE hold-station (no retarget): within slack + idle leader, except jet orbit hold. */
Bool AI_formationEscortHoldStationAllowed( Bool airborneMoveEscort, Bool leaderStillGoing, Bool withinSlotSlack,
																						Bool jetOrbitHold )
{
	return airborneMoveEscort && !leaderStillGoing && withinSlotSlack && !jetOrbitHold;
}

//-----------------------------------------------------------------------------
/** Jet orbit hold: idle mates hard-retarget live slots (ignore slow-not-reverse soft path). */
Bool AI_formationJetOrbitHoldNeedsHardRetarget( Bool jetOrbitHold, Bool effectivelyMoving )
{
	return jetOrbitHold && !effectivelyMoving;
}

//-----------------------------------------------------------------------------
/** Jet orbit-hold escort pace: catch-up past slack; else cruise floored at minSpeed (no ahead/group damp). */
Real AI_formationJetOrbitHoldDesiredSpeed( Real cruiseSpeed, Real alongSlot, Real escortSlack, Real minSpeed )
{
	if( alongSlot < -escortSlack )
		return FAST_AS_POSSIBLE;
	return MAX( cruiseSpeed, minSpeed );
}

//-----------------------------------------------------------------------------
/**
 * Jet moveTowardsPositionJet zeros heading error when the goal is inside the turn circle.
 * Formation slots are usually inside that circle — project a reachable steer point ahead of the
 * nose (≥ turnRadius) with lateral bias toward the slot so the jet actually banks to join.
 */
void AI_formationJetSlotSteerGoal( const Coord3D *matePos, const Coord3D *slotPos, Real unitForward,
																	 Real turnRadius, Coord3D *goalOut )
{
	if( goalOut == NULL )
		return;
	if( matePos == NULL || slotPos == NULL )
	{
		if( slotPos != NULL )
			*goalOut = *slotPos;
		return;
	}

	*goalOut = *slotPos;
	if( turnRadius <= 0.0f )
		return;

	const Real dx = slotPos->x - matePos->x;
	const Real dy = slotPos->y - matePos->y;
	const Real distSqr = dx * dx + dy * dy;
	if( distSqr >= sqr( turnRadius ) )
		return;

	const Real fwdX = Cos( unitForward );
	const Real fwdY = Sin( unitForward );
	const Real latX = -fwdY;
	const Real latY = fwdX;
	const Real along = dx * fwdX + dy * fwdY;
	const Real lateral = dx * latX + dy * latY;
	const Real ahead = ( along > turnRadius ) ? along : turnRadius;
	goalOut->x = matePos->x + fwdX * ahead + latX * lateral;
	goalOut->y = matePos->y + fwdY * ahead + latY * lateral;
	goalOut->z = slotPos->z;
}

//-----------------------------------------------------------------------------
/** Jet orbit-hold pack radius: MAX(0, leaderOrbitRadius) + formationExtent. */
Real AI_formationJetOrbitHoldRadiusLimit( Real leaderOrbitRadius, Real mateMinTurnRadius, Real formationExtent )
{
	(void)mateMinTurnRadius;
	const Real leader = MAX( 0.0f, leaderOrbitRadius );
	return leader + formationExtent;
}

//-----------------------------------------------------------------------------
/** Mate parallel orbit center: leader center + rotated (mate − leader) formation offset. */
void AI_formationJetOrbitHoldParallelCenter( const Coord3D *orbitCenter, const Coord2D *leaderOffset,
																						 const Coord2D *mateOffset, Real formationFacing, Coord3D *mateCenterOut )
{
	if( orbitCenter == NULL || leaderOffset == NULL || mateOffset == NULL || mateCenterOut == NULL )
		return;

	Coord2D rel;
	rel.x = mateOffset->x - leaderOffset->x;
	rel.y = mateOffset->y - leaderOffset->y;
	AI_rotateFormationOffset( &rel, formationFacing );

	mateCenterOut->x = orbitCenter->x + rel.x;
	mateCenterOut->y = orbitCenter->y + rel.y;
	mateCenterOut->z = orbitCenter->z;
}

//-----------------------------------------------------------------------------
/** Angular station on shared leader orbit from leader phase + formation lateral offset. */
void AI_formationJetOrbitHoldSharedStation( const Coord3D *orbitCenter, Real packRadius, const Coord3D *leaderPos,
																				 const Coord2D *leaderOffset, const Coord2D *mateOffset, Real formationFacing,
																				 Coord3D *stationOut )
{
	if( orbitCenter == NULL || packRadius <= 0.0f || leaderPos == NULL || leaderOffset == NULL || mateOffset == NULL
			|| stationOut == NULL )
		return;

	const Real leaderAngle = ATan2( leaderPos->y - orbitCenter->y, leaderPos->x - orbitCenter->x );

	Coord2D rel;
	rel.x = mateOffset->x - leaderOffset->x;
	rel.y = mateOffset->y - leaderOffset->y;
	AI_rotateFormationOffset( &rel, formationFacing );

	const Real lateral = -rel.x * Sin( leaderAngle ) + rel.y * Cos( leaderAngle );
	const Real phaseDelta = ATan2( lateral, packRadius );
	const Real stationAngle = leaderAngle + phaseDelta;

	stationOut->x = orbitCenter->x + Cos( stationAngle ) * packRadius;
	stationOut->y = orbitCenter->y + Sin( stationAngle ) * packRadius;
	stationOut->z = leaderPos->z;
}

//-----------------------------------------------------------------------------
/** Pack goal on shared circle at stationAngle − PI/8 (clockwise ahead of station). */
void AI_formationJetOrbitHoldStationGoal( const Coord3D *orbitCenter, Real packRadius, Real stationAngle,
																				Coord3D *goalOut )
{
	if( orbitCenter == NULL || goalOut == NULL || packRadius <= 0.0f )
		return;

	const Real angle = stationAngle - PI / 8.0f;
	goalOut->x = orbitCenter->x + Cos( angle ) * packRadius;
	goalOut->y = orbitCenter->y + Sin( angle ) * packRadius;
	goalOut->z = orbitCenter->z;
}

//-----------------------------------------------------------------------------
/** Point on mate orbit circle ahead clockwise (side −1, −PI/8 like maintainCurrentPositionWings). */
void AI_formationJetOrbitHoldPackGoal( const Coord3D *matePos, const Coord3D *mateCenter, Real packRadius,
																		 Coord3D *goalOut )
{
	if( matePos == NULL || mateCenter == NULL || goalOut == NULL || packRadius <= 0.0f )
		return;

	const Real dx = matePos->x - mateCenter->x;
	const Real dy = matePos->y - mateCenter->y;
	Real angle = ATan2( dy, dx );
	angle -= PI / 8.0f;

	goalOut->x = mateCenter->x + Cos( angle ) * packRadius;
	goalOut->y = mateCenter->y + Sin( angle ) * packRadius;
	goalOut->z = matePos->z;
}

//-----------------------------------------------------------------------------
/** Pull escort goal radially onto orbitRadiusLimit when farther from orbitCenter (z unchanged). */
void AI_formationJetOrbitHoldClampGoal( const Coord3D *orbitCenter, Real orbitRadiusLimit, Coord3D *goalInOut )
{
	if( orbitCenter == NULL || goalInOut == NULL || orbitRadiusLimit <= 0.0f )
		return;

	const Real dx = goalInOut->x - orbitCenter->x;
	const Real dy = goalInOut->y - orbitCenter->y;
	const Real distSqr = dx * dx + dy * dy;
	if( distSqr <= sqr( orbitRadiusLimit ) )
		return;

	const Real dist = sqrt( distSqr );
	if( dist <= 0.0f )
		return;

	const Real scale = orbitRadiusLimit / dist;
	goalInOut->x = orbitCenter->x + dx * scale;
	goalInOut->y = orbitCenter->y + dy * scale;
}

//-----------------------------------------------------------------------------
Real AI_formationJetOrbitHoldSteerTurnRadius( Real instTurnRadius, Real orbitRadiusLimit )
{
	if( instTurnRadius <= 0.0f || orbitRadiusLimit <= 0.0f )
		return instTurnRadius;
	return MIN( instTurnRadius, orbitRadiusLimit );
}

//-----------------------------------------------------------------------------
Real AI_airborneFormationSpacing( void )
{
	return PATHFIND_CELL_SIZE_F * 4.0f;
}

//-----------------------------------------------------------------------------
Int AI_airborneFormationLayoutCount( void )
{
	return AIRBORNE_FORMATION_LAYOUT_COUNT;
}

//-----------------------------------------------------------------------------
Int AI_airborneFormationHeliLayoutCount( void )
{
	return AIRBORNE_FORMATION_HELI_LAYOUT_COUNT;
}

//-----------------------------------------------------------------------------
UnsignedByte AI_airborneFormationLayoutCycle( UnsignedByte layout, Bool includeNone )
{
	if( !includeNone && layout >= AIRBORNE_FORMATION_LAYOUT_COUNT )
		return 0;
	const Int count = includeNone ? AIRBORNE_FORMATION_HELI_LAYOUT_COUNT : AIRBORNE_FORMATION_LAYOUT_COUNT;
	return (UnsignedByte)( ( layout + 1 ) % count );
}

//-----------------------------------------------------------------------------
UnsignedByte AI_airborneFormationLayoutCycle( UnsignedByte layout )
{
	return AI_airborneFormationLayoutCycle( layout, FALSE );
}

//-----------------------------------------------------------------------------
const char *AI_airborneFormationLayoutName( UnsignedByte layout )
{
	static const char *const NAMES[ AIRBORNE_FORMATION_HELI_LAYOUT_COUNT ] =
	{
		"Finger-Four",
		"Vic",
		"Trail",
		"Line Abreast",
		"Echelon",
		"Diamond",
		"Wedge",
		"Fluid Four",
		"None",
	};
	layout %= AIRBORNE_FORMATION_HELI_LAYOUT_COUNT;
	return NAMES[ layout ];
}

//-----------------------------------------------------------------------------
Bool AI_airborneFormationLayoutIsNone( UnsignedByte layout )
{
	return layout == AIRBORNE_FORMATION_LAYOUT_NONE;
}

//-----------------------------------------------------------------------------
void AI_airborneFormationNoneOffset( const Coord3D *pos, const Coord3D *center, Coord2D *offsetOut )
{
	if( offsetOut == NULL )
		return;
	if( pos == NULL || center == NULL )
	{
		offsetOut->x = 0.0f;
		offsetOut->y = 0.0f;
		return;
	}
	offsetOut->x = pos->x - center->x;
	offsetOut->y = pos->y - center->y;
}

//-----------------------------------------------------------------------------
Bool AI_objectQualifiesForAirborneFormation( const Object *obj )
{
	if( obj == NULL )
		return FALSE;
	if( obj->isUsingAirborneLocomotor() )
		return TRUE;
	if( obj->isKindOf( KINDOF_AIRCRAFT ) )
		return TRUE;
	if( obj->isKindOf( KINDOF_PRODUCED_AT_HELIPAD ) )
		return TRUE;
	return FALSE;
}

//-----------------------------------------------------------------------------
Bool AI_formationMemberIsFormationJet( const Object *obj )
{
	if( obj == NULL || obj->getFormationID() == NO_FORMATION_ID )
		return FALSE;
	const AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if( ai == NULL )
		return FALSE;
	const Locomotor *loco = ai->getCurLocomotor();
	return loco != NULL && loco->getMinSpeed() > 0.0f;
}

//-----------------------------------------------------------------------------
static Bool AI_formationJetInAirfieldOps( const Object *obj )
{
	if( obj == NULL )
		return TRUE;
	if( !obj->isUsingAirborneLocomotor() )
		return TRUE;

	const AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if( ai == NULL )
		return TRUE;

	const JetAIUpdate *jetAI = ai->getJetAIUpdate();
	if( jetAI == NULL )
		return FALSE;

	if( jetAI->isTaxiingToParking() || jetAI->isReloading() )
		return TRUE;
	if( jetAI->friend_isTakeoffOrLandingInProgress() )
		return TRUE;
	if( jetAI->isReturningForLanding() )
		return TRUE;

	return FALSE;
}

//-----------------------------------------------------------------------------
Bool AI_formationJetLeaderKeepsMoveEscort( const Object *leader )
{
	if( !AI_formationMemberIsFormationJet( leader ) )
		return FALSE;
	if( !leader->isUsingAirborneLocomotor() )
		return FALSE;
	if( !leader->isAboveTerrain() )
		return FALSE;
	if( AI_formationJetInAirfieldOps( leader ) )
		return FALSE;
	return TRUE;
}

//-----------------------------------------------------------------------------
Bool AI_formationHeliLeaderKeepsMoveEscort( const Object *leader )
{
	if( leader == NULL || leader->getFormationID() == NO_FORMATION_ID )
		return FALSE;
	if( !leader->isUsingAirborneLocomotor() )
		return FALSE;
	const AIUpdateInterface *ai = leader->getAIUpdateInterface();
	if( ai == NULL )
		return FALSE;
	const Locomotor *loco = ai->getCurLocomotor();
	if( loco == NULL || !loco->isHelicopter( leader ) )
		return FALSE;
	return TRUE;
}

//-----------------------------------------------------------------------------
static Bool AI_collectLivingFormationMembers( FormationID id, const Player *owner, std::vector< Object * > *out )
{
	if( id == NO_FORMATION_ID || owner == NULL || out == NULL )
		return FALSE;
	out->clear();
	for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
	{
		if( obj->getFormationID() != id )
			continue;
		if( obj->getControllingPlayer() != owner )
			continue;
		if( obj->isEffectivelyDead() )
			continue;
		if( obj->getAIUpdateInterface() == NULL )
			continue;
		if( obj->isDisabledByType( DISABLED_HELD ) )
			continue;
		out->push_back( obj );
	}
	return !out->empty();
}

//-----------------------------------------------------------------------------
void AI_syncAirborneFormationController( FormationID id, const Player *owner )
{
	if( id == NO_FORMATION_ID || owner == NULL )
		return;

	std::vector< Object * > members;
	if( !AI_collectLivingFormationMembers( id, owner, &members ) || members.empty() )
		return;
	if( !AI_formationMembersAreAllAirborne( members ) )
		return;

	FormationController *ctrl = FormationControllerRegistry::getInstance()->getOrCreate( id );
	if( ctrl == NULL )
		return;

	const FormationReference *refBefore = ctrl->getReference();
	const Bool referenceUnset =
			( refBefore->position.x == 0.0f && refBefore->position.y == 0.0f
				&& refBefore->currentSpeed <= 0.0f && !ctrl->getOrbit()->active );

	const UnsignedByte layout = members.front()->getFormationLayout();
	const Real formationFacing = members.front()->getFormationFacing();
	const Bool noneLayout = AI_airborneFormationLayoutIsNone( layout );

	Bool allJet = TRUE;
	Real groupMin = 1.0e30f;
	Real groupMax = 0.0f;

	for( size_t i = 0; i < members.size(); ++i )
	{
		Object *obj = members[ i ];
		Bool isJet = FALSE;
		Bool isHeli = FALSE;
		if( !AI_formationMoveMemberAirborneType( obj, &isJet, &isHeli ) )
		{
			allJet = FALSE;
			continue;
		}
		if( !isJet )
			allJet = FALSE;

		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		const Locomotor *loco = ai != NULL ? ai->getCurLocomotor() : NULL;
		if( loco != NULL )
		{
			const BodyDamageType damage = obj->getBodyModule()->getDamageState();
			const Real minSpd = loco->getMinSpeed();
			const Real maxSpd = loco->getMaxSpeedForCondition( damage );
			if( minSpd > 0.0f )
				groupMin = MIN( groupMin, minSpd );
			if( maxSpd > 0.0f )
				groupMax = MAX( groupMax, maxSpd );
		}
	}

	ctrl->clearMembers();
	ctrl->setLayout( layout );
	ctrl->setPackIsFixedWing( allJet ? TRUE : FALSE );
	if( groupMin < 1.0e29f && groupMax > groupMin )
		ctrl->setGroupSpeedNominals( groupMin, groupMax );

	for( size_t i = 0; i < members.size(); ++i )
	{
		Object *obj = members[ i ];
		Coord2D offset;
		obj->getFormationOffset( &offset );

		if( noneLayout )
		{
			ctrl->setNoneWorldOffset( obj->getID(), &offset );
			Coord2D zero;
			zero.x = 0.0f;
			zero.y = 0.0f;
			ctrl->setMemberSlot( obj->getID(), &zero );
		}
		else
		{
			Coord2D local = offset;
			AI_rotateFormationOffset( &local, -formationFacing );
			ctrl->setMemberSlot( obj->getID(), &local );
		}
	}

	if( referenceUnset )
	{
		Coord3D center;
		if( !AI_formationImpliedCenter( id, owner, &center ) )
		{
			center = *members.front()->getPosition();
			for( size_t j = 1; j < members.size(); ++j )
			{
				const Coord3D *pos = members[ j ]->getPosition();
				center.x += pos->x;
				center.y += pos->y;
				center.z += pos->z;
			}
			const Real inv = 1.0f / (Real)members.size();
			center.x *= inv;
			center.y *= inv;
			center.z *= inv;
		}

		FormationReference *ref = ctrl->getReferenceMutable();
		ref->position = center;
		ref->heading = formationFacing;
		ref->position.z = members.front()->getPosition()->z;
	}
}

//-----------------------------------------------------------------------------
static Bool AI_tryRequestAirborneControllerMove( FormationID id, const Player *owner, const Coord3D *dest )
{
	if( id == NO_FORMATION_ID || owner == NULL || dest == NULL )
		return FALSE;

	std::vector< Object * > members;
	if( !AI_collectLivingFormationMembers( id, owner, &members ) || members.size() < 2 )
		return FALSE;
	if( !AI_formationMembersAreAllAirborne( members ) )
		return FALSE;

	Bool sawJet = FALSE;
	Bool sawHeli = FALSE;
	for( size_t i = 0; i < members.size(); ++i )
	{
		Bool isJet = FALSE;
		Bool isHeli = FALSE;
		if( !AI_formationMoveMemberAirborneType( members[ i ], &isJet, &isHeli ) )
			return FALSE;
		if( isJet )
			sawJet = TRUE;
		if( isHeli )
			sawHeli = TRUE;
	}
	if( sawJet == sawHeli )
		return FALSE;

	AI_syncAirborneFormationController( id, owner );
	FormationController *ctrl = FormationControllerRegistry::getInstance()->get( id );
	if( ctrl == NULL )
		return FALSE;

	ctrl->requestMove( dest );
	return TRUE;
}

//-----------------------------------------------------------------------------
static Object *AI_formationMemberNearestCenter( const std::vector< Object * > &members, const Coord3D *center )
{
	if( center == NULL || members.empty() )
		return NULL;

	Object *best = members.front();
	Real bestDistSqr = 1.0e30f;
	for( size_t i = 0; i < members.size(); ++i )
	{
		const Coord3D *pos = members[ i ]->getPosition();
		const Real dx = pos->x - center->x;
		const Real dy = pos->y - center->y;
		const Real distSqr = dx * dx + dy * dy;
		if( distSqr < bestDistSqr )
		{
			bestDistSqr = distSqr;
			best = members[ i ];
		}
	}
	return best;
}

//-----------------------------------------------------------------------------
static Bool AI_pickAirborneHoldEscortPack( const std::vector< Object * > &members, Object **leaderOut )
{
	if( leaderOut != NULL )
		*leaderOut = NULL;
	if( members.size() < 2 )
		return FALSE;

	Bool sawJet = FALSE;
	Bool sawHeli = FALSE;
	for( size_t i = 0; i < members.size(); ++i )
	{
		Bool isJet = FALSE;
		Bool isHeli = FALSE;
		if( !AI_formationMoveMemberAirborneType( members[ i ], &isJet, &isHeli ) )
			return FALSE;
		if( isJet )
			sawJet = TRUE;
		if( isHeli )
			sawHeli = TRUE;
	}
	if( sawJet == sawHeli )
		return FALSE;

	Coord3D center;
	const FormationID id = members.front()->getFormationID();
	const Player *owner = members.front()->getControllingPlayer();
	if( !AI_formationImpliedCenter( id, owner, &center ) )
	{
		center = *members.front()->getPosition();
		for( size_t j = 1; j < members.size(); ++j )
		{
			const Coord3D *pos = members[ j ]->getPosition();
			center.x += pos->x;
			center.y += pos->y;
			center.z += pos->z;
		}
		const Real inv = 1.0f / (Real)members.size();
		center.x *= inv;
		center.y *= inv;
		center.z *= inv;
	}

	Object *leader = AI_formationMemberNearestCenter( members, &center );
	if( leaderOut != NULL )
		*leaderOut = leader;
	return leader != NULL;
}

//-----------------------------------------------------------------------------
void AI_startAirborneFormationHoldEscortForMates( const std::vector< Object * > &members )
{
	Object *leader = NULL;
	if( !AI_pickAirborneHoldEscortPack( members, &leader ) || leader == NULL )
		return;
	if( !AI_formationJetLeaderKeepsMoveEscort( leader ) && !AI_formationHeliLeaderKeepsMoveEscort( leader ) )
		return;

	for( size_t i = 0; i < members.size(); ++i )
	{
		Object *mate = members[ i ];
		if( mate == leader )
			continue;
		AIUpdateInterface *mateAI = mate->getAIUpdateInterface();
		if( mateAI == NULL )
			continue;
		mateAI->startFormationEscort( leader->getID(), FORMATION_ESCORT_MOVE, GUARDMODE_NORMAL );
	}
}

//-----------------------------------------------------------------------------
void AI_tryRestartAirborneFormationHoldEscort( Object *mate )
{
	if( mate == NULL || mate->getFormationID() == NO_FORMATION_ID )
		return;

	AIUpdateInterface *ai = mate->getAIUpdateInterface();
	if( ai == NULL || ai->isFormationEscorting() || ai->isMoving() )
		return;
	if( ai->isDoingGroundMovement() || !mate->isUsingAirborneLocomotor() )
		return;

	std::vector< Object * > members;
	if( !AI_collectLivingFormationMembers( mate->getFormationID(), mate->getControllingPlayer(), &members ) )
		return;

	Object *leader = NULL;
	if( !AI_pickAirborneHoldEscortPack( members, &leader ) || leader == NULL || leader == mate )
		return;

	const Bool jetHold = AI_formationJetLeaderKeepsMoveEscort( leader );
	const Bool heliHold = AI_formationHeliLeaderKeepsMoveEscort( leader );
	if( !jetHold && !heliHold )
		return;

	const AIStateType leaderState = leader->getAIUpdateInterface()->getAIStateType();
	if( leaderState != AI_IDLE )
		return;

	Bool isJet = FALSE;
	Bool isHeli = FALSE;
	if( !AI_formationMoveMemberAirborneType( mate, &isJet, &isHeli ) )
		return;
	if( jetHold && !isJet )
		return;
	if( heliHold && !isHeli )
		return;

	ai->startFormationEscort( leader->getID(), FORMATION_ESCORT_MOVE, GUARDMODE_NORMAL );
}

//-----------------------------------------------------------------------------
void AI_syncFormationFacingToHeading( Object *obj, Real heading )
{
	if( obj == NULL || obj->getFormationID() == NO_FORMATION_ID )
		return;

	Real oldFacing = obj->getFormationFacing();
	const Real delta = normalizeAngle( heading - oldFacing );
	if( fabs( delta ) < 0.001f )
	{
		obj->setFormationFacing( heading );
		return;
	}

	Coord2D offset;
	obj->getFormationOffset( &offset );
	AI_rotateFormationOffset( &offset, delta );
	obj->setFormationOffset( offset );
	obj->setFormationFacing( heading );
}

//-----------------------------------------------------------------------------
void AI_airborneFormationOffset( UnsignedByte layout, Int slotIndex, Int count, Real S, Coord2D *offsetOut )
{
	if( offsetOut == NULL || count <= 0 || slotIndex < 0 || slotIndex >= count )
	{
		if( offsetOut )
		{
			offsetOut->x = 0.0f;
			offsetOut->y = 0.0f;
		}
		return;
	}

	const Real W = 2.5f * S;
	layout %= AIRBORNE_FORMATION_HELI_LAYOUT_COUNT;
	if( layout == AIRBORNE_FORMATION_LAYOUT_NONE )
	{
		offsetOut->x = 0.0f;
		offsetOut->y = 0.0f;
		return;
	}

	UnsignedByte effectiveLayout = layout;
	if( layout == 0 && count == 3 )
		effectiveLayout = 1;

	offsetOut->x = 0.0f;
	offsetOut->y = 0.0f;

	switch( effectiveLayout )
	{
	case 0:
		if( slotIndex == 0 )
			break;
		else if( slotIndex == 1 )
		{
			offsetOut->x = -S;
			offsetOut->y = -0.7f * S;
		}
		else if( slotIndex == 2 )
		{
			offsetOut->x = S;
			offsetOut->y = -0.7f * S;
		}
		else if( slotIndex == 3 )
		{
			offsetOut->x = 2.0f * S;
			offsetOut->y = -1.4f * S;
		}
		else
		{
			offsetOut->y = -slotIndex * S;
		}
		break;

	case 1:
		if( slotIndex == 0 )
			break;
		else if( slotIndex == 1 )
		{
			offsetOut->x = -S;
			offsetOut->y = -0.7f * S;
		}
		else if( slotIndex == 2 )
		{
			offsetOut->x = S;
			offsetOut->y = -0.7f * S;
		}
		else
		{
			const Int side = ( slotIndex % 2 ) ? 1 : -1;
			offsetOut->x = side * ( 1.0f + ( slotIndex - 3 ) * 0.5f ) * S;
			offsetOut->y = -slotIndex * S;
		}
		break;

	case 2:
		offsetOut->y = -slotIndex * S;
		break;

	case 3:
		if( count == 4 && slotIndex < 4 )
		{
			static const Real xs[ 4 ] = { -1.5f, -0.5f, 0.5f, 1.5f };
			offsetOut->x = xs[ slotIndex ] * W;
		}
		else
		{
			const Real half = ( count - 1 ) * 0.5f;
			offsetOut->x = ( slotIndex - half ) * ( W * 0.5f );
		}
		break;

	case 4:
		offsetOut->x = slotIndex * S;
		offsetOut->y = -slotIndex * 0.7f * S;
		break;

	case 5:
		if( slotIndex == 0 )
			break;
		else if( slotIndex == 1 )
		{
			offsetOut->x = -S;
			offsetOut->y = -0.7f * S;
		}
		else if( slotIndex == 2 )
		{
			offsetOut->x = S;
			offsetOut->y = -0.7f * S;
		}
		else if( slotIndex == 3 )
		{
			offsetOut->y = -1.4f * S;
		}
		else
		{
			offsetOut->y = -slotIndex * S;
		}
		break;

	case 6:
		if( slotIndex == 0 )
			break;
		offsetOut->x = 0.7f * S * slotIndex;
		offsetOut->y = -S * slotIndex;
		break;

	case 7:
		if( count == 2 )
		{
			if( slotIndex == 1 )
			{
				offsetOut->x = -0.5f * W;
				offsetOut->y = -0.3f * W;
			}
			break;
		}
		if( slotIndex == 0 )
			break;
		else if( slotIndex == 1 )
		{
			offsetOut->x = -0.5f * W;
			offsetOut->y = -0.3f * W;
		}
		else if( slotIndex == 2 )
		{
			offsetOut->x = W;
		}
		else
		{
			offsetOut->x = W + 0.5f * W;
			offsetOut->y = -0.3f * W;
		}
		break;

	default:
		break;
	}
}

//-----------------------------------------------------------------------------
static Bool AI_formationMembersAreAllAirborne( const std::vector< Object * > &members )
{
	for( size_t i = 0; i < members.size(); ++i )
	{
		if( !AI_objectQualifiesForAirborneFormation( members[ i ] ) )
			return FALSE;
	}
	return !members.empty();
}

//-----------------------------------------------------------------------------
static Bool AI_airborneFormationMembersAreAllHelicopters( const std::vector< Object * > &members )
{
	if( members.empty() )
		return FALSE;
	for( size_t i = 0; i < members.size(); ++i )
	{
		const AIUpdateInterface *ai = members[ i ]->getAIUpdateInterface();
		if( ai == NULL )
			return FALSE;
		const Locomotor *loco = ai->getCurLocomotor();
		if( loco == NULL || !loco->isHelicopter( members[ i ] ) )
			return FALSE;
	}
	return TRUE;
}

//-----------------------------------------------------------------------------
static void AI_applyAirborneLayoutToMembers( std::vector< Object * > &members, UnsignedByte layout, Real formationFacing )
{
	const Int count = (Int)members.size();
	if( AI_airborneFormationLayoutIsNone( layout ) )
	{
		Coord3D center;
		center.x = 0.0f;
		center.y = 0.0f;
		center.z = 0.0f;
		for( Int slot = 0; slot < count; ++slot )
		{
			const Coord3D *pos = members[ slot ]->getPosition();
			center.x += pos->x;
			center.y += pos->y;
		}
		if( count > 0 )
		{
			const Real inv = 1.0f / (Real)count;
			center.x *= inv;
			center.y *= inv;
		}
		for( Int slot = 0; slot < count; ++slot )
		{
			Object *obj = members[ slot ];
			obj->setFormationLayout( layout );
			Coord2D offset;
			AI_airborneFormationNoneOffset( obj->getPosition(), &center, &offset );
			obj->setFormationOffset( offset );
		}
		return;
	}

	const Real spacing = AI_airborneFormationSpacing();
	for( Int slot = 0; slot < count; ++slot )
	{
		Object *obj = members[ slot ];
		obj->setFormationLayout( layout );
		Coord2D local;
		AI_airborneFormationOffset( layout, slot, count, spacing, &local );
		Coord2D offset = local;
		AI_rotateFormationOffset( &offset, formationFacing );
		obj->setFormationOffset( offset );
	}

	if( !members.empty() && members.front()->getFormationID() != NO_FORMATION_ID )
		AI_syncAirborneFormationController( members.front()->getFormationID(), members.front()->getControllingPlayer() );
}

//-----------------------------------------------------------------------------
static void AI_nudgeFormationMembersToSlots( const std::vector< Object * > &members, const Coord3D *center,
																							CommandSourceType cmdSource )
{
	if( center == NULL || members.empty() )
		return;

	Object *leader = members.front();
	for( size_t i = 0; i < members.size(); ++i )
	{
		Object *obj = members[ i ];
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai == NULL )
			continue;

		Coord2D offset;
		obj->getFormationOffset( &offset );
		Coord3D dest;
		AI_formationWorldSlot( center, &offset, &dest );
		dest.z = AI_formationAirborneSlotZ( obj, leader,
			TheTerrainLogic->getGroundHeight( dest.x, dest.y ) );

		const Locomotor *loco = ai->getCurLocomotor();
		if( loco != NULL && loco->isJet( obj ) )
		{
			const BodyDamageType damage = obj->getBodyModule()->getDamageState();
			Real turnRadius = loco->calcMinTurnRadius( damage, NULL );
			const PhysicsBehavior *phys = obj->getPhysics();
			if( phys != NULL )
			{
				const Coord3D *vel = phys->getVelocity();
				const Real speed = sqrt( sqr( vel->x ) + sqr( vel->y ) );
				const Real yawRate = loco->getJetMaxYawRate( damage, speed );
				if( yawRate > 0.0f )
				{
					const Real instRadius = speed / yawRate;
					if( instRadius > turnRadius )
						turnRadius = instRadius;
				}
			}
			AI_formationJetSlotSteerGoal( obj->getPosition(), &dest, obj->getOrientation(), turnRadius, &dest );
		}

		ai->aiMoveToPosition( &dest, cmdSource );
	}

	AI_startAirborneFormationHoldEscortForMates( members );
}

//-----------------------------------------------------------------------------
Bool AI_shouldCreateAirborneFormationOnCycle( FormationID sharedId, Int airborneSelectionCount, Bool allAirborne )
{
	return sharedId == NO_FORMATION_ID && airborneSelectionCount >= 2 && allAirborne;
}

//-----------------------------------------------------------------------------
static void AI_showAirborneFormationLayoutLabel( const std::vector< Object * > &members, const Coord3D *center,
																								 UnsignedByte layout )
{
	if( !TheInGameUI || members.empty() || center == NULL )
		return;

	Object *labelUnit = AI_formationMemberNearestCenter( members, center );
	if( labelUnit == NULL )
		return;

	static const UnicodeString FLOATING_NAMES[ AIRBORNE_FORMATION_HELI_LAYOUT_COUNT ] =
	{
		UnicodeString( u"Finger-Four" ),
		UnicodeString( u"Vic" ),
		UnicodeString( u"Trail" ),
		UnicodeString( u"Line Abreast" ),
		UnicodeString( u"Echelon" ),
		UnicodeString( u"Diamond" ),
		UnicodeString( u"Wedge" ),
		UnicodeString( u"Fluid Four" ),
		UnicodeString( u"None" ),
	};
	const UnicodeString& text = FLOATING_NAMES[ layout % AIRBORNE_FORMATION_HELI_LAYOUT_COUNT ];
	// Same rising caption path as Damage Numbers / money float; amber so it is not loss-red.
	Coord3D at = *labelUnit->getPosition();
	const GeometryInfo& geom = labelUnit->getGeometryInfo();
	at.z += geom.getMaxHeightAbovePosition();
	TheInGameUI->addFloatingText( text, &at, GameMakeColor( 255, 190, 48, 255 ) );
}

//-----------------------------------------------------------------------------
static Bool AI_gatherAirborneGroupSelection( const std::list< Object * > &memberList, std::vector< Object * > *membersOut,
																																						Player **ownerOut )
{
	if( membersOut == NULL )
		return FALSE;

	membersOut->clear();
	if( ownerOut != NULL )
		*ownerOut = NULL;

	for( std::list< Object * >::const_iterator i = memberList.begin(); i != memberList.end(); ++i )
	{
		Object *obj = *i;
		if( obj->isDisabledByType( DISABLED_HELD ) )
			continue;
		if( obj->getAIUpdateInterface() == NULL )
			continue;
		if( !AI_objectQualifiesForAirborneFormation( obj ) )
			return FALSE;
		if( ownerOut != NULL && *ownerOut == NULL )
			*ownerOut = obj->getControllingPlayer();
		membersOut->push_back( obj );
	}

	return membersOut->size() >= 2;
}

//-----------------------------------------------------------------------------
static void AI_createSharedAirborneFormationOnGroup( std::vector< Object * > &members, const Coord3D *center,
																										CommandSourceType cmdSource )
{
	if( members.size() < 2 || center == NULL )
		return;

	const FormationID newId = TheAI->getNextFormationID();
	std::vector< Real > angles;
	angles.reserve( members.size() );
	for( size_t i = 0; i < members.size(); ++i )
		angles.push_back( members[ i ]->getOrientation() );
	const Real formationFacing = AI_averageFormationFacing( angles.empty() ? NULL : &angles.front(),
		(Int)angles.size() );

	for( size_t i = 0; i < members.size(); ++i )
	{
		members[ i ]->setFormationID( newId );
		members[ i ]->setFormationFacing( formationFacing );
	}

	AI_applyAirborneLayoutToMembers( members, 0, formationFacing );
	AI_nudgeFormationMembersToSlots( members, center, cmdSource );
	AI_showAirborneFormationLayoutLabel( members, center, 0 );
}

/**
 * Add every living member of a shared Create Formation to this group (used outside player move).
 * Player move/guard/attack-move now anchor partial orders on the selected unit instead of expanding.
 * Peel-off remains Create Formation on a single member.
 */
void AIGroup::expandToFullUserFormation( void )
{
	std::vector<FormationID> ids;
	Player *owner = NULL;
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *obj = *i;
		if( obj->isDisabledByType( DISABLED_HELD ) )
			continue;
		if( obj->getAIUpdateInterface() == NULL )
			continue;
		if( owner == NULL )
			owner = obj->getControllingPlayer();
		ids.push_back( obj->getFormationID() );
	}

	const FormationID id = AI_sharedFormationID( ids.empty() ? NULL : &ids.front(), (Int)ids.size() );
	if( id == NO_FORMATION_ID || owner == NULL )
		return;

	for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
	{
		if( obj->getFormationID() != id )
			continue;
		if( obj->getControllingPlayer() != owner )
			continue;
		if( isMember( obj ) )
			continue;
		add( obj );
	}
}

void AIGroup::groupCreateFormation( CommandSourceType cmdSource )				///< Create a formation.
{
	Coord3D center;
	Coord2D min;
	Coord2D max;
	Bool isFormation = getMinMaxAndCenter( &min, &max, &center );
	std::list<Object *>::iterator i;
	FormationID id = TheAI->getNextFormationID();

	Int count = 0;
	FormationID countID = NO_FORMATION_ID;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		count++;
		countID = (*i)->getFormationID();
	}
	if (count==1 && countID!=NO_FORMATION_ID) {
		isFormation = true;
	}

	if (isFormation) {
		id = NO_FORMATION_ID;
	}

	Real formationFacing = 0.0f;
	if (id != NO_FORMATION_ID) {
		std::vector<Real> memberAngles;
		memberAngles.reserve( m_memberList.size() );
		for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
		{
			Object *member = (*i);
			if (member->getAIUpdateInterface() == NULL)
				continue;
			memberAngles.push_back( member->getOrientation() );
		}
		formationFacing = AI_averageFormationFacing( memberAngles.empty() ? NULL : &memberAngles.front(),
																									 memberAngles.size() );
	}

	std::vector< Object * > airborneMembers;
	Bool useAirborneLayout = FALSE;
	if( id != NO_FORMATION_ID )
	{
		for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
		{
			Object *obj = (*i);
			if( obj->getAIUpdateInterface() == NULL )
				continue;
			airborneMembers.push_back( obj );
		}
		useAirborneLayout = AI_formationMembersAreAllAirborne( airborneMembers );
	}

	Int airborneSlot = 0;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *obj = (*i);
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			obj->setFormationID(id);
			if (id != NO_FORMATION_ID) {
				obj->setFormationFacing( formationFacing );
			}
			if( id != NO_FORMATION_ID && useAirborneLayout )
			{
				obj->setFormationLayout( 0 );
				Coord2D local;
				AI_airborneFormationOffset( 0, airborneSlot, (Int)airborneMembers.size(),
					AI_airborneFormationSpacing(), &local );
				Coord2D offset = local;
				AI_rotateFormationOffset( &offset, formationFacing );
				obj->setFormationOffset( offset );
				++airborneSlot;
			}
			else
			{
				Coord3D pos = *obj->getPosition();
				Coord2D offset;
				offset.x = pos.x - center.x;
				offset.y = pos.y - center.y;
				obj->setFormationOffset(offset);
				obj->setFormationLayout( 0 );
			}
		}
	}

	if( id != NO_FORMATION_ID && useAirborneLayout )
	{
		AI_nudgeFormationMembersToSlots( airborneMembers, &center, cmdSource );
		if( !airborneMembers.empty() && airborneMembers.front()->getControllingPlayer() != NULL )
			AI_syncAirborneFormationController( id, airborneMembers.front()->getControllingPlayer() );
	}
}

//-----------------------------------------------------------------------------
void AIGroup::groupCycleAirborneFormation( CommandSourceType cmdSource )
{
	std::vector< Object * > selection;
	Player *owner = NULL;
	if( !AI_gatherAirborneGroupSelection( m_memberList, &selection, &owner ) || owner == NULL )
		return;

	expandToFullUserFormation();
	if( !AI_gatherAirborneGroupSelection( m_memberList, &selection, &owner ) || owner == NULL )
		return;

	std::vector< FormationID > ids;
	ids.reserve( selection.size() );
	for( size_t each = 0; each < selection.size(); ++each )
		ids.push_back( selection[ each ]->getFormationID() );

	const FormationID id = AI_sharedFormationID( ids.empty() ? NULL : &ids.front(), (Int)ids.size() );

	if( AI_shouldCreateAirborneFormationOnCycle( id, (Int)selection.size(), TRUE ) )
	{
		Coord3D center;
		Coord2D min;
		Coord2D max;
		if( !getMinMaxAndCenter( &min, &max, &center ) )
			getCenter( &center );

		AI_createSharedAirborneFormationOnGroup( selection, &center, cmdSource );
		return;
	}

	if( id == NO_FORMATION_ID )
		return;

	std::vector< Object * > members;
	if( !AI_collectLivingFormationMembers( id, owner, &members ) )
		return;
	if( !AI_formationMembersAreAllAirborne( members ) )
		return;

	UnsignedByte layout = members.front()->getFormationLayout();
	const Bool includeNone = AI_airborneFormationMembersAreAllHelicopters( members );
	layout = AI_airborneFormationLayoutCycle( layout, includeNone );

	const Real formationFacing = members.front()->getFormationFacing();
	AI_applyAirborneLayoutToMembers( members, layout, formationFacing );

	Coord3D center;
	if( !AI_formationImpliedCenter( id, owner, &center ) )
		getCenter( &center );

	if( !AI_airborneFormationLayoutIsNone( layout ) )
		AI_nudgeFormationMembersToSlots( members, &center, cmdSource );
	AI_showAirborneFormationLayoutLabel( members, &center, layout );
}

static void applyFormationAutoTravelFacingOnID( FormationID id, const Player *owner, Real travelFacing )
{
	AI_applyFormationFacingToID( id, owner, travelFacing );
}

//-----------------------------------------------------------------------------
static void applyFormationFacingToObject( Object *obj, Real newFacing )
{
	if( obj == NULL || obj->getFormationID() == NO_FORMATION_ID )
		return;

	Real oldFacing = obj->getFormationFacing();
	Real delta = normalizeAngle( newFacing - oldFacing );
	Coord2D offset;
	obj->getFormationOffset( &offset );
	AI_rotateFormationOffset( &offset, delta );
	obj->setFormationOffset( offset );
	obj->setFormationFacing( newFacing );

	AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if( ai != NULL )
	{
		const Bool alreadyMoving = ai->isMoving() || ai->isWaitingForPath();
		AI_armFormationMoveFacingPending( obj, ai, newFacing, alreadyMoving );
	}
}

void AI_applyFormationFacingToID( FormationID id, const Player *owner, Real newFacing )
{
	if( id == NO_FORMATION_ID || owner == NULL )
		return;

	for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
	{
		if( obj->getFormationID() != id )
			continue;
		if( obj->getControllingPlayer() != owner )
			continue;
		if( obj->isEffectivelyDead() )
			continue;
		if( obj->getAIUpdateInterface() == NULL )
			continue;
		if( obj->isKindOf( KINDOF_IMMOBILE ) )
			continue;
		if( obj->isDisabledByType( DISABLED_HELD ) )
			continue;
		applyFormationFacingToObject( obj, newFacing );
	}
}

//-----------------------------------------------------------------------------
Bool AI_formationImpliedCenter( FormationID id, const Player *owner, Coord3D *centerOut )
{
	if( id == NO_FORMATION_ID || owner == NULL || centerOut == NULL )
		return FALSE;

	Int count = 0;
	centerOut->zero();

	for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
	{
		if( obj->getFormationID() != id )
			continue;
		if( obj->getControllingPlayer() != owner )
			continue;
		if( obj->isEffectivelyDead() )
			continue;
		if( obj->getAIUpdateInterface() == NULL )
			continue;

		const Coord3D *pos = obj->getPosition();
		Coord2D offset;
		obj->getFormationOffset( &offset );
		centerOut->x += pos->x - offset.x;
		centerOut->y += pos->y - offset.y;
		centerOut->z += pos->z;
		count++;
	}

	if( count == 0 )
		return FALSE;

	const Real inv = 1.0f / (Real)count;
	centerOut->x *= inv;
	centerOut->y *= inv;
	centerOut->z *= inv;
	return TRUE;
}

//-----------------------------------------------------------------------------
void AI_formationWorldSlot( const Coord3D *center, const Coord2D *unitOffset, Coord3D *slotOut )
{
	if( center == NULL || unitOffset == NULL || slotOut == NULL )
		return;

	slotOut->x = center->x + unitOffset->x;
	slotOut->y = center->y + unitOffset->y;
	slotOut->z = center->z;
}

#if 1 // TEMP formation-slot debug — remove later
struct AI_FormationSlotDebugEntry
{
	Coord3D slot;
	Real slack;
};
struct AI_FormationOrbitDebugEntry
{
	Coord3D center;
	Real radius;
};
struct AI_FormationGroupDebugEntry
{
	Coord3D center;
	Real facing;
	Bool haveWaypoint;
	Coord3D waypoint;
	Real groupMax;
	Real groupCur;
};
struct AI_FormationUnitCaptionEntry
{
	Coord3D pos;
	AsciiString text;
};
static std::vector< AI_FormationSlotDebugEntry > s_formationSlotDebug;
static std::vector< AI_FormationOrbitDebugEntry > s_formationOrbitDebug;
static std::vector< AI_FormationGroupDebugEntry > s_formationGroupDebug;
static std::vector< AI_FormationUnitCaptionEntry > s_formationUnitCaptions;

static Real AI_debugFormationUnitSpeed( const Object *obj )
{
	if( obj == NULL || obj->getPhysics() == NULL )
		return 0.0f;
	return obj->getPhysics()->getVelocityMagnitude();
}

static const char *AI_debugFormationUnitState( Object *obj, const Coord3D *slot, Real formationFacing, Real groupMax )
{
	AIUpdateInterface *ai = obj ? obj->getAIUpdateInterface() : NULL;
	if( obj == NULL || ai == NULL || slot == NULL )
		return "noAI";

	if( ai->isFormationDepartFacing() )
		return "departFace";

	const Real slack = AI_formationSlotSlack();
	const Real along = AI_formationMateAlongRelativeSlot( obj->getPosition(), slot, formationFacing );
	const Bool within = AI_formationWithinSlotSlack( obj->getPosition(), slot );
	const Bool moving = ai->isMoving() || ai->isWaitingForPath();
	const Real desired = ai->getDesiredSpeed();
	const Real maxSpd = ai->getCurLocomotorSpeed();
	const Real pace = ( groupMax < FAST_AS_POSSIBLE * 0.5f ) ? groupMax : maxSpd;

	if( ai->isFormationEscorting() )
	{
		if( within && !moving )
			return "holdStation";
		if( along < -slack )
			return "catchUp";
		if( along > slack )
			return "throttling";
		if( moving && desired < pace * 0.85f )
			return "throttling";
		if( moving )
			return "adjusting";
		return "escortIdle";
	}

	if( within && !moving )
		return "onSlot";
	if( along < -slack && moving )
		return "catchUp";
	if( moving && desired < pace * 0.85f )
		return "throttling";
	if( moving && desired > pace * 1.05f )
		return "speeding";
	if( moving )
		return "marching";
	return "idle";
}

static const char *AI_debugFormationStateName( FormationState state )
{
	switch( state )
	{
		case FORMATION_STATE_IDLE: return "Idle";
		case FORMATION_STATE_RENDEZVOUS: return "Rendezvous";
		case FORMATION_STATE_DEPARTURE: return "Departure";
		case FORMATION_STATE_CRUISE: return "Cruise";
		case FORMATION_STATE_REGROUP: return "Regroup";
		case FORMATION_STATE_ARRIVAL: return "Arrival";
		default: return "Unknown";
	}
}

static void AI_debugFormationMemberPoseFromObject( Object *obj, FormationMemberPose *poseOut )
{
	if( poseOut == NULL )
		return;

	memset( poseOut, 0, sizeof( *poseOut ) );
	if( obj == NULL )
		return;

	const Coord3D *pos = obj->getPosition();
	if( pos != NULL )
		poseOut->position = *pos;
	poseOut->heading = obj->getOrientation();

	const PhysicsBehavior *phys = obj->getPhysics();
	if( phys != NULL )
	{
		const Coord3D *vel = phys->getVelocity();
		if( vel != NULL )
		{
			poseOut->velocity = *vel;
			poseOut->speed = sqrt( vel->x * vel->x + vel->y * vel->y );
		}
	}

	AIUpdateInterface *ai = obj->getAIUpdateInterface();
	const Locomotor *loco = ai != NULL ? ai->getCurLocomotor() : NULL;
	if( loco != NULL )
		poseOut->helicopterHover = loco->isHelicopter( obj ) ? TRUE : FALSE;
}

struct AI_DebugFormationControllerContext
{
	std::vector< FormationID > controllerFormationIds;
};

static void AI_debugDrawFormationPackFromController( FormationController *ctrl, void *userData )
{
	AI_DebugFormationControllerContext *ctx = (AI_DebugFormationControllerContext *)userData;
	if( ctrl == NULL || ctx == NULL || ctrl->getMemberCount() <= 0 )
		return;

	ctx->controllerFormationIds.push_back( ctrl->getFormationID() );

	const FormationReference *ref = ctrl->getReference();
	const FormationOrbit *orbit = ctrl->getOrbit();
	if( ref == NULL || orbit == NULL )
		return;

	if( orbit->active && orbit->radius > 0.0f )
		AI_debugDrawFormationOrbitAt( &orbit->center, orbit->radius );

	AI_FormationGroupDebugEntry group;
	memset( &group, 0, sizeof( group ) );
	group.center = ref->position;
	if( TheTerrainLogic != NULL )
		group.center.z = TheTerrainLogic->getGroundHeight( group.center.x, group.center.y );
	group.facing = ref->heading;
	group.haveWaypoint = ctrl->hasDestination();
	if( group.haveWaypoint )
	{
		group.waypoint = *ctrl->getDestination();
		if( TheTerrainLogic != NULL )
			group.waypoint.z = TheTerrainLogic->getGroundHeight( group.waypoint.x, group.waypoint.y );
	}
	group.groupMax = ref->targetSpeed;
	group.groupCur = ref->currentSpeed;
	s_formationGroupDebug.push_back( group );

	const Real refVel = sqrt( ref->velocity.x * ref->velocity.x + ref->velocity.y * ref->velocity.y );
	const char *orbitDir = orbit->active
			? ( orbit->direction == FORMATION_ORBIT_CLOCKWISE ? "cw" : "ccw" )
			: "off";
	const char *feasibility = "n/a";
	if( orbit->active && ctrl->getPackIsFixedWing() && orbit->radius > 1.0e-6f
			&& ctrl->getMemberCount() > 0 )
	{
		std::vector< FormationAssignedSlot > assigned;
		assigned.resize( (size_t)ctrl->getMemberCount() );
		Int assignedCount = 0;
		for( Int mi = 0; mi < ctrl->getMemberCount(); ++mi )
		{
			ObjectID unitId = INVALID_ID;
			if( !ctrl->getMemberByIndex( mi, &unitId ) )
				continue;
			Object *obj = TheGameLogic->findObjectByID( unitId );
			if( obj == NULL || obj->isEffectivelyDead() )
				continue;
			Coord2D offset;
			obj->getFormationOffset( &offset );
			assigned[ (size_t)assignedCount ].localOffset = offset;
			FormationAircraftLimits limits;
			memset( &limits, 0, sizeof( limits ) );
			AIUpdateInterface *ai = obj->getAIUpdateInterface();
			const Locomotor *loco = ai != NULL ? ai->getCurLocomotor() : NULL;
			if( loco != NULL )
			{
				const BodyDamageType damage = obj->getBodyModule()->getDamageState();
				limits.minSpeed = loco->getMinSpeed();
				limits.maxSpeed = loco->getMaxSpeedForCondition( damage );
				const Real minRadius = loco->calcMinTurnRadius( damage, NULL );
				const Real spd = AI_debugFormationUnitSpeed( obj );
				if( minRadius > 1.0e-6f && spd > 1.0e-6f )
					limits.maxTurnRate = spd / minRadius;
				else
					limits.maxTurnRate = 1.0f;
			}
			assigned[ (size_t)assignedCount ].limits = limits;
			++assignedCount;
		}
		if( assignedCount > 0 )
		{
			FormationAngularSpeedInterval interval = Formation_orbitFeasibleAngularSpeed(
				orbit->radius, orbit->direction, assigned.data(), assignedCount );
			feasibility = interval.valid ? "ok" : "fail";
		}
	}

	AI_FormationUnitCaptionEntry packCap;
	packCap.pos = group.center;
	packCap.pos.z += 18.0f;
	packCap.text.format(
		"pack %s\nref %.0f/%.0f m/s\nvel %.0f ω %.2f\nready %.1fs rv %.1fs\nerr %.1f orbit %s r %.0f %s",
		AI_debugFormationStateName( ctrl->getState() ), ref->currentSpeed, ref->targetSpeed, refVel,
		ref->angularVelocity, ctrl->getAllReadyDuration(), ctrl->getRendezvousElapsed(), ctrl->getMaxFormationError(),
		orbitDir, orbit->radius, feasibility );
	s_formationUnitCaptions.push_back( packCap );

	FormationReadinessTolerances readyTol;
	readyTol.position = 5.0f;
	readyTol.velocity = 3.0f;
	readyTol.heading = 10.0f * PI / 180.0f;

	for( Int mi = 0; mi < ctrl->getMemberCount(); ++mi )
	{
		ObjectID unitId = INVALID_ID;
		if( !ctrl->getMemberByIndex( mi, &unitId ) )
			continue;

		FormationSlotTarget slot;
		if( !ctrl->getSlotTargetForObject( unitId, &slot ) )
			continue;

		Coord3D slotPos = slot.position;
		if( TheTerrainLogic != NULL )
			slotPos.z = TheTerrainLogic->getGroundHeight( slotPos.x, slotPos.y );
		AI_debugDrawFormationSlotAt( &slotPos );

		Object *member = TheGameLogic->findObjectByID( unitId );
		if( member == NULL || member->isEffectivelyDead() )
			continue;

		FormationMemberPose pose;
		AI_debugFormationMemberPoseFromObject( member, &pose );
		const Bool ready = Formation_memberReadyAtSlot( &pose, &slot, &readyTol );
		const Real posErrX = pose.position.x - slot.position.x;
		const Real posErrY = pose.position.y - slot.position.y;
		const Real posErr = sqrt( posErrX * posErrX + posErrY * posErrY );
		const Real velErrX = pose.velocity.x - slot.velocity.x;
		const Real velErrY = pose.velocity.y - slot.velocity.y;
		const Real velErr = sqrt( velErrX * velErrX + velErrY * velErrY );
		const Real intercept = Formation_predictInterceptHorizon( &pose, &slot, 0.5f, 30.0f );

		AI_FormationUnitCaptionEntry cap;
		cap.pos = *member->getPosition();
		cap.pos.z += member->getGeometryInfo().getMaxHeightAbovePosition() + 4.0f;
		cap.text.format( "%s ready %s\npe %.1f ve %.1f\ntgt %.0f ivc %.1fs", member->getTemplate()->getName().str(),
			ready ? "Y" : "N", posErr, velErr, slot.speed, intercept );
		s_formationUnitCaptions.push_back( cap );
	}
}

static Bool AI_debugFormationHasControllerOverlay( const AI_DebugFormationControllerContext &ctx, FormationID id )
{
	for( size_t i = 0; i < ctx.controllerFormationIds.size(); ++i )
	{
		if( ctx.controllerFormationIds[ i ] == id )
			return TRUE;
	}
	return FALSE;
}

//-----------------------------------------------------------------------------
void AI_debugDrawFormationSlotAt( const Coord3D *slot )
{
	if( slot == NULL )
		return;

	AI_FormationSlotDebugEntry entry;
	entry.slot = *slot;
	if( TheTerrainLogic != NULL )
		entry.slot.z = TheTerrainLogic->getGroundHeight( entry.slot.x, entry.slot.y );
	entry.slack = AI_formationSlotSlack();
	s_formationSlotDebug.push_back( entry );
}

//-----------------------------------------------------------------------------
void AI_debugDrawFormationOrbitAt( const Coord3D *center, Real radius )
{
	if( center == NULL || radius <= 0.0f )
		return;

	AI_FormationOrbitDebugEntry entry;
	entry.center = *center;
	if( TheTerrainLogic != NULL )
		entry.center.z = TheTerrainLogic->getGroundHeight( entry.center.x, entry.center.y );
	entry.radius = radius;
	s_formationOrbitDebug.push_back( entry );
}

//-----------------------------------------------------------------------------
Int AI_debugFormationSlotDebugCount( void )
{
	return (Int)s_formationSlotDebug.size();
}

//-----------------------------------------------------------------------------
Bool AI_debugFormationSlotDebugGet( Int index, Coord3D *slotOut, Real *slackOut )
{
	if( index < 0 || index >= (Int)s_formationSlotDebug.size() )
		return FALSE;
	if( slotOut != NULL )
		*slotOut = s_formationSlotDebug[ index ].slot;
	if( slackOut != NULL )
		*slackOut = s_formationSlotDebug[ index ].slack;
	return TRUE;
}

//-----------------------------------------------------------------------------
Int AI_debugFormationOrbitDebugCount( void )
{
	return (Int)s_formationOrbitDebug.size();
}

//-----------------------------------------------------------------------------
Bool AI_debugFormationOrbitDebugGet( Int index, Coord3D *centerOut, Real *radiusOut )
{
	if( index < 0 || index >= (Int)s_formationOrbitDebug.size() )
		return FALSE;
	if( centerOut != NULL )
		*centerOut = s_formationOrbitDebug[ index ].center;
	if( radiusOut != NULL )
		*radiusOut = s_formationOrbitDebug[ index ].radius;
	return TRUE;
}

//-----------------------------------------------------------------------------
Int AI_debugFormationGroupDebugCount( void )
{
	return (Int)s_formationGroupDebug.size();
}

//-----------------------------------------------------------------------------
Bool AI_debugFormationGroupDebugGet( Int index, Coord3D *centerOut, Real *facingOut,
	Bool *haveWaypointOut, Coord3D *waypointOut, Real *groupMaxOut, Real *groupCurOut )
{
	if( index < 0 || index >= (Int)s_formationGroupDebug.size() )
		return FALSE;
	const AI_FormationGroupDebugEntry &e = s_formationGroupDebug[ index ];
	if( centerOut != NULL )
		*centerOut = e.center;
	if( facingOut != NULL )
		*facingOut = e.facing;
	if( haveWaypointOut != NULL )
		*haveWaypointOut = e.haveWaypoint;
	if( waypointOut != NULL )
		*waypointOut = e.waypoint;
	if( groupMaxOut != NULL )
		*groupMaxOut = e.groupMax;
	if( groupCurOut != NULL )
		*groupCurOut = e.groupCur;
	return TRUE;
}

//-----------------------------------------------------------------------------
Int AI_debugFormationUnitCaptionCount( void )
{
	return (Int)s_formationUnitCaptions.size();
}

//-----------------------------------------------------------------------------
Bool AI_debugFormationUnitCaptionGet( Int index, Coord3D *posOut, AsciiString *textOut )
{
	if( index < 0 || index >= (Int)s_formationUnitCaptions.size() )
		return FALSE;
	if( posOut != NULL )
		*posOut = s_formationUnitCaptions[ index ].pos;
	if( textOut != NULL )
		*textOut = s_formationUnitCaptions[ index ].text;
	return TRUE;
}

//-----------------------------------------------------------------------------
void AI_debugDrawFormationSlotIcons( void )
{
	if( TheGameLogic == NULL )
		return;

	s_formationSlotDebug.clear();
	s_formationOrbitDebug.clear();
	s_formationGroupDebug.clear();
	s_formationUnitCaptions.clear();

	AI_DebugFormationControllerContext controllerCtx;
	controllerCtx.controllerFormationIds.clear();
	FormationControllerRegistry::getInstance()->forEach( AI_debugDrawFormationPackFromController, &controllerCtx );

	struct FormationBucket
	{
		FormationID id;
		const Player *owner;
		Coord3D center;
		Bool ok;
		std::vector< Object * > members;
	};
	std::vector< FormationBucket > buckets;

	for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
	{
		const FormationID id = obj->getFormationID();
		if( id == NO_FORMATION_ID )
			continue;
		if( obj->isEffectivelyDead() )
			continue;
		if( obj->getAIUpdateInterface() == NULL )
			continue;

		const Player *owner = obj->getControllingPlayer();
		FormationBucket *bucket = NULL;
		for( size_t i = 0; i < buckets.size(); ++i )
		{
			if( buckets[ i ].id == id && buckets[ i ].owner == owner )
			{
				bucket = &buckets[ i ];
				break;
			}
		}
		if( bucket == NULL )
		{
			FormationBucket entry;
			entry.id = id;
			entry.owner = owner;
			entry.center.zero();
			entry.ok = AI_formationImpliedCenter( id, owner, &entry.center );
			buckets.push_back( entry );
			bucket = &buckets.back();
		}
		bucket->members.push_back( obj );
	}

	for( size_t b = 0; b < buckets.size(); ++b )
	{
		FormationBucket &bucket = buckets[ b ];
		if( !bucket.ok || bucket.members.empty() )
			continue;

		if( AI_debugFormationHasControllerOverlay( controllerCtx, bucket.id ) )
			continue;

		if( TheTerrainLogic != NULL )
			bucket.center.z = TheTerrainLogic->getGroundHeight( bucket.center.x, bucket.center.y );

		const Real facing = bucket.members[ 0 ]->getFormationFacing();
		const Real groupMax = AI_formationLivingPace( bucket.id, bucket.owner );

		Real speedSum = 0.0f;
		Int speedCount = 0;
		Bool anyMoving = FALSE;
		Coord3D waypoint;
		waypoint.zero();
		Bool haveWaypoint = FALSE;

		for( size_t m = 0; m < bucket.members.size(); ++m )
		{
			Object *member = bucket.members[ m ];
			AIUpdateInterface *ai = member->getAIUpdateInterface();
			speedSum += AI_debugFormationUnitSpeed( member );
			++speedCount;
			if( ai == NULL )
				continue;
			if( ai->isMoving() || ai->isWaitingForPath() )
				anyMoving = TRUE;

			Coord3D goal;
			if( TheAI != NULL && TheAI->pathfinder() != NULL && TheAI->pathfinder()->goalPosition( member, &goal ) )
			{
				waypoint = goal;
				haveWaypoint = TRUE;
			}
			else if( ai->getGoalPosition() != NULL )
			{
				waypoint = *ai->getGoalPosition();
				haveWaypoint = TRUE;
			}
		}

		AI_FormationGroupDebugEntry group;
		group.center = bucket.center;
		group.facing = facing;
		group.haveWaypoint = anyMoving && haveWaypoint;
		group.waypoint = waypoint;
		if( group.haveWaypoint && TheTerrainLogic != NULL )
			group.waypoint.z = TheTerrainLogic->getGroundHeight( group.waypoint.x, group.waypoint.y );
		group.groupMax = groupMax;
		group.groupCur = ( speedCount > 0 ) ? ( speedSum / (Real)speedCount ) : 0.0f;
		s_formationGroupDebug.push_back( group );

		for( size_t m = 0; m < bucket.members.size(); ++m )
		{
			Object *member = bucket.members[ m ];
			AIUpdateInterface *ai = member->getAIUpdateInterface();
			Coord2D offset;
			member->getFormationOffset( &offset );
			Coord3D slot;
			AI_formationWorldSlot( &bucket.center, &offset, &slot );
			if( TheTerrainLogic != NULL )
				slot.z = TheTerrainLogic->getGroundHeight( slot.x, slot.y );
			AI_debugDrawFormationSlotAt( &slot );

			const char *state = AI_debugFormationUnitState( member, &slot, facing, groupMax );
			const Real vel = AI_debugFormationUnitSpeed( member );
			const Real desired = ( ai != NULL ) ? ai->getDesiredSpeed() : 0.0f;
			const Real maxSpd = ( ai != NULL ) ? ai->getCurLocomotorSpeed() : 0.0f;

			AI_FormationUnitCaptionEntry cap;
			cap.pos = *member->getPosition();
			cap.pos.z += member->getGeometryInfo().getMaxHeightAbovePosition() + 4.0f;
			cap.text.format( "state %s\nv %.0f\nd %.0f\nmax %.0f", state, vel, desired, maxSpd );
			s_formationUnitCaptions.push_back( cap );
		}

		/* Shared jet orbit hold: one ring at the leader maintain center / circling radius. */
		Object *orbitLeader = NULL;
		for( size_t m = 0; m < bucket.members.size(); ++m )
		{
			Object *member = bucket.members[ m ];
			if( !AI_formationJetLeaderKeepsMoveEscort( member ) )
				continue;
			AIUpdateInterface *ai = member->getAIUpdateInterface();
			if( ai == NULL || ai->getAIStateType() != AI_IDLE )
				continue;
			orbitLeader = member;
			break;
		}
		if( orbitLeader != NULL )
		{
			const Locomotor *loco = orbitLeader->getAIUpdateInterface()->getCurLocomotor();
			if( loco != NULL )
			{
				const BodyDamageType damage = orbitLeader->getBodyModule()->getDamageState();
				Real orbitRadius = loco->getCirclingRadius();
				if( orbitRadius != 0.0f )
					orbitRadius = fabs( orbitRadius );
				else
					orbitRadius = loco->calcMinTurnRadius( damage, NULL );

				Coord3D orbitCenter = *orbitLeader->getPosition();
				if( loco->hasMaintainPos() )
					orbitCenter = loco->getMaintainPos();
				else
				{
					const Real leaderForward = orbitLeader->getOrientation();
					const Real fwdX = Cos( leaderForward );
					const Real fwdY = Sin( leaderForward );
					const Real leftX = -fwdY;
					const Real leftY = fwdX;
					const Coord3D *leaderPos = orbitLeader->getPosition();
					orbitCenter.x = leaderPos->x - leftX * orbitRadius;
					orbitCenter.y = leaderPos->y - leftY * orbitRadius;
					orbitCenter.z = leaderPos->z;
				}
				AI_debugDrawFormationOrbitAt( &orbitCenter, orbitRadius );
			}
		}
	}
}
#endif

//-----------------------------------------------------------------------------
Bool AI_formationNeedsMatePass( const Coord3D *myPos, const Coord3D *myGoal, const Coord3D *otherPos,
																const Coord3D *otherGoal )
{
	if( myPos == NULL || myGoal == NULL || otherPos == NULL || otherGoal == NULL )
		return FALSE;

	const Real cell = PATHFIND_CELL_SIZE_F;
	const Real minTravelSqr = sqr( cell * 0.1f );
	const Real goalNearSqr = sqr( cell );

	const Real midPosX = 0.5f * ( myPos->x + otherPos->x );
	const Real midPosY = 0.5f * ( myPos->y + otherPos->y );
	const Real midGoalX = 0.5f * ( myGoal->x + otherGoal->x );
	const Real midGoalY = 0.5f * ( myGoal->y + otherGoal->y );

	const Real travelX = midGoalX - midPosX;
	const Real travelY = midGoalY - midPosY;
	const Real travelLenSqr = travelX * travelX + travelY * travelY;

	const Real goalDx = myGoal->x - otherGoal->x;
	const Real goalDy = myGoal->y - otherGoal->y;
	const Real goalDistSqr = goalDx * goalDx + goalDy * goalDy;

	if( travelLenSqr <= minTravelSqr )
	{
		if( goalDistSqr <= minTravelSqr )
			return FALSE;
		if( goalDistSqr > goalNearSqr )
			return TRUE;
		return FALSE;
	}

	const Real travelLen = sqrt( travelLenSqr );
	const Real travelNx = travelX / travelLen;
	const Real travelNy = travelY / travelLen;

	const Real lateral = fabs( goalDx * ( -travelNy ) + goalDy * travelNx );
	const Bool sameCorridor = ( lateral <= cell && goalDistSqr <= goalNearSqr );
	if( sameCorridor )
		return FALSE;

	if( lateral > cell )
		return TRUE;

	const Real myGoalAlong = ( myGoal->x - midPosX ) * travelNx + ( myGoal->y - midPosY ) * travelNy;
	const Real otherAlong = ( otherPos->x - midPosX ) * travelNx + ( otherPos->y - midPosY ) * travelNy;
	if( myGoalAlong > otherAlong + cell * 0.1f )
		return TRUE;

	return FALSE;
}

void AIGroup::setPreserveFormationFacingForMove( Bool v )
{
	m_preserveFormationFacingForMove = v;
}

//-----------------------------------------------------------------------------
Bool AIGroup::getPreserveFormationFacingForMove( void ) const
{
	return m_preserveFormationFacingForMove;
}

//-----------------------------------------------------------------------------
void AIGroup::groupSetFormationFacing( Real newFacing )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *obj = (*i);
		if (obj->getFormationID() == NO_FORMATION_ID)
			continue;
		applyFormationFacingToObject( obj, newFacing );
	}
}

/**
 * The unit(s)/structure will perform it's special power -- special powers triggered by buildings
 * don't use AIUpdateInterfaces!!! No special power uses an AIUpdateInterface immediately, but special
 * abilities, which are derived from special powers do... and are unit triggered. Those do have AI.
 */
void AIGroup::groupDoSpecialPower( UnsignedInt specialPowerID, UnsignedInt commandOptions )
{
	//
	// This is the no target, no position version.
	//
	// Firing a special power can destroy the group it was ordered from. The rebel ambush over water
	// drowns every rebel; their slow death calls deselect(), which empties this list to keep the
	// selection and the group in step. Walking m_memberList while that happens walks freed nodes.
	// So take the members by id first and drive the copy - each one looked up again, because by the
	// time its turn comes an earlier member's power may have killed it.
	//
	const VecObjectID members = getAllIDs();
	for( VecObjectID::const_iterator i = members.begin(); i != members.end(); ++i )
	{
		//Special powers do a lot of different things, but the top level stuff doesn't use
		//ai interface code. It finds the special power module and calls it directly for each object.
		Object *object = TheGameLogic->findObjectByID( *i );
		if( object == NULL || object->isEffectivelyDead() )
			continue;
		const SpecialPowerTemplate *spTemplate = TheSpecialPowerStore->findSpecialPowerTemplateByID( specialPowerID );
		if( spTemplate )
		{
			// Have to justify the execution in case someone changed their button
			if( spTemplate->getRequiredScience() != SCIENCE_INVALID )
			{
				if( !object->getControllingPlayer()->hasScience(spTemplate->getRequiredScience()) )
					continue;// Nice try, smacktard.
			}

			SpecialPowerModuleInterface *mod = object->getSpecialPowerModule( spTemplate );
			if( mod )
			{
				if( TheActionManager->canDoSpecialPower( object, spTemplate, CMD_FROM_PLAYER, commandOptions ) )
				{
					mod->doSpecialPower( commandOptions );

					object->friend_setUndetectedDefector( FALSE );// My secret is out
				}
			}
		}
	}
}

/**
 * The unit(s)/structure will perform it's special power -- special powers triggered by buildings
 * don't use AIUpdateInterfaces!!! No special power uses an AIUpdateInterface immediately, but special
 * abilities, which are derived from special powers do... and are unit triggered. Those do have AI.
 */
void AIGroup::groupDoSpecialPowerAtLocation( UnsignedInt specialPowerID, const Coord3D *location, Real angle, const Object *objectInWay, UnsignedInt commandOptions )
{
  

	//
	// This one requires a position.
	//
	// The rebel ambush over the ocean drowns every rebel, and their slow death calls deselect(),
	// which destroys this list to keep the selection in step with the group - M Lorenzen noted that
	// in 2003 and stepped the iterator forward before firing to cope with it. That covers the member
	// that just went away and nothing else: a list emptied outright leaves the iterator on a freed
	// node. Take the members by id instead - see groupDoSpecialPower above.
	//
	const VecObjectID members = getAllIDs();
	for( VecObjectID::const_iterator i = members.begin(); i != members.end(); ++i )
	{
		//Special powers do a lot of different things, but the top level stuff doesn't use
		//ai interface code. It finds the special power module and calls it directly for each object.

		Object *object = TheGameLogic->findObjectByID( *i );
		if( object == NULL || object->isEffectivelyDead() )
			continue;

    const SpecialPowerTemplate *spTemplate = TheSpecialPowerStore->findSpecialPowerTemplateByID( specialPowerID );
		if( spTemplate )
		{
			// Have to justify the execution in case someone changed their button
			if( spTemplate->getRequiredScience() != SCIENCE_INVALID )
			{
				if( !object->getControllingPlayer()->hasScience(spTemplate->getRequiredScience()) )
					continue;// Nice try, smacktard.
			}

			SpecialPowerModuleInterface *mod = object->getSpecialPowerModule( spTemplate );
			if( mod )
			{
				if( TheActionManager->canDoSpecialPowerAtLocation( object, location, CMD_FROM_PLAYER, spTemplate, objectInWay, commandOptions ) )
				{
					mod->doSpecialPowerAtLocation( location, angle, commandOptions );

					object->friend_setUndetectedDefector( FALSE );// My secret is out
				}
			}
		}

	}
}

/**
 * The unit(s)/structure will perform it's special power -- special powers triggered by buildings
 * don't use AIUpdateInterfaces!!! No special power uses an AIUpdateInterface immediately, but special
 * abilities, which are derived from special powers do... and are unit triggered. Those do have AI.
 */
void AIGroup::groupDoSpecialPowerAtObject( UnsignedInt specialPowerID, Object *target, UnsignedInt commandOptions )
{
	//This one requires a target; by id for the same reason - see groupDoSpecialPower above.
	const VecObjectID members = getAllIDs();
	for( VecObjectID::const_iterator i = members.begin(); i != members.end(); ++i )
	{
		//Special powers do a lot of different things, but the top level stuff doesn't use
		//ai interface code. It finds the special power module and calls it directly for each object.

		Object *object = TheGameLogic->findObjectByID( *i );
		if( object == NULL || object->isEffectivelyDead() )
			continue;
		const SpecialPowerTemplate *spTemplate = TheSpecialPowerStore->findSpecialPowerTemplateByID( specialPowerID );
		if( spTemplate )
		{
			// Have to justify the execution in case someone changed their button
			if( spTemplate->getRequiredScience() != SCIENCE_INVALID )
			{
				if( !object->getControllingPlayer()->hasScience(spTemplate->getRequiredScience()) )
					continue;// Nice try, smacktard.
			}

			SpecialPowerModuleInterface *mod = object->getSpecialPowerModule( spTemplate );
			if( mod )
			{
				if( TheActionManager->canDoSpecialPowerAtObject( object, target, CMD_FROM_PLAYER, spTemplate, commandOptions ) )
				{
					mod->doSpecialPowerAtObject( target, commandOptions );

					object->friend_setUndetectedDefector( FALSE );// My secret is out
				}
			}
		}
	}
}

#ifdef ALLOW_SURRENDER
void AIGroup::groupSurrender( const Object *objWeSurrenderedTo, Bool surrender, CommandSourceType cmdSource )
{
	//This is currently only activated via test key
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->setSurrendered(objWeSurrenderedTo, surrender);
		}
	}
}
#endif

void AIGroup::groupCheer( CommandSourceType cmdSource )
{
	//This is currently only activated via test key
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *object = (*i);
		//This allows all special conditions states to reset after a specified delay. Assume
		//only one works at a time (it'll clear any others).
		object->setSpecialModelConditionState( MODELCONDITION_SPECIAL_CHEERING, LOGICFRAMES_PER_GAME_SECOND * 3 );
	}
}

/** The checks ControlBar makes before it shows the sell button.  The order lands on whatever is
	* selected when the logic frame runs, and a selection hotkey pressed in the same frame as the
	* button used to sell a tech building, a scaffold or a garrisoned civilian building. */
Bool AIGroup::mayPlayerSell( const Object *obj )
{
	if( obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) )
		return FALSE;
	if( obj->testScriptStatusBit( OBJECT_STATUS_SCRIPT_UNSELLABLE ) || obj->isDisabledByType( DISABLED_SUBDUED ) )
		return FALSE;

	const CommandSet *commandSet = TheCommandStore->findCommandSet( obj->getCommandSetString() );
	if( commandSet == NULL )
		return FALSE;

	for( Int buttonIndex = 0; buttonIndex < MAX_COMMANDS_PER_SET; buttonIndex++ )
	{
		const CommandButton *button = commandSet->getCommandButton( buttonIndex );
		if( button && button->getCommandType() == GUI_COMMAND_SELL )
			return TRUE;
	}
	return FALSE;
}

/**
	* Sell all things in the group ... if possible
	*/
void AIGroup::groupSell( CommandSourceType cmdSource )
{
	// sellObject deselects what it sells, and deselecting rebuilds the player's selection as a new
	// group: every other member leaves this one, which deletes itself once it is empty.  Walking
	// m_memberList through that read freed list nodes on the second building of a selection.
	const VecObjectID members = getAllIDs();
	for( VecObjectID::const_iterator i = members.begin(); i != members.end(); ++i )
	{
		Object *obj = TheGameLogic->findObjectByID( *i );
		if( obj == NULL )
			continue;

		if( cmdSource == CMD_FROM_PLAYER && !mayPlayerSell( obj ) )
			continue;

		// try to sell object
		TheBuildAssistant->sellObject( obj );

	}  // end for, i

}

/**
	* Tell all things in the group to toggle overcharge ... if possible 
	*/
void AIGroup::groupToggleOvercharge( CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	Object *obj;

	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{

		// get object
		obj = *i;

		OverchargeBehaviorInterface *obi;
		for( BehaviorModule **bmi = obj->getBehaviorModules(); *bmi; ++bmi )
		{

			obi = (*bmi)->getOverchargeBehaviorInterface();
			if( obi )
				obi->toggle();

		}  // end for

	}  // end for, i

}

#ifdef ALLOW_SURRENDER
/**
	* Pick up prisoners of war
	*/
void AIGroup::groupPickUpPrisoner( Object *prisoner, enum CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	Object *obj;

	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{

		// get object
		obj = *i;
		
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai )
			ai->aiPickUpPrisoner( prisoner, cmdSource );

	}  // end for, i

}
#endif

#ifdef ALLOW_SURRENDER
/**
	* Return to prison
	*/
void AIGroup::groupReturnToPrison( Object *prison, enum CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	Object *obj;

	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{

		// get object
		obj = *i;
		
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai )
			ai->aiReturnPrisoners( prison, cmdSource );

	}  // end for, i
}
#endif

/**
	* Combat drop
	*/
void AIGroup::groupCombatDrop( Object *target, const Coord3D &pos, CommandSourceType cmdSource,
		Real heading, Bool parachuteDrop )
{
	std::list<Object *>::iterator i;
	Object *obj;

	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{

		// get object
		obj = *i;

		// do action
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai )
			ai->aiCombatDrop( target, pos, cmdSource, heading, parachuteDrop );

	}  // end for, i

}

//-------------------------------------------------------------------------------------
// Used by scripts to issue a command button order - Note that it's possible that some 
// commands are not AI commands!
//-------------------------------------------------------------------------------------
void AIGroup::groupDoCommandButton( const CommandButton *commandButton, CommandSourceType cmdSource )
{
	// A sell button sells through BuildAssistant::sellObject, which empties and deletes this group
	// the way groupSell explains, so the members are taken down first.
	const VecObjectID members = getAllIDs();
	for( VecObjectID::const_iterator i = members.begin(); i != members.end(); ++i )
	{
		Object *source = TheGameLogic->findObjectByID( *i );
		if( source == NULL )
			continue;

		source->doCommandButton( commandButton, cmdSource );
	}  // end for, i
}


//-------------------------------------------------------------------------------------
// Used by scripts to issue a command button order - Note that it's possible that some 
// commands are not AI commands!
//-------------------------------------------------------------------------------------
void AIGroup::groupDoCommandButtonAtPosition( const CommandButton *commandButton, const Coord3D *pos, CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	Object *source;

	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{

		// get object
		source = *i;
		
		source->doCommandButtonAtPosition( commandButton, pos, cmdSource );
	}  // end for, i
}

//-------------------------------------------------------------------------------------
// Used by scripts to issue a command button order - Note that it's possible that some 
// commands are not AI commands!
//-------------------------------------------------------------------------------------
void AIGroup::groupDoCommandButtonUsingWaypoints( const CommandButton *commandButton, const Waypoint *way, CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	Object *source;

	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{

		// get object
		source = *i;
		
		source->doCommandButtonUsingWaypoints( commandButton, way, cmdSource );
	}  // end for, i
}

//-------------------------------------------------------------------------------------
// Used by scripts to issue a command button order - Note that it's possible that some 
// commands are not AI commands!
//-------------------------------------------------------------------------------------
void AIGroup::groupDoCommandButtonAtObject( const CommandButton *commandButton, Object *obj, CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	Object *source;

	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{

		// get object
		source = *i;
		
		source->doCommandButtonAtObject( commandButton, obj, cmdSource );
	}  // end for, i
}


/**
 * Set the behavior modifier for this agent
 */
void AIGroup::setAttitude( AttitudeType tude )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->setAttitude( tude );
		}
	}
}

/**
 * Get the current behavior modifier state
 */
AttitudeType AIGroup::getAttitude( void ) const
{
	return AI_PASSIVE;
}

void AIGroup::setMineClearingDetail( Bool set )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		if (set)
			(*i)->setWeaponSetFlag(WEAPONSET_MINE_CLEARING_DETAIL);
		else
			(*i)->clearWeaponSetFlag(WEAPONSET_MINE_CLEARING_DETAIL);
	}
}

Bool AIGroup::setWeaponLockForGroup( WeaponSlotType weaponSlot, WeaponLockType lockType )
{
	// The slot comes from a player's command (MSG_DO_WEAPON*, MSG_SWITCH_WEAPONS), and every member
	// indexes its weapon array with it.  Out of range is a doctored command, refused the same way on
	// every machine since it is the command, not local state, that decides.
	if( weaponSlot < PRIMARY_WEAPON || weaponSlot >= WEAPONSLOT_COUNT )
		return false;

	Bool any = false;
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		// a permanent lock is the switch-weapon button, and only members that have the button take it
		if( lockType == LOCKED_PERMANENTLY && !(*i)->canSwitchToWeapon( weaponSlot ) )
			continue;
		if ((*i)->setWeaponLock( weaponSlot, lockType ))
			any = true;
	}
	return any;
}

void AIGroup::releaseWeaponLockForGroup(WeaponLockType lockType)
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		(*i)->releaseWeaponLock(lockType);
	}
}

//This function loops through the AIGroup setting the weaponset only for those units that
//have the specified weaponset. If a member doesn't have the weaponset, nothing happens for
//that unit.
void AIGroup::setWeaponSetFlag( WeaponSetType wst )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *obj = (*i);
		//First check to see if our object even has the specified weaponset. It's very
		//likely that a selected group won't all have the same weaponset options, so
		//only set it for those members that have it.
		WeaponSetFlags flags;
		flags.set( wst );
		const WeaponTemplateSet* set = obj->getTemplate()->findWeaponTemplateSet( flags );
		if( set )
		{
			obj->setWeaponSetFlag( wst );
		}
	}
}

void AIGroup::queueUpgrade( const UpgradeTemplate *upgrade )
{
	if (!upgrade)
		return;

	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *thisMember = (*i);
		// make sure that the this object can actually build the upgrade
		// There is an extra check for Object type only.  These are the same checks as in
		// ControlCommandProcessing when the message was going out.  We are just revalidating on the
		// way in to stop cheaters.
		if( ! TheUpgradeCenter->canAffordUpgrade( thisMember->getControllingPlayer(), upgrade, FALSE ) )
		{
			continue;
		}
		if( upgrade->getUpgradeType() == UPGRADE_TYPE_OBJECT )
		{
			if( thisMember->hasUpgrade( upgrade )  || !thisMember->affectedByUpgrade( upgrade ) )
				continue;
		}
		
		// Ever think to check if this thing can actually build the upgrade to "stop cheaters"?
		if( !thisMember->canProduceUpgrade(upgrade) )
			continue;// They have faked their button; go out of sync. (Cheater will execute it, non cheater will not execute it.)

		// producer must have a production update
		ProductionUpdateInterface *pu = thisMember->getProductionUpdateInterface();
		if( pu == NULL )
			continue;

		if ( pu->canQueueUpgrade( upgrade ) == CANMAKE_QUEUE_FULL )
			continue;//So we don't charge them for something that we can't build... happy happy

		
		// queue the upgrade "research"
		pu->queueUpgrade( upgrade );
	}
}

//------------------------------------------------------------------------------------------------------------
Bool AIGroup::isIdle( void ) const
{
	Bool isIdle = true;
	std::list<Object *>::const_iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *obj = *i;
		if (!obj) {
			continue;
		}

		const AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if (!ai) {
			continue;
		}

		//Kris: Optimization
		isIdle = ai->isIdle() || obj->isEffectivelyDead();
		if( !isIdle )
		{
			//Don't bother continuing if even one of our members is not idle.
			return false;
		}
	}

	return isIdle;
}

//------------------------------------------------------------------------------------------------------------
//Definition of busy -- when explicitly in the busy state. Moving or attacking is not considered busy!
//------------------------------------------------------------------------------------------------------------
Bool AIGroup::isBusy( void ) const
{
	Bool isBusy = true;
	std::list<Object *>::const_iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *obj = *i;
		if( !obj ) 
		{
			continue;
		}

		const AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( !ai ) 
		{
			continue;
		}


		//Kris: Optimization
		isBusy = ai->isBusy() && !obj->isEffectivelyDead();
		if( !isBusy )
		{
			//Don't bother continuing if even one of our members is not busy.
			return false;
		}
	}

	return isBusy;
}

//------------------------------------------------------------------------------------------------------------
// return true iff all group members are dead
//------------------------------------------------------------------------------------------------------------
Bool AIGroup::isGroupAiDead( void ) const
{
	Bool isDead = true;
	std::list<Object *>::const_iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *obj = *i;
		if (!obj) {
			continue;
		}

		isDead = (isDead && obj->isEffectivelyDead());
	}

	return isDead;
}

// Returns an object that can perform the special power. Useful for making queries on the Action Manager
//------------------------------------------------------------------------------------------------------------
Object *AIGroup::getSpecialPowerSourceObject( UnsignedInt specialPowerID )
{
	std::list<Object *>::iterator i;
	const SpecialPowerTemplate *spTemplate = TheSpecialPowerStore->findSpecialPowerTemplateByID( specialPowerID );
	if( spTemplate )
	{
		for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
		{
			Object *object = (*i);
			SpecialPowerModuleInterface *mod = object->getSpecialPowerModule( spTemplate );
			if( mod )
				return object;
		}
	}
	return NULL;
}

// Returns an object that has a command button for the GUI command type.
//------------------------------------------------------------------------------------------------------------
Object *AIGroup::getCommandButtonSourceObject( GUICommandType type )
{
	std::list<Object *>::iterator it;
	
	for( it = m_memberList.begin(); it != m_memberList.end(); ++it )
	{
		Object *object = (*it);
		if (!object) {
			continue;
		}

		const CommandSet *commandSet = TheCommandStore->findCommandSet( object->getCommandSetString() );
		if (!commandSet) {
			continue;
		}

		const CommandButton *commandButton;
		for(Int i = 0; i < MAX_COMMANDS_PER_SET; ++i)
		{
			commandButton = commandSet->getCommandButton(i);
			if(commandButton && (commandButton->getCommandType() == type)) {
				return object;
			}
		}
	}

	return NULL;
}

//------------------------------------------------------------------------------------------------------------
void AIGroup::groupSetEmoticon( const AsciiString &name, Int duration )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *object = (*i);
		Drawable *draw = object->getDrawable();
		if( draw )
		{
			draw->setEmoticon( name, duration );
		}
	}
}

//-----------------------------------------------------------------------------
void AIGroup::groupOverrideSpecialPowerDestination( SpecialPowerType spType, const Coord3D *loc, CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *object = (*i);
		if( object )
		{
			SpecialPowerUpdateInterface *spuInterface = object->findSpecialPowerWithOverridableDestinationActive( spType );
			if( spuInterface )
			{
				spuInterface->setSpecialPowerOverridableDestination( loc );
			}
		}
	}
}

//-----------------------------------------------------------------------------
void AIGroup::crc( Xfer *xfer )
{
	ObjectID id = INVALID_ID;
	for (std::list<Object *>::iterator it = m_memberList.begin(); it != m_memberList.end(); ++it)
	{
		if (*it)
			id = (*it)->getID();
		xfer->xferUser(&id, sizeof(ObjectID));
		CRCGEN_LOG(("CRC after AI AIGroup m_memberList for frame %d is 0x%8.8X\n", TheGameLogic->getFrame(), ((XferCRC *)xfer)->getCRC()));
	}

	xfer->xferUnsignedInt( &m_memberListSize );
	CRCGEN_LOG(("CRC after AI AIGroup m_memberListSize for frame %d is 0x%8.8X\n", TheGameLogic->getFrame(), ((XferCRC *)xfer)->getCRC()));

	id = INVALID_ID;	// Used to be leader id, unused now. jba.
	xfer->xferObjectID( &id );
	CRCGEN_LOG(("CRC after AI AIGroup m_leader for frame %d is 0x%8.8X\n", TheGameLogic->getFrame(), ((XferCRC *)xfer)->getCRC()));
	xfer->xferReal( &m_speed );
	CRCGEN_LOG(("CRC after AI AIGroup m_speed for frame %d is 0x%8.8X\n", TheGameLogic->getFrame(), ((XferCRC *)xfer)->getCRC()));
	xfer->xferBool( &m_dirty );
	CRCGEN_LOG(("CRC after AI AIGroup m_dirty for frame %d is 0x%8.8X\n", TheGameLogic->getFrame(), ((XferCRC *)xfer)->getCRC()));

	xfer->xferUnsignedInt( &m_id );
	CRCGEN_LOG(("CRC after AI AIGroup m_id (%d) for frame %d is 0x%8.8X\n", m_id, TheGameLogic->getFrame(), ((XferCRC *)xfer)->getCRC()));

}  // end crc

//-----------------------------------------------------------------------------
void AIGroup::xfer( Xfer *xfer )
{

	// version
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

}  // end xfer

//-----------------------------------------------------------------------------
void AIGroup::loadPostProcess( void )
{

}  // end loadPostProcess
