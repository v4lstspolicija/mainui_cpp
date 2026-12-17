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
#include "Bitmap.h"
#include "YesNoMessageBox.h"
#include "Table.h"
#include "keydefs.h"
#include "Switch.h"
#include "Field.h"
#include "utlvector.h"
#include "CheckBox.h"
#include "SpinControl.h"
#include "StringArrayModel.h"
#include "DropDown.h"
#include "SteamUI.h"
#include "SteamRes.h"
#include <ctype.h>
#include <time.h>
#include <sys/stat.h>

using namespace SteamUI;

// filter combos with the value types the browser logic expects
class CSteamComboFloat : public CSteamCombo
{
public:
	using CSteamCombo::AddItem;
	void AddItem( const char *text, float v ) { char b[32]; snprintf( b, sizeof( b ), "%g", v ); CSteamCombo::AddItem( text, b ); }
	float GetItem() { return atof( GetValue()); }
	void SelectLast( bool ev = true ) { Select( Count() - 1, ev ); }
	void MenuClose() {}
};
class CSteamComboInt : public CSteamCombo
{
public:
	using CSteamCombo::AddItem;
	void AddItem( const char *text, int v ) { char b[32]; snprintf( b, sizeof( b ), "%d", v ); CSteamCombo::AddItem( text, b ); }
	int GetItem() { return atoi( GetValue()); }
	void SelectLast( bool ev = true ) { Select( Count() - 1, ev ); }
	void MenuClose() {}
};
// localized string with English fallback (serverbrowser strings aren't in gameui_english)
static const char *LF( const char *key, const char *fallback )
{
	const char *s = L( key );
	return ( s && s != key && strcmp( s, key )) ? s : fallback;
}

class CSteamComboStr : public CSteamCombo
{
public:
	const char *GetItem() { return GetValue(); }
	void SelectLast( bool ev = true ) { Select( Count() - 1, ev ); }
	void MenuClose() {}
};

#define ART_BANNER_INET     "gfx/shell/head_inetgames"
#define ART_BANNER_LAN      "gfx/shell/head_lan"
#define ART_BANNER_LOCK     "resource/icon_password.tga"
#define ART_BANNER_FAVORITE "gfx/shell/favorite"

#define MAX_PING 9.999f
static float PingMeasured( const char *sadr ); // background ping thread (see MarkSent)
static void ProbeExtra( const char *sadr, int *vac, int *bots ); // VAC (0 unknown, 1 no, 2 yes), bots
static int ProbeSteam( const char *sadr ); // 0 unknown, 1 not logged in to Steam, 2 logged in
static int ProbeSteamOnly( const char *sadr ); // server_t::steamOnly
static long long HistoryWhen( const char *sadr ); // History: unix time of the last join, 0 never
static long long HistoryOrder( const char *sadr ); // for sorting: the time, or the place in the file for older entries
static int ProbeFake( const char *sadr, const char *listName ); // FAKE_* signs found so far
static void ProbeAskAgain( const char *sadr ); // re-send our info query (lost replies)
static void ProbeRetryMissing( const char *sadr, bool needInfo, bool needRules );
// the AMX Mod X language from the server's rules (amx_language / amx_lang): "" unknown;
// done: the rules have been read (or the server won't send them)
static void ProbeLang( const char *sadr, char *lang, int size, bool *done );
// the server's download address (sv_downloadurl in its rules, or downloadurls.lst from joining it
// before) is on a .ru / .ro site
static int DownloadSite( const char *sadr );
static int UrlSite( const char *url );
enum { SITE_RU = 1, SITE_RO = 2, SITE_BY = 4 };
static volatile bool s_bWantRules; // "Hide countries" is on with RU, RO or BY: ask servers for their rules
static void RememberFake( const char *sadr, int flags );          // fake_servers_found.txt
#define FAKE_CLUSTER  16 // 10+ undeclared players who all "joined" within the same 90 s, 90+ min ago (a made-up crowd):
                         // for this session only (a real server just restarted looks like it for a while)
static bool IsFoundFake( const char *sadr );
#define FILTER_MAX_MAPS 16
#define INTERNET_TAB_COUNT 4  // number of internet tabs; valid indices are 0..3

// Steam's "Server requires a password" box (servers/DialogServerPassword.res)
class CSteamPasswordBox : public CSteamMessageBox
{
public:
	void SetServerName( const char *name ) { Q_strncpy( m_szServer, name, sizeof( m_szServer )); }
	void PlaceEntry( CMenuBaseItem &entry ) { res.Place( entry, "PasswordEntry", 86, 96, 186, 24 ); }
	CSteamRes res;
protected:
	void _Init() override
	{
		res.Load( "servers/DialogServerPassword.res" );
		SetDialogSize( res.Wide( 290 ), res.Tall( 176 ));
		bSizeable = false;
		CSteamMessageBox::_Init();
		message.bWrap = false;
		message.szName = res.Label( "InfoLabel", SteamL( "#ServerBrowser_PasswordRequired", "This server requires a password to join." ));
		res.Place( message, "InfoLabel", 20, 68, 252, 24 );
		gameLabel.szName = m_szServer;
		res.Place( gameLabel, "GameLabel", 20, 42, 252, 24 );
		AddItem( gameLabel );
		passLabel.szName = res.Label( "PasswordLabel", SteamL( "#ServerBrowser_PasswordLabel", "Password:" ));
		res.Place( passLabel, "PasswordLabel", 20, 95, 66, 24 );
		AddItem( passLabel );
	}
	void _VidInit() override
	{
		CSteamMessageBox::_VidInit();
		res.Place( ok, "ConnectButton", 116, 136, 74, 24 );
		res.Place( cancel, "CancelButton", 198, 136, 74, 24 );
	}
	CSteamLabel gameLabel, passLabel;
	char m_szServer[128] = "";
};

class CMenuServerBrowser;

enum
{
	COLUMN_PASSWORD = 0,
	COLUMN_FAVORITE,
	COLUMN_NAME,
	COLUMN_MAP,
	COLUMN_PLAYERS,
	COLUMN_PING,
	COLUMN_IP,
	COLUMN_BOTS,   // "#bots" icon when the server has bots
	COLUMN_SECURE, // "#secure" (VAC shield)
	COLUMN_COUNTRY, // two-letter country code from ip_country.dat
	COLUMN_LASTPLAYED, // History: when the player last joined it
	COLUMN_FRIENDS,    // Friends: the Steam friends playing there
	COLUMN_STEAMONLY,  // "#steam" when the server lets in only players logged in with Steam
	COLUMN_GAME,       // the game; "(Xash)" after it for Xash3D servers (their own protocol)
	COLUMN_LAST
};

struct server_t
{
	netadr_t adr;
	char  info[512];
	float ping;
	int  numcl;
	int  maxcl;
	char name[64];
	char mapname[64];
	char clientsstr[64];
	char pingstr[64];
	char ipstr[64];
	bool favorite;
	bool havePassword;
	bool isGoldSrc;
	bool pending_info;
	int vac;  // 0 unknown, 1 not secure, 2 VAC secured
	int steam; // 0 unknown, 1 not logged in to Steam (cracked / no Steam ID), 2 logged in: "Has associated Steam account"
	int steamOnly; // 0 no / unknown, 1 likely (Steam, VAC, no ReUnion / dproto in its rules), 2 it refused us
	int fake; // FAKE_* signs: hidden everywhere but in favorites
	char country[4]; // "RU", "" when unknown
	int bots;

	float prevPing;
	float pingChangedTime;
	int   prevNumcl;
	float playersChangedTime;
	float mapChangedTime;

	server_t( netadr_t adr, const char *info, bool is_favorite, bool pending_info = false );
	void UpdateData();
	void SetPing( float ping );

	const char *ToProtocol( void )
	{
		if( isGoldSrc ) return "gs";
		return "49";
	}

	int NameCmp( const server_t &other ) const
	{
		return colorstricmp( name, other.name );
	}

	int AdrCmp( const server_t &other ) const
	{
		return EngFuncs::NET_CompareAdr( &adr, &other.adr );
	}

	int MapCmp( const server_t &other ) const
	{
		return stricmp( mapname, other.mapname );
	}

	int ClientCmp( const server_t &other ) const
	{
		if( numcl > other.numcl ) return 1;
		else if( numcl < other.numcl ) return -1;
		return 0;
	}

	int CountryCmp( const server_t &other ) const
	{
		// unknown countries last in both directions would need two functions; keep them last ascending
		return strcmp( country[0] ? country : "~~", other.country[0] ? other.country : "~~" );
	}

	int LastPlayedCmp( const server_t &other ) const
	{
		long long a = HistoryOrder( EngFuncs::NET_AdrToString( adr ));
		long long b = HistoryOrder( EngFuncs::NET_AdrToString( other.adr ));
		return ( a > b ) - ( a < b );
	}

	int PingCmp( const server_t &other ) const
	{
		if( ping > other.ping ) return 1;
		else if( ping < other.ping ) return -1;
		return 0;
	}

	bool IsEmpty( ) const
	{
		return numcl == 0;
	}

	// bots leave when people join (bot_quota): a server "full" of bots has room
	bool IsFull( ) const
	{
		return numcl - ( bots > 0 ? bots : 0 ) >= maxcl;
	}

	// One column's order. The icon columns: ascending = the servers with the icon first.
	// "steps": latency in steps of 50 ms (as the first of two sorts: 31 and 34 ms count as the same,
	// or the second sort would never decide anything)
	static int CmpCol( int col, bool asc, bool steps, const server_t &a, const server_t &b );
	// what the list is sorted by: first[], then the best ping
	struct sortkey_t { int col; bool asc; };
	static sortkey_t s_Sort[2];
	static int CmpRows( const void *pa, const void *pb )
	{
		const server_t &a = *(const server_t *)pa, &b = *(const server_t *)pb;
		bool two = s_Sort[1].col != -1;
		int r = CmpCol( s_Sort[0].col, s_Sort[0].asc, two, a, b );
		if( !r && two ) r = CmpCol( s_Sort[1].col, s_Sort[1].asc, false, a, b );
		return r ? r : a.PingCmp( b );
	}
};
server_t::sortkey_t server_t::s_Sort[2] = { { -1, true }, { -1, true } };

int server_t::CmpCol( int col, bool asc, bool steps, const server_t &a, const server_t &b )
{
	int r = 0;
	switch( col )
	{
	case COLUMN_NAME: r = a.NameCmp( b ); break;
	case COLUMN_MAP: r = a.MapCmp( b ); break;
	case COLUMN_PLAYERS: r = a.ClientCmp( b ); break;
	case COLUMN_PING: r = steps ? (int)( a.ping * 20.0f ) - (int)( b.ping * 20.0f ) : a.PingCmp( b ); break;
	case COLUMN_IP: r = a.AdrCmp( b ); break;
	case COLUMN_COUNTRY: r = a.CountryCmp( b ); break;
	case COLUMN_LASTPLAYED: r = a.LastPlayedCmp( b ); break;
	case COLUMN_SECURE: r = ( b.vac == 2 ) - ( a.vac == 2 ); break;
	case COLUMN_PASSWORD: r = (int)b.havePassword - (int)a.havePassword; break;
	case COLUMN_BOTS: r = ( b.bots > 0 ) - ( a.bots > 0 ); break;
	case COLUMN_STEAMONLY: r = ( b.steamOnly != 0 ) - ( a.steamOnly != 0 ); break;
	case COLUMN_GAME: r = (int)a.isGoldSrc - (int)b.isGoldSrc; break;
	}
	return asc ? r : -r;
}


struct favlist_entry_t
{
	favlist_entry_t( const char *sadr, const char *prot, bool favorited = true )
	{
		Q_strncpy( this->sadr, sadr, sizeof( this->sadr ));
		Q_strncpy( this->prot, prot, sizeof( this->prot ));
		this->favorited = favorited;
		this->when = 0;
	}

	void GenerateDummyInfoString( CUtlString &info ) const
	{
		info.AppendFormat( "\\host\\%s", sadr );
		info.AppendFormat( "\\gamedir\\%s", gMenu.m_gameinfo.gamefolder );
		info.Append( "\\map\\unknown\\numcl\\0\\maxcl\\0" );
		if( !stricmp( prot, "current" ) || !strcmp( prot, "49" ))
		{
			info.Append( "\\p\\49" );
		}
		else if( !stricmp( prot, "goldsrc" ) || !stricmp( prot, "gs" ))
		{
			info.Append( "\\p\\48\\gs\\1" );
		}
		else
		{
			UI_ShowMessageBox( "Invalid protocol while generating dummy info string" );
			info.Clear();
		}
	}

	void QueryServer( void ) const
	{
		// executed now, not queued: the ping clock starts when the packet really leaves
		EngFuncs::ClientCmdF( true, "ui_queryserver \"%s\" \"%s\"", sadr, prot );
	}

	char sadr[128];
	char prot[16];
	bool favorited;
	long long when; // History: unix time of the last join (0: not known, older files)
};

static CUtlVector<favlist_entry_t> *s_pHistory;

// Friends tab: from friends_servers.txt (the Steam helper writes it on "steam_friends")
struct friendServer_t { char sadr[64]; char names[160]; };
static CUtlVector<friendServer_t> s_FriendServers;
static const char *FriendNames( const char *sadr )
{
	FOR_EACH_VEC( s_FriendServers, i )
		if( !strcmp( s_FriendServers[i].sadr, sadr )) return s_FriendServers[i].names;
	return "";
}
void UI_HistoryRecord( const char *sadr, long long when );
void UI_HistoryFrame( void );

static long long HistoryWhen( const char *sadr )
{
	if( !s_pHistory ) return 0;
	FOR_EACH_VEC( *s_pHistory, i )
		if( !strcmp(( *s_pHistory )[i].sadr, sadr )) return ( *s_pHistory )[i].when;
	return 0;
}

static long long HistoryOrder( const char *sadr )
{
	if( !s_pHistory ) return 0;
	FOR_EACH_VEC( *s_pHistory, i )
		if( !strcmp(( *s_pHistory )[i].sadr, sadr ))
			return ( *s_pHistory )[i].when > 0 ? ( *s_pHistory )[i].when : i + 1; // the file is oldest first
	return 0;
}

// "Today 14:02", "Yesterday 21:10", "Mon 18:30" this week, "12 Nov 19:44", "12 Nov 2025"
static const char *LastPlayedText( long long when )
{
	static char ring[64][32];
	static int n;
	if( when <= 0 ) return "";
	char *out = ring[n++ & 63];
	time_t t = (time_t)when, now = time( NULL );
	struct tm a = *localtime( &t ), b = *localtime( &now );
	int days = ( b.tm_year - a.tm_year ) * 366 + b.tm_yday - a.tm_yday;
	if( b.tm_year == a.tm_year && days == 0 ) strftime( out, 32, "Today %H:%M", &a );
	else if( days == 1 || ( b.tm_year != a.tm_year && b.tm_yday == 0 && now - t < 2 * 86400 )) strftime( out, 32, "Yesterday %H:%M", &a );
	else if( now - t < 6 * 86400 ) strftime( out, 32, "%a %H:%M", &a );
	else if( b.tm_year == a.tm_year ) strftime( out, 32, "%d %b %H:%M", &a );
	else strftime( out, 32, "%d %b %Y", &a );
	return out;
}

struct filterMap_t
{
	char name[64];

	filterMap_t( ): filterMap_t( "" ) {}

	filterMap_t( const filterMap_t &obj )
	{
		count = obj.count;
		Q_strncpy( name, obj.name, sizeof( name ) );
		Q_strncpy( display, obj.display, sizeof( display ) );
	}

	filterMap_t( const char *s, unsigned short c = 0 )
	{
		count = c;
		Q_strncpy( name, s, sizeof( name ) );
		UpdateDisplay( );
	}

	inline bool operator==( const char *s ) const
	{
		return colorstricmp( name, s ) == 0;
	}

	void AddCount( unsigned short c )
	{
		count += c;
		UpdateDisplay();
	}

	const char *GetDisplay( ) const
	{
		return display;
	}

	static int CmpName( const filterMap_t *a, const filterMap_t *b )
	{
		return colorstricmp( a->name, b->name );
	}

	static int CmpCount( const filterMap_t *a, const filterMap_t *b )
	{
		unsigned short ca = a->count;
		unsigned short cb = b->count;
		return ca < cb ? -1 : (ca > cb ? 1 : 0);
	}

	static int CmpCountInvert( const filterMap_t *a, const filterMap_t *b )
	{
		unsigned short ca = a->count;
		unsigned short cb = b->count;
		return ca < cb ? 1 : (ca > cb ? -1 : 0);
	}

private:
	char display[128];
	unsigned short count;

	void UpdateDisplay()
	{
		snprintf( display, sizeof( display ), "(%d) %s", count, name );
	}
};

class CMenuGameListModel : public CMenuBaseModel
{
public:
	CMenuGameListModel( CMenuServerBrowser *parent ) :
		CMenuBaseModel(), parent( parent ), m_iSortingColumn(-1)
	{
		filterPing = MAX_PING * 1000.0f;
		filterEmpty = 0;
		filterFull = 0;
		filterProtocol = 0;
		filterSecure = 0;
		filterNoPassword = false;
		filterHideBots = false;
		filterSteamAccount = false;
		filterHideCountries = false;
		hideCountries[0] = 0;
		filterMapText[0] = 0;
		filterNameText[0] = 0;
		filterCountry[0] = 0;
	}
	int filterSecure;       // 0 all, 1 VAC secure only, 2 not secure only
	bool filterNoPassword;
	bool filterHideBots;    // Internet tab: hide every server that reports bots
	bool filterSteamAccount; // "Has associated Steam account": only servers logged in to Steam
	bool filterHideCountries; // "Hide countries" is ticked (which: hideCountries)
	// every server that answered (shown or not), for the Country list's counts
	CUtlVector<server_t> seen;
	double lastSeen = 0;
	bool countsDirty = true;
	bool PassesExceptCountry( const server_t &sv )
	{
		char saved[sizeof( filterCountry )];
		Q_strncpy( saved, filterCountry, sizeof( saved ));
		filterCountry[0] = 0;
		bool ok = PassesFilters( sv );
		Q_strncpy( filterCountry, saved, sizeof( filterCountry ));
		return ok;
	}
	char filterMapText[64]; // part of the map name, like Steam's Map box
	char filterNameText[64]; // part of the server name
	char filterCountry[64];  // "LV LT" shows only those; "-RU -RO" hides those
	// "Hide countries": hosted in one of them. For RU / RO / BY also (outside Ukraine) by name: e.g. (outside Ukraine) a .ru/.ro address or
	// an "RU" tag in the name, or Russian-only letters (ы э ё). Servers hosted in Ukraine, and
	// names with Ukrainian letters (і ї є ґ) or a UA tag, are never hidden by name.
	static bool AsciiWord( const char *s, const char *w )
	{
		size_t n = strlen( w );
		for( const char *p = s; ( p = strcasestr( p, w )) != NULL; p++ )
		{
			bool before = p == s || !isalpha( (unsigned char)p[-1] );
			bool after = !isalpha( (unsigned char)p[n] );
			if( before && after ) return true;
		}
		return false;
	}
	char hideCountries[800]; // "RU RO BY": the codes ticked in the "Hide countries" list
	bool Hides( const char *cc ) const { return AsciiWord( hideCountries, cc ); }
	bool HiddenCountry( const server_t &sv ) const
	{
		if( sv.country[0] && Hides( sv.country )) return true;
		// servers of these three are often hosted elsewhere: told by their name, site and language too
		bool hRu = Hides( "RU" ), hRo = Hides( "RO" ), hBy = Hides( "BY" );
		if( !hRu && !hRo && !hBy ) return false;
		const char *n = sv.name;
		// a .ro / .ru web address in the name is always hidden, wherever it's hosted
		// (user's choice: "[ServHost.ru] ..." scam servers sit on Moldovan addresses)
		for( const char *p = n; ( p = strchr( p, '.' )) != NULL; p++ )
		{
			if((( hRo && !strncasecmp( p + 1, "ro", 2 )) || ( hRu && !strncasecmp( p + 1, "ru", 2 )) ||
				( hBy && !strncasecmp( p + 1, "by", 2 ))) && !isalpha( (unsigned char)p[3] ))
				return true;
		}
		// files from a .ru / .ro site (sv_downloadurl): a Russian / Romanian server whatever its name
		int site = DownloadSite( EngFuncs::NET_AdrToString( sv.adr ));
		if(( hRu && site == SITE_RU ) || ( hRo && site == SITE_RO ) || ( hBy && site == SITE_BY )) return true;
		// Belarus in the name ("by" alone is an English word: not a sign)
		if( hBy && ( strcasestr( n, "belarus" ) || strstr( n, "\xd0\xb5\xd0\xbb\xd0\xb0\xd1\x80\xd1\x83\xd1\x81" ) || // еларус
			strstr( n, "\xd0\x95\xd0\x9b\xd0\x90\xd0\xa0\xd0\xa3\xd0\xa1" ))) // ЕЛАРУС
			return true;
		if( !strcmp( sv.country, "UA" ) || !strcmp( sv.country, "MD" )) return false; // Ukraine, Moldova: otherwise never by name
		char amxLang[12]; bool amxDone;
		ProbeLang( EngFuncs::NET_AdrToString( sv.adr ), amxLang, sizeof( amxLang ), &amxDone );
		if( !strcasecmp( amxLang, "ua" ) || !strcasecmp( amxLang, "uk" ) || !strncasecmp( amxLang, "ukr", 3 ))
			return false; // AMX language Ukrainian: never hidden
		if( AsciiWord( n, "md" ) || strcasestr( n, "moldova" ) || strcasestr( n, ".md" )) return false;
		bool ru = false, ua = false, ro = false;
		for( const unsigned char *p = (const unsigned char *)n; *p; p++ )
		{
			if(( p[0] & 0xE0 ) != 0xC0 || ( p[1] & 0xC0 ) != 0x80 ) continue;
			int cp = (( p[0] & 0x1F ) << 6 ) | ( p[1] & 0x3F );
			if( cp == 0x44B || cp == 0x42B || cp == 0x44D || cp == 0x42D || cp == 0x451 || cp == 0x401 ) ru = true; // ы Ы э Э ё Ё
			if( cp == 0x456 || cp == 0x406 || cp == 0x457 || cp == 0x407 || cp == 0x454 || cp == 0x404 || cp == 0x491 || cp == 0x490 ) ua = true; // і ї є ґ
			// Romanian-only letters: ș ț (comma below), ţ (cedilla t); ă except in Vietnamese.
			// Not ş: Turkish uses it.
			if( cp == 0x219 || cp == 0x218 || cp == 0x21B || cp == 0x21A || cp == 0x163 || cp == 0x162 ) ro = true;
			if(( cp == 0x103 || cp == 0x102 ) && strcmp( sv.country, "VN" )) ro = true;
			p++;
		}
		if( ua || AsciiWord( n, "ua" ) || AsciiWord( n, "ukr" ) || AsciiWord( n, "ukraine" ) ||
			strstr( n, "\xd1\x83\xd0\xba\xd1\x80\xd0\xb0" ) || strstr( n, "\xd0\xa3\xd0\xba\xd1\x80\xd0\xb0" ) || strstr( n, "\xd0\xa3\xd0\x9a\xd0\xa0\xd0\x90" )) // укра Укра УКРА
			return false;
		// the AMX Mod X language in its rules: amx_language ru / ro (a Russian server hosted in Sweden...)
		if(( hRu && ( !strcasecmp( amxLang, "ru" ) || !strncasecmp( amxLang, "russian", 7 ))) ||
			( hRo && ( !strcasecmp( amxLang, "ro" ) || !strncasecmp( amxLang, "romanian", 8 ))))
			return true;
		if( hRu && AsciiWord( n, "ru" )) return true; // [RU], {ru/en}
		if( hRo && ( ro || AsciiWord( n, "romania" ) || strcasestr( n, "romanesc" ) || AsciiWord( n, "romanesti" ) ||
			AsciiWord( n, "jucatori" ) || AsciiWord( n, "gratuit" ) || AsciiWord( n, "gratuita" )))
			return true; // Romanian words
		return hRu && ru;
	}
	bool CountryPasses( const char *cc ) const
	{
		bool anyInclude = false, included = false;
		for( const char *p = filterCountry; *p; )
		{
			while( *p && !isalpha( (unsigned char)*p ) && *p != '-' && *p != '!' ) p++;
			if( !*p ) break;
			bool exclude = *p == '-' || *p == '!';
			if( exclude ) p++;
			char code[3] = { 0, 0, 0 };
			int n = 0;
			while( *p && isalpha( (unsigned char)*p )) { if( n < 2 ) code[n] = toupper( (unsigned char)*p ); n++; p++; }
			if( n != 2 ) continue;
			bool match = cc[0] && cc[0] == code[0] && cc[1] == code[1];
			if( exclude ) { if( match ) return false; }
			else { anyInclude = true; if( match ) included = true; }
		}
		return !anyInclude || included;
	}
	bool PassesFilters( const server_t &server ) const
	{
		if( server.fake && !server.favorite ) return false;
		// Country is known from the IP before the server answers, so filter on it even while
		// pending: the chosen country's list then fills in at once on refresh (an unknown
		// country, country[0]==0, still shows).
		if( filterCountry[0] && server.country[0] && !CountryPasses( server.country )) return false;
		if( server.pending_info ) return true;
		if( server.ping > filterPing ) return false;
		if( filterEmpty == '0' && server.IsEmpty()) return false;
		if( filterFull == '0' && server.IsFull()) return false;
		if( filterProtocol == '1' && server.isGoldSrc ) return false;
		if( filterProtocol == '2' && !server.isGoldSrc ) return false;
		if( filterNoPassword && server.havePassword ) return false;
		// bot-padded public servers look busy but are almost as useless as fake ones
		if( filterHideBots && server.bots > 0 ) return false; // any bots: the bot icon never shows while ticked
		if( filterSecure == 1 && server.vac != 2 ) return false;
		if( filterSteamAccount && server.steam != 2 ) return false;
		if( filterSecure == 2 && server.vac == 2 ) return false;
		if( filterMapText[0] && !strcasestr( server.mapname, filterMapText )) return false;
		if( filterNameText[0] && !strcasestr( server.name, filterNameText )) return false;
		if( filterHideCountries && HiddenCountry( server )) return false;
		if( filterCountry[0] && !CountryPasses( server.country )) return false;
		return true;
	}

	void Update() override;

	int GetColumns() const override
	{
		return COLUMN_LAST; // havePassword, game, mapname, maxcl, ping, (hidden)ip
	}

	int GetRows() const override
	{
		return servers.Count();
	}

	ECellType GetCellType( int line, int column ) override
	{
		if( column == COLUMN_PASSWORD || column == COLUMN_FAVORITE )
			return CELL_IMAGE_ADDITIVE;
		return CELL_TEXT;
	}

	const char *GetCellText( int line, int column ) override
	{
		if( !servers.IsValidIndex( line ))
			return NULL;
		switch( column )
		{
		case COLUMN_PASSWORD: return servers[line].havePassword ? ART_BANNER_LOCK : NULL;
		case COLUMN_FAVORITE: return servers[line].favorite ? ART_BANNER_FAVORITE : NULL;
		case COLUMN_NAME: return servers[line].name;
		case COLUMN_MAP: return servers[line].mapname;
		case COLUMN_PLAYERS: return servers[line].clientsstr;
		case COLUMN_PING: return servers[line].pingstr;
		case COLUMN_IP: return servers[line].ipstr;
		case COLUMN_BOTS: return servers[line].bots > 0 ? "#bots" : NULL;
		case COLUMN_SECURE: return servers[line].vac == 2 ? "#secure" : NULL;
		case COLUMN_COUNTRY: return servers[line].country;
		case COLUMN_LASTPLAYED: return LastPlayedText( HistoryWhen( EngFuncs::NET_AdrToString( servers[line].adr )));
		case COLUMN_FRIENDS: return FriendNames( EngFuncs::NET_AdrToString( servers[line].adr ));
		case COLUMN_STEAMONLY: return servers[line].steamOnly ? "#steam" : NULL;
		case COLUMN_GAME:
		{
			static char xash[96];
			if( servers[line].isGoldSrc ) return gMenu.m_gameinfo.title;
			snprintf( xash, sizeof( xash ), "%s (Xash)", gMenu.m_gameinfo.title );
			return xash;
		}
		default: return NULL;
		}
	}

	bool GetCellColors( int line, int column, unsigned int &textColor, bool &force) const override
	{
		if( !servers.IsValidIndex( line ))
			return false;
		const server_t &s = servers[line];
		const float fadeTime = 1.5f;
		const uint green = PackRGB( 64, 255, 64 );
		const uint red = PackRGB( 255, 64, 64 );

		float changedTime = 0.0f;
		uint flashColor = green;

		switch( column )
		{
		case COLUMN_PING:
			changedTime = s.pingChangedTime;
			flashColor = s.ping < s.prevPing ? green : red;
			break;
		case COLUMN_PLAYERS:
			changedTime = s.playersChangedTime;
			flashColor = s.numcl > s.prevNumcl ? green : red;
			break;
		case COLUMN_MAP:
			changedTime = s.mapChangedTime;
			flashColor = green;
			break;
		default:
			return false;
		}

		if( changedTime <= 0.0f )
			return false;

		float age = EngFuncs::DoubleTime() - changedTime;
		if( age >= fadeTime )
			return false;

		textColor = InterpColor( flashColor, uiPromptTextColor, age / fadeTime );
		force = true;
		return true;
	}

	void OnActivateEntry( int line ) override;

	void Flush()
	{
		filterMaps.RemoveAll();
		servers.RemoveAll();
		seen.RemoveAll();
		countsDirty = true;
		held.RemoveAll();
		anchorSel = -1; anchorTop = 0; freezeView = false; hoverFreeze = false;
		haveSelAdr = false;
		serversRefreshTime = gpGlobals->time;
	}

	bool IsHavePassword( int line )
	{
		return servers.IsValidIndex( line ) && servers[line].havePassword;
	}

	void AddServerToList( netadr_t adr, const char *info, bool is_favorite );
	// many replies arrive per frame: sort once per frame instead of on every reply
	bool sortDirty = false;
	// The list must not move under the user. Rows are only re-sorted when a column header is
	// clicked; new servers go straight into their sorted place, and the selection and scroll
	// position are shifted along with rows inserted or removed above them.
	int anchorSel = -1, anchorTop = 0;
	// the server the user picked, by address: rows move while answers arrive, so a row number
	// alone joined another server (the picked one timed out and the next slid into its line)
	netadr_t selAdr;
	bool haveSelAdr = false;
	int FindAdr( const netadr_t &a )
	{
		FOR_EACH_VEC( servers, k )
			if( !EngFuncs::NET_CompareAdr( &servers[k].adr, &a )) return k;
		return -1;
	}
	bool freezeView = false; // the user has clicked or scrolled: keep what they see still
	bool hoverFreeze = false; // the mouse is over the list: new rows must not push the row under it away
	bool Anchored() const { return freezeView || hoverFreeze; }
	bool bulkAdd = false;    // re-adding a whole tab: append, sort once at the end
	typedef int (*cmpfn_t)( const void *, const void * );
	static bool CanSort( int col )
	{
		return col == COLUMN_NAME || col == COLUMN_MAP || col == COLUMN_PLAYERS || col == COLUMN_PING || col == COLUMN_IP ||
			col == COLUMN_COUNTRY || col == COLUMN_LASTPLAYED || col == COLUMN_SECURE || col == COLUMN_PASSWORD ||
			col == COLUMN_BOTS || col == COLUMN_STEAMONLY || col == COLUMN_GAME;
	}
	// Shift+click on a second header: sorted by the first, and by this one where the first is equal
	int m_iSecondCol = -1;
	bool m_bSecondAscend = true;
	bool SecondSort( int column, bool ascend ) override
	{
		if( column != -1 && !CanSort( column )) return false;
		m_iSecondCol = column;
		m_bSecondAscend = ascend;
		return true;
	}
	cmpfn_t CurCmp() const
	{
		if( !CanSort( m_iSortingColumn )) return NULL;
		server_t::s_Sort[0].col = m_iSortingColumn;
		server_t::s_Sort[0].asc = m_bAscend;
		server_t::s_Sort[1].col = m_iSecondCol;
		server_t::s_Sort[1].asc = m_bSecondAscend;
		return server_t::CmpRows;
	}
	void InsertRow( const server_t &sv )
	{
		// never two rows for one address
		FOR_EACH_VEC( servers, k )
			if( !EngFuncs::NET_CompareAdr( &servers[k].adr, &sv.adr )) { servers[k] = sv; return; }
		if( bulkAdd )
		{
			servers.AddToTail( sv );
			sortDirty = true;
			return;
		}
		int pos = servers.Count();
		cmpfn_t f = CurCmp();
		if( f )
		{
			int lo = 0, hi = servers.Count();
			while( lo < hi )
			{
				int mid = ( lo + hi ) / 2;
				if( f( &servers[mid], &sv ) <= 0 ) lo = mid + 1; else hi = mid;
			}
			pos = lo;
		}
		servers.InsertBefore( pos, sv );
		if( Anchored())
		{
			// a row above the selection (or above the view) pushes both down by one,
			// so the selected server stays on the same line of the screen
			bool aboveSel = anchorSel >= 0 && pos <= anchorSel;
			if( aboveSel ) anchorSel++;
			// at the top with nothing picked it stays at the top (it was pushed to the middle of the
			// list while the servers loaded, as soon as the pointer was over it)
			if( aboveSel || ( pos <= anchorTop && ( anchorSel >= 0 || anchorTop > 0 ))) anchorTop++;
		}
	}
	void RemoveRow( int i )
	{
		servers.Remove( i );
		if( anchorSel == i ) anchorSel = -1; // the picked server itself left: no neighbour takes its place
		bool aboveSel = anchorSel > i;
		if( aboveSel ) anchorSel--;
		if( anchorTop > 0 && ( aboveSel || anchorTop > i )) anchorTop--;
	}
	// copy round trips measured after a row was added (4 times a second)
	void UpdateMeasuredPings()
	{
		static double next;
		double now = EngFuncs::DoubleTime();
		s_bWantRules = filterHideCountries && ( Hides( "RU" ) || Hides( "RO" ) || Hides( "BY" ));
		if( now < next ) return;
		next = now + 0.25;
		bool removed = false;
		for( int i = held.Count() - 1; i >= 0; i-- )
		{
			server_t &sv = held[i].server;
			int vac, bots;
			ProbeExtra( EngFuncs::NET_AdrToString( sv.adr ), &vac, &bots );
			if( !vac && now - held[i].since >= 2.5 && !held[i].askedAgain )
			{
				ProbeAskAgain( EngFuncs::NET_AdrToString( sv.adr )); // the reply may have been lost
				held[i].askedAgain = true;
			}
			char lang[12]; bool rulesDone;
			ProbeLang( EngFuncs::NET_AdrToString( sv.adr ), lang, sizeof( lang ), &rulesDone );
			bool waitBots = ( filterHideBots && sv.numcl > 0 || filterSteamAccount ) && !vac;
			bool waitRules = s_bWantRules && !rulesDone;
			if(( waitBots && now - held[i].since < 6.0 ) || ( waitRules && now - held[i].since < 2.5 ))
				continue; // no answer yet; after 6 s show it on what we know
			if( vac ) { sv.vac = vac; sv.bots = bots; sv.steam = ProbeSteam( EngFuncs::NET_AdrToString( sv.adr )); sv.steamOnly = ProbeSteamOnly( EngFuncs::NET_AdrToString( sv.adr )); }
			if( PassesFilters( sv )) { InsertRow( sv ); removed = true; }
			held.Remove( i );
		}
		for( int i = servers.Count() - 1; i >= 0; i-- )
		{
			const char *sadr = EngFuncs::NET_AdrToString( servers[i].adr );
			float r = PingMeasured( sadr );
			if( r > 0 && fabsf( r - servers[i].ping ) > 0.0005f )
				servers[i].SetPing( r ); // in place: the row doesn't move (the final sort puts it in order)
			int vac, bots;
			ProbeExtra( sadr, &vac, &bots );
			if( vac ) { servers[i].vac = vac; servers[i].bots = bots; servers[i].steam = ProbeSteam( sadr ); }
			servers[i].steamOnly = ProbeSteamOnly( sadr ); // (the rules come in after the first answer)
			if( !servers[i].favorite ) ProbeRetryMissing( sadr, filterHideBots, s_bWantRules );
			int fake = ProbeFake( sadr, servers[i].name );
			if( fake && !servers[i].fake )
			{
				servers[i].fake = fake;
				if( fake & ~FAKE_CLUSTER ) RememberFake( sadr, fake & ~FAKE_CLUSTER ); // (a join bunch: this session only)
			}
			if( !PassesFilters( servers[i] )) { RemoveRow( i ); removed = true; }
		}
		if( removed ) { Update(); countsDirty = true; lastSeen = now; } // bots / fakes found later
	}
	void SortIfDirty()
	{
		if( !sortDirty ) return;
		sortDirty = false;
		if( m_iSortingColumn != -1 ) Sort( m_iSortingColumn, m_bAscend );
	}

	bool Sort( int column, bool ascend ) override;
	bool SortRows( int column, bool ascend );
	int SortColumn() const { return m_iSortingColumn; }
	bool SortAscend() const { return m_bAscend; }

	void SetFilterMap( const char *mapname )
	{
		filterMap = filterMap_t( mapname );
	}

	float serversRefreshTime;
	float filterPing;
	char filterEmpty;
	char filterFull;
	char filterProtocol;
	CUtlVector<server_t> servers;
	// with "Hide servers full of bots" on, a new server waits here (unseen) until our own
	// query tells how many of its players are bots, so bot servers never flash into the list
	struct held_t { server_t server; double since; bool askedAgain; };
	CUtlVector<held_t> held;

	filterMap_t filterMap;
	CUtlVector<filterMap_t> filterMaps;
private:
	CMenuServerBrowser *parent;

	int m_iSortingColumn;
	bool m_bAscend;
};

class CMenuServerBrowser: public CSteamFrame
{
public:
	CMenuServerBrowser() : CSteamFrame( "CMenuServerBrowser" ), gameListModel( this ), m_iLastRefreshTab( -1 ) { SetDialogSize( 640, 384 ); m_iSteamTab = 0; m_bFiltersShown = false; m_szFriendsEmpty[0] = 0; }
	void SelectTab( int i ) { if( steamTabs.Selected() != i ) steamTabs.Select( i ); } // (Select calls OnSteamTab)
	void OpenBlacklistTab( void ) { m_iSteamTab = 6; if( steamTabs.Selected() != 6 ) steamTabs.Select( 6 ); }
	void Draw() override;
	void Show() override;
	void Hide() override;
	// closed by the player (X / Escape): the next open starts fresh (Internet tab, lowest ping first,
	// a new list). Joining a server hides the window without this: coming back keeps everything
	void OnClose() override { m_bFreshOpen = true; CSteamFrame::OnClose(); }
	bool m_bFreshOpen = false;
	void SaveTabView( void );
	bool KeyUp( int key ) override;

	void SetLANOnly( bool lanOnly )
	{
		m_bLanOnly = lanOnly;
	}
	void GetGamesList( void );
	void ClearList( void );
	void RefreshList( void );
	void RefreshAll( void );
	// Blacklist tab (where Steam has Friends)
	void ShowBlacklist( void );
	void BlockServer( void ) { BlockSelected( false ); }
	void BlockIP( void ) { BlockSelected( true ); }
	void BlockSelected( bool wholeIP );
	void CopyAddress( void );
	void UnblockSelected( void );
	bool m_bBlacklistTab = false;
	CSteamButton btnUnblock;
	void JoinGame( void );
	void ResetPing( void )
	{
		gameListModel.serversRefreshTime = EngFuncs::DoubleTime();
	}
	void ViewGameInfo( void );
	void OnTabSwitch( void );

	void ParseServerListFromFile( const char *filename, CUtlVector<favlist_entry_t> &list );
	void SaveServerListToFile( const char *filename, const CUtlVector<favlist_entry_t> &list );
	void QueryServerList( const CUtlVector<favlist_entry_t> &list );
	void RetryMissing( void );
	bool m_bRetried = false;
	void PumpPings( void );
	void SortNewPings( void );
	void FitFilterChecks( void );
	bool m_bPingSort = false;
	double m_flFinalSort = 0;
	double m_flQueueDone = 0;
	void FavoriteServer( void );
	void MaybeEnableFavoriteButton( void );
	void ToggleFavoriteButton( bool en );
	void OnChangeSelectedServer( void );
	void SaveLists( void );

	void ShowAddServerBox( void );
	void AddServer( void );

	void AddServerToList( netadr_t adr, const char *info );
	bool IsAddressInTab( int tab, const netadr_t &adr ) const;

	static void Connect( server_t &server );

	CSteamButton *joinGame;
	CSteamButton *createGame;
	CSteamButton *refresh;
	CSteamButton *viewGameInfo;
	CSteamButton *favorite;
	CSteamButton *addServer;
	CMenuSwitch tabSwitch; // internal state only: 0 internet, 2 favorites, 3 history

	// Steam "Servers" dialog widgets
	CSteamTabs steamTabs;
	CSteamButton btnAddCurrent;
	void AddCurrentServer( void );
	char m_szServersHeader[64];
	CUtlVector<favlist_entry_t> friendsList;
	char m_szFriendsEmpty[256];
	long long m_iFriendsAsked = 0; // unix time "steam_friends" was sent, 0 when not waiting
	double m_flFriendsAskedAt = 0;
	void AskFriends( void );
	void CheckFriendsFile( void );
	char m_szPlayersHeader[64];
	CSteamButton btnConnect, btnRefreshAll, btnQuickRefresh, btnFilters, btnInfo, btnFavorite, btnAddServer, btnCreate;
	CSteamLabel filterSummary;
	CSteamLabel steamStatus; // bottom line: logged in with Steam or not
	char m_szSteamStatus[200];
	double m_flSteamStatusAt = 0;
	unsigned int m_iSteamStatusColor = 0;
	void UpdateSteamStatus( void );
	CSteamLabel lFilterGame, tFilterGame;
	// servers/InternetGamesPage.res and the _Filters variant; page origin inside the dialog
	CSteamRes m_resPage, m_resFilters;
	int m_iPageX, m_iPageY, m_iPageW, m_iPageH;
	// the window can be made bigger (bottom-right corner): every control's place in Valve's
	// layout, moved by how much bigger it is -- the list and tabs grow, what is under the
	// list moves down, the right-hand buttons stay on the right (like the Windows browser)
	struct baserect_t { CMenuBaseItem *item; Point pos; Size size; };
	CUtlVector<baserect_t> m_Base;
	int m_iBaseW = 0, m_iBaseH = 0, m_iBasePageW = 0, m_iBasePageH = 0;
	void OnResized() override { LayoutList(); }
	void PlaceOnPage( CMenuBaseItem &item, const char *name, int fx, int fy, int fw, int fh, bool filters = false );
	void UpdateCountryCounts();
	CSteamLabel lFilterLatency, lFilterMap, lFilterProto, lFilterSecure;
	CSteamCheck chkNotFull, chkNotEmpty, chkNoPassword, chkHideBots, chkHideCountries, chkSteamAccount;
	CSteamCombo hideCountryList; // many can be ticked; next to "Hide countries"
	CSteamEntry filterMapText;
	CSteamLabel lFilterName, lFilterCountry;
	CSteamEntry filterNameText;
	CSteamCombo filterCountryList;
	CSteamComboInt filterSecure;
	CMenuBaseItem dummyPage;
	int m_iSteamTab;
	bool m_bFiltersShown;
	bool m_bNoQuery;
	CSteamContextMenu contextMenu;
	void OnSteamTab( void );
	void OpenContextMenu( void );
	void JoinPressed( void );
	void FilterChanged( void );
	void ApplyFilters( void );
	void ToggleFilters( void );
	void LayoutList( void );
	void UpdateSummary( void );

	CSteamComboFloat filterPing;
	CSteamComboInt filterEmpty;
	CSteamComboInt filterFull;
	CSteamComboInt filterProtocol;

	CSteamMessageBox msgBox;
	CSteamButton fakeTipsLink; // title bar: "How to spot a fake server?" opens the tips
	CSteamMessageBox fakeTipsBox;
	void ShowFakeTips( void ) { fakeTipsBox.Show(); }
	CSteamList	gameList;
	CMenuGameListModel gameListModel;

	CSteamPasswordBox askPassword;
	CSteamEntry password;

	CSteamMessageBox addServerBox;
	CSteamEntry addressField;
	CSteamCombo serverProtocol; // (no longer shown: every server is GoldSrc 48)
	CSteamLabel addServerExample;

	int	  refreshTime;
	int   refreshTime2;

	bool m_bLanOnly;

	CUtlVector<favlist_entry_t> favoritesList;
	CUtlVector<favlist_entry_t> historyList;
	int m_iLastRefreshTab;
	CUtlVector<server_t> m_InternetServers[INTERNET_TAB_COUNT];
	// per tab: when its list was loaded, whether the loading was cut short by leaving the tab, and the
	// view the player left there (going to Favorites and back kept nothing: the list loaded again)
	double m_flTabLoaded[INTERNET_TAB_COUNT] = {};
	bool m_bTabPartial[INTERNET_TAB_COUNT] = {};
	int m_iTabTop[INTERNET_TAB_COUNT] = {};
	char m_szTabSel[INTERNET_TAB_COUNT][64] = {};
	int m_iShownTab = -1;
	// the rows as shown when the player left each tab (rows wait for their server's checks, which a
	// refresh on another tab forgets: re-adding them left the list empty)
	CUtlVector<server_t> m_TabRows[INTERNET_TAB_COUNT], m_TabSeen[INTERNET_TAB_COUNT];
	CUtlVector<filterMap_t> m_TabMaps[INTERNET_TAB_COUNT];
	CUtlVector<server_t> m_LanServers;
private:
	void _Init() override;
	void _VidInit() override;
};

static server_t staticServerSelect( netadr_t(), "", false );

/*
=================
Fake server blocklist

blocked_servers.txt: your own additions, one IP (or ip:port) per line, // comments allowed
Any IPv4 address found in these files is hidden from the browser (favorites stay visible).
=================
*/
static CUtlVector<unsigned int> s_FakeIPs;
static void SanitizeServerField( char *dst, const char *src, size_t size );

// ---- direct queries (Favorites, History, Steam list): sent a few per frame.
// Ping = round trip of our own A2S_INFO, timed on a background thread with its own
// socket like Steam does. Timing the engine's reply instead counted the frames the game
// took to get to it, which on a 1500-server refresh added 100+ ms.
#define SENT_SLOTS 16384
// fake-server signs found by the probe thread (see PlayersReply)
#define FAKE_SAMETIME  1 // 3+ undeclared players with the very same connection time
#define FAKE_WHOLESEC  2 // undeclared players whose times are whole seconds (generated)
#define FAKE_RENAMED   4 // answers with a different server's name seconds later (proxy farms)
#define FAKE_FARM      8 // 3+ servers on one IP, same map, the very same player count (copies with other names)
static struct { char sadr[48]; double t; float rtt; signed char vac; unsigned char bots; unsigned char players, stage, fake, reprobe; char name[64], name2[64];
	unsigned char rules; unsigned short rulesGot; unsigned char rulesTotal; char lang[12]; unsigned char dlRuRo; unsigned char steam; bool nonSteamOk;
	double tRetry; unsigned char retries;
	unsigned char own, posted;
	double pt, lastSend; float calm; bool calmAsked; } s_Sent[SENT_SLOTS]; // rules: 0 not asked, 1 asked, 2 read
// own: a GoldSrc server asked only by our thread (one packet per server, not one by the engine
// as well: two queries per server at 250/s clogged home routers and showed pings 2-3x too high);
// its info reply is turned into the engine's info string here and handed to the list (s_InfoQ).
// posted: that was done for this query, so the 2 s name re-check doesn't touch the row again.
// pt: when the query whose answer we time went out (0 = none on its way); lastSend: any query.
// rtt: the answer to the first query, taken while hundreds a second go out, so often too high.
// calm: the best of up to 3 later pings, a few at a time once the list is in (PumpPings): shown
// instead of rtt. (Idea: mainui_cpp 035bf89, which pings each server again after its info reply.)
static int s_iSentGen; // goes up with every refresh (ClearSent)
static unsigned int SentHash( const char *s ) { unsigned int h = 2166136261u; while( *s ) h = ( h ^ (unsigned char)*s++ ) * 16777619u; return h; }
static int SentSlot( const char *sadr, bool create )
{
	unsigned int h = SentHash( sadr );
	for( int i = 0; i < SENT_SLOTS; i++ )
	{
		int k = ( h + i ) & ( SENT_SLOTS - 1 );
		if( !strcmp( s_Sent[k].sadr, sadr )) return k;
		if( !s_Sent[k].sadr[0] )
		{
			if( !create ) return -1;
			Q_strncpy( s_Sent[k].sadr, sadr, sizeof( s_Sent[k].sadr ));
			return k;
		}
	}
	return -1;
}

#if !defined( _WIN32 )
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/uio.h>
static pthread_mutex_t s_PingLock = PTHREAD_MUTEX_INITIALIZER;
static void SeenAnswer( const char *sadr );
/* the query port: ONE for the whole session. (16.12.2026 a new port every 5 s and every refresh was tried,
   like NextClient does: each refresh then got fewer servers. A home router keeps an entry per port +
   server, ~4,600 a refresh; with one port they are reused, with new ports they pile up until the
   router's table is full and it drops answers.) What keeps the load low instead: at most PING_WINDOW
   questions waiting (PumpQueries), few retries, extra pings only for the rows on screen. The pool below
   stays able to hold more than one port (the thread reads all of them), but only one is opened */
#include <poll.h>
#define PING_SOCKS 6
#define PING_SOCK_NEW 1e12  // never a new port (see above)
#define PING_SOCK_CLOSE 15.0 // a port is closed this long after it was opened
static int s_iPingSocks[PING_SOCKS] = { -1, -1, -1, -1, -1, -1 };
static double s_flPingSockOpened[PING_SOCKS];
static int s_iPingSockCur = -1; // the one new questions go out on
static bool s_bPingThread;
static bool s_bPingSockFresh; // a refresh asked for a new port
static double PingClock( void )
{
	struct timespec ts;
	clock_gettime( CLOCK_MONOTONIC, &ts );
	return ts.tv_sec + ts.tv_nsec * 1e-9;
}
// A2S_RULES reply ('E', or one piece of a split reply): look for amx_language / amx_lang.
// GoldSrc split header: FE FF FF FF, 4 bytes id, 1 byte (number << 4 | total).
static void RulesReply( const char *sadr, const unsigned char *buf, int n, int total, int number )
{
	char lang[12] = "";
	const unsigned char *e = buf + n;
	int dlRuRo = 0;
	for( const unsigned char *p = buf; p + 15 < e; p++ )
	{
		if( memcmp( p, "sv_downloadurl", 15 )) continue; // key and its 0
		char url[256];
		const unsigned char *q = p + 15;
		int i = 0;
		while( q < e && *q && i < (int)sizeof( url ) - 1 ) url[i++] = *q++;
		url[i] = 0;
		dlRuRo = UrlSite( url );
		break;
	}
	// ReUnion / dproto (they let non-Steam players in) say so in the rules
	bool nonSteam = false;
	for( const unsigned char *p = buf; p + 12 < e && !nonSteam; p++ )
		if(( p == buf || p[-1] == 0 ) && ( !memcmp( p, "reu_version", 12 ) || !memcmp( p, "dp_version", 11 ) || !memcmp( p, "dproto_", 7 )))
			nonSteam = true;
	for( const unsigned char *p = buf; p + 9 < e; p++ )
	{
		if( memcmp( p, "amx_lang", 8 )) continue;
		const unsigned char *q = p;
		while( q < e && *q ) q++; // key: amx_language / amx_lang
		if( q - p > 12 || q + 1 >= e ) continue;
		q++;
		int i = 0;
		while( q < e && *q && i < (int)sizeof( lang ) - 1 ) lang[i++] = *q++;
		lang[i] = 0;
		break;
	}
	pthread_mutex_lock( &s_PingLock );
	int k = SentSlot( sadr, false );
	if( k >= 0 && s_Sent[k].rules == 1 )
	{
		if( lang[0] ) Q_strncpy( s_Sent[k].lang, lang, sizeof( s_Sent[k].lang ));
		if( dlRuRo ) s_Sent[k].dlRuRo = dlRuRo;
		if( nonSteam ) s_Sent[k].nonSteamOk = true;
		if( total <= 1 ) s_Sent[k].rules = 2;
		else
		{
			s_Sent[k].rulesTotal = total;
			s_Sent[k].rulesGot |= 1 << ( number & 15 );
			if( lang[0] || s_Sent[k].rulesGot == ( 1 << total ) - 1 ) s_Sent[k].rules = 2; // found it, or every piece is in
		}
	}
	pthread_mutex_unlock( &s_PingLock );
}

// A2S_PLAYER reply: fake servers fill the list with made-up players that all
// "connected" at the very same moment (identical durations to the tenth of a second;
// real players reconnecting after a restart land tenths of seconds apart), or whose
// times are whole seconds (a real connection time has a random fraction; only bots,
// which servers declare, show whole seconds).
static void PlayersReply( const char *sadr, const unsigned char *buf, ssize_t n )
{
	const unsigned char *e = buf + n, *c = buf + 6;
	int count = n > 5 ? buf[5] : 0, named = 0;
	float times[64], all[64];
	int nt = 0, na = 0, timed = 0, whole = 0;
	for( int i = 0; i < count && c < e; i++ )
	{
		c++; // index
		if( c < e && *c ) named++;
		while( c < e && *c ) c++;
		c++;
		if( c + 8 > e ) break;
		float dur;
		memcpy( &dur, c + 4, 4 );
		c += 8;
		if( dur > 600.0f && nt < 64 ) times[nt++] = dur;
		if( dur > 0.0f && na < 64 ) all[na++] = dur;
		if( dur > 60.0f && dur < 100000.0f )
		{
			timed++;
			if( fabsf( dur - roundf( dur )) < 0.001f ) whole++;
		}
	}
	int same = 0;
	for( int i = 0; i < nt; i++ )
	{
		int m = 0;
		for( int j = 0; j < nt; j++ )
			if( fabsf( times[i] - times[j] ) < 0.05f ) m++;
		same = Q_max( same, m );
	}
	// the most players whose join times lie within one 90 s window (185.212.128.190, 16.12.2026: 28 made-up
	// names like Delta83 / Pixel36, all "joined" within 90 s of each other 37 hours earlier)
	int bunch = 0;
	for( int i = 0; i < na; i++ )
	{
		int m = 0;
		for( int j = 0; j < na; j++ )
			if( all[j] >= all[i] && all[j] - all[i] <= 90.0f ) m++;
		bunch = Q_max( bunch, m );
	}
	// servers answer an unaccepted challenge with an empty list: wait for the real one
	if( count == 0 || named == 0 )
		return;
	pthread_mutex_lock( &s_PingLock );
	int k = SentSlot( sadr, false );
	if( k >= 0 && s_Sent[k].stage == 1 )
	{
		s_Sent[k].stage = 2;
		if( same - s_Sent[k].bots >= 3 ) s_Sent[k].fake |= FAKE_SAMETIME;
		if( whole - s_Sent[k].bots >= 4 && whole * 10 >= timed * 9 ) s_Sent[k].fake |= FAKE_WHOLESEC;
		// 10+ players beyond the declared bots, at least 9 in 10 of them in one 90 s bunch, and that
		// bunch over 90 minutes old. (A map change makes everyone reconnect, so a real server's times
		// bunch up too for a while after one: a gather or a new map. But no map or match lasts 90
		// minutes with nobody leaving or coming: 28 players "joined together 37 hours ago" are made up.
		// Tried on 382 busy servers 16.12.2026: only two such, both fakes.)
		float youngest = 1e9f;
		for( int i = 0; i < na; i++ ) youngest = Q_min( youngest, all[i] );
		if( na - s_Sent[k].bots >= 10 && bunch * 10 >= na * 9 && youngest > 5400.0f ) s_Sent[k].fake |= FAKE_CLUSTER;
	}
	pthread_mutex_unlock( &s_PingLock );
}

#define INFO_QUEUE 4096
static struct { char sadr[48]; char info[640]; } s_InfoQ[INFO_QUEUE];
static int s_iInfoHead, s_iInfoTail; // under s_PingLock: head = next to write, tail = next to read
// "\\" and '"' would break the info string (the engine replaces them the same way)
static void InfoSafe( char *dst, const unsigned char *src, const unsigned char *e, int size )
{
	int n = 0;
	for( ; src < e && *src && n + 1 < size; src++ )
		dst[n++] = ( *src == '\\' || *src == '"' || *src < 0x20 ) ? ' ' : *src;
	dst[n] = 0;
}
// A2S_INFO reply ('I' new, 'm' old GoldSrc) -> the same info string the engine builds
// (CL_ParseGoldSrcStatusMessage); false when it isn't a sane GoldSrc answer
static bool InfoString( const unsigned char *buf, int n, char *out, int size )
{
	const unsigned char *e = buf + n, *c = buf + 5;
	char host[128], map[64], dir[64];
	int proto = 48, numcl, maxcl, bots, password;
	#define STR( dst ) do { InfoSafe( dst, c, e, sizeof( dst )); while( c < e && *c ) c++; c++; } while( 0 )
	#define SKIP() do { while( c < e && *c ) c++; c++; } while( 0 )
	if( buf[4] == 'I' )
	{
		if( c >= e ) return false;
		proto = *c++;
		STR( host ); STR( map ); STR( dir ); SKIP(); // game description
		c += 2; // app id
		if( c + 6 > e ) return false;
		numcl = c[0]; maxcl = c[1]; bots = c[2]; password = c[5];
	}
	else if( buf[4] == 'm' )
	{
		SKIP(); // address
		STR( host ); STR( map ); STR( dir ); SKIP();
		if( c + 6 > e ) return false;
		numcl = c[0]; maxcl = c[1]; password = c[5];
		bots = 0;
	}
	else return false;
	#undef STR
	#undef SKIP
	if( maxcl <= 0 || maxcl > 64 || numcl > maxcl || bots > maxcl )
		return false;
	snprintf( out, size, "\\p\\%d\\gs\\1\\map\\%s\\dm\\0\\team\\0\\coop\\0\\numcl\\%d\\maxcl\\%d\\gamedir\\%s\\password\\%d\\host\\%s",
		proto, map, numcl, maxcl, dir, password ? 1 : 0, host );
	return true;
}

static void *PingThread( void * )
{
	unsigned char buf[1400];
	int fd = -1;
	for( ;; )
	{
		// a port whose time is over is closed here (only this thread reads them: never one in use)
		struct pollfd pf[PING_SOCKS];
		int np = 0;
		pthread_mutex_lock( &s_PingLock );
		double tnow = PingClock();
		for( int i = 0; i < PING_SOCKS; i++ )
		{
			if( s_iPingSocks[i] < 0 ) continue;
			if( i != s_iPingSockCur && tnow - s_flPingSockOpened[i] > PING_SOCK_CLOSE )
			{
				close( s_iPingSocks[i] );
				s_iPingSocks[i] = -1;
				continue;
			}
			pf[np].fd = s_iPingSocks[i]; pf[np].events = POLLIN; pf[np].revents = 0; np++;
		}
		pthread_mutex_unlock( &s_PingLock );
		if( !np ) { usleep( 100000 ); continue; }
		if( poll( pf, np, 100 ) <= 0 )
			continue;
		fd = -1;
		for( int i = 0; i < np && fd < 0; i++ )
			if( pf[i].revents & POLLIN ) fd = pf[i].fd;
		if( fd < 0 )
			continue;
		struct sockaddr_in from = {};
		struct iovec iov = { buf, sizeof( buf ) };
		union { struct cmsghdr align; char space[CMSG_SPACE( sizeof( struct timeval ))]; } ctl;
		struct msghdr mh = {};
		mh.msg_name = &from; mh.msg_namelen = sizeof( from );
		mh.msg_iov = &iov; mh.msg_iovlen = 1;
		mh.msg_control = &ctl; mh.msg_controllen = sizeof( ctl );
		ssize_t n = recvmsg( fd, &mh, MSG_DONTWAIT );
		double now = PingClock();
		// when the packet reached the Mac, not when this thread got to it (answers come in bunches)
		if( n > 0 )
			for( struct cmsghdr *cm = CMSG_FIRSTHDR( &mh ); cm; cm = CMSG_NXTHDR( &mh, cm ))
				if( cm->cmsg_level == SOL_SOCKET && cm->cmsg_type == SCM_TIMESTAMP )
				{
					struct timeval tv, cur;
					memcpy( &tv, CMSG_DATA( cm ), sizeof( tv ));
					gettimeofday( &cur, NULL );
					double waited = ( cur.tv_sec - tv.tv_sec ) + ( cur.tv_usec - tv.tv_usec ) * 1e-6;
					if( waited > 0 && waited < 1.0 ) now -= waited;
				}
		if( n >= 9 && buf[0] == 0xFE && buf[1] == 0xFF && buf[2] == 0xFF && buf[3] == 0xFF )
		{
			// a split reply: the rules list is often longer than one packet
			char sadr[48];
			snprintf( sadr, sizeof( sadr ), "%s:%d", inet_ntoa( from.sin_addr ), ntohs( from.sin_port ));
			RulesReply( sadr, buf, n, buf[8] & 0x0F, buf[8] >> 4 );
			continue;
		}
		if( n < 5 || buf[0] != 0xFF || buf[1] != 0xFF || buf[2] != 0xFF || buf[3] != 0xFF )
			continue;
		// 'I' info, 'm' old info, 'A' challenge: all are a full round trip; 'D' players, 'E' rules
		if( buf[4] != 'I' && buf[4] != 'm' && buf[4] != 'A' && buf[4] != 'D' && buf[4] != 'E' )
			continue;
		char sadr[48];
		snprintf( sadr, sizeof( sadr ), "%s:%d", inet_ntoa( from.sin_addr ), ntohs( from.sin_port ));
		if( buf[4] == 'E' )
		{
			RulesReply( sadr, buf, n, 1, 0 );
			continue;
		}
		if( buf[4] == 'D' )
		{
			PlayersReply( sadr, buf, n );
			continue;
		}
		// the full A2S_INFO reply also says what the engine doesn't pass on: VAC and bots
		int vac = 0, bots = -1, players = 0, steam = 0;
		char name[64] = "";
		const unsigned char *e = buf + n;
		const unsigned char *c = buf + 5;
		#define SKIPSTR() do { while( c < e && *c ) c++; c++; } while( 0 )
		if( buf[4] == 'I' )
		{
			c++; // protocol
			if( c < e ) Q_strncpy( name, (const char *)c, Q_min( (int)sizeof( name ), (int)( e - c )));
			SKIPSTR(); SKIPSTR(); SKIPSTR(); SKIPSTR(); // name map folder game
			c += 2 + 2; // appid, players, max
			if( c + 5 <= e ) { bots = c[0]; vac = c[4] ? 2 : 1; players = c[-2]; }
			// after the version, the extra data flags: 0x10 = the server's Steam ID. A server logged
			// in to Steam has one with an account number; cracked ones send none or a 0 account
			steam = 1;
			if( c + 5 < e )
			{
				const unsigned char *v = c + 5;
				while( v < e && *v ) v++;
				v++;
				if( v < e )
				{
					int edf = *v++;
					if( edf & 0x80 ) v += 2; // game port
					if(( edf & 0x10 ) && v + 8 <= e )
					{
						unsigned long long sid = 0;
						for( int b = 7; b >= 0; b-- ) sid = ( sid << 8 ) | v[b];
						int type = (int)(( sid >> 52 ) & 0xF );
						if(( type == 3 || type == 4 ) && ( sid & 0xFFFFFFFFull )) steam = 2;
					}
				}
			}
		}
		else if( buf[4] == 'm' )
		{
			SKIPSTR(); // address
			if( c < e ) Q_strncpy( name, (const char *)c, Q_min( (int)sizeof( name ), (int)( e - c )));
			SKIPSTR(); SKIPSTR(); SKIPSTR(); SKIPSTR(); // name map folder game
			if( c < e ) players = c[0];
			c += 3 + 3; // players max protocol, type environment visibility
			if( c < e )
			{
				bool mod = *c++ != 0;
				if( mod ) { SKIPSTR(); SKIPSTR(); c++; c += 4 + 4 + 1 + 1; }
				if( c + 2 <= e ) { vac = c[0] ? 2 : 1; bots = c[1]; }
				steam = 1; // the old reply carries no Steam ID
			}
		}
		#undef SKIPSTR
		pthread_mutex_lock( &s_PingLock );
		int k = SentSlot( sadr, false );
		if( k >= 0 && s_Sent[k].t > 0 && s_Sent[k].rtt <= 0 )
			SeenAnswer( sadr );
		if( k >= 0 && s_Sent[k].t > 0 )
		{
			float trip = s_Sent[k].pt > 0 ? (float)Q_max( now - s_Sent[k].pt, 0.0001 ) : 0;
			if( trip > 0 && s_Sent[k].calmAsked )
			{
				if( trip < 1.5f && ( s_Sent[k].calm <= 0 || trip < s_Sent[k].calm ))
					s_Sent[k].calm = trip;
			}
			else if( s_Sent[k].rtt <= 0 )
				s_Sent[k].rtt = trip > 0 ? trip : (float)( now - s_Sent[k].t );
			s_Sent[k].pt = 0; // answered: the challenge / info packets that follow aren't a ping
			if( vac ) { s_Sent[k].vac = vac; s_Sent[k].bots = bots < 0 ? 0 : bots; s_Sent[k].players = players; }
			if( steam ) s_Sent[k].steam = steam;
			if( name[0] && !s_Sent[k].name[0] ) Q_strncpy( s_Sent[k].name, name, sizeof( s_Sent[k].name ));
			else if( name[0] && s_Sent[k].reprobe == 1 && !s_Sent[k].name2[0] ) Q_strncpy( s_Sent[k].name2, name, sizeof( s_Sent[k].name2 ));
			if( s_Sent[k].own && !s_Sent[k].posted && ( buf[4] == 'I' || buf[4] == 'm' ) &&
				( s_iInfoHead + 1 ) % INFO_QUEUE != s_iInfoTail &&
				InfoString( buf, (int)n, s_InfoQ[s_iInfoHead].info, sizeof( s_InfoQ[0].info )))
			{
				Q_strncpy( s_InfoQ[s_iInfoHead].sadr, sadr, sizeof( s_InfoQ[0].sadr ));
				s_iInfoHead = ( s_iInfoHead + 1 ) % INFO_QUEUE;
				s_Sent[k].posted = 1;
			}
		}
		// "Hide Russian & Romanian": its rules tell the AMX language
		bool askRules = false, challengeForRules = false;
		if( k >= 0 && ( s_bWantRules || steam == 2 )) // (Steam servers: are non-Steam players let in?)
		{
			if( vac && s_Sent[k].rules == 0 ) { s_Sent[k].rules = 1; askRules = true; }
			challengeForRules = s_Sent[k].rules == 1;
		}
		// a server claiming 3+ real players gets its player list checked once
		bool askPlayers = false, challengeForPlayers = false;
		if( k >= 0 )
		{
			if( vac && players - ( bots < 0 ? 0 : bots ) >= 3 && s_Sent[k].stage == 0 )
			{
				s_Sent[k].stage = 1;
				askPlayers = true;
			}
			challengeForPlayers = s_Sent[k].stage == 1;
		}
		// a calm ping only wanted the round trip: nothing more to ask when the info is known
		bool wantInfo = k >= 0 && ( !s_Sent[k].calmAsked || !s_Sent[k].vac || ( s_Sent[k].own && !s_Sent[k].posted ) ||
			( s_Sent[k].reprobe == 1 && !s_Sent[k].name2[0] ));
		if( k >= 0 && ( askPlayers || askRules || buf[4] == 'A' )) s_Sent[k].lastSend = PingClock();
		pthread_mutex_unlock( &s_PingLock );
		if( askPlayers )
			sendto( fd, "\xFF\xFF\xFF\xFFU\xFF\xFF\xFF\xFF", 9, 0, (struct sockaddr *)&from, sizeof( from ));
		if( askRules )
			sendto( fd, "\xFF\xFF\xFF\xFFV\xFF\xFF\xFF\xFF", 9, 0, (struct sockaddr *)&from, sizeof( from ));
		// the same challenge number works for the rules query
		if( buf[4] == 'A' && n >= 9 && k >= 0 && challengeForRules && !askRules )
		{
			unsigned char q3[5 + 4];
			memcpy( q3, "\xFF\xFF\xFF\xFFV", 5 );
			memcpy( q3 + 5, buf + 5, 4 );
			sendto( fd, q3, sizeof( q3 ), 0, (struct sockaddr *)&from, sizeof( from ));
		}
		// newer servers answer with a challenge first: ask again with it
		if( buf[4] == 'A' && n >= 9 && k >= 0 )
		{
			if( challengeForPlayers )
			{
				unsigned char q2[5 + 4];
				memcpy( q2, "\xFF\xFF\xFF\xFFU", 5 );
				memcpy( q2 + 5, buf + 5, 4 );
				sendto( fd, q2, sizeof( q2 ), 0, (struct sockaddr *)&from, sizeof( from ));
			}
			else if( wantInfo )
			{
				unsigned char q2[25 + 4];
				memcpy( q2, "\xFF\xFF\xFF\xFFTSource Engine Query", 25 );
				memcpy( q2 + 25, buf + 5, 4 );
				sendto( fd, q2, sizeof( q2 ), 0, (struct sockaddr *)&from, sizeof( from ));
			}
		}
	}
	return NULL;
}
// the port new questions go out on: a new one when the current one is older than PING_SOCK_NEW, or a
// refresh asked for one (keeps the current one when all slots still wait for late answers)
static int PingSock( void )
{
	pthread_mutex_lock( &s_PingLock );
	double now = PingClock();
	int cur = s_iPingSockCur;
	if( cur < 0 || s_iPingSocks[cur] < 0 || s_bPingSockFresh || now - s_flPingSockOpened[cur] > PING_SOCK_NEW )
	{
		int slot = -1;
		for( int i = 0; i < PING_SOCKS && slot < 0; i++ )
			if( s_iPingSocks[i] < 0 ) slot = i;
		if( slot >= 0 )
		{
			int fd = socket( AF_INET, SOCK_DGRAM, 0 );
			if( fd >= 0 )
			{
				int on = 1, room = 1 << 20; // room for a burst of answers: a full buffer drops them
				setsockopt( fd, SOL_SOCKET, SO_TIMESTAMP, &on, sizeof( on ));
				setsockopt( fd, SOL_SOCKET, SO_RCVBUF, &room, sizeof( room ));
				s_iPingSocks[slot] = fd;
				s_flPingSockOpened[slot] = now;
				s_iPingSockCur = cur = slot;
				s_bPingSockFresh = false;
			}
		}
	}
	int fd = cur >= 0 ? s_iPingSocks[cur] : -1;
	pthread_mutex_unlock( &s_PingLock );
	if( fd >= 0 && !s_bPingThread )
	{
		pthread_t t;
		if( !pthread_create( &t, NULL, PingThread, NULL )) { pthread_detach( t ); s_bPingThread = true; }
	}
	return fd;
}

static void PingSend( const char *sadr, bool own = false )
{
	int sock = PingSock();
	if( sock < 0 ) return;
	char host[48];
	Q_strncpy( host, sadr, sizeof( host ));
	char *colon = strrchr( host, ':' );
	if( !colon ) return;
	*colon = 0;
	struct sockaddr_in to = {};
	to.sin_family = AF_INET;
	to.sin_port = htons( atoi( colon + 1 ));
	if( inet_pton( AF_INET, host, &to.sin_addr ) != 1 ) return;
	static const char q[] = "\xFF\xFF\xFF\xFFTSource Engine Query";
	pthread_mutex_lock( &s_PingLock );
	int k = SentSlot( sadr, true );
	if( k >= 0 ) { s_Sent[k].t = PingClock(); s_Sent[k].rtt = 0; s_Sent[k].vac = 0; s_Sent[k].bots = 0; s_Sent[k].stage = 0; s_Sent[k].name[0] = 0; s_Sent[k].name2[0] = 0; s_Sent[k].reprobe = 0;
		s_Sent[k].rules = 0; s_Sent[k].rulesGot = 0; s_Sent[k].rulesTotal = 0; s_Sent[k].lang[0] = 0; s_Sent[k].dlRuRo = 0; s_Sent[k].steam = 0; s_Sent[k].nonSteamOk = false;
		s_Sent[k].tRetry = 0; s_Sent[k].retries = 0; s_Sent[k].own = own; s_Sent[k].posted = 0;
		s_Sent[k].pt = s_Sent[k].lastSend = s_Sent[k].t; s_Sent[k].calm = 0; s_Sent[k].calmAsked = false; }
	pthread_mutex_unlock( &s_PingLock );
	sendto( sock, q, sizeof( q ), 0, (struct sockaddr *)&to, sizeof( to ));
}
// second info query without resetting what the first one found
static void PingAgain( const char *sadr, bool calm = false )
{
	if( !s_bPingThread ) return;
	int sock = PingSock();
	if( sock < 0 ) return;
	char host[48];
	Q_strncpy( host, sadr, sizeof( host ));
	char *colon = strrchr( host, ':' );
	if( !colon ) return;
	*colon = 0;
	struct sockaddr_in to = {};
	to.sin_family = AF_INET;
	to.sin_port = htons( atoi( colon + 1 ));
	if( inet_pton( AF_INET, host, &to.sin_addr ) != 1 ) return;
	static const char q[] = "\xFF\xFF\xFF\xFFTSource Engine Query";
	pthread_mutex_lock( &s_PingLock );
	int k = SentSlot( sadr, false );
	if( k >= 0 )
	{
		// timed from this send. (It was timed from the first one: a lost reply showed as 999 ms)
		double now = PingClock();
		if( now - s_Sent[k].lastSend > 1.0 ) { s_Sent[k].pt = now; s_Sent[k].calmAsked = calm; }
		s_Sent[k].lastSend = now;
	}
	pthread_mutex_unlock( &s_PingLock );
	sendto( sock, q, sizeof( q ), 0, (struct sockaddr *)&to, sizeof( to ));
}
// one calm ping; not while an answer to something else may still be on its way from that server
// (it would be taken for this ping's answer and read far too low)
static bool PingCalm( const char *sadr )
{
	pthread_mutex_lock( &s_PingLock );
	int k = SentSlot( sadr, false );
	bool ok = k >= 0 && s_Sent[k].t > 0 && s_Sent[k].rtt > 0 && PingClock() - s_Sent[k].lastSend > 2.0;
	pthread_mutex_unlock( &s_PingLock );
	if( ok ) PingAgain( sadr, true );
	return ok;
}
// measured round trip, or <= 0 while unknown
static float PingMeasured( const char *sadr )
{
	pthread_mutex_lock( &s_PingLock );
	int k = SentSlot( sadr, false );
	float r = k < 0 ? 0 : s_Sent[k].calm > 0 ? s_Sent[k].calm : s_Sent[k].rtt;
	pthread_mutex_unlock( &s_PingLock );
	// over ~1 s isn't a usable ping (a very late reply): cap it like the fallback in PingFor
	if( r > 0.999f ) r = 0.999f;
	return r;
}
static void ProbeAskAgain( const char *sadr ) { PingAgain( sadr ); }
// a server shown without its bot count / language (the reply was lost): ask again every
// 4 s, up to 3 times -- when the answer comes the filters run again and can hide it
static bool JoinInProgress( void );
static void ProbeRetryMissing( const char *sadr, bool needInfo, bool needRules )
{
	if( JoinInProgress())
		return; // no extra queries while the game is joining a server (see JoinInProgress)
	bool send = false;
	pthread_mutex_lock( &s_PingLock );
	int k = SentSlot( sadr, false );
	if( k >= 0 && s_Sent[k].t > 0 )
	{
		double now = PingClock();
		bool infoMissing = needInfo && !s_Sent[k].vac;
		bool rulesMissing = needRules && s_Sent[k].rules != 2;
		if(( infoMissing || rulesMissing ) && s_Sent[k].retries < 3 &&
			now - s_Sent[k].t > 4.0 && now - s_Sent[k].tRetry > 4.0 )
		{
			s_Sent[k].tRetry = now;
			s_Sent[k].retries++;
			if( rulesMissing && s_Sent[k].vac ) s_Sent[k].rules = 0; // the info reply asks for the rules again
			send = true;
		}
	}
	pthread_mutex_unlock( &s_PingLock );
	if( send ) PingAgain( sadr );
}
static int ProbeDlRuRo( const char *sadr )
{
	pthread_mutex_lock( &s_PingLock );
	int k = SentSlot( sadr, false );
	int r = k >= 0 ? s_Sent[k].dlRuRo : 0;
	pthread_mutex_unlock( &s_PingLock );
	return r;
}

static void ProbeLang( const char *sadr, char *lang, int size, bool *done )
{
	pthread_mutex_lock( &s_PingLock );
	int k = SentSlot( sadr, false );
	Q_strncpy( lang, k >= 0 ? s_Sent[k].lang : "", size );
	*done = k >= 0 && s_Sent[k].rules == 2;
	pthread_mutex_unlock( &s_PingLock );
}
// asked less than PING_WAIT seconds ago and not answered yet: a question still out
#define PING_WAIT 0.75
static bool PingWaiting( const char *sadr )
{
	pthread_mutex_lock( &s_PingLock );
	int k = SentSlot( sadr, false );
	bool w = k >= 0 && s_Sent[k].t > 0 && s_Sent[k].rtt <= 0 && PingClock() - s_Sent[k].t < PING_WAIT;
	pthread_mutex_unlock( &s_PingLock );
	return w;
}
// seconds since this server was last asked, or -1 if it never was
static double SinceSent( const char *sadr )
{
	pthread_mutex_lock( &s_PingLock );
	int k = SentSlot( sadr, false );
	double t = k >= 0 && s_Sent[k].t > 0 ? PingClock() - s_Sent[k].t : -1;
	pthread_mutex_unlock( &s_PingLock );
	return t;
}

static CUtlVector<CUtlString> s_SteamRejects; // steam_only_servers.txt: servers that refused us
static void LoadSteamRejects( void )
{
	s_SteamRejects.RemoveAll();
	char *f = (char *)EngFuncs::COM_LoadFile( "steam_only_servers.txt" );
	if( !f ) return;
	for( char *c = f; *c; )
	{
		char *end = c; while( *end && *end != '\n' && *end != '\r' ) end++;
		char save = *end; *end = 0;
		if( *c ) s_SteamRejects.AddToTail( CUtlString( c ));
		*end = save; c = end; while( *c == '\n' || *c == '\r' ) c++;
	}
	EngFuncs::COM_FreeFile( f );
}

static CUtlVector<CUtlString> s_SteamOnlySeen; // once seen as Steam only, it stays marked (re-asking reset it: the icon flickered)
static int ProbeSteamOnly( const char *sadr )
{
	FOR_EACH_VEC( s_SteamRejects, i )
		if( !strcmp( s_SteamRejects[i].String(), sadr )) return 2;
	FOR_EACH_VEC( s_SteamOnlySeen, i )
		if( !strcmp( s_SteamOnlySeen[i].String(), sadr )) return 1;
	pthread_mutex_lock( &s_PingLock );
	int k = SentSlot( sadr, false );
	int r = k >= 0 && s_Sent[k].steam == 2 && s_Sent[k].vac == 2 && s_Sent[k].rules == 2 && !s_Sent[k].nonSteamOk ? 1 : 0;
	pthread_mutex_unlock( &s_PingLock );
	if( r ) s_SteamOnlySeen.AddToTail( CUtlString( sadr ));
	return r;
}

// the connection dialog: is the server being joined VAC secured? (what the server list learned)
int UI_ServerIsVac( const char *sadr )
{
	if( !sadr || !*sadr ) return 0;
	char full[64];
	if( !strchr( sadr, ':' )) { snprintf( full, sizeof( full ), "%s:27015", sadr ); sadr = full; } // "connect 1.2.3.4"
	pthread_mutex_lock( &s_PingLock );
	int k = SentSlot( sadr, false );
	int r = k >= 0 && s_Sent[k].vac == 2;
	pthread_mutex_unlock( &s_PingLock );
	return r;
}

static int ProbeSteam( const char *sadr )
{
	pthread_mutex_lock( &s_PingLock );
	int k = SentSlot( sadr, false );
	int r = k >= 0 ? s_Sent[k].steam : 0;
	pthread_mutex_unlock( &s_PingLock );
	return r;
}

static void ProbeExtra( const char *sadr, int *vac, int *bots )
{
	pthread_mutex_lock( &s_PingLock );
	int k = SentSlot( sadr, false );
	*vac = k >= 0 ? s_Sent[k].vac : 0;
	*bots = k >= 0 ? s_Sent[k].bots : 0;
	pthread_mutex_unlock( &s_PingLock );
}
// letters only, lower case, no colour codes: "(8:57) Name" and "(8:21) Name" read the same
static int NameLetters( char *dst, const char *src, int size )
{
	int n = 0;
	for( ; *src && n + 1 < size; src++ )
	{
		unsigned char ch = *src;
		if( ch == '^' && src[1] >= '0' && src[1] <= '9' ) { src++; continue; }
		if( ch >= 0x80 || isalpha( ch )) dst[n++] = tolower( ch );
	}
	dst[n] = 0;
	return n;
}

// do all these names have a word in common (4+ letters, any case, colour codes and symbols ignored)?
static bool NamesShareWord( const CUtlVector<const char *> &names )
{
	if( names.Count() < 2 ) return true;
	char first[128];
	Q_strncpy( first, names[0], sizeof( first ));
	for( char *c = first; *c; c++ ) *c = ( (unsigned char)*c >= 0x80 || isalnum( (unsigned char)*c )) ? tolower( (unsigned char)*c ) : ' ';
	for( char *w = strtok( first, " " ); w; w = strtok( NULL, " " ))
	{
		if( strlen( w ) < 4 ) continue;
		bool all = true;
		for( int i = 1; i < names.Count() && all; i++ )
		{
			char low[128];
			Q_strncpy( low, names[i], sizeof( low ));
			for( char *c = low; *c; c++ ) *c = tolower( (unsigned char)*c );
			if( !strstr( low, w )) all = false;
		}
		if( all ) return true;
	}
	return false;
}

// fake signs found for one server so far; also asks a second time for the name 2+ s
// after the first answer: proxy farms answer with other servers' names that change
static int ProbeFake( const char *sadr, const char * )
{
	char n1[64], n2[64];
	bool resend = false;
	pthread_mutex_lock( &s_PingLock );
	int k = SentSlot( sadr, false );
	int fake = k >= 0 ? s_Sent[k].fake : 0;
	n1[0] = n2[0] = 0;
	if( k >= 0 )
	{
		Q_strncpy( n1, s_Sent[k].name, sizeof( n1 ));
		Q_strncpy( n2, s_Sent[k].name2, sizeof( n2 ));
		static double budgetTime; static int budget;
		double now = PingClock();
		if( now - budgetTime > 0.25 ) { budgetTime = now; budget = 40; } // ~160 re-asks a second
		if( n1[0] && !s_Sent[k].reprobe && s_Sent[k].t > 0 && now - s_Sent[k].t > 2.0 && budget > 0 )
		{
			s_Sent[k].reprobe = 1;
			budget--;
			resend = true;
		}
	}
	pthread_mutex_unlock( &s_PingLock );
	if( resend ) PingAgain( sadr );
	if( n1[0] && n2[0] )
	{
		char a[64], b[64];
		int la = NameLetters( a, n1, sizeof( a )), lb = NameLetters( b, n2, sizeof( b ));
		int common = 0;
		while( common < la && common < lb && a[common] == b[common] ) common++;
		// a whole other name: not even the first letters agree
		if( la >= 6 && lb >= 6 && common < 6 )
			fake |= FAKE_RENAMED;
	}
	return fake;
}
static void ClearSent( void ) { s_iSentGen++; pthread_mutex_lock( &s_PingLock ); memset( s_Sent, 0, sizeof( s_Sent )); s_iInfoHead = s_iInfoTail = 0; pthread_mutex_unlock( &s_PingLock ); }
static const bool s_bOwnQueries = true;
void UI_AddServerToList( netadr_t adr, const char *info );
// the answers our thread read: into the list, a few hundred a frame at most
static void DrainInfoQueue( void )
{
	static struct { char sadr[48]; char info[640]; } got[256];
	int n = 0;
	pthread_mutex_lock( &s_PingLock );
	while( s_iInfoTail != s_iInfoHead && n < 256 )
	{
		memcpy( &got[n], &s_InfoQ[s_iInfoTail], sizeof( got[0] ));
		s_iInfoTail = ( s_iInfoTail + 1 ) % INFO_QUEUE;
		n++;
	}
	pthread_mutex_unlock( &s_PingLock );
	for( int i = 0; i < n; i++ )
	{
		netadr_t adr;
		if( EngFuncs::textfuncs.pNetAPI->StringToAdr( got[i].sadr, &adr ))
			UI_AddServerToList( adr, got[i].info );
	}
}
#else
static int ProbeFake( const char *, const char * ) { return 0; }
static void PingSend( const char *sadr, bool = false ) { int k = SentSlot( sadr, true ); if( k >= 0 ) { s_Sent[k].t = EngFuncs::DoubleTime(); s_Sent[k].rtt = 0; } }
static const bool s_bOwnQueries = false;
static void DrainInfoQueue( void ) { }
static float PingMeasured( const char * ) { return 0; }
static bool PingCalm( const char * ) { return false; }
static void ProbeExtra( const char *, int *vac, int *bots ) { *vac = 0; *bots = 0; }
static int ProbeSteam( const char * ) { return 0; }
int UI_ServerIsVac( const char * ) { return 0; }
static int ProbeSteamOnly( const char * ) { return 0; }
static void LoadSteamRejects( void ) {}
static void ProbeLang( const char *, char *lang, int, bool *done ) { lang[0] = 0; *done = true; }
static int ProbeDlRuRo( const char * ) { return false; }
static void ProbeRetryMissing( const char *, bool, bool ) { }
static void ProbeAskAgain( const char * ) { }
static double SinceSent( const char *sadr ) { int k = SentSlot( sadr, false ); return k >= 0 && s_Sent[k].t > 0 ? EngFuncs::DoubleTime() - s_Sent[k].t : -1; }
static void ClearSent( void ) { s_iSentGen++; memset( s_Sent, 0, sizeof( s_Sent )); }
#endif
static void MarkSent( const char *sadr, bool own = false ) { PingSend( sadr, own ); }
static double PingFor( netadr_t adr, double refreshTime )
{
	const char *sadr = EngFuncs::NET_AdrToString( adr );
	float r = PingMeasured( sadr );
	if( r > 0 ) return r;
	// not measured yet (our own probe's reply hasn't come): time since THIS server was asked.
	// (Time since the refresh started made servers asked late in a 10-second queue show
	// seconds of "ping", up to 9999.) A real GoldSrc round trip is well under a second, so
	// cap this estimate: a server that hasn't answered our probe within ~1 s hasn't been
	// measured, and showing the growing wait as "ping" read as nonsense like "7432 ms".
	// The real round trip replaces this as soon as the reply arrives.
	double since = SinceSent( sadr );
	if( since >= 0 ) return Q_min( since, 0.999 );
	return Q_min( EngFuncs::DoubleTime() - refreshTime, 0.999 );
}

// ---- Steam master list (IGameServersService/GetServerList), saved by the launcher
// into steam_servers.txt. Spam filters from fakeservers.link that only need addresses
// are applied before querying: 10+ listings on one IP, 50+ in one /24.
static CUtlVector<favlist_entry_t> s_SteamList;
static int s_iSteamHidden;
static CUtlVector<CUtlString> s_CloneSigs; // name+map+slots seen on 3+ addresses
static bool ParseIPv4( const char *p, unsigned int *out, int *len );

static int CmpUInt( const unsigned int *a, const unsigned int *b ) { return *a < *b ? -1 : *a > *b; }
static int CountSorted( const CUtlVector<unsigned int> &v, unsigned int x )
{
	int lo = 0, hi = v.Count();
	while( lo < hi ) { int m = ( lo + hi ) / 2; if( v[m] < x ) lo = m + 1; else hi = m; }
	int n = 0;
	while( lo + n < v.Count() && v[lo + n] == x ) n++;
	return n;
}

// ---- dead servers in an old list. Every download of the ready list or own-key run replaces
// steam_servers.txt, so a fresh list is clean. When every source has been down for days the list
// only ages: steam_servers_seen.txt remembers the last day each server answered us, and the days
// a refresh worked (20+ answers: not a day without internet). Once the list is 3+ days old, a
// server that hasn't answered on 3 such days spread over 14+ days is left out (it comes back as
// soon as a new list has it: the list is never rewritten here)
#define SEEN_FILE "steam_servers_seen.txt"
struct seen_t { unsigned long long key; int day; };
static CUtlVector<seen_t> s_Seen; // sorted by key
static CUtlVector<int> s_SeenDays; // days with a working refresh, oldest first (last 16)
static int s_iSeenAnswers;
static double s_flSeenSave;
static int SeenToday( void ) { return (int)( time( NULL ) / 86400 ); }
static unsigned long long SeenKey( const char *sadr )
{
	unsigned int ip; int l;
	if( !ParseIPv4( sadr, &ip, &l ) || sadr[l] != ':' ) return 0;
	return ( (unsigned long long)ip << 16 ) | ( atoi( sadr + l + 1 ) & 0xffff );
}
static int SeenFind( unsigned long long key )
{
	int lo = 0, hi = s_Seen.Count() - 1;
	while( lo <= hi ) { int m = ( lo + hi ) / 2; if( s_Seen[m].key == key ) return m; if( s_Seen[m].key < key ) lo = m + 1; else hi = m - 1; }
	return -1;
}
static int CmpSeen( const seen_t *a, const seen_t *b ) { return a->key < b->key ? -1 : a->key > b->key; }
static void SeenLoad( void )
{
	s_Seen.RemoveAll(); s_SeenDays.RemoveAll(); s_iSeenAnswers = 0;
	int len = 0;
	char *data = (char *)EngFuncs::COM_LoadFile( SEEN_FILE, &len );
	if( !data ) return;
	for( char *line = data; line < data + len; )
	{
		char *end = line;
		while( end < data + len && *end != '\n' ) end++;
		char buf[96];
		int n = Q_min( (int)( end - line ), (int)sizeof( buf ) - 1 );
		memcpy( buf, line, n ); buf[n] = 0;
		if( !strncmp( buf, "days", 4 ))
			for( char *t = buf + 4; *t; ) { while( *t == ' ' ) t++; if( !*t ) break; s_SeenDays.AddToTail( atoi( t )); while( *t && *t != ' ' ) t++; }
		else
		{
			char *sp = strchr( buf, ' ' );
			unsigned long long k = sp ? ( *sp = 0, SeenKey( buf )) : 0;
			if( k ) { seen_t e; e.key = k; e.day = atoi( sp + 1 ); s_Seen.AddToTail( e ); }
		}
		line = end + 1;
	}
	EngFuncs::COM_FreeFile( data );
	s_Seen.Sort( CmpSeen );
}
// a Steam-list server answered (ping thread, s_PingLock held)
static void SeenAnswer( const char *sadr )
{
	unsigned long long k = SeenKey( sadr );
	int i = k ? SeenFind( k ) : -1;
	if( i < 0 ) return; // not in the list (favourites, history...)
	if( s_Seen[i].day != SeenToday( )) { s_Seen[i].day = SeenToday( ); }
	s_iSeenAnswers++;
}
static void SeenSave( void )
{
	pthread_mutex_lock( &s_PingLock );
	if( s_iSeenAnswers >= 20 )
	{
		int today = SeenToday( );
		if( !s_SeenDays.Count() || s_SeenDays.Tail() != today ) s_SeenDays.AddToTail( today );
		while( s_SeenDays.Count() > 16 ) s_SeenDays.Remove( 0 );
		CUtlString out( "days" );
		FOR_EACH_VEC( s_SeenDays, i ) out.AppendFormat( " %d", s_SeenDays[i] );
		out.Append( "\n" );
		FOR_EACH_VEC( s_Seen, i )
		{
			unsigned long long k = s_Seen[i].key;
			unsigned int ip = (unsigned int)( k >> 16 );
			out.AppendFormat( "%u.%u.%u.%u:%u %d\n", ip >> 24, ( ip >> 16 ) & 255, ( ip >> 8 ) & 255, ip & 255, (unsigned)( k & 0xffff ), s_Seen[i].day );
		}
		EngFuncs::COM_SaveFile( SEEN_FILE, out.String(), out.Length());
	}
	s_iSeenAnswers = 0;
	pthread_mutex_unlock( &s_PingLock );
}
// the list file's age in days (-1: unknown)
static int SteamListAgeDays( void )
{
	const char *base = getenv( "XASH3D_BASEDIR" );
	if( !base ) return -1;
	char path[1024];
	snprintf( path, sizeof( path ), "%s/cstrike/steam_servers.txt", base );
	struct stat st;
	if( stat( path, &st ) != 0 ) return -1;
	return (int)(( time( NULL ) - st.st_mtime ) / 86400 );
}
// in an old list: no answer on 3 working days spread over 14+ days since its last answer
static bool SeenDead( int day, bool stale )
{
	if( !stale || s_SeenDays.Count() < 3 ) return false;
	int ref = day ? day : s_SeenDays[0];
	int after = 0;
	FOR_EACH_VEC( s_SeenDays, i ) if( s_SeenDays[i] > ref || ( !day && s_SeenDays[i] >= ref )) after++;
	return after >= 3 && s_SeenDays.Tail() - ref >= 14;
}

static bool IsBlockedAddr( const char *sadr );
static void LoadSteamList( void )
{
	s_SteamList.RemoveAll();
	s_iSteamHidden = 0;
	int len = 0;
	char *data = (char *)EngFuncs::COM_LoadFile( "steam_servers.txt", &len );
	if( !data ) return;

	CUtlVector<CUtlString> addrs;
	CUtlVector<unsigned int> ips, nets, ipsSorted, netsSorted;
	for( char *line = data; line < data + len; )
	{
		char *end = line;
		while( end < data + len && *end != '\n' && *end != '\r' ) end++;
		char buf[64];
		int n = Q_min( (int)( end - line ), (int)sizeof( buf ) - 1 );
		memcpy( buf, line, n ); buf[n] = 0;
		unsigned int ip; int l;
		if( ParseIPv4( buf, &ip, &l ) && buf[l] == ':' )
		{
			addrs.AddToTail( CUtlString( buf ));
			ips.AddToTail( ip );
			nets.AddToTail( ip >> 8 );
		}
		line = end + 1;
	}
	EngFuncs::COM_FreeFile( data );

	ipsSorted = ips; netsSorted = nets;
	ipsSorted.Sort( CmpUInt );
	netsSorted.Sort( CmpUInt );
	pthread_mutex_lock( &s_PingLock );
	SeenLoad();
	{
		// one row per list address (servers gone from the list are forgotten)
		CUtlVector<seen_t> fresh;
		FOR_EACH_VEC( addrs, i )
		{
			seen_t e; e.key = SeenKey( addrs[i].String()); e.day = 0;
			if( !e.key ) continue;
			int j = SeenFind( e.key );
			if( j >= 0 ) e.day = s_Seen[j].day;
			fresh.AddToTail( e );
		}
		fresh.Sort( CmpSeen );
		s_Seen = fresh;
	}
	const bool stale = SteamListAgeDays() >= 3;
	int dead = 0;
	FOR_EACH_VEC( addrs, i )
	{
		int j = SeenFind( SeenKey( addrs[i].String()));
		if( j >= 0 && SeenDead( s_Seen[j].day, stale )) { ips[i] = 0; dead++; }
	}
	pthread_mutex_unlock( &s_PingLock );
	if( dead ) Con_Printf( "Server list is %d days old (no source answered): %d servers that stopped answering are left out\n", SteamListAgeDays(), dead );
	FOR_EACH_VEC( addrs, i )
	{
		if( !ips[i] ) { s_iSteamHidden++; continue; }
		// (no "10+ on one IP / 50+ in a /24" rule here any more: the list servers do that
		// properly now and keep real hosting companies' servers that answer)
		if( s_FakeIPs.Find( ips[i] ) >= 0 || IsFoundFake( addrs[i].String()) || IsBlockedAddr( addrs[i].String()))
		{
			s_iSteamHidden++;
			continue;
		}
		s_SteamList.AddToTail( favlist_entry_t( addrs[i].String(), "gs", false ));
	}
	Con_DPrintf( "Steam server list: %d servers, %d hidden as spam\n", s_SteamList.Count(), s_iSteamHidden );
}

// Xash3D servers (their own protocol 49): the engine's "xash_serverlist" saves the Xash3D list of
// this game (xash.su) to xash_servers.txt; its "ip" rows join the Internet tab's queue with
// protocol 49 (asked by the engine, with the same blocklist and fake checks). Its "gs" rows are
// GoldSrc servers that Steam's list already has or left out: not used.
static bool s_bXashWaiting; // asked for the list during this refresh, none on disk yet
static double s_flXashFetched, s_flXashPoll;
static int AddXashList( CUtlVector<favlist_entry_t> &out )
{
	int len = 0, added = 0;
	char *data = (char *)EngFuncs::COM_LoadFile( "xash_servers.txt", &len );
	if( !data ) return -1;
	char *p = data;
	while( p && *p )
	{
		char *e = strchr( p, '\n' );
		if( e ) *e = 0;
		char kind[8], sadr[128];
		if( p[0] != '#' && sscanf( p, "%7s %127s", kind, sadr ) == 2 && !stricmp( kind, "ip" ))
		{
			bool have = false;
			FOR_EACH_VEC( out, i ) if( !strcmp( out[i].sadr, sadr )) { have = true; break; }
			if( !have && !IsFoundFake( sadr ) && !IsBlockedAddr( sadr ))
			{
				out.InsertBefore( 0, favlist_entry_t( sadr, "49", false ));
				added++;
			}
		}
		p = e ? e + 1 : NULL;
	}
	EngFuncs::COM_FreeFile( data );
	return added;
}

// joining a server (contacting it, its info and files, the map): the list's own queries wait. The
// list stays open behind the connect window and kept asking thousands of servers, which filled the
// home router while the game was joining: the server answered after 12 s, the first downloads hung
// for 45 s and the server kicked the player for idling on the connect screen
static bool JoinInProgress( void )
{
	const char *s = EngFuncs::GetCvarString( "cl_connect_stage" );
	return s && s[0];
}

static bool s_bSteamActive;
static CUtlVector<favlist_entry_t> s_QueryQueue;
static int s_iQueryPos;
static void PumpQueries( void )
{
	// at most PING_WINDOW questions waiting for an answer (each waits up to PING_WAIT s): the next one
	// goes out when an answer comes in or a wait is over, so it goes as fast as the connection answers
	// and slows down by itself on a slow one, instead of a fixed number a second whatever comes back
	// (a fixed 320/s to thousands of servers can get a player blocked by the internet provider for a
	// while). Never over 320 a second either: faster bursts fill home routers' queues (at 1200/s a
	// 60 ms server measured 500 ms, at 300/s 63 ms).
	#define PING_WINDOW 64 // (about 4 of 5 listed servers answer: a full list in 12-19 s)
	static double budget, last;
	DrainInfoQueue();
	double now = EngFuncs::DoubleTime();
	if( s_flSeenSave && now > s_flSeenSave ) { s_flSeenSave = 0; SeenSave(); }
	if( !s_QueryQueue.Count() || JoinInProgress()) { last = now; budget = 0; return; } // (picks up where it was after the join)
	budget = Q_min( budget + ( now - last ) * 320.0, 32.0 );
	last = now;
	// the questions still out: among the last ones sent (older ones are past their wait)
	int waiting = 0;
	for( int i = Q_max( 0, s_iQueryPos - 400 ); i < s_iQueryPos; i++ )
	{
		const favlist_entry_t &q = s_QueryQueue[i];
		bool gs = !stricmp( q.prot, "gs" ) || !stricmp( q.prot, "goldsrc" );
		if( gs && PingWaiting( q.sadr )) waiting++;
	}
	for( ; budget >= 1.0 && waiting < PING_WINDOW && s_iQueryPos < s_QueryQueue.Count(); budget -= 1.0, s_iQueryPos++, waiting++ )
	{
		const favlist_entry_t &q = s_QueryQueue[s_iQueryPos];
		bool gs = !stricmp( q.prot, "gs" ) || !stricmp( q.prot, "goldsrc" );
		MarkSent( q.sadr, gs && s_bOwnQueries );
		if( !gs || !s_bOwnQueries )
			q.QueryServer(); // Xash servers (and Windows builds): the engine asks and answers
	}
	if( s_iQueryPos && s_iQueryPos >= s_QueryQueue.Count())
	{
		if( s_bSteamActive ) s_flSeenSave = now + 10; // the answers are in by then
		s_QueryQueue.RemoveAll();
		s_iQueryPos = 0;
	}
}

static bool ParseIPv4( const char *p, unsigned int *out, int *len )
{
	unsigned int v = 0;
	const char *start = p;
	for( int part = 0; part < 4; part++ )
	{
		if( *p < '0' || *p > '9' ) return false;
		int n = 0, digits = 0;
		while( *p >= '0' && *p <= '9' && digits < 4 ) { n = n * 10 + ( *p - '0' ); p++; digits++; }
		if( digits > 3 || n > 255 ) return false;
		v = ( v << 8 ) | n;
		if( part < 3 ) { if( *p != '.' ) return false; p++; }
	}
	if(( *p >= '0' && *p <= '9' ) || *p == '.' ) return false;
	*out = v; *len = p - start;
	return true;
}

// blocked_servers.txt entries, for the Blacklist tab. "addr" is "a.b.c.d" (every port on
// that IP) or "a.b.c.d:port" (one server); "note" is the // line just above it.
struct block_t { char addr[32]; char note[96]; };
static CUtlVector<block_t> s_Blocks;
#define BLOCK_FILE "blocked_servers.txt"
static bool ParseIPv4( const char *p, unsigned int *out, int *len );

// "name: word|word + word" lines: hide every server whose name has all the "+" parts in it, each
// part one of its "|" words; any letter case, Latin and Cyrillic (Russian, Ukrainian, Belarusian)
struct namerule_t { char line[192]; char note[96]; };
static CUtlVector<namerule_t> s_NameRules;
// lower case, Latin and Cyrillic, into dst (UTF-8)
static void LowerUtf8( char *dst, const char *src, int size )
{
	int n = 0;
	const unsigned char *p = (const unsigned char *)src;
	while( *p && n + 4 < size )
	{
		unsigned int c = *p, len = 1;
		if( c >= 0xC0 && ( c >> 5 ) == 6 && p[1] ) { c = (( c & 0x1F ) << 6 ) | ( p[1] & 0x3F ); len = 2; }
		else if( c >= 0x80 ) { dst[n++] = *p++; continue; } // other bytes as they are
		if( c >= 'A' && c <= 'Z' ) c += 32;
		else if( c >= 0x410 && c <= 0x42F ) c += 0x20;           // А-Я
		else if( c >= 0x400 && c <= 0x40F ) c += 0x50;           // Ё, Є, І, Ї, Ў...
		else if( c == 0x490 ) c = 0x491;                         // Ґ
		if( c < 0x80 ) dst[n++] = c;
		else { dst[n++] = 0xC0 | ( c >> 6 ); dst[n++] = 0x80 | ( c & 0x3F ); }
		p += len;
	}
	dst[n] = 0;
}
static bool NameRuleMatches( const char *rule, const char *lowName )
{
	char low[192];
	LowerUtf8( low, rule, sizeof( low ));
	bool any = false;
	for( char *part = low; part; )
	{
		char *next = strchr( part, '+' );
		if( next ) *next++ = 0;
		bool found = false, words = false;
		for( char *w = part; w && !found; )
		{
			char *bar = strchr( w, '|' );
			if( bar ) *bar++ = 0;
			while( *w == ' ' ) w++;
			int l = strlen( w );
			while( l > 0 && w[l - 1] == ' ' ) w[--l] = 0;
			if( *w ) { words = true; if( strstr( lowName, w )) found = true; }
			w = bar;
		}
		if( words ) { if( !found ) return false; any = true; }
		part = next;
	}
	return any;
}
static bool IsBlockedName( const char *name )
{
	if( !s_NameRules.Count() || !name || !*name ) return false;
	char low[256];
	LowerUtf8( low, name, sizeof( low ));
	FOR_EACH_VEC( s_NameRules, i )
		if( NameRuleMatches( s_NameRules[i].line + 5, low )) return true;
	return false;
}

static void LoadBlocklist( void )
{
	s_Blocks.RemoveAll();
	s_NameRules.RemoveAll();
	int len = 0;
	char *data = (char *)EngFuncs::COM_LoadFile( BLOCK_FILE, &len );
	if( !data ) return;
	char note[96] = "";
	for( char *line = data; line < data + len; )
	{
		char *end = line;
		while( end < data + len && *end != '\n' ) end++;
		char buf[256];
		int n = Q_min( (int)( end - line ), (int)sizeof( buf ) - 1 );
		memcpy( buf, line, n ); buf[n] = 0;
		char *t = buf;
		while( *t == ' ' || *t == '\t' ) t++;
		int tl = strlen( t );
		while( tl > 0 && ( t[tl - 1] == '\r' || t[tl - 1] == ' ' || t[tl - 1] == '\t' )) t[--tl] = 0;
		unsigned int ip; int l;
		if( !*t ) note[0] = 0; // a blank line ends a note
		else if( t[0] == '/' && t[1] == '/' )
		{
			const char *c = t + 2;
			while( *c == ' ' ) c++;
			Q_strncpy( note, c, sizeof( note ));
		}
		else if( !strncmp( t, "name:", 5 ))
		{
			namerule_t r;
			Q_strncpy( r.line, t, sizeof( r.line ));
			Q_strncpy( r.note, note, sizeof( r.note ));
			s_NameRules.AddToTail( r );
			note[0] = 0;
		}
		else if( ParseIPv4( t, &ip, &l ))
		{
			block_t b;
			int al = l;
			if( t[l] == ':' ) { al++; while( t[al] >= '0' && t[al] <= '9' ) al++; }
			Q_strncpy( b.addr, t, Q_min( (int)sizeof( b.addr ), al + 1 ));
			Q_strncpy( b.note, note, sizeof( b.note ));
			s_Blocks.AddToTail( b );
			note[0] = 0;
		}
		line = end + 1;
	}
	EngFuncs::COM_FreeFile( data );
}
// an exact "ip:port" entry for this server
static bool IsBlockedAddr( const char *sadr )
{
	FOR_EACH_VEC( s_Blocks, i )
		if( strchr( s_Blocks[i].addr, ':' ) && !strcmp( s_Blocks[i].addr, sadr )) return true;
	return false;
}
// append an entry (with a note line) to blocked_servers.txt
static void AddToBlocklist( const char *addr, const char *name )
{
	int len = 0;
	char *data = (char *)EngFuncs::COM_LoadFile( BLOCK_FILE, &len );
	CUtlString out;
	if( data ) { out.SetDirect( data, len ); EngFuncs::COM_FreeFile( data ); }
	else out = "// Servers hidden from the server browser everywhere except your Favorites.\n"
		"// \"a.b.c.d\" hides every port on that IP, \"a.b.c.d:port\" one server. Lines starting with // are notes.\n";
	if( out.Length() && out.String()[out.Length() - 1] != '\n' ) out += "\n";
	time_t now = time( NULL );
	char date[16];
	strftime( date, sizeof( date ), "%d.%m.%Y", localtime( &now ));
	char clean[96];
	Q_strncpy( clean, name && *name ? name : addr, sizeof( clean ));
	for( char *c = clean; *c; c++ ) if( *c == '\n' || *c == '\r' ) *c = ' ';
	char entry[192];
	snprintf( entry, sizeof( entry ), "\n// %s (added %s)\n%s\n", clean, date, addr );
	out += entry;
	EngFuncs::COM_SaveFile( BLOCK_FILE, out.String(), out.Length());
}
// remove an entry and the note line just above it
static void RemoveFromBlocklist( const char *addr )
{
	int len = 0;
	char *data = (char *)EngFuncs::COM_LoadFile( BLOCK_FILE, &len );
	if( !data ) return;
	CUtlVector<CUtlString> lines;
	for( char *line = data; line < data + len; )
	{
		char *end = line;
		while( end < data + len && *end != '\n' ) end++;
		CUtlString l; l.SetDirect( line, end - line );
		lines.AddToTail( l );
		line = end + 1;
	}
	EngFuncs::COM_FreeFile( data );
	FOR_EACH_VEC( lines, i )
	{
		char buf[200];
		Q_strncpy( buf, lines[i].String(), sizeof( buf ));
		char *t = buf; while( *t == ' ' || *t == '\t' ) t++;
		if( !strncmp( addr, "name:", 5 ))
		{
			int tl = strlen( t );
			while( tl > 0 && ( t[tl - 1] == '\r' || t[tl - 1] == ' ' || t[tl - 1] == '\t' )) t[--tl] = 0;
		}
		else
		{
			char *e = t; while( *e && *e != ' ' && *e != '\t' && *e != '\r' && *e != '/' ) e++;
			*e = 0;
		}
		if( strcmp( t, addr )) continue;
		lines.Remove( i );
		if( i > 0 && !strncmp( lines[i - 1].String(), "//", 2 )) { lines.Remove( i - 1 ); i--; }
		if( i > 0 && !lines[i - 1].Length() && ( i >= lines.Count() || !lines[i].Length())) lines.Remove( i - 1 ); // the blank line before it
		break;
	}
	CUtlString out;
	FOR_EACH_VEC( lines, i ) { out += lines[i].String(); if( i < lines.Count() - 1 ) out += "\n"; }
	EngFuncs::COM_SaveFile( BLOCK_FILE, out.String(), out.Length());
}

static void LoadIPsFromFile( const char *file )
{
	int len = 0;
	char *data = (char *)EngFuncs::COM_LoadFile( file, &len );
	if( !data ) return;
	for( int i = 0; i < len; )
	{
		unsigned int ip; int l;
		bool lineStart = i == 0 || data[i - 1] == '\n';
		if( lineStart && data[i] == '/' && i + 1 < len && data[i + 1] == '/' )
		{
			while( i < len && data[i] != '\n' ) i++;
			continue;
		}
		if(( i == 0 || !( data[i - 1] >= '0' && data[i - 1] <= '9' ) && data[i - 1] != '.' ) && ParseIPv4( data + i, &ip, &l ))
		{
			if( s_FakeIPs.Find( ip ) < 0 ) s_FakeIPs.AddToTail( ip );
			i += l;
		}
		else i++;
	}
	EngFuncs::COM_FreeFile( data );
}

// servers caught by the fake checks, remembered for two weeks so they stay hidden
// from the first moment of the next refresh: "address unix-time signs" per line
#define FOUND_FAKES_FILE "fake_servers_found.txt"
#define FOUND_FAKES_DAYS 14
struct found_fake_t { char sadr[48]; long long t; int flags; };
static CUtlVector<found_fake_t> s_FoundFakes;
static bool s_bFoundFakesDirty;
static double s_flFoundFakesSave;

// an entry without a port ("1.2.3.4") hides every server on that address
static bool IsFoundFake( const char *sadr )
{
	const char *colon = strrchr( sadr, ':' );
	int iplen = colon ? (int)( colon - sadr ) : (int)strlen( sadr );
	FOR_EACH_VEC( s_FoundFakes, i )
	{
		const char *f = s_FoundFakes[i].sadr;
		if( !strcmp( f, sadr )) return true;
		if( !strchr( f, ':' ) && (int)strlen( f ) == iplen && !strncmp( f, sadr, iplen )) return true;
	}
	return false;
}

static void RememberFake( const char *sadr, int flags )
{
	FOR_EACH_VEC( s_FoundFakes, i )
	{
		if( !strcmp( s_FoundFakes[i].sadr, sadr ))
		{
			s_FoundFakes[i].t = (long long)time( NULL );
			s_FoundFakes[i].flags |= flags;
			s_bFoundFakesDirty = true;
			return;
		}
	}
	found_fake_t f;
	Q_strncpy( f.sadr, sadr, sizeof( f.sadr ));
	f.t = (long long)time( NULL );
	f.flags = flags;
	s_FoundFakes.AddToTail( f );
	s_bFoundFakesDirty = true;
	Con_DPrintf( "Fake server hidden: %s (signs %d)\n", sadr, flags );

	// two name-switching ports on one address: it's a proxy farm, hide the whole address
	const char *colon = strrchr( sadr, ':' );
	if(( flags & FAKE_RENAMED ) && colon )
	{
		int iplen = colon - sadr, same = 0;
		FOR_EACH_VEC( s_FoundFakes, i )
			if(( s_FoundFakes[i].flags & FAKE_RENAMED ) && !strncmp( s_FoundFakes[i].sadr, sadr, iplen ) && s_FoundFakes[i].sadr[iplen] == ':' ) same++;
		if( same >= 2 )
		{
			found_fake_t ipf;
			Q_strncpy( ipf.sadr, sadr, Q_min( (int)sizeof( ipf.sadr ), iplen + 1 ));
			bool have = false;
			FOR_EACH_VEC( s_FoundFakes, i ) if( !strcmp( s_FoundFakes[i].sadr, ipf.sadr )) have = true;
			if( !have )
			{
				ipf.t = f.t;
				ipf.flags = FAKE_RENAMED;
				s_FoundFakes.AddToTail( ipf );
				Con_DPrintf( "Proxy farm hidden: every server on %s\n", ipf.sadr );
			}
		}
	}
}

static void SaveFoundFakes( bool force )
{
	double now = EngFuncs::DoubleTime();
	if( !s_bFoundFakesDirty || ( !force && now < s_flFoundFakesSave ))
		return;
	s_flFoundFakesSave = now + 5.0;
	s_bFoundFakesDirty = false;
	CUtlString out( "// servers the browser found to be fake (1 = same connection times, 2 = whole-second times,\n"
		"// 4 = switches to other servers' names, 8 = 3+ copies on one IP with the same map and player count;\n"
		"// an address without a port hides all its servers).\n"
		"// Kept for " "14" " days; delete a line to see that server again.\n" );
	FOR_EACH_VEC( s_FoundFakes, i )
	{
		char line[96];
		snprintf( line, sizeof( line ), "%s %lld %d\n", s_FoundFakes[i].sadr, s_FoundFakes[i].t, s_FoundFakes[i].flags );
		out += line;
	}
	EngFuncs::COM_SaveFile( FOUND_FAKES_FILE, out.String(), out.Length());
}

static void LoadFoundFakes( void )
{
	s_FoundFakes.RemoveAll();
	int len = 0;
	char *data = (char *)EngFuncs::COM_LoadFile( FOUND_FAKES_FILE, &len );
	if( !data ) return;
	long long oldest = (long long)time( NULL ) - FOUND_FAKES_DAYS * 86400LL;
	for( char *line = data; line < data + len; )
	{
		char *end = line;
		while( end < data + len && *end != '\n' ) end++;
		char buf[128];
		int n = Q_min( (int)( end - line ), (int)sizeof( buf ) - 1 );
		memcpy( buf, line, n ); buf[n] = 0;
		found_fake_t f;
		if( buf[0] != '/' && sscanf( buf, "%47s %lld %d", f.sadr, &f.t, &f.flags ) == 3 && f.t >= oldest )
			s_FoundFakes.AddToTail( f );
		line = end + 1;
	}
	EngFuncs::COM_FreeFile( data );
}

// "http://dwde.entrysoft.ro:85/..." -> which of .ru / .ro / .by the site name ends in (SITE_*, 0 none)
static int UrlSite( const char *url )
{
	const char *h = strstr( url, "://" );
	h = h ? h + 3 : url;
	int n = (int)strcspn( h, ":/?" );
	while( n > 0 && h[n - 1] == '.' ) n--;
	if( n <= 3 || h[n - 3] != '.' ) return 0;
	h += n - 2;
	return !strncasecmp( h, "ru", 2 ) ? SITE_RU : !strncasecmp( h, "ro", 2 ) ? SITE_RO : !strncasecmp( h, "by", 2 ) ? SITE_BY : 0;
}

// servers joined before whose download site is .ru / .ro (downloadurls.lst, kept by the engine)
static CUtlVector<CUtlString> s_RuRoDl;
static CUtlVector<int> s_RuRoDlSite;
static void LoadRuRoDownloads( void )
{
	s_RuRoDl.RemoveAll();
	s_RuRoDlSite.RemoveAll();
	int len = 0;
	char *data = (char *)EngFuncs::COM_LoadFile( "downloadurls.lst", &len );
	if( !data ) return;
	for( char *line = data; line < data + len; )
	{
		char *end = line;
		while( end < data + len && *end != '\n' ) end++;
		char buf[400];
		int n = Q_min( (int)( end - line ), (int)sizeof( buf ) - 1 );
		memcpy( buf, line, n ); buf[n] = 0;
		char *sp = strchr( buf, ' ' );
		if( sp )
		{
			*sp = 0;
			int site = UrlSite( sp + 1 );
			if( site ) { s_RuRoDl.AddToTail( CUtlString( buf )); s_RuRoDlSite.AddToTail( site ); }
		}
		line = end + 1;
	}
	EngFuncs::COM_FreeFile( data );
}

static int DownloadSite( const char *sadr )
{
	FOR_EACH_VEC( s_RuRoDl, i )
		if( !strcmp( s_RuRoDl[i].String(), sadr )) return s_RuRoDlSite[i];
	return ProbeDlRuRo( sadr );
}

static void LoadFakeServerList( void )
{
	LoadRuRoDownloads();
	s_FakeIPs.RemoveAll();
	LoadBlocklist();
	FOR_EACH_VEC( s_Blocks, i )
	{
		unsigned int ip; int l;
		if( !strchr( s_Blocks[i].addr, ':' ) && ParseIPv4( s_Blocks[i].addr, &ip, &l ) && s_FakeIPs.Find( ip ) < 0 )
			s_FakeIPs.AddToTail( ip );
	}
	LoadFoundFakes();
}

static bool IsFoundFake( const char *sadr );
static bool IsFakeServer( const char *adrString, const char *info )
{
	if( IsFoundFake( adrString ) || IsBlockedAddr( adrString ) || IsBlockedName( Info_ValueForKey( info, "host" )))
		return true;
	unsigned int ip; int l;
	if( ParseIPv4( adrString, &ip, &l ) && s_FakeIPs.Find( ip ) >= 0 ) // "a.b.c.d:port"
		return true;
	// GoldSrc can't have more than 32 slots; more players than slots is a fake counter
	int numcl = atoi( Info_ValueForKey( info, "numcl" ));
	int maxcl = atoi( Info_ValueForKey( info, "maxcl" ));
	if( maxcl > 32 || maxcl < 1 || numcl > maxcl || numcl < 0 )
		return true;

	// name or map made only of control characters / spaces (ValveSoftware/halflife#4038)
	char buf[256];
	SanitizeServerField( buf, Info_ValueForKey( info, "host" ), sizeof( buf ));
	if( !buf[0] ) return true;
	SanitizeServerField( buf, Info_ValueForKey( info, "map" ), sizeof( buf ));
	if( !buf[0] ) return true;
	return false;
}
static char s_szCurrentSadr[64], s_szCurrentProt[8]; // for "Add Current Server"
static bool staticWaitingPassword = false;

void UI_SteamGameInfo_Show( netadr_t adr, const char *name, const char *map, int players, int maxPlayers, int bots, float ping, int vac );
ADD_MENU3( menu_internetgames, CMenuServerBrowser, UI_InternetGames_Menu );
ADD_MENU4( menu_langame, NULL, UI_LanGame_Menu, NULL );

// History like Steam's: newest last in the file, at most 50, each with the time of the last join
void UI_HistoryRecord( const char *sadr, long long when )
{
	if( !menu_internetgames || !sadr[0] || !strncmp( sadr, "loopback", 8 ))
		return;
	CUtlVector<favlist_entry_t> &h = menu_internetgames->historyList;
	if( !menu_internetgames->IsVisible( ))
	{
		h.RemoveAll(); // the file is the truth while the browser is closed
		if( EngFuncs::FileExists( "history_servers.lst", true ))
			menu_internetgames->ParseServerListFromFile( "history_servers.lst", h );
		s_pHistory = &h;
	}
	for( int i = h.Count() - 1; i >= 0; i-- )
		if( !strcmp( h[i].sadr, sadr )) h.Remove( i );
	favlist_entry_t e( sadr, "gs", true );
	e.when = when;
	h.AddToTail( e );
	while( h.Count() > 50 )
		h.Remove( 0 );
	menu_internetgames->SaveServerListToFile( "history_servers.lst", h );
}

// the engine's "cl_joined_server": every join, also from the console or an invite
void UI_HistoryFrame( void )
{
	static char last[160];
	const char *j = EngFuncs::GetCvarString( "cl_joined_server" );
	if( !j || !j[0] || !strcmp( j, last ))
		return;
	Q_strncpy( last, j, sizeof( last ));
	char sadr[128] = ""; long long when = 0;
	if( sscanf( j, "%127s %lld", sadr, &when ) == 2 )
		UI_HistoryRecord( sadr, when );
}

/*
=================
CMenuServerBrowser::Menu
=================
*/
void UI_ServerBrowser_Menu( void )
{
	if ( gMenu.m_gameinfo.gamemode == GAME_SINGLEPLAYER_ONLY )
		return;

	// stop demos to allow network sockets to open
	if ( gpGlobals->demoplayback && EngFuncs::GetCvarFloat( "cl_background" ))
	{
		uiStatic.m_iOldMenuDepth = uiStatic.menu.Count();
		EngFuncs::ClientCmd( false, "stop\n" );
		uiStatic.m_fDemosPlayed = true;
	}

	menu_internetgames->Show();
}

void UI_InternetGames_Menu( void )
{
	menu_internetgames->SetLANOnly( false );

	UI_ServerBrowser_Menu();
}

void UI_LanGame_Menu( void )
{
	menu_internetgames->SetLANOnly( true );

	UI_ServerBrowser_Menu();
}

static void CountryOf( const char *sadr, char out[4] ); // defined below; needs only the IP

server_t::server_t( netadr_t adr, const char *info, bool is_favorite, bool pending_info ) :
	adr( adr ), favorite( is_favorite ), pending_info( pending_info ), vac( 0 ), steam( 0 ), steamOnly( 0 ), fake( 0 ), bots( 0 ),
	prevPing( 0.0f ), pingChangedTime( 0.0f ),
	prevNumcl( 0 ), playersChangedTime( 0.0f ), mapChangedTime( 0.0f )
{
	Q_strncpy( this->info, info, sizeof( this->info ));
	// The country comes from the IP, not from the server's reply, so set it right away: the
	// Country filter and its counts then work the moment a server is listed, not only after it
	// answers (a slow or dropped reply used to leave the server country-less and hidden).
	country[0] = 0;
	// Guard the EngFuncs call: a file-scope server_t (staticServerSelect) is constructed at dylib
	// load time, before the engine fills in EngFuncs, so calling it then would deref a null pointer
	// and crash on launch. Such a static has no real address (NA_UNDEFINED); every runtime server does.
	if( adr.type != NA_UNDEFINED )
		CountryOf( EngFuncs::NET_AdrToString( adr ), country );
}

// strip ASCII control characters and surrounding spaces (ValveSoftware/halflife#4038)
static void SanitizeServerField( char *dst, const char *src, size_t size )
{
	size_t n = 0;
	for( ; *src && n + 1 < size; src++ )
	{
		if(( unsigned char )*src < 0x20 || *src == 0x7F )
			continue;
		if( n == 0 && *src == ' ' )
			continue;
		dst[n++] = *src;
	}
	while( n > 0 && dst[n - 1] == ' ' )
		n--;
	dst[n] = 0;
}

// ---- country of an IPv4 address: cstrike/ip_country.dat, built from DB-IP's free
// "IP to Country Lite" database (https://db-ip.com, CC BY 4.0). Format: "IPCC1\n", a note,
// '\0', uint32 count, then count x (uint32 big-endian range start, 2 letters), sorted.
static byte *s_pCountryData;
static const byte *s_pCountryRows;
static int s_iCountryRows = -1;
static void CountryOf( const char *sadr, char out[4] )
{
	out[0] = 0;
	if( s_iCountryRows < 0 )
	{
		s_iCountryRows = 0;
		int len = 0;
		s_pCountryData = EngFuncs::COM_LoadFile( "ip_country.dat", &len );
		if( s_pCountryData && len > 12 && !memcmp( s_pCountryData, "IPCC1\n", 6 ))
		{
			const byte *z = (const byte *)memchr( s_pCountryData, 0, len );
			if( z && z + 5 <= s_pCountryData + len )
			{
				int count;
				memcpy( &count, z + 1, 4 );
				if( count > 0 && z + 5 + count * 6 <= s_pCountryData + len )
				{
					s_pCountryRows = z + 5;
					s_iCountryRows = count;
				}
			}
		}
	}
	unsigned int ip; int l;
	if( !s_iCountryRows || !ParseIPv4( sadr, &ip, &l ))
		return;
	int lo = 0, hi = s_iCountryRows - 1, found = -1;
	while( lo <= hi )
	{
		int mid = ( lo + hi ) / 2;
		const byte *row = s_pCountryRows + mid * 6;
		unsigned int start = ( row[0] << 24 ) | ( row[1] << 16 ) | ( row[2] << 8 ) | row[3];
		if( start <= ip ) { found = mid; lo = mid + 1; }
		else hi = mid - 1;
	}
	if( found < 0 ) return;
	const byte *row = s_pCountryRows + found * 6;
	if( row[4] == 'Z' && row[5] == 'Z' ) return;
	out[0] = row[4]; out[1] = row[5]; out[2] = 0;
}

void server_t::UpdateData( void )
{
	SanitizeServerField( name, Info_ValueForKey( info, "host" ), sizeof( name ));
	{
		// a name with nothing to see (spaces, colour codes, lone accent marks, zero-width marks): say so
		bool visible = false;
		for( const unsigned char *c = (const unsigned char *)name; *c && !visible; )
		{
			if( *c == '^' && c[1] >= '0' && c[1] <= '9' ) { c += 2; continue; }
			if( *c == ' ' ) { c++; continue; }
			if( *c == 0xCC || ( *c == 0xCD && c[1] < 0xB0 )) { c += 2; continue; }      // U+0300..036F combining marks
			if( *c == 0xE2 && c[1] == 0x80 && ( c[2] >= 0x8B && c[2] <= 0x8F )) { c += 3; continue; } // zero-width
			if( *c == 0xEF && c[1] == 0xBB && c[2] == 0xBF ) { c += 3; continue; }       // BOM
			if( *c == 0xE3 && c[1] == 0x80 && c[2] == 0x80 ) { c += 3; continue; }       // ideographic space
			visible = true;
		}
		if( !visible )
			Q_strncpy( name, "(no name)", sizeof( name ));
	}
	SanitizeServerField( mapname, Info_ValueForKey( info, "map" ), sizeof( mapname ));
	Q_strncpy( ipstr, EngFuncs::NET_AdrToString( adr ), sizeof( ipstr ));
	CountryOf( ipstr, country );
	numcl = atoi( Info_ValueForKey( info, "numcl" ));
	maxcl = atoi( Info_ValueForKey( info, "maxcl" ));
	snprintf( clientsstr, sizeof( clientsstr ), "%d\\%d", numcl, maxcl );
	havePassword = !strcmp( Info_ValueForKey( info, "password" ), "1" );
	isGoldSrc = !strcmp( Info_ValueForKey( info, "gs" ), "1" );
}

void server_t::SetPing( float ping )
{
	ping = bound( 0.0f, ping, MAX_PING );

	this->ping = ping;
	snprintf( pingstr, sizeof( pingstr ), "%.f ms", ping * 1000 );
}

bool CMenuGameListModel::Sort( int column, bool ascend )
{
	netadr_t selAdr;
	bool hadSel = servers.IsValidIndex( anchorSel );
	if( hadSel ) selAdr = servers[anchorSel].adr;
	bool r = SortRows( column, ascend );
	if( hadSel )
		FOR_EACH_VEC( servers, i )
			if( !EngFuncs::NET_CompareAdr( &servers[i].adr, &selAdr )) { anchorSel = i; break; }
	// the selected server stays selected after sorting (and comes into view)
	if( hadSel && parent && parent->gameList.GetCurrentIndex() != anchorSel )
	{
		parent->gameList.SetCurrentIndex( anchorSel );
		anchorTop = parent->gameList.GetTopItem();
	}
	return r;
}

bool CMenuGameListModel::SortRows( int column, bool ascend )
{
	m_iSortingColumn = column;
	if( column == -1 )
		return false; // disabled

	m_bAscend = ascend;
	if( !CurCmp()) return false;
	qsort( servers.Base(), servers.Count(), sizeof( server_t ), CurCmp());
	return true;
}

/*
=================
CMenuServerBrowser::GetGamesList
=================
*/
void CMenuGameListModel::Update( void )
{
	int		i;

	// regenerate table data
	for( i = 0; i < servers.Count(); i++ )
		servers[i].UpdateData();

	if( servers.Count() )
	{
		parent->OnChangeSelectedServer();
		// no re-sort here: it ran after every removed server and made the whole list jump.
		// Rows are sorted as they arrive, and again when a column header is clicked.
	}
}

void CMenuGameListModel::OnActivateEntry( int line )
{
	if( !servers.IsValidIndex( line ))
		return;
	// a double-click joins only the server the first click picked: if another row slid onto that
	// line in between, this click just picks it
	if( haveSelAdr && EngFuncs::NET_CompareAdr( &servers[line].adr, &selAdr ))
	{
		selAdr = servers[line].adr; // picked now: the next double-click joins it
		return;
	}

	CMenuServerBrowser::Connect( servers[line] );
}

void CMenuGameListModel::AddServerToList( netadr_t adr, const char *info, bool is_favorite )
{
	int i;
	int pos = -1;

	{
		server_t sv( adr, info, is_favorite );
		sv.UpdateData();
		int k = -1;
		FOR_EACH_VEC( seen, j )
			if( !EngFuncs::NET_CompareAdr( &seen[j].adr, &adr )) { k = j; break; }
		if( k >= 0 ) seen[k] = sv; else seen.AddToTail( sv );
		lastSeen = EngFuncs::DoubleTime();
		countsDirty = true;
	}

	for( i = 0; i < servers.Count(); i++ )
	{
		if( !EngFuncs::NET_CompareAdr( &servers[i].adr, &adr ))
		{
			pos = i;
			break;
		}
	}

	// update existing entry's ping/info in place; skip filter re-check
	if( pos >= 0 )
	{
		float oldPing = servers[pos].ping;
		int oldNumcl = servers[pos].numcl;
		char oldMap[sizeof( servers[pos].mapname )];
		Q_strncpy( oldMap, servers[pos].mapname, sizeof( oldMap ));
		bool wasPending = servers[pos].pending_info;

		Q_strncpy( servers[pos].info, info, sizeof( servers[pos].info ));
		servers[pos].UpdateData();
		servers[pos].SetPing( PingFor( adr, serversRefreshTime ));
		servers[pos].pending_info = false;

		if( !wasPending )
		{
			float now = EngFuncs::DoubleTime();

			if( fabsf( servers[pos].ping - oldPing ) > 0.005f )
			{
				servers[pos].prevPing = oldPing;
				servers[pos].pingChangedTime = now;
			}
			if( servers[pos].numcl != oldNumcl )
			{
				servers[pos].prevNumcl = oldNumcl;
				servers[pos].playersChangedTime = now;
			}
			if( oldMap[0] && stricmp( servers[pos].mapname, oldMap ) != 0 )
				servers[pos].mapChangedTime = now;
		}

		// a server that filled up, emptied or changed map may not match any more
		if( !PassesFilters( servers[pos] ))
		{
			RemoveRow( pos );
			Update();
		}
		return; // updated in place: the row doesn't move
	}

	server_t server( adr, info, is_favorite );

	server.UpdateData();
	server.SetPing( PingFor( adr, serversRefreshTime ));
	int vac, bots;
	ProbeExtra( EngFuncs::NET_AdrToString( adr ), &vac, &bots );
	if( vac ) { server.vac = vac; server.bots = bots; server.steam = ProbeSteam( EngFuncs::NET_AdrToString( adr )); }
	server.steamOnly = ProbeSteamOnly( EngFuncs::NET_AdrToString( adr ));
	server.fake = ProbeFake( EngFuncs::NET_AdrToString( adr ), server.name );
	if( server.fake & ~FAKE_CLUSTER ) RememberFake( EngFuncs::NET_AdrToString( adr ), server.fake & ~FAKE_CLUSTER ); // (a join bunch: this session only)

	if( !PassesFilters( server ))
		return;

	char lang[12]; bool rulesDone;
	ProbeLang( EngFuncs::NET_AdrToString( adr ), lang, sizeof( lang ), &rulesDone );
	if( !server.favorite && !server.pending_info &&
		(( filterHideBots && !vac && server.numcl > 0 ) || ( s_bWantRules && !rulesDone )))
	{
		for( i = 0; i < held.Count(); i++ )
		{
			if( !EngFuncs::NET_CompareAdr( &held[i].server.adr, &adr ))
			{
				double since = held[i].since;
				held[i].server = server;
				held[i].since = since;
				return;
			}
		}
		held_t h = { server, EngFuncs::DoubleTime(), false };
		held.AddToTail( h );
		return;
	}

	// a newer answer for a server still held back replaces the held copy (it used to be
	// added as well, so the same server showed up two or three times)
	for( i = held.Count() - 1; i >= 0; i-- )
		if( !EngFuncs::NET_CompareAdr( &held[i].server.adr, &adr ))
			held.Remove( i );
	InsertRow( server );
}

// The Country list shows only countries with servers that answered us, with their count:
// "Egypt (3)" (Steam also lists servers that are off or block queries; those never show).
// Rebuilt as answers come in; never while the list is open. The full list (all 257) is
// remembered from the first fill.
void CMenuServerBrowser::UpdateCountryCounts()
{
	static CUtlVector<CUtlString> allNames, allCodes;
	if( !allCodes.Count())
		for( int i = 1; i < filterCountryList.Count(); i++ )
		{
			allNames.AddToTail( CUtlString( filterCountryList.ItemText( i )));
			allCodes.AddToTail( CUtlString( filterCountryList.ItemValue( i )));
		}
	if( !allCodes.Count() || !s_SteamList.Count() || filterCountryList.IsPopupOpen())
		return; // no list yet / the user is choosing: keep what's shown

	CUtlVector<int> counts;
	counts.SetCount( allCodes.Count());
	FOR_EACH_VEC( counts, i ) counts[i] = 0;
	// what you'd see: servers that answered and pass every ticked filter but the country
	FOR_EACH_VEC( gameListModel.seen, k )
	{
		server_t sv = gameListModel.seen[k];
		const char *sadr = EngFuncs::NET_AdrToString( sv.adr );
		int vac, bots;
		ProbeExtra( sadr, &vac, &bots );
		if( vac ) { sv.vac = vac; sv.bots = bots; sv.steam = ProbeSteam( sadr ); }
		if( !sv.fake ) sv.fake = ProbeFake( sadr, sv.name );
		if( !sv.country[0] || !gameListModel.PassesExceptCountry( sv )) continue;
		FOR_EACH_VEC( allCodes, i )
			if( !strcmp( allCodes[i].String(), sv.country )) { counts[i]++; break; }
	}

	static CUtlVector<int> lastCounts;
	bool same = lastCounts.Count() == counts.Count();
	for( int i = 0; same && i < counts.Count(); i++ ) same = lastCounts[i] == counts[i];
	if( same && filterCountryList.Count() > 1 ) return;
	lastCounts = counts;

	char selected[64];
	Q_strncpy( selected, filterCountryList.GetValue(), sizeof( selected ));
	char allText[64];
	Q_strncpy( allText, filterCountryList.ItemText( 0 ), sizeof( allText ));
	filterCountryList.Clear();
	filterCountryList.AddItem( allText, "" );
	FOR_EACH_VEC( allCodes, i )
	{
		bool isSel = selected[0] && !strcmp( selected, allCodes[i].String());
		if( !counts[i] && !isSel ) continue; // keep the chosen one even if it has none right now
		char full[112];
		snprintf( full, sizeof( full ), "%s (%d)", allNames[i].String(), counts[i] );
		filterCountryList.AddItem( full, allCodes[i].String());
	}
	if( !filterCountryList.SelectValue( selected, false ))
		filterCountryList.Select( 0, false );
}

void UI_SteamGameInfo_WaitForSlot( netadr_t adr, const char *name, const char *map, int players, int maxPlayers, int bots, float ping, int vac );
extern bool g_bJoinAnyway; // SteamGameInfo.cpp

void CMenuServerBrowser::Connect( server_t &server )
{
	// full (bots aside): no "server is full" kick, but its Game Info window, joining by itself as
	// soon as someone leaves. Its "Join Game" button still tries at once
	if( server.IsFull() && !g_bJoinAnyway && !staticWaitingPassword )
	{
		UI_SteamGameInfo_WaitForSlot( server.adr, server.name, server.mapname, server.numcl, server.maxcl, server.bots, server.ping, server.vac );
		return;
	}

	// prevent refresh during connect
	menu_internetgames->refreshTime = uiStatic.realTime + 999999;

	// ask user for password
	if( server.havePassword )
	{
		// if dialog window is still open, then user have entered the password
		if( !staticWaitingPassword )
		{
			// save current select
			staticServerSelect = server;
			staticWaitingPassword = true;

			// show password request window
			menu_internetgames->askPassword.SetServerName( server.name );
			menu_internetgames->askPassword.Show();

			return;
		}
	}
	else
	{
		// remove password, as server don't require it
		EngFuncs::CvarSetString( "password", "" );
	}

	staticWaitingPassword = false;

	const char *sadr = EngFuncs::NET_AdrToString( server.adr );
	const char *prot = server.ToProtocol();

	Q_strncpy( s_szCurrentSadr, sadr, sizeof( s_szCurrentSadr ));
	Q_strncpy( s_szCurrentProt, prot, sizeof( s_szCurrentProt ));

	if( menu_internetgames->m_bLanOnly == false )
		UI_HistoryRecord( sadr, (long long)time( NULL )); // tried now: on top (the join itself updates it again)

	extern int g_iJoinVac;
	g_iJoinVac = server.vac == 2;
	EngFuncs::ClientCmdF( false, "connect \"%s\" \"%s\"\n", sadr, prot );

	UI_ConnectionProgress_MenuConnect( "" );
}

/*
=================
CMenuServerBrowser::JoinGame
=================
*/
void CMenuServerBrowser::JoinGame()
{
	if( !gameList.bPicked ) return;
	int i = gameList.GetCurrentIndex();
	if( gameListModel.haveSelAdr )
	{
		// the server the user picked, not whatever row is on that line now; gone from the list = no join
		i = gameListModel.FindAdr( gameListModel.selAdr );
		if( i < 0 ) return;
	}
	gameListModel.OnActivateEntry( i );
}

void CMenuServerBrowser::FavoriteServer()
{
	int i = gameList.GetCurrentIndex();

	if( !gameListModel.servers.IsValidIndex( i ))
		return;

	server_t &serv = gameListModel.servers[i];
	char sadr[64];
	Q_strncpy( sadr, EngFuncs::NET_AdrToString( serv.adr ), sizeof( sadr ));

	serv.favorite = !serv.favorite;

	ToggleFavoriteButton( !serv.favorite );

	if( serv.favorite )
	{
		favlist_entry_t entry( sadr, serv.ToProtocol() );
		favoritesList.AddToTail( entry );
	}
	else
	{
		// every entry of this server: also one saved as a host name or without the port
		// (compared as text before, so those never matched and came back after a restart)
		for( int k = favoritesList.Count() - 1; k >= 0; k-- )
		{
			netadr_t a;
			bool same = !strcmp( favoritesList[k].sadr, sadr );
			if( !same && EngFuncs::textfuncs.pNetAPI->StringToAdr( favoritesList[k].sadr, &a ))
				same = !EngFuncs::NET_CompareAdr( &a, &serv.adr );
			if( same )
				favoritesList.Remove( k );
		}

		// in the Favorites tab the row goes away at once
		if( tabSwitch.GetState() == 2 && !m_bBlacklistTab )
		{
			gameListModel.RemoveRow( i );
			gameList.bPicked = false;
			OnChangeSelectedServer();
		}
	}
	SaveLists(); // kept even if the game is closed without leaving the browser
}

void CMenuServerBrowser::MaybeEnableFavoriteButton( void )
{
	bool is_nat = EngFuncs::GetCvarFloat( "cl_nat" ) > 0;

	favorite->SetGrayed( is_nat );
}

void CMenuServerBrowser::ToggleFavoriteButton( bool en )
{
	if( en )
	{
		favorite->szName = L( "ServerBrowser_AddToFavorites" )[0] != 'S' ? L( "ServerBrowser_AddToFavorites" ) : "Add to favorites";
	}
	else
	{
		favorite->szName = L( "ServerBrowser_RemoveFromFavorites" )[0] != 'S' ? L( "ServerBrowser_RemoveFromFavorites" ) : "Remove from favorites";
	}
}

void CMenuServerBrowser::ClearList()
{
	gameListModel.Flush();
	// old selection points to a different server or past the end of the new list
	gameList.SetCurrentIndex( 0 );
	gameList.bPicked = false;
	joinGame->SetGrayed( true );
	viewGameInfo->SetGrayed( true );
	favorite->SetGrayed( true );
}

void CMenuServerBrowser::ParseServerListFromFile( const char *filename, CUtlVector<favlist_entry_t> &list )
{
	byte *pfile = EngFuncs::COM_LoadFile( filename );
	char *afile = (char *)pfile;

	// one server a line: "address protocol [unix time of the last join]"
	while( afile && *afile )
	{
		char line[256];
		int n = 0;
		while( *afile && *afile != '\n' && *afile != '\r' ) { if( n < (int)sizeof( line ) - 1 ) line[n++] = *afile; afile++; }
		while( *afile == '\n' || *afile == '\r' ) afile++;
		line[n] = 0;

		favlist_entry_t entry( "", "", true );
		long long when = 0;
		if( sscanf( line, "%127s %15s %lld", entry.sadr, entry.prot, &when ) < 2 )
			continue;
		entry.when = when;

		// ignore legacy protocol
		if( !strcmp( entry.prot, "48" ))
			continue;

		list.AddToTail( entry );
	}

	EngFuncs::COM_FreeFile( pfile );
}

void CMenuServerBrowser::SaveServerListToFile( const char *filename, const CUtlVector<favlist_entry_t> &list )
{
	CUtlString s;

	if( list.Count() == 0 )
	{
		EngFuncs::DeleteFile( filename );
		return;
	}

	FOR_EACH_VEC( list, i )
	{
		if( !list[i].favorited )
			continue;

		if( list[i].when > 0 )
			s.AppendFormat( "%s %s %lld\n", list[i].sadr, list[i].prot, list[i].when );
		else
			s.AppendFormat( "%s %s\n", list[i].sadr, list[i].prot );
	}

	EngFuncs::COM_SaveFile( filename, s.Get( ), s.Length( ));
}

void CMenuServerBrowser::QueryServerList( const CUtlVector<favlist_entry_t> &list )
{
	int curTab = tabSwitch.GetState();
	if( curTab < 0 || curTab >= INTERNET_TAB_COUNT )
		return;  // Safety: invalid tab index

	FOR_EACH_VEC( list, i )
	{
		netadr_t adr;

		if( !EngFuncs::textfuncs.pNetAPI->StringToAdr( (char *)list[i].sadr, &adr ))
			continue;

		bool found = false;

		FOR_EACH_VEC( m_InternetServers[curTab], j )
		{
			if( !EngFuncs::NET_CompareAdr( &m_InternetServers[curTab][j].adr, &adr ))
			{
				found = true;
				break;
			}
		}

		// Internet tab (Valve's list): like Steam, only servers that answer are listed.
		// Favorites / History keep a placeholder row so dead entries can still be removed.
		if( !found && curTab != 0 )
		{
			CUtlString fakeInfoString;
			list[i].GenerateDummyInfoString( fakeInfoString );

			server_t serv( adr, fakeInfoString, list[i].favorited, true );
			serv.UpdateData();
			serv.SetPing( 9.999f );

			// store dummy entry into per-tab buffer
			m_InternetServers[curTab].AddToTail( serv );

			// if this tab is currently visible, show the placeholder only when the
			// visible model is empty (avoid flashing many dummy entries on each refresh)
			if( curTab == tabSwitch.GetState() && gameListModel.GetRows() == 0 )
			{
				gameListModel.AddServerToList( adr, fakeInfoString, list[i].favorited );
				OnChangeSelectedServer();
			}
		}

		s_QueryQueue.AddToTail( list[i] );
	}

	UI_MenuResetPing_f();
}

void CMenuServerBrowser::RefreshList()
{
	gameListModel.serversRefreshTime = EngFuncs::DoubleTime();
	if( m_bNoQuery )
		return;

	if( m_bLanOnly )
	{
		m_LanServers.RemoveAll();
		EngFuncs::ClientCmd( false, "localservers\n" );
	}
	else if( uiStatic.realTime > refreshTime2 )
	{
		m_iLastRefreshTab = tabSwitch.GetState();
		if( m_iLastRefreshTab >= 0 && m_iLastRefreshTab < INTERNET_TAB_COUNT )
		{
			m_InternetServers[m_iLastRefreshTab].RemoveAll();
			m_flTabLoaded[m_iLastRefreshTab] = EngFuncs::DoubleTime();
			m_bTabPartial[m_iLastRefreshTab] = false;
		}

		s_QueryQueue.RemoveAll();
		s_iQueryPos = 0;
		s_bSteamActive = false;
		ClearSent();
		m_bRetried = false;
		m_flQueueDone = 0;
		m_flFinalSort = 0;
		if( tabSwitch.GetState() == 0 )
		{
			s_CloneSigs.RemoveAll();
			LoadSteamList();
			UpdateCountryCounts();
		}
		if( tabSwitch.GetState() == 0 )
		{
			// the Xash3D servers too: the saved list now, a fresh one for later (every 10 minutes)
			s_bXashWaiting = AddXashList( s_SteamList ) < 0;
			double now = EngFuncs::DoubleTime();
			if( !s_flXashFetched || now - s_flXashFetched > 600 )
			{
				s_flXashFetched = now;
				EngFuncs::ClientCmd( false, "xash_serverlist\n" );
			}
		}
		if( tabSwitch.GetState() == 0 && s_SteamList.Count())
		{
			QueryServerList( s_SteamList );
			s_bSteamActive = true;
		}
		else if( tabSwitch.GetState() == 2 )
			QueryServerList( favoritesList );
		else if( tabSwitch.GetState() == 3 )
			QueryServerList( historyList );
		else if( tabSwitch.GetState() == 1 )
			AskFriends(); // the servers are queried when Steam's answer is in
		// Internet: Valve's list (steam_servers.txt) and the Xash3D servers (xash_servers.txt)


		refreshTime2 = uiStatic.realTime + (EngFuncs::GetCvarFloat("cl_nat") ? 4000:1000);
		refresh->SetGrayed( true );
		btnQuickRefresh.SetGrayed( true );
		if( uiStatic.realTime + 20000 < refreshTime )
			refreshTime = uiStatic.realTime + 20000;
	}
}

// Replies get lost (home routers, busy servers). After the first pass, ask the servers
// that didn't answer once more, so fewer real servers are missing from the list.
void CMenuServerBrowser::RetryMissing( void )
{
	if( m_flFinalSort && EngFuncs::DoubleTime() > m_flFinalSort )
	{
		// loading is over: measured pings replaced the first rough ones, so put the rows
		// in order once -- but only if the user hasn't started looking through the list
		m_flFinalSort = 0;
		if( !gameListModel.Anchored())
			gameListModel.Sort( gameListModel.SortColumn(), gameListModel.SortAscend());
	}
	// the first Xash3D list arrived while this refresh runs: its servers are asked now
	if( s_bXashWaiting && tabSwitch.GetState() == 0 && EngFuncs::DoubleTime() > s_flXashPoll )
	{
		s_flXashPoll = EngFuncs::DoubleTime() + 1.0;
		CUtlVector<favlist_entry_t> fresh;
		FOR_EACH_VEC( s_SteamList, i ) fresh.AddToTail( s_SteamList[i] );
		int n = AddXashList( fresh );
		if( n >= 0 )
		{
			s_bXashWaiting = false;
			CUtlVector<favlist_entry_t> add;
			for( int i = 0; i < n; i++ ) { s_SteamList.AddToTail( fresh[i] ); add.AddToTail( fresh[i] ); }
			if( add.Count()) { QueryServerList( add ); s_bSteamActive = true; }
		}
	}
	if( m_bRetried || !s_bSteamActive || tabSwitch.GetState() != 0 )
		return;
	if( s_QueryQueue.Count() || JoinInProgress()) { m_flQueueDone = 0; return; }
	double now = EngFuncs::DoubleTime();
	if( !m_flQueueDone ) { m_flQueueDone = now; return; }
	if( now - m_flQueueDone < 3.0 )
		return;
	m_bRetried = true;
	CUtlVector<favlist_entry_t> again;
	FOR_EACH_VEC( s_SteamList, i )
	{
		netadr_t adr;
		if( !EngFuncs::textfuncs.pNetAPI->StringToAdr( (char *)s_SteamList[i].sadr, &adr ))
			continue;
		if( !IsAddressInTab( 0, adr ))
			again.AddToTail( s_SteamList[i] );
	}
	if( again.Count())
		QueryServerList( again );
	m_flFinalSort = now + 6.0;
	Con_DPrintf( "Server browser: asking %d servers again\n", again.Count());
}

// Calm pings: once the queries are out, every server that answered is pinged again, 120 a second
// (rows on screen first), in 3 rounds; the best one counts. The first round trips are taken while
// hundreds of queries a second and their answers fill the line, and they stayed in the list.
void CMenuServerBrowser::PumpPings( void )
{
	static CUtlVector<netadr_t> list;
	static int gen = -1, tab = -1, pos, round;
	static double quiet, roundStart, last, budget;
	static int pingedTop; // the top row when the rounds were made
	double now = EngFuncs::DoubleTime();
	int cur = tabSwitch.GetState();
	if( gen != s_iSentGen || tab != cur )
	{
		gen = s_iSentGen; tab = cur;
		list.RemoveAll();
		pos = round = 0;
		quiet = now;
	}
	// scrolled to other rows (and stayed there a second): their pings rounds start
	static int seenTop = -1;
	static double topSince;
	int topNow = Q_max( gameList.GetTopItem(), 0 );
	if( topNow != seenTop ) { seenTop = topNow; topSince = now; }
	else if( round >= 3 && now - topSince > 1.0 && abs( topNow - pingedTop ) >= gameList.GetNumRows() / 2 )
	{
		list.RemoveAll();
		pos = round = 0;
	}
	if( m_bLanOnly || m_bNoQuery || cur < 0 || cur >= INTERNET_TAB_COUNT || round >= 3 )
		return;
	if( s_QueryQueue.Count() || JoinInProgress()) { quiet = last = now; budget = 0; return; }
	if( now - quiet < 1.5 )
		return; // the last answers are still coming in

	CUtlVector<server_t> &buf = m_InternetServers[cur];
	if( !list.Count())
	{
		if( round && now - roundStart < 2.2 )
			return; // (PingCalm leaves a server alone for 2 s)
		// only the rows on screen (and a few around them): pinging every listed server 3 more times
		// was thousands of extra packets a refresh. Scrolling starts the rounds again for the new rows
		int top = Q_max( gameList.GetTopItem(), 0 ), rows = gameListModel.servers.Count();
		int shown = Q_min( rows - top, gameList.GetNumRows() + 10 );
		pingedTop = top;
		for( int i = 0; i < shown; i++ )
			list.AddToTail( gameListModel.servers[top + i].adr );
		if( !list.Count())
			return;
		pos = 0; roundStart = last = now; budget = 0;
	}
	budget = Q_min( budget + ( now - last ) * 120.0, 8.0 );
	last = now;
	for( ; budget >= 1.0 && pos < list.Count(); pos++ )
		if( PingCalm( EngFuncs::NET_AdrToString( list[pos] ))) budget -= 1.0;
	if( pos < list.Count())
	{
		roundStart = now; // (from the round's last ping)
		return;
	}
	if( now - roundStart < 1.5 )
		return; // this round's last answers

	list.RemoveAll();
	roundStart = now;
	round++;
	if( gameListModel.filterPing < MAX_PING )
		for( int i = 0; i < buf.Count(); i++ )
		{
			float r = PingMeasured( EngFuncs::NET_AdrToString( buf[i].adr ));
			if( r > 0 && r <= gameListModel.filterPing && gameListModel.FindAdr( buf[i].adr ) < 0 )
				gameListModel.AddServerToList( buf[i].adr, buf[i].info, buf[i].favorite );
		}
	gameListModel.UpdateMeasuredPings();
	m_bPingSort = true;
	Con_DPrintf( "Server browser: ping round %d done\n", round );
}

// A ping round changed the numbers: put the rows in order. Not after the user clicked or scrolled
// in the list, and not under a moving pointer: once it has been still for a second (it nearly always
// rests on the list, which then kept the order of the first, wrong pings)
void CMenuServerBrowser::SortNewPings( void )
{
	static int x, y;
	static double since;
	double now = EngFuncs::DoubleTime();
	if( x != uiStatic.cursorX || y != uiStatic.cursorY )
	{
		x = uiStatic.cursorX; y = uiStatic.cursorY;
		since = now;
	}
	if( !m_bPingSort || gameListModel.freezeView || ( gameListModel.hoverFreeze && now - since < 1.0 ))
		return;
	m_bPingSort = false;
	if( !gameList.bPicked )
		gameListModel.anchorSel = -1; // nothing picked: the view stays at its place, not with a row
	gameListModel.Sort( gameListModel.SortColumn(), gameListModel.SortAscend());
}

// Steam's "Refresh all": empty the list and fill it again from scratch, sorted as the
// servers answer. ("Quick refresh" keeps the rows and updates them in place.)
void CMenuServerBrowser::RefreshAll()
{
	if( !m_bNoQuery && uiStatic.realTime <= refreshTime2 )
		return; // a refresh just started
	if( tabSwitch.GetState() == 0 ) // Internet; Favorites/History keep their rows (dead ones too)
	{
		ClearList();
		gameList.SetTopItem( 0 );
	}
	RefreshList();
}

void CMenuServerBrowser::ShowBlacklist( void )
{
	ClearList();
	LoadBlocklist();
	FOR_EACH_VEC( s_Blocks, i )
	{
		const block_t &b = s_Blocks[i];
		bool whole = !strchr( b.addr, ':' );
		char sadr[40];
		snprintf( sadr, sizeof( sadr ), whole ? "%s:27015" : "%s", b.addr );
		netadr_t adr;
		if( !EngFuncs::textfuncs.pNetAPI->StringToAdr( sadr, &adr )) continue;
		char host[160], info[400];
		snprintf( host, sizeof( host ), "%s   %s", b.addr, b.note );
		for( char *c = host; *c; c++ ) if( *c == '\\' ) *c = '/';
		snprintf( info, sizeof( info ), "\\host\\%s\\map\\%s\\numcl\\0\\maxcl\\0\\gamedir\\%s",
			host, whole ? "(every port)" : "(this server)", gMenu.m_gameinfo.gamefolder );
		server_t sv( adr, info, false, true );
		sv.UpdateData();
		sv.SetPing( 0 );
		sv.pingstr[0] = 0;
		sv.clientsstr[0] = 0;
		Q_strncpy( sv.ipstr, b.addr, sizeof( sv.ipstr ));
		gameListModel.servers.AddToTail( sv );
	}
	FOR_EACH_VEC( s_NameRules, i )
	{
		const namerule_t &r = s_NameRules[i];
		netadr_t adr;
		char sadr[32];
		snprintf( sadr, sizeof( sadr ), "0.0.0.%d:0", ( i % 250 ) + 1 ); // (not a server: a row of its own)
		if( !EngFuncs::textfuncs.pNetAPI->StringToAdr( sadr, &adr )) continue;
		char host[300], info[480];
		snprintf( host, sizeof( host ), "%s   %s", r.line, r.note );
		for( char *c = host; *c; c++ ) if( *c == '\\' ) *c = '/';
		snprintf( info, sizeof( info ), "\\host\\%s\\map\\%s\\numcl\\0\\maxcl\\0\\gamedir\\%s",
			host, T( "(every server with this in its name)" ), gMenu.m_gameinfo.gamefolder );
		server_t sv( adr, info, false, true );
		sv.UpdateData();
		sv.SetPing( 0 );
		sv.pingstr[0] = 0;
		sv.clientsstr[0] = 0;
		snprintf( sv.ipstr, sizeof( sv.ipstr ), "name:#%d", i ); // UnblockSelected: which rule
		gameListModel.servers.AddToTail( sv );
	}
	gameListModel.Sort( COLUMN_NAME, true );
	OnChangeSelectedServer();
}

void CMenuServerBrowser::BlockSelected( bool wholeIP )
{
	int i = gameList.GetCurrentIndex();
	if( !gameListModel.servers.IsValidIndex( i )) return;
	server_t sv = gameListModel.servers[i];
	const char *sadr = EngFuncs::NET_AdrToString( sv.adr );
	char addr[40];
	Q_strncpy( addr, sadr, sizeof( addr ));
	if( wholeIP ) { char *c = strchr( addr, ':' ); if( c ) *c = 0; }
	AddToBlocklist( addr, sv.name );
	LoadFakeServerList(); // takes effect at once
	// take it (or every server on that IP) out of the lists right away
	for( int t = 0; t < INTERNET_TAB_COUNT; t++ )
		for( int k = m_InternetServers[t].Count() - 1; k >= 0; k-- )
		{
			const char *o = EngFuncs::NET_AdrToString( m_InternetServers[t][k].adr );
			bool hit = wholeIP ? !strncmp( o, addr, strlen( addr )) && o[strlen( addr )] == ':' : !strcmp( o, addr );
			if( hit && !m_InternetServers[t][k].favorite && t != 2 ) m_InternetServers[t].Remove( k ); // 2 = Favorites
		}
	for( int k = gameListModel.servers.Count() - 1; k >= 0; k-- )
	{
		const char *o = EngFuncs::NET_AdrToString( gameListModel.servers[k].adr );
		bool hit = wholeIP ? !strncmp( o, addr, strlen( addr )) && o[strlen( addr )] == ':' : !strcmp( o, addr );
		if( hit && !gameListModel.servers[k].favorite ) gameListModel.RemoveRow( k );
	}
	gameListModel.Update();
	OnChangeSelectedServer();
}

#if defined( __APPLE__ )
extern "C" void Mac_SetClipboard( const char *text ); // menus/client/MOTDWeb.mm
#endif
// copy text to the system clipboard (the menu API can only read it)
void UI_CopyToClipboard( const char *text )
{
#if defined( __APPLE__ )
	Mac_SetClipboard( text );
#else
	(void)text;
#endif
}

void CMenuServerBrowser::CopyAddress( void )
{
	int i = gameList.GetCurrentIndex();
	if( gameListModel.servers.IsValidIndex( i ))
		UI_CopyToClipboard( EngFuncs::NET_AdrToString( gameListModel.servers[i].adr ));
}

void CMenuServerBrowser::UnblockSelected( void )
{
	if( !m_bBlacklistTab ) return;
	int i = gameList.GetCurrentIndex();
	if( !gameListModel.servers.IsValidIndex( i )) return;
	char addr[200];
	Q_strncpy( addr, gameListModel.servers[i].ipstr, sizeof( addr ));
	int rule;
	if( sscanf( addr, "name:#%d", &rule ) == 1 ) // a name rule: its whole line
	{
		if( !s_NameRules.IsValidIndex( rule )) return;
		Q_strncpy( addr, s_NameRules[rule].line, sizeof( addr ));
	}
	RemoveFromBlocklist( addr );
	LoadFakeServerList();
	ShowBlacklist(); // it shows up in the Internet list again after the next refresh
}

void CMenuServerBrowser::ViewGameInfo()
{
	int idx = gameList.GetCurrentIndex();

	if( idx < 0 || idx >= gameListModel.GetRows( ))
		return;

	// Steam's Game Info window (servers/DialogGameInfo.res) plus the server's rules
	server_t &sv = gameListModel.servers[idx];
	UI_SteamGameInfo_Show( sv.adr, sv.name, sv.mapname, sv.numcl, sv.maxcl, sv.bots, sv.ping, sv.vac );
}

// Join Game from the Game Info window: same path as double-clicking the server
void UI_ServerBrowser_ConnectTo( netadr_t adr )
{
	if( !menu_internetgames )
		return;
	CUtlVector<server_t> &list = menu_internetgames->gameListModel.servers;
	for( int i = 0; i < list.Count(); i++ )
	{
		if( EngFuncs::NET_CompareAdr( &list[i].adr, &adr ))
		{
			CMenuServerBrowser::Connect( list[i] );
			return;
		}
	}
	// not in the list (menu_steamgameinfo <address>, the list refreshed meanwhile): straight there
	EngFuncs::ClientCmdF( false, "connect \"%s\"\n", EngFuncs::NET_AdrToString( adr ));
	UI_ConnectionProgress_MenuConnect( "" );
}

// (CUtlVector's = needs a default constructor, which server_t doesn't have)
template<class T> static void CopyRows( CUtlVector<T> &to, const CUtlVector<T> &from )
{
	to.RemoveAll();
	to.EnsureCapacity( from.Count());
	FOR_EACH_VEC( from, i ) to.AddToTail( from[i] );
}

// the tab on screen: remember where the player was in it, its rows, and whether its list was still
// loading (when leaving the tab or closing the window)
void CMenuServerBrowser::SaveTabView( void )
{
	int oldTab = m_iShownTab;
	if( oldTab < 0 || oldTab >= INTERNET_TAB_COUNT )
		return;
	m_iTabTop[oldTab] = gameList.GetTopItem();
	m_szTabSel[oldTab][0] = 0;
	int cur = gameList.GetCurrentIndex();
	if( gameList.bPicked && gameListModel.servers.IsValidIndex( cur ))
		Q_strncpy( m_szTabSel[oldTab], EngFuncs::NET_AdrToString( gameListModel.servers[cur].adr ), sizeof( m_szTabSel[oldTab] ));
	if( m_iLastRefreshTab == oldTab && s_iQueryPos < s_QueryQueue.Count())
		m_bTabPartial[oldTab] = true;
	CopyRows( m_TabRows[oldTab], gameListModel.servers );
	CopyRows( m_TabSeen[oldTab], gameListModel.seen );
	CopyRows( m_TabMaps[oldTab], gameListModel.filterMaps );
}

void CMenuServerBrowser::OnTabSwitch()
{
	int idx = tabSwitch.GetState();

	// slot 1 is Friends now (it was "NAT"): never turn on the engine's NAT mode from a tab
	// (it greyed "Add to favorites" and slowed refresh after a visit to Friends)
	(void)idx;
	if( EngFuncs::GetCvarFloat( "cl_nat" ) != 0.0f ) EngFuncs::CvarSetValue( "cl_nat", 0.0f );

	SaveTabView();
	ClearList();
	// populate visible model from per-tab buffer so user sees cached results instantly
	int newTab = tabSwitch.GetState();
	if( newTab < 0 || newTab >= INTERNET_TAB_COUNT )
		newTab = 0;  // Safety: default to Direct tab if invalid
	m_iShownTab = newTab;
	// a list that loaded completely in the last 10 minutes is shown as the player left it (order,
	// place in the list, selected server); "Refresh" loads it again
	if( m_TabRows[newTab].Count() && !m_bTabPartial[newTab] && m_flTabLoaded[newTab] > 0 &&
		EngFuncs::DoubleTime() - m_flTabLoaded[newTab] < 600.0 )
	{
		CopyRows( gameListModel.servers, m_TabRows[newTab] );
		CopyRows( gameListModel.seen, m_TabSeen[newTab] );
		CopyRows( gameListModel.filterMaps, m_TabMaps[newTab] );
		gameListModel.countsDirty = true;
		gameListModel.Sort( gameListModel.SortColumn(), gameListModel.SortAscend());
		gameListModel.Update();
		if( m_szTabSel[newTab][0] )
		{
			FOR_EACH_VEC( gameListModel.servers, i )
				if( !strcmp( EngFuncs::NET_AdrToString( gameListModel.servers[i].adr ), m_szTabSel[newTab] ))
				{
					gameList.SetCurrentIndexNoScroll( i );
					gameList.bPicked = true;
					break;
				}
		}
		gameList.SetTopItem( m_iTabTop[newTab] );
		OnChangeSelectedServer();
		return;
	}
	for( int i = 0; i < m_InternetServers[newTab].Count(); ++i )
	{
		// re-add entries via model to apply filters and update UI controls
		gameListModel.AddServerToList( m_InternetServers[newTab][i].adr, m_InternetServers[newTab][i].info, m_InternetServers[newTab][i].favorite );
	}
	RefreshList();
}

void CMenuServerBrowser::OnChangeSelectedServer( void )
{
	int i = gameList.GetCurrentIndex();
	bool selected = gameList.bPicked && gameListModel.servers.IsValidIndex( i );

	// selection can be lost when the list is refreshed
	joinGame->SetGrayed( !selected || m_bBlacklistTab );
	viewGameInfo->SetGrayed( !selected );
	btnUnblock.SetGrayed( !selected );

	if( !selected )
	{
		favorite->SetGrayed( true );
		return;
	}

	MaybeEnableFavoriteButton();

	bool fav = gameListModel.servers[i].favorite;
	ToggleFavoriteButton( !fav );
}

void CMenuServerBrowser::ShowAddServerBox( void )
{
	addServerBox.Show();
}

void CMenuServerBrowser::AddServer( void )
{
	netadr_t adr;

	// what people paste: "connect 1.2.3.4:27015", spaces, a missing port (27015)
	char typed[128];
	{
		const char *t = addressField.GetBuffer();
		while( *t == ' ' || *t == '\t' ) t++;
		if( !strncasecmp( t, "connect", 7 ) && ( t[7] == ' ' || t[7] == '\t' )) { t += 7; while( *t == ' ' || *t == '\t' ) t++; }
		Q_strncpy( typed, t, sizeof( typed ));
		int n = strlen( typed );
		while( n > 0 && ( typed[n - 1] == ' ' || typed[n - 1] == '\t' || typed[n - 1] == ';' )) typed[--n] = 0;
		if( n && !strchr( typed, ':' )) V_strncat( typed, ":27015", sizeof( typed ));
		addressField.SetBuffer( typed );
	}

	if( !typed[0] || !EngFuncs::textfuncs.pNetAPI->StringToAdr( typed, &adr ))
	{
		UI_ShowMessageBox( "That isn't a server address. Type it like 66.189.0.100:27015" );
		return;
	}

	const char *proto = "gs";

	// FIXME: for now we can only show custom servers at favorites tab

	// Check for duplicates in favorites list
	FOR_EACH_VEC( favoritesList, i )
	{
		if( !strcmp( favoritesList[i].sadr, addressField.GetBuffer() ) &&
		    !strcmp( favoritesList[i].prot, proto ))
		{
			UI_ShowMessageBox( L( "Server already in favorites" ));
			return;
		}
	}

	// a favorite like the ones added from the list (was "false": shown, but never saved)
	favlist_entry_t entry( addressField.GetBuffer(), proto, true );
	favoritesList.AddToTail( entry );

	int previousTab = tabSwitch.GetState();
	if( previousTab != 2 )
	{
		tabSwitch.SetState( 2 );
	}

	CUtlString fakeInfoString;
	entry.GenerateDummyInfoString( fakeInfoString );

	server_t serv( adr, fakeInfoString, false, true );
	serv.UpdateData();
	serv.SetPing( MAX_PING );
	m_InternetServers[2].AddToTail( serv );
	if( tabSwitch.GetState() == 2 )
	{
		gameListModel.AddServerToList( adr, fakeInfoString, false );
	}

	entry.QueryServer();
	UI_MenuResetPing_f();
}

/*
=================
UI_Background_Ownerdraw
=================
*/
// "Logged in with Steam as ..." / "Steam login is off..." under the buttons, so a failed Steam
// start or a forgotten non-Steam setting is seen before joining
void CMenuServerBrowser::UpdateSteamStatus( void )
{
	// placed every frame (the window can be resized; at the first frames its size wasn't known yet:
	// the line showed at the top)
	steamStatus.SetRect( 16, m_iH - 24, m_iW - 48, 18 );
	steamStatus.VidInit();
	if( uiStatic.realTime < m_flSteamStatusAt ) return;
	m_flSteamStatusAt = uiStatic.realTime + 2000;
	if( stricmp( EngFuncs::GetCvarString( "cl_ticket_generator" ), "steam" ))
	{
		Q_strncpy( m_szSteamStatus, "Steam login is OFF: servers marked S (Steam only) will refuse you. Turn it on in Options > Extras.", sizeof( m_szSteamStatus ));
		steamStatus.color = 0xFFFFC864;
		return;
	}
	char *f = (char *)EngFuncs::COM_LoadFile( "steam_status.txt" );
	long long t = 0; char st[16] = "", name[96] = "";
	if( f )
	{
		sscanf( f, "%lld %15s %95[^\n]", &t, st, name );
		EngFuncs::COM_FreeFile( f );
	}
	if( !t || (long long)time( NULL ) - t > 30 )
	{
		Q_strncpy( m_szSteamStatus, "The Steam helper isn't answering: you join without Steam. Servers marked S (Steam only) will refuse you.", sizeof( m_szSteamStatus ));
		steamStatus.color = 0xFFFFC864;
	}
	else if( !strcmp( st, "ok" ))
	{
		snprintf( m_szSteamStatus, sizeof( m_szSteamStatus ), "Logged in with Steam%s%s.", name[0] ? " as " : "", name );
		steamStatus.color = 0xFF96D264;
	}
	else
	{
		Q_strncpy( m_szSteamStatus, "Steam isn't running or logged in: you join without it. Servers marked S (Steam only) will refuse you.", sizeof( m_szSteamStatus ));
		steamStatus.color = 0xFFFF7864;
	}
}

void CMenuServerBrowser::Draw( void )
{
	UpdateSteamStatus();
	// "Servers (N)" column header
	if( gameListModel.GetRows())
		snprintf( m_szServersHeader, sizeof( m_szServersHeader ), "%s (%d)", LF( "ServerBrowser_Servers", "Servers" ), gameListModel.GetRows());
	else
		Q_strncpy( m_szServersHeader, LF( "ServerBrowser_Servers", "Servers" ), sizeof( m_szServersHeader ));
	// "Players (13829)": real players (bots left out) on the servers listed right now
	{
		int total = 0;
		FOR_EACH_VEC( gameListModel.servers, i )
			total += Q_max( 0, gameListModel.servers[i].numcl - Q_max( 0, gameListModel.servers[i].bots ));
		if( total > 0 )
			snprintf( m_szPlayersHeader, sizeof( m_szPlayersHeader ), "%s (%d)", LF( "ServerBrowser_Players", "Players" ), total );
		else
			Q_strncpy( m_szPlayersHeader, LF( "ServerBrowser_Players", "Players" ), sizeof( m_szPlayersHeader ));
	}
	// did the user click, scroll or use the keys in the list? then that is the view to keep
	if( gameList.bUserMoved && gameListModel.GetRows() > 0 )
	{
		// (row 0 is "current" before anything is picked: that one must not hold the view)
		gameListModel.anchorSel = gameList.bPicked ? gameList.GetCurrentIndex() : -1;
		gameListModel.anchorTop = gameList.GetTopItem();
		gameListModel.freezeView = gameList.bPicked || gameListModel.anchorTop > 0;
		gameListModel.haveSelAdr = false;
		if( gameListModel.servers.IsValidIndex( gameListModel.anchorSel ))
		{
			gameListModel.selAdr = gameListModel.servers[gameListModel.anchorSel].adr;
			gameListModel.haveSelAdr = true;
		}
	}
	gameList.bUserMoved = false;
	// the mouse over the rows: hold them still (Windows lists don't move under the pointer)
	{
		bool over = gameList.IsVisible() && gameListModel.GetRows() > 0 &&
			UI_CursorInRect( gameList.GetRenderPosition(), gameList.GetRenderSize());
		if( over && !gameListModel.Anchored())
		{
			gameListModel.anchorSel = gameList.bPicked ? gameList.GetCurrentIndex() : -1;
			gameListModel.anchorTop = gameList.GetTopItem();
			gameListModel.hoverFreeze = true;
		}
		else if( !over )
			gameListModel.hoverFreeze = false;
	}
	PumpQueries();
	CheckFriendsFile();
	// Country counts: once the answers have settled (2 s without a new one), not every second
	if( tabSwitch.GetState() == 0 && gameListModel.countsDirty &&
		EngFuncs::DoubleTime() - gameListModel.lastSeen > 2.0 && !filterCountryList.IsPopupOpen())
	{
		gameListModel.countsDirty = false;
		UpdateCountryCounts();
	}
	RetryMissing();
	PumpPings();
	gameListModel.UpdateMeasuredPings();
	SortNewPings();
	SaveFoundFakes( false );
	gameListModel.SortIfDirty();
	// the highlight follows the picked server wherever its row went
	if( gameListModel.haveSelAdr )
	{
		int k = gameListModel.FindAdr( gameListModel.selAdr );
		if( k >= 0 && k != gameList.GetCurrentIndex( ))
			gameList.SetCurrentIndexNoScroll( k );
		if( k < 0 && gameList.bPicked )
		{
			gameList.bPicked = false; // it left the list: no other row shows as picked
			OnChangeSelectedServer();
		}
		gameListModel.anchorSel = k;
	}
	if( gameListModel.Anchored())
	{
		if( gameListModel.anchorSel >= 0 ) gameList.SetCurrentIndexNoScroll( gameListModel.anchorSel );
		gameList.SetTopItem( gameListModel.anchorTop );
	}

	if( m_iSteamTab == 0 )
		gameList.szEmptyText = s_SteamList.Count() ? NULL :
			"Valve's server list isn't available yet (it needs the Steam Web API key on the kit server, or steam_api_key.txt).";
	CSteamFrame::Draw();

	if( uiStatic.realTime > refreshTime )
	{
		RefreshList();
		// thousands of Steam list servers: no automatic re-query, only "Refresh"
		refreshTime = uiStatic.realTime + ( s_bSteamActive ? 3600000 : 20000 );
	}

	if( uiStatic.realTime > refreshTime2 )
	{
		refresh->SetGrayed( false );
		btnQuickRefresh.SetGrayed( false );
	}
}

bool CMenuServerBrowser::KeyUp( int key )
{
	if( ( key == K_MOUSE2 ) && gameList.IsVisible() && UI_CursorInRect( gameList.GetRenderPosition(), gameList.GetRenderSize()) && !g_pSteamPopup )
	{
		// select the row under the cursor first, like VGUI's ListPanel
		gameList.KeyDown( K_MOUSE1 );
		gameList.KeyUp( K_MOUSE1 );
		OpenContextMenu();
		return true;
	}
	if( key == 'i' && !addServerBox.IsVisible() && !askPassword.IsVisible())
	{
		gameList.SetColumnWidth( COLUMN_IP, 300, true );

		gameList.VidInit();
		gameListModel.Update();
	}

	return CSteamFrame::KeyUp( key );
}

/*
=================
CMenuServerBrowser::Init
=================
*/
void CMenuServerBrowser::_Init( void )
{
	szTitle = LF( "ServerBrowser_Servers", "Servers" );
	m_bNoQuery = false;

	// the logic still drives these by pointer
	joinGame = &btnConnect;
	refresh = &btnRefreshAll;
	viewGameInfo = &btnInfo;
	favorite = &btnFavorite;
	addServer = &btnAddServer;
	createGame = &btnCreate;

	// "ui_sb_tab 2": a tab picked from the console (tests, binds)
	EngFuncs::Cmd_AddCommand( "ui_sb_tab", []()
	{
		if( menu_internetgames && menu_internetgames->IsVisible() && EngFuncs::CmdArgc() > 1 )
			menu_internetgames->SelectTab( atoi( EngFuncs::CmdArgv( 1 )));
	});

	// tabs (Servers dialog: equal width tabs)
	steamTabs.bFixedTabWidth = true;
	steamTabs.iTabWidth = 76;
	steamTabs.iTabHeight = 25;

	// Valve's layout: servers/DialogServerBrowser.res + InternetGamesPage(_Filters).res
	{
		CSteamRes dlg;
		dlg.Load( "servers/DialogServerBrowser.res" );
		int tx, ty, tw, th;
		if( !dlg.Rect( "GameTabs", 640, 384, tx, ty, tw, th ))
		{
			tx = 8; ty = 44; tw = 624; th = 306;
		}
		SetDialogSize( Q_max( dlg.Wide( 640 ), tx + tw + tx ), dlg.Tall( 384 ));
		steamTabs.SetRect( tx, ty, tw, th );

		m_resPage.Load( "servers/InternetGamesPage.res" );
		m_resFilters.Load( "servers/InternetGamesPage_Filters.res" );
		int px, py, pw, ph;
		if( !m_resPage.Rect( "InternetGames", tw, th, px, py, pw, ph ))
		{
			px = 0; py = 28; pw = 624; ph = 278;
		}
		m_iPageX = tx + px;
		m_iPageY = ty + py;
		m_iPageW = pw;
		m_iPageH = ph;
	}
	steamTabs.AddPage( LF( "ServerBrowser_InternetTab", "Internet" ), NULL );
	steamTabs.AddPage( LF( "ServerBrowser_FavoritesTab", "Favorites" ), NULL );
	steamTabs.AddPage( LF( "ServerBrowser_HistoryTab", "History" ), NULL );
	steamTabs.AddPage( LF( "ServerBrowser_SpectateTab", "Spectate" ), NULL );
	steamTabs.AddPage( LF( "ServerBrowser_LanTab", "Lan" ), NULL );
	steamTabs.AddPage( LF( "ServerBrowser_FriendsTab", "Friends" ), NULL ); // through the Steam helper
	steamTabs.AddPage( "Blacklist", NULL ); // servers you blocked
	steamTabs.onChanged = VoidCb( &CMenuServerBrowser::OnSteamTab );
	AddItem( steamTabs );

	// server list
	gameList.SetModel( &gameListModel );
	gameList.SetupColumn( COLUMN_PASSWORD, NULL, 17.0f, true );
	gameList.SetupColumn( COLUMN_FAVORITE, NULL, 0.0f, true );
	gameList.SetupColumn( COLUMN_NAME, "", 0.4f );
	gameList.SetupColumn( COLUMN_MAP, "", 96.0f, true );
	gameList.SetupColumn( COLUMN_PLAYERS, "", 57.0f, true );
	gameList.SetupColumn( COLUMN_PING, "", 60.0f, true );
	gameList.SetupColumn( COLUMN_IP, "", 0, true );
	gameList.iDescFirst = COLUMN_PLAYERS; // the first click on Players: the fullest servers on top
	gameList.SetDisplayColumn( 0, COLUMN_PASSWORD, "#lock", 17.0f, true );
	gameList.SetupColumn( COLUMN_BOTS, "", 0, true );
	gameList.SetupColumn( COLUMN_SECURE, "", 0, true );
	gameList.SetDisplayColumn( 1, COLUMN_BOTS, "#bots", 19.0f, true );
	gameList.SetDisplayColumn( 2, COLUMN_SECURE, "#secure", 20.0f, true );
	Q_strncpy( m_szServersHeader, LF( "ServerBrowser_Servers", "Servers" ), sizeof( m_szServersHeader ));
	Q_strncpy( m_szPlayersHeader, LF( "ServerBrowser_Players", "Players" ), sizeof( m_szPlayersHeader ));
	gameList.SetupColumn( COLUMN_STEAMONLY, "", 0, true );
	gameList.SetDisplayColumn( 3, COLUMN_STEAMONLY, "#steam", 20.0f, true );
	gameList.SetDisplayColumn( 4, COLUMN_PLAYERS, m_szPlayersHeader, 100.0f, true ); // wide enough for "Players (13829)", a sort number and arrow
	gameList.SetDisplayColumn( 5, COLUMN_NAME, m_szServersHeader, 1.0f, false );
	gameList.SetupColumn( COLUMN_GAME, "", 0, true );
	gameList.SetDisplayColumn( 6, COLUMN_GAME, LF( "ServerBrowser_Game", "Game" ), 150.0f, true );
	gameList.SetDisplayColumn( 7, COLUMN_MAP, LF( "ServerBrowser_Map", "Map" ), 96.0f, true );
	gameList.SetupColumn( COLUMN_COUNTRY, "", 0, true );
	gameList.SetDisplayColumn( 8, COLUMN_COUNTRY, "Country", 52.0f, true );
	gameList.SetDisplayColumn( 9, COLUMN_PING, LF( "ServerBrowser_Latency", "Latency" ), 68.0f, true );
	gameList.bCleanCells = true;
	gameList.bAllowSorting = true;
	gameList.onChanged = VoidCb( &CMenuServerBrowser::OnChangeSelectedServer );
	AddItem( gameList );

	// bottom row
	PlaceOnPage( btnFilters, "Filter", 16, 316, 108, 24 );
	btnFilters.onReleased = VoidCb( &CMenuServerBrowser::ToggleFilters );
	filterSummary.color = DimText;
	filterSummary.bSmall = true; // the whole filter list, two lines when needed (it ended in "...")
	filterSummary.bWrap = true;
	PlaceOnPage( filterSummary, "FilterString", 127, 316, 78, 24 );
	btnAddServer.szName = LF( "ServerBrowser_AddServer", "Add a server" );
	PlaceOnPage( btnAddServer, "AddServerButton", 352, 316, 98, 24 );
	btnAddCurrent.szName = LF( "ServerBrowser_AddCurrentServer", "Add Current Server" );
	PlaceOnPage( btnAddCurrent, "AddCurrentServerButton", 204, 316, 142, 24 );
	btnAddCurrent.onReleased = VoidCb( &CMenuServerBrowser::AddCurrentServer );
	AddItem( btnAddCurrent );
	btnAddServer.onReleased = VoidCb( &CMenuServerBrowser::ShowAddServerBox );
	btnUnblock.szName = "Remove from blacklist";
	PlaceOnPage( btnUnblock, "AddServerButton", 352, 316, 98, 24 );
	btnUnblock.size.w = Q_max( btnUnblock.size.w, 150 );
	btnUnblock.pos.x = btnAddServer.pos.x + btnAddServer.size.w - btnUnblock.size.w;
	btnUnblock.onReleased = VoidCb( &CMenuServerBrowser::UnblockSelected );
	btnUnblock.SetVisibility( false );
	AddItem( btnUnblock );
	btnQuickRefresh.szName = LF( "ServerBrowser_RefreshQuick", "Quick refresh" );
	PlaceOnPage( btnQuickRefresh, "RefreshQuickButton", 342, 316, 105, 24 );
	btnQuickRefresh.onReleased = VoidCb( &CMenuServerBrowser::RefreshList );
	btnRefreshAll.szName = LF( "ServerBrowser_RefreshAll", "Refresh all" );
	PlaceOnPage( btnRefreshAll, "RefreshButton", 453, 316, 95, 24 );
	btnRefreshAll.onReleased = VoidCb( &CMenuServerBrowser::RefreshAll );
	btnConnect.szName = LF( "ServerBrowser_Connect", "Connect" );
	btnConnect.bDefault = true;
	PlaceOnPage( btnConnect, "ConnectButton", 553, 316, 75, 24 );
	btnConnect.onReleased = VoidCb( &CMenuServerBrowser::JoinPressed );
	btnConnect.SetGrayed( true );
	btnInfo.szName = LF( "ServerBrowser_ServerInfo", "View server info" );
	btnInfo.onReleased = VoidCb( &CMenuServerBrowser::ViewGameInfo );
	btnFavorite.onReleased = VoidCb( &CMenuServerBrowser::FavoriteServer );
	ToggleFavoriteButton( true );
	btnCreate.szName = L( "GameUI_GameMenu_CreateServer" );
	AddItem( btnFilters );
	AddItem( filterSummary );
	m_szSteamStatus[0] = 0;
	steamStatus.szName = m_szSteamStatus;
	steamStatus.bSmall = true;
	steamStatus.color = DimText;
	AddItem( steamStatus );
	AddItem( btnAddServer );
	AddItem( btnQuickRefresh );
	AddItem( btnRefreshAll );
	AddItem( btnConnect );

	// filter panel (shown under the list by "Change filters")
	// Steam's filter panel: Map (text) / Latency / Anti-cheat, then three checkboxes
	lFilterMap.szName = LF( "ServerBrowser_Map", "Map" );
	PlaceOnPage( lFilterMap, "MapFilterLabel", 20, 252, 44, 24, true );
	PlaceOnPage( filterMapText, "MapFilter", 68, 252, 164, 24, true );
	// Valve's Game filter: this browser lists only our game
	lFilterGame.szName = LF( "ServerBrowser_Game", "Game" );
	PlaceOnPage( lFilterGame, "GameFilterLabel", 20, 222, 44, 24, true );
	tFilterGame.szName = gMenu.m_gameinfo.title;
	PlaceOnPage( tFilterGame, "GameFilter", 68, 222, 164, 24, true );
	tFilterGame.SetTextState( 1 );
	PlaceOnPage( filterProtocol, "GameFilterCombo", 68, 222, 164, 24, true );
	filterMapText.iMaxLength = 31;
	filterMapText.bAllowColorstrings = false;
	filterMapText.onChanged = VoidCb( &CMenuServerBrowser::FilterChanged );
	// one more row under Map / Anti-cheat (not in Valve's layout): server name and country
	{
		int rowY = filterMapText.pos.y + ( filterMapText.pos.y - tFilterGame.pos.y );
		lFilterName.szName = "Name";
		lFilterName.SetRect( lFilterMap.pos.x, rowY, lFilterMap.size.w, lFilterMap.size.h );
		filterNameText.SetRect( filterMapText.pos.x, rowY, filterMapText.size.w, filterMapText.size.h );
		filterNameText.iMaxLength = 31;
		filterNameText.bAllowColorstrings = false;
		filterNameText.onChanged = VoidCb( &CMenuServerBrowser::FilterChanged );
		EngFuncs::CvarRegister( "ui_sb_country", "", FCVAR_ARCHIVE ); // remembered (Hide Russian & Romanian is now a checkbox)
		// switch it on once for players who had the old default (empty = all countries)
		EngFuncs::CvarRegister( "ui_sb_country_v2", "0", FCVAR_ARCHIVE );
		if( EngFuncs::GetCvarFloat( "ui_sb_country_v2" ) == 0.0f )
		{
			if( !EngFuncs::GetCvarString( "ui_sb_country" )[0] )
				EngFuncs::CvarSetString( "ui_sb_country", "RURO" );
			EngFuncs::CvarSetValue( "ui_sb_country_v2", 1.0f );
		}
		lFilterCountry.szName = "Country";
		static const struct { const char *name, *code; } countries[] = {
// every country (ISO 3166, names from macOS, 19.11.2026)
	{ "Afghanistan", "AF" },
	{ "Åland Islands", "AX" },
	{ "Albania", "AL" },
	{ "Algeria", "DZ" },
	{ "American Samoa", "AS" },
	{ "Andorra", "AD" },
	{ "Angola", "AO" },
	{ "Anguilla", "AI" },
	{ "Antarctica", "AQ" },
	{ "Antigua & Barbuda", "AG" },
	{ "Argentina", "AR" },
	{ "Armenia", "AM" },
	{ "Aruba", "AW" },
	{ "Ascension Island", "AC" },
	{ "Australia", "AU" },
	{ "Austria", "AT" },
	{ "Azerbaijan", "AZ" },
	{ "Bahamas", "BS" },
	{ "Bahrain", "BH" },
	{ "Bangladesh", "BD" },
	{ "Barbados", "BB" },
	{ "Belarus", "BY" },
	{ "Belgium", "BE" },
	{ "Belize", "BZ" },
	{ "Benin", "BJ" },
	{ "Bermuda", "BM" },
	{ "Bhutan", "BT" },
	{ "Bolivia", "BO" },
	{ "Bosnia & Herzegovina", "BA" },
	{ "Botswana", "BW" },
	{ "Bouvet Island", "BV" },
	{ "Brazil", "BR" },
	{ "British Virgin Islands", "VG" },
	{ "Brunei", "BN" },
	{ "Bulgaria", "BG" },
	{ "Burkina Faso", "BF" },
	{ "Burundi", "BI" },
	{ "Cambodia", "KH" },
	{ "Cameroon", "CM" },
	{ "Canada", "CA" },
	{ "Canary Islands", "IC" },
	{ "Cape Verde", "CV" },
	{ "Caribbean Netherlands", "BQ" },
	{ "Cayman Islands", "KY" },
	{ "Central African Republic", "CF" },
	{ "Ceuta & Melilla", "EA" },
	{ "Chad", "TD" },
	{ "Chagos Archipelago", "IO" },
	{ "Chile", "CL" },
	{ "China mainland", "CN" },
	{ "Christmas Island", "CX" },
	{ "Clipperton Island", "CP" },
	{ "Cocos (Keeling) Islands", "CC" },
	{ "Colombia", "CO" },
	{ "Comoros", "KM" },
	{ "Congo - Brazzaville", "CG" },
	{ "Congo - Kinshasa", "CD" },
	{ "Cook Islands", "CK" },
	{ "Costa Rica", "CR" },
	{ "Côte d'Ivoire", "CI" },
	{ "Croatia", "HR" },
	{ "Cuba", "CU" },
	{ "Curaçao", "CW" },
	{ "Cyprus", "CY" },
	{ "Czechia", "CZ" },
	{ "Denmark", "DK" },
	{ "Diego Garcia", "DG" },
	{ "Djibouti", "DJ" },
	{ "Dominica", "DM" },
	{ "Dominican Republic", "DO" },
	{ "Ecuador", "EC" },
	{ "Egypt", "EG" },
	{ "El Salvador", "SV" },
	{ "Equatorial Guinea", "GQ" },
	{ "Eritrea", "ER" },
	{ "Estonia", "EE" },
	{ "Eswatini", "SZ" },
	{ "Ethiopia", "ET" },
	{ "Falkland Islands", "FK" },
	{ "Faroe Islands", "FO" },
	{ "Fiji", "FJ" },
	{ "Finland", "FI" },
	{ "France", "FR" },
	{ "French Guiana", "GF" },
	{ "French Polynesia", "PF" },
	{ "French Southern Territories", "TF" },
	{ "Gabon", "GA" },
	{ "Gambia", "GM" },
	{ "Georgia", "GE" },
	{ "Germany", "DE" },
	{ "Ghana", "GH" },
	{ "Gibraltar", "GI" },
	{ "Greece", "GR" },
	{ "Greenland", "GL" },
	{ "Grenada", "GD" },
	{ "Guadeloupe", "GP" },
	{ "Guam", "GU" },
	{ "Guatemala", "GT" },
	{ "Guernsey", "GG" },
	{ "Guinea", "GN" },
	{ "Guinea-Bissau", "GW" },
	{ "Guyana", "GY" },
	{ "Haiti", "HT" },
	{ "Heard & McDonald Islands", "HM" },
	{ "Honduras", "HN" },
	{ "Hong Kong", "HK" },
	{ "Hungary", "HU" },
	{ "Iceland", "IS" },
	{ "India", "IN" },
	{ "Indonesia", "ID" },
	{ "Iran", "IR" },
	{ "Iraq", "IQ" },
	{ "Ireland", "IE" },
	{ "Isle of Man", "IM" },
	{ "Israel", "IL" },
	{ "Italy", "IT" },
	{ "Jamaica", "JM" },
	{ "Japan", "JP" },
	{ "Jersey", "JE" },
	{ "Jordan", "JO" },
	{ "Kazakhstan", "KZ" },
	{ "Kenya", "KE" },
	{ "Kiribati", "KI" },
	{ "Kosovo", "XK" },
	{ "Kuwait", "KW" },
	{ "Kyrgyzstan", "KG" },
	{ "Laos", "LA" },
	{ "Latvia", "LV" },
	{ "Lebanon", "LB" },
	{ "Lesotho", "LS" },
	{ "Liberia", "LR" },
	{ "Libya", "LY" },
	{ "Liechtenstein", "LI" },
	{ "Lithuania", "LT" },
	{ "Luxembourg", "LU" },
	{ "Macao", "MO" },
	{ "Madagascar", "MG" },
	{ "Malawi", "MW" },
	{ "Malaysia", "MY" },
	{ "Maldives", "MV" },
	{ "Mali", "ML" },
	{ "Malta", "MT" },
	{ "Marshall Islands", "MH" },
	{ "Martinique", "MQ" },
	{ "Mauritania", "MR" },
	{ "Mauritius", "MU" },
	{ "Mayotte", "YT" },
	{ "Mexico", "MX" },
	{ "Micronesia", "FM" },
	{ "Moldova", "MD" },
	{ "Monaco", "MC" },
	{ "Mongolia", "MN" },
	{ "Montenegro", "ME" },
	{ "Montserrat", "MS" },
	{ "Morocco", "MA" },
	{ "Mozambique", "MZ" },
	{ "Myanmar (Burma)", "MM" },
	{ "Namibia", "NA" },
	{ "Nauru", "NR" },
	{ "Nepal", "NP" },
	{ "Netherlands", "NL" },
	{ "New Caledonia", "NC" },
	{ "New Zealand", "NZ" },
	{ "Nicaragua", "NI" },
	{ "Niger", "NE" },
	{ "Nigeria", "NG" },
	{ "Niue", "NU" },
	{ "Norfolk Island", "NF" },
	{ "North Korea", "KP" },
	{ "North Macedonia", "MK" },
	{ "Northern Mariana Islands", "MP" },
	{ "Norway", "NO" },
	{ "Oman", "OM" },
	{ "Pakistan", "PK" },
	{ "Palau", "PW" },
	{ "Palestinian Territories", "PS" },
	{ "Panama", "PA" },
	{ "Papua New Guinea", "PG" },
	{ "Paraguay", "PY" },
	{ "Peru", "PE" },
	{ "Philippines", "PH" },
	{ "Pitcairn Islands", "PN" },
	{ "Poland", "PL" },
	{ "Portugal", "PT" },
	{ "Puerto Rico", "PR" },
	{ "Qatar", "QA" },
	{ "Réunion", "RE" },
	{ "Romania", "RO" },
	{ "Russia", "RU" },
	{ "Rwanda", "RW" },
	{ "Samoa", "WS" },
	{ "San Marino", "SM" },
	{ "São Tomé & Príncipe", "ST" },
	{ "Sark", "CQ" },
	{ "Saudi Arabia", "SA" },
	{ "Senegal", "SN" },
	{ "Serbia", "RS" },
	{ "Seychelles", "SC" },
	{ "Sierra Leone", "SL" },
	{ "Singapore", "SG" },
	{ "Sint Maarten", "SX" },
	{ "Slovakia", "SK" },
	{ "Slovenia", "SI" },
	{ "So. Georgia & So. Sandwich Isl.", "GS" },
	{ "Solomon Islands", "SB" },
	{ "Somalia", "SO" },
	{ "South Africa", "ZA" },
	{ "South Korea", "KR" },
	{ "South Sudan", "SS" },
	{ "Spain", "ES" },
	{ "Sri Lanka", "LK" },
	{ "St. Barthélemy", "BL" },
	{ "St. Helena", "SH" },
	{ "St. Kitts & Nevis", "KN" },
	{ "St. Lucia", "LC" },
	{ "St. Martin", "MF" },
	{ "St. Pierre & Miquelon", "PM" },
	{ "St. Vincent & Grenadines", "VC" },
	{ "Sudan", "SD" },
	{ "Suriname", "SR" },
	{ "Svalbard & Jan Mayen", "SJ" },
	{ "Sweden", "SE" },
	{ "Switzerland", "CH" },
	{ "Syria", "SY" },
	{ "Taiwan", "TW" },
	{ "Tajikistan", "TJ" },
	{ "Tanzania", "TZ" },
	{ "Thailand", "TH" },
	{ "Timor-Leste", "TL" },
	{ "Togo", "TG" },
	{ "Tokelau", "TK" },
	{ "Tonga", "TO" },
	{ "Trinidad & Tobago", "TT" },
	{ "Tristan da Cunha", "TA" },
	{ "Tunisia", "TN" },
	{ "Türkiye", "TR" },
	{ "Turkmenistan", "TM" },
	{ "Turks & Caicos Islands", "TC" },
	{ "Tuvalu", "TV" },
	{ "U.S. Outlying Islands", "UM" },
	{ "U.S. Virgin Islands", "VI" },
	{ "Uganda", "UG" },
	{ "Ukraine", "UA" },
	{ "United Arab Emirates", "AE" },
	{ "United Kingdom", "GB" },
	{ "United States", "US" },
	{ "Uruguay", "UY" },
	{ "Uzbekistan", "UZ" },
	{ "Vanuatu", "VU" },
	{ "Vatican City", "VA" },
	{ "Venezuela", "VE" },
	{ "Vietnam", "VN" },
	{ "Wallis & Futuna", "WF" },
	{ "Western Sahara", "EH" },
	{ "Yemen", "YE" },
	{ "Zambia", "ZM" },
	{ "Zimbabwe", "ZW" },
		};
		filterCountryList.AddItem( LF( "ServerBrowser_All", "<All>" ), "" );
		for( size_t c = 0; c < V_ARRAYSIZE( countries ); c++ )
			filterCountryList.AddItem( countries[c].name, countries[c].code );
		filterCountryList.iVisibleRows = 14;
		filterCountryList.onChanged = VoidCb( &CMenuServerBrowser::FilterChanged );
	}
	lFilterLatency.szName = LF( "ServerBrowser_Latency", "Latency" );
	PlaceOnPage( lFilterLatency, "PingFilterLabel", 242, 222, 72, 24, true );
	filterPing.AddItem( LF( "ServerBrowser_All", "<All>" ), MAX_PING * 1000.0f );
	filterPing.AddItem( "< 50", 50.0f );
	filterPing.AddItem( "< 100", 100.0f );
	filterPing.AddItem( "< 150", 150.0f );
	filterPing.AddItem( "< 250", 250.0f );
	filterPing.AddItem( "< 350", 350.0f );
	filterPing.AddItem( "< 600", 600.0f );
	filterPing.Select( 0, false );
	PlaceOnPage( filterPing, "PingFilter", 319, 222, 112, 24, true );
	filterPing.onChanged = VoidCb( &CMenuServerBrowser::FilterChanged );
	lFilterSecure.szName = LF( "ServerBrowser_AntiCheat", "Anti-cheat" );
	PlaceOnPage( lFilterSecure, "SecureFilterLabel", 244, 252, 72, 24, true );
	filterSecure.AddItem( LF( "ServerBrowser_All", "<All>" ), 0 );
	filterSecure.AddItem( LF( "ServerBrowser_SecureOnly", "Secure" ), 1 );
	filterSecure.AddItem( LF( "ServerBrowser_InsecureOnly", "Not secure" ), 2 );
	filterSecure.Select( 0, false );
	PlaceOnPage( filterSecure, "SecureFilter", 319, 252, 112, 24, true );
	{
		int rowY = filterNameText.pos.y;
		lFilterCountry.SetRect( lFilterSecure.pos.x, rowY, lFilterSecure.size.w, lFilterSecure.size.h );
		filterCountryList.SetRect( filterSecure.pos.x, rowY, filterSecure.size.w, filterSecure.size.h );
		// "Hide Russian & Romanian" used to be a country choice; now it's its own checkbox
		if( !strcmp( EngFuncs::GetCvarString( "ui_sb_country" ), "-RU -RO -KZ" ) || !strcmp( EngFuncs::GetCvarString( "ui_sb_country" ), "RURO" ))
			EngFuncs::CvarSetString( "ui_sb_country", "" );
		if( !filterCountryList.SelectValue( EngFuncs::GetCvarString( "ui_sb_country" ), false ))
			filterCountryList.Select( 0, false );
		Q_strncpy( gameListModel.filterCountry, filterCountryList.GetValue(), sizeof( gameListModel.filterCountry ));
	}
	filterSecure.onChanged = VoidCb( &CMenuServerBrowser::FilterChanged );
	// Game: all, normal (GoldSrc) servers only, or Xash3D servers only (shown in the Game box)
	{
		static char xash[96];
		snprintf( xash, sizeof( xash ), "%s (Xash)", gMenu.m_gameinfo.title );
		filterProtocol.AddItem( LF( "ServerBrowser_All", "<All>" ), 0 );
		filterProtocol.AddItem( gMenu.m_gameinfo.title, '2' );
		filterProtocol.AddItem( xash, '1' );
		EngFuncs::CvarRegister( "ui_sb_game", "0", FCVAR_ARCHIVE ); // remembered
		filterProtocol.Select( bound( 0, (int)EngFuncs::GetCvarFloat( "ui_sb_game" ), 2 ), false );
		filterProtocol.onChanged = VoidCb( &CMenuServerBrowser::FilterChanged );
	}
	chkNotFull.szName = LF( "ServerBrowser_ServerNotFull", "Server not full" );
	PlaceOnPage( chkNotFull, "ServerFullFilterCheck", 444, 218, 184, 24, true );
	chkNotFull.onChanged = VoidCb( &CMenuServerBrowser::FilterChanged );
	chkNotEmpty.szName = LF( "ServerBrowser_HasUsersPlaying", "Has users playing" );
	PlaceOnPage( chkNotEmpty, "ServerEmptyFilterCheck", 444, 242, 184, 24, true );
	chkNotEmpty.onChanged = VoidCb( &CMenuServerBrowser::FilterChanged );
	chkNoPassword.szName = LF( "ServerBrowser_IsNotPasswordProtected", "Is not password protected" );
	PlaceOnPage( chkNoPassword, "NoPasswordFilterCheck", 444, 266, 184, 24, true );
	chkNoPassword.onChanged = VoidCb( &CMenuServerBrowser::FilterChanged );
	EngFuncs::CvarRegister( "ui_sb_nopassword", "0", FCVAR_ARCHIVE ); // remembered between sessions
	chkNoPassword.bChecked = EngFuncs::GetCvarFloat( "ui_sb_nopassword" ) != 0.0f;
	// our addition in Valve's fourth checkbox slot; on unless the player turns it off (saved)
	EngFuncs::CvarRegister( "ui_sb_hidebots", "1", FCVAR_ARCHIVE );
	chkHideBots.szName = "Hide servers with bots";
	chkHideBots.bChecked = EngFuncs::GetCvarFloat( "ui_sb_hidebots" ) != 0.0f;
	PlaceOnPage( chkHideBots, "ValidSteamAccountFilterCheck", 444, 290, 184, 24, true );
	chkHideBots.onChanged = VoidCb( &CMenuServerBrowser::FilterChanged );
	// under Anti-cheat in the left column; on by default (saved)
	EngFuncs::CvarRegister( "ui_sb_hideruro", "1", FCVAR_ARCHIVE );
	chkHideCountries.szName = "Hide countries";
	// which ones: the player's choice (saved); the ticked ones are at the top of the list
	EngFuncs::CvarRegister( "ui_sb_hidecountries", "RU RO BY", FCVAR_ARCHIVE );
	hideCountryList.bMulti = true;
	hideCountryList.bSearch = filterCountryList.bSearch = true;
	hideCountryList.SetMarks( EngFuncs::GetCvarString( "ui_sb_hidecountries" ));
	if( !hideCountryList.Count())
		for( int pass = 0; pass < 2; pass++ )
			for( int i = 1; i < filterCountryList.Count(); i++ )
				if( hideCountryList.Marked( filterCountryList.ItemValue( i )) == ( pass == 0 ))
					hideCountryList.AddItem( filterCountryList.ItemText( i ), filterCountryList.ItemValue( i ));
	hideCountryList.iVisibleRows = 14;
	hideCountryList.onChanged = VoidCb( &CMenuServerBrowser::FilterChanged );
	chkHideCountries.bChecked = EngFuncs::GetCvarFloat( "ui_sb_hideruro" ) != 0.0f;
	// Valve's own fourth check box: servers logged in to Steam (real Steam players can only be
	// checked by those); off by default (saved)
	EngFuncs::CvarRegister( "ui_sb_steamaccount", "0", FCVAR_ARCHIVE );
	chkSteamAccount.szName = LF( "ServerBrowser_ValidSteamAccount", "Has associated Steam account" );
	chkSteamAccount.bChecked = EngFuncs::GetCvarFloat( "ui_sb_steamaccount" ) != 0.0f;
	chkSteamAccount.onChanged = VoidCb( &CMenuServerBrowser::FilterChanged );
	// two more rows in Valve's check box column: the six share the space of the four
	{
		CSteamCheck *col[] = { &chkNotFull, &chkNotEmpty, &chkNoPassword, &chkSteamAccount, &chkHideBots, &chkHideCountries };
		int top = chkNotFull.pos.y, bottom = chkHideBots.pos.y + chkHideBots.size.h;
		int x = chkNotFull.pos.x, w = chkHideBots.size.w;
		int rowH = ( bottom - top ) / 6;
		for( int i = 0; i < 6; i++ )
			col[i]->SetRect( x, top + i * rowH, w, rowH );
		hideCountryList.SetRect( x + 110, top + 5 * rowH, w - 110, rowH );
	}
	chkHideCountries.onChanged = VoidCb( &CMenuServerBrowser::FilterChanged );
	filterEmpty.AddItem( "", '0' );
	filterEmpty.AddItem( "", 0 );
	filterEmpty.SelectLast( false );
	filterFull.AddItem( "", '0' );
	filterFull.AddItem( "", 0 );
	filterFull.SelectLast( false );
	AddItem( lFilterGame );
	AddItem( tFilterGame );
	AddItem( filterProtocol );
	AddItem( lFilterMap );
	AddItem( filterMapText );
	AddItem( lFilterName );
	AddItem( filterNameText );
	AddItem( lFilterLatency );
	AddItem( filterPing );
	AddItem( lFilterSecure );
	AddItem( filterSecure );
	AddItem( lFilterCountry );
	AddItem( filterCountryList );
	AddItem( chkNoPassword );
	AddItem( chkHideBots );
	AddItem( chkSteamAccount );
	AddItem( chkHideCountries );
	AddItem( hideCountryList );
	AddItem( chkNotFull );
	AddItem( chkNotEmpty );

	// internal tab state for the existing list logic
	tabSwitch.AddSwitch( "Direct" );
	tabSwitch.AddSwitch( "NAT", true );
	tabSwitch.AddSwitch( "Favorites" );
	tabSwitch.AddSwitch( "History" );

	// message boxes
	fakeTipsLink.szName = "How to spot a fake server?";
	fakeTipsLink.onReleased = VoidCb( &CMenuServerBrowser::ShowFakeTips );
	AddItem( fakeTipsLink );
	fakeTipsBox.szTitle = "How to spot a fake server";
	fakeTipsBox.SetDialogSize( 760, 600 ); // grows wider by itself where a language needs it
	static const SteamSection fakeParts[] = { { "Signs to watch for", 1, 5 }, { "Where fakes come from", 6, 7 }, { "What this game checks for you", 8, 14 }, { "How to block them", 15, 15 } };
	fakeTipsBox.SetSections( fakeParts, 4 );
	fakeTipsBox.SetMessage(
		"A fake server is one that lies in the server list: it shows players who aren't really there, copies another server's name, or only exists to send you somewhere else. Fakes make the list look busy and pull you in.\n\n"
		"- A generic name full of flashy symbols, or a mod's name instead of a real server name.\n\n"
		"- The list shows players, but when you join it says the server is full, or sends you to another server.\n\n"
		"- Nobody chats or talks on voice. Chat messages are generic, and nobody answers your questions.\n\n"
		"- Every enemy plays the same way, with the same skill: bots made to look like people.\n\n"
		"- Player names are random or generic, or the same names show up on many servers.\n\n"
		"Fakes are rarely a single server. Usually one owner rents dozens of servers from cheap hosting companies in many countries and runs copies under different names, so you see the same thing wherever you look. The Country column shows where a server is rented, not where its owner lives.\n\n"
		"In this game's own checks (December 2026), most of the fakes it caught were hosted in Turkey, Russia and Ukraine, then the USA, China, the UK, Spain, Poland and Bulgaria. Real servers run in all of these countries too, so the country alone proves nothing. The big hosting countries, like Germany, the Netherlands and France, have fakes too, just fewer of them.\n\n"
		"- Big fake farms, with dozens or hundreds of copies on one address or one block of addresses, are already removed from the server list this game downloads, so they never reach your list. Known fakes and servers that stopped answering are left out too.\n\n"
		"- Players with the very same connection time, or times in whole seconds: made-up players.\n\n"
		"- 10 or more players who all \"joined\" within the same minute and a half: a made-up crowd.\n\n"
		"- 3 or more servers on one address with the same map and the same player count: one server copied under other names.\n\n"
		"- A server that answers with another server's name a few seconds later.\n\n"
		"- More players than slots, or a name made only of blank characters.\n\n"
		"- Servers on the built-in blacklist, including whole spam networks found by a word in their name, and servers that tried to change your keys.\n\n"
		"Servers it catches stay hidden for 14 days. Found another fake? Right-click it in the list and choose \"Add server to blacklist\": it goes to the Blacklist tab, where you can also take it out again." );
	fakeTipsBox.SetButtons( L( "GameUI_OK" ), NULL );
	fakeTipsBox.Link( this );
	msgBox.szTitle = LF( "ServerBrowser_Servers", "Servers" );
	msgBox.SetMessage( L( "Join a network game will exit any current game, OK to exit?" ));
	msgBox.SetButtons( L( "GameUI_OK" ), L( "GameUI_Cancel" ));
	msgBox.onPositive = VoidCb( &CMenuServerBrowser::JoinGame );

	askPassword.szTitle = SteamL( "#ServerBrowser_ServerRequiresPasswordTitle", "Server Requires Password" );
	askPassword.SetButtons( SteamL( "#ServerBrowser_Connect", "Connect" ), SteamL( "#ServerBrowser_Cancel", "Cancel" ));
	askPassword.Init();
	password.bHideInput = true;
	password.bAllowColorstrings = false;
	password.iMaxLength = 16;
	askPassword.PlaceEntry( password );
	askPassword.AddItem( password );
	askPassword.onPositive.pExtra = this;
	SET_EVENT_MULTI( askPassword.onPositive,
	{
		CMenuServerBrowser *parent = (CMenuServerBrowser*)pExtra;
		EngFuncs::CvarSetString( "password", parent->password.GetBuffer() );
		parent->password.Clear();
		CMenuServerBrowser::Connect( staticServerSelect );
	});
	askPassword.onNegative.pExtra = this;
	SET_EVENT_MULTI( askPassword.onNegative,
	{
		CMenuServerBrowser *parent = (CMenuServerBrowser*)pExtra;
		EngFuncs::CvarSetString( "password", "" );
		parent->password.Clear();
		staticWaitingPassword = false;
	});

	addServerBox.szTitle = LF( "ServerBrowser_AddServer", "Add server" );
	addServerBox.SetDialogSize( 380, 200 );
	addServerBox.SetMessage( LF( "ServerBrowser_AddServerText", "Enter the IP address of the server you wish to add." ));
	addServerBox.SetButtons( LF( "ServerBrowser_AddAddressToFavorites", "Add to favorites" ), L( "GameUI_Cancel" ));
	addServerBox.Init();
	// just the address, like Steam (the Xash3D / GoldSource protocol choice meant nothing to players:
	// Counter-Strike servers are all GoldSource)
	addressField.bAllowColorstrings = false;
	addressField.SetRect( 20, 74, 340, 24 );
	addServerExample.szName = "Examples:  66.189.0.100:27015   or   play.myserver.com";
	addServerExample.bSmall = true;
	addServerExample.SetTextState( 1 );
	addServerExample.SetRect( 20, 104, 340, 20 );
	addServerBox.AddItem( addressField );
	addServerBox.AddItem( addServerExample );
	addServerBox.onPositive = VoidCb( &CMenuServerBrowser::AddServer );

	m_bFiltersShown = false;

	// Valve's layout as the base for a bigger window
	m_iBaseW = m_iW; m_iBaseH = m_iH;
	m_iBasePageW = m_iPageW; m_iBasePageH = m_iPageH;
	m_iMinW = m_iW; m_iMinH = m_iH;
	bResizable = true;
	m_Base.RemoveAll();
	for( int i = 0; i < ItemCount(); i++ )
	{
		CMenuBaseItem *it = GetItemByIndex( i );
		if( !it || it->pos.x >= m_iW || it->pos.y >= m_iH ) continue;
		baserect_t b = { it, it->pos, it->size };
		m_Base.AddToTail( b );
	}
	// the size the player gave it last time ("ui_sb_size" = "800 520")
	EngFuncs::CvarRegister( "ui_sb_size", "", FCVAR_ARCHIVE );
	int sw = 0, sh = 0;
	if( sscanf( EngFuncs::GetCvarString( "ui_sb_size" ), "%d %d", &sw, &sh ) == 2 && sw >= m_iMinW && sh >= m_iMinH )
		SetDialogSize( sw, sh );
}

void CMenuServerBrowser::FilterChanged( void )
{
	gameListModel.countsDirty = true; // recount with the new filters
	gameListModel.lastSeen = 0;
	filterFull.Select( chkNotFull.bChecked ? 0 : 1 );
	filterEmpty.Select( chkNotEmpty.bChecked ? 0 : 1 );
	gameListModel.filterPing = filterPing.GetItem() / 1000.0f;
	gameListModel.filterFull = filterFull.GetItem();
	gameListModel.filterEmpty = filterEmpty.GetItem();
	gameListModel.filterProtocol = filterProtocol.GetItem();
	EngFuncs::CvarSetValue( "ui_sb_game", (float)filterProtocol.GetSelected());
	gameListModel.filterSecure = filterSecure.GetItem();
	gameListModel.filterNoPassword = chkNoPassword.bChecked;
	gameListModel.filterHideBots = chkHideBots.bChecked && m_iSteamTab == 0;
	EngFuncs::CvarSetValue( "ui_sb_hidebots", chkHideBots.bChecked ? 1.0f : 0.0f );
	gameListModel.filterSteamAccount = chkSteamAccount.bChecked;
	EngFuncs::CvarSetValue( "ui_sb_steamaccount", chkSteamAccount.bChecked ? 1.0f : 0.0f );
	gameListModel.filterHideCountries = chkHideCountries.bChecked;
	Q_strncpy( gameListModel.hideCountries, hideCountryList.Marks(), sizeof( gameListModel.hideCountries ));
	EngFuncs::CvarSetString( "ui_sb_hidecountries", hideCountryList.Marks());
	EngFuncs::CvarSetValue( "ui_sb_hideruro", chkHideCountries.bChecked ? 1.0f : 0.0f );
	EngFuncs::CvarSetValue( "ui_sb_nopassword", chkNoPassword.bChecked ? 1.0f : 0.0f );
	Q_strncpy( gameListModel.filterMapText, filterMapText.GetBuffer(), sizeof( gameListModel.filterMapText ));
	Q_strncpy( gameListModel.filterNameText, filterNameText.GetBuffer(), sizeof( gameListModel.filterNameText ));
	Q_strncpy( gameListModel.filterCountry, filterCountryList.GetValue(), sizeof( gameListModel.filterCountry ));
	EngFuncs::CvarSetString( "ui_sb_country", filterCountryList.GetValue());
	// written now: the choice is kept even if the game doesn't close normally
	{
		static char saved[816];
		char now[816];
		snprintf( now, sizeof( now ), "%d %d %s", chkHideBots.bChecked, chkHideCountries.bChecked, hideCountryList.Marks());
		if( strcmp( saved, now )) EngFuncs::ClientCmd( false, "host_writeconfig\n" );
		Q_strncpy( saved, now, sizeof( saved ));
	}
	UpdateSummary();
	ApplyFilters();
}

// Steam applies filters to the servers it already has right away (no new refresh)
void CMenuServerBrowser::ApplyFilters( void )
{
	int sel = gameList.GetCurrentIndex();
	netadr_t selAdr;
	bool hadSel = gameList.bPicked && gameListModel.servers.IsValidIndex( sel );
	if( hadSel ) selAdr = gameListModel.servers[sel].adr;

	gameListModel.Flush();
	gameListModel.bulkAdd = true;
	if( m_bLanOnly )
	{
		FOR_EACH_VEC( m_LanServers, i )
			gameListModel.AddServerToList( m_LanServers[i].adr, m_LanServers[i].info, m_LanServers[i].favorite );
	}
	else
	{
		int tab = tabSwitch.GetState();
		if( tab >= 0 && tab < INTERNET_TAB_COUNT )
			FOR_EACH_VEC( m_InternetServers[tab], i )
				gameListModel.AddServerToList( m_InternetServers[tab][i].adr, m_InternetServers[tab][i].info, m_InternetServers[tab][i].favorite );
	}
	gameListModel.bulkAdd = false;
	gameListModel.SortIfDirty();

	int newSel = 0;
	bool found = false;
	if( hadSel )
		FOR_EACH_VEC( gameListModel.servers, i )
			if( !EngFuncs::NET_CompareAdr( &gameListModel.servers[i].adr, &selAdr )) { newSel = i; found = true; break; }
	gameList.SetCurrentIndex( newSel );
	gameList.bPicked = found;
	OnChangeSelectedServer();
}

void CMenuServerBrowser::AddCurrentServer( void )
{
	if( !s_szCurrentSadr[0] ) return;
	FOR_EACH_VEC( favoritesList, i )
	{
		if( !strcmp( favoritesList[i].sadr, s_szCurrentSadr ) && !strcmp( favoritesList[i].prot, s_szCurrentProt ))
			return;
	}
	favoritesList.AddToTail( favlist_entry_t( s_szCurrentSadr, s_szCurrentProt, true ));
	SaveLists();
	OnTabSwitch();
}

void CMenuServerBrowser::UpdateSummary( void )
{
	static char buf[256];
	// Steam shows the game filter first ("Counter-Strike; ...")
	Q_strncpy( buf, gMenu.m_gameinfo.title, sizeof( buf ));
	if( filterProtocol.GetItem() == '1' ) V_strncat( buf, " (Xash)", sizeof( buf ));
	else if( filterProtocol.GetItem() == '2' ) V_strncat( buf, ", no Xash", sizeof( buf ));
	V_strncat( buf, "; ", sizeof( buf ));
	if( chkNotFull.bChecked ) V_strncat( buf, "not full; ", sizeof( buf ));
	if( chkNotEmpty.bChecked ) V_strncat( buf, "not empty; ", sizeof( buf ));
	if( chkNoPassword.bChecked ) V_strncat( buf, "no password; ", sizeof( buf ));
	if( chkSteamAccount.bChecked ) V_strncat( buf, "has Steam account; ", sizeof( buf ));
	if( chkHideBots.bChecked && m_iSteamTab == 0 ) V_strncat( buf, "no bot servers; ", sizeof( buf ));
	if( chkHideCountries.bChecked && hideCountryList.Marks()[0] )
	{
		int n = ( strlen( hideCountryList.Marks()) + 1 ) / 3;
		char t[48];
		if( n > 4 ) snprintf( t, sizeof( t ), "%d countries hidden; ", n );
		else snprintf( t, sizeof( t ), "%s hidden; ", hideCountryList.GetText());
		V_strncat( buf, t, sizeof( buf ));
	}
	if( filterSecure.GetSelected() > 0 ) { V_strncat( buf, filterSecure.GetText(), sizeof( buf )); V_strncat( buf, "; ", sizeof( buf )); }
	if( filterNameText.GetBuffer()[0] ) { V_strncat( buf, "\"", sizeof( buf )); V_strncat( buf, filterNameText.GetBuffer(), sizeof( buf )); V_strncat( buf, "\"; ", sizeof( buf )); }
	if( filterMapText.GetBuffer()[0] ) { V_strncat( buf, filterMapText.GetBuffer(), sizeof( buf )); V_strncat( buf, "; ", sizeof( buf )); }
	if( filterCountryList.GetSelected() > 0 ) { V_strncat( buf, filterCountryList.GetText(), sizeof( buf )); V_strncat( buf, "; ", sizeof( buf )); }
	if( filterPing.GetSelected() > 0 ) { V_strncat( buf, filterPing.GetText(), sizeof( buf )); V_strncat( buf, "; ", sizeof( buf )); }
	int len = strlen( buf );
	if( len >= 2 && buf[len - 2] == ';' ) buf[len - 2] = 0;
	filterSummary.szName = buf;
}

void CMenuServerBrowser::PlaceOnPage( CMenuBaseItem &item, const char *name, int fx, int fy, int fw, int fh, bool filters )
{
	const CSteamRes &res = filters ? m_resFilters : m_resPage;
	int x, y, w, h;
	if( res.Rect( name, m_iPageW, m_iPageH, x, y, w, h ))
	{
		x += m_iPageX;
		y += m_iPageY;
	}
	else
	{
		x = fx; y = fy; w = fw; h = fh;
	}
	// a few check boxes in Valve's file are wider than the window
	int maxW = m_iPageX + m_iPageW - x;
	item.SetRect( x, y, Q_min( w, maxW ), h );
}

void CMenuServerBrowser::ToggleFilters( void )
{
	m_bFiltersShown = !m_bFiltersShown;
	LayoutList();
}

// The check boxes get the width of their longest text (Valve's column cut "Has associated Steam
// account"): the lists next to them move left, and the Map / Name boxes get shorter if there is no gap
void CMenuServerBrowser::FitFilterChecks( void )
{
	CMenuBaseItem *chk[] = { &chkNotFull, &chkNotEmpty, &chkNoPassword, &chkSteamAccount, &chkHideBots, &chkHideCountries };
	CMenuBaseItem *lab[] = { &lFilterLatency, &lFilterSecure, &lFilterCountry };
	CMenuBaseItem *cmb[] = { &filterPing, &filterSecure, &filterCountryList };
	CMenuBaseItem *fld[] = { &tFilterGame, &filterMapText, &filterNameText };
	float unit = SteamUI::S( 1000 ) / 1000.0f; // pixels in one unit of this layout
	int need = 0, labW = 0;
	for( size_t i = 0; i < V_ARRAYSIZE( chk ); i++ )
		need = Q_max( need, (int)( SteamUI::TextWide( SteamUI::Font(), chk[i]->szName ) / unit ) + 32 ); // box, gaps
	for( size_t i = 0; i < V_ARRAYSIZE( lab ); i++ )
		labW = Q_max( labW, (int)( SteamUI::TextWide( SteamUI::Font(), lab[i]->szName ) / unit ) + 8 );
	// "Hide countries" shares its row with its list
	int hideW = (int)( SteamUI::TextWide( SteamUI::Font(), chkHideCountries.szName ) / unit ) + 32;
	need = Q_max( need, hideW + 84 );
	int extra = bound( 0, need - chkNotFull.size.w, 120 );
	for( size_t i = 0; i < V_ARRAYSIZE( chk ); i++ ) { chk[i]->pos.x -= extra; chk[i]->size.w += extra; }
	chkHideCountries.size.w = hideW;
	hideCountryList.pos.x = chkHideCountries.pos.x + hideW;
	hideCountryList.size.w = chkNotFull.size.w - hideW;
	int over = 0;
	for( size_t i = 0; i < V_ARRAYSIZE( cmb ); i++ )
	{
		cmb[i]->pos.x -= extra;
		over = Q_max( over, lab[i]->pos.x + labW - cmb[i]->pos.x );
	}
	for( size_t i = 0; over > 0 && i < V_ARRAYSIZE( lab ); i++ )
	{
		lab[i]->pos.x -= over;
		fld[i]->size.w = Q_max( 60, Q_min( fld[i]->size.w, lab[i]->pos.x - 8 - fld[i]->pos.x ));
	}
	filterProtocol.pos = tFilterGame.pos;
	filterProtocol.size = tFilterGame.size;
}

void CMenuServerBrowser::LayoutList( void )
{
	bool show = m_bFiltersShown && !m_bNoQuery;
	int dw = m_iBaseW ? Q_max( 0, m_iW - m_iBaseW ) : 0, dh = m_iBaseH ? Q_max( 0, m_iH - m_iBaseH ) : 0;
	if( m_iBaseW )
	{
		m_iPageW = m_iBasePageW + dw;
		m_iPageH = m_iBasePageH + dh;
		FOR_EACH_VEC( m_Base, i )
		{
			baserect_t &b = m_Base[i];
			if( b.item == &gameList ) continue; // placed below
			b.item->pos = b.pos;
			b.item->size = b.size;
			if( b.item == &steamTabs ) { b.item->size.w += dw; b.item->size.h += dh; continue; }
			if( b.pos.y > m_iPageY + 8 ) b.item->pos.y += dh;                          // under the list
			if( b.pos.x + b.size.w / 2 > m_iPageX + m_iBasePageW / 2 ) b.item->pos.x += dw; // right-hand side
		}
		FitFilterChecks();
	}
	btnFilters.szName = m_bFiltersShown ? LF( "ServerBrowser_HideFilters", "Hide filters" ) : LF( "ServerBrowser_ChangeFilters", "Change filters" );
	PlaceOnPage( gameList, "gamelist", 8, 80, 624, show ? 134 : 226, show );
	gameList.size.w = Q_min( gameList.size.w + dw, m_iPageX + m_iPageW - gameList.pos.x );
	gameList.size.h += dh;
	gameListModel.filterHideBots = chkHideBots.bChecked && m_iSteamTab == 0;
	gameListModel.filterSteamAccount = chkSteamAccount.bChecked;
	gameListModel.filterNoPassword = chkNoPassword.bChecked; // saved setting applies from the start
	gameListModel.filterHideCountries = chkHideCountries.bChecked;
	Q_strncpy( gameListModel.hideCountries, hideCountryList.Marks(), sizeof( gameListModel.hideCountries ));
	chkHideBots.SetGrayed( m_iSteamTab != 0 ); // only the Internet list
	CMenuBaseItem *f[] = { &chkHideCountries, &hideCountryList, &chkHideBots, &chkSteamAccount, &lFilterGame, &filterProtocol, &lFilterMap, &filterMapText, &lFilterName, &filterNameText, &lFilterCountry, &filterCountryList, &lFilterLatency, &filterPing, &lFilterSecure, &filterSecure, &chkNotFull, &chkNotEmpty, &chkNoPassword };
	for( size_t i = 0; i < V_ARRAYSIZE( f ); i++ )
		f[i]->SetVisibility( show );
	lFilterProto.SetVisibility( false );
	tFilterGame.SetVisibility( false ); // the Game dropdown sits in its place

	bool favTab = m_iSteamTab == 1;
	btnAddServer.SetVisibility( favTab );
	btnAddCurrent.SetVisibility( favTab );
	btnAddCurrent.SetGrayed( !CL_IsActive() || !s_szCurrentSadr[0] );
	btnQuickRefresh.SetVisibility( !favTab && !m_bBlacklistTab );
	btnRefreshAll.SetVisibility( !m_bBlacklistTab );
	btnUnblock.SetVisibility( m_bBlacklistTab );
	btnRefreshAll.szName = favTab ? LF( "ServerBrowser_Refresh", "Refresh" ) : LF( "ServerBrowser_RefreshAll", "Refresh all" );
	filterSummary.SetVisibility( false ); // no filter text next to the button: the filters show in Change filters only
	// the summary may run up to the first button on its right
	{
		CMenuBaseItem &next = favTab ? (CMenuBaseItem &)btnAddCurrent : (CMenuBaseItem &)btnQuickRefresh;
		filterSummary.size.w = Q_max( 40, next.pos.x - filterSummary.pos.x - 6 );
	}
	btnFilters.SetGrayed( m_bNoQuery );
	if( m_iSteamTab == 3 )
		gameList.szEmptyText = "HLTV spectator servers can't be listed in this version.";
	else if( m_iSteamTab == 5 )
		gameList.szEmptyText = m_szFriendsEmpty;
	else
		gameList.szEmptyText = m_bBlacklistTab ? "No blocked servers. Right-click a server in another tab to add it here." : NULL;
	// the title bar, between the title and the close button: after m_Base above, which puts every
	// control back where it started (the button's start is empty: it is placed only here)
	{
		// as wide as its text needs (languages differ), right-aligned before the close button
		int tw = (int)( TextWide( Font(), T( fakeTipsLink.szName )) / Q_max( 0.01f, uiStatic.scaleY )) + 20;
		tw = bound( 120, tw, Q_max( 120, m_iW / 2 ));
		fakeTipsLink.SetRect( m_iW - 32 - tw, 4, tw, 20 );
	}
	CalcItemsPositions();
	{
		ZoomScope zoom( Zoom( )); // the window's zoom, like its other controls (VidInit)
		fakeTipsLink.CalcPosition();
		fakeTipsLink.CalcSizes();
	}
	gameList.VidInit();
}

void CMenuServerBrowser::AskFriends( void )
{
	friendsList.RemoveAll();
	m_InternetServers[1].RemoveAll();
	ClearList();
	Q_strncpy( m_szFriendsEmpty, "Asking Steam which servers your friends are on...", sizeof( m_szFriendsEmpty ));
	m_iFriendsAsked = (long long)time( NULL );
	m_flFriendsAskedAt = EngFuncs::DoubleTime();
	EngFuncs::ClientCmd( true, "steam_friends\n" );
}

void CMenuServerBrowser::CheckFriendsFile( void )
{
	if( !m_iFriendsAsked )
		return;
	double waited = EngFuncs::DoubleTime() - m_flFriendsAskedAt;
	byte *pfile = EngFuncs::COM_LoadFile( "friends_servers.txt" );
	long long t = 0; char status[16] = ""; int online = 0, incs = 0;
	if( pfile && sscanf( (char *)pfile, "# %lld %15s %d %d", &t, status, &online, &incs ) >= 2 && t >= m_iFriendsAsked - 1 )
	{
		m_iFriendsAsked = 0;
		s_FriendServers.RemoveAll();
		friendsList.RemoveAll();
		char *c = strchr( (char *)pfile, '\n' );
		while( c && *++c )
		{
			char *end = strchr( c, '\n' ); if( end ) *end = 0;
			char *tab = strchr( c, '\t' );
			if( tab )
			{
				*tab = 0;
				int k = -1;
				FOR_EACH_VEC( s_FriendServers, i ) if( !strcmp( s_FriendServers[i].sadr, c )) { k = i; break; }
				if( k < 0 )
				{
					friendServer_t fs; Q_strncpy( fs.sadr, c, sizeof( fs.sadr )); fs.names[0] = 0;
					k = s_FriendServers.AddToTail( fs );
					friendsList.AddToTail( favlist_entry_t( c, "gs", true ));
				}
				char *names = s_FriendServers[k].names;
				if( names[0] ) V_strncat( names, ", ", sizeof( s_FriendServers[k].names ));
				V_strncat( names, tab + 1, sizeof( s_FriendServers[k].names ));
			}
			c = end;
		}
		if( strcmp( status, "ok" ))
			Q_strncpy( m_szFriendsEmpty, "Steam isn't running or isn't logged in. Start Steam to see the servers your friends are on.", sizeof( m_szFriendsEmpty ));
		else if( friendsList.Count())
			Q_strncpy( m_szFriendsEmpty, "", sizeof( m_szFriendsEmpty ));
		else if( incs > 0 )
			snprintf( m_szFriendsEmpty, sizeof( m_szFriendsEmpty ), "%d of your friends %s in Counter-Strike, but not on a server right now.", incs, incs == 1 ? "is" : "are" );
		else
			snprintf( m_szFriendsEmpty, sizeof( m_szFriendsEmpty ), T( "None of your Steam friends is playing Counter-Strike on a server right now (%d online)." ), online );
		if( friendsList.Count() && tabSwitch.GetState() == 1 )
			QueryServerList( friendsList );
	}
	else if( waited > 5.0 )
	{
		m_iFriendsAsked = 0;
		Q_strncpy( m_szFriendsEmpty, "The Steam helper didn't answer. Is Steam running? Restart the game if it keeps happening.", sizeof( m_szFriendsEmpty ));
	}
	if( pfile ) EngFuncs::COM_FreeFile( pfile );
}

void CMenuServerBrowser::OnSteamTab( void )
{
	m_iSteamTab = steamTabs.Selected();
	// Friends needs Steam; Spectate (HLTV only) needs the server type the engine doesn't pass on
	m_bBlacklistTab = m_iSteamTab == 6;
	m_bNoQuery = m_bBlacklistTab || m_iSteamTab == 3;
	bool lan = m_iSteamTab == 4;
	bool wasLan = m_bLanOnly;
	m_bLanOnly = lan;
	gameListModel.filterProtocol = filterProtocol.GetItem();

	int state = 0;
	if( m_iSteamTab == 1 ) state = 2;
	else if( m_iSteamTab == 2 ) state = 3;
	else if( m_iSteamTab == 5 ) state = 1; // Friends (the unused "NAT" slot)
	tabSwitch.SetState( state );
	// History: a "Last played" column in place of Country, newest first (the other tabs keep their sort)
	{
		static int savedCol = -2; static bool savedAsc;
		bool hist = m_iSteamTab == 2;
		// (in the Game column's place: it only ever says Counter-Strike)
		if( hist ) gameList.SetDisplayColumn( 6, COLUMN_LASTPLAYED, LF( "ServerBrowser_LastPlayed", "Last played" ), 119.0f, true );
		else if( m_iSteamTab == 5 ) gameList.SetDisplayColumn( 6, COLUMN_FRIENDS, LF( "ServerBrowser_FriendsTab", "Friends" ), 119.0f, true );
		else gameList.SetDisplayColumn( 6, COLUMN_GAME, LF( "ServerBrowser_Game", "Game" ), 150.0f, true );
		if( hist && savedCol == -2 )
		{
			savedCol = gameList.GetSortingColumn(); savedAsc = gameList.IsAscend();
			gameList.SetSecondSort( -1 );
			gameList.SetSortingColumn( COLUMN_LASTPLAYED, false );
		}
		else if( !hist && savedCol != -2 )
		{
			if( gameList.GetSortingColumn() == COLUMN_LASTPLAYED )
				gameList.SetSortingColumn( savedCol, savedAsc );
			savedCol = -2;
		}
	}
	LayoutList();

	// leaving an Internet / Favorites / History / Friends list for LAN, Spectate or Blacklist: keep
	// that list now, and don't let the page shown next be saved as it later (the Blacklist rows
	// showed up under Internet)
	if( lan || m_bNoQuery )
	{
		SaveTabView();
		m_iShownTab = -1;
	}

	if( lan )
	{
		ClearList();
		for( int i = 0; i < m_LanServers.Count(); ++i )
			gameListModel.AddServerToList( m_LanServers[i].adr, m_LanServers[i].info, m_LanServers[i].favorite );
		refreshTime2 = 0;
		RefreshList();
	}
	else if( m_bBlacklistTab )
	{
		ShowBlacklist();
	}
	else if( m_bNoQuery )
	{
		ClearList();
	}
	else
	{
		if( wasLan ) refreshTime2 = 0;
		OnTabSwitch();
	}
}

void CMenuServerBrowser::JoinPressed( void )
{
	// just connect, even from an in-progress game (single- or multiplayer): the engine's
	// connect drops the current game on its own. The old "exit current game, OK?" prompt only
	// got in the way -- a double-click on the row already connected straight through -- and
	// after cancelling it the button needed a second press to take.
	JoinGame();
}

void CMenuServerBrowser::OpenContextMenu( void )
{
	int i = gameList.GetCurrentIndex();
	bool selected = gameList.bPicked && gameListModel.servers.IsValidIndex( i );
	if( !selected ) return;
	OnChangeSelectedServer(); // the right-clicked row: Add / Remove favorites enabled and named for it
	contextMenu.Reset();
	contextMenu.SetOwner( &gameList );
	if( m_bBlacklistTab )
	{
		contextMenu.Add( "Remove from blacklist", VoidCb( &CMenuServerBrowser::UnblockSelected ));
		contextMenu.Open( uiStatic.cursorX, uiStatic.cursorY );
		return;
	}
	contextMenu.Add( LF( "ServerBrowser_ConnectToServer", "Connect to server" ), VoidCb( &CMenuServerBrowser::JoinPressed ));
	contextMenu.Add( LF( "ServerBrowser_ViewServerInfo", "View server info" ), VoidCb( &CMenuServerBrowser::ViewGameInfo ));
	contextMenu.Add( LF( "ServerBrowser_RefreshServer", "Refresh server" ), VoidCb( &CMenuServerBrowser::RefreshList ), !( btnQuickRefresh.iFlags & QMF_GRAYED ));
	if( !m_bLanOnly )
	{
		contextMenu.Add( btnFavorite.szName, VoidCb( &CMenuServerBrowser::FavoriteServer ), !( btnFavorite.iFlags & QMF_GRAYED ));
		contextMenu.Add( "Copy IP address", VoidCb( &CMenuServerBrowser::CopyAddress ));
		contextMenu.Add( "Add server to blacklist", VoidCb( &CMenuServerBrowser::BlockServer ));
		contextMenu.Add( "Blacklist every server on this IP", VoidCb( &CMenuServerBrowser::BlockIP ));
	}
	contextMenu.Open( uiStatic.cursorX, uiStatic.cursorY );
}

void CMenuServerBrowser::_VidInit()
{
	CSteamFrame::_VidInit();
	// (the refresh timers are set in Show: this runs on every frame of a window drag/resize,
	// and moving the window restarted the whole query 0.5 s after it was let go)
	if( !m_bDragging && !m_bFrameResize ) contextMenu.Close();
	LayoutList();
}

bool CMenuServerBrowser::IsAddressInTab( int tab, const netadr_t &adr ) const
{
	if( tab < 0 || tab >= INTERNET_TAB_COUNT )
		return false;

	FOR_EACH_VEC( m_InternetServers[tab], i )
	{
		if( !EngFuncs::NET_CompareAdr( &m_InternetServers[tab][i].adr, &adr ))
			return true;
	}

	return false;
}

void CMenuServerBrowser::Show()
{
	bool lan = m_bLanOnly;
	CSteamFrame::Show();
	SaveFoundFakes( true ); // keep what the last refresh found before reloading
	LoadFakeServerList();

	favoritesList.RemoveAll();
	historyList.RemoveAll();
	if( EngFuncs::FileExists( "favorite_servers.lst", true ) )
		ParseServerListFromFile( "favorite_servers.lst", favoritesList );
	if( EngFuncs::FileExists( "history_servers.lst", true ) )
		ParseServerListFromFile( "history_servers.lst", historyList );
	s_pHistory = &historyList;
	LoadSteamRejects();

	staticWaitingPassword = false;
	refreshTime = uiStatic.realTime + 500; // delay before update 0.5 sec
	refreshTime2 = uiStatic.realTime + 500;
	gameListModel.Flush();
	gameList.SetCurrentIndex( 0 );
	gameList.bPicked = false;
	// lowest ping first only the first time: after that the list keeps the player's sort (most
	// players, name...) when it opens again, e.g. after joining a server and coming back
	static bool sortSet;
	if( m_bFreshOpen )
	{
		// the player closed the window: start over (lowest ping first, Internet tab, a new list)
		m_bFreshOpen = false;
		sortSet = false;
		if( m_iSteamTab != 4 ) m_iSteamTab = 0;
		for( int t = 0; t < INTERNET_TAB_COUNT; t++ ) { m_flTabLoaded[t] = 0; m_TabRows[t].RemoveAll(); m_iTabTop[t] = 0; m_szTabSel[t][0] = 0; }
	}
	if( !sortSet )
	{
		sortSet = true;
		gameList.SetSecondSort( -1 );
		gameList.SetSortingColumn( COLUMN_PING );
	}
	joinGame->SetGrayed( true );
	viewGameInfo->SetGrayed( true );
	favorite->SetGrayed( true );
	UpdateSummary();

	// LAN game entry point opens the Lan tab; otherwise keep the last tab (not Lan)
	int tab = lan ? 4 : ( m_iSteamTab == 4 ? 0 : m_iSteamTab );
	m_iLastRefreshTab = -1;
	steamTabs.Select( tab ); // runs OnSteamTab: fills from cache and refreshes
}

void CMenuServerBrowser::SaveLists()
{
	// TODO: we can actually cache master server response, so every time
	// player opens up this menu, they instantly get server list at first
	// and then re-sync with master server is just delayed
	// ... but I'm tired with this, so let's do it next time :)

	SaveServerListToFile( "favorite_servers.lst", favoritesList );
	SaveServerListToFile( "history_servers.lst", historyList );
}

void CMenuServerBrowser::Hide()
{
	SaveLists();
	SaveTabView();
	m_iShownTab = -1; // (Show empties the list before it picks the tab: nothing to save then)
	if( m_iBaseW )
	{
		char sz[32] = "";
		if( m_iW > m_iBaseW || m_iH > m_iBaseH ) snprintf( sz, sizeof( sz ), "%d %d", m_iW, m_iH );
		EngFuncs::CvarSetString( "ui_sb_size", sz );
	}
	contextMenu.Close();
	CSteamFrame::Hide();
}

void CMenuServerBrowser::AddServerToList( netadr_t adr, const char *info )
{
#ifndef XASH_ALL_SERVERS
	if( stricmp( gMenu.m_gameinfo.gamefolder, Info_ValueForKey( info, "gamedir" )) != 0 )
		return;
#endif

	if( !WasInit() )
		return;

	if( !IsVisible() )
		return;

	const char *s = EngFuncs::NET_AdrToString( adr );
	bool is_favorite = false;
	bool in_favorites = false;

	FOR_EACH_VEC( favoritesList, i )
	{
		if( !strcmp( favoritesList[i].sadr, s ))
		{
			in_favorites = true;
			break;
		}
	}

	// hide fake / spam servers everywhere except in the user's own favorites
	if( !in_favorites && IsFakeServer( s, info ))
		return;

	FOR_EACH_VEC( favoritesList, i )
	{
		if( !strcmp( favoritesList[i].sadr, s ))
		{
			is_favorite = favoritesList[i].favorited;
			break;
		}
	}

	// Handle LAN servers separately
	if( m_bLanOnly )
	{
		CUtlVector<server_t> &buf = m_LanServers;
		int pos = -1;
		for( int i = 0; i < buf.Count(); ++i )
		{
			if( !EngFuncs::NET_CompareAdr( &buf[i].adr, &adr ))
			{
				pos = i;
				break;
			}
		}

		if( pos >= 0 )
		{
			Q_strncpy( buf[pos].info, info, sizeof( buf[pos].info ));
			buf[pos].UpdateData();
			buf[pos].SetPing( PingFor( adr, gameListModel.serversRefreshTime ));
			buf[pos].pending_info = false;
		}
		else
		{
			server_t serv( adr, info, false );
			serv.UpdateData();
			serv.SetPing( PingFor( adr, gameListModel.serversRefreshTime ));
			buf.AddToTail( serv );
		}

		// Always update visible model for LAN
		gameListModel.AddServerToList( adr, info, false );
		OnChangeSelectedServer();
		return;
	}

	// Internet games logic
	int curTabVisible = tabSwitch.GetState();
	if( curTabVisible < 0 || curTabVisible >= INTERNET_TAB_COUNT )
		return;  // Safety: invalid tab index

	int targetTab = -1;

	if( IsAddressInTab( curTabVisible, adr ))
		targetTab = curTabVisible;
	else if( m_iLastRefreshTab != -1 && IsAddressInTab( m_iLastRefreshTab, adr ))
		targetTab = m_iLastRefreshTab;
	else
	{
		switch( curTabVisible )
		{
		case 2:
		case 3:
			targetTab = curTabVisible;
			break;
		default:
			if( m_iLastRefreshTab != -1 )
				targetTab = m_iLastRefreshTab;
			else
				targetTab = curTabVisible;
			break;
		}
	}

	if( targetTab == 2 ) // Favorites
	{
		bool found = false;
		FOR_EACH_VEC( favoritesList, j )
		{
			if( !strcmp( favoritesList[j].sadr, s ))
			{
				found = true;
				break;
			}
		}
		if( !found )
			return;
	}
	else if( targetTab == 1 ) // Friends
	{
		bool found = false;
		FOR_EACH_VEC( friendsList, j )
			if( !strcmp( friendsList[j].sadr, s )) { found = true; break; }
		if( !found )
			return;
	}
	else if( targetTab == 3 ) // History
	{
		bool found = false;
		FOR_EACH_VEC( historyList, j )
		{
			if( !strcmp( historyList[j].sadr, s ))
			{
				found = true;
				break;
			}
		}
		if( !found )
			return;
	}

	if( targetTab == 0 && !in_favorites )
	{
		server_t probe( adr, info, false );
		probe.UpdateData();
		CUtlString sig;
		sig.Format( "%s\x01%s\x01%d", probe.name, probe.mapname, probe.maxcl );
		FOR_EACH_VEC( s_CloneSigs, k )
			if( !stricmp( s_CloneSigs[k].String(), sig.String())) return;
		int clones = 0;
		FOR_EACH_VEC( gameListModel.servers, k )
		{
			const server_t &o = gameListModel.servers[k];
			if( !o.pending_info && o.maxcl == probe.maxcl && EngFuncs::NET_CompareAdr( &o.adr, &adr ) &&
				!stricmp( o.name, probe.name ) && !stricmp( o.mapname, probe.mapname ))
				clones++;
		}
		// copies under other names: 3+ servers on this IP on the same map, with the same slots and
		// the very same player count (31/32 on 14 "different" zombie servers of one Chinese lobby that
		// redirects everyone elsewhere): numbers made up, not real players
		if( clones < 2 && probe.numcl >= 4 )
		{
			char ip[48];
			Q_strncpy( ip, EngFuncs::NET_AdrToString( adr ), sizeof( ip ));
			char *colon = strrchr( ip, ':' ); if( colon ) *colon = 0;
			int iplen = strlen( ip );
			int same = 0;
			FOR_EACH_VEC( gameListModel.servers, k )
			{
				const server_t &o = gameListModel.servers[k];
				const char *oa = EngFuncs::NET_AdrToString( o.adr );
				if( !o.pending_info && EngFuncs::NET_CompareAdr( &o.adr, &adr ) && !strncmp( oa, ip, iplen ) && oa[iplen] == ':' &&
					o.maxcl == probe.maxcl && o.numcl == probe.numcl && !stricmp( o.mapname, probe.mapname ))
					same++;
			}
			if( same >= 2 )
			{
				CUtlVector<server_t> *lists[] = { &gameListModel.servers, &m_InternetServers[0] };
				for( int l = 0; l < 2; l++ )
					for( int k = lists[l]->Count() - 1; k >= 0; k-- )
					{
						const server_t &o = ( *lists[l] )[k];
						const char *oa = EngFuncs::NET_AdrToString( o.adr );
						if( !strncmp( oa, ip, iplen ) && oa[iplen] == ':' && !stricmp( o.mapname, probe.mapname ) && o.maxcl == probe.maxcl )
						{
							if( l == 0 ) RememberFake( oa, FAKE_FARM );
							if( l == 0 ) gameListModel.RemoveRow( k ); else lists[l]->Remove( k );
						}
					}
				RememberFake( EngFuncs::NET_AdrToString( adr ), FAKE_FARM );
				Con_DPrintf( "Copied servers hidden: %s, %d+ on %s with the same player count\n", ip, same + 1, probe.mapname );
				gameListModel.Update();
				OnChangeSelectedServer();
				return;
			}
		}
		// a farm with other communities' names: 3+ servers on this IP, every one nearly full (85% of the
		// slots or more, 16+ slots: 28/32 is 87%), no bots declared, and their names share no word: one real community
		// running several busy servers names them alike ("FRAGLIMIT.RU #1..#10"), a farm copies a
		// different famous server's name on each port, maps changing (185.212.128.190, 16.12.2026)
		int probeVac = 0, probeBots = 0;
		ProbeExtra( EngFuncs::NET_AdrToString( adr ), &probeVac, &probeBots ); // (the bot count isn't in the row yet)
		if( probeVac && probe.maxcl >= 16 && probe.numcl * 100 >= probe.maxcl * 85 && probeBots <= 0 )
		{
			char ip[48];
			Q_strncpy( ip, EngFuncs::NET_AdrToString( adr ), sizeof( ip ));
			char *colon = strrchr( ip, ':' ); if( colon ) *colon = 0;
			int iplen = strlen( ip );
			CUtlVector<const char *> names;
			names.AddToTail( probe.name );
			bool otherBusyOnly = true;
			FOR_EACH_VEC( gameListModel.servers, k )
			{
				const server_t &o = gameListModel.servers[k];
				const char *oa = EngFuncs::NET_AdrToString( o.adr );
				if( o.pending_info || EngFuncs::NET_CompareAdr( &o.adr, &adr ) || strncmp( oa, ip, iplen ) || oa[iplen] != ':' )
					continue;
				int ov = 0, ob = 0;
				ProbeExtra( oa, &ov, &ob );
				if( !ov || o.maxcl < 16 || o.numcl * 100 < o.maxcl * 85 || ob > 0 ) { otherBusyOnly = false; break; }
				names.AddToTail( o.name );
			}
			if( otherBusyOnly && names.Count() >= 3 && !NamesShareWord( names ))
			{
				CUtlVector<server_t> *lists[] = { &gameListModel.servers, &m_InternetServers[0] };
				for( int l = 0; l < 2; l++ )
					for( int k = lists[l]->Count() - 1; k >= 0; k-- )
					{
						const char *oa = EngFuncs::NET_AdrToString(( *lists[l] )[k].adr );
						if( !strncmp( oa, ip, iplen ) && oa[iplen] == ':' )
						{
							if( l == 0 ) RememberFake( oa, FAKE_FARM );
							if( l == 0 ) gameListModel.RemoveRow( k ); else lists[l]->Remove( k );
						}
					}
				RememberFake( EngFuncs::NET_AdrToString( adr ), FAKE_FARM );
				Con_DPrintf( "Copied-name farm hidden: %s, %d nearly full servers with unrelated names\n", ip, names.Count());
				gameListModel.Update();
				OnChangeSelectedServer();
				return;
			}
		}
		if( clones >= 2 )
		{
			s_CloneSigs.AddToTail( sig );
			CUtlVector<server_t> *lists[] = { &gameListModel.servers, &m_InternetServers[0] };
			for( int l = 0; l < 2; l++ )
				for( int k = lists[l]->Count() - 1; k >= 0; k-- )
				{
					const server_t &o = ( *lists[l] )[k];
					if( o.maxcl == probe.maxcl && !stricmp( o.name, probe.name ) && !stricmp( o.mapname, probe.mapname ))
					{
						// visible rows through RemoveRow: it keeps the picked row and the view in place
						// (a raw Remove slid every row below up one line, under the pointer, between clicks)
						if( l == 0 ) gameListModel.RemoveRow( k ); else lists[l]->Remove( k );
					}
				}
			gameListModel.Update();
			OnChangeSelectedServer();
			return;
		}
	}

	// Add or update entry in per-tab buffer
	CUtlVector<server_t> &buf = m_InternetServers[targetTab];
	int pos = -1;
	for( int i = 0; i < buf.Count(); ++i )
	{
		if( !EngFuncs::NET_CompareAdr( &buf[i].adr, &adr ))
		{
			pos = i;
			break;
		}
	}

	if( pos >= 0 )
	{
		Q_strncpy( buf[pos].info, info, sizeof( buf[pos].info ));
		buf[pos].UpdateData();
		buf[pos].SetPing( PingFor( adr, gameListModel.serversRefreshTime ));
		buf[pos].pending_info = false;
	}
	else
	{
		server_t serv( adr, info, is_favorite );
		serv.UpdateData();
		serv.SetPing( PingFor( adr, gameListModel.serversRefreshTime ));
		buf.AddToTail( serv );
	}

	// If this response belongs to the currently visible tab, update visible model
	if( targetTab == curTabVisible && !m_bNoQuery ) // not into the Blacklist / Spectate pages
	{
		gameListModel.AddServerToList( adr, info, is_favorite );
		OnChangeSelectedServer();
	}
}

/*
=================
UI_AddServerToList
=================
*/
void UI_AddServerToList( netadr_t adr, const char *info )
{
	if( !menu_internetgames )
		return;

	menu_internetgames->AddServerToList( adr, info );
}

/*
=================
UI_MenuResetPing_f
=================
*/
void UI_MenuResetPing_f( void )
{
	if( menu_internetgames )
		menu_internetgames->ResetPing();
}
ADD_COMMAND( menu_resetping, UI_MenuResetPing_f );
// opens the server browser on the Blacklist tab
static void UI_Blacklist_f( void )
{
	menu_internetgames->OpenBlacklistTab(); // the browser opens on the last tab it had
	UI_InternetGames_Menu();
	menu_internetgames->OpenBlacklistTab();
}
ADD_COMMAND( menu_blacklist, UI_Blacklist_f );
