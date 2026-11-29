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

// FILE: CrashReporting.h //////////////////////////////////////////////////////
// Desc:   Windows crash filters (VEH, vectored-continue, UEF, abort) installed
//         from WinMain; re-asserted after D3D device work in GameEngineDevice.

#pragma once

#ifndef __CRASHREPORTING_H_
#define __CRASHREPORTING_H_

#include "Lib/BaseType.h"

#if defined(_WIN32)

/** First-chance VEH (stack overflow only), vectored-continue for unhandled fatals, UEF, abort.  Call once from WinMain. */
void CrashReporting_Install( void );

/** Re-asserts UEF and registers VEH / vectored-continue once if missing.  After D3D device init/reset. */
void CrashReporting_ReinstallFilters( void );

/** Reserve stack for handlers on this thread (SetThreadStackGuarantee). */
void CrashReporting_GuaranteeStack( void );

/** ReleaseCrash can skip a second dbghelp walk after EXCEPTION_STACK_OVERFLOW. */
void CrashReporting_SetLastFaultStackOverflow( Bool value );
Bool CrashReporting_LastFaultWasStackOverflow( void );

#else

inline void CrashReporting_Install( void ) {}
inline void CrashReporting_ReinstallFilters( void ) {}
inline void CrashReporting_GuaranteeStack( void ) {}
inline void CrashReporting_SetLastFaultStackOverflow( Bool ) {}
inline Bool CrashReporting_LastFaultWasStackOverflow( void ) { return FALSE; }

#endif // _WIN32

#endif // __CRASHREPORTING_H_