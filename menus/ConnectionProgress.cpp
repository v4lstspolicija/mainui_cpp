/*
ConnectionProgress.cpp -- Steam GameUI loading dialog
Copyright (C) 2017 mittorn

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
#include "extdll_menu.h"
#include "BaseMenu.h"
#include "Utils.h"

#include "ItemsHolder.h"
#include "SteamUI.h"
#include "SteamRes.h"

using namespace SteamUI;

// The engine keeps the menu up while connecting and reports each stage here
// (see CL_BeginMenuProgress in the engine). Layouts come from the player's
// Valve files, like GameUI's CLoadingDialog:
//   resource/LoadingDialog.res              connecting, loading
//   resource/LoadingDialogDualProgress.res  downloading
//   resource/LoadingDialogError.res         could not connect, kicked, rejected

static void Append( char *dst, const char *src, size_t size )
{
	size_t len = strlen( dst );
	if( len + 1 < size )
		Q_strncpy( dst + len, src, size - len );
}

enum EState
{
	STATE_NONE,
	STATE_CONNECTING,	// one progress bar
	STATE_DOWNLOAD,		// two progress bars, file name and time left
	STATE_ERROR		// message and Close
};

enum ESource
{
	SOURCE_CONSOLE,
	SOURCE_SERVERBROWSER,
	SOURCE_CREATEGAME
};

extern int g_iJoinVac;
class CMenuConnectionProgress : public CSteamFrame
{
public:
	typedef CSteamFrame BaseClass;
	CMenuConnectionProgress();

	void _Init() override;
	void _VidInit() override;
	void Draw() override;
	bool DrawAnimation() override { return true; }
	void OnClose() override;

	void Connect( const char *server, bool fromMenu );
	void ServerInfo();
	void Precache();
	void Download( const char *file, int current, int total, const char *comment );
	void DownloadEnd();
	void Disconnected();
	void Frame();
	void Error( const char *text );
	void SetText( const char *text ) { Q_strncpy( m_szInfo, text, sizeof( m_szInfo )); }

	EState m_iState;
	ESource m_iSource;

private:
	void SetState( EState st );
	void Cancel();
	void CloseDialog();
	void FormatTimeLeft( const char *comment );

	CSteamRes m_Res[3];	// per layout
	CSteamProgress progress, progress2;
	CSteamButton cancelButton;
	CSteamLabel infoLabel, fileLabel, timeLabel;
	CSteamCopyLabel dlLabel; // the server's download address (sv_downloadurl), click to copy
	CSteamLabel vacLabel; // Valve's "Note: This server is VAC-secured..." beside the VAC shield
	bool m_bVac = false; int m_iVacY = 0;
	bool JoinVac() const;
	CSteamLabel stageLabel; // what joining is doing now (engine cl_connect_stage) and for how long
	char m_szStage[512], m_szStageRaw[256];
	int m_iStageAt, m_iJoinAt; // realTime (ms) the step / the join started
	int m_iStageLines = 2; // lines the step text takes at the window's width: the window grows to fit
	void UpdateStage();
	char m_szDl[300], m_szDlShown[400];
	char m_szInfo[512];
	char m_szFile[256];
	char m_szTime[128];
	char m_szStartCmd[4096];
	int m_flStartAt; // realTime (ms) to send m_szStartCmd; 0 = none
	bool m_bCancelled;
public:
	static constexpr float LOCAL_START_SECS = 1.4f;
	void StartLocal( const char *cmd );
private:
	bool m_bResLoaded;
};

CMenuConnectionProgress::CMenuConnectionProgress() : CSteamFrame( "ConnectionProgress" )
{
	m_szInfo[0] = m_szFile[0] = m_szTime[0] = '\0';
	m_szDl[0] = m_szDlShown[0] = '\0';
	m_szStage[0] = m_szStageRaw[0] = '\0';
	m_iStageAt = m_iJoinAt = 0;
	m_szStartCmd[0] = 0;
	m_flStartAt = 0;
	m_iSource = SOURCE_CONSOLE;
	m_iState = STATE_NONE;
	m_bCancelled = false;
	m_bResLoaded = false;
	szName = "ConnectionProgress";
	SetDialogSize( 380, 112 );
}

void CMenuConnectionProgress::_Init( void )
{
	iFlags |= QMF_DIALOG;
	bShowClose = false;
	bSizeable = false;

	infoLabel.szName = m_szInfo;
	fileLabel.szName = m_szFile;
	timeLabel.szName = m_szTime;

	// GameUI draws the loading dialog's labels dull
	infoLabel.SetTextState( 1 );
	fileLabel.SetTextState( 1 );
	timeLabel.SetTextState( 1 );
	infoLabel.bWrap = false;

	cancelButton.onReleased = VoidCb( &CMenuConnectionProgress::OnClose );

	AddItem( infoLabel );
	AddItem( progress );
	AddItem( fileLabel );
	AddItem( timeLabel );
	AddItem( progress2 );
	AddItem( cancelButton );

	stageLabel.szName = m_szStage;
	stageLabel.bSmall = true;
	stageLabel.SetTextState( 1 );
	AddItem( stageLabel );

	dlLabel.szName = m_szDlShown;
	dlLabel.szCopy = m_szDl;
	dlLabel.bSmall = true;
	dlLabel.SetTextState( 1 );
	AddItem( dlLabel );
	vacLabel.szName = SteamL( "#VAC_ConnectingToSecureServer", "Note: This server is VAC-secured.\n\nCheating will result in a permanent ban." );
	vacLabel.bWrap = true;
	vacLabel.SetTextState( 1 );
	AddItem( vacLabel );
}

void CMenuConnectionProgress::_VidInit( void )
{
	if( !m_bResLoaded )
	{
		m_Res[0].Load( "resource/LoadingDialog.res" );
		m_Res[1].Load( "resource/LoadingDialogDualProgress.res" );
		m_Res[2].Load( "resource/LoadingDialogError.res" );
		m_bResLoaded = true;
	}

	if( m_iState == STATE_DOWNLOAD )
	{
		const CSteamRes &r = m_Res[1];
		SetDialogSize( r.Wide( 380 ), r.Tall( 176 ));
		r.Place( infoLabel, "InfoLabel", 20, 34, 340, 24 );
		r.Place( progress, "progress", 20, 58, 260, 24 );
		r.Place( fileLabel, "SecondaryProgressLabel", 20, 90, 340, 24 );
		r.Place( timeLabel, "TimeRemainingLabel", 20, 108, 340, 24 );
		r.Place( progress2, "Progress2", 20, 132, 260, 24 );
		r.Place( cancelButton, "CancelButton", 288, 132, 72, 24 );
		// the file and time labels may be cut to the bar width in the file; the text is longer
		fileLabel.size.w = timeLabel.size.w = Q_max( timeLabel.size.w, 340 );
		cancelButton.bDefault = true;
		szTitle = SteamL( "#GameUI_Loading", "Loading..." );
		cancelButton.szName = SteamL( "#GameUI_Cancel", "Cancel" );
		infoLabel.bWrap = false;
		progress.Show(); progress2.Show(); fileLabel.Show(); timeLabel.Show();
	}
	else if( m_iState == STATE_ERROR )
	{
		const CSteamRes &r = m_Res[2];
		SetDialogSize( r.Wide( 380 ), r.Tall( 136 ));
		r.Place( infoLabel, "InfoLabel", 20, 32, 340, 62 );
		r.Place( cancelButton, "CancelButton", 288, 98, 72, 24 );
		cancelButton.bDefault = true;
		szTitle = SteamL( "#GameUI_Disconnected", "Disconnected" );
		cancelButton.szName = SteamL( "#GameUI_Close", "Close" );
		infoLabel.bWrap = true;
		progress.Hide(); progress2.Hide(); fileLabel.Hide(); timeLabel.Hide();
	}
	else
	{
		const CSteamRes &r = m_Res[0];
		SetDialogSize( r.Wide( 380 ), r.Tall( 112 ));
		r.Place( infoLabel, "InfoLabel", 20, 34, 340, 24 );
		r.Place( progress, "progress", 20, 64, 260, 24 );
		r.Place( cancelButton, "CancelButton", 288, 64, 72, 24 );
		cancelButton.bDefault = false;
		szTitle = SteamL( "#GameUI_Loading", "Loading..." );
		cancelButton.szName = SteamL( "#GameUI_Cancel", "Cancel" );
		infoLabel.bWrap = false;
		progress.Show(); progress2.Hide(); fileLabel.Hide(); timeLabel.Hide();
	}

	// what is happening now, under the bars (not for the local game)
	if( m_iState != STATE_ERROR && m_iSource != SOURCE_CREATEGAME )
	{
		int h0 = m_iH;
		// a 1024x768-space line of the small font, plus a little room
		const int lineH = 14;
		SetDialogSize( m_iW, h0 + m_iStageLines * lineH + 4 );
		stageLabel.SetRect( 20, h0 - 8, m_iW - 40, m_iStageLines * lineH + 4 );
		stageLabel.bWrap = true;
		stageLabel.Show();
	}
	else stageLabel.Hide();

	// the server's download address under everything, while loading
	if( m_szDlShown[0] && m_iState != STATE_ERROR )
	{
		int h0 = m_iH;
		SetDialogSize( m_iW, h0 + 22 );
		dlLabel.SetRect( 20, h0 - 10, m_iW - 40, 20 );
		dlLabel.Show();
	}
	else dlLabel.Hide();

	// VAC-secured server: Valve's block at the bottom (LoadingDialogVAC.res: the 64x64 shield
	// resource/icon_vac.tga and the note beside it)
	m_bVac = JoinVac();
	if( m_bVac && m_iState != STATE_ERROR )
	{
		int h0 = m_iH;
		SetDialogSize( m_iW, h0 + 74 );
		m_iVacY = h0 - 6;
		vacLabel.SetRect( 100, m_iVacY, m_iW - 120, 64 );
		vacLabel.Show();
	}
	else vacLabel.Hide();

	// a new size (connecting -> downloading -> error) keeps the window's middle where it was,
	// so a window the player dragged aside stays there; a new connection starts centred
	// (only sideways: the top stays put and the window grows or shrinks downwards. Re-centring it
	// up and down moved the Cancel / Close button out from under the pointer each time a line of
	// text came or went, and it couldn't be clicked)
	if( m_bCentered && ( size.w != m_iW || size.h != m_iH ) && !m_bDragging )
		pos.x += ( size.w - m_iW ) / 2;
	BaseClass::_VidInit();
}

void CMenuConnectionProgress::SetState( EState st )
{
	bool relayout = st != m_iState;
	m_iState = st;
	if( relayout && WasInit( ))
		VidInit();
}

// every frame, also while the menu is closed: once the game runs the loading window is done
// (it stayed "connecting" through a whole game, so leaving one said "Could not connect to server")
void CMenuConnectionProgress::Frame( void )
{
	// the download address arrives from the server while loading (engine cvar cl_downloadurl)
	const char *dl = EngFuncs::GetCvarString( "cl_downloadurl" );
	if( !dl ) dl = "";
	// keep the last address we saw for this connection: the engine clears cl_downloadurl
	// between resource batches, and the line must not blink off mid-download. It is reset
	// to empty only when a fresh join starts (see Connect()).
	if( dl[0] && strcmp( dl, m_szDl ))
	{
		Q_strncpy( m_szDl, dl, sizeof( m_szDl ));
		if( strncasecmp( dl, "http://", 7 ) && strncasecmp( dl, "https://", 8 ))
			snprintf( m_szDlShown, sizeof( m_szDlShown ), T( "Download address \"%s\" isn't a web address: files come from the game server" ), dl );
		else
		{
			// just the site (the whole address didn't fit and was cut); a click copies all of it
			const char *h = strstr( dl, "://" ) + 3;
			char host[128];
			int n = (int)strcspn( h, "/:?" );
			n = Q_min( n, (int)sizeof( host ) - 1 );
			memcpy( host, h, n ); host[n] = 0;
			snprintf( m_szDlShown, sizeof( m_szDlShown ), T( "Files download from %s (click to copy the address)" ), host );
		}
		if( WasInit( ) && m_iState != STATE_NONE )
			VidInit();
	}

	// in the game: the loading window is done, also after a "Could not connect" that the engine's
	// own retry then got past (a slow join showed that error over the game, and it stayed)
	if( m_iState != STATE_NONE && m_flStartAt <= 0 && CL_IsActive( ))
	{
		m_iState = STATE_NONE;
		m_iSource = SOURCE_CONSOLE;
		if( IsVisible( ))
			m_pStack->Remove( this ); // quietly: no menu "close" sound as the game starts
	}
}

// the engine's step texts (cl_connect_stage, English): listed here so they are translated with the
// menu's own texts (lang/extract.py reads this file). Keep in step with CL_SetConnectStage's callers.
static const char *s_EngineStages[] =
{
	"Logging in with your Steam account",
	"Contacting the server",
	"Steam isn't available: joining without it",
	"Server answered: getting server info (map, players, list of files)",
	"Loading the map",
	"Map loaded: waiting for the server to put you in the game",
	"Checking which of the server's files you need",
};
// one step text in the player's language: the one with a number is translated as its pattern
static void StageText( const char *raw, char *out, int size )
{
	int tries;
	if( sscanf( raw, "Contacting the server: no answer yet, asking again (try %d)", &tries ) == 1 )
	{
		snprintf( out, size, T( "Contacting the server: no answer yet, asking again (try %d)" ), tries );
		return;
	}
	for( size_t i = 0; i < sizeof( s_EngineStages ) / sizeof( s_EngineStages[0] ); i++ )
		if( !strcmp( raw, s_EngineStages[i] ))
		{
			Q_strncpy( out, T( s_EngineStages[i] ), size );
			return;
		}
	Q_strncpy( out, raw, size ); // a text this list doesn't know yet: as the engine wrote it
}

// "Getting server info: 3 s   (joining 7 s)", plus files the web address doesn't have
void CMenuConnectionProgress::UpdateStage( void )
{
	if( m_iState == STATE_ERROR || m_iState == STATE_NONE )
		return; // not shown: no new layout under the Close button
	const char *st = EngFuncs::GetCvarString( "cl_connect_stage" );
	if( !st ) st = "";
	if( st[0] && strcmp( st, m_szStageRaw ))
	{
		Q_strncpy( m_szStageRaw, st, sizeof( m_szStageRaw ));
		m_iStageAt = uiStatic.realTime;
	}
	if( !m_szStageRaw[0] )
		return;
	int step = ( uiStatic.realTime - m_iStageAt ) / 1000, all = ( uiStatic.realTime - m_iJoinAt ) / 1000;
	char extra[160] = "";
	int missing = (int)EngFuncs::GetCvarFloat( "cl_dl_missing" );
	if( missing > 0 )
	{
		extra[0] = '\n';
		snprintf( extra + 1, sizeof( extra ) - 1, T( "Files missing on the server's download site: %d (skipped, the game plays without them)" ), missing );
	}
	// like the Windows game, towards the end of loading
	// VAC-secured: known now (the server list, or the server's own answer): the shield block
	if( JoinVac() != m_bVac )
		VidInit();
	if( m_iState == STATE_DOWNLOAD )
		snprintf( m_szStage, sizeof( m_szStage ), T( "Downloading the server's files: %d s   (joining %d s)%s" ), step, all, extra );
	else
	{
		char stage[256], times[128];
		StageText( m_szStageRaw, stage, sizeof( stage ));
		snprintf( times, sizeof( times ), T( "This step %d s, joining %d s" ), step, all );
		snprintf( m_szStage, sizeof( m_szStage ), "%s\n%s%s", stage, times, extra );
	}

	// how many lines at the label's width (word wrap like the label's): the window is made that tall,
	// no text cut off or running out of it (the step text didn't fit in a fixed two lines)
	int width = S( m_iW - 40 ), lines = 0;
	if( width > 0 )
	{
		HFont f = SmallFont();
		for( const char *para = m_szStage; para; )
		{
			const char *nl = strchr( para, '\n' );
			char line[512];
			int len = nl ? (int)( nl - para ) : (int)strlen( para );
			len = Q_min( len, (int)sizeof( line ) - 1 );
			memcpy( line, para, len ); line[len] = 0;
			int n = 1;
			char cur[512] = "";
			for( char *w = strtok( line, " " ); w; w = strtok( NULL, " " ))
			{
				char test[512];
				snprintf( test, sizeof( test ), cur[0] ? "%s %s" : "%s%s", cur, w );
				if( cur[0] && TextWide( f, test ) > width ) { n++; Q_strncpy( cur, w, sizeof( cur )); }
				else Q_strncpy( cur, test, sizeof( cur ));
			}
			lines += n;
			para = nl ? nl + 1 : NULL;
		}
	}
	lines = Q_max( 2, lines );
	if( lines != m_iStageLines )
	{
		m_iStageLines = lines;
		VidInit();
	}
}

void CMenuConnectionProgress::Draw( void )
{
	UpdateStage();
	// in the game: GameUI closes the dialog
	if( CL_IsActive( ))
	{
		m_iState = STATE_NONE;
		m_iSource = SOURCE_CONSOLE;
		m_flStartAt = 0;
		Hide();
		return;
	}
	// New Game: the local server starts in about a second on a Mac; show the loading window
	// filling up first, like a real load, then start it (m_szStartCmd)
	if( m_flStartAt > 0 )
	{
		float t = ( uiStatic.realTime - m_flStartAt ) / 1000.0f + LOCAL_START_SECS;
		progress.SetValue( 0.55f * bound( 0.0f, t / LOCAL_START_SECS, 1.0f ));
		if( uiStatic.realTime >= m_flStartAt )
		{
			m_flStartAt = 0;
			progress.LinkCvar( "scr_loading" );
			progress.SetFloor( 0.55f );
			EngFuncs::ClientCmd( false, m_szStartCmd );
		}
	}
	if( m_iState == STATE_NONE )
	{
		Hide();
		return;
	}
	BaseClass::Draw();
	if( m_bVac && vacLabel.IsVisible())
	{
		static HIMAGE icon;
		if( !icon ) icon = EngFuncs::PIC_Load( "resource/icon_vac.tga", 0 );
		if( icon )
		{
			EngFuncs::PIC_Set( icon, 255, 255, 255 );
			EngFuncs::PIC_DrawTrans( m_scPos.x + S( 28 ), m_scPos.y + S( m_iVacY ), S( 64 ), S( 64 ));
		}
	}
}

// the server being joined is VAC secured: the server list's knowledge, or the server's own
// answer while connecting (engine cl_join_vac)
bool CMenuConnectionProgress::JoinVac() const
{
	return m_iSource != SOURCE_CREATEGAME && ( g_iJoinVac || EngFuncs::GetCvarFloat( "cl_join_vac" ) > 0 );
}

int g_iJoinVac; // the server browser: the server being joined is VAC secured

void CMenuConnectionProgress::Connect( const char *server, bool fromMenu )
{
	// any join (server list, console, History...): what the server list knows about it
	{
		int UI_ServerIsVac( const char *sadr );
		if( server && server[0] && UI_ServerIsVac( server )) g_iJoinVac = 1;
		else if( !fromMenu && ( m_iState == STATE_NONE || m_iState == STATE_ERROR )) g_iJoinVac = 0;
		if( m_iState == STATE_NONE || m_iState == STATE_ERROR ) EngFuncs::CvarSetValue( "cl_join_vac", 0 ); // a new join
	}
	// the server browser announces the connection first, then the engine does:
	// keep the browser as the place to come back to
	if( fromMenu )
		m_iSource = server ? SOURCE_SERVERBROWSER : SOURCE_CREATEGAME;
	else if( m_iState == STATE_NONE || m_iState == STATE_ERROR )
		m_iSource = SOURCE_CONSOLE;

	m_bCancelled = false;
	m_szFile[0] = m_szTime[0] = '\0';
	if( m_iState == STATE_NONE || m_iState == STATE_ERROR )
	{
		m_szDl[0] = m_szDlShown[0] = '\0'; // a new join: forget the previous server's download address
		m_iJoinAt = m_iStageAt = uiStatic.realTime;
		m_szStageRaw[0] = '\0';
		Q_strncpy( m_szStage, T( "Starting" ), sizeof( m_szStage ));
	}

	if( !server )
		SetText( SteamL( "#GameUI_StartingServer", "Starting local game server..." ));
	else SetText( SteamL( "#GameUI_EstablishingConnection", "Establishing network connection to server..." ));

	progress.LinkCvar( "scr_loading" );
	if( m_flStartAt <= 0 ) progress.SetFloor( 0.0f );
	progress.Reset();
	if( m_iState == STATE_NONE || m_iState == STATE_ERROR )
		m_bCentered = false;
	SetState( STATE_CONNECTING );
	Show();
}

void CMenuConnectionProgress::StartLocal( const char *cmd )
{
	Q_strncpy( m_szStartCmd, cmd, sizeof( m_szStartCmd ));
	m_flStartAt = uiStatic.realTime + (int)( LOCAL_START_SECS * 1000 );
	Connect( NULL, true );
	progress.SetValue( 0.0f );
}

void CMenuConnectionProgress::ServerInfo()
{
	SetText( SteamL( "#GameUI_ParseServerInfo", "Parsing server info..." ));
	progress.LinkCvar( "scr_loading" );
	SetState( STATE_CONNECTING );
	Show();
}

void CMenuConnectionProgress::Precache()
{
	SetText( SteamL( "#GameUI_PrecacheResources", "Loading game resources..." ));
	progress.LinkCvar( "scr_loading" );
	SetState( STATE_CONNECTING );
	Show();
}

// comment from the engine: "seconds bytes size bytes-per-second", -1/0 when unknown
// shown like GameUI: "17 seconds remaining (1.2/2.0 MB) [50 KB/s]"
void CMenuConnectionProgress::FormatTimeLeft( const char *comment )
{
	int secs = -1, bytes = 0, size = 0, speed = -1;
	m_szTime[0] = '\0';

	if( !comment || sscanf( comment, "%d %d %d %d", &secs, &bytes, &size, &speed ) < 1 )
		return;

	char part[64];
	if( secs >= 0 )
	{
		if( secs >= 60 )
			snprintf( part, sizeof( part ), T( "%d:%02d remaining" ), secs / 60, secs % 60 );
		else snprintf( part, sizeof( part ), T( "%d s remaining" ), secs );
		Append( part, " ", sizeof( part ));
		Append( m_szTime, part, sizeof( m_szTime ));
	}
	if( size > 0 )
	{
		if( size >= 1024 * 1024 )
			snprintf( part, sizeof( part ), "(%.1f/%.1f MB) ", bytes / 1048576.0f, size / 1048576.0f );
		else snprintf( part, sizeof( part ), "(%d/%d KB) ", ( bytes + 1023 ) / 1024, ( size + 1023 ) / 1024 );
		Append( m_szTime, part, sizeof( m_szTime ));
	}
	if( speed > 0 )
	{
		snprintf( part, sizeof( part ), "[%d KB/s]", ( speed + 512 ) / 1024 );
		Append( m_szTime, part, sizeof( m_szTime ));
	}
}

void CMenuConnectionProgress::Download( const char *file, int current, int total, const char *comment )
{
	if( m_bCancelled )
		return;

	if( strstr( file, ".bsp" ))
		uiStatic.needMapListUpdate = true;

	SetText( SteamL( "#GameUI_VerifyingAndDownloading", "Verifying and downloading resources..." ));

	// file name, and which file of how many
	if( total > 1 )
		snprintf( m_szFile, sizeof( m_szFile ), "%s  (%d / %d)", file, Q_min( current + 1, total ), total );
	else Q_strncpy( m_szFile, file, sizeof( m_szFile ));

	FormatTimeLeft( comment );

	// top bar: all files, bottom bar: this file
	float filePart = bound( 0.0f, EngFuncs::GetCvarFloat( "scr_download" ) / 100.0f, 1.0f );
	progress.SetValue( total > 0 ? ( current + filePart ) / total : filePart );
	progress2.LinkCvar( "scr_download" );

	SetState( STATE_DOWNLOAD );
	Show();
}

void CMenuConnectionProgress::DownloadEnd()
{
	m_szFile[0] = m_szTime[0] = '\0';
	SetText( SteamL( "#GameUI_ParseServerInfo", "Parsing server info..." ));
	progress.LinkCvar( "scr_loading" );
	if( m_iState == STATE_DOWNLOAD )
		SetState( STATE_CONNECTING );
}

void CMenuConnectionProgress::Error( const char *text )
{
	SetText( text );
	SetState( STATE_ERROR );
	Show();
}

void CMenuConnectionProgress::Disconnected()
{
	if( m_iState == STATE_NONE || m_iState == STATE_ERROR )
		return;

	if( m_bCancelled )
	{
		CloseDialog();
		return;
	}

	// gave up connecting (no answer, map change failed...)
	Error( SteamL( "#GameUI_ConnectionFailed", "Could not connect to server." ));
}

void CMenuConnectionProgress::Cancel()
{
	m_bCancelled = true;
	m_flStartAt = 0;
	EngFuncs::ClientCmd( true, "http_clear\n" );
	EngFuncs::ClientCmd( false, "disconnect\n" );
	CloseDialog();
}

void CMenuConnectionProgress::CloseDialog()
{
	m_iState = STATE_NONE;
	Hide();

	// the server browser is still open below; New Game goes back to the main menu like
	// Windows (this opened the old Xash "Create" menu, also after leaving a local game)
	m_iSource = SOURCE_CONSOLE;
}

void CMenuConnectionProgress::OnClose()
{
	if( m_iState == STATE_ERROR )
		CloseDialog();
	else Cancel();
}

ADD_MENU3( menu_connectionprogress, CMenuConnectionProgress, UI_ConnectionProgress_f );

static bool ProgressReady( void )
{
	// the engine reports a connect before the first menu frame on a +connect start
	UI_LoadDeferredData();
	return menu_connectionprogress != NULL;
}

// exports
void UI_ConnectionProgress_Frame( void )
{
	if( menu_connectionprogress )
		menu_connectionprogress->Frame();
}

// the engine gave up joining after too many lost packets: said in the loading window (the old
// "network options" screen it used to open isn't part of the Steam-style menus)
void UI_ConnectionProgress_LostPackets( void )
{
	if( !menu_connectionprogress ) return;
	if( !UI_IsVisible( )) UI_Main_Menu( );
	menu_connectionprogress->Error( "Too many lost packets: the connection to the server is too bad to play.\n"
		"Check your internet connection (Wi-Fi), or try a server nearer to you." );
}

void UI_ConnectionProgress_Disconnect( void )
{
	if( ProgressReady( ))
		menu_connectionprogress->Disconnected();
}

void UI_ConnectionProgress_Download( const char *pszFileName, const char *pszServerName, int iCurrent, int iTotal, const char *comment )
{
	if( ProgressReady( ))
		menu_connectionprogress->Download( pszFileName, iCurrent, iTotal, comment );
}

void UI_ConnectionProgress_DownloadEnd( void )
{
	if( ProgressReady( ))
		menu_connectionprogress->DownloadEnd();
}

void UI_ConnectionProgress_Precache( void )
{
	if( ProgressReady( ))
		menu_connectionprogress->Precache();
}

// from the engine (connect/retry), the server browser ("") and the create server dialog (NULL)
void UI_ConnectionProgress_Connect( const char *server )
{
	if( ProgressReady( ))
		menu_connectionprogress->Connect( server, false );
}

void UI_ConnectionProgress_MenuConnect( const char *server )
{
	if( ProgressReady( ))
		menu_connectionprogress->Connect( server, true );
}

void UI_ConnectionProgress_ChangeLevel( void )
{
	if( ProgressReady( ))
		menu_connectionprogress->ServerInfo();
}

void UI_ConnectionProgress_ParseServerInfo( const char *server )
{
	if( ProgressReady( ))
		menu_connectionprogress->ServerInfo();
}

// "^3Server message^7\n<reason>" from the engine: rejected, kicked or banned
bool UI_ConnectionProgress_Error( const char *text )
{
	if( !ProgressReady( ))
		return false;

	const char *prefix = "^3Server message^7\n";
	if( !strncmp( text, prefix, strlen( prefix )))
		text += strlen( prefix );

	char clean[512];
	int j = 0;
	for( int i = 0; text[i] && j < (int)sizeof( clean ) - 1; i++ )
	{
		if( text[i] == '^' && text[i + 1] >= '0' && text[i + 1] <= '9' )	// color codes
		{
			i++;
			continue;
		}
		clean[j++] = text[i];
	}
	while( j > 0 && ( clean[j - 1] == '\n' || clean[j - 1] == ' ' ))
		j--;
	clean[j] = '\0';

	if( !UI_IsVisible( ))
	{
		UI_Main_Menu();
		UI_SetActiveMenu( true );
	}
	menu_connectionprogress->Error( clean );
	return true;
}

// New Game (CSteamCreateServer::Start): the loading window, then the commands
void UI_ConnectionProgress_StartLocal( const char *cmd )
{
	if( ProgressReady( ))
		menu_connectionprogress->StartLocal( cmd );
	else EngFuncs::ClientCmd( false, cmd );
}

void UI_ConnectionProgress_f( void )
{
	const char *cmd = EngFuncs::CmdArgv( 1 );

	if( !strcmp( cmd, "disconnect" ))
		UI_ConnectionProgress_Disconnect();
	else if( !strcmp( cmd, "dl" ))
		UI_ConnectionProgress_Download( EngFuncs::CmdArgv( 2 ), EngFuncs::CmdArgv( 3 ), atoi( EngFuncs::CmdArgv( 4 )), atoi( EngFuncs::CmdArgv( 5 )), EngFuncs::CmdArgv( 6 ));
	else if( !strcmp( cmd, "dlend" ))
		UI_ConnectionProgress_DownloadEnd();
	else if( !strcmp( cmd, "stufftext" ))
	{
		if( ProgressReady( ))
		{
			menu_connectionprogress->SetText( EngFuncs::CmdArgv( 3 ));
			menu_connectionprogress->Show();
		}
	}
	else if( !strcmp( cmd, "precache" ))
		UI_ConnectionProgress_Precache();
	else if( !strcmp( cmd, "menu" ))
		UI_ConnectionProgress_MenuConnect( EngFuncs::CmdArgv( 2 ));
	else if( !strcmp( cmd, "localserver" ))
		UI_ConnectionProgress_MenuConnect( NULL );
	else if( !strcmp( cmd, "changelevel" ))
		UI_ConnectionProgress_ChangeLevel();
	else if( !strcmp( cmd, "serverinfo" ))
		UI_ConnectionProgress_ParseServerInfo( EngFuncs::CmdArgv( 2 ));
	else if( !strcmp( cmd, "error" ))
		UI_ConnectionProgress_Error( EngFuncs::CmdArgv( 2 ));
}
