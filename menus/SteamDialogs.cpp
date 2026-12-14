/*
SteamDialogs.cpp -- Steam CS 1.6 GameUI dialogs: Advanced multiplayer options,
Create server, Player list, Quit / Disconnect confirmation

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
*/
#include <dlfcn.h>
#include "SteamUI.h"
#include "SteamRes.h"
#include "CFGScript.h"
#include "Scissor.h"
#include "keydefs.h"
#include "utlvector.h"

using namespace SteamUI;

// localized string with English fallback for keys missing from gameui_english.txt
static const char *LF( const char *key, const char *fallback )
{
	const char *t = L( key );
	return ( t && strcmp( t, key )) ? t : fallback;
}

scrvardef_t *UI_GetScriptVars( bool server );
void UI_SaveScriptConfig( void );
void UI_LoadDeferredData( void );
void UI_ApplyServerSettings( void );

// ---------------------------------------------------------------------
// scrolling panel (CPanelListPanel)
class CSteamScrollPage : public CSteamPage
{
public:
	typedef CSteamPage BaseClass;
	CSteamScrollPage() { m_iScroll = 0; iContentH = 0; m_bDrag = false; m_iGrab = 0; }
	// scrollbar thumb in screen pixels
	void Thumb( int &ty, int &th ) const
	{
		int bw = S( 18 ), track = m_scSize.h - 2 * bw, maxScroll = MaxScroll();
		th = maxScroll > 0 ? Q_max( S( 28 ), track * size.h / Q_max( 1, iContentH )) : track;
		ty = m_scPos.y + bw + ( maxScroll > 0 ? ( track - th ) * m_iScroll / maxScroll : 0 );
	}
	Point GetPositionOffset() const override
	{
		Point p = m_scPos;
		p.y -= S( m_iScroll );
		return p;
	}
	void Draw() override
	{
		UpdateDrag();
		Box( m_scPos.x, m_scPos.y, m_scSize.w, m_scSize.h, ControlBG, false );
		for( int i = 0; i < m_pItems.Count(); i++ )
		{
			CMenuBaseItem *it = m_pItems[i];
			Point p = it->GetRenderPosition();
			Size sz = it->GetRenderSize();
			bool inside = p.y >= m_scPos.y && p.y + sz.h <= m_scPos.y + m_scSize.h;
			if( inside ) it->iFlags &= ~QMF_HIDDEN;
			else it->iFlags |= QMF_HIDDEN;
		}
		UI::Scissor::PushScissor( Point( m_scPos.x + 1, m_scPos.y + 1 ), Size( m_scSize.w - 2 - S( 18 ), m_scSize.h - 2 ));
		CMenuItemsHolder::Draw();
		UI::Scissor::PopScissor();

		// scrollbar
		int bw = S( 18 );
		int bx = m_scPos.x + m_scSize.w - bw;
		Box( bx, m_scPos.y, bw, bw, ControlBG, true );
		Arrow( bx + bw / 2, m_scPos.y + bw / 2, S( 8 ), true, DimText );
		UI_FillRect( bx, m_scPos.y + bw, bw, m_scSize.h - 2 * bw, ControlDarkBG );
		Box( bx, m_scPos.y + m_scSize.h - bw, bw, bw, ControlBG, true );
		Arrow( bx + bw / 2, m_scPos.y + m_scSize.h - bw / 2, S( 8 ), false, DimText );
		if( MaxScroll() > 0 )
		{
			int ty, th;
			Thumb( ty, th );
			Box( bx, ty, bw, th, ControlBG, true );
		}
	}
	bool MouseMove( int x, int y ) override
	{
		if( m_bDrag )
			return true; // (UpdateDrag, every frame)
		if( !UI_CursorInRect( m_scPos.x, m_scPos.y, m_scSize.w - S( 18 ), m_scSize.h ))
			return true; // keep focus on the page but don't hover hidden rows
		return BaseClass::MouseMove( x, y );
	}
	bool KeyDown( int key ) override
	{
		if( key == K_MWHEELUP || key == K_MWHEELDOWN )
		{
			ScrollBy(( key == K_MWHEELUP ? -28 : 28 ) * WheelRows() / 3 );
			return true;
		}
		if( UI::Key::IsLeftMouse( key ))
		{
			int bw = S( 18 );
			int bx = m_scPos.x + m_scSize.w - bw;
			if( UI_CursorInRect( bx, m_scPos.y, bw, bw )) { ScrollBy( -28 ); return true; }
			if( UI_CursorInRect( bx, m_scPos.y + m_scSize.h - bw, bw, bw )) { ScrollBy( 28 ); return true; }
			if( UI_CursorInRect( bx, m_scPos.y, bw, m_scSize.h ))
			{
				// drag the thumb; beside it, it jumps under the pointer and is held
				int ty, th;
				Thumb( ty, th );
				bool on = uiStatic.cursorY >= ty && uiStatic.cursorY < ty + th;
				m_iGrab = on ? uiStatic.cursorY - ty : th / 2;
				m_bDrag = MaxScroll() > 0;
				return true;
			}
			if( !UI_CursorInRect( m_scPos, m_scSize ))
				return false;
		}
		return BaseClass::KeyDown( key );
	}
	bool KeyUp( int key ) override
	{
		if( UI::Key::IsLeftMouse( key ) && m_bDrag ) { m_bDrag = false; return true; }
		return BaseClass::KeyUp( key );
	}
	// every frame: also while the pointer is past the page's edge (see CSteamList::UpdateDrag)
	void UpdateDrag( void )
	{
		if( m_bDrag && !g_bCursorDown ) m_bDrag = false;
		if( !m_bDrag ) return;
		int ty, th;
		Thumb( ty, th );
		int range = m_scSize.h - 2 * S( 18 ) - th;
		int to = range > 0 ? bound( 0, ( uiStatic.cursorY - m_iGrab - m_scPos.y - S( 18 )) * MaxScroll() / range, MaxScroll()) : 0;
		if( to == m_iScroll ) return;
		m_iScroll = to;
		CalcItemsPositions();
	}
	void ScrollBy( int d )
	{
		m_iScroll = bound( 0, m_iScroll + d, MaxScroll());
		CalcItemsPositions();
	}
	int MaxScroll() const { return Q_max( 0, iContentH - size.h + 8 ); }
	void ResetScroll() { m_iScroll = 0; }
	int iContentH;
private:
	int m_iScroll;
	bool m_bDrag;
	int m_iGrab;
};

// one row bound to a script variable
struct scriptrow_t
{
	scrvardef_t *var;
	CSteamLabel *label;
	CSteamCheck *check;
	CSteamEntry *entry;
	CSteamCombo *combo;
};

// builds controls for user.scr / settings.scr in a scroll panel
class CSteamScriptPanel
{
public:
	CSteamScriptPanel() { m_bServer = false; }
	~CSteamScriptPanel() { Clear(); }

	void Build( CSteamScrollPage &page, bool server, int width )
	{
		m_bServer = server;
		Clear();
		int y = 6;
		for( scrvardef_t *var = UI_GetScriptVars( server ); var; var = var->next )
		{
			scriptrow_t row = {};
			row.var = var;
			const char *desc = L( var->desc[0] == '#' ? var->desc + 1 : var->desc );
			if( var->type == T_BOOL )
			{
				row.check = new CSteamCheck();
				row.check->szName = desc;
				row.check->SetRect( 8, y, width - 30, 24 );
				page.AddItem( row.check );
			}
			else
			{
				row.label = new CSteamLabel();
				row.label->szName = desc;
				row.label->SetRect( 12, y, width - 190 - 16, 24 );
				page.AddItem( row.label );
				if( var->type == T_LIST )
				{
					row.combo = new CSteamCombo();
					int idx = 0;
					for( scrvarlistentry_t *e = var->list.pEntries; e; e = e->next, idx++ )
					{
						char val[32];
						snprintf( val, sizeof( val ), "%g", e->flValue );
						row.combo->AddItem( L( e->szName[0] == '#' ? e->szName + 1 : e->szName ), val );
					}
					row.combo->SetRect( width - 190, y, 170, 24 );
					page.AddItem( row.combo );
				}
				else
				{
					row.entry = new CSteamEntry();
					row.entry->iMaxLength = 64;
					row.entry->SetRect( width - 190, y, 170, 24 );
					page.AddItem( row.entry );
				}
			}
			m_Rows.AddToTail( row );
			y += 30;
		}
		page.iContentH = y;
	}

	const char *CurrentValue( scrvardef_t *var )
	{
		if( !m_bServer )
		{
			const char *v = EngFuncs::GetCvarString( var->name );
			if( v && *v ) return v;
		}
		return var->value;
	}

	void Load()
	{
		FOR_EACH_VEC( m_Rows, i )
		{
			scriptrow_t &r = m_Rows[i];
			const char *v = CurrentValue( r.var );
			if( r.check ) r.check->bChecked = atof( v ) != 0.0f;
			if( r.entry )
			{
				// Valve's settings.scr numbers end in a dot ("32."): shown as 32, like Windows
				char clean[128];
				Q_strncpy( clean, v, sizeof( clean ));
				size_t n = strlen( clean );
				if( r.var->type == T_NUMBER && n > 1 && strchr( clean, '.' ))
				{
					while( n > 1 && clean[n - 1] == '0' ) clean[--n] = 0;
					if( clean[n - 1] == '.' ) clean[--n] = 0;
				}
				r.entry->SetBuffer( clean );
			}
			if( r.combo ) { if( !r.combo->SelectValueFloat( atof( v ))) r.combo->Select( 0 ); }
		}
	}

	void Save()
	{
		FOR_EACH_VEC( m_Rows, i )
		{
			scriptrow_t &r = m_Rows[i];
			char v[MAX_STRING];
			if( r.check ) Q_strncpy( v, r.check->bChecked ? "1" : "0", sizeof( v ));
			else if( r.entry ) Q_strncpy( v, r.entry->GetBuffer(), sizeof( v ));
			else if( r.combo ) Q_strncpy( v, r.combo->GetValue(), sizeof( v ));
			else continue;
			Q_strncpy( r.var->value, v, sizeof( r.var->value ));
			if( !m_bServer )
				EngFuncs::CvarSetString( r.var->name, v );
		}
		UI_SaveScriptConfig();
	}

	const char *Value( const char *name )
	{
		FOR_EACH_VEC( m_Rows, i )
		{
			scriptrow_t &r = m_Rows[i];
			if( strcmp( r.var->name, name )) continue;
			if( r.entry ) return r.entry->GetBuffer();
			if( r.combo ) return r.combo->GetValue();
			if( r.check ) return r.check->bChecked ? "1" : "0";
		}
		return NULL;
	}

private:
	void Clear()
	{
		FOR_EACH_VEC( m_Rows, i )
		{
			delete m_Rows[i].label;
			delete m_Rows[i].check;
			delete m_Rows[i].entry;
			delete m_Rows[i].combo;
		}
		m_Rows.RemoveAll();
	}
	CUtlVector<scriptrow_t> m_Rows;
	bool m_bServer;
};

// ---------------------------------------------------------------------
// Advanced multiplayer options (MultiplayerAdvancedDialog.res)
class CSteamMPAdvanced : public CSteamFrame
{
public:
	typedef CSteamFrame BaseClass;
	CSteamMPAdvanced() : BaseClass( "SteamMPAdvanced" ) { SetDialogSize( 472, 376 ); m_bBuilt = false; }
	void Show() override
	{
		UI_LoadDeferredData();
		Init();
		if( !m_bBuilt )
		{
			panelHelper.Build( panel, false, 442 - 18 );
			m_bBuilt = true;
		}
		panel.ResetScroll();
		BaseClass::Show();
		panelHelper.Load();
	}
private:
	void _Init() override
	{
		szTitle = L( "GameUI_MultiplayerAdvanced" );
		panel.SetRect( 16, 56, 442, 274 );
		AddItem( panel );
		ok.szName = L( "GameUI_OK" );
		ok.bDefault = true;
		ok.SetRect( 308, 338, 72, 24 );
		ok.onReleased.pExtra = this;
		SET_EVENT_MULTI( ok.onReleased,
		{
			CSteamMPAdvanced *self = (CSteamMPAdvanced *)pExtra;
			self->panelHelper.Save();
			self->Hide();
		});
		cancel.szName = L( "GameUI_Cancel" );
		cancel.SetRect( 388, 338, 72, 24 );
		cancel.onReleased.pExtra = this;
		SET_EVENT_MULTI( cancel.onReleased, { ((CSteamMPAdvanced *)pExtra)->Hide(); });
		AddItem( ok );
		AddItem( cancel );
	}
	CSteamScrollPage panel;
	CSteamScriptPanel panelHelper;
	CSteamButton ok, cancel;
	bool m_bBuilt;
};
ADD_MENU( menu_steammpadvanced, CSteamMPAdvanced, UI_SteamMPAdvanced_Menu );

// ---------------------------------------------------------------------
// radio button (bot difficulty)
class CSteamRadio : public CSteamCheck
{
public:
	void Draw() override
	{
		int bs = S( 12 );
		int bx = m_scPos.x + S( 4 ), by = m_scPos.y + ( m_scSize.h - bs ) / 2;
		// round-ish sunken well
		UI_FillRect( bx + 2, by, bs - 4, bs, WindowBG );
		UI_FillRect( bx, by + 2, bs, bs - 4, WindowBG );
		UI_FillRect( bx + 2, by, bs - 4, 1, BorderDark );
		UI_FillRect( bx, by + 2, 1, bs - 4, BorderDark );
		UI_FillRect( bx + 2, by + bs - 1, bs - 4, 1, BorderBright );
		UI_FillRect( bx + bs - 1, by + 2, 1, bs - 4, BorderBright );
		if( bChecked )
			UI_FillRect( bx + bs / 2 - S( 2 ), by + bs / 2 - S( 2 ), S( 4 ), S( 4 ), BrightControl );
		Text( Font(), bx + bs + S( 6 ), m_scPos.y, m_scSize.w - bs - S( 10 ), m_scSize.h, szName,
			UI_CursorInRect( m_scPos, m_scSize ) ? BrightText : BaseText );
	}
	bool KeyUp( int key ) override
	{
		bool hit = UI::Key::IsLeftMouse( key ) && m_bPressed && UI_CursorInRect( m_scPos, m_scSize );
		m_bPressed = false;
		if( !hit ) return false;
		bChecked = true;
		_Event( QM_CHANGED );
		PlayLocalSound( uiStatic.sounds[SND_GLOW] );
		return true;
	}
};

class CSteamDivider : public CMenuBaseItem
{
public:
	CSteamDivider() { iFlags |= QMF_INACTIVE; }
	void Draw() override
	{
		UI_FillRect( m_scPos.x, m_scPos.y, m_scSize.w, Q_max( 1, S( 1 )), BorderDark );
		UI_FillRect( m_scPos.x, m_scPos.y + Q_max( 1, S( 1 )), m_scSize.w, Q_max( 1, S( 1 )), BorderBright );
	}
};

// ---------------------------------------------------------------------
// Create server (CreateMultiplayerGameDialog: Server + Game pages)
class CSteamCreateServer : public CSteamFrame
{
public:
	typedef CSteamFrame BaseClass;
	CSteamCreateServer() : BaseClass( "SteamCreateServer" ) { SetDialogSize( 470, 444 ); m_bBuilt = false; }
	void Show() override;
	void Start();
	void SelectDifficulty( int d )
	{
		for( int i = 0; i < 4; i++ ) skill[i].bChecked = i == d;
	}
	void UpdateBotControls()
	{
		bool on = bots.bChecked;
		botCount.SetGrayed( !on );
		lBotCount.SetGrayed( !on );
		lBotDiff.SetGrayed( !on );
		for( int i = 0; i < 4; i++ ) skill[i].SetGrayed( !on );
	}
private:
	void _Init() override;
	CSteamTabs tabs;
	CSteamPage pServer;
	CSteamScrollPage pGame;
	CSteamScriptPanel gameHelper;
	CSteamLabel lMap, lBotCount, lBotDiff;
	CSteamCombo maps;
	CSteamDivider divider;
	CSteamCheck bots;
	CSteamEntry botCount;
	CSteamRadio skill[4];
	CSteamButton start, cancel;
	bool m_bBuilt;
};

void CSteamCreateServer::_Init()
{
	szTitle = L( "GameUI_CreateServer" );
	tabs.SetRect( 8, 32, m_iW - 16, m_iH - 32 - 44 );
	AddItem( tabs );
	pServer.SetRect( 10, 58, m_iW - 20, m_iH - 58 - 46 );
	pGame.SetRect( 18, 66, m_iW - 36, m_iH - 66 - 54 );
	AddItem( pServer );
	AddItem( pGame );
	tabs.AddPage( L( "GameUI_Server" ), &pServer );
	tabs.AddPage( L( "GameUI_Game" ), &pGame );

	// cstrike/resource/CreateMultiplayerGameServerPage.res
	lMap.szName = L( "Cstrike_Listen_MapName" );
	lMap.SetRect( 28, 28, 38, 24 );
	pServer.AddItem( lMap );
	maps.iVisibleRows = 14;
	maps.SetRect( 66, 28, 174, 24 );
	pServer.AddItem( maps );
	divider.SetRect( 28, 70, 280, 2 );
	pServer.AddItem( divider );

	bots.szName = L( "Cstrike_Bot_IncludeBots" );
	bots.SetRect( 21, 83, 320, 24 );
	bots.onChanged.pExtra = this;
	SET_EVENT_MULTI( bots.onChanged, { ((CSteamCreateServer *)pExtra)->UpdateBotControls(); });
	pServer.AddItem( bots );
	lBotCount.szName = L( "Cstrike_Bot_NumberOfBots" );
	lBotCount.SetRect( 46, 110, 144, 24 );
	pServer.AddItem( lBotCount );
	botCount.iMaxLength = 2;
	botCount.SetRect( 192, 110, 48, 24 );
	pServer.AddItem( botCount );
	lBotDiff.szName = L( "Cstrike_Bot_Difficulty" );
	lBotDiff.SetRect( 46, 138, 140, 24 );
	pServer.AddItem( lBotDiff );
	static const char *diffNames[4] = { "Cstrike_Bot_Difficulty0", "Cstrike_Bot_Difficulty1", "Cstrike_Bot_Difficulty2", "Cstrike_Bot_Difficulty3" };
	for( int i = 0; i < 4; i++ )
	{
		skill[i].szName = L( diffNames[i] );
		skill[i].SetRect( 78, 160 + i * 22, 140, 24 );
		skill[i].onChanged.pExtra = this;
		pServer.AddItem( skill[i] );
	}
	SET_EVENT_MULTI( skill[0].onChanged, { ((CSteamCreateServer *)pExtra)->SelectDifficulty( 0 ); });
	SET_EVENT_MULTI( skill[1].onChanged, { ((CSteamCreateServer *)pExtra)->SelectDifficulty( 1 ); });
	SET_EVENT_MULTI( skill[2].onChanged, { ((CSteamCreateServer *)pExtra)->SelectDifficulty( 2 ); });
	SET_EVENT_MULTI( skill[3].onChanged, { ((CSteamCreateServer *)pExtra)->SelectDifficulty( 3 ); });

	start.szName = L( "GameUI_Start" );
	start.bDefault = true;
	start.SetRect( m_iW - 2 * 80 - 4, m_iH - 36, 72, 24 );
	start.onReleased.pExtra = this;
	SET_EVENT_MULTI( start.onReleased, { ((CSteamCreateServer *)pExtra)->Start(); });
	cancel.szName = L( "GameUI_Cancel" );
	cancel.SetRect( m_iW - 80 - 4, m_iH - 36, 72, 24 );
	cancel.onReleased.pExtra = this;
	SET_EVENT_MULTI( cancel.onReleased, { ((CSteamCreateServer *)pExtra)->Hide(); });
	AddItem( start );
	AddItem( cancel );
}

void CSteamCreateServer::Show()
{
	UI_LoadDeferredData();
	Init();
	if( !m_bBuilt )
	{
		gameHelper.Build( pGame, true, m_iW - 36 - 18 );
		m_bBuilt = true;
	}
	BaseClass::Show();
	tabs.Select( 0 );
	pGame.ResetScroll();
	gameHelper.Load();

	// maps
	maps.Clear();
	maps.AddItem( LF( "GameUI_RandomMap", "< Random Map >" ), "" );
	if( EngFuncs::CreateMapsList( true ))
	{
		char *afile = (char *)EngFuncs::COM_LoadFile( "maps.lst", NULL );
		char *pfile = afile;
		char token[1024];
		while( afile && ( pfile = EngFuncs::COM_ParseFile( pfile, token, sizeof( token ))) != NULL )
		{
			char name[64];
			Q_strncpy( name, token, sizeof( name ));
			if(( pfile = EngFuncs::COM_ParseFile( pfile, token, sizeof( token ))) == NULL )
			{
				maps.AddItem( name, name );
				break;
			}
			if( !strncmp( name, "tr_", 3 )) continue;
			maps.AddItem( name, name );
		}
		if( afile ) EngFuncs::COM_FreeFile( afile );
	}
	const char *last = EngFuncs::GetCvarString( "lastmapname" );
	if( !last || !*last || !maps.SelectValue( last ))
		maps.Select( 0 );

	// the game library's own bots (ReGameDLL: the official CS bots); YaPB was never loaded
	float quota = EngFuncs::GetCvarFloat( "bot_quota" );
	bots.bChecked = quota > 0;
	char buf[16];
	snprintf( buf, sizeof( buf ), "%d", quota > 0 ? (int)quota : 9 );
	botCount.SetBuffer( buf );
	int diff = (int)EngFuncs::GetCvarFloat( "bot_difficulty" ); // 0 easy .. 3 expert
	SelectDifficulty( bound( 0, diff, 3 ));
	UpdateBotControls();
}

void UI_ConnectionProgress_StartLocal( const char *cmd );
void UI_ServerSettingsCommands( char *buf, size_t size );
void CSteamCreateServer::Start()
{
	gameHelper.Save();

	char mapName[64];
	Q_strncpy( mapName, maps.GetValue(), sizeof( mapName ));
	if( !mapName[0] && maps.Count() > 1 )
	{
		maps.Select( EngFuncs::RandomLong( 1, maps.Count() - 1 ));
		Q_strncpy( mapName, maps.GetValue(), sizeof( mapName ));
	}
	if( !mapName[0] || !EngFuncs::IsMapValid( mapName ))
		return;

	int players = 32;
	const char *mp = gameHelper.Value( "maxplayers" );
	if( mp && atoi( mp ) > 0 ) players = bound( 2, atoi( mp ), MAX_CLIENTS );

	if( EngFuncs::GetCvarFloat( "host_serverstate" ))
	{
		if( EngFuncs::GetCvarFloat( "maxplayers" ) == 1.0f )
			EngFuncs::HostEndGame( "end of the game" );
		else
			EngFuncs::HostEndGame( "starting new server" );
	}

	EngFuncs::CvarSetValue( "deathmatch", 1.0f );
	EngFuncs::CvarSetString( "lastmapname", mapName );
	UI_ApplyServerSettings();
	EngFuncs::PlayBackgroundTrack( NULL, NULL );

	char cmd[1024];
	snprintf( cmd, sizeof( cmd ), "exec %s\n", EngFuncs::GetCvarString( "lservercfgfile" ));
	EngFuncs::ClientCmd( true, cmd );

	int quota = bots.bChecked ? bound( 0, atoi( botCount.GetBuffer()), players - 1 ) : 0;
	int difficulty = 1;
	for( int i = 0; i < 4; i++ ) if( skill[i].bChecked ) difficulty = i;

	Hide();
	// the dialog's settings again after "map" (the game library takes its defaults when it loads),
	// then the bots: the official ones, a map without a .nav file is analysed first (once, a minute)
	static char settings[3072];
	UI_ServerSettingsCommands( settings, sizeof( settings ));
	static char full[4096];
	// the loading window first (a local game loads in a second: it looked like nothing happened)
	snprintf( full, sizeof( full ),
		"disconnect;wait;wait;wait;maxplayers %i;latch;map %s;%sbot_difficulty %i;bot_quota %i\n",
		players, mapName, settings, difficulty, quota );
	UI_ConnectionProgress_StartLocal( full );
}

ADD_MENU( menu_steamcreateserver, CSteamCreateServer, UI_SteamCreateServer_Menu );

// ---------------------------------------------------------------------
// Player list (PlayerListDialog.res) -- names come from the client library
typedef int ( *pfnGetPlayers_t )( int *indexes, char ( *names )[64], int max );
typedef int ( *pfnPlayerMuted_t )( int index );
typedef void ( *pfnSetPlayerMuted_t )( int index, int muted );
typedef const char *( *pfnGetServerName_t )( void );

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

// the engine loads the client library with local symbol scope, so find its handle
static void *ClientSym( const char *name )
{
	static void *s_hClient = NULL;
	void *p = dlsym( RTLD_DEFAULT, name );
	if( p ) return p;
	if( !s_hClient )
	{
#ifdef __APPLE__
		for( uint32_t i = 0; i < _dyld_image_count(); i++ )
		{
			const char *img = _dyld_get_image_name( i );
			if( img && strstr( img, "cl_dlls/client" ))
			{
				s_hClient = dlopen( img, RTLD_LAZY | RTLD_NOLOAD );
				break;
			}
		}
#endif
		if( !s_hClient ) return NULL;
	}
	return dlsym( s_hClient, name );
}

class CPlayerListModel : public CMenuBaseModel
{
public:
	void Update() override
	{
		m_iCount = 0;
		pfnGetPlayers_t get = (pfnGetPlayers_t)ClientSym( "CS16Client_GetPlayers" );
		pfnPlayerMuted_t muted = (pfnPlayerMuted_t)ClientSym( "CS16Client_IsPlayerMuted" );
		if( get )
			m_iCount = get( m_Indexes, m_Names, 64 );
		for( int i = 0; i < m_iCount; i++ )
		{
			int m = muted ? muted( m_Indexes[i] ) : 0;
			Q_strncpy( m_Props[i], m > 0 ? LF( "GameUI_PlayerList_Muted", "Muted" ) : "", sizeof( m_Props[i] ));
		}
	}
	int GetColumns() const override { return 2; }
	int GetRows() const override { return m_iCount; }
	const char *GetCellText( int line, int column ) override
	{
		if( line < 0 || line >= m_iCount ) return "";
		return column == 0 ? m_Names[line] : m_Props[line];
	}
	int m_iCount = 0;
	int m_Indexes[64];
	char m_Names[64][64];
	char m_Props[64][32];
};

class CSteamPlayerList : public CSteamFrame
{
public:
	typedef CSteamFrame BaseClass;
	CSteamPlayerList() : BaseClass( "SteamPlayerList" ) { SetDialogSize( 467, 388 ); }
	void Show() override
	{
		BaseClass::Show();
		UpdateTitle();
		model.Update();
		list.SetCurrentIndex( 0 );
		UpdateMuteButton();
	}
	// GameUI: "Current players - %s1" with the server's name
	void UpdateTitle()
	{
		pfnGetServerName_t getName = (pfnGetServerName_t)ClientSym( "CS16Client_GetServerName" );
		const char *server = getName ? getName() : NULL;
		const char *fmt = SteamL( "#GameUI_PlayerListDialogTitle", "Current players - %s1" );
		const char *arg = strstr( fmt, "%s1" );
		if( !arg || !server || !server[0] )
		{
			Q_strncpy( m_szTitle, SteamL( "#GameUI_CurrentPlayers", "Current players" ), sizeof( m_szTitle ));
		}
		else
		{
			int pre = Q_min( (int)( arg - fmt ), (int)sizeof( m_szTitle ) - 1 );
			memcpy( m_szTitle, fmt, pre );
			m_szTitle[pre] = '\0';
			snprintf( m_szTitle + pre, sizeof( m_szTitle ) - pre, "%s%s", server, arg + 3 );
		}
		szTitle = m_szTitle;
	}
	void Think() override
	{
		BaseClass::Think();
		if( uiStatic.realTime > m_iNextUpdate )
		{
			model.Update();
			UpdateMuteButton();
			m_iNextUpdate = uiStatic.realTime + 1000;
		}
	}
	void UpdateMuteButton()
	{
		int line = list.GetCurrentIndex();
		pfnPlayerMuted_t muted = (pfnPlayerMuted_t)ClientSym( "CS16Client_IsPlayerMuted" );
		bool valid = line >= 0 && line < model.m_iCount && muted;
		int m = valid ? muted( model.m_Indexes[line] ) : -1;
		mute.SetGrayed( !valid || m < 0 );
		mute.szName = m > 0 ? SteamL( "#GameUI_UnmuteIngameVoice", "Unmute in-game voice" ) : SteamL( "#GameUI_MuteIngameVoice", "Mute in-game voice" );
	}
	void ToggleMute()
	{
		int line = list.GetCurrentIndex();
		pfnPlayerMuted_t muted = (pfnPlayerMuted_t)ClientSym( "CS16Client_IsPlayerMuted" );
		pfnSetPlayerMuted_t setMuted = (pfnSetPlayerMuted_t)ClientSym( "CS16Client_SetPlayerMuted" );
		if( line < 0 || line >= model.m_iCount || !muted || !setMuted ) return;
		int idx = model.m_Indexes[line];
		int m = muted( idx );
		if( m < 0 ) return;
		setMuted( idx, !m );
		model.Update();
		UpdateMuteButton();
	}
private:
	void _Init() override
	{
		// resource/PlayerListDialog.res
		CSteamRes res;
		res.Load( "resource/PlayerListDialog.res" );
		SetDialogSize( res.Wide( 467 ), res.Tall( 388 ));
		bSizeable = false;
		m_szTitle[0] = '\0';
		szTitle = SteamL( "#GameUI_CurrentPlayers", "Current players" );
		list.SetModel( &model );
		list.SetupColumn( 0, SteamL( "#GameUI_PlayerName", "Player name" ), 0.6f );
		list.SetupColumn( 1, SteamL( "#GameUI_Properties", "Properties" ), 0.4f );
		res.Place( list, "PlayerList", 28, 38, 410, 279 );
		list.onChanged.pExtra = this;
		SET_EVENT_MULTI( list.onChanged, { ((CSteamPlayerList *)pExtra)->UpdateMuteButton(); });
		AddItem( list );
		res.Place( mute, "MuteButton", 173, 326, 144, 24 );
		mute.onReleased.pExtra = this;
		SET_EVENT_MULTI( mute.onReleased, { ((CSteamPlayerList *)pExtra)->ToggleMute(); });
		AddItem( mute );
		close.szName = res.Label( "Button1", SteamL( "#GameUI_Close", "Close" ));
		res.Place( close, "Button1", 352, 352, 86, 24 );
		close.onReleased.pExtra = this;
		SET_EVENT_MULTI( close.onReleased, { ((CSteamPlayerList *)pExtra)->Hide(); });
		AddItem( close );
		m_iNextUpdate = 0;
	}
	CSteamList list;
	CPlayerListModel model;
	CSteamButton mute, close;
	int m_iNextUpdate;
	char m_szTitle[128];
};
ADD_MENU( menu_steamplayerlist, CSteamPlayerList, UI_SteamPlayerList_Menu );

// ---------------------------------------------------------------------
// Quit / Disconnect confirmation boxes (GameUI QueryBox style)
class CSteamQueryBox : public CSteamMessageBox
{
public:
	CSteamQueryBox() { bModalDim = false; }
};

static CSteamQueryBox *s_pQuitBox, *s_pDisconnectBox;

void UI_SteamQuit_Show( const char *message )
{
	if( !s_pQuitBox )
	{
		s_pQuitBox = new CSteamQueryBox();
		s_pQuitBox->szTitle = L( "GameUI_QuitConfirmationTitle" );
		s_pQuitBox->SetButtons( L( "GameUI_Quit" ), L( "GameUI_Cancel" ));
		SET_EVENT_MULTI( s_pQuitBox->onPositive, { EngFuncs::ClientCmd( false, "quit \"menu dialog\"\n" ); });
	}
	s_pQuitBox->SetMessage( message ? message : L( "GameUI_QuitConfirmationText" ));
	s_pQuitBox->Show();
}

static void ( *s_onDisconnectYes )( void );

void UI_SteamDisconnect_Show( void ( *onYes )( void ))
{
	s_onDisconnectYes = onYes;
	if( !s_pDisconnectBox )
	{
		s_pDisconnectBox = new CSteamQueryBox();
		s_pDisconnectBox->szTitle = L( "GameUI_GameMenu_Disconnect" );
		s_pDisconnectBox->SetButtons( L( "GameUI_GameMenu_Disconnect" ), L( "GameUI_Cancel" ));
		s_pDisconnectBox->SetMessage( L( "Really disconnect?" ));
		SET_EVENT_MULTI( s_pDisconnectBox->onPositive, { if( s_onDisconnectYes ) s_onDisconnectYes(); });
	}
	s_pDisconnectBox->Show();
}
