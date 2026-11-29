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

#include "GameLogic/FormationController.h"
#include "GameLogic/AI.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Locomotor.h"
#include "GameLogic/Object.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/PhysicsUpdate.h"

#include "Common/GameCommon.h"
#include "Lib/Trig.h"

static const Real FORMATION_MATH_EPSILON = 1.0e-6f;

// Illustrative tuning (ra3-aircraft-formation-reference-cpp §15); scale at wiring time.
static const Real FORMATION_LOITER_SPEED_RATIO = 0.45f;
static const Real FORMATION_RENDEZVOUS_SPEED_RATIO = 0.35f;
static const Real FORMATION_CRUISE_SPEED_RATIO = 0.90f;
static const Real FORMATION_READY_DURATION = 0.5f;
static const Real FORMATION_RENDEZVOUS_TIMEOUT = 15.0f;
static const Real FORMATION_REGROUP_ENTER_DISTANCE = 60.0f;
static const Real FORMATION_REGROUP_EXIT_DISTANCE = 30.0f;
static const Real FORMATION_REGROUP_ENTER_DURATION = 1.5f;
static const Real FORMATION_REGROUP_COOLDOWN = 2.0f;
static const Real FORMATION_ARRIVAL_DISTANCE = 80.0f;
static const Real FORMATION_DEPARTURE_HEADING_TOL = 15.0f * PI / 180.0f;
static const Real FORMATION_REF_ACCEL = 25.0f;
static const Real FORMATION_REF_TURN_RATE = 0.35f; // rad/s
static const Real FORMATION_DEFAULT_MIN_SPEED = 30.0f;
static const Real FORMATION_DEFAULT_MAX_SPEED = 100.0f;

//-----------------------------------------------------------------------------
static Real formationDistance2D( const Coord3D *a, const Coord3D *b )
{
	if( a == NULL || b == NULL )
		return 0.0f;
	const Real dx = b->x - a->x;
	const Real dy = b->y - a->y;
	return sqrt( dx * dx + dy * dy );
}

//-----------------------------------------------------------------------------
static Real formationHeadingToward( const Coord3D *from, const Coord3D *to )
{
	if( from == NULL || to == NULL )
		return 0.0f;
	return ATan2( to->y - from->y, to->x - from->x );
}

//-----------------------------------------------------------------------------
static Real formationRampToward( Real current, Real target, Real rate, Real dt )
{
	if( dt <= 0.0f )
		return current;
	if( current < target )
		return MIN( target, current + rate * dt );
	if( current > target )
		return MAX( target, current - rate * dt );
	return current;
}

//-----------------------------------------------------------------------------
static Real formationTurnToward( Real current, Real target, Real maxRate, Real dt )
{
	const Real delta = normalizeAngle( target - current );
	const Real step = maxRate * dt;
	if( fabs( delta ) <= step )
		return normalizeAngle( target );
	return normalizeAngle( current + ( delta > 0.0f ? step : -step ) );
}

//-----------------------------------------------------------------------------
static void formationSetReferenceStraightVelocity( FormationReference *reference )
{
	if( reference == NULL )
		return;
	const Real speed = reference->currentSpeed;
	reference->velocity.x = Cos( reference->heading ) * speed;
	reference->velocity.y = Sin( reference->heading ) * speed;
	reference->velocity.z = 0.0f;
	reference->angularVelocity = 0.0f;
}

//-----------------------------------------------------------------------------
static Real formationOrbitSign( FormationOrbitDirection direction )
{
	return ( direction == FORMATION_ORBIT_CLOCKWISE ) ? -1.0f : 1.0f;
}

//-----------------------------------------------------------------------------
static void formationLocalToForwardLeft( const Coord2D *local, Real *forwardOut, Real *leftOut )
{
	if( local == NULL )
	{
		if( forwardOut )
			*forwardOut = 0.0f;
		if( leftOut )
			*leftOut = 0.0f;
		return;
	}
	// Engine local: +X right, +Y forward.  RA3-style (forward, left): forward = localY, left = -localX.
	if( forwardOut )
		*forwardOut = local->y;
	if( leftOut )
		*leftOut = -local->x;
}

//-----------------------------------------------------------------------------
/** Rotate formation-local offset into world XY (right-positive X, forward-positive Y in local frame). */
void Formation_rotateLocalOffset( const Coord2D *localOffset, Real heading, Coord2D *worldOffsetOut )
{
	if( localOffset == NULL || worldOffsetOut == NULL )
		return;

	const Real forwardX = Cos( heading );
	const Real forwardY = Sin( heading );
	const Real rightX = Sin( heading );
	const Real rightY = -Cos( heading );

	worldOffsetOut->x = localOffset->x * rightX + localOffset->y * forwardX;
	worldOffsetOut->y = localOffset->x * rightY + localOffset->y * forwardY;
}

//-----------------------------------------------------------------------------
void Formation_slotWorldPosition( const FormationReference *reference, const Coord2D *localOffset,
																 Coord3D *positionOut )
{
	if( reference == NULL || localOffset == NULL || positionOut == NULL )
		return;

	Coord2D worldOffset;
	Formation_rotateLocalOffset( localOffset, reference->heading, &worldOffset );
	positionOut->x = reference->position.x + worldOffset.x;
	positionOut->y = reference->position.y + worldOffset.y;
	positionOut->z = reference->position.z;
}

//-----------------------------------------------------------------------------
void Formation_slotWorldVelocity( const FormationReference *reference, const Coord2D *localOffset,
																 Coord3D *velocityOut )
{
	if( reference == NULL || localOffset == NULL || velocityOut == NULL )
		return;

	Coord2D worldOffset;
	Formation_rotateLocalOffset( localOffset, reference->heading, &worldOffset );

	// V_slot = V_ref + omega * J(r), J(x,y)=(-y,x).
	const Real omega = reference->angularVelocity;
	const Real tangentialX = -omega * worldOffset.y;
	const Real tangentialY = omega * worldOffset.x;

	velocityOut->x = reference->velocity.x + tangentialX;
	velocityOut->y = reference->velocity.y + tangentialY;
	velocityOut->z = 0.0f;
}

//-----------------------------------------------------------------------------
FormationReference Formation_sampleOrbitReference( const FormationOrbit *orbit, Real speed, Real lookaheadSeconds )
{
	FormationReference out;
	{	memset( &out, 0, sizeof( out ) );	}
	if( orbit == NULL || !orbit->active || orbit->radius <= FORMATION_MATH_EPSILON || speed <= FORMATION_MATH_EPSILON )
		return out;

	const Real sign = formationOrbitSign( orbit->direction );
	const Real omega = sign * speed / orbit->radius;
	const Real phase = normalizeAngle( orbit->phase + omega * lookaheadSeconds );
	const Real heading = normalizeAngle( phase + sign * PI / 2.0f );

	out.position.x = orbit->center.x + Cos( phase ) * orbit->radius;
	out.position.y = orbit->center.y + Sin( phase ) * orbit->radius;
	out.position.z = orbit->center.z;
	out.heading = heading;
	out.angularVelocity = omega;
	out.currentSpeed = speed;
	out.targetSpeed = speed;

	const Real velX = Cos( heading ) * speed;
	const Real velY = Sin( heading ) * speed;
	out.velocity.x = velX;
	out.velocity.y = velY;
	out.velocity.z = 0.0f;
	return out;
}

//-----------------------------------------------------------------------------
void Formation_advanceOrbitReference( FormationOrbit *orbit, FormationReference *reference, Real speed, Real dt )
{
	if( orbit == NULL || reference == NULL || !orbit->active || orbit->radius <= FORMATION_MATH_EPSILON
			|| speed <= FORMATION_MATH_EPSILON || dt <= 0.0f )
		return;

	const Real sign = formationOrbitSign( orbit->direction );
	const Real omega = sign * speed / orbit->radius;
	orbit->phase = normalizeAngle( orbit->phase + omega * dt );

	*reference = Formation_sampleOrbitReference( orbit, speed, 0.0f );
	reference->angularVelocity = omega;
}

//-----------------------------------------------------------------------------
Real Formation_slotOrbitRadius( Real orbitRadius, FormationOrbitDirection direction, const Coord2D *localOffset )
{
	if( orbitRadius <= FORMATION_MATH_EPSILON || localOffset == NULL )
		return orbitRadius;

	Real forward = 0.0f;
	Real left = 0.0f;
	formationLocalToForwardLeft( localOffset, &forward, &left );
	const Real sign = formationOrbitSign( direction );
	return sqrt( ( orbitRadius - sign * left ) * ( orbitRadius - sign * left ) + forward * forward );
}

//-----------------------------------------------------------------------------
Real Formation_slotSpeedOnOrbit( Real orbitRadius, Real referenceSpeed, FormationOrbitDirection direction,
															 const Coord2D *localOffset )
{
	if( orbitRadius <= FORMATION_MATH_EPSILON || referenceSpeed <= FORMATION_MATH_EPSILON || localOffset == NULL )
		return referenceSpeed;

	const Real slotRadius = Formation_slotOrbitRadius( orbitRadius, direction, localOffset );
	const Real omega = fabs( referenceSpeed / orbitRadius );
	return omega * slotRadius;
}

//-----------------------------------------------------------------------------
FormationAngularSpeedInterval Formation_orbitFeasibleAngularSpeed( Real orbitRadius, FormationOrbitDirection direction,
																																 const FormationAssignedSlot *slots, Int count )
{
	FormationAngularSpeedInterval out;
	out.minOmega = 0.0f;
	out.maxOmega = 0.0f;
	out.valid = FALSE;

	if( orbitRadius <= FORMATION_MATH_EPSILON || slots == NULL || count <= 0 )
		return out;

	Real lower = 0.0f;
	Real upper = 1.0e30f;
	const Real sign = formationOrbitSign( direction );

	for( Int i = 0; i < count; ++i )
	{
		const FormationAssignedSlot &slot = slots[i];
		if( slot.limits.minSpeed <= 0.0f || slot.limits.maxSpeed < slot.limits.minSpeed
				|| slot.limits.maxTurnRate <= 0.0f )
			return out;

		const Real slotRadius = Formation_slotOrbitRadius( orbitRadius, direction, &slot.localOffset );
		if( slotRadius <= FORMATION_MATH_EPSILON )
			return out;

		lower = MAX( lower, slot.limits.minSpeed / slotRadius );
		upper = MIN( upper, slot.limits.maxSpeed / slotRadius );
		upper = MIN( upper, slot.limits.maxTurnRate );
		if( lower > upper + FORMATION_MATH_EPSILON )
			return out;
		(void)sign;
	}

	out.minOmega = lower;
	out.maxOmega = upper;
	out.valid = TRUE;
	return out;
}

//-----------------------------------------------------------------------------
Bool Formation_memberReadyAtSlot( const FormationMemberPose *member, const FormationSlotTarget *slot,
																const FormationReadinessTolerances *tolerances )
{
	if( member == NULL || slot == NULL || tolerances == NULL )
		return FALSE;

	const Real dx = slot->position.x - member->position.x;
	const Real dy = slot->position.y - member->position.y;
	const Real posErr = sqrt( dx * dx + dy * dy );
	if( posErr > tolerances->position )
		return FALSE;

	const Real dvx = slot->velocity.x - member->velocity.x;
	const Real dvy = slot->velocity.y - member->velocity.y;
	const Real velErr = sqrt( dvx * dvx + dvy * dvy );
	if( velErr > tolerances->velocity )
		return FALSE;

	const Real slotSpeed = sqrt( slot->velocity.x * slot->velocity.x + slot->velocity.y * slot->velocity.y );
	const Real memberSpeed = member->speed;
	const Bool skipHeading = member->helicopterHover
			&& ( memberSpeed <= FORMATION_MATH_EPSILON || slotSpeed <= FORMATION_MATH_EPSILON );
	if( skipHeading )
		return TRUE;

	const Real headingErr = fabs( normalizeAngle( slot->heading - member->heading ) );
	return headingErr <= tolerances->heading;
}

//-----------------------------------------------------------------------------
Real Formation_predictInterceptHorizon( const FormationMemberPose *member, const FormationSlotTarget *slot,
																			Real minHorizon, Real maxHorizon )
{
	if( member == NULL || slot == NULL )
		return 0.0f;
	if( maxHorizon < minHorizon )
	{
		const Real t = minHorizon;
		minHorizon = maxHorizon;
		maxHorizon = t;
	}

	const Real dx = slot->position.x - member->position.x;
	const Real dy = slot->position.y - member->position.y;
	const Real dist = sqrt( dx * dx + dy * dy );
	if( dist <= FORMATION_MATH_EPSILON )
		return 0.0f;

	const Real speed = MAX( member->speed, FORMATION_MATH_EPSILON );
	Real horizon = dist / speed;
	horizon = MAX( horizon, minHorizon );
	horizon = MIN( horizon, maxHorizon );
	return horizon;
}

//-----------------------------------------------------------------------------
FormationReference Formation_predictReferenceStraight( const FormationReference *reference, Real horizonSeconds )
{
	FormationReference out;
	if( reference == NULL )
	{
		memset( &out, 0, sizeof( out ) );
		return out;
	}

	out = *reference;
	out.position.x += reference->velocity.x * horizonSeconds;
	out.position.y += reference->velocity.y * horizonSeconds;
	// Straight cruise: heading and speed unchanged; omega = 0.
	out.angularVelocity = 0.0f;
	return out;
}

//-----------------------------------------------------------------------------
FormationSlotTarget Formation_predictSlotStraight( const FormationReference *reference, const Coord2D *localOffset,
																									 Real horizonSeconds )
{
	FormationSlotTarget target;
	memset( &target, 0, sizeof( target ) );
	if( reference == NULL || localOffset == NULL )
		return target;

	const FormationReference futureRef = Formation_predictReferenceStraight( reference, horizonSeconds );
	Formation_slotWorldPosition( &futureRef, localOffset, &target.position );
	Formation_slotWorldVelocity( &futureRef, localOffset, &target.velocity );
	target.speed = sqrt( target.velocity.x * target.velocity.x + target.velocity.y * target.velocity.y );
	target.heading = ( target.speed > FORMATION_MATH_EPSILON )
			? ATan2( target.velocity.y, target.velocity.x )
			: futureRef.heading;
	return target;
}

//-----------------------------------------------------------------------------
FormationSlotTarget Formation_predictSlotOnOrbit( const FormationOrbit *orbit, Real speed, const Coord2D *localOffset,
																								 Real horizonSeconds )
{
	FormationSlotTarget target;
	memset( &target, 0, sizeof( target ) );
	if( orbit == NULL || localOffset == NULL || !orbit->active )
		return target;

	const FormationReference ref = Formation_sampleOrbitReference( orbit, speed, horizonSeconds );
	Formation_slotWorldPosition( &ref, localOffset, &target.position );
	Formation_slotWorldVelocity( &ref, localOffset, &target.velocity );
	target.speed = sqrt( target.velocity.x * target.velocity.x + target.velocity.y * target.velocity.y );
	target.heading = ( target.speed > FORMATION_MATH_EPSILON )
			? ATan2( target.velocity.y, target.velocity.x )
			: ref.heading;
	return target;
}

//-----------------------------------------------------------------------------
Coord3D Formation_guidanceDesiredVelocity( const Coord3D *currentPos, const FormationSlotTarget *slot,
																									Real positionGain )
{
	Coord3D desired;
	memset( &desired, 0, sizeof( desired ) );
	if( currentPos == NULL || slot == NULL )
		return desired;

	const Real errX = slot->position.x - currentPos->x;
	const Real errY = slot->position.y - currentPos->y;

	desired.x = slot->velocity.x + errX * positionGain;
	desired.y = slot->velocity.y + errY * positionGain;
	desired.z = 0.0f;
	return desired;
}

//=============================================================================
// FormationController
//=============================================================================

FormationController::FormationController( void )
	: m_id( NO_FORMATION_ID ),
		m_state( FORMATION_STATE_IDLE ),
		m_layout( 0 ),
		m_hasDestination( FALSE ),
		m_packIsFixedWing( TRUE ),
		m_allReadyDuration( 0.0f ),
		m_rendezvousElapsed( 0.0f ),
		m_regroupErrorDuration( 0.0f ),
		m_regroupCooldownRemaining( 0.0f ),
		m_maxFormationError( 0.0f ),
		m_groupMinSpeed( FORMATION_DEFAULT_MIN_SPEED ),
		m_groupMaxSpeed( FORMATION_DEFAULT_MAX_SPEED )
{
	memset( &m_reference, 0, sizeof( m_reference ) );
	memset( &m_orbit, 0, sizeof( m_orbit ) );
	memset( &m_destination, 0, sizeof( m_destination ) );
	m_orbit.active = FALSE;
	m_orbit.direction = FORMATION_ORBIT_COUNTER_CLOCKWISE;
	m_readyTolerances.position = 5.0f;
	m_readyTolerances.velocity = 3.0f;
	m_readyTolerances.heading = 10.0f * PI / 180.0f;
	m_readyExitTolerances.position = 7.5f;
	m_readyExitTolerances.velocity = 4.5f;
	m_readyExitTolerances.heading = 15.0f * PI / 180.0f;
}

FormationController::FormationController( FormationID id )
	: FormationController()
{
	m_id = id;
}

//-----------------------------------------------------------------------------
Bool FormationController::getMemberByIndex( Int index, ObjectID *unitIdOut ) const
{
	if( unitIdOut == NULL || index < 0 || index >= (Int)m_members.size() )
		return FALSE;
	*unitIdOut = m_members[ (size_t)index ].unitId;
	return TRUE;
}

//-----------------------------------------------------------------------------
void FormationController::clearMembers( void )
{
	m_members.clear();
	m_publishedSlots.clear();
	m_memberPoses.clear();
	m_memberLimits.clear();
	m_noneWorldOffsets.clear();
	m_detachedFromPack.clear();
}

//-----------------------------------------------------------------------------
void FormationController::setMemberSlot( ObjectID unitId, const Coord2D *localOffset )
{
	if( localOffset == NULL )
		return;

	for( size_t i = 0; i < m_members.size(); ++i )
	{
		if( m_members[i].unitId == unitId )
		{
			m_members[i].localOffset = *localOffset;
			return;
		}
	}

	FormationControllerMemberSlot slot;
	slot.unitId = unitId;
	slot.localOffset = *localOffset;
	m_members.push_back( slot );
}

//-----------------------------------------------------------------------------
Bool FormationController::assignGeometricSlot( Int slotIndex, Int livingCount, UnsignedByte layout,
																						 Coord2D *offsetOut )
{
	if( offsetOut == NULL || livingCount <= 0 || slotIndex < 0 || slotIndex >= livingCount )
		return FALSE;

	AI_airborneFormationOffset( layout, slotIndex, livingCount, AI_airborneFormationSpacing(), offsetOut );
	return TRUE;
}

//-----------------------------------------------------------------------------
void FormationController::setDestination( const Coord3D *dest )
{
	if( dest == NULL )
	{
		m_hasDestination = FALSE;
		return;
	}
	m_destination = *dest;
	m_hasDestination = TRUE;
}

//-----------------------------------------------------------------------------
void FormationController::setGroupSpeedNominals( Real minSpeed, Real maxSpeed )
{
	if( minSpeed > 0.0f )
		m_groupMinSpeed = minSpeed;
	if( maxSpeed > minSpeed )
		m_groupMaxSpeed = maxSpeed;
}

//-----------------------------------------------------------------------------
void FormationController::requestMove( const Coord3D *dest )
{
	if( dest == NULL )
		return;
	setDestination( dest );
	m_state = FORMATION_STATE_RENDEZVOUS;
	m_rendezvousElapsed = 0.0f;
	m_allReadyDuration = 0.0f;
	m_regroupErrorDuration = 0.0f;
	m_detachedFromPack.clear();
	// Preserve reference pose, velocity, and orbit phase — no snap reset.
}

//-----------------------------------------------------------------------------
void FormationController::setMemberPose( ObjectID unitId, const FormationMemberPose *pose )
{
	if( pose == NULL )
		return;
	m_memberPoses[(Int)unitId] = *pose;
}

//-----------------------------------------------------------------------------
void FormationController::clearMemberPoses( void )
{
	m_memberPoses.clear();
}

//-----------------------------------------------------------------------------
void FormationController::setMemberLimits( ObjectID unitId, const FormationAircraftLimits *limits )
{
	if( limits == NULL )
		return;
	m_memberLimits[(Int)unitId] = *limits;
}

//-----------------------------------------------------------------------------
void FormationController::setNoneWorldOffset( ObjectID unitId, const Coord2D *worldOffset )
{
	if( worldOffset == NULL )
		return;
	m_noneWorldOffsets[(Int)unitId] = *worldOffset;
}

//-----------------------------------------------------------------------------
Real FormationController::computeGroupCruiseSpeed( void ) const
{
	Real slowestMax = m_groupMaxSpeed;
	Real highestMin = m_groupMinSpeed;
	for( size_t i = 0; i < m_members.size(); ++i )
	{
		std::unordered_map<Int, FormationAircraftLimits>::const_iterator lim =
				m_memberLimits.find( (Int)m_members[i].unitId );
		if( lim == m_memberLimits.end() )
			continue;
		slowestMax = MIN( slowestMax, lim->second.maxSpeed );
		highestMin = MAX( highestMin, lim->second.minSpeed );
	}
	Real cruise = slowestMax * FORMATION_CRUISE_SPEED_RATIO;
	if( m_packIsFixedWing )
		cruise = MAX( cruise, highestMin );
	return cruise;
}

//-----------------------------------------------------------------------------
Real FormationController::computeHoldingSpeed( void ) const
{
	const Real cruise = computeGroupCruiseSpeed();
	Real hold = cruise * FORMATION_RENDEZVOUS_SPEED_RATIO;
	if( m_packIsFixedWing )
		hold = MAX( hold, m_groupMinSpeed );
	else
		hold = 0.0f;
	return hold;
}

//-----------------------------------------------------------------------------
Real FormationController::distanceToDestination( void ) const
{
	if( !m_hasDestination )
		return 1.0e30f;
	return formationDistance2D( &m_reference.position, &m_destination );
}

//-----------------------------------------------------------------------------
Real FormationController::headingTowardDestination( void ) const
{
	if( !m_hasDestination )
		return m_reference.heading;
	return formationHeadingToward( &m_reference.position, &m_destination );
}

//-----------------------------------------------------------------------------
Bool FormationController::areAllParticipatingMembersReady( void ) const
{
	if( m_members.empty() )
		return FALSE;

	Int participating = 0;
	for( size_t i = 0; i < m_members.size(); ++i )
	{
		const ObjectID unitId = m_members[i].unitId;
		std::unordered_map<Int, Bool>::const_iterator detached = m_detachedFromPack.find( (Int)unitId );
		if( detached != m_detachedFromPack.end() && detached->second )
			continue;

		std::unordered_map<Int, FormationMemberPose>::const_iterator poseIt =
				m_memberPoses.find( (Int)unitId );
		if( poseIt == m_memberPoses.end() )
			return FALSE;

		FormationSlotTarget slot;
		if( !const_cast<FormationController *>( this )->getSlotTargetForObject( unitId, &slot ) )
			return FALSE;

		const FormationReadinessTolerances &tol =
				( m_allReadyDuration > 0.0f ) ? m_readyExitTolerances : m_readyTolerances;
		if( !Formation_memberReadyAtSlot( &poseIt->second, &slot, &tol ) )
			return FALSE;
		++participating;
	}
	return participating > 0;
}

//-----------------------------------------------------------------------------
Bool FormationController::computeMaxFormationError( void )
{
	m_maxFormationError = 0.0f;
	for( size_t i = 0; i < m_members.size(); ++i )
	{
		const ObjectID unitId = m_members[i].unitId;
		std::unordered_map<Int, Bool>::const_iterator detached = m_detachedFromPack.find( (Int)unitId );
		if( detached != m_detachedFromPack.end() && detached->second )
			continue;

		std::unordered_map<Int, FormationMemberPose>::const_iterator poseIt = m_memberPoses.find( (Int)unitId );
		if( poseIt == m_memberPoses.end() )
			continue;

		FormationSlotTarget slot;
		if( !getSlotTargetForObject( unitId, &slot ) )
			continue;

		const Real dx = slot.position.x - poseIt->second.position.x;
		const Real dy = slot.position.y - poseIt->second.position.y;
		const Real err = sqrt( dx * dx + dy * dy );
		m_maxFormationError = MAX( m_maxFormationError, err );
	}
	return m_maxFormationError > FORMATION_MATH_EPSILON;
}

//-----------------------------------------------------------------------------
void FormationController::evaluateReadinessAndTimers( Real dt )
{
	if( areAllParticipatingMembersReady() )
		m_allReadyDuration += dt;
	else
		m_allReadyDuration = 0.0f;
}

//-----------------------------------------------------------------------------
void FormationController::applyRendezvousTimeoutPolicy( void )
{
	if( m_rendezvousElapsed < FORMATION_RENDEZVOUS_TIMEOUT )
		return;

	Bool anyReady = FALSE;
	for( size_t i = 0; i < m_members.size(); ++i )
	{
		const ObjectID unitId = m_members[i].unitId;
		std::unordered_map<Int, FormationMemberPose>::const_iterator poseIt =
				m_memberPoses.find( (Int)unitId );
		if( poseIt == m_memberPoses.end() )
		{
			m_detachedFromPack[(Int)unitId] = TRUE;
			continue;
		}
		FormationSlotTarget slot;
		if( !getSlotTargetForObject( unitId, &slot ) )
		{
			m_detachedFromPack[(Int)unitId] = TRUE;
			continue;
		}
		if( Formation_memberReadyAtSlot( &poseIt->second, &slot, &m_readyTolerances ) )
			anyReady = TRUE;
		else
			m_detachedFromPack[(Int)unitId] = TRUE;
	}

	if( anyReady )
		m_state = FORMATION_STATE_DEPARTURE;
}

//-----------------------------------------------------------------------------
void FormationController::advanceReferenceForState( Real dt )
{
	const Real cruiseSpeed = computeGroupCruiseSpeed();
	const Real holdingSpeed = computeHoldingSpeed();
	const Real loiterSpeed = MAX( m_groupMinSpeed, m_groupMaxSpeed * FORMATION_LOITER_SPEED_RATIO );

	switch( m_state )
	{
		case FORMATION_STATE_IDLE:
		{
			if( m_packIsFixedWing )
			{
				const Real speed =
						( m_reference.currentSpeed > FORMATION_MATH_EPSILON ) ? m_reference.currentSpeed : loiterSpeed;
				m_reference.currentSpeed = speed;
				m_reference.targetSpeed = speed;
				if( m_orbit.active && speed > FORMATION_MATH_EPSILON )
					Formation_advanceOrbitReference( &m_orbit, &m_reference, speed, dt );
				else
					formationSetReferenceStraightVelocity( &m_reference );
			}
			else
			{
				m_reference.currentSpeed = 0.0f;
				m_reference.targetSpeed = 0.0f;
				m_reference.angularVelocity = 0.0f;
				m_reference.velocity.x = 0.0f;
				m_reference.velocity.y = 0.0f;
				m_reference.velocity.z = 0.0f;
			}
			break;
		}

		case FORMATION_STATE_RENDEZVOUS:
		{
			m_rendezvousElapsed += dt;
			if( m_packIsFixedWing )
			{
				m_reference.targetSpeed = holdingSpeed;
				m_reference.currentSpeed = formationRampToward( m_reference.currentSpeed, holdingSpeed,
																														FORMATION_REF_ACCEL, dt );
				if( m_orbit.active && m_reference.currentSpeed > FORMATION_MATH_EPSILON )
					Formation_advanceOrbitReference( &m_orbit, &m_reference, m_reference.currentSpeed, dt );
				else
					formationSetReferenceStraightVelocity( &m_reference );
			}
			else
			{
				m_reference.targetSpeed = 0.0f;
				m_reference.currentSpeed = formationRampToward( m_reference.currentSpeed, 0.0f, FORMATION_REF_ACCEL, dt );
				m_reference.angularVelocity = 0.0f;
				m_reference.velocity.x = 0.0f;
				m_reference.velocity.y = 0.0f;
				m_reference.velocity.z = 0.0f;
			}
			applyRendezvousTimeoutPolicy();
			break;
		}

		case FORMATION_STATE_DEPARTURE:
		{
			m_reference.targetSpeed = cruiseSpeed;
			m_reference.currentSpeed =
					formationRampToward( m_reference.currentSpeed, cruiseSpeed, FORMATION_REF_ACCEL, dt );

			if( m_hasDestination )
			{
				const Real travelHeading = headingTowardDestination();
				if( m_packIsFixedWing && m_orbit.active )
				{
					// Continuous exit: blend heading while still advancing orbit until aligned.
					m_reference.heading =
							formationTurnToward( m_reference.heading, travelHeading, FORMATION_REF_TURN_RATE, dt );
					const Real headingErr = fabs( normalizeAngle( travelHeading - m_reference.heading ) );
					if( m_reference.currentSpeed > FORMATION_MATH_EPSILON )
						Formation_advanceOrbitReference( &m_orbit, &m_reference, m_reference.currentSpeed, dt );
					if( headingErr <= FORMATION_DEPARTURE_HEADING_TOL
							&& m_reference.currentSpeed >= cruiseSpeed * 0.85f )
					{
						m_orbit.active = FALSE;
						m_reference.heading = travelHeading;
						formationSetReferenceStraightVelocity( &m_reference );
					}
				}
				else
				{
					m_reference.heading =
							formationTurnToward( m_reference.heading, travelHeading, FORMATION_REF_TURN_RATE, dt );
					formationSetReferenceStraightVelocity( &m_reference );
				}
			}
			break;
		}

		case FORMATION_STATE_CRUISE:
		{
			m_reference.targetSpeed = cruiseSpeed;
			m_reference.currentSpeed = cruiseSpeed;
			if( m_hasDestination )
			{
				const Real travelHeading = headingTowardDestination();
				m_reference.heading = travelHeading;
				formationSetReferenceStraightVelocity( &m_reference );
				m_reference.position.x += m_reference.velocity.x * dt;
				m_reference.position.y += m_reference.velocity.y * dt;
			}
			m_orbit.active = FALSE;
			break;
		}

		case FORMATION_STATE_REGROUP:
		{
			const Real regroupSpeed = m_packIsFixedWing ? holdingSpeed : 0.0f;
			m_reference.targetSpeed = regroupSpeed;
			m_reference.currentSpeed =
					formationRampToward( m_reference.currentSpeed, regroupSpeed, FORMATION_REF_ACCEL, dt );
			if( m_packIsFixedWing && m_orbit.active && m_reference.currentSpeed > FORMATION_MATH_EPSILON )
				Formation_advanceOrbitReference( &m_orbit, &m_reference, m_reference.currentSpeed, dt );
			else
				formationSetReferenceStraightVelocity( &m_reference );
			break;
		}

		case FORMATION_STATE_ARRIVAL:
		{
			if( m_packIsFixedWing )
			{
				if( !m_orbit.active )
				{
					m_orbit.active = TRUE;
					m_orbit.center = m_destination;
					m_orbit.phase = normalizeAngle( formationHeadingToward( &m_orbit.center, &m_reference.position ) );
					if( m_orbit.radius <= FORMATION_MATH_EPSILON )
						m_orbit.radius = 150.0f;
				}
				const Real speed = formationRampToward( m_reference.currentSpeed, loiterSpeed, FORMATION_REF_ACCEL, dt );
				m_reference.currentSpeed = speed;
				m_reference.targetSpeed = loiterSpeed;
				Formation_advanceOrbitReference( &m_orbit, &m_reference, speed, dt );
			}
			else
			{
				m_reference.position = m_destination;
				m_reference.currentSpeed = 0.0f;
				m_reference.targetSpeed = 0.0f;
				m_reference.angularVelocity = 0.0f;
				m_reference.velocity.x = 0.0f;
				m_reference.velocity.y = 0.0f;
				m_reference.velocity.z = 0.0f;
			}
			break;
		}

		default:
			break;
	}
}

//-----------------------------------------------------------------------------
void FormationController::update( Real dt )
{
	if( dt <= 0.0f )
		return;

	if( m_regroupCooldownRemaining > 0.0f )
		m_regroupCooldownRemaining = MAX( 0.0f, m_regroupCooldownRemaining - dt );

	const Real distDest = distanceToDestination();
	const Real cruiseSpeed = computeGroupCruiseSpeed();
	const Real loiterSpeed = MAX( m_groupMinSpeed, m_groupMaxSpeed * FORMATION_LOITER_SPEED_RATIO );

	advanceReferenceForState( dt );
	publishSlotTargets();

	computeMaxFormationError();
	evaluateReadinessAndTimers( dt );

	// State transitions (after reference advance + published slots).
	switch( m_state )
	{
		case FORMATION_STATE_RENDEZVOUS:
			if( m_allReadyDuration >= FORMATION_READY_DURATION )
				m_state = FORMATION_STATE_DEPARTURE;
			break;

		case FORMATION_STATE_DEPARTURE:
		{
			const Real headingErr =
					m_hasDestination
							? fabs( normalizeAngle( headingTowardDestination() - m_reference.heading ) )
							: 0.0f;
			const Bool aligned = headingErr <= FORMATION_DEPARTURE_HEADING_TOL;
			const Bool nearCruise = m_reference.currentSpeed >= cruiseSpeed * 0.9f;
			if( aligned && nearCruise )
			{
				if( m_hasDestination && distDest <= FORMATION_ARRIVAL_DISTANCE )
					m_state = FORMATION_STATE_ARRIVAL;
				else
					m_state = FORMATION_STATE_CRUISE;
			}
			break;
		}

		case FORMATION_STATE_CRUISE:
			if( m_hasDestination && distDest <= FORMATION_ARRIVAL_DISTANCE )
			{
				m_state = FORMATION_STATE_ARRIVAL;
				break;
			}
			if( m_regroupCooldownRemaining <= 0.0f )
			{
				if( m_maxFormationError > FORMATION_REGROUP_ENTER_DISTANCE )
					m_regroupErrorDuration += dt;
				else if( m_maxFormationError < FORMATION_REGROUP_EXIT_DISTANCE )
					m_regroupErrorDuration = 0.0f;

				if( m_regroupErrorDuration >= FORMATION_REGROUP_ENTER_DURATION )
				{
					m_state = FORMATION_STATE_REGROUP;
					m_regroupErrorDuration = 0.0f;
				}
			}
			break;

		case FORMATION_STATE_REGROUP:
			if( m_allReadyDuration >= FORMATION_READY_DURATION )
			{
				m_state = FORMATION_STATE_DEPARTURE;
				m_regroupCooldownRemaining = FORMATION_REGROUP_COOLDOWN;
			}
			break;

		case FORMATION_STATE_ARRIVAL:
			if( !m_packIsFixedWing && m_reference.currentSpeed <= FORMATION_MATH_EPSILON )
				m_state = FORMATION_STATE_IDLE;
			else if( m_packIsFixedWing && m_orbit.active && m_reference.currentSpeed >= loiterSpeed * 0.95f )
				m_state = FORMATION_STATE_IDLE;
			break;

		default:
			break;
	}

	// Safety: never cruise-speed in Rendezvous (assembled hold before readiness).
	if( m_state == FORMATION_STATE_RENDEZVOUS )
	{
		const Real holdCap = computeHoldingSpeed();
		if( m_packIsFixedWing )
			m_reference.currentSpeed = MIN( m_reference.currentSpeed, holdCap + FORMATION_MATH_EPSILON );
		else if( m_reference.currentSpeed > FORMATION_MATH_EPSILON )
			m_reference.currentSpeed = 0.0f;
	}
}

//-----------------------------------------------------------------------------
void FormationController::publishSlotTargets( void )
{
	m_publishedSlots.clear();

	for( size_t i = 0; i < m_members.size(); ++i )
	{
		const FormationControllerMemberSlot &member = m_members[i];
		FormationSlotTarget target;
		memset( &target, 0, sizeof( target ) );

		std::unordered_map<Int, Coord2D>::const_iterator noneOffset =
				m_noneWorldOffsets.find( (Int)member.unitId );
		const Bool useNoneLayout =
				( m_layout == 8 ) && ( noneOffset != m_noneWorldOffsets.end() );

		if( useNoneLayout )
		{
			target.position.x = m_reference.position.x + noneOffset->second.x;
			target.position.y = m_reference.position.y + noneOffset->second.y;
			target.position.z = m_reference.position.z;
			target.velocity = m_reference.velocity;
			target.speed = m_reference.currentSpeed;
			target.heading = m_reference.heading;
		}
		else
		{
			Formation_slotWorldPosition( &m_reference, &member.localOffset, &target.position );
			Formation_slotWorldVelocity( &m_reference, &member.localOffset, &target.velocity );
			target.speed = sqrt( target.velocity.x * target.velocity.x + target.velocity.y * target.velocity.y );
			target.heading = ( target.speed > FORMATION_MATH_EPSILON )
					? ATan2( target.velocity.y, target.velocity.x )
					: m_reference.heading;
		}
		m_publishedSlots[(Int)member.unitId] = target;
	}
}

//-----------------------------------------------------------------------------
Bool FormationController::getSlotTargetForObject( ObjectID unitId, FormationSlotTarget *targetOut ) const
{
	if( targetOut == NULL )
		return FALSE;

	std::unordered_map<Int, FormationSlotTarget>::const_iterator found = m_publishedSlots.find( (Int)unitId );
	if( found == m_publishedSlots.end() )
		return FALSE;

	*targetOut = found->second;
	return TRUE;
}

//=============================================================================
// FormationControllerRegistry
//=============================================================================

//-----------------------------------------------------------------------------
FormationControllerRegistry *FormationControllerRegistry::getInstance( void )
{
	static FormationControllerRegistry instance;
	return &instance;
}

//-----------------------------------------------------------------------------
FormationController *FormationControllerRegistry::get( FormationID id )
{
	if( id == NO_FORMATION_ID )
		return NULL;

	std::unordered_map<Int, FormationController>::iterator found = m_controllers.find( (Int)id );
	if( found == m_controllers.end() )
		return NULL;
	return &found->second;
}

//-----------------------------------------------------------------------------
FormationController *FormationControllerRegistry::getOrCreate( FormationID id )
{
	if( id == NO_FORMATION_ID )
		return NULL;

	std::unordered_map<Int, FormationController>::iterator found = m_controllers.find( (Int)id );
	if( found == m_controllers.end() )
	{
		FormationController created( id );
		m_controllers[(Int)id] = created;
		found = m_controllers.find( (Int)id );
	}
	return &found->second;
}

//-----------------------------------------------------------------------------
void FormationControllerRegistry::destroy( FormationID id )
{
	if( id == NO_FORMATION_ID )
		return;
	m_controllers.erase( (Int)id );
}

//-----------------------------------------------------------------------------
void FormationControllerRegistry::forEach( FormationControllerForEachFn fn, void *userData )
{
	if( fn == NULL )
		return;

	for( std::unordered_map<Int, FormationController>::iterator it = m_controllers.begin(); it != m_controllers.end();
			++it )
		fn( &it->second, userData );
}

//-----------------------------------------------------------------------------
static void formation_registrySnapshotMemberPose( FormationController &ctrl, Object *obj )
{
	if( obj == NULL || obj->isEffectivelyDead() )
		return;

	FormationMemberPose pose;
	memset( &pose, 0, sizeof( pose ) );
	const Coord3D *pos = obj->getPosition();
	if( pos != NULL )
		pose.position = *pos;
	pose.heading = obj->getOrientation();

	const PhysicsBehavior *phys = obj->getPhysics();
	if( phys != NULL )
	{
		const Coord3D *vel = phys->getVelocity();
		if( vel != NULL )
		{
			pose.velocity = *vel;
			pose.speed = sqrt( vel->x * vel->x + vel->y * vel->y );
		}
	}

	AIUpdateInterface *ai = obj->getAIUpdateInterface();
	const Locomotor *loco = ai != NULL ? ai->getCurLocomotor() : NULL;
	if( loco != NULL )
	{
		pose.helicopterHover = loco->isHelicopter( obj ) ? TRUE : FALSE;

		FormationAircraftLimits limits;
		memset( &limits, 0, sizeof( limits ) );
		const BodyDamageType damage = obj->getBodyModule()->getDamageState();
		limits.minSpeed = loco->getMinSpeed();
		limits.maxSpeed = loco->getMaxSpeedForCondition( damage );
		const Real minRadius = loco->calcMinTurnRadius( damage, NULL );
		if( minRadius > FORMATION_MATH_EPSILON && pose.speed > FORMATION_MATH_EPSILON )
			limits.maxTurnRate = pose.speed / minRadius;
		else
			limits.maxTurnRate = 1.0f;
		ctrl.setMemberLimits( obj->getID(), &limits );
	}

	ctrl.setMemberPose( obj->getID(), &pose );
}

//-----------------------------------------------------------------------------
void FormationControllerRegistry::updateAll( Real dt )
{
	for( std::unordered_map<Int, FormationController>::iterator it = m_controllers.begin(); it != m_controllers.end();
			++it )
	{
		FormationController &ctrl = it->second;
		const FormationID packId = ctrl.getFormationID();
		for( Object *obj = TheGameLogic->getFirstObject(); obj != NULL; obj = obj->getNextObject() )
		{
			if( obj->getFormationID() != packId )
				continue;
			if( obj->isEffectivelyDead() )
				continue;
			formation_registrySnapshotMemberPose( ctrl, obj );
		}
		ctrl.update( dt );
	}
}