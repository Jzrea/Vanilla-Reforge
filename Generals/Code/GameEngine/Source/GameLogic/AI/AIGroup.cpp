/*
**	Command & Conquer Generals(tm)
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

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// AIGroup.cpp
// Encapsulation of a simple group of AI agents
// Author: Michael S. Booth, January 2002
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine


#include "Common/ActionManager.h"
#include "Common/BuildAssistant.h"
#include "Common/CRCDebug.h"
#include "Common/Player.h"
#include "Common/SpecialPower.h"
#include "Common/ThingTemplate.h"
#include "Common/Upgrade.h"
#include "Common/Xfer.h"
#include "Common/XferCRC.h"

#include "GameClient/ControlBar.h"
#include "GameClient/Drawable.h"
#include "GameClient/Line2D.h"

#include "GameLogic/AI.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/Locomotor.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/PhysicsUpdate.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/TerrainLogic.h"
#include "GameClient/InGameUI.h"
#include "GameLogic/Module/OverchargeBehavior.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameLogic/Module/SpawnBehavior.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/Module/JetAIUpdate.h"
#include "GameLogic/Module/StealthUpdate.h"
#include "GameLogic/ObjectIter.h"

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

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
 * Add object to group.
 * Only allow AI agents into the group.
 */
void AIGroup::add( Object *obj )
{
//	DEBUG_LOG(("***AIGROUP %x is adding Object %x (%s).\n", this, obj, obj->getTemplate()->getName().str()));
	DEBUG_ASSERTCRASH(obj != NULL, ("trying to add null obj to AIGroup"));
	if (obj == NULL)
		return;

	AIUpdateInterface *ai = obj->getAIUpdateInterface();

	//If this object doesn't have an AIUpdateInterface, then 
	//don't add it to the group UNLESS it is a structure! Structures
	//with AIUpdateInterfaces also issue similar commands, but those
	//commands don't need AI updates... they are instant commands like
	//evacuate or triggering certain special powers...
	KindOfMaskType validNonAIKindofs;
	validNonAIKindofs.set(KINDOF_STRUCTURE);
	validNonAIKindofs.set(KINDOF_ALWAYS_SELECTABLE);
	if( ai == NULL && !obj->isAnyKindOf( validNonAIKindofs ) )
	{
		return;
	}

	// add to group's list of objects
	m_memberList.push_back( obj );
	++m_memberListSize;
//	DEBUG_LOG(("***AIGROUP %x has size %u now.\n", this, m_memberListSize));

	obj->enterGroup( this );

	// list has changed, properties need recomputation
	m_dirty = true;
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
			} else {
				if (id == NO_FORMATION_ID) {
					id = NO_FORMATION_ID;
				}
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
Bool AIGroup::isEmpty( void )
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
	
	m_groundPath = TheAI->pathfinder()->findGroundPath(&center, pos, PATH_DIAMETER_IN_CELLS, false);
	return m_groundPath!=NULL;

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
		TheAI->pathfinder()->adjustDestination(theUnit, ai->getLocomotorSet(), &dest, NULL);
		TheAI->pathfinder()->updateGoal(theUnit, &dest, LAYER_GROUND);
		path.push_back(dest);
		ai->aiFollowPath( &path, NULL, cmdSource );
	}
	return true;
}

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

/**
 * Move to given position(s)
 */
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
		if (ai == NULL)
			continue;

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
			ai->aiFollowPath( &path, NULL, cmdSource );
		}	else {
			Coord3D dest = endPoint;
			dest.x += offset.x;
			dest.y += offset.y;
			dest.z = AI_formationAirborneDestZ( theUnit,
				TheTerrainLogic->getGroundHeight( dest.x, dest.y ) );
			ai->aiMoveToPosition( &dest, cmdSource );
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

struct PlayerFormationContext;
static Bool buildPlayerFormationContext( const std::list<Object *> &members, PlayerFormationContext *out );
static Object *pickFormationPrimaryNearClick( const std::list<Object *> &members, FormationID sharedId,
	const Coord3D *click );
static void issueLivingFormationMembersWaypointAppend( FormationID sharedId, Player *owner, const Coord3D *click,
	Object *primary, CommandSourceType cmdSource );
static Bool issuePartialFormationPlayerOrder( AIGroup *group, std::list<Object *> &members,
	const Coord3D *click, CommandSourceType cmdSource, Bool attackMove, Int maxShotsToFire, Bool asGuard,
	GuardMode guardMode );
static void issueFullFormationMembersAtClick( FormationID sharedId, Player *owner, const Coord3D *click,
	CommandSourceType cmdSource, Bool attackMove, Int maxShotsToFire, Bool asGuard, GuardMode guardMode );

/**
 * Move to given position(s)
 */
void AIGroup::groupMoveToPosition( const Coord3D *pos, Bool addWaypoint, CommandSourceType cmdSource )
{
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
	if (addWaypoint) isFormation = false;
	if (!addWaypoint && !isFormation) {
		friend_computeGroundPath(pos, cmdSource);
		didInfantry = friend_moveInfantryToPos(pos, cmdSource);
		didVehicles = friend_moveVehicleToPos(pos, cmdSource);
	}
	if (m_dirty)
		recompute();

	std::list<Object *>::iterator i;
	if( !isFormation && cmdSource == CMD_FROM_PLAYER && TheGlobalData->m_groupMoveClickToGatherFactor > 0.0f )
	{
		ScaleRect2D( &min, &max, TheGlobalData->m_groupMoveClickToGatherFactor );

		if( Coord3DInsideRect2D( pos, &min, &max ) )
		{
			tightenGroup = TRUE;
		}
	}

	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )	
	{
		if ((*i)->getAI()) {
			if (!(*i)->getAI()->isDoingGroundMovement()) {
				tightenGroup = FALSE;	// Don't tighten aircraft.  It is a bad idea. jba.
				if( !forceFormationMove )
					isFormation = false;
			}
		}
	} 

	if (tightenGroup)
	{
		isFormation = false;
		if (!addWaypoint) {
			Int dx = (max.x-min.x)/PATHFIND_CELL_SIZE_F;
			Int dy = (max.x-min.x)/PATHFIND_CELL_SIZE_F;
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
		if ((*i)->isKindOf(KINDOF_VEHICLE) && didVehicles) {
			if( (*i)->getAI()->isDoingGroundMovement() )
			{	
				continue;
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
	// Works better if you let the near units get the first paths... jba.
	// Move the ones nearest the goal first.  Reduces collision problems later.
	Object *theUnit;
	Bool firstUnit = true;
	for (theUnit = iter->first(); theUnit; theUnit = iter->next())
	{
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
		computeIndividualDestination( &dest, &goalPos, theUnit, &center, isFormation );

		if( cmdSource == CMD_FROM_PLAYER && BitTest( theUnit->getStatusBits(), OBJECT_STATUS_CAN_STEALTH ) && ai->canAutoAcquire() )
		{
			//When ordering a combat stealth unit to move, there is a single special case we want to handle.
			//When a stealth unit is currently not stealthed and doesn't autoacquire while stealthed,
			//then when the player specifically orders the unit to stop, we want to not autoacquire until
			//he is able to stealth again. Of course, if he's detected, then don't bother trying.
			if( !BitTest( theUnit->getStatusBits(), OBJECT_STATUS_STEALTHED ) && !BitTest( theUnit->getStatusBits(), OBJECT_STATUS_DETECTED ) )
			{
				//Not stealthed, not detected -- so do auto-acquire while stealthed?
				if( !ai->canAutoAcquireWhileStealthed() )
				{
					static NameKeyType key_StealthUpdate = NAMEKEY( "StealthUpdate" );
					StealthUpdate* stealth = (StealthUpdate*)theUnit->findUpdateModule( key_StealthUpdate );
					if( stealth )
					{
						//Delay the mood check time (for autoacquire) until after the unit can stealth again.
						UnsignedInt stealthFrames = stealth->getStealthDelay();
						//Skew it a little due to having a large group selected.
						UnsignedInt randomFrames = GameLogicRandomValue( 0, LOGICFRAMES_PER_SECOND );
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
		dx = unitPos.x - pos->x;
		dy = unitPos.y - pos->y;
		iter->insert((*i), dx*dx+dy*dy);
	}

	iter->sort(ITER_SORTED_NEAR_TO_FAR);
	// Works better if you let the near units get the first paths... jba.
	Object *theUnit;
	for (theUnit = iter->first(); theUnit; theUnit = iter->next())
	{
		AIUpdateInterface *ai = theUnit->getAIUpdateInterface();
		if( !addWaypoint )
		{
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
}

/**
 * Start following the path from the given point
 */
void AIGroup::groupFollowWaypointPath( const Waypoint *way, CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiFollowWaypointPath( way, cmdSource );
		}
	}
}

/**
 * Start following the path from the given point
 */
void AIGroup::groupFollowWaypointPathExact( const Waypoint *way, CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiFollowWaypointPathExact( way, cmdSource );
		}
	}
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
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiFollowWaypointPathAsTeam( way, cmdSource );
		}
	}
}

/**
 * Start following the path from the given point
 */
void AIGroup::groupFollowWaypointPathAsTeamExact( const Waypoint *way, CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			ai->aiFollowWaypointPathExactAsTeam( way, cmdSource );
		}
	}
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

			if( cmdSource == CMD_FROM_PLAYER && BitTest( obj->getStatusBits(), OBJECT_STATUS_CAN_STEALTH ) && ai->canAutoAcquire() )
			{
				//When ordering a combat stealth unit to stop, there is a single special case we want to handle.
				//When a stealth unit is currently not stealthed and doesn't autoacquire while stealthed,
				//then when the player specifically orders the unit to stop, we want to not autoacquire until
				//he is able to stealth again. Of course, if he's detected, then don't bother trying.
				if( !BitTest( obj->getStatusBits(), OBJECT_STATUS_STEALTHED ) && !BitTest( obj->getStatusBits(), OBJECT_STATUS_DETECTED ) )
				{
					//Not stealthed, not detected -- so do auto-acquire while stealthed?
					if( !ai->canAutoAcquireWhileStealthed() )
					{
						static NameKeyType key_StealthUpdate = NAMEKEY( "StealthUpdate" );
						StealthUpdate* stealth = (StealthUpdate*)obj->findUpdateModule( key_StealthUpdate );
						if( stealth )
						{
							//Delay the mood check time (for autoacquire) until after the unit can stealth again.
							UnsignedInt stealthFrames = stealth->getStealthDelay();
							//Skew it a little due to having a large group selected.
							UnsignedInt randomFrames = GameLogicRandomValue( 0, LOGICFRAMES_PER_SECOND );
							ai->setNextMoodCheckTime( TheGameLogic->getFrame() + stealthFrames + randomFrames );
						}
					}
				}
			}
		}
		else
		{
			//Handle garrisoned buildings.
			ContainModuleInterface *contain = obj->getContain();
			if( contain )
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
	if( spawnInterface )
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
	const Real facing = primary->getOrientation();
	AI_formationDestFromPrimary( click, &primaryOffset, &mateOffset, facing, destOut );
	destOut->z = AI_formationAirborneDestZ( unit,
		TheTerrainLogic->getGroundHeight( destOut->x, destOut->y ) );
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

		ai->aiMoveToPosition( &dest, cmdSource );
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

		if( attackMove && obj->isAbleToAttack() )
			ai->aiAttackMoveToPosition( &dest, maxShotsToFire, cmdSource );
		else
			ai->aiMoveToPosition( &dest, cmdSource );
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
				ai->aiMoveToPosition( &dest, cmdSource );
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
		issueLivingFormationMembersAtPrimaryClick( ctx.sharedId, ctx.owner, click, primary, cmdSource );

	return TRUE;
}

static void issueFullFormationMembersAtClick( FormationID sharedId, Player *owner, const Coord3D *click,
	CommandSourceType cmdSource, Bool attackMove, Int maxShotsToFire, Bool asGuard, GuardMode guardMode )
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

		Coord2D offset;
		obj->getFormationOffset( &offset );
		Coord3D dest = *click;
		dest.x += offset.x;
		dest.y += offset.y;
		dest.z = AI_formationAirborneDestZ( obj, TheTerrainLogic->getGroundHeight( dest.x, dest.y ) );
		TheAI->pathfinder()->adjustDestination( obj, ai->getLocomotorSet(), &dest, NULL );

		if( asGuard )
			ai->aiGuardPosition( &dest, guardMode, cmdSource );
		else if( attackMove && obj->isAbleToAttack() )
			ai->aiAttackMoveToPosition( &dest, maxShotsToFire, cmdSource );
		else
			ai->aiMoveToPosition( &dest, cmdSource );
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
		if( spawnInterface )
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
 * Attack move to a location
 */
void AIGroup::groupAttackMoveToPosition( const Coord3D *pos, Int maxShotsToFire, CommandSourceType cmdSource )
{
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
			if ((*i)->isAbleToAttack())
				ai->aiAttackMoveToPosition( pos, maxShotsToFire, cmdSource );
			else
				ai->aiMoveToPosition( pos, cmdSource );
		}
	}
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
 * Empty its contents
 */
void AIGroup::groupEvacuate( CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			if( (*i)->isKindOf( KINDOF_AIRCRAFT ) && (*i)->isAirborneTarget() )
			{
				//Calculate the highest point on the ground to drop off troops (chinook or other air transports)
				Coord3D pos = *((*i)->getPosition());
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
				contain->orderAllPassengersToExit( cmdSource );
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
 * Object-free so tests can link to it; expandToFullUserFormation uses the same gate.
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
 * Rotate a formation offset by deltaRadians about the origin.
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
 * Average a list of unit facings the same way groupCreateFormation does.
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
	return (Real)atan2( sinSum, cosSum );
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
 * Same convention as AI_formationWorldSlot and friend_moveFormationToPos.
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
	if( obj->getFormationID() == NO_FORMATION_ID )
		return;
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

	if( ai->isDoingGroundMovement() || !obj->isAboveTerrain() )
		return TRUE;

	if( !AI_formationMemberIsFormationJet( obj ) )
		return FALSE;

	const JetAIUpdate *jetAI = static_cast< const JetAIUpdate * >( ai );
	if( jetAI->friend_isTakeoffOrLandingInProgress() )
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

	const Real oldFacing = obj->getOrientation();
	const Real delta = normalizeAngle( heading - oldFacing );
	if( fabs( delta ) < 0.001f )
		return;

	Coord2D offset;
	obj->getFormationOffset( &offset );
	AI_rotateFormationOffset( &offset, delta );
	obj->setFormationOffset( offset );
}

//-----------------------------------------------------------------------------
/**
 * Speed damping when a mate is ahead of its slot or turning too fast relative to formation facing.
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
void AI_applyFormationFacingToID( FormationID id, const Player *owner, Real newFacing )
{
	(void)id;
	(void)owner;
	(void)newFacing;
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
static std::vector< AI_FormationSlotDebugEntry > s_formationSlotDebug;
static std::vector< AI_FormationOrbitDebugEntry > s_formationOrbitDebug;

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
void AI_debugDrawFormationSlotIcons( void )
{
	if( TheGameLogic == NULL )
		return;

	s_formationSlotDebug.clear();
	s_formationOrbitDebug.clear();

	static std::vector< ObjectID > s_prevLabeled;
	std::vector< ObjectID > labeledNow;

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

		if( TheTerrainLogic != NULL )
			bucket.center.z = TheTerrainLogic->getGroundHeight( bucket.center.x, bucket.center.y );

		const Real facing = bucket.members[ 0 ]->getFormationFacing();
		const Real groupMax = AI_formationLivingPace( bucket.id, bucket.owner );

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

			Drawable *draw = member->getDrawable();
			if( draw != NULL )
			{
				AsciiString ascii;
				ascii.format( "[F]\nstate %s\nv %.0f\nd %.0f\nmax %.0f",
					state, vel, desired, maxSpd );
				UnicodeString caption;
				caption.translate( ascii );
				draw->setCaptionText( caption );
				labeledNow.push_back( member->getID() );
			}
		}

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

	for( size_t i = 0; i < s_prevLabeled.size(); ++i )
	{
		Bool still = FALSE;
		for( size_t j = 0; j < labeledNow.size(); ++j )
		{
			if( labeledNow[ j ] == s_prevLabeled[ i ] )
			{
				still = TRUE;
				break;
			}
		}
		if( still )
			continue;
		Object *old = TheGameLogic->findObjectByID( s_prevLabeled[ i ] );
		if( old != NULL && old->getDrawable() != NULL )
			old->getDrawable()->clearCaptionText();
	}
	s_prevLabeled.swap( labeledNow );
}
#endif

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
Bool AI_formationReformingMatePass( const Coord3D *myPos, const Coord3D *myGoal, Bool myPivotPhase,
	Bool myOffSlot, const Coord3D *otherPos, const Coord3D *otherGoal, Bool otherPivotPhase, Bool otherOffSlot )
{
	if( myPivotPhase || otherPivotPhase || myOffSlot || otherOffSlot )
		return TRUE;
	return AI_formationNeedsMatePass( myPos, myGoal, otherPos, otherGoal );
}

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

	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		Object *obj = (*i);
		AIUpdateInterface *ai = (*i)->getAIUpdateInterface();
		if (ai)
		{
			Coord3D pos = *obj->getPosition();
			Coord2D offset;
			offset.x = pos.x - center.x;
			offset.y = pos.y - center.y;
			obj->setFormationID(id);
			obj->setFormationOffset(offset);
		}
	}
}

/**
 * The unit(s)/structure will perform it's special power -- special powers triggered by buildings
 * don't use AIUpdateInterfaces!!! No special power uses an AIUpdateInterface immediately, but special
 * abilities, which are derived from special powers do... and are unit triggered. Those do have AI.
 */
void AIGroup::groupDoSpecialPower( UnsignedInt specialPowerID, UnsignedInt commandOptions )
{
	//This is the no target, no position version.
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		//Special powers do a lot of different things, but the top level stuff doesn't use
		//ai interface code. It finds the special power module and calls it directly for each object.
		Object *object = (*i);
		const SpecialPowerTemplate *spTemplate = TheSpecialPowerStore->findSpecialPowerTemplateByID( specialPowerID );
		if( spTemplate )
		{
			// Have to justify the execution in case someone changed their button
			if( (spTemplate->getRequiredScience() != SCIENCE_INVALID) && object->getControllingPlayer() )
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
void AIGroup::groupDoSpecialPowerAtLocation( UnsignedInt specialPowerID, const Coord3D *location, const Object *objectInWay, UnsignedInt commandOptions )
{
	//This one requires a position
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		//Special powers do a lot of different things, but the top level stuff doesn't use
		//ai interface code. It finds the special power module and calls it directly for each object.

		Object *object = (*i);
		const SpecialPowerTemplate *spTemplate = TheSpecialPowerStore->findSpecialPowerTemplateByID( specialPowerID );
		if( spTemplate )
		{
			// Have to justify the execution in case someone changed their button
			if( (spTemplate->getRequiredScience() != SCIENCE_INVALID) && object->getControllingPlayer() )
			{
				if( !object->getControllingPlayer()->hasScience(spTemplate->getRequiredScience()) )
					continue;// Nice try, smacktard.
			}

			SpecialPowerModuleInterface *mod = object->getSpecialPowerModule( spTemplate );
			if( mod )
			{
				if( TheActionManager->canDoSpecialPowerAtLocation( object, location, CMD_FROM_PLAYER, spTemplate, objectInWay, commandOptions ) )
				{
					mod->doSpecialPowerAtLocation( location, commandOptions );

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
	//This one requires a target
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
		//Special powers do a lot of different things, but the top level stuff doesn't use
		//ai interface code. It finds the special power module and calls it directly for each object.

		Object *object = (*i);
		const SpecialPowerTemplate *spTemplate = TheSpecialPowerStore->findSpecialPowerTemplateByID( specialPowerID );
		if( spTemplate )
		{
			// Have to justify the execution in case someone changed their button
			if( (spTemplate->getRequiredScience() != SCIENCE_INVALID) && object->getControllingPlayer() )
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
		object->setSpecialModelConditionState( MODELCONDITION_SPECIAL_CHEERING, LOGICFRAMES_PER_SECOND * 3 );
	}
}

/**
	* Sell all things in the group ... if possible 
	*/
void AIGroup::groupSell( CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i, thisIterator;
	Object *obj;

	for( i = m_memberList.begin(); i != m_memberList.end(); /*empty*/ )
	{

		// work off of 'thisIterator' as we may change the contents of this list
		thisIterator = i;
		++i;

		// get object
		obj = *thisIterator;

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
void AIGroup::groupCombatDrop( Object *target, const Coord3D &pos, CommandSourceType cmdSource )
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
			ai->aiCombatDrop( target, pos, cmdSource );

	}  // end for, i

}

//-------------------------------------------------------------------------------------
// Used by scripts to issue a command button order - Note that it's possible that some 
// commands are not AI commands!
//-------------------------------------------------------------------------------------
void AIGroup::groupDoCommandButton( const CommandButton *commandButton, CommandSourceType cmdSource )
{
	std::list<Object *>::iterator i;
	Object *source;

	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{

		// get object
		source = *i;
		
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
	Bool any = false;
	std::list<Object *>::iterator i;
	for( i = m_memberList.begin(); i != m_memberList.end(); ++i )
	{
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

		const CommandSet *commandSet = TheControlBar->findCommandSet( object->getCommandSetString() );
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
