/*
MOTD.cpp - server Message of the Day window (CS 1.6 Steam: title = server name, OK button)
The client used to drop every MOTD that contains HTML, which is nearly all of them.
Here the HTML is turned into plain text; when the MOTD is a web page the window
offers to open it in the browser (only when the player clicks the button).

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
*/

#include "BaseMenu.h"
#include "ClientWindow.h"
#include "ScrollView.h"
#include "utlstring.h"
#include <ctype.h>

// ---------------------------------------------------------------------
// HTML -> text

static bool TagIs( const char *tag, const char *name )
{
	// tag points after '<' (and optional '/'), compare name case-insensitively up to a delimiter
	size_t n = strlen( name );
	if( strnicmp( tag, name, n ))
		return false;
	char c = tag[n];
	return c == 0 || c == '>' || c == ' ' || c == '/' || c == '\t' || c == '\r' || c == '\n';
}

static void AppendUTF8( CUtlString &out, unsigned int cp )
{
	char b[5] = { 0 };
	if( cp < 0x80 ) b[0] = cp;
	else if( cp < 0x800 ) { b[0] = 0xC0 | ( cp >> 6 ); b[1] = 0x80 | ( cp & 0x3F ); }
	else if( cp < 0x10000 ) { b[0] = 0xE0 | ( cp >> 12 ); b[1] = 0x80 | (( cp >> 6 ) & 0x3F ); b[2] = 0x80 | ( cp & 0x3F ); }
	else { b[0] = 0xF0 | ( cp >> 18 ); b[1] = 0x80 | (( cp >> 12 ) & 0x3F ); b[2] = 0x80 | (( cp >> 6 ) & 0x3F ); b[3] = 0x80 | ( cp & 0x3F ); }
	out.Append( b );
}

// copies a quoted or bare attribute value that follows "attr=" inside a tag
static bool GetAttr( const char *tagStart, const char *tagEnd, const char *attr, char *dst, size_t size )
{
	size_t n = strlen( attr );
	for( const char *p = tagStart; p + n < tagEnd; p++ )
	{
		if( strnicmp( p, attr, n ) || ( p > tagStart && isalnum( (unsigned char)p[-1] )))
			continue;
		const char *v = p + n;
		while( v < tagEnd && isspace( (unsigned char)*v )) v++;
		if( *v != '=' ) continue;
		v++;
		while( v < tagEnd && isspace( (unsigned char)*v )) v++;
		char q = ( *v == '"' || *v == '\'' ) ? *v++ : 0;
		size_t i = 0;
		while( v < tagEnd && i + 1 < size && ( q ? *v != q : !isspace( (unsigned char)*v ) && *v != '>' ))
			dst[i++] = *v++;
		dst[i] = 0;
		return i > 0;
	}
	return false;
}

static bool IsWebURL( const char *s )
{
	return !strnicmp( s, "http://", 7 ) || !strnicmp( s, "https://", 8 );
}

// out: readable text; url: page to open (iframe / refresh / plain URL MOTD), may be empty
static void HtmlToText( const char *in, CUtlString &out, char *url, size_t urlSize )
{
	url[0] = 0;

	// a MOTD that is only a URL (motdfile pointing at a web page)
	{
		const char *p = in;
		while( isspace( (unsigned char)*p )) p++;
		if( IsWebURL( p ))
		{
			const char *e = p;
			while( *e && !isspace( (unsigned char)*e )) e++;
			const char *rest = e;
			while( isspace( (unsigned char)*rest )) rest++;
			if( !*rest )
			{
				size_t n = Q_min( (size_t)( e - p ), urlSize - 1 );
				memcpy( url, p, n ); url[n] = 0;
				return;
			}
		}
	}

	bool isHtml = strchr( in, '<' ) && ( strcasestr( in, "<html" ) || strcasestr( in, "<body" ) || strcasestr( in, "<br" ) ||
		strcasestr( in, "<p" ) || strcasestr( in, "<div" ) || strcasestr( in, "<iframe" ) || strcasestr( in, "<meta" ) ||
		strcasestr( in, "<!doctype" ) || strcasestr( in, "<font" ) || strcasestr( in, "<center" ) || strcasestr( in, "<table" ));
	if( !isHtml )
	{
		out = in;
		return;
	}

	bool lastSpace = true;
	int newlines = 2;
	const char *p = in;
	while( *p )
	{
		if( *p == '<' )
		{
			const char *end = strchr( p, '>' );
			if( !end ) break;
			const char *tag = p + 1;
			bool closing = *tag == '/';
			if( closing ) tag++;

			if( !strncmp( p, "<!--", 4 ))
			{
				const char *c = strstr( p + 4, "-->" );
				p = c ? c + 3 : p + strlen( p );
				continue;
			}
			if( !closing && ( TagIs( tag, "script" ) || TagIs( tag, "style" ) || TagIs( tag, "head" ) || TagIs( tag, "title" )))
			{
				char close[16];
				snprintf( close, sizeof( close ), "</%.*s", (int)strcspn( tag, " \t\r\n>/" ), tag );
				const char *c = strcasestr( end, close );
				const char *block = end + 1;
				// remember redirects done from scripts: location.href = "..."; window.location = '...'
				if( TagIs( tag, "script" ) && !url[0] && c )
				{
					const char *loc = strcasestr( block, "location" );
					if( loc && loc < c )
					{
						const char *h = strpbrk( loc, "\"'" );
						if( h && h < c )
						{
							char q = *h++;
							size_t i = 0;
							while( h < c && *h != q && i + 1 < urlSize ) url[i++] = *h++;
							url[i] = 0;
							if( !IsWebURL( url )) url[0] = 0;
						}
					}
				}
				// <head> may contain a <meta refresh>
				if( TagIs( tag, "head" ) && c )
				{
					const char *m = block;
					while(( m = strcasestr( m, "<meta" )) && m < c )
					{
						const char *me = strchr( m, '>' );
						if( !me ) break;
						char content[512];
						if( !url[0] && strcasestr( m, "refresh" ) && strcasestr( m, "refresh" ) < me && GetAttr( m, me, "content", content, sizeof( content )))
						{
							const char *u = strcasestr( content, "url=" );
							if( u && IsWebURL( u + 4 )) Q_strncpy( url, u + 4, urlSize );
						}
						m = me;
					}
				}
				if( !c ) break;
				p = strchr( c, '>' );
				p = p ? p + 1 : c + strlen( c );
				continue;
			}
			if( !closing && TagIs( tag, "meta" ) && !url[0] )
			{
				char content[512];
				if( strcasestr( p, "refresh" ) && strcasestr( p, "refresh" ) < end && GetAttr( p, end, "content", content, sizeof( content )))
				{
					const char *u = strcasestr( content, "url=" );
					if( u && IsWebURL( u + 4 )) Q_strncpy( url, u + 4, urlSize );
				}
			}
			if( !closing && ( TagIs( tag, "iframe" ) || TagIs( tag, "frame" )) && !url[0] )
			{
				char src[512];
				if( GetAttr( p, end, "src", src, sizeof( src )) && IsWebURL( src ))
					Q_strncpy( url, src, urlSize );
			}

			bool block = TagIs( tag, "br" ) || TagIs( tag, "p" ) || TagIs( tag, "div" ) || TagIs( tag, "tr" ) ||
				TagIs( tag, "li" ) || TagIs( tag, "h1" ) || TagIs( tag, "h2" ) || TagIs( tag, "h3" ) || TagIs( tag, "h4" ) ||
				TagIs( tag, "center" ) || TagIs( tag, "table" ) || TagIs( tag, "ul" ) || TagIs( tag, "ol" ) || TagIs( tag, "hr" );
			if( block && newlines < 2 && ( TagIs( tag, "br" ) || newlines < 1 ))
			{
				out.Append( "\n" );
				newlines++;
				lastSpace = true;
			}
			if( !closing && TagIs( tag, "li" ))
			{
				out.Append( "- " );
				newlines = 0;
			}
			if( !closing && ( TagIs( tag, "td" ) || TagIs( tag, "th" )) && !lastSpace )
			{
				out.Append( "  " );
				lastSpace = true;
			}
			p = end + 1;
			continue;
		}

		if( *p == '&' )
		{
			const char *semi = strchr( p, ';' );
			if( semi && semi - p < 10 )
			{
				unsigned int cp = 0;
				if( p[1] == '#' )
					cp = ( p[2] == 'x' || p[2] == 'X' ) ? strtoul( p + 3, NULL, 16 ) : strtoul( p + 2, NULL, 10 );
				else if( !strnicmp( p, "&nbsp;", 6 )) cp = ' ';
				else if( !strnicmp( p, "&amp;", 5 )) cp = '&';
				else if( !strnicmp( p, "&lt;", 4 )) cp = '<';
				else if( !strnicmp( p, "&gt;", 4 )) cp = '>';
				else if( !strnicmp( p, "&quot;", 6 )) cp = '"';
				else if( !strnicmp( p, "&apos;", 6 )) cp = '\'';
				else if( !strnicmp( p, "&copy;", 6 )) cp = 0xA9;
				if( cp )
				{
					if( cp == ' ' ) { if( !lastSpace ) { out.Append( " " ); lastSpace = true; } }
					else { AppendUTF8( out, cp ); lastSpace = false; newlines = 0; }
					p = semi + 1;
					continue;
				}
			}
		}

		if( isspace( (unsigned char)*p ))
		{
			if( !lastSpace ) { out.Append( " " ); lastSpace = true; }
			p++;
			continue;
		}

		char c[2] = { *p, 0 };
		out.Append( c );
		lastSpace = false;
		newlines = 0;
		p++;
	}

	// trim (an empty CUtlString has no buffer at all)
	if( !out.Length())
		return;
	char *s = out.Access();
	while( *s == '\n' || *s == ' ' ) s++;
	if( !*s ) { out.Clear(); return; }
	CUtlString trimmed( s );
	int len = trimmed.Length();
	char *t = trimmed.Access();
	while( len > 0 && ( t[len - 1] == '\n' || t[len - 1] == ' ' )) t[--len] = 0;
	out = t;
}

// ---------------------------------------------------------------------

static int s_iPendingMenu = -1, s_iPendingP1, s_iPendingP2;
void UI_ShowPendingVGUIMenu( void );

#if defined( __APPLE__ )
extern "C" void MOTDWeb_Show( const char *html, const char *url, int x, int y, int w, int h, int sw, int sh );
extern "C" void MOTDWeb_Move( int x, int y, int w, int h, int sw, int sh );
extern "C" void MOTDWeb_Hide( void );
extern "C" void MOTDWeb_Park( void );
#define HAVE_MOTD_WEB 1
#endif

// does the MOTD need a web view (HTML layout, pictures, a web page)?
static bool MOTDIsWeb( const char *raw, const char *url )
{
	if( url && *url ) return true;
	if( !raw || !strchr( raw, '<' )) return false;
	// any HTML tag: /top15 pages are often just a redirect (<meta http-equiv="refresh" ...>), an
	// <iframe> or a <script> to the server's stats site -- as text they showed an empty window
	for( const char *p = strchr( raw, '<' ); p; p = strchr( p + 1, '<' ))
	{
		const char *q = p + 1;
		if( *q == '/' || *q == '!' ) q++; // </b>, <!DOCTYPE
		if( !isalpha( (unsigned char)*q )) continue; // "<3", "a < b"
		while( isalnum( (unsigned char)*q )) q++;
		if( *q == '>' || *q == ' ' || *q == '/' || *q == '\t' || *q == '\n' || *q == '\r' )
			return true;
	}
	return false;
}

static class CClientMOTD : public CClientWindow
{
public:
	typedef CClientWindow BaseClass;
	CClientMOTD() : BaseClass( "CClientMOTD" ) { m_szURL[0] = 0; }

	void _Init() override;
	void Reload() override;
	void Hide() override
	{
#ifdef HAVE_MOTD_WEB
		if( m_bWeb ) MOTDWeb_Hide();
		m_bWeb = false;
#endif
		BaseClass::Hide();
		UI_ShowPendingVGUIMenu();
	}
	void Draw() override
	{
		BaseClass::Draw();
#ifdef HAVE_MOTD_WEB
		if( !m_bWeb ) return;
		// Escape menu / server browser open: the game still draws the MOTD under them, but the
		// Mac view lies over everything (it covered the server list): hide it until they close
		if( uiStatic.menu.IsActive( ))
		{
			MOTDWeb_Park();
			return;
		}
		// the web view is a Mac view over the game: inside the box's border (it covered the
		// bottom line, it lies over everything the game draws), a point (2 pixels on Retina) in
		Point p = scroll.GetRenderPosition();
		Size sz = scroll.GetRenderSize();
		const int in = 2 + scroll.iStrokeWidth;
		p.x += in; p.y += in; sz.w -= in * 2; sz.h -= in * 2;
		if( !m_bWebShown )
		{
			m_bWebShown = true;
			MOTDWeb_Show( m_Raw.String(), m_szURL, p.x, p.y, sz.w, sz.h, ScreenWidth, ScreenHeight );
		}
		else MOTDWeb_Move( p.x, p.y, sz.w, sz.h, ScreenWidth, ScreenHeight );
#endif
	}

	void SetContent( const char *title, const char *raw )
	{
		Q_strncpy( m_szTitle, title && *title ? title : L( "Cstrike_Message_Of_The_Day" ), sizeof( m_szTitle ));
		m_Text.Clear();
		HtmlToText( raw ? raw : "", m_Text, m_szURL, sizeof( m_szURL ));
		m_Raw = raw ? raw : "";
#ifdef HAVE_MOTD_WEB
		if( m_bWeb ) MOTDWeb_Hide();
		m_bWeb = MOTDIsWeb( raw, m_szURL );
		m_bWebShown = false;
#endif
		// the last MOTD as the server sent it, to see why one shows wrong (motd_last.html)
		EngFuncs::COM_SaveFile( "motd_last.html", m_Raw.String(), m_Raw.Length());
		Con_Printf( "MOTD \"%s\": %d bytes, %s%s%s\n", m_szTitle, m_Raw.Length(), m_bWebShown ? "" : "",
#ifdef HAVE_MOTD_WEB
			m_bWeb ? "shown as a web page" : "shown as text",
#else
			"shown as text",
#endif
			m_szURL[0] ? ", address " : "", m_szURL );
		if( !m_Text.Length())
		{
			if( m_szURL[0] )
				m_Text.Format( "This server's message is a web page:\n\n%s", m_szURL );
			else
				m_Text = " ";
		}
	}

	CMenuAction text;
	CMenuScrollView scroll;
	CMenuAction *okButton;
	CMenuAction *browserButton;
	CUtlString m_Text;
	CUtlString m_Raw;
	bool m_bWeb = false, m_bWebShown = false;
	char m_szTitle[128];
	char m_szURL[512];

private:
	void OpenURL()
	{
		if( m_szURL[0] )
			EngFuncs::ShellExecute( m_szURL, NULL, false );
	}
} uiMOTD;

void CClientMOTD::_Init()
{
	scroll.SetRect( 100, 160, 700, 350 );
	scroll.bDrawStroke = true;
	scroll.colorStroke = uiInputTextColor;
	scroll.iStrokeWidth = 1;

	text.SetRect( 0, 0, 0, 0 );
	text.SetBackground( 0U );
	text.SetInactive( true );
	text.SetCharSize( QM_SMALLERFONT );
	text.m_bLimitBySize = false;
	scroll.AddItem( text );
	AddItem( scroll );

	okButton = AddButton( '1', L( "Cstrike_OK" )[0] ? L( "Cstrike_OK" ) : "OK", Point( 100, 540 ), CEventCallback( VoidCb( &CMenuBaseWindow::Hide )));
	browserButton = AddButton( '2', "Open in browser", Point( 400, 540 ), VoidCb( &CClientMOTD::OpenURL ));
}

void CClientMOTD::Reload()
{
	szName = m_szTitle;
	text.SetText( m_Text.String());
	text.size.h = 0; // recalc
	text.size.w = 0;
	if( m_szURL[0] )
	{
		browserButton->Show();
		keys['2'] = browserButton->onPressed;
	}
	else
	{
		browserButton->Hide();
		keys['2'].Reset();
	}
	// Enter / Space close it like the Steam MOTD
	keys[K_ENTER] = okButton->onPressed;
	keys[K_SPACE] = okButton->onPressed;
	keys[K_ESCAPE] = okButton->onPressed;
	scroll.VidInit();
}

bool UI_MOTD_IsVisible( void )
{
	return uiMOTD.IsVisible() && uiMOTD.WasInit();
}

void UI_MOTD_Show( const char *title, const char *text )
{
	s_iPendingMenu = -1;
	uiMOTD.SetContent( title, text );
	uiMOTD.Show();
}

// team / class menus that arrive while the MOTD is open are shown after it is closed
void UI_QueueVGUIMenu( int menuType, int param1, int param2 )
{
	s_iPendingMenu = menuType;
	s_iPendingP1 = param1;
	s_iPendingP2 = param2;
}

void UI_ShowVGUIMenuNow( int menuType, int param1, int param2 );

void UI_ShowPendingVGUIMenu( void )
{
	if( s_iPendingMenu < 0 )
		return;
	int m = s_iPendingMenu;
	s_iPendingMenu = -1;
	UI_ShowVGUIMenuNow( m, s_iPendingP1, s_iPendingP2 );
}
