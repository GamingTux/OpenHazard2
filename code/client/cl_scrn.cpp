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

#include "client.h"
#include "cl_ui.h"
#include "cl_cin.h"


qboolean	scr_initialized;		
stereoFrame_t	s_scr_stereoFrame;

cvar_t		*cl_timegraph;
cvar_t		*cl_debuggraph;
cvar_t		*cl_graphheight;
cvar_t		*cl_graphscale;
cvar_t		*cl_graphshift;
cvar_t		*cl_drawFPS;		

void SCR_DrawNamedPic( float x, float y, float width, float height, const char *picname ) {
	qhandle_t	hShader;

	assert( width != 0 );

	hShader = re.RegisterShader( picname );
	SCR_AdjustFrom640( &x, &y, &width, &height );
	re.DrawStretchPic( x, y, width, height, 0, 0, 1, 1, hShader );
}


void SCR_AdjustFrom640( float *x, float *y, float *w, float *h ) {
	float	xscale;
	float	yscale;

	xscale = (float)cls.glconfig.vidWidth / 640.0f;
	yscale = (float)cls.glconfig.vidHeight / 480.0f;
	if ( x ) {
		*x *= xscale;
	}
	if ( y ) {
		*y *= yscale;
	}
	if ( w ) {
		*w *= xscale;
	}
	if ( h ) {
		*h *= yscale;
	}
}

void SCR_FillRect( float x, float y, float width, float height, const float *color ) {
	re.SetColor( color );

	SCR_AdjustFrom640( &x, &y, &width, &height );
	re.DrawStretchPic( x, y, width, height, 0, 0, 0, 0, cls.whiteShader );

	re.SetColor( NULL );
}


void SCR_DrawPic( float x, float y, float width, float height, qhandle_t hShader ) {
	SCR_AdjustFrom640( &x, &y, &width, &height );
	re.DrawStretchPic( x, y, width, height, 0, 0, 1, 1, hShader );
}







static	int			current;
static	float		values[1024];

static void SCR_DrawStringFont( fontheader_t *font, float x, float y, float scale,
	const float *color, const char *s )
{
	float vs[2];

	if ( !font || !s || !*s ) {
		return;
	}
	vs[0] = vs[1] = scale;
	re.SetColor( color );
	re.DrawString( font, s, x / scale, y / scale, -1, vs );
	re.SetColor( NULL );
}

/* one second, not four frames: a single hitch must not make the counter lie */
#define	FPS_WINDOW_MS	1000
static void SCR_DrawFPS( void ) {
	static int	fpsWindowStart;
	static int	fpsWindowFrames;
	static int	framesPerSecond;
	static fontheader_t *fpsFont;
	char		line[160];
	int			t, elapsed;
	float		W, H, scale, x, y;
	float		white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };

	if ( !cl_drawFPS || cl_drawFPS->integer <= 0 ) {
		return;
	}

	t = Com_Milliseconds();
	if ( !fpsWindowStart ) {
		fpsWindowStart = t;
	}
	fpsWindowFrames++;
	elapsed = t - fpsWindowStart;
	if ( elapsed >= FPS_WINDOW_MS ) {
		framesPerSecond = ( fpsWindowFrames * 1000 + elapsed / 2 ) / elapsed;
		fpsWindowFrames = 0;
		fpsWindowStart = t;
	}
	if ( !framesPerSecond ) {
		return;
	}

	if ( !fpsFont ) {
		fpsFont = re.LoadFont( "tahoma-10" );
		if ( !fpsFont ) {
			return;
		}
	}

	W = uid.vidWidth;
	H = uid.vidHeight;
	if ( W <= 0.0f || H <= 0.0f ) {
		return;
	}

	scale = H / 480.0f;
	if ( scale < 1.0f ) scale = 1.0f;
	if ( scale > 6.0f ) scale = 6.0f;

	/* The counter draws after the UI pass, so the last widget's clip is still the
	   scissor in force and the glyphs land in a dead rectangle.  A screen-level
	   overlay arms its own window, as the bars and the touch overlay do. */
	re.Set2DWindow(
		uid.originX, uid.surfaceHeight - uid.originY - uid.vidHeight,
		uid.vidWidth, uid.vidHeight,
		0, (float)uid.vidWidth, (float)uid.vidHeight, 0,
		-1, 1 );

	Com_sprintf( line, sizeof( line ), "%ifps", framesPerSecond );
	x = 4.0f * scale;
	y = 4.0f * scale;
	SCR_DrawStringFont( fpsFont, x, y, scale, white, line );

}

void SCR_DebugGraph (float value)
{
	values[current] = value;
	current = (current + 1) % ARRAY_LEN(values);
}

void SCR_DrawDebugGraph (void)
{
	int		a, x, y, w, i, h;
	float	v;

	w = uid.vidWidth;
	x = 0;
	y = uid.vidHeight;
	re.SetColor( g_color_table[0] );
	re.DrawStretchPic(x, y - cl_graphheight->integer, 
		w, cl_graphheight->integer, 0, 0, 0, 0, cls.whiteShader );
	re.SetColor( NULL );

	for (a=0 ; a<w ; a++)
	{
		i = (ARRAY_LEN(values)+current-1-(a % ARRAY_LEN(values))) % ARRAY_LEN(values);
		v = values[i];
		v = v * cl_graphscale->integer + cl_graphshift->integer;
		
		if (v < 0)
			v += cl_graphheight->integer * (1+(int)(-v / cl_graphheight->integer));
		h = (int)v % cl_graphheight->integer;
		re.DrawStretchPic( x+w-1-a, y - h, 1, h, 0, 0, 0, 0, cls.whiteShader );
	}
}


void SCR_Init( void ) {
	cl_timegraph = Cvar_Get ("timegraph", "0", CVAR_CHEAT);
	cl_debuggraph = Cvar_Get ("debuggraph", "0", CVAR_CHEAT);
	cl_graphheight = Cvar_Get ("graphheight", "32", CVAR_CHEAT);
	cl_graphscale = Cvar_Get ("graphscale", "1", CVAR_CHEAT);
	cl_graphshift = Cvar_Get ("graphshift", "0", CVAR_CHEAT);

	cl_drawFPS = Cvar_Get ("cg_drawFPS", "1", CVAR_ARCHIVE);

	scr_initialized = qtrue;
	/* a quit that unwound out of a draw leaves the hold set; a fresh boot is never inside one */
	SCR_ResetUpdateGuard();
}

void SCR_DrawScreenField( void ) {
	if ( cls.state != CA_ACTIVE ) {
		if ( cls.glconfig.vidWidth * 480 > cls.glconfig.vidHeight * 640 ) {
			re.Set2DWindow(
				0, 0, cls.glconfig.vidWidth, cls.glconfig.vidHeight,
				0, cls.glconfig.vidWidth, cls.glconfig.vidHeight, 0,
				-1, 1 );
			re.SetColor( g_color_table[0] );
			re.DrawBox( 0, 0, cls.glconfig.vidWidth, cls.glconfig.vidHeight );
			re.SetColor( NULL );
		}
	}

	if ( cinematicRunning() ) {
		SCR_DrawCinematic();
		return;
	}

	// CA_CONNECTING/CA_CHALLENGING/CA_CONNECTED into UI_DrawConnect is not retail:
	switch( cls.state ) {
	case CA_UNINITIALIZED:
		Com_Error( ERR_FATAL, "SCR_DrawScreenField: cls.state == CA_UNINITIALIZED" );   
		break;
	case CA_LOADING:
	case CA_PRIMED:
	case CA_ACTIVE:
		CL_CGameRendering(s_scr_stereoFrame);
		break;
	case CA_CINEMATIC:
		SCR_DrawCinematic();
		break;
	default:
		break;
	}
}

void UpdateStereoSide( stereoFrame_t s ) {
	s_scr_stereoFrame = s;
	re.BeginFrame( s );
	if (cls.state == CA_CINEMATIC || GetBackgroundMode() == 2 || cinematicRunning()) {
		SCR_DrawScreenField();
	} else {
		UI_Update();
	}

	SCR_DrawFPS();
}

void SCR_SimpleUpdateScreen( void ) {
	// landed-fixes: DO NOT TOUCH GL WHILE THE APP IS BACKGROUNDED.
	if ( Cvar_VariableIntegerValue( "com_minimized" ) ) {
		return;
	}

	if( cls.glconfig.stereoEnabled ) {
		UpdateStereoSide( STEREO_LEFT );
		UpdateStereoSide( STEREO_RIGHT );
	}
	else {
		UpdateStereoSide( STEREO_CENTER );
	}

	if( com_speeds->integer || Cvar_VariableIntegerValue( "smp_frameStats" ) ) {
		re.EndFrame( &time_frontend, &time_backend );
	}
	else {
		re.EndFrame( NULL, NULL );
	}
}

static qboolean scr_update_recursive;

/* the renderer has read the shot, or the hold has run out: the screen is free again */
static void SCR_SaveShotRelease( void ) {
	cls.no_menus = qfalse;
	cls.saveShotFrames = 0;
	cls.saveShotCmd[0] = 0;
	if ( cls.saveShotDrawModel >= 0.0f ) {
		cvar_t *drawviewmodel = Cvar_FindVar( "r_drawviewmodel" );

		if ( drawviewmodel ) {
			Cvar_SetValue( "r_drawviewmodel", cls.saveShotDrawModel );
		}
		cls.saveShotDrawModel = -1.0f;
	}
}

void SCR_ResetUpdateGuard( void ) {
	scr_update_recursive = qfalse;
}

/* a quit that lands inside the hold must not carry the suppression or a pending
   readback into the renderer shutdown: the shot is dropped, never taken half-way */
void SCR_SaveShotDrop( void ) {
	if ( cls.no_menus || cls.saveShotCmd[0] ) {
		SCR_SaveShotRelease();
	}
}

void SCR_UpdateScreen( void ) {
	if ( !scr_initialized ) {
		return;				
	}

	if (scr_update_recursive) {
		return;
	}

	scr_update_recursive = qtrue;


	CL_StartHunkUsers(qfalse);

	/* The thumbnail is the world frame the player was looking at.  A save made from
	   a page holds the request until a frame the world is drawing again, so the page
	   keeps the screen for the whole write; the suppression and the clean viewmodel
	   arm here with it, never ahead of it. */
	if ( cls.saveShotCmd[0] && cls.state == CA_ACTIVE && !UI_MenuActive() ) {
		cls.no_menus = qtrue;

		if ( cls.saveShotDrawModel < 0.0f ) {
			cvar_t *drawviewmodel = Cvar_FindVar( "r_drawviewmodel" );

			if ( drawviewmodel ) {
				cls.saveShotDrawModel = drawviewmodel->value;
				Cvar_SetValue( "r_drawviewmodel", 0.0f );
			}
		}

		Cbuf_ExecuteText( EXEC_NOW, cls.saveShotCmd );
		cls.saveShotCmd[0] = 0;
	}

	SCR_SimpleUpdateScreen();

	/* The UI stays suppressed until the renderer reports the shot was taken.  A
	   world that never comes -- quit to menu while the request was held -- still
	   has to give the screen back, so the hold is bounded by frames actually
	   drawn in the world, not by the wall clock. */
	if ( cls.no_menus ) {
		if ( re.ScreenshotPending && !re.ScreenshotPending() ) {
			SCR_SaveShotRelease();
		} else if ( cls.state != CA_ACTIVE ) {
			cls.saveShotFrames = 0;
		} else if ( ++cls.saveShotFrames > 600 ) {
			SCR_SaveShotRelease();
		}
	}

	if( fps->integer && cls.state == CA_ACTIVE ) {
		static int belowlastplaytime = 0;
		static qboolean belowframerate = qfalse;

		if( currentfps > 19.8 ) {
			belowframerate = qfalse;
		} else if( !belowframerate ) {
			if( currentfps < 18.0 ) {
				belowlastplaytime = 10000;
				belowframerate = qtrue;
			}
		}

		if( belowframerate && cls.realtime > belowlastplaytime ) {
			belowlastplaytime = cls.realtime + 4000;
		}
	}

	scr_update_recursive = qfalse;

}

int cl_loadingScreenStage = 0;

void CL_ProcessLoadingScreen( const char *loadingStatus ) {
	static cvar_t	*cl_loadingScreenDelay = NULL;
	static int		lastScreenUpdate = 0;
	cvar_t			*loadingstatus;

	if ( !loadingStatus ) {
		return;
	}

	if ( com_dedicated && com_dedicated->integer ) {
		return;
	}

	if ( !cl_loadingScreenDelay ) {
		cl_loadingScreenDelay = Cvar_Get( "cl_loadingScreenDelay", "100", CVAR_ARCHIVE );
	}
	loadingstatus = Cvar_Get( "loadingstatus", "", 0 );

	if ( !strcmp( loadingstatus->string, loadingStatus )
		&& Sys_Milliseconds() < lastScreenUpdate + cl_loadingScreenDelay->integer ) {
		return;
	}

	if ( loadingStatus[0] ) {
		if ( !Q_stricmp( loadingStatus, "$$LoadingMap$$" ) ) {
			cl_loadingScreenStage = 2;
		} else if ( !Q_stricmp( loadingStatus, "$$SpawningEntities$$" ) ) {
			cl_loadingScreenStage = 3;
		} else if ( !Q_stricmp( loadingStatus, "$$RunningFirstGameFrames$$" ) ) {
			cl_loadingScreenStage = 4;
		} else if ( !Q_stricmp( loadingStatus, "$$LoadingClientGame$$" ) ) {
			cl_loadingScreenStage = 5;
		}

		UI_UpdateLoadingStatus( cl_loadingScreenStage );

		Cvar_Set( "loadingstatus", loadingStatus );
	}

	if ( cls.state < CA_ACTIVE ) {
		SCR_UpdateScreen();
		lastScreenUpdate = Sys_Milliseconds();
	}
}

