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

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
#include <signal.h>

#include "Common/CrashReporting.h"
#include "Common/Debug.h"
#include "Common/FileWriteQueue.h"
#include "Common/StackDump.h"

static PVOID s_vectoredHandler = NULL;
static PVOID s_vectoredContinueHandler = NULL;
static volatile LONG s_vectoredInHandler = 0;
static volatile LONG s_vectoredContinueInHandler = 0;
static volatile LONG s_lastFaultWasStackOverflow = 0;

void CrashReporting_SetLastFaultStackOverflow( Bool value )
{
	InterlockedExchange( &s_lastFaultWasStackOverflow, value ? 1 : 0 );
}

Bool CrashReporting_LastFaultWasStackOverflow( void )
{
	return InterlockedCompareExchange( &s_lastFaultWasStackOverflow, 0, 0 ) != 0;
}

static Bool isFatalExceptionCode( DWORD code )
{
	switch( code )
	{
		case EXCEPTION_ACCESS_VIOLATION:
		case EXCEPTION_STACK_OVERFLOW:
		case EXCEPTION_ILLEGAL_INSTRUCTION:
		case EXCEPTION_IN_PAGE_ERROR:
		case EXCEPTION_INT_DIVIDE_BY_ZERO:
		case EXCEPTION_FLT_DIVIDE_BY_ZERO:
		case EXCEPTION_FLT_STACK_CHECK:
		case EXCEPTION_PRIV_INSTRUCTION:
		case EXCEPTION_NONCONTINUABLE_EXCEPTION:
		case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
		case EXCEPTION_DATATYPE_MISALIGNMENT:
		case EXCEPTION_INVALID_DISPOSITION:
			return TRUE;
		default:
			return FALSE;
	}
}

static LONG WINAPI fatalVectoredHandler( EXCEPTION_POINTERS *e_info )
{
	const DWORD code = e_info->ExceptionRecord->ExceptionCode;
	if( code == 0xE06D7363 )
		return EXCEPTION_CONTINUE_SEARCH;
	if( code != EXCEPTION_STACK_OVERFLOW )
		return EXCEPTION_CONTINUE_SEARCH;
	if( InterlockedCompareExchange( &s_vectoredInHandler, 1, 0 ) != 0 )
		return EXCEPTION_CONTINUE_SEARCH;

	CrashReporting_SetLastFaultStackOverflow( TRUE );
	/* Almost no stack left: the fixed record only, then ReleaseCrash. */
	WriteCrashRecordFromException( e_info );
	FileWriteQueue::flushAll();
	ReleaseCrash( "Uncaught exception (vectored)" );
	return EXCEPTION_EXECUTE_HANDLER;
}

static LONG WINAPI fatalContinueHandler( EXCEPTION_POINTERS *e_info )
{
	const DWORD code = e_info->ExceptionRecord->ExceptionCode;
	if( code == 0xE06D7363 )
		return EXCEPTION_CONTINUE_SEARCH;
	if( code == EXCEPTION_STACK_OVERFLOW )
		return EXCEPTION_CONTINUE_SEARCH;
	if( !isFatalExceptionCode( code ) )
		return EXCEPTION_CONTINUE_SEARCH;
	if( InterlockedCompareExchange( &s_vectoredContinueInHandler, 1, 0 ) != 0 )
		return EXCEPTION_CONTINUE_SEARCH;

	__try
	{
		DumpExceptionInfo( code, e_info );
	}
	__except( EXCEPTION_EXECUTE_HANDLER )
	{
		DEBUG_LOG(( "Vectored continue crash dump faulted part way through\n" ));
	}
	ReleaseCrash( "Uncaught exception (vectored)" );
	return EXCEPTION_CONTINUE_SEARCH;
}

static LONG WINAPI dumpUnhandledException( EXCEPTION_POINTERS *e_info )
{
	DEBUG_LOG(( "Unhandled exception on thread %d\n", GetCurrentThreadId() ));
	if( e_info && e_info->ExceptionRecord
			&& e_info->ExceptionRecord->ExceptionCode == EXCEPTION_STACK_OVERFLOW )
		CrashReporting_SetLastFaultStackOverflow( TRUE );
	__try
	{
		DumpExceptionInfo( e_info->ExceptionRecord->ExceptionCode, e_info );
	}
	__except( EXCEPTION_EXECUTE_HANDLER )
	{
		DEBUG_LOG(( "The exception dump faulted part way through\n" ));
	}
	ReleaseCrash( "Uncaught exception on a worker thread" );
	return EXCEPTION_EXECUTE_HANDLER;
}

static void NTAPI abortSignalHandler( int )
{
	ReleaseCrash( "abort()" );
}

static void installAbortHooks( void )
{
	_set_abort_behavior( 0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT );
	signal( SIGABRT, abortSignalHandler );
}

void CrashReporting_Install( void )
{
	if( s_vectoredHandler == NULL )
		s_vectoredHandler = AddVectoredExceptionHandler( 1, fatalVectoredHandler );
	if( s_vectoredContinueHandler == NULL )
		s_vectoredContinueHandler = AddVectoredContinueHandler( 1, fatalContinueHandler );
	SetUnhandledExceptionFilter( dumpUnhandledException );
	installAbortHooks();
}

void CrashReporting_ReinstallFilters( void )
{
	if( s_vectoredHandler == NULL )
		s_vectoredHandler = AddVectoredExceptionHandler( 1, fatalVectoredHandler );
	if( s_vectoredContinueHandler == NULL )
		s_vectoredContinueHandler = AddVectoredContinueHandler( 1, fatalContinueHandler );
	SetUnhandledExceptionFilter( dumpUnhandledException );
}

#endif // _WIN32