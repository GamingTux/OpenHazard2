/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/
// SPDX-License-Identifier: GPL-2.0-or-later

#if !defined(_WIN32)
#include <unistd.h>
#endif
#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif
#if defined(_WIN32)
#include <windows.h>
#endif

#include <signal.h>
#include <stdlib.h>
#include <limits.h>
#include <sys/types.h>
#include <stdarg.h>
#include <stdio.h>
#include <sys/stat.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

#ifndef DEDICATED
#ifdef USE_INTERNAL_SDL_HEADERS
#	include "SDL.h"
#	include "SDL_cpuinfo.h"
#else
#	include <SDL.h>
#	include <SDL_cpuinfo.h>
#endif
#endif

#include "sys_local.h"
#include "sys_loadlib.h"

#include "../qcommon/q_shared.h"
#include "../qcommon/qcommon.h"

static char binaryPath[ MAX_OSPATH ] = { 0 };
static char installPath[ MAX_OSPATH ] = { 0 };

void Sys_SetBinaryPath(const char *path)
{
	Q_strncpyz(binaryPath, path, sizeof(binaryPath));
}

char *Sys_BinaryPath(void)
{
	return binaryPath;
}

void Sys_SetDefaultInstallPath(const char *path)
{
	Q_strncpyz(installPath, path, sizeof(installPath));
}

char *Sys_DefaultInstallPath(void)
{
	if (*installPath)
		return installPath;
	else
		return Sys_Cwd();
}

char *Sys_DefaultAppPath(void)
{
	return Sys_BinaryPath();
}

char *Sys_ConsoleInput(void)
{
	return CON_Input( );
}

char *Sys_GetClipboardData(void)
{
    return NULL;
}

#ifdef DEDICATED
#	define PID_FILENAME PRODUCT_NAME "_server.pid"
#else
#	define PID_FILENAME PRODUCT_NAME ".pid"
#endif

static const char *Sys_PIDFileName( const char *gamedir )
{
	const char *homeStatePath = Cvar_VariableString( "fs_homestatepath" );

	if( *homeStatePath != '\0' )
		return va( "%s/%s/%s", homeStatePath, gamedir, PID_FILENAME );

	return NULL;
}

void Sys_RemovePIDFile( const char *gamedir )
{
	const char *pidFile = Sys_PIDFileName( gamedir );

	if( pidFile != NULL )
		remove( pidFile );
}

static qboolean Sys_WritePIDFile( const char *gamedir )
{
	const char *pidFile = Sys_PIDFileName( gamedir );
	FILE      *f;
	qboolean  stale = qfalse;

	if( pidFile == NULL )
		return qfalse;

	if( ( f = fopen( pidFile, "r" ) ) != NULL )
	{
		char  pidBuffer[ 64 ] = { 0 };
		int   pid;

		pid = fread( pidBuffer, sizeof( char ), sizeof( pidBuffer ) - 1, f );
		fclose( f );

		if(pid > 0)
		{
			pid = atoi( pidBuffer );
			if( !Sys_PIDIsRunning( pid ) )
				stale = qtrue;
		}
		else
			stale = qtrue;
	}

	if( FS_CreatePath( pidFile ) ) {
		return 0;
	}

	if( ( f = fopen( pidFile, "w" ) ) != NULL )
	{
		fprintf( f, "%d", Sys_PID( ) );
		fclose( f );
	}
	else
		Com_Printf( S_COLOR_YELLOW "Couldn't write %s.\n", pidFile );

	return stale;
}

void Sys_InitPIDFile( const char *gamedir ) {
	if( Sys_WritePIDFile( gamedir ) ) {
#ifndef DEDICATED
		char message[1024];
		char modName[MAX_OSPATH];

		FS_GetModDescription( gamedir, modName, sizeof ( modName ) );
		Q_CleanStr( modName );

		(void)message;
		Com_Printf( "WARNING: %s did not exit cleanly last time (stale PID file). "
			"Continuing normally.\n", modName );
#endif
	}
}

qboolean Sys_OpenFolderInFileManager( const char *path, qboolean create )
{
	if( create )
	{
		if( FS_CreatePath( path ) )
			return qfalse;
	}

	return Sys_OpenFolderInPlatformFileManager( path );
}

void Sys_ShutdownPlatform( int exitCode )
{
    Sys_ShutdownEx();

	CON_Shutdown( );

#ifndef DEDICATED
	SDL_Quit( );
#endif

	if( exitCode < 2 && com_fullyInitialized )
	{
		Sys_RemovePIDFile( FS_GetCurrentGameDir() );
	}

	NET_Shutdown( );

	Sys_PlatformExit( );
}

static Q_NO_RETURN void Sys_Exit( int exitCode )
{
	Sys_ShutdownPlatform( exitCode );

	exit( exitCode );
}

void Sys_Quit( void )
{
	Sys_Exit( 0 );
}

cpuFeatures_t Sys_GetProcessorFeatures( void )
{
	cpuFeatures_t features = 0;

#ifndef DEDICATED
	if( SDL_HasRDTSC( ) )      features |= CF_RDTSC;
	if( SDL_Has3DNow( ) )      features |= CF_3DNOW;
	if( SDL_HasMMX( ) )        features |= CF_MMX;
	if( SDL_HasSSE( ) )        features |= CF_SSE;
	if( SDL_HasSSE2( ) )       features |= CF_SSE2;
	if( SDL_HasAltiVec( ) )    features |= CF_ALTIVEC;
#endif

	return features;
}

#define SYS_MODEL_LEN 256

#if defined( __linux__ )
static const char *Sys_FirstField( const char *path, const char *key, char *out, size_t outlen );

static const char *Sys_ArmPartName( const char *implementer, const char *part )
{
	unsigned long imp = strtoul( implementer, NULL, 0 );
	unsigned long prt = strtoul( part, NULL, 0 );

	if( imp == 0x41 ) {
		switch( prt ) {
		case 0xd03: return "ARM Cortex-A53";
		case 0xd05: return "ARM Cortex-A55";
		case 0xd07: return "ARM Cortex-A57";
		case 0xd08: return "ARM Cortex-A72";
		case 0xd09: return "ARM Cortex-A73";
		case 0xd0a: return "ARM Cortex-A75";
		case 0xd0b: return "ARM Cortex-A76";
		case 0xd0c: return "ARM Neoverse N1";
		case 0xd0d: return "ARM Cortex-A77";
		case 0xd40: return "ARM Neoverse V1";
		case 0xd41: return "ARM Cortex-A78";
		case 0xd44: return "ARM Cortex-X1";
		case 0xd46: return "ARM Cortex-A510";
		case 0xd47: return "ARM Cortex-A710";
		case 0xd48: return "ARM Cortex-X2";
		case 0xd49: return "ARM Neoverse N2";
		case 0xd4d: return "ARM Cortex-A715";
		case 0xd4e: return "ARM Cortex-X3";
		case 0xd80: return "ARM Cortex-A520";
		case 0xd81: return "ARM Cortex-A720";
		case 0xd82: return "ARM Cortex-X4";
		default: break;
		}
	}
	return NULL;
}

static void Sys_ReadTrimmedFile( const char *path, char *out, size_t outlen )
{
	FILE *fp = fopen( path, "r" );
	if( !fp ) {
		return;
	}
	if( fgets( out, (int)outlen, fp ) ) {
		size_t n = strlen( out );
		while( n > 0 && ( out[n - 1] == '\n' || out[n - 1] == '\r' || out[n - 1] == ' ' || out[n - 1] == '\t' ) ) {
			out[--n] = 0;
		}
	}
	fclose( fp );
}
#endif

const char *Sys_GetCPUModel( void )
{
	static char model[SYS_MODEL_LEN];

	if( model[0] )
		return model;

	model[0] = 0;

#if defined( __linux__ )
	{
		const char *p = Sys_FirstField( "/proc/cpuinfo", "model name", model, sizeof( model ) );
		if( !p )
			p = Sys_FirstField( "/proc/cpuinfo", "Hardware", model, sizeof( model ) );
		if( !p )
			p = Sys_FirstField( "/proc/cpuinfo", "Processor", model, sizeof( model ) );
		if( !p ) {
			char imp[32] = { 0 };
			char part[32] = { 0 };
			if( Sys_FirstField( "/proc/cpuinfo", "CPU implementer", imp, sizeof( imp ) )
				&& Sys_FirstField( "/proc/cpuinfo", "CPU part", part, sizeof( part ) ) ) {
				const char *armName = Sys_ArmPartName( imp, part );
				if( armName ) {
					Q_strncpyz( model, armName, sizeof( model ) );
				} else {
					Com_sprintf( model, sizeof( model ), "ARM (%s/%s)", imp, part );
				}
			}
		}
	}
#elif defined( __APPLE__ )
	{
		size_t len = sizeof( model );
		if( sysctlbyname( "machdep.cpu.brand_string", model, &len, NULL, 0 ) != 0 ) {
			model[0] = 0;
		}
	}
#elif defined( _WIN32 )
	{
		HKEY key;
		if( RegOpenKeyExA( HKEY_LOCAL_MACHINE,
						   "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
						   0, KEY_READ, &key ) == ERROR_SUCCESS ) {
			DWORD size = sizeof( model ) - 1;
			DWORD type = 0;
			if( RegQueryValueExA( key, "ProcessorNameString", NULL, &type, (LPBYTE)model, &size ) == ERROR_SUCCESS
				&& ( type == REG_SZ || type == REG_EXPAND_SZ ) ) {
				model[size] = 0;
			}
			RegCloseKey( key );
		}
	}
#endif

	if( !model[0] )
		Q_strncpyz( model, "Unknown", sizeof( model ) );

	return model;
}

const char *Sys_GetDeviceModel( void )
{
	static char model[SYS_MODEL_LEN];

	if( model[0] )
		return model;

	model[0] = 0;

#if defined( __linux__ )
	Sys_ReadTrimmedFile( "/sys/devices/virtual/dmi/id/product_name", model, sizeof( model ) );
	if( !model[0] ) {
		Sys_ReadTrimmedFile( "/proc/device-tree/model", model, sizeof( model ) );
	}
#elif defined( __APPLE__ )
	{
		size_t len = sizeof( model );
		if( sysctlbyname( "hw.model", model, &len, NULL, 0 ) != 0 ) {
			model[0] = 0;
		}
	}
#endif

	return model;
}

#if defined( __linux__ )
static const char *Sys_FirstField( const char *path, const char *key, char *out, size_t outlen )
{
	char  line[512];
	FILE *fp = fopen( path, "r" );
	size_t keylen = strlen( key );

	if( !fp )
		return NULL;

	while( fgets( line, sizeof( line ), fp ) ) {
		char *colon;

		if( strncmp( line, key, keylen ) != 0 )
			continue;
		colon = strchr( line, ':' );
		if( !colon )
			continue;
		colon++;
		while( *colon == ' ' || *colon == '\t' )
			colon++;
		Q_strncpyz( out, colon, (int)outlen );
		{
			size_t n = strlen( out );
			while( n > 0 && ( out[n - 1] == '\n' || out[n - 1] == '\r' || out[n - 1] == ' ' || out[n - 1] == '\t' ) )
				out[--n] = 0;
		}
		fclose( fp );
		return out;
	}

	fclose( fp );
	return NULL;
}
#endif

void Sys_Init(void)
{
	Cvar_Set( "arch", OS_STRING " " ARCH_STRING );
	Cvar_Set( "username", Sys_GetCurrentUser( ) );
}



void Sys_Print( const char *msg )
{
	CON_LogWrite( msg );
	CON_Print( msg );
}

void Sys_Error( const char *error, ... )
{
	va_list argptr;
	char    string[1024];

	va_start (argptr,error);
	Q_vsnprintf (string, sizeof(string), error, argptr);
	va_end (argptr);

	Sys_ErrorDialog( string );

	Sys_Exit( 3 );
}

#if 0
static Q_PRINTF_FUNC(1, 2) void Sys_Warn( char *warning, ... )
{
	va_list argptr;
	char    string[1024];

	va_start (argptr,warning);
	Q_vsnprintf (string, sizeof(string), warning, argptr);
	va_end (argptr);

	CON_Print( va( "Warning: %s", string ) );
}
#endif

int Sys_FileTime( char *path )
{
	struct stat buf;

	if (stat (path,&buf) == -1)
		return -1;

	return buf.st_mtime;
}

void Sys_UnloadDll( void *dllHandle )
{
	if( !dllHandle )
	{
		Com_Printf("Sys_UnloadDll(NULL)\n");
		return;
	}

	Sys_UnloadLibrary(dllHandle);
}

void *Sys_LoadDll(const char *name, qboolean useSystemLib)
{
	void *dllhandle = NULL;

	if(!Sys_DllExtension(name))
	{
		Com_Printf("Refusing to attempt to load library \"%s\": Extension not allowed.\n", name);
		return NULL;
	}

	if(useSystemLib)
	{
		Com_Printf("Trying to load \"%s\"...\n", name);
		dllhandle = Sys_LoadLibrary(name);
	}
	
	if(!dllhandle)
	{
		const char *topDir;
		char libPath[MAX_OSPATH];
		int len;

		topDir = Sys_BinaryPath();

		if(!*topDir)
			topDir = ".";

		len = Com_sprintf(libPath, sizeof(libPath), "%s%c%s", topDir, PATH_SEP, name);
		if(len < sizeof(libPath))
		{
			Com_Printf("Trying to load \"%s\" from \"%s\"...\n", name, topDir);
			dllhandle = Sys_LoadLibrary(libPath);
		}
		else
		{
			Com_Printf("Skipping trying to load \"%s\" from \"%s\", file name is too long.\n", name, topDir);
		}

#ifdef __APPLE__
		if(!dllhandle && useSystemLib && strstr(name, "openal"))
		{
			static const char *const kegDirs[] = {
				"/opt/homebrew/opt/openal-soft/lib",
				"/usr/local/opt/openal-soft/lib"
			};
			size_t k;
			for(k = 0; k < ARRAY_LEN(kegDirs) && !dllhandle; k++)
			{
				len = Com_sprintf(libPath, sizeof(libPath), "%s/%s", kegDirs[k], name);
				if(len < (int)sizeof(libPath))
				{
					Com_Printf("Trying to load \"%s\" from \"%s\"...\n", name, kegDirs[k]);
					dllhandle = Sys_LoadLibrary(libPath);
				}
			}
		}
#endif

		if(!dllhandle)
		{
			const char *basePath = Cvar_VariableString("fs_basepath");
			
			if(!basePath || !*basePath)
				basePath = ".";
			
			if(FS_FilenameCompare(topDir, basePath))
			{
				len = Com_sprintf(libPath, sizeof(libPath), "%s%c%s", basePath, PATH_SEP, name);
				if(len < sizeof(libPath))
				{
					Com_Printf("Trying to load \"%s\" from \"%s\"...\n", name, basePath);
					dllhandle = Sys_LoadLibrary(libPath);
				}
				else
				{
					Com_Printf("Skipping trying to load \"%s\" from \"%s\", file name is too long.\n", name, basePath);
				}
			}
			
			if(!dllhandle)
				Com_Printf("Loading \"%s\" failed\n", name);
		}
	}

	return dllhandle;
}

void *Sys_LoadGameDll(const char *name,
	vmMainProc *entryPoint,
	intptr_t (*systemcalls)(intptr_t, ...))
{
	void *libHandle;
	void (*dllEntry)(intptr_t (*syscallptr)(intptr_t, ...));

	assert(name);

	if(!Sys_DllExtension(name))
	{
		Com_Printf("Refusing to attempt to load library \"%s\": Extension not allowed.\n", name);
		return NULL;
	}

	Com_Printf( "Loading DLL file: %s\n", name);
	libHandle = Sys_LoadLibrary(name);

	if(!libHandle)
	{
		Com_Printf("Sys_LoadGameDll(%s) failed:\n\"%s\"\n", name, Sys_LibraryError());
		return NULL;
	}

	dllEntry = Sys_LoadFunction( libHandle, "dllEntry" );
	*entryPoint = Sys_LoadFunction( libHandle, "vmMain" );

	if ( !*entryPoint || !dllEntry )
	{
		Com_Printf ( "Sys_LoadGameDll(%s) failed to find vmMain function:\n\"%s\" !\n", name, Sys_LibraryError( ) );
		Sys_UnloadLibrary(libHandle);

		return NULL;
	}

	Com_Printf ( "Sys_LoadGameDll(%s) found vmMain function at %p\n", name, *entryPoint );
	dllEntry( systemcalls );

	return libHandle;
}

void Sys_ParseArgs( int argc, char **argv )
{
	if( argc == 2 )
	{
		if( !strcmp( argv[1], "--version" ) ||
				!strcmp( argv[1], "-v" ) )
		{
			const char* date = PRODUCT_DATE;
#ifdef DEDICATED
			fprintf( stdout, Q3_VERSION " dedicated server (%s)\n", date );
#else
			fprintf( stdout, Q3_VERSION " client (%s)\n", date );
#endif
			Sys_Exit( 0 );
		}
	}
}

#ifdef PROTOCOL_HANDLER
char *Sys_ParseProtocolUri( const char *uri )
{
	if ( Q_strncmp( uri, PROTOCOL_HANDLER ":", strlen( PROTOCOL_HANDLER ":" ) ) )
	{
		Com_Printf( "Sys_ParseProtocolUri: unsupported protocol.\n" );
		return NULL;
	}
	uri += strlen( PROTOCOL_HANDLER ":" );
	if ( !Q_strncmp( uri, "//", strlen( "//" ) ) )
	{
		uri += strlen( "//" );
	}
	Com_Printf( "Sys_ParseProtocolUri: %s\n", uri );

	if ( !Q_strncmp( uri, "connect/", strlen( "connect/" ) ) )
	{
		int i, bufsize;
		char *out;

		uri += strlen( "connect/" );
		if ( *uri == '\0' || *uri == '?' )
		{
			Com_Printf( "Sys_ParseProtocolUri: missing argument.\n" );
			return NULL;
		}

		for ( i=0; uri[i] != '\0'; i++ )
		{
			if ( uri[i] == '?' )
			{
				break;
			}

			if ( isalpha( uri[i] ) == 0 && isdigit( uri[i] ) == 0
				&& uri[i] != '.' && uri[i] != ':' && uri[i] != '-'
				&& uri[i] != '[' && uri[i] != ']' )
			{
				Com_Printf( "Sys_ParseProtocolUri: hostname contains unsupported character.\n" );
				return NULL;
			}
		}

		bufsize = strlen( "connect " ) + i + 1;
		out = malloc( bufsize );
		strcpy( out, "connect " );
		strncat( out, uri, i );
		return out;
	}
	else
	{
		Com_Printf( "Sys_ParseProtocolUri: unsupported command.\n" );
		return NULL;
	}
}
#endif

#ifndef DEFAULT_BASEDIR
#	if defined(DEFAULT_RELATIVE_BASEDIR)
#		define DEFAULT_BASEDIR Sys_BinaryPathRelative(DEFAULT_RELATIVE_BASEDIR)
#	else
#		define DEFAULT_BASEDIR Sys_BinaryPath()
#	endif
#endif

static volatile sig_atomic_t sys_signalQuit = 0;

void Sys_SigHandler( int signum )
{
	if( signum == SIGTERM || signum == SIGINT )
	{
		/* Defer termination to the main loop: calling CL_Shutdown/SV_Shutdown
		   directly inside an async signal handler deadlocks or faults against
		   in-flight Vulkan/SDL/OpenAL work.  A second signal forces an immediate exit. */
		if( sys_signalQuit )
		{
			_exit( 128 + signum );
		}
		sys_signalQuit = signum;
		return;
	}

	Sys_SigHandlerEx( signum, NULL, NULL );
}

void Sys_SigHandlerEx( int signum, void *siginfo, void *context )
{
	static qboolean signalcaught = qfalse;

	if( signum == SIGTERM || signum == SIGINT )
	{
		if( sys_signalQuit )
		{
			_exit( 128 + signum );
		}
		sys_signalQuit = signum;
		return;
	}

	if( signalcaught )
	{
		fprintf( stderr, "DOUBLE SIGNAL FAULT: Received signal %d, exiting...\n",
			signum );
	}
	else
	{
		signalcaught = qtrue;

		Sys_FaultOutf( "----\n" );
		Sys_PrintFaultContext(signum, siginfo, context);
		Sys_FaultOutf( "Backtrace:\n" );
		Sys_PrintBackTrace();
		Sys_FaultOutf( "----\n" );

		fflush(NULL);

		signal(SIGABRT, SIG_DFL);
		abort();
	}

	Sys_Exit( 2 );
}

int main( int argc, char **argv )
{
	int   i;
	char  commandLine[ MAX_STRING_CHARS ] = { 0 };
#ifdef PROTOCOL_HANDLER
	char *protocolCommand = NULL;
#endif

	/* Stdout goes to a file the operator reads, so it is block buffered and
	   anything still in the buffer when the process ends is gone.  A boot that
	   ends early loses exactly the rows that matter -- the probe family
	   reported five rows out of a boot that ran hundreds of windows.  Line
	   buffering lands every row, which is the whole point of printing them. */
#ifdef _WIN32
	setvbuf( stdout, NULL, _IONBF, 0 );
#else
	setvbuf( stdout, NULL, _IOLBF, 0 );
#endif

#ifdef USE_AUTOUPDATER
	Sys_LaunchAutoupdater(argc, argv);
#endif

#ifndef DEDICATED

#	if !SDL_VERSION_ATLEAST(MINSDL_MAJOR,MINSDL_MINOR,MINSDL_PATCH)
#		error A more recent version of SDL is required
#	endif

	SDL_version ver;
	SDL_GetVersion( &ver );

#define MINSDL_VERSION \
	XSTRING(MINSDL_MAJOR) "." \
	XSTRING(MINSDL_MINOR) "." \
	XSTRING(MINSDL_PATCH)

	if( SDL_VERSIONNUM( ver.major, ver.minor, ver.patch ) <
			SDL_VERSIONNUM( MINSDL_MAJOR, MINSDL_MINOR, MINSDL_PATCH ) )
	{
		Sys_Dialog( DT_ERROR, va( "SDL version " MINSDL_VERSION " or greater is required, "
			"but only version %d.%d.%d was found. You may be able to obtain a more recent copy "
			"from https://www.libsdl.org/.", ver.major, ver.minor, ver.patch ), "SDL Library Too Old" );

		Sys_Exit( 1 );
	}
#endif

	Sys_PlatformInit( );
	Sys_SetMaxFileLimit( );

	Sys_Milliseconds( );


	Sys_ParseArgs( argc, argv );
	Sys_SetBinaryPath( Sys_Dirname( argv[ 0 ] ) );
	Sys_SetDefaultInstallPath( DEFAULT_BASEDIR );

	for( i = 1; i < argc; i++ )
	{
		qboolean containsSpaces;

		if ( !strcmp( argv[i], "--uri" ) )
		{
#ifdef PROTOCOL_HANDLER
			if ( argc > i+1 )
			{
				protocolCommand = Sys_ParseProtocolUri( argv[i+1] );
			}
#endif
			break;
		}

		containsSpaces = strchr(argv[i], ' ') != NULL;
		if (containsSpaces)
			Q_strcat( commandLine, sizeof( commandLine ), "\"" );

		Q_strcat( commandLine, sizeof( commandLine ), argv[ i ] );

		if (containsSpaces)
			Q_strcat( commandLine, sizeof( commandLine ), "\"" );

		Q_strcat( commandLine, sizeof( commandLine ), " " );
	}

#ifdef PROTOCOL_HANDLER
	if ( protocolCommand != NULL )
	{
		Q_strcat( commandLine, sizeof( commandLine ), "+" );
		Q_strcat( commandLine, sizeof( commandLine ), protocolCommand );
		free( protocolCommand );
	}
#endif

	CON_Init( );
	Com_Init( commandLine );
	Sys_InitEx(); 
	NET_Init( );

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
	{
		struct sigaction sa;

		memset( &sa, 0, sizeof( sa ) );
		sigemptyset( &sa.sa_mask );
		sa.sa_flags     = SA_SIGINFO;
		sa.sa_sigaction = (void (*)( int, siginfo_t *, void * ))Sys_SigHandlerEx;

		sigaction( SIGILL, &sa, NULL );
		sigaction( SIGFPE, &sa, NULL );
		sigaction( SIGSEGV, &sa, NULL );
		sigaction( SIGBUS, &sa, NULL );
		sigaction( SIGABRT, &sa, NULL );
	}
#else
	signal( SIGILL, Sys_SigHandler );
	signal( SIGFPE, Sys_SigHandler );
	signal( SIGSEGV, Sys_SigHandler );
#endif
	signal( SIGTERM, Sys_SigHandler );
	signal( SIGINT, Sys_SigHandler );

#ifdef __EMSCRIPTEN__
	emscripten_set_main_loop( Com_Frame, 0, 1 );
#else
	/* A clean quit breaks here instead of exit(): returning hands the process back
	   to SDLActivity, whose UI thread finishes the activity and tears its own
	   window down before the process ends. */
	while( !Com_QuitRequested() )
	{
		if( sys_signalQuit )
		{
			int sig = (int)sys_signalQuit;
			Com_Printf( "Received signal %d, shutting down cleanly...\n", sig );
			Cbuf_ExecuteText( EXEC_NOW, va( "quit Received signal %d\n", sig ) );
			break;
		}
		Com_Frame( );
	}
#endif

	return 0;
}
