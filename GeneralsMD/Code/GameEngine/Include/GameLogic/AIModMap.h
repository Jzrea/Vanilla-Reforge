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

class INI;
class Player;
class ThingTemplate;
class AsciiString;

/** Optional overrides and script-template aliases when a mod replaces retail under -mod. */
class AIModMap
{
public:
	static void reset();
	static void parseIni( INI *ini );
	static void bootstrap();
	static const ThingTemplate *resolveTemplate( const Player *player, const ThingTemplate *thing );
	/** Same alias hop as resolveTemplate; side argument avoids full Player setup in unit tests. */
	static const ThingTemplate *resolveTemplateForSide( const AsciiString &side, const ThingTemplate *thing );
	/** Under modReplacesRetail(), true when objectSide is in the cached army-side set for the player. */
	static Bool isNativeSide( const Player *player, const AsciiString &objectSide );
	/** Cache lookup by player template side string (resolveTemplate key); no Player required. */
	static Bool isNativeSideForPlayerSide( const AsciiString &playerSide, const AsciiString &objectSide );
};