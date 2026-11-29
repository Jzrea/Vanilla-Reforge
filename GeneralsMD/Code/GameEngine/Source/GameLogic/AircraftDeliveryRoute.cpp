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

#include "PreRTS.h"

#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/RandomValue.h"
#include "GameLogic/AircraftDeliveryRoute.h"
#include "GameLogic/ObjectCreationList.h"
#include "GameLogic/Module/DeliverPayloadAIUpdate.h"
#include "GameLogic/Module/OCLSpecialPower.h"
#include "GameLogic/Locomotor.h"

//-------------------------------------------------------------------------------------------------
Real AircraftDeliveryRoute_approachDistance( Real minTurnRadius, Real distToTarget, Real preOpenDistance )
{
	const Real DIST_FUDGE = 2.2f;
	const Real fromTurn = minTurnRadius > 0.0f ? ( minTurnRadius * DIST_FUDGE ) : 0.0f;
	const Real fromWindow = distToTarget + preOpenDistance;
	return fromTurn > fromWindow ? fromTurn : fromWindow;
}

//-------------------------------------------------------------------------------------------------
static void formationLateral( Real alongX, Real alongY, Real spacing, Int formationIndex,
															Real *outX, Real *outY )
{
	*outX = 0.0f;
	*outY = 0.0f;
	if( formationIndex <= 0 || spacing <= 0.0f )
		return;

	Real length = sqrt( alongX * alongX + alongY * alongY );
	if( length < 1.0f )
	{
		alongX = 1.0f;
		alongY = 0.0f;
		length = 1.0f;
	}
	alongX /= length;
	alongY /= length;

	const Real radians = 90.0f * PI / 180.0f;
	Real s = Sin( radians );
	Real c = Cos( radians );
	const Real CCWx = alongX * c + alongY * -s + alongX;
	const Real CCWy = alongX * s + alongY * c + alongY;
	s = Sin( -radians );
	c = Cos( -radians );
	const Real CWx = alongX * c + alongY * -s + alongX;
	const Real CWy = alongX * s + alongY * c + alongY;

	const Int offsetMultiplier = ( formationIndex + 1 ) / 2 * (Int)spacing;
	if( formationIndex % 2 )
	{
		*outX = CCWx * offsetMultiplier;
		*outY = CCWy * offsetMultiplier;
	}
	else
	{
		*outX = CWx * offsetMultiplier;
		*outY = CWy * offsetMultiplier;
	}
}

//-------------------------------------------------------------------------------------------------
void AircraftDeliveryRoute_compute( const AircraftDeliveryRouteParams &params, AircraftDeliveryRouteResult *result )
{
	DEBUG_ASSERTCRASH( result != NULL, ("AircraftDeliveryRoute_compute needs a result") );
	if( result == NULL )
		return;

	result->spawnPos = params.origin;
	result->approachPos = params.origin;
	result->moveToPos = params.target;
	result->targetPos = params.target;
	result->orient = 0.0f;
	result->needsLineup = FALSE;
	result->feasible = TRUE;

	const Bool useHeading = ( params.heading != INVALID_ANGLE );

	Real ox = 0.0f, oy = 0.0f;
	if( params.formationSize > 1 && params.formationIndex > 0 )
	{
		if( useHeading )
		{
			// lateral square to the delivery heading; approach direction is -heading
			const Real alongX = -Cos( params.heading );
			const Real alongY = -Sin( params.heading );
			formationLateral( alongX, alongY, params.formationSpacing, params.formationIndex, &ox, &oy );
		}
		else
		{
			formationLateral( params.origin.x - params.target.x, params.origin.y - params.target.y,
												params.formationSpacing, params.formationIndex, &ox, &oy );
		}
	}

	Coord3D startPos = params.origin;
	Coord3D moveToPos = params.target;
	startPos.x += ox;
	startPos.y += oy;
	moveToPos.x += ox;
	moveToPos.y += oy;

	Coord3D targetPos = params.target;
	targetPos.x += ox * ( 1.0f - params.convergenceFactor );
	targetPos.y += oy * ( 1.0f - params.convergenceFactor );

	if( params.applyErrorScatter && params.errorRadius > 1.0f && params.formationIndex > 0 )
	{
		const Real randomRadius = GameLogicRandomValueReal( 0, params.errorRadius );
		const Real randomAngle = GameLogicRandomValueReal( 0, PI * 2 );
		targetPos.x += randomRadius * Cos( randomAngle );
		targetPos.y += randomRadius * Sin( randomAngle );
	}

	if( !useHeading )
	{
		// legacy: orient origin→target, then pull spawn back by DeliveryDistance * 1.5
		Real orient = ATan2( moveToPos.y - startPos.y, moveToPos.x - startPos.x );
		if( params.distToTarget > 0.0f )
		{
			const Real SLOP = 1.5f;
			startPos.x -= Cos( orient ) * params.distToTarget * SLOP;
			startPos.y -= Sin( orient ) * params.distToTarget * SLOP;
		}
		result->spawnPos = startPos;
		result->approachPos = startPos;
		result->moveToPos = moveToPos;
		result->targetPos = targetPos;
		result->orient = orient;
		result->needsLineup = FALSE;
		result->feasible = TRUE;
		return;
	}

	const Real hx = Cos( params.heading );
	const Real hy = Sin( params.heading );
	const Real approachDist = AircraftDeliveryRoute_approachDistance( params.minTurnRadius,
																																		params.distToTarget,
																																		params.preOpenDistance );
	// keep a positive delivery overshoot so Approach flies through the point on heading
	Real overshoot = params.distToTarget > 0.0f ? params.distToTarget : approachDist;
	if( overshoot < 50.0f )
		overshoot = 50.0f;

	Coord3D approachPos;
	approachPos.x = params.target.x - hx * approachDist + ox;
	approachPos.y = params.target.y - hy * approachDist + oy;
	approachPos.z = params.target.z;

	moveToPos.x = params.target.x + hx * overshoot + ox;
	moveToPos.y = params.target.y + hy * overshoot + oy;
	moveToPos.z = params.target.z;

	// spawn stays on the CreateLocation origin (plus formation); no legacy pullback
	result->spawnPos = startPos;
	result->spawnPos.z = params.origin.z;
	result->approachPos = approachPos;
	result->moveToPos = moveToPos;
	result->targetPos = targetPos;
	result->orient = params.heading;
	result->needsLineup = TRUE;

	if( params.flightBounds != NULL )
	{
		result->feasible = params.flightBounds->isInRegionNoZ( &approachPos )
										&& params.flightBounds->isInRegionNoZ( &moveToPos );
	}
}

//-------------------------------------------------------------------------------------------------
Real AircraftDeliveryRoute_minTurnRadiusForTransport( const ThingTemplate *transport )
{
	if( transport == NULL )
		return 0.0f;

	const ModuleInfo &info = transport->getBehaviorModuleInfo();
	const DeliverPayloadAIUpdateModuleData *data = NULL;
	for( Int i = 0; i < info.getCount(); ++i )
	{
		if( info.getNthName( i ).compareNoCase( "DeliverPayloadAIUpdate" ) == 0 )
		{
			data = (const DeliverPayloadAIUpdateModuleData *)info.getNthData( i );
			break;
		}
	}
	if( data == NULL )
		return 0.0f;
	const LocomotorTemplateVector *locos = data->findLocomotorTemplateVector( LOCOMOTORSET_NORMAL );
	if( locos == NULL || locos->empty() || locos->front() == NULL )
		return 0.0f;
	const LocomotorTemplate *loco = locos->front();
	const Real maxSpeed = loco->getMaxSpeed();
	const Real turnRate = loco->getMaxTurnRate();
	if( turnRate <= 0.0f )
		return 0.0f;
	return maxSpeed / turnRate;
}

//-------------------------------------------------------------------------------------------------
Bool AircraftDeliveryRoute_isEdgeCreateLoc( OCLCreateLocType createLoc )
{
	return createLoc == CREATE_AT_EDGE_NEAR_SOURCE
			|| createLoc == CREATE_AT_EDGE_NEAR_TARGET
			|| createLoc == CREATE_AT_EDGE_FARTHEST_FROM_TARGET;
}

//-------------------------------------------------------------------------------------------------
Bool AircraftDeliveryRoute_oclHasAircraftDeliverPayload( const ObjectCreationList *ocl )
{
	if( ocl == NULL )
		return FALSE;
	DeliveryPreview preview;
	if( !ocl->getDeliveryPreview( &preview ) )
		return FALSE;
	const ThingTemplate *plane = TheThingFactory->findTemplate( preview.transportName );
	return plane != NULL && plane->isKindOf( KINDOF_AIRCRAFT );
}

//-------------------------------------------------------------------------------------------------
Bool AircraftDeliveryRoute_isEligibleOCLPower( const OCLSpecialPower *sp )
{
	if( sp == NULL )
		return FALSE;
	if( sp->isAirlift() )
		return TRUE;
	if( !AircraftDeliveryRoute_isEdgeCreateLoc( sp->getCreateLoc() ) )
		return FALSE;
	return AircraftDeliveryRoute_oclHasAircraftDeliverPayload( sp->findOCL() );
}
