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
// Shared spawn / approach / delivery-leg math for edge-spawned aircraft support powers.
// INVALID_ANGLE reproduces legacy DeliverPayloadNugget placement; a real heading keeps the
// CreateLocation origin and lines the run up before the first release.

#pragma once

#ifndef __AIRCRAFT_DELIVERY_ROUTE_H_
#define __AIRCRAFT_DELIVERY_ROUTE_H_

#include "Lib/BaseType.h"
#include "Common/GameType.h"

class ThingTemplate;
class ObjectCreationList;
class OCLSpecialPower;
enum OCLCreateLocType;

//-------------------------------------------------------------------------------------------------
struct AircraftDeliveryRouteParams
{
	Coord3D			origin;							///< CreateLocation edge point (before formation)
	Coord3D			target;							///< selected map point (center or drop start)
	Real				heading;						///< INVALID_ANGLE = legacy origin→target run
	Real				minTurnRadius;			///< locomotor maxSpeed / maxTurnRate (0 ok)
	Real				distToTarget;				///< DeliveryDistance
	Real				preOpenDistance;		///< PreOpenDistance
	Real				formationSpacing;
	UnsignedInt	formationSize;
	Int					formationIndex;			///< 0 = lead
	Real				convergenceFactor;	///< WeaponConvergenceFactor
	Bool				applyErrorScatter;	///< FALSE for preview / tests (no GameLogicRandom)
	Real				errorRadius;				///< WeaponErrorRadius; used only when applyErrorScatter
	const Region3D *flightBounds;		///< getExtentIncludingBorder; NULL skips the feasibility test
};

//-------------------------------------------------------------------------------------------------
struct AircraftDeliveryRouteResult
{
	Coord3D	spawnPos;
	Coord3D	approachPos;					///< lineup waypoint; equals spawn when no heading
	Coord3D	moveToPos;						///< Approach / delivery-leg destination
	Coord3D	targetPos;						///< delivery proximity / weapon aim point
	Real		orient;
	Bool		needsLineup;					///< TRUE when heading was supplied
	Bool		feasible;
};

//-------------------------------------------------------------------------------------------------
/// same turn fudge ConsiderNewApproachState uses (2.2 * minTurnRadius), floored by the release window
Real AircraftDeliveryRoute_approachDistance( Real minTurnRadius, Real distToTarget, Real preOpenDistance );

/// fills result; always writes positions. feasible is FALSE only when flightBounds rejects a heading run
void AircraftDeliveryRoute_compute( const AircraftDeliveryRouteParams &params, AircraftDeliveryRouteResult *result );

/// locomotor min turn radius from a plane template's DeliverPayloadAIUpdate + NORMAL loco; 0 if unknown
Real AircraftDeliveryRoute_minTurnRadiusForTransport( const ThingTemplate *transport );

/// TRUE when the OCL's DeliverPayload transport is KINDOF_AIRCRAFT
Bool AircraftDeliveryRoute_oclHasAircraftDeliverPayload( const ObjectCreationList *ocl );

/// TRUE for an edge-spawned OCLSpecialPower whose current OCL delivers with an aircraft
Bool AircraftDeliveryRoute_isEligibleOCLPower( const OCLSpecialPower *sp );

/// TRUE when CreateLocation is any CREATE_AT_EDGE_*
Bool AircraftDeliveryRoute_isEdgeCreateLoc( OCLCreateLocType createLoc );

#endif // __AIRCRAFT_DELIVERY_ROUTE_H_
