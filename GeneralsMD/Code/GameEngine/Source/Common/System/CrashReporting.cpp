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
#include <malloc.h>
#include <stdlib.h>
#include <signal.h>

#include "Common/CrashReporting.h"
#include "Common/Debug.h"
#include "Common/EarlyOptions.h"
#include "Common/StackDump.h"

static PVOID s_vectoredHandler = NULL;
static PVOID s_vectoredContinueHandler = NULL;
static volatile LONG s_vectoredInHandler = 0;
static volatile LONG s_vectoredContinueInHandler = 0;
static volatile LONG s_lastFaultWasStackOverflow = 0;

static char s_releaseCrashInfoPath[ MAX_PATH * 2 ] = "";
static const ULONG kStackGuaranteeBytes = 32u * 1024u;
static const unsigned kOverflowRawFrames = 32u;

extern "C" PVOID NTAPI RtlPcToFileHeader( PVOID PcValue, PVOID *BaseOfImage );
extern "C" USHORT NTAPI RtlCaptureStackBackTrace(
		ULONG FramesToSkip,
		ULONG FramesToCapture,
		PVOID *BackTrace,
		PULONG BackTraceHash );

void CrashReporting_GuaranteeStack( void )
{
	ULONG guarantee = kStackGuaranteeBytes;
	::SetThreadStackGuarantee( &guarantee );
}

void CrashReporting_SetLastFaultStackOverflow( Bool value )
{
	InterlockedExchange( &s_lastFaultWasStackOverflow, value ? 1 : 0 );
}

Bool CrashReporting_LastFaultWasStackOverflow( void )
{
	return InterlockedCompareExchange( &s_lastFaultWasStackOverflow, 0, 0 ) != 0;
}

static void resolveReleaseCrashInfoPathOnce( void )
{
	if( s_releaseCrashInfoPath[ 0 ] != '\0' )
		return;

	char folder[ MAX_PATH * 2 ];
	if( !findUserDataDirectory( folder, sizeof( folder ) ) )
		return;

	const size_t folderLen = strlen( folder );
	static const char kCrashFile[] = "ReleaseCrashInfo.txt";
	if( folderLen + sizeof( kCrashFile ) > sizeof( s_releaseCrashInfoPath ) )
		return;

	memcpy( s_releaseCrashInfoPath, folder, folderLen + 1 );
	strcat( s_releaseCrashInfoPath, kCrashFile );
}

static char *appendText( char *out, const char *text )
{
	while( *text )
		*out++ = *text++;
	return out;
}

static char *appendHex( char *out, ULONG_PTR value )
{
	out = appendText( out, "0x" );
	for( int shift = (int)( sizeof( value ) * 8 - 4 ); shift >= 0; shift -= 4 )
		*out++ = "0123456789ABCDEF"[ ( value >> shift ) & 15 ];
	return out;
}

static BOOL tryReadFrameChain(
		ULONG_PTR frame,
		ULONG_PTR *frames,
		unsigned maxFrames,
		unsigned *frameCount )
{
	__try
	{
		for( unsigned i = 1; i < maxFrames; ++i )
		{
			if( frame == 0 )
				break;
			ULONG_PTR *slot = (ULONG_PTR *)frame;
			if( ::IsBadReadPtr( slot, sizeof( ULONG_PTR ) * 2 ) )
				break;
			frames[ i ] = slot[ 1 ];
			frame = slot[ 0 ];
			*frameCount = i + 1;
		}
	}
	__except( EXCEPTION_EXECUTE_HANDLER )
	{
		return FALSE;
	}
	return TRUE;
}

static unsigned collectRawReturnAddresses( EXCEPTION_POINTERS *e_info, ULONG_PTR *frames, unsigned maxFrames )
{
	unsigned count = 0;
	if( e_info == NULL || e_info->ExceptionRecord == NULL || e_info->ContextRecord == NULL || maxFrames == 0 )
		return 0;

	frames[ 0 ] = (ULONG_PTR)e_info->ExceptionRecord->ExceptionAddress;
	count = 1;

	CONTEXT *ctx = e_info->ContextRecord;
#if defined( _M_ARM64 )
	ULONG_PTR walkFrame = ctx->Fp;
#elif defined( _M_X64 ) || defined( _M_AMD64 )
	ULONG_PTR walkFrame = ctx->Rbp;
#elif defined( _M_IX86 )
	ULONG_PTR walkFrame = ctx->Ebp;
#else
	ULONG_PTR walkFrame = 0;
#endif

	if( walkFrame != 0 )
	{
		unsigned chainCount = count;
		tryReadFrameChain( walkFrame, frames, maxFrames, &chainCount );
		if( chainCount > count )
			count = chainCount;
	}

	if( count < maxFrames )
	{
		PVOID backTrace[ 32 ];
		const USHORT captured = RtlCaptureStackBackTrace(
				0,
				(ULONG)( maxFrames - count ),
				backTrace,
				NULL );
		for( USHORT i = 0; i < captured && count < maxFrames; ++i )
			frames[ count++ ] = (ULONG_PTR)backTrace[ i ];
	}

	return count;
}

// POD only: no CRT stdio, AsciiString, dbghelp, or queued log I/O.
static void writeStackOverflowCrashReport( EXCEPTION_POINTERS *e_info )
{
	if( s_releaseCrashInfoPath[ 0 ] == '\0' )
		return;

	_resetstkoflw();

	static char record[ 8192 ];
	char *out = record;
	out = appendText( out, "Reason: STACK_OVERFLOW\r\n" );
	out = appendText( out, "EXCEPTION RECORD code " );
	out = appendHex( out, e_info->ExceptionRecord->ExceptionCode );
	out = appendText( out, " at " );
	out = appendHex( out, (ULONG_PTR)e_info->ExceptionRecord->ExceptionAddress );

	void *pc = e_info->ExceptionRecord->ExceptionAddress;
	void *base = NULL;
	RtlPcToFileHeader( pc, &base );
	out = appendText( out, " module " );
	out = appendHex( out, (ULONG_PTR)base );
	out = appendText( out, " + " );
	out = appendHex( out, (ULONG_PTR)pc - (ULONG_PTR)base );
	out = appendText( out, " thread " );
	out = appendHex( out, GetCurrentThreadId() );
	out = appendText( out, "\r\nRAW RETURN ADDRESSES:\r\n" );

	ULONG_PTR rawFrames[ kOverflowRawFrames ];
	const unsigned frameCount = collectRawReturnAddresses( e_info, rawFrames, kOverflowRawFrames );
	for( unsigned i = 0; i < frameCount; ++i )
	{
		out = appendText( out, "  " );
		out = appendHex( out, rawFrames[ i ] );
		out = appendText( out, "\r\n" );
	}

	const DWORD nbytes = (DWORD)( out - record );
	HANDLE file = ::CreateFileA(
			s_releaseCrashInfoPath,
			GENERIC_WRITE,
			FILE_SHARE_READ,
			NULL,
			CREATE_ALWAYS,
			FILE_ATTRIBUTE_NORMAL,
			NULL );
	if( file == INVALID_HANDLE_VALUE )
		return;

	DWORD written = 0;
	::WriteFile( file, record, nbytes, &written, NULL );
	::FlushFileBuffers( file );
	::CloseHandle( file );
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
	writeStackOverflowCrashReport( e_info );
	::ExitProcess( 1 );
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
	resolveReleaseCrashInfoPathOnce();
	CrashReporting_GuaranteeStack();
	if( s_vectoredHandler == NULL )
		s_vectoredHandler = AddVectoredExceptionHandler( 1, fatalVectoredHandler );
	if( s_vectoredContinueHandler == NULL )
		s_vectoredContinueHandler = AddVectoredContinueHandler( 1, fatalContinueHandler );
	SetUnhandledExceptionFilter( dumpUnhandledException );
	installAbortHooks();
}

void CrashReporting_ReinstallFilters( void )
{
	resolveReleaseCrashInfoPathOnce();
	if( s_vectoredHandler == NULL )
		s_vectoredHandler = AddVectoredExceptionHandler( 1, fatalVectoredHandler );
	if( s_vectoredContinueHandler == NULL )
		s_vectoredContinueHandler = AddVectoredContinueHandler( 1, fatalContinueHandler );
	SetUnhandledExceptionFilter( dumpUnhandledException );
}

#endif // _WIN32