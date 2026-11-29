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
#include "Common/Debug.h"
#include "Common/GlobalData.h"
#include "Common/INI.h"
#include "Common/PlayerTemplate.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/Player.h"
#include "GameLogic/AI.h"
#include "GameLogic/AIModMap.h"

static const Int MAX_ARTILLERY_AUTOFILL = 4;

class AIModMapSideOverride
{
public:
	AsciiString m_side;
	AsciiString m_spotter;
	AsciiString m_baseDefenseStructure1;
	std::vector<AsciiString> m_artillery;
	std::map<AsciiString, AsciiString> m_aliases;
};

static std::map<AsciiString, AIModMapSideOverride> s_sideOverrides;
static std::map<AsciiString, std::set<AsciiString>> s_armySidesByPlayerSide;
static Bool s_iniLoaded = FALSE;

//-------------------------------------------------------------------------------------------------
static AIModMapSideOverride &sideOverrideFor( const AsciiString &side )
{
	return s_sideOverrides[ side ];
}

//-------------------------------------------------------------------------------------------------
static void parseAlias( INI *ini, void *instance, void * /*store*/, const void * /*userData*/ )
{
	AIModMapSideOverride *side = (AIModMapSideOverride *)instance;
	const char *fromToken = ini->getNextToken();
	if (fromToken == NULL)
		return;
	AsciiString from = fromToken;
	const char *next = ini->getNextTokenOrNull();
	AsciiString to;
	if (next != NULL && strcmp( next, "=" ) == 0)
	{
		const char *toToken = ini->getNextToken();
		if (toToken == NULL)
			return;
		to = toToken;
	}
	else if (next != NULL)
		to = next;
	else
		return;
	side->m_aliases[ from ] = to;
}

//-------------------------------------------------------------------------------------------------
static void parseSideBlock( INI *ini, void * /*instance*/, void * /*store*/, const void * /*userData*/ )
{
	const char *sideToken = ini->getNextToken();
	if (sideToken == NULL)
		return;
	AIModMapSideOverride &side = sideOverrideFor( AsciiString( sideToken ) );
	side.m_side = sideToken;
	static const FieldParse sideFieldParse[] =
	{
		{ "Alias",									parseAlias,									NULL, 0 },
		{ "Artillery",							INI::parseAsciiStringVector,	NULL, offsetof( AIModMapSideOverride, m_artillery ) },
		{ "Spotter",								INI::parseAsciiString,				NULL, offsetof( AIModMapSideOverride, m_spotter ) },
		{ "BaseDefenseStructure1",	INI::parseAsciiString,				NULL, offsetof( AIModMapSideOverride, m_baseDefenseStructure1 ) },
		{ NULL,											NULL,												NULL, 0 }
	};
	ini->initFromINI( &side, sideFieldParse );
}

//-------------------------------------------------------------------------------------------------
void AIModMap::reset()
{
	s_sideOverrides.clear();
	s_armySidesByPlayerSide.clear();
	s_iniLoaded = FALSE;
}

//-------------------------------------------------------------------------------------------------
void AIModMap::parseIni( INI *ini )
{
	s_iniLoaded = TRUE;
	static const FieldParse topFieldParse[] =
	{
		{ "Side",									parseSideBlock,	NULL, 0 },
		{ NULL,										NULL,						NULL, 0 }
	};
	static Int ignored;
	ini->initFromINI( &ignored, topFieldParse );
}

//-------------------------------------------------------------------------------------------------
static AISideInfo *findOrCreateSideInfo( const AsciiString &sideKey )
{
	if (TheAI == NULL)
		return NULL;

	TAiData *data = const_cast<TAiData *>( TheAI->getAiData() );
	if (data == NULL)
		return NULL;

	for (AISideInfo *info = data->m_sideInfo; info != NULL; info = info->m_next)
	{
		if (info->m_side == sideKey)
			return info;
	}

	AISideInfo *info = newInstance( AISideInfo );
	info->m_side = sideKey;
	data->addSideInfo( info );
	return info;
}

//-------------------------------------------------------------------------------------------------
static Bool templateInArmySides( const ThingTemplate *tmpl, const std::set<AsciiString> &armySides, Int modIndex )
{
	if ( tmpl->getModIndex() != modIndex )
		return FALSE;
	return armySides.find( tmpl->getDefaultOwningSide() ) != armySides.end();
}

//-------------------------------------------------------------------------------------------------
static void addArmySideFromTemplateName( std::set<AsciiString> &armySides, const AsciiString &templateName )
{
	if ( templateName.isEmpty() )
		return;
	const ThingTemplate *tmpl = TheThingFactory->findTemplate( templateName, FALSE );
	if ( tmpl == NULL )
		return;
	const AsciiString &owning = tmpl->getDefaultOwningSide();
	if ( !owning.isEmpty() )
		armySides.insert( owning );
}

//-------------------------------------------------------------------------------------------------
static void addArmySidesFromSideInfo( std::set<AsciiString> &armySides, const AISideInfo *info )
{
	if ( info == NULL )
		return;
	for ( std::vector<AsciiString>::const_iterator it = info->m_artillery.begin();
	      it != info->m_artillery.end(); ++it )
		addArmySideFromTemplateName( armySides, *it );
	addArmySideFromTemplateName( armySides, info->m_spotter );
	addArmySideFromTemplateName( armySides, info->m_baseDefenseStructure1 );
}

//-------------------------------------------------------------------------------------------------
static void accumulateArmySidesForPlayerTemplate( const PlayerTemplate *pt )
{
	const AsciiString &side = pt->getSide();
	std::set<AsciiString> &armySides = s_armySidesByPlayerSide[ side ];
	armySides.insert( side );

	const AsciiString &startingBuilding = pt->getStartingBuilding();
	if ( !startingBuilding.isEmpty() )
		addArmySideFromTemplateName( armySides, startingBuilding );

	const Int modIndex = pt->getModIndex();
	const TAiData *data = TheAI != NULL ? TheAI->getAiData() : NULL;
	if ( data != NULL )
	{
		const AISideInfo *info = data->findSideInfo( side, modIndex );
		addArmySidesFromSideInfo( armySides, info );
	}
}

//-------------------------------------------------------------------------------------------------
static void populateArmySideCache()
{
	s_armySidesByPlayerSide.clear();
	const Int templateCount = ThePlayerTemplateStore->getPlayerTemplateCount();
	for ( Int i = 0; i < templateCount; ++i )
	{
		const PlayerTemplate *pt = ThePlayerTemplateStore->getNthPlayerTemplate( i );
		if ( pt == NULL || !pt->isPlayableSide() )
			continue;
		accumulateArmySidesForPlayerTemplate( pt );
	}
}

//-------------------------------------------------------------------------------------------------
static Bool artilleryCandidate( const ThingTemplate *tmpl )
{
	if (tmpl->isKindOf( KINDOF_STRUCTURE ) && !tmpl->isKindOf( KINDOF_VEHICLE ))
		return FALSE;
	if (!tmpl->acquiresBeyondVision())
		return FALSE;
	if (!tmpl->isBuildableItem())
		return FALSE;
	if (!tmpl->getBuildVariations().empty())
		return FALSE;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
static void autoFillArtillery( AISideInfo *info, const std::set<AsciiString> &armySides, Int modIndex )
{
	if (!info->m_artillery.empty())
		return;

	for (const ThingTemplate *t = TheThingFactory->firstTemplate(); t != NULL;
	     t = t->friend_getNextTemplate())
	{
		if (!templateInArmySides( t, armySides, modIndex ))
			continue;
		if (!artilleryCandidate( t ))
			continue;
		info->m_artillery.push_back( t->getName() );
		if ((Int)info->m_artillery.size() >= MAX_ARTILLERY_AUTOFILL)
			break;
	}
}

//-------------------------------------------------------------------------------------------------
static void autoFillBaseDefense( AISideInfo *info, const std::set<AsciiString> &armySides, Int modIndex )
{
	if (!info->m_baseDefenseStructure1.isEmpty())
		return;

	for (const ThingTemplate *t = TheThingFactory->firstTemplate(); t != NULL;
	     t = t->friend_getNextTemplate())
	{
		if (!templateInArmySides( t, armySides, modIndex ))
			continue;
		if (!t->isKindOf( KINDOF_FS_BASE_DEFENSE ))
			continue;
		if (!t->isBuildableItem())
			continue;
		if (!t->getBuildVariations().empty())
			continue;
		info->m_baseDefenseStructure1 = t->getName();
		break;
	}
}

//-------------------------------------------------------------------------------------------------
static void applyIniOverrides( AISideInfo *info, const AIModMapSideOverride *ov, Int &iniRoles )
{
	if (ov == NULL)
		return;

	if (!ov->m_artillery.empty())
	{
		info->m_artillery = ov->m_artillery;
		++iniRoles;
	}
	if (!ov->m_spotter.isEmpty())
	{
		info->m_spotter = ov->m_spotter;
		++iniRoles;
	}
	if (!ov->m_baseDefenseStructure1.isEmpty())
	{
		info->m_baseDefenseStructure1 = ov->m_baseDefenseStructure1;
		++iniRoles;
	}
}

//-------------------------------------------------------------------------------------------------
Bool AIModMap::isNativeSideForPlayerSide( const AsciiString &playerSide, const AsciiString &objectSide )
{
	if ( !TheGlobalData->modReplacesRetail() )
		return FALSE;
	std::map<AsciiString, std::set<AsciiString>>::const_iterator it =
		s_armySidesByPlayerSide.find( playerSide );
	if ( it == s_armySidesByPlayerSide.end() )
		return FALSE;
	return it->second.find( objectSide ) != it->second.end();
}

//-------------------------------------------------------------------------------------------------
Bool AIModMap::isNativeSide( const Player *player, const AsciiString &objectSide )
{
	if ( player == NULL )
		return FALSE;
	return isNativeSideForPlayerSide( player->getSide(), objectSide );
}

//-------------------------------------------------------------------------------------------------
void AIModMap::bootstrap()
{
	if (!TheGlobalData->modReplacesRetail())
		return;
	if (TheAI == NULL || ThePlayerTemplateStore == NULL || TheThingFactory == NULL)
		return;

	populateArmySideCache();

	Int sidesFilled = 0;
	Int autoRoles = 0;
	Int iniRoles = 0;
	std::set<AsciiString> seenSideKeys;

	const Int templateCount = ThePlayerTemplateStore->getPlayerTemplateCount();
	for (Int i = 0; i < templateCount; ++i)
	{
		const PlayerTemplate *pt = ThePlayerTemplateStore->getNthPlayerTemplate( i );
		if (pt == NULL || !pt->isPlayableSide())
			continue;

		const AsciiString &side = pt->getSide();
		const Int modIndex = pt->getModIndex();
		const AsciiString sideKey = AI::modSideKey( side, modIndex );
		if (seenSideKeys.find( sideKey ) != seenSideKeys.end())
			continue;
		seenSideKeys.insert( sideKey );

		AISideInfo *info = findOrCreateSideInfo( sideKey );
		if (info == NULL)
			continue;

		const Bool hadArtillery = !info->m_artillery.empty();
		const Bool hadBaseDefense = !info->m_baseDefenseStructure1.isEmpty();

		std::set<AsciiString> armySidesFallback;
		armySidesFallback.insert( side );
		std::map<AsciiString, std::set<AsciiString>>::const_iterator armyIt =
			s_armySidesByPlayerSide.find( side );
		const std::set<AsciiString> &armySides =
			armyIt != s_armySidesByPlayerSide.end() ? armyIt->second : armySidesFallback;

		autoFillArtillery( info, armySides, modIndex );
		autoFillBaseDefense( info, armySides, modIndex );
		// Spotter stays empty unless the mod's AIData or AIModMap.ini sets it.

		if (!hadArtillery && !info->m_artillery.empty())
			++autoRoles;
		if (!hadBaseDefense && !info->m_baseDefenseStructure1.isEmpty())
			++autoRoles;

		std::map<AsciiString, AIModMapSideOverride>::const_iterator ovIt = s_sideOverrides.find( side );
		applyIniOverrides( info, ovIt != s_sideOverrides.end() ? &ovIt->second : NULL, iniRoles );
		++sidesFilled;
	}

	DEBUG_LOG(( "AIModMap bootstrap: %d sides, %d roles auto-filled, %d roles from INI%s\n",
		sidesFilled, autoRoles, iniRoles, s_iniLoaded ? "" : " (no AIModMap.ini)" ));
}

//-------------------------------------------------------------------------------------------------
const ThingTemplate *AIModMap::resolveTemplateForSide( const AsciiString &side, const ThingTemplate *thing )
{
	if (thing == NULL || !TheGlobalData->modReplacesRetail())
		return thing;

	std::map<AsciiString, AIModMapSideOverride>::const_iterator ovIt = s_sideOverrides.find( side );
	if (ovIt == s_sideOverrides.end())
		return thing;

	std::map<AsciiString, AsciiString>::const_iterator alIt = ovIt->second.m_aliases.find( thing->getName() );
	if (alIt == ovIt->second.m_aliases.end())
		return thing;

	const ThingTemplate *mapped = TheThingFactory->findTemplate( alIt->second, FALSE );
	return mapped != NULL ? mapped : thing;
}

//-------------------------------------------------------------------------------------------------
const ThingTemplate *AIModMap::resolveTemplate( const Player *player, const ThingTemplate *thing )
{
	if (thing == NULL)
		return thing;
	if (player == NULL || !TheGlobalData->modReplacesRetail())
		return thing;

	return resolveTemplateForSide( player->getSide(), thing );
}

//-------------------------------------------------------------------------------------------------
void INI::parseAIModMapDefinition( INI *ini )
{
	AIModMap::parseIni( ini );
}