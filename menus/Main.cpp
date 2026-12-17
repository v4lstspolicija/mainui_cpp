/*
Copyright (C) 1997-2001 Id Software, Inc.

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.

*/


#include "Framework.h"
#include "Action.h"
#include "Bitmap.h"
#include "PicButton.h"
#include "YesNoMessageBox.h"
#include "keydefs.h"
#include "MenuStrings.h"
#include "PlayerIntroduceDialog.h"
#include "gameinfo.h"
#include "AnimatedBanner.h"
#include "MovieBanner.h"
#include "FontRenderer.h"

void UI_SteamOptions_Menu( void );
void UI_SteamCreateServer_Menu( void );
void UI_SteamPlayerList_Menu( void );
void UI_SteamQuit_Show( const char *message );
void UI_SteamDisconnect_Show( void ( *onYes )( void ));
class CMenuMain;
static CMenuMain *s_pMainMenu;

#define ART_MINIMIZE_N	"gfx/shell/min_n"
#define ART_MINIMIZE_F	"gfx/shell/min_f"
#define ART_MINIMIZE_D	"gfx/shell/min_d"
#define ART_CLOSEBTN_N	"gfx/shell/cls_n"
#define ART_CLOSEBTN_F	"gfx/shell/cls_f"
#define ART_CLOSEBTN_D	"gfx/shell/cls_d"

class CMenuMain: public CMenuFramework
{
public:
	CMenuMain() : CMenuFramework( "CMenuMain" ) { }

	bool KeyDown( int key ) override;

	void QuitDialogCb();
	void DisconnectCb();

private:
	void _Init() override;
	void _VidInit( ) override;
	void Think() override;

	void VidInit(bool connected);

	void DisconnectDialogCb();
	void HazardCourseDialogCb();
	void HazardCourseCb();

	CMenuAnimatedBanner animatedBanner;
	CMenuMovieBanner movieBanner;

	CMenuPicButton	console;
	CMenuPicButton	resumeGame;
	CMenuPicButton	disconnect;
	CMenuPicButton	newGame;
	CMenuPicButton	hazardCourse;
	CMenuPicButton	configuration;
	CMenuPicButton	saveRestore;
	CMenuPicButton	multiPlayer;
	CMenuPicButton	customGame;
	CMenuPicButton	readme;
	CMenuPicButton	previews;
	CMenuPicButton	quit;

	// Steam CS 1.6 game menu (cstrike/resource/GameMenu.res + TrackerScheme.res)
	CMenuAction	stResume;
	CMenuAction	stDisconnect;
	CMenuAction	stPlayerList;
	CMenuAction	stNewGame;
	CMenuAction	stFindServers;
	CMenuAction	stOptions;
	CMenuAction	stQuit;
	CMenuAction	stServers; // "Servers" above the Steam mark (bottom right), like the Windows build: the server list
	CMenuBitmap	stLogo;
	CMenuBitmap	stSteam; // the Steam mark in the bottom right corner, like the Windows build
	HFont		stFont = 0;
	HFont		svFont = 0; // "Servers": the old Steam font (Tahoma), small, like the Steam mark under it
	void SteamStyle( CMenuAction &item, const char *label );

	// buttons on top right. Maybe should be drawn if fullscreen == 1?
	CMenuBitmap	minimizeBtn;
	CMenuBitmap	quitButton;

	// quit dialog
	CMenuYesNoMessageBox dialog;

	bool bTrainMap;
	bool bCustomGame;
};

void CMenuMain::SteamStyle( CMenuAction &item, const char *label )
{
	item.szName = label;
	item.szStatusText = NULL;
	item.iFlags = QMF_DROPSHADOW;
	item.eFocusAnimation = QM_HIGHLIGHTIFFOCUS;
	item.colorBase = PackRGBA( 238, 174, 0, 255 );	// InGameDesktop MenuColor
	item.colorFocus = PackRGBA( 255, 186, 0, 255 );	// InGameDesktop ArmedMenuColor
	item.eTextAlignment = QM_LEFT;
	item.m_bLimitBySize = false;
}

void CMenuMain::QuitDialogCb()
{
	if( CL_IsActive() && EngFuncs::GetCvarFloat( "host_serverstate" ) && EngFuncs::GetCvarFloat( "maxplayers" ) == 1.0f )
		UI_SteamQuit_Show( L( "GameUI_QuitConfirmationText" ));
	else
		UI_SteamQuit_Show( L( "GameUI_QuitConfirmationText" ));
}

void CMenuMain::DisconnectCb()
{
	EngFuncs::ClientCmd( false, "disconnect\n" );
	VidInit( false );
	CalcPosition();
	CalcSizes();
	VidInitItems();
}

void CMenuMain::DisconnectDialogCb()
{
	DisconnectCb(); // Steam GameUI disconnects right away
}

void CMenuMain::HazardCourseDialogCb()
{
	dialog.onPositive = VoidCb( &CMenuMain::HazardCourseCb );;
	dialog.SetMessage( L( "StringsList_234" ) );
	dialog.Show();
}

/*
=================
CMenuMain::Key
=================
*/
bool CMenuMain::KeyDown( int key )
{
	if( UI::Key::IsEscape( key ) )
	{
		if ( CL_IsActive( ))
		{
			if( !dialog.IsVisible() )
				UI_CloseMenu();
		}
		else
		{
			QuitDialogCb( );
		}
		return true;
	}
	return CMenuFramework::KeyDown( key );
}

/*
=================
UI_Main_HazardCourse
=================
*/
void CMenuMain::HazardCourseCb()
{
	if( EngFuncs::GetCvarFloat( "host_serverstate" ) && EngFuncs::GetCvarFloat( "maxplayers" ) > 1 )
		EngFuncs::HostEndGame( "end of the game" );

	EngFuncs::CvarSetValue( "skill", 1.0f );
	EngFuncs::CvarSetValue( "deathmatch", 0.0f );
	EngFuncs::CvarSetValue( "teamplay", 0.0f );
	EngFuncs::CvarSetValue( "pausable", 1.0f ); // singleplayer is always allowing pause
	EngFuncs::CvarSetValue( "coop", 0.0f );
	EngFuncs::CvarSetValue( "maxplayers", 1.0f ); // singleplayer

	EngFuncs::PlayBackgroundTrack( NULL, NULL );

	EngFuncs::ClientCmd( false, "hazardcourse\n" );
}

void CMenuMain::_Init( void )
{
	// strings must be loaded before L() when the menu opens from the command line
	UI_LoadDeferredData();

	if( gMenu.m_gameinfo.trainmap[0] && stricmp( gMenu.m_gameinfo.trainmap, gMenu.m_gameinfo.startmap ) != 0 )
		bTrainMap = true;
	else bTrainMap = false;

	if( EngFuncs::GetCvarFloat( "host_allow_changegame" ))
		bCustomGame = true;
	else bCustomGame = false;

	// console
	console.SetNameAndStatus( L( "GameUI_Console" ), NULL );
	console.iFlags |= QMF_NOTIFY;
	console.SetPicture( PC_CONSOLE );
	console.SetVisibility( gpGlobals->developer );
	SET_EVENT_MULTI( console.onReleased,
	{
		UI_SetActiveMenu( false );
		EngFuncs::KEY_SetDest( KEY_CONSOLE );
	});

	resumeGame.SetNameAndStatus( L( "GameUI_GameMenu_ResumeGame" ), L( "StringsList_188" ) );
	resumeGame.SetPicture( PC_RESUME_GAME );
	resumeGame.iFlags |= QMF_NOTIFY;
	resumeGame.onReleased = UI_CloseMenu;

	disconnect.SetNameAndStatus( L( "GameUI_GameMenu_Disconnect" ), L( "Disconnect from server." ) );
	disconnect.SetPicture( PC_DISCONNECT );
	disconnect.iFlags |= QMF_NOTIFY;
	disconnect.onReleased = VoidCb( &CMenuMain::DisconnectDialogCb );

	newGame.SetNameAndStatus( L( "GameUI_NewGame" ), L( "StringsList_189" ) );
	newGame.SetPicture( PC_NEW_GAME );
	newGame.iFlags |= QMF_NOTIFY;
	newGame.onReleased = UI_NewGame_Menu;

	hazardCourse.SetNameAndStatus( L( "GameUI_TrainingRoom" ), L( "StringsList_190" ) );
	hazardCourse.SetPicture( PC_HAZARD_COURSE );
	hazardCourse.iFlags |= QMF_NOTIFY;
	hazardCourse.onReleasedClActive = VoidCb( &CMenuMain::HazardCourseDialogCb );
	hazardCourse.onReleased = VoidCb( &CMenuMain::HazardCourseCb );

	multiPlayer.SetNameAndStatus( L( "GameUI_Multiplayer" ), L( "StringsList_198" ) );
	multiPlayer.SetPicture( PC_MULTIPLAYER );
	multiPlayer.iFlags |= QMF_NOTIFY;
	multiPlayer.onReleased = UI_MultiPlayer_Menu;

	configuration.SetNameAndStatus( L( "GameUI_Options" ), L( "StringsList_193" ) );
	configuration.SetPicture( PC_CONFIG );
	configuration.iFlags |= QMF_NOTIFY;
	configuration.onReleased = UI_Options_Menu;

	saveRestore.iFlags |= QMF_NOTIFY;

	customGame.SetNameAndStatus( L( "GameUI_ChangeGame" ), L( "StringsList_530" ) );
	customGame.SetPicture( PC_CUSTOM_GAME );
	customGame.iFlags |= QMF_NOTIFY;
	customGame.onReleased = UI_CustomGame_Menu;

	// TODO: add readme screen later
	readme.SetNameAndStatus( L("View Readme"), L( "StringsList_194" ) );
	readme.SetPicture( PC_VIEW_README );
	readme.iFlags |= QMF_NOTIFY;

	previews.SetNameAndStatus( L( "Previews" ), L( "StringsList_400" ) );
	previews.SetPicture( PC_PREVIEWS );
	previews.iFlags |= QMF_NOTIFY;
	SET_EVENT( previews.onReleased, EngFuncs::ShellExecute( MenuStrings[ IDS_MEDIA_PREVIEWURL ], NULL, false ) );

	quit.SetNameAndStatus( L( "GameUI_GameMenu_Quit" ), L( "GameUI_QuitConfirmationText" ) );
	quit.SetPicture( PC_QUIT );
	quit.iFlags |= QMF_NOTIFY;
	quit.onReleased = VoidCb( &CMenuMain::QuitDialogCb );

	quitButton.SetPicture( ART_CLOSEBTN_N, ART_CLOSEBTN_F, ART_CLOSEBTN_D );
	quitButton.iFlags = QMF_MOUSEONLY;
	quitButton.eFocusAnimation = QM_HIGHLIGHTIFFOCUS;
	quitButton.onReleased = VoidCb( &CMenuMain::QuitDialogCb );

	minimizeBtn.SetPicture( ART_MINIMIZE_N, ART_MINIMIZE_F, ART_MINIMIZE_D );
	minimizeBtn.iFlags = QMF_MOUSEONLY;
	minimizeBtn.eFocusAnimation = QM_HIGHLIGHTIFFOCUS;
	minimizeBtn.onReleased.SetCommand( false, "minimize\n" );

	if ( gMenu.m_gameinfo.gamemode == GAME_MULTIPLAYER_ONLY || gMenu.m_gameinfo.startmap[0] == 0 )
		newGame.SetGrayed( true );

	if ( gMenu.m_gameinfo.gamemode == GAME_SINGLEPLAYER_ONLY )
		multiPlayer.SetGrayed( true );

	// if ( gMenu.m_gameinfo.gamemode == GAME_MULTIPLAYER_ONLY )
	// {
	// 	saveRestore.SetGrayed( true );
	// 	hazardCourse.SetGrayed( true );
	// }

	// too short execute string - not a real command
	if( strlen( MenuStrings[IDS_MEDIA_PREVIEWURL] ) <= 3 )
	{
		previews.SetGrayed( true );
	}

	// server.dll needs for reading savefiles or startup newgame
	if( !EngFuncs::CheckGameDll( ))
	{
		saveRestore.SetGrayed( true );
		hazardCourse.SetGrayed( true );
		newGame.SetGrayed( true );
	}

	// no engine version text in the corner, like Steam
	EngFuncs::CvarSetValue( "scr_drawversion", 0.0f );

	SteamStyle( stResume, L( "GameUI_GameMenu_ResumeGame" ));
	stResume.onReleased = UI_CloseMenu;
	SteamStyle( stDisconnect, L( "GameUI_GameMenu_Disconnect" ));
	stDisconnect.onReleased = VoidCb( &CMenuMain::DisconnectDialogCb );
	SteamStyle( stPlayerList, L( "GameUI_GameMenu_PlayerList" ));
	stPlayerList.onReleased = UI_SteamPlayerList_Menu;
	SteamStyle( stNewGame, L( "GameUI_GameMenu_NewGame" ));
	stNewGame.onReleased = UI_SteamCreateServer_Menu;
	s_pMainMenu = this;
	SteamStyle( stFindServers, L( "GameUI_GameMenu_FindServers" ));
	stFindServers.onReleased = UI_InternetGames_Menu;
	SteamStyle( stOptions, L( "GameUI_GameMenu_Options" ));
	stOptions.onReleased = UI_SteamOptions_Menu;
	SteamStyle( stQuit, L( "GameUI_GameMenu_Quit" ));
	stQuit.onReleased = VoidCb( &CMenuMain::QuitDialogCb );

	stLogo.SetPicture( "resource/game_menu.tga" );
	stLogo.SetRenderMode( QM_DRAWTRANS );
	stLogo.iFlags = QMF_INACTIVE;

	if( FBitSet( gMenu.m_gameinfo.flags, GFL_ANIMATED_TITLE ))
	{
		if( !uiStatic.lowmemory && animatedBanner.TryLoad())
			AddItem( animatedBanner );
	}
	else
	{
		AddItem( movieBanner );
	}

	dialog.Link( this );

	AddItem( banner );
	// Steam GameUI has no Console entry (use ~)
	AddItem( stResume );
	AddItem( stDisconnect );
	AddItem( stPlayerList );
	AddItem( stNewGame );
	AddItem( stFindServers );
	AddItem( stOptions );
	AddItem( stQuit );
	AddItem( stLogo );
	// the Steam mark and "Servers" in the bottom right corner: off unless ui_steamcorner 1
	EngFuncs::CvarRegister( "ui_steamcorner", "0", FCVAR_ARCHIVE );
	SteamStyle( stServers, T( "Servers" ));
	stServers.eTextAlignment = QM_RIGHT;
	stServers.iFlags = 0; // no shadow; grey, white under the mouse, like the Steam mark's pictures
	stServers.colorBase = PackRGBA( 148, 148, 148, 128 ); // the Steam mark's own grey, half see-through like it
	stServers.colorFocus = PackRGBA( 255, 255, 255, 255 );
	stServers.onReleased = UI_InternetGames_Menu;
	AddItem( stServers );
	// Steam's own picture from the game files (grey, white under the mouse): opens the Steam app
	stSteam.SetPicture( "resource/steam_menu.tga", "resource/steam_menu_mouseover.tga" );
	stSteam.SetRenderMode( QM_DRAWTRANS, QM_DRAWTRANS, QM_DRAWTRANS );
	stSteam.colorBase = PackRGBA( 255, 255, 255, 128 ); // half see-through over the background
	SET_EVENT( stSteam.onReleased, EngFuncs::ShellExecute( "steam://open/main", NULL, false ) );
	if( EngFuncs::FileExists( "resource/steam_menu.tga" ))
		AddItem( stSteam );
}

/*
=================
UI_Main_Init
=================
*/
void CMenuMain::VidInit( bool connected )
{
	int hoffset = ( 70 / 640.0 ) * 1024.0;

	// in original menu Previews is located at specific point
	int previews_voffset = ( 404 / 480.0 ) * 768.0;

	// no visible console button gap
	int ygap = (( 404 - 373 ) / 480.0 ) * 768.0;

	// statically positioned items
	minimizeBtn.SetRect( uiStatic.width - 72, 13, 32, 32 );
	quitButton.SetRect( uiStatic.width - 36, 13, 32, 32 );

	previews.SetCoord( hoffset, previews_voffset );
	quit.SetCoord( hoffset, previews_voffset + ygap );

	// let's start calculating positions
	int yoffset = previews_voffset - ygap;

	readme.SetCoord( hoffset, yoffset );
	yoffset -= ygap;

	if( bCustomGame )
	{
		customGame.SetCoord( hoffset, yoffset );
		yoffset -= ygap;
	}

	multiPlayer.SetCoord( hoffset, yoffset );
	yoffset -= ygap;

	bool single = gpGlobals->maxClients < 2;

	saveRestore.SetCoord( hoffset, yoffset );
	yoffset -= ygap;

	configuration.SetCoord( hoffset, yoffset );
	yoffset -= ygap;

	if( bTrainMap )
	{
		hazardCourse.SetCoord( hoffset, yoffset );
		yoffset -= ygap;
	}

	newGame.SetCoord( hoffset, yoffset );
	yoffset -= ygap;

	if( connected )
	{
		resumeGame.SetCoord( hoffset, yoffset );
		yoffset -= ygap;

		if( !single )
		{
			disconnect.SetCoord( hoffset, yoffset );
			yoffset -= ygap;
		}
	}

	console.SetCoord( hoffset, yoffset );
	yoffset -= ygap;

	// Steam layout, in 1024x768 menu space measured from the Windows build:
	// text left edge x=85, 51px per row, Quit at the bottom, logo under it
	// (font size is in screen pixels, so it is scaled here)
	// a new font only for a new size, or when the font manager deleted them all: one made on every
	// screen change had the same texture name as the old one, and freeing either took the text away
	{
		static int stTall = -1, stGen = -1;
		int tall = (int)( 24 * uiStatic.scaleY );
		if( !stFont || tall != stTall || stGen != g_FontMgr->m_iGeneration )
		{
			stFont = CFontBuilder( "Trebuchet MS Bold", 24 * uiStatic.scaleY, 1000 ).Create();
			svFont = CFontBuilder( "Tahoma Bold", 12 * uiStatic.scaleY, 700 ).Create(); // the real bold face (plain "Tahoma" drew thin)
			stTall = tall;
			stGen = g_FontMgr->m_iGeneration;
		}
	}
	CMenuAction *items[] = { &stResume, &stDisconnect, &stPlayerList, &stNewGame, &stFindServers, &stOptions, &stQuit };
	for( CMenuAction *it : items )
	{
		it->font = stFont;
		it->charSize = 28;
	}

	const int sx = 85, row = 51;
	int sy = 672;
	stQuit.SetRect( sx, sy, 400, 34 ); sy -= row;
	stOptions.SetRect( sx, sy, 400, 34 ); sy -= row;
	stFindServers.SetRect( sx, sy, 400, 34 ); sy -= row;
	stNewGame.SetRect( sx, sy, 400, 34 ); sy -= row;

	bool stSingle = gpGlobals->maxClients < 2;
	sy -= row; // blank row (GameMenu.res item "8")
	if( connected && !stSingle )
	{
		stPlayerList.SetRect( sx, sy, 400, 34 ); sy -= row;
		stDisconnect.SetRect( sx, sy, 400, 34 ); sy -= row;
	}
	stResume.SetRect( sx, sy, 400, 34 );

	stResume.SetVisibility( connected );
	stDisconnect.SetVisibility( connected && !stSingle );
	stPlayerList.SetVisibility( connected && !stSingle );

	stLogo.SetRect( sx - 3, 730, 207, 32 );
	// in the corner, as small as the Windows build's (measured from its screenshot: 90x15, 21 from the
	// right and bottom edges, "Servers" in small bold letters just above it)
	// (the picture is 196x32 with its left 74 px empty: drawn 137x22, the mark itself is 85 wide, as in the Windows build)
	stSteam.SetRect( uiStatic.width - 137 - 21, 768 - 21 - 22, 137, 22 );
	// right-aligned with the Steam mark, one row above it
	// (as wide as the longest translation, "Servidores": no click area far left of the word)
	stServers.SetRect( uiStatic.width - 180 - 21, 768 - 21 - 22 - 20, 180, 16 );
	stServers.font = svFont;
	stServers.charSize = 12;
	{
		bool corner = EngFuncs::GetCvarFloat( "ui_steamcorner" ) != 0.0f;
		stSteam.SetVisibility( corner );
		stServers.SetVisibility( corner );
	}

	// now figure out what's visible
	resumeGame.SetVisibility( connected );
	disconnect.SetVisibility( connected && !single );

	// they exist in the original and can be mistakenly clicked
	newGame.SetVisibility( false );

	if( connected && single )
	{
		saveRestore.SetNameAndStatus( L( "Save\\Load Game" ), L( "StringsList_192" ) );
		saveRestore.SetPicture( PC_SAVE_LOAD_GAME );
		saveRestore.onReleased = UI_SaveLoad_Menu;
	}
	else
	{
		saveRestore.SetNameAndStatus( L( "GameUI_LoadGame" ), L( "StringsList_191" ) );
		saveRestore.SetPicture( PC_LOAD_GAME );
		saveRestore.onReleased = UI_LoadGame_Menu;
	}
}

void CMenuMain::_VidInit()
{
	VidInit( CL_IsActive() );
}

void CMenuMain::Think()
{
	if( gpGlobals->developer )
	{
		if( !console.IsVisible( ))
			console.Show();
	}
	else
	{
		if( console.IsVisible( ))
			console.Hide();
	}

	CMenuFramework::Think();
}

ADD_MENU( menu_main, CMenuMain, UI_Main_Menu );

/*
=================
UI_QuitDialog_f

called by the engine when the OS asks to quit (window close button, Cmd+Q on macOS...)
=================
*/
static void UI_QuitDialog_f( void )
{
	// nothing to lose, quit immediately
	if( !CL_IsActive( ))
	{
		EngFuncs::ClientCmd( false, "quit \"menu\"\n" );
		return;
	}

	if( !UI_IsVisible( ))
		UI_Main_Menu();

	menu_main->QuitDialogCb();
}
ADD_COMMAND( menu_quit, UI_QuitDialog_f );
