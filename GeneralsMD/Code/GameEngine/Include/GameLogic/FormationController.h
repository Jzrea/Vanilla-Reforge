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

#ifndef _FORMATION_CONTROLLER_H_
#define _FORMATION_CONTROLLER_H_

#include "Common/GameType.h"
#include "Lib/BaseType.h"

#include <unordered_map>
#include <vector>

enum ObjectID : Int;

/** Shared virtual formation reference (not a physical aircraft). */
struct FormationReference
{
	Coord3D position;
	Coord3D velocity;
	Real heading;
	Real angularVelocity;
	Real currentSpeed;
	Real targetSpeed;
};

/** Formation movement state (airborne virtual controller). */
enum FormationState : Int
{
	FORMATION_STATE_IDLE = 0,
	FORMATION_STATE_RENDEZVOUS,
	FORMATION_STATE_DEPARTURE,
	FORMATION_STATE_CRUISE,
	FORMATION_STATE_REGROUP,
	FORMATION_STATE_ARRIVAL,
};

/** Orbit direction for synchronized idle loiter. */
enum FormationOrbitDirection : Int
{
	FORMATION_ORBIT_CLOCKWISE = -1,
	FORMATION_ORBIT_COUNTER_CLOCKWISE = 1,
};

struct FormationOrbit
{
	Coord3D center;
	Real radius;
	Real phase;
	FormationOrbitDirection direction;
	Bool active;
};

/** Published slot target for per-unit guidance (later wire to AIUpdate). */
struct FormationSlotTarget
{
	Coord3D position;
	Coord3D velocity;
	Real heading;
	Real speed;
};

/** Member pose snapshot for readiness (object-free). */
struct FormationMemberPose
{
	Coord3D position;
	Coord3D velocity;
	Real heading;
	Real speed;
	Bool helicopterHover;
};

/** Aircraft speed limits for orbit feasibility (object-free). */
struct FormationAircraftLimits
{
	Real minSpeed;
	Real maxSpeed;
	Real maxTurnRate;
};

struct FormationAssignedSlot
{
	Coord2D localOffset;
	FormationAircraftLimits limits;
};

struct FormationAngularSpeedInterval
{
	Real minOmega;
	Real maxOmega;
	Bool valid;
};

struct FormationReadinessTolerances
{
	Real position;
	Real heading;
	Real velocity;
};

/** One published slot entry per unit in this FormationID pack. */
struct FormationControllerMemberSlot
{
	ObjectID unitId;
	Coord2D localOffset;
};

/**
 * Virtual formation controller for one FormationID (foundation; state machine wiring follows).
 * Members never advance the shared reference — only the controller tick does.
 */
class FormationController
{
public:
	FormationController( void );
	explicit FormationController( FormationID id );

	FormationID getFormationID( void ) const { return m_id; }
	FormationState getState( void ) const { return m_state; }
	void setState( FormationState state ) { m_state = state; }

	const FormationReference *getReference( void ) const { return &m_reference; }
	FormationReference *getReferenceMutable( void ) { return &m_reference; }
	const FormationOrbit *getOrbit( void ) const { return &m_orbit; }
	FormationOrbit *getOrbitMutable( void ) { return &m_orbit; }

	UnsignedByte getLayout( void ) const { return m_layout; }
	void setLayout( UnsignedByte layout ) { m_layout = layout; }

	Int getMemberCount( void ) const { return (Int)m_members.size(); }
	Bool getMemberByIndex( Int index, ObjectID *unitIdOut ) const;
	void clearMembers( void );
	void setMemberSlot( ObjectID unitId, const Coord2D *localOffset );
	Bool assignGeometricSlot( Int slotIndex, Int livingCount, UnsignedByte layout, Coord2D *offsetOut );

	void setDestination( const Coord3D *dest );
	Bool hasDestination( void ) const { return m_hasDestination; }
	const Coord3D *getDestination( void ) const { return m_hasDestination ? &m_destination : NULL; }

	/** Advance reference/slots one logic tick (state machine). */
	void update( Real dt );

	void publishSlotTargets( void );
	Bool getSlotTargetForObject( ObjectID unitId, FormationSlotTarget *targetOut ) const;

	void setPackIsFixedWing( Bool fixedWing ) { m_packIsFixedWing = fixedWing; }
	Bool getPackIsFixedWing( void ) const { return m_packIsFixedWing; }

	/** New move order: enter Rendezvous without resetting reference pose/velocity/orbit phase. */
	void requestMove( const Coord3D *dest );

	/** Object-free member pose snapshots for readiness (updated each tick before controller update). */
	void setMemberPose( ObjectID unitId, const FormationMemberPose *pose );
	void clearMemberPoses( void );
	void setMemberLimits( ObjectID unitId, const FormationAircraftLimits *limits );

	/** Helicopter None layout: stable world offsets from reference anchor (layout 8). */
	void setNoneWorldOffset( ObjectID unitId, const Coord2D *worldOffset );

	Real getAllReadyDuration( void ) const { return m_allReadyDuration; }
	Real getRendezvousElapsed( void ) const { return m_rendezvousElapsed; }
	Real getMaxFormationError( void ) const { return m_maxFormationError; }
	Real getRegroupCooldownRemaining( void ) const { return m_regroupCooldownRemaining; }

	/** Test / wiring: nominal group speed caps when member limits are absent. */
	void setGroupSpeedNominals( Real minSpeed, Real maxSpeed );

private:
	void advanceReferenceForState( Real dt );
	void evaluateReadinessAndTimers( Real dt );
	void applyRendezvousTimeoutPolicy( void );
	Real computeGroupCruiseSpeed( void ) const;
	Real computeHoldingSpeed( void ) const;
	Real distanceToDestination( void ) const;
	Real headingTowardDestination( void ) const;
	Bool areAllParticipatingMembersReady( void ) const;
	Bool computeMaxFormationError( void );

	FormationID m_id;
	FormationState m_state;
	FormationReference m_reference;
	FormationOrbit m_orbit;
	UnsignedByte m_layout;
	Coord3D m_destination;
	Bool m_hasDestination;
	Bool m_packIsFixedWing;
	Real m_allReadyDuration;
	Real m_rendezvousElapsed;
	Real m_regroupErrorDuration;
	Real m_regroupCooldownRemaining;
	Real m_maxFormationError;
	Real m_groupMinSpeed;
	Real m_groupMaxSpeed;
	FormationReadinessTolerances m_readyTolerances;
	FormationReadinessTolerances m_readyExitTolerances;
	std::vector<FormationControllerMemberSlot> m_members;
	std::unordered_map<Int, FormationSlotTarget> m_publishedSlots;
	std::unordered_map<Int, FormationMemberPose> m_memberPoses;
	std::unordered_map<Int, FormationAircraftLimits> m_memberLimits;
	std::unordered_map<Int, Coord2D> m_noneWorldOffsets;
	std::unordered_map<Int, Bool> m_detachedFromPack;
};

/** Registry keyed by FormationID; advanced once per sim tick from AI::update. */
class FormationControllerRegistry
{
public:
	static FormationControllerRegistry *getInstance( void );

	FormationController *get( FormationID id );
	FormationController *getOrCreate( FormationID id );
	void destroy( FormationID id );
	void updateAll( Real dt );

	typedef void ( *FormationControllerForEachFn )( FormationController *ctrl, void *userData );
	void forEach( FormationControllerForEachFn fn, void *userData );

private:
	FormationControllerRegistry( void ) {}
	std::unordered_map<Int, FormationController> m_controllers;
};

// ---------------------------------------------------------------------------
// Object-free math (test_gameengine links these; right-positive X, forward Y).
// ---------------------------------------------------------------------------

/** Rotate formation-local offset into world XY using reference heading. */
void Formation_rotateLocalOffset( const Coord2D *localOffset, Real heading, Coord2D *worldOffsetOut );

void Formation_slotWorldPosition( const FormationReference *reference, const Coord2D *localOffset,
																 Coord3D *positionOut );
void Formation_slotWorldVelocity( const FormationReference *reference, const Coord2D *localOffset,
																Coord3D *velocityOut );

FormationReference Formation_sampleOrbitReference( const FormationOrbit *orbit, Real speed, Real lookaheadSeconds );
void Formation_advanceOrbitReference( FormationOrbit *orbit, FormationReference *reference, Real speed, Real dt );

Real Formation_slotOrbitRadius( Real orbitRadius, FormationOrbitDirection direction, const Coord2D *localOffset );
Real Formation_slotSpeedOnOrbit( Real orbitRadius, Real referenceSpeed, FormationOrbitDirection direction,
															 const Coord2D *localOffset );

FormationAngularSpeedInterval Formation_orbitFeasibleAngularSpeed( Real orbitRadius, FormationOrbitDirection direction,
																																 const FormationAssignedSlot *slots, Int count );

Bool Formation_memberReadyAtSlot( const FormationMemberPose *member, const FormationSlotTarget *slot,
																const FormationReadinessTolerances *tolerances );

/** Bounded horizon intercept time estimate (seconds); 0 if already at slot. */
Real Formation_predictInterceptHorizon( const FormationMemberPose *member, const FormationSlotTarget *slot,
																			Real minHorizon, Real maxHorizon );

FormationReference Formation_predictReferenceStraight( const FormationReference *reference, Real horizonSeconds );
FormationSlotTarget Formation_predictSlotStraight( const FormationReference *reference, const Coord2D *localOffset,
																									 Real horizonSeconds );
FormationSlotTarget Formation_predictSlotOnOrbit( const FormationOrbit *orbit, Real speed, const Coord2D *localOffset,
																								 Real horizonSeconds );

Coord3D Formation_guidanceDesiredVelocity( const Coord3D *currentPos, const FormationSlotTarget *slot, Real positionGain );

#endif // _FORMATION_CONTROLLER_H_