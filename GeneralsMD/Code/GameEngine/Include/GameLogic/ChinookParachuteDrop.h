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

#pragma once

#ifndef __CHINOOK_PARACHUTE_DROP_H_
#define __CHINOOK_PARACHUTE_DROP_H_

#include "Lib/BaseType.h"
#include "Common/GameType.h"

class AIGroup;
class Object;

enum { AICMD_COMBATDROP_PARACHUTE_BIT = 0x01 };

Real ChinookParachuteDrop_runHalfLength( Int passengerCount, Real ropeInterval, Real speed );
void ChinookParachuteDrop_computeApproachExitGeometry( const Coord3D &center, Real heading,
		Real runHalfLength, Real turnRadius, Coord3D *approach, Coord3D *exit );
void ChinookParachuteDrop_parachuteLandingPos( const Coord3D &center, Real heading, Real runHalfLength,
		Real intervalDistance, Int releaseIndex, Coord3D *landing );

Int ChinookParachuteDrop_countEligibleRappellers( const Object *transport );
Bool ChinookParachuteDrop_isPointInPlayableExtent( const Coord3D &pt );
Bool ChinookParachuteDrop_computeApproachExit( const Object *transport, const Coord3D &center, Real heading,
																							 Coord3D *approach, Coord3D *exit );
Bool ChinookParachuteDrop_validateRunBounds( const Object *transport, const Coord3D &center, Real heading );
Bool ChinookParachuteDrop_validateGroupRunBounds( AIGroup *group, const Coord3D &center, Real heading );
Bool ChinookParachuteDrop_objectHasChinookAI( const Object *obj );

#endif // __CHINOOK_PARACHUTE_DROP_H_