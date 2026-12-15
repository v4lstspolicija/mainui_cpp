/*
SteamGameInfo.cpp -- Steam server browser "Game Info" dialog (servers/DialogGameInfo.res)

Valve's layout plus one addition: the server's rules (cvars) under the player list.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
*/
#include "SteamUI.h"
#include "SteamRes.h"
#include "Utils.h"
#include "utlvector.h"
#include "utlstring.h"

using namespace SteamUI;

void UI_ServerBrowser_ConnectTo( netadr_t adr ); // ServerBrowser.cpp

static const int RULES_TALL = 150;	// added to Valve's 440 tall dialog for the rules list
static const int DL_TALL = 24;		// and the "Downloads:" row (the server's sv_downloadurl)
static const int AJ_TALL = 30;		// and "Join as soon as a slot is free" (like Steam's auto-retry)
bool g_bJoinAnyway; // ServerBrowser.cpp: this join goes ahead even if the list says the server is full

static void StripColors( char *dst, const char *src, size_t size )
{
	size_t j = 0;
	for( size_t i = 0; src[i] && j + 1 < size; i++ )
	{
		if( src[i] == '^' && src[i + 1] >= '0' && src[i + 1] <= '9' )
		{
			i++;
			continue;
		}
		dst[j++] = src[i];
	}
	dst[j] = '\0';
}

struct gi_player_t
{
	char name[64];
	char score[16];
	char time[16];
	int frags;
	float seconds;
};

struct gi_rule_t
{
	CUtlString rule;
	CUtlString value;
};

class CGameInfoPlayers : public CMenuBaseModel
{
public:
	void Update() override { }
	int GetColumns() const override { return 3; }
	int GetRows() const override { return players.Count(); }
	const char *GetCellText( int line, int column ) override
	{
		if( !players.IsValidIndex( line )) return "";
		switch( column )
		{
		case 0: return players[line].name;
		case 1: return players[line].score;
		default: return players[line].time;
		}
	}
	bool Sort( int column, bool ascend ) override
	{
		m_iCol = column;
		m_bAscend = ascend;
		players.Sort( Compare );
		return true;
	}
	static int Compare( const gi_player_t *a, const gi_player_t *b )
	{
		int r;
		switch( m_iCol )
		{
		case 0: r = stricmp( a->name, b->name ); break;
		case 1: r = a->frags - b->frags; break;
		default: r = a->seconds < b->seconds ? -1 : a->seconds > b->seconds ? 1 : 0; break;
		}
		return m_bAscend ? r : -r;
	}
	CUtlVector<gi_player_t> players;
	static int m_iCol;
	static bool m_bAscend;
};
int CGameInfoPlayers::m_iCol = 1;
bool CGameInfoPlayers::m_bAscend = false;

class CGameInfoRules : public CMenuBaseModel
{
public:
	void Update() override { }
	int GetColumns() const override { return 2; }
	int GetRows() const override { return rules.Count(); }
	const char *GetCellText( int line, int column ) override
	{
		if( !rules.IsValidIndex( line )) return "";
		return column == 0 ? rules[line].rule.String() : rules[line].value.String();
	}
	bool Sort( int column, bool ascend ) override
	{
		m_iCol = column;
		m_bAscend = ascend;
		rules.Sort( Compare );
		return true;
	}
	static int Compare( const gi_rule_t *a, const gi_rule_t *b )
	{
		int r = m_iCol == 0 ? stricmp( a->rule.String(), b->rule.String()) : stricmp( a->value.String(), b->value.String());
		return m_bAscend ? r : -r;
	}
	CUtlVector<gi_rule_t> rules;
	static int m_iCol;
	static bool m_bAscend;
};
int CGameInfoRules::m_iCol = 0;
bool CGameInfoRules::m_bAscend = true;

class CSteamGameInfo : public CSteamFrame
{
public:
	typedef CSteamFrame BaseClass;
	CSteamGameInfo() : BaseClass( "SteamGameInfo" ) { SetDialogSize( 416, 440 + RULES_TALL + DL_TALL + AJ_TALL ); }

	void Set( netadr_t adr, const char *name, const char *map, int players, int maxPlayers, int bots, float ping, int vac );
	void SetAutoJoin( bool on ) { autoJoin.bChecked = on; m_iNextRetry = uiStatic.realTime + 3000; }
	void Refresh();
	void Hide() override;
	void Draw() override;

	void PingResponse( net_response_t *resp );
	void DetailsResponse( net_response_t *resp );
	void PlayersResponse( net_response_t *resp );
	void RulesResponse( net_response_t *resp );

private:
	void _Init() override;
	void Join();
	void CopyIP();

	netadr_t m_adr;
	int32_t m_iPingCtx, m_iPlayersCtx, m_iRulesCtx, m_iDetailsCtx;

	CSteamLabel lServer, lIP, lGame, lMap, lPlayers, lVAC, lPing, lRules, lDownload;
	CSteamCopyLabel tServer, tIP, tMap, tDownload; // click to copy
	CSteamLabel tGame, tPlayers, tVAC, tPing;
	void SetDownload( const char *url, bool fromRules );
	char m_szDownload[300], m_szDownloadShown[400];
	bool m_bDownloadFromRules;
	CSteamList playerList, ruleList;
	CGameInfoPlayers playersModel;
	CGameInfoRules rulesModel;
	CSteamButton join, refresh, close;
	// auto-join: the server asked again every 3 seconds while ticked, joined when someone leaves
	CSteamCheck autoJoin;
	int m_iNextRetry;
	char m_szAutoJoin[96];

	char m_szTitle[160], m_szServer[128], m_szIP[64], m_szMap[64], m_szPlayers[32], m_szPing[32];
	char m_szRulesHeader[64];
	int m_iBots;

	// while the server is asked: "Asking the server..." with moving dots, then the answer or
	// "no answer" (the lists stayed empty: it looked like nothing worked)
	int m_iQueryStart;
	bool m_bPlayersPending, m_bRulesPending, m_bPingPending;
	char m_szPlayersEmpty[96], m_szRulesEmpty[96];
};

static CSteamGameInfo *s_pGameInfo;

static void PingCb( net_response_t *r )    { if( s_pGameInfo ) s_pGameInfo->PingResponse( r ); }
static void DetailsCb( net_response_t *r ) { if( s_pGameInfo ) s_pGameInfo->DetailsResponse( r ); }
static void PlayersCb( net_response_t *r ) { if( s_pGameInfo ) s_pGameInfo->PlayersResponse( r ); }
static void RulesCb( net_response_t *r )   { if( s_pGameInfo ) s_pGameInfo->RulesResponse( r ); }

void CSteamGameInfo::_Init()
{
	bSizeable = false;
	m_iPingCtx = m_iPlayersCtx = m_iRulesCtx = m_iDetailsCtx = -1;

	CSteamRes res;
	res.Load( "servers/DialogGameInfo.res" );
	int w = res.Wide( 416 ), h = res.Tall( 440 );
	SetDialogSize( w, h + RULES_TALL + DL_TALL + AJ_TALL );

	struct { CSteamLabel *label; const char *name; const char *token; const char *fallback; int y; } labels[] =
	{
		{ &lServer,  "ServerLabel",   "#ServerBrowser_ServerName",     "Name:",             42 },
		{ &lIP,      "ServerIPLabel", "#ServerBrowser_IPAddressLabel", "IP Address:",       66 },
		{ &lGame,    "GameLabel",     "#ServerBrowser_GameLabel",      "Game:",             90 },
		{ &lMap,     "MapLabel",      "#ServerBrowser_MapLabel",       "Map:",              114 },
		{ &lPlayers, "PlayersLabel",  "#ServerBrowser_PlayersLabel",   "Players:",          138 },
		{ &lVAC,     "Label1",        "#ServerBrowser_ValveAntiCheat", "Valve Anti-Cheat:", 162 },
		{ &lPing,    "PingLabel",     "#ServerBrowser_LatencyLabel",   "Latency:",          186 },
	};
	for( auto &l : labels )
	{
		l.label->szName = res.Label( l.name, SteamL( l.token, l.fallback ));
		l.label->justify = QM_RIGHT;
		res.Place( *l.label, l.name, 16, l.y, 108, 20 );
		AddItem( *l.label );
	}

	struct { CSteamLabel *label; const char *name; char *text; int y; } values[] =
	{
		{ &tServer,  "ServerText",   m_szServer,  42 },
		{ &tIP,      "ServerIPText", m_szIP,      64 },
		{ &tGame,    "GameText",     NULL,        90 },
		{ &tMap,     "MapText",      m_szMap,     114 },
		{ &tPlayers, "PlayersText",  m_szPlayers, 138 },
		{ &tVAC,     "SecureText",   NULL,        162 },
		{ &tPing,    "PingText",     m_szPing,    186 },
	};
	for( auto &v : values )
	{
		if( v.text ) v.label->szName = v.text;
		res.Place( *v.label, v.name, 128, v.y, 260, 20 );
		v.label->size.w = w - v.label->pos.x - 16; // long server names
		v.label->justify = QM_LEFT;
		AddItem( *v.label );
	}
	tGame.szName = "Counter-Strike";

	// "Downloads:" under Latency: the server's own download address, where it is known
	lDownload.szName = "Downloads:";
	lDownload.justify = QM_RIGHT;
	lDownload.SetRect( lPing.pos.x, lPing.pos.y + 24, lPing.size.w, lPing.size.h );
	AddItem( lDownload );
	tDownload.SetRect( tPing.pos.x, tPing.pos.y + 24, tPing.size.w, tPing.size.h );
	m_szDownload[0] = '\0';
	m_bDownloadFromRules = false;
	tDownload.szCopy = m_szDownload;
	AddItem( tDownload );

	playerList.SetModel( &playersModel );
	playerList.SetupColumn( 0, SteamL( "#ServerBrowser_PlayerName", "Player Name" ), 0.56f );
	playerList.SetupColumn( 1, SteamL( "#ServerBrowser_Score", "Score" ), 0.18f );
	playerList.SetupColumn( 2, SteamL( "#ServerBrowser_Time", "Time" ), 0.26f );
	m_szPlayersEmpty[0] = m_szRulesEmpty[0] = 0;
	m_bPlayersPending = m_bRulesPending = m_bPingPending = false;
	m_iQueryStart = 0;
	playerList.szEmptyText = m_szPlayersEmpty;
	res.Place( playerList, "PlayerList", 24, 228, 368, 140 );
	playerList.pos.y += DL_TALL;
	AddItem( playerList );

	// the rules (server cvars) list: our addition, same width, right below
	int ry = playerList.pos.y + playerList.size.h + 8;
	Q_strncpy( m_szRulesHeader, "Server rules", sizeof( m_szRulesHeader ));
	ruleList.SetModel( &rulesModel );
	ruleList.SetupColumn( 0, m_szRulesHeader, 0.55f );
	ruleList.SetupColumn( 1, "Value", 0.45f );
	ruleList.szEmptyText = m_szRulesEmpty;
	ruleList.SetRect( playerList.pos.x, ry, playerList.size.w, RULES_TALL - 8 );
	AddItem( ruleList );

	// everything below the player list in Valve's file moves down by the rules list
	int bx, by, bw, bh;
	struct { CSteamButton *button; const char *name; const char *token; const char *fallback; int x; } buttons[] =
	{
		{ &join,    "Connect", "#ServerBrowser_JoinGame", "Join Game", 122 },
		{ &refresh, "Refresh", "#ServerBrowser_Refresh",  "Refresh",   218 },
		{ &close,   "Close",   "#ServerBrowser_Close",    "Close",     312 },
	};
	for( auto &b : buttons )
	{
		if( !res.Rect( b.name, w, h, bx, by, bw, bh ))
		{
			bx = b.x; by = 400; bw = 80; bh = 24;
		}
		b.button->SetRect( bx, by + RULES_TALL + DL_TALL + AJ_TALL, bw, bh );
		if( b.button == &join )
			autoJoin.SetRect( 20, by + RULES_TALL + DL_TALL, w - 40, 24 );
		b.button->szName = res.Label( b.name, SteamL( b.token, b.fallback ));
		AddItem( *b.button );
	}
	Q_strncpy( m_szAutoJoin, "Join as soon as a slot is free", sizeof( m_szAutoJoin ));
	autoJoin.szName = m_szAutoJoin;
	autoJoin.bChecked = false;
	AddItem( autoJoin );
	m_iNextRetry = 0;
	join.bDefault = true;
	join.onReleased = VoidCb( &CSteamGameInfo::Join );
	refresh.onReleased = VoidCb( &CSteamGameInfo::Refresh );
	close.onReleased = VoidCb( &CSteamGameInfo::Hide );
}

void CSteamGameInfo::Set( netadr_t adr, const char *name, const char *map, int players, int maxPlayers, int bots, float ping, int vac )
{
	m_adr = adr;
	m_iBots = bots;
	StripColors( m_szServer, name, sizeof( m_szServer ));
	Q_strncpy( m_szIP, EngFuncs::NET_AdrToString( adr ), sizeof( m_szIP ));
	Q_strncpy( m_szMap, map, sizeof( m_szMap ));
	if( bots > 0 )
		snprintf( m_szPlayers, sizeof( m_szPlayers ), "%d / %d  (%d bots)", players, maxPlayers, bots );
	else snprintf( m_szPlayers, sizeof( m_szPlayers ), "%d / %d", players, maxPlayers );
	if( ping > 0.0f )
		snprintf( m_szPing, sizeof( m_szPing ), "%.f", ping * 1000.0f );
	else m_szPing[0] = '\0';

	tVAC.szName = vac == 2 ? SteamL( "#ServerBrowser_Secure", "Secure" )
		: vac == 1 ? SteamL( "#ServerBrowser_NotSecure", "Not secure" ) : "";

	// "Game Info - %game%": the server's name, like the Steam browser
	const char *fmt = SteamL( "#ServerBrowser_GameInfoWithNameTitle", "Game Info - %game%" );
	const char *arg = strstr( fmt, "%game%" );
	if( arg )
	{
		int pre = Q_min( (int)( arg - fmt ), (int)sizeof( m_szTitle ) - 1 );
		memcpy( m_szTitle, fmt, pre );
		m_szTitle[pre] = '\0';
		snprintf( m_szTitle + pre, sizeof( m_szTitle ) - pre, "%s%s", m_szServer, arg + 6 );
	}
	else Q_strncpy( m_szTitle, fmt, sizeof( m_szTitle ));
	szTitle = m_szTitle;

	// the download address seen when this server was joined before (the engine keeps them)
	SetDownload( NULL, false );
	int len = 0;
	char *list = (char *)EngFuncs::COM_LoadFile( "downloadurls.lst", &len );
	if( list )
	{
		size_t al = strlen( m_szIP );
		for( char *line = list; line && *line; )
		{
			char *end = strchr( line, '\n' );
			if( end ) *end = '\0';
			if( !strncmp( line, m_szIP, al ) && line[al] == ' ' )
			{
				SetDownload( line + al + 1, false );
				break;
			}
			line = end ? end + 1 : NULL;
		}
		EngFuncs::COM_FreeFile( list );
	}
}

// the address, or what is known about it: servers send it only to players who join, a few list it in their rules
void CSteamGameInfo::SetDownload( const char *url, bool fromRules )
{
	if( !fromRules && m_bDownloadFromRules && url ) return; // the rules have the current one
	m_bDownloadFromRules = fromRules && url && *url;
	if( !url || !*url )
	{
		Q_strncpy( m_szDownload, "", sizeof( m_szDownload ));
		tDownload.szName = "Not known yet (the server sends it when you join)";
		tDownload.iFlags |= QMF_INACTIVE;
		tDownload.color = DimText;
		return;
	}
	Q_strncpy( m_szDownload, url, sizeof( m_szDownload ));
	// "1" and such: no web address, files come from the game server itself
	if( strncasecmp( url, "http://", 7 ) && strncasecmp( url, "https://", 8 ))
		snprintf( m_szDownloadShown, sizeof( m_szDownloadShown ), "%s  (not a web address: from the game server)", url );
	else Q_strncpy( m_szDownloadShown, url, sizeof( m_szDownloadShown ));
	tDownload.szName = m_szDownloadShown;
	tDownload.iFlags &= ~QMF_INACTIVE;
	tDownload.color = CSteamLabel::BaseTextColor();
}

void CSteamGameInfo::Refresh()
{
	EngFuncs::textfuncs.pNetAPI->CancelRequest( m_iPingCtx );
	EngFuncs::textfuncs.pNetAPI->CancelRequest( m_iPlayersCtx );
	EngFuncs::textfuncs.pNetAPI->CancelRequest( m_iRulesCtx );
	EngFuncs::textfuncs.pNetAPI->CancelRequest( m_iDetailsCtx );

	playersModel.players.RemoveAll();
	rulesModel.rules.RemoveAll();
	EngFuncs::textfuncs.pNetAPI->InitNetworking();

	// random contexts, the engine matches the answers to them
	const double timeout = 10.0;
	m_iPingCtx = EngFuncs::RandomLong( 0, 0x7fffffff );
	EngFuncs::textfuncs.pNetAPI->SendRequest( m_iPingCtx, NETAPI_REQUEST_PING, 0, timeout, &m_adr, PingCb );
	m_iPlayersCtx = EngFuncs::RandomLong( 0, 0x7fffffff );
	EngFuncs::textfuncs.pNetAPI->SendRequest( m_iPlayersCtx, NETAPI_REQUEST_PLAYERS, 0, timeout, &m_adr, PlayersCb );
	m_iRulesCtx = EngFuncs::RandomLong( 0, 0x7fffffff );
	EngFuncs::textfuncs.pNetAPI->SendRequest( m_iRulesCtx, NETAPI_REQUEST_RULES, 0, timeout, &m_adr, RulesCb );
	m_iDetailsCtx = EngFuncs::RandomLong( 0, 0x7fffffff );
	EngFuncs::textfuncs.pNetAPI->SendRequest( m_iDetailsCtx, NETAPI_REQUEST_DETAILS, 0, timeout, &m_adr, DetailsCb );

	m_bPlayersPending = m_bRulesPending = m_bPingPending = true;
	m_iQueryStart = uiStatic.realTime;
}

void CSteamGameInfo::Draw()
{
	// moving dots while the answers are on their way
	static const char *dots[4] = { "", ".", "..", "..." };
	const char *d = dots[(( uiStatic.realTime - m_iQueryStart ) / 350 ) & 3];
	if( m_bPlayersPending )
		snprintf( m_szPlayersEmpty, sizeof( m_szPlayersEmpty ), T( "Asking the server for its players%s" ), d );
	if( m_bRulesPending )
		snprintf( m_szRulesEmpty, sizeof( m_szRulesEmpty ), T( "Asking the server for its settings%s" ), d );
	if( m_bPingPending )
		snprintf( m_szPing, sizeof( m_szPing ), T( "measuring%s" ), d );
	// auto-join: ask how many play every 3 seconds
	if( autoJoin.bChecked )
	{
		snprintf( m_szAutoJoin, sizeof( m_szAutoJoin ), T( "Join as soon as a slot is free - waiting%s" ), d );
		if( uiStatic.realTime >= m_iNextRetry )
		{
			m_iNextRetry = uiStatic.realTime + 3000;
			EngFuncs::textfuncs.pNetAPI->CancelRequest( m_iDetailsCtx );
			m_iDetailsCtx = EngFuncs::RandomLong( 0, 0x7fffffff );
			EngFuncs::textfuncs.pNetAPI->SendRequest( m_iDetailsCtx, NETAPI_REQUEST_DETAILS, 0, 5.0, &m_adr, DetailsCb );
		}
	}
	else Q_strncpy( m_szAutoJoin, "Join as soon as a slot is free", sizeof( m_szAutoJoin ));
	BaseClass::Draw();
}

void CSteamGameInfo::Hide()
{
	autoJoin.bChecked = false; // closing the window stops waiting
	EngFuncs::textfuncs.pNetAPI->CancelRequest( m_iPingCtx );
	EngFuncs::textfuncs.pNetAPI->CancelRequest( m_iPlayersCtx );
	EngFuncs::textfuncs.pNetAPI->CancelRequest( m_iRulesCtx );
	EngFuncs::textfuncs.pNetAPI->CancelRequest( m_iDetailsCtx );
	m_iPingCtx = m_iPlayersCtx = m_iRulesCtx = m_iDetailsCtx = -1;
	BaseClass::Hide();
}

void CSteamGameInfo::Join()
{
	netadr_t adr = m_adr;
	Hide();
	g_bJoinAnyway = true; // asked for here: try even if the list still says full
	UI_ServerBrowser_ConnectTo( adr );
	g_bJoinAnyway = false;
}

void CSteamGameInfo::PingResponse( net_response_t *resp )
{
	if( resp->context != m_iPingCtx )
		return;
	m_bPingPending = false;
	if( !resp->response )
	{
		Q_strncpy( m_szPing, "no answer", sizeof( m_szPing ));
		return;
	}
	snprintf( m_szPing, sizeof( m_szPing ), "%.f", resp->ping * 1000.0f );
}

void CSteamGameInfo::DetailsResponse( net_response_t *resp )
{
	if( resp->context != m_iDetailsCtx || !resp->response )
		return;

	// the details reply is an info string: keep name, map and players current
	const char *info = (const char *)resp->response;
	const char *host = Info_ValueForKey( info, "hostname" );
	if( host && host[0] )
	{
		StripColors( m_szServer, host, sizeof( m_szServer ));
		Q_strncpy( m_szMap, Info_ValueForKey( info, "map" ), sizeof( m_szMap ));
		int numcl = atoi( Info_ValueForKey( info, "current" ));
		int maxcl = atoi( Info_ValueForKey( info, "max" ));
		if( m_iBots > 0 )
			snprintf( m_szPlayers, sizeof( m_szPlayers ), "%d / %d  (%d bots)", numcl, maxcl, m_iBots );
		else snprintf( m_szPlayers, sizeof( m_szPlayers ), "%d / %d", numcl, maxcl );
		// auto-join: a slot is free (bots leave when people join, so they don't count)
		if( autoJoin.bChecked && maxcl > 0 && numcl - Q_max( m_iBots, 0 ) < maxcl )
		{
			EngFuncs::PlayLocalSound( uiStatic.sounds[SND_LAUNCH] );
			Join();
			return;
		}
		const char *fmt = SteamL( "#ServerBrowser_GameInfoWithNameTitle", "Game Info - %game%" );
		const char *arg = strstr( fmt, "%game%" );
		if( arg )
		{
			int pre = Q_min( (int)( arg - fmt ), (int)sizeof( m_szTitle ) - 1 );
			memcpy( m_szTitle, fmt, pre );
			m_szTitle[pre] = '\0';
			snprintf( m_szTitle + pre, sizeof( m_szTitle ) - pre, "%s%s", m_szServer, arg + 6 );
		}
	}
}

void CSteamGameInfo::PlayersResponse( net_response_t *resp )
{
	if( resp->context != m_iPlayersCtx )
		return;
	m_bPlayersPending = false;
	if( !resp->response )
	{
		Q_strncpy( m_szPlayersEmpty, "No answer from the server (it may be down or not answer queries)", sizeof( m_szPlayersEmpty ));
		return;
	}
	Q_strncpy( m_szPlayersEmpty, "Nobody is playing on this server", sizeof( m_szPlayersEmpty ));

	char *s = (char *)resp->response;
	int count = atoi( Info_ValueForKey( s, "players" ));
	playersModel.players.RemoveAll();

	for( int i = 0; i < count; i++ )
	{
		char key[32];
		gi_player_t p;

		snprintf( key, sizeof( key ), T( "p%ifrags" ), i );
		p.frags = atoi( Info_ValueForKey( s, key ));
		snprintf( key, sizeof( key ), T( "p%itime" ), i );
		p.seconds = atof( Info_ValueForKey( s, key ));
		snprintf( key, sizeof( key ), T( "p%iname" ), i );
		StripColors( p.name, Info_ValueForKey( s, key ), sizeof( p.name ));

		snprintf( p.score, sizeof( p.score ), "%d", p.frags );
		int t = (int)p.seconds, hh = t / 3600, mm = ( t / 60 ) % 60, ss = t % 60;
		if( hh ) snprintf( p.time, sizeof( p.time ), "%d:%02d:%02d", hh, mm, ss );
		else snprintf( p.time, sizeof( p.time ), "%02d:%02d", mm, ss );

		playersModel.players.AddToTail( p );
	}
	playerList.SetSortingColumn( CGameInfoPlayers::m_iCol, CGameInfoPlayers::m_bAscend );
}

void CSteamGameInfo::RulesResponse( net_response_t *resp )
{
	if( resp->context != m_iRulesCtx )
		return;
	m_bRulesPending = false;
	if( !resp->response )
	{
		Q_strncpy( m_szRulesEmpty, "The server didn't send its settings", sizeof( m_szRulesEmpty ));
		return;
	}
	m_szRulesEmpty[0] = 0;

	// \key\value\key\value...
	char buf[4096];
	Q_strncpy( buf, (const char *)resp->response, sizeof( buf ));
	rulesModel.rules.RemoveAll();

	char *p = buf;
	if( *p == '\\' ) p++;
	while( *p )
	{
		char *key = p;
		char *sep = strchr( p, '\\' );
		if( !sep ) break;
		*sep = '\0';
		char *value = sep + 1;
		char *next = strchr( value, '\\' );
		if( next ) *next = '\0';

		if( !stricmp( key, "sv_downloadurl" ) && value[0] )
			SetDownload( value, true );
		if( stricmp( key, "rules" ))
		{
			gi_rule_t r;
			r.rule.SetValue( key );
			r.value.SetValue( value );
			rulesModel.rules.AddToTail( r );
		}
		if( !next ) break;
		p = next + 1;
	}
	snprintf( m_szRulesHeader, sizeof( m_szRulesHeader ), T( "Server rules (%d)" ), rulesModel.rules.Count());
	ruleList.SetSortingColumn( CGameInfoRules::m_iCol, CGameInfoRules::m_bAscend );
}

ADD_MENU3( menu_steamgameinfo, CSteamGameInfo, UI_SteamGameInfo_Menu );

void UI_SteamGameInfo_Show( netadr_t adr, const char *name, const char *map, int players, int maxPlayers, int bots, float ping, int vac );

// console: menu_steamgameinfo <address> -- shows any server's info, name and map come with the rules
void UI_SteamGameInfo_Menu( void )
{
	if( !menu_steamgameinfo || EngFuncs::CmdArgc() < 2 )
		return;
	char addr[128];
	netadr_t adr;
	Q_strncpy( addr, EngFuncs::CmdArgv( 1 ), sizeof( addr ));
	if( !EngFuncs::textfuncs.pNetAPI->StringToAdr( addr, &adr ))
		return;
	if( !EngFuncs::GetCvarFloat( "cl_background" ) && !CL_IsActive( ))
		EngFuncs::KEY_SetDest( KEY_MENU );
	UI_SteamGameInfo_Show( adr, addr, "", 0, 0, 0, 0.0f, 0 );
}

void UI_SteamGameInfo_Show( netadr_t adr, const char *name, const char *map, int players, int maxPlayers, int bots, float ping, int vac )
{
	if( !menu_steamgameinfo )
		return;
	s_pGameInfo = menu_steamgameinfo;
	menu_steamgameinfo->Show();	// runs _Init on first use
	menu_steamgameinfo->Set( adr, name, map, players, maxPlayers, bots, ping, vac );
	menu_steamgameinfo->SetAutoJoin( false );
	menu_steamgameinfo->Refresh();
}

// joining a full server: its Game Info window, waiting with "Join as soon as a slot is free" ticked
void UI_SteamGameInfo_WaitForSlot( netadr_t adr, const char *name, const char *map, int players, int maxPlayers, int bots, float ping, int vac )
{
	UI_SteamGameInfo_Show( adr, name, map, players, maxPlayers, bots, ping, vac );
	if( menu_steamgameinfo )
		menu_steamgameinfo->SetAutoJoin( true );
}
