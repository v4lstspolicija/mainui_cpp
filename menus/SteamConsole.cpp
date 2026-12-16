/*
SteamConsole -- the Windows game's "Console" window (GameUI CGameConsoleDialog):
history pane, entry line and Submit button. The engine opens it with the console key
(con_window 1) through the menu_console command and lends the text through
Sys_GetNativeObject( "ConsoleWindowAPI" ).

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
*/
#include "BaseMenu.h"
#include "SteamUI.h"
#include "Utils.h"
#include "keydefs.h"
#include "utlvector.h"
#include "utlstring.h"

using namespace SteamUI;

// same layout as engine/client/con_window_api.h
#define CON_WINDOW_API_VERSION 2
typedef struct con_window_api_s
{
	int version;
	unsigned int ( *Serial )( void );
	int ( *NumLines )( void );
	const char *( *Line )( int i, int *length, int *wrapped );
	void ( *Complete )( char *buf, int size );
	void ( *List )( void ( *cb )( const char *name, const char *value, const char *desc, int kind, void *ctx ), void *ctx ); // version 2
} con_window_api_t;

static con_window_api_t *ConApi( void )
{
	static con_window_api_t *api = NULL;
	static bool asked = false;
	if( !asked )
	{
		asked = true;
		if( EngFuncs::textfuncs.pfnGetNativeObject )
			api = (con_window_api_t *)EngFuncs::textfuncs.pfnGetNativeObject( "ConsoleWindowAPI" );
		if( api && api->version != 1 && api->version != CON_WINDOW_API_VERSION )
			api = NULL; // (1: an older engine, without the command list)
	}
	return api;
}

struct conrow_t
{
	CUtlString text;
	unsigned int color;
	bool cont; // continues the row above (one console line wrapped to the pane)
	// colors from ^1..^6 in the line (chat with con_chatcolors): from text offset at[i] on, col[i]
	// (0: the row's own color). The text itself has no codes (copying, wrapping)
	int nspan;
	unsigned short at[12];
	unsigned int col[12];
};

static unsigned int CodeColor( char c )
{
	switch( c )
	{
	case '1': return 0xFFFF5050; // red: terrorists
	case '2': return 0xFF60FF60; // green
	case '3': return 0xFFFFE060; // yellow
	case '4': return 0xFF7090FF; // blue
	case '5': return 0xFF70C8FF; // light blue: counter-terrorists
	case '6': return 0xFFFF70FF; // magenta
	default: return 0; // ^7 and others: the line's own color
	}
}

struct conspan_t { int n; int at[12]; unsigned int col[12]; };

void UI_CopyToClipboard( const char *text ); // ServerBrowser.cpp

// ---------------------------------------------------------------------
// suggestions under the cursor while typing (commands and settings that match, with the value
// and what they do), and the whole list with the "Commands" button
struct sugg_t { CUtlString name, value, desc; int kind; int rank; };

static int SuggCmp( const sugg_t *a, const sugg_t *b )
{
	if( a->rank != b->rank ) return a->rank - b->rank;
	return stricmp( a->name.String(), b->name.String());
}

class CConsoleSuggest
{
public:
	CUtlVector<sugg_t> shown;
	int sel = -1, top = 0;
	bool browse = false;     // the "Commands" list: everything, filtered by what is typed
	int x = 0, y = 0, w = 0, h = 0, rowH = 1, rows = 0;
	CUtlString typed;
	bool dragThumb = false; // the scroll bar's thumb is held (it stays under the pointer where it was grabbed)
	int thumbGrab = 0;

	// a real scroll bar, like the history pane's and the lists' (it was a 3 px marker that couldn't be held)
	bool HasBar() const { return shown.Count() > rows; }
	int BarW() const { return HasBar() ? S( 12 ) : 0; }
	int BarX() const { return x + w - S( 12 ) - S( 2 ); }
	void Thumb( int &ty, int &th ) const
	{
		int track = h - S( 4 ), n = shown.Count();
		th = Q_max( S( 12 ), track * rows / Q_max( 1, n ));
		ty = y + S( 2 ) + ( n > rows ? ( track - th ) * top / Q_max( 1, n - rows ) : 0 );
	}
	// a click in the bar: on the thumb it is held where grabbed; beside it the thumb jumps under the pointer
	bool ClickBar()
	{
		if( !HasBar() || uiStatic.cursorX < BarX()) return false;
		int ty, th;
		Thumb( ty, th );
		bool on = uiStatic.cursorY >= ty && uiStatic.cursorY < ty + th;
		thumbGrab = on ? uiStatic.cursorY - ty : th / 2;
		dragThumb = true;
		DragThumb();
		return true;
	}
	// every frame: also while the pointer is past the list's edge
	void DragThumb()
	{
		if( !dragThumb ) return;
		if( !g_bCursorDown || !HasBar()) { dragThumb = false; return; }
		int ty, th;
		Thumb( ty, th );
		int range = Q_max( 1, h - S( 4 ) - th ), n = shown.Count();
		top = bound( 0, ( uiStatic.cursorY - thumbGrab - y - S( 2 )) * ( n - rows ) / range, n - rows );
	}

	bool Visible() const { return shown.Count() > 0 || browse; }
	void Clear() { shown.RemoveAll(); sel = -1; top = 0; dragThumb = false; }

	static void Add( const char *name, const char *value, const char *desc, int kind, void *ctx )
	{
		CConsoleSuggest *self = (CConsoleSuggest *)ctx;
		const char *f = self->typed.String();
		int rank;
		if( !*f ) rank = 0;
		else if( !strnicmp( name, f, strlen( f ))) rank = 0;  // starts with it
		else if( V_stristr( name, f )) rank = 1;             // has it inside
		else if( self->browse && desc && V_stristr( desc, f )) rank = 2; // the list also finds it in the description
		else return;
		for( int i = 0; i < self->shown.Count(); i++ )
			if( !stricmp( self->shown[i].name.String(), name )) return; // a command and a cvar of the same name
		sugg_t e; e.name = name; e.value = value ? value : ""; e.desc = desc ? desc : ""; e.kind = kind; e.rank = rank;
		self->shown.AddToTail( e );
	}

	void Refresh( con_window_api_t *api, const char *line )
	{
		Clear();
		if( !api || api->version < 2 || !api->List ) return;
		// the first word only: "net_graph 1" still shows net_graph
		char word[128]; int n = 0;
		while( *line == ' ' ) line++;
		for( ; line[n] && line[n] != ' ' && n < (int)sizeof( word ) - 1; n++ ) word[n] = line[n];
		word[n] = 0;
		if( !browse && n < 2 ) return; // one letter matches hundreds
		typed = word;
		api->List( Add, this );
		shown.Sort( SuggCmp );
		if( !browse && shown.Count() > 8 ) shown.RemoveMultiple( 8, shown.Count() - 8 );
		if( !browse && shown.Count() == 1 && !stricmp( shown[0].name.String(), word ) && line[n] == ' ' )
			Clear(); // typed in full and on to its value: out of the way
	}

	void Layout( int bx, int bottom, int bw, int maxH )
	{
		rowH = FontTall() + S( 4 );
		int want = browse ? maxH : shown.Count() * rowH + S( 6 );
		h = Q_min( want, maxH );
		rows = Q_max( 1, ( h - S( 6 )) / rowH );
		x = bx; w = bw; y = bottom - h;
		top = bound( 0, top, Q_max( 0, shown.Count() - rows ));
		if( sel >= 0 && sel < top ) top = sel;
		if( sel >= top + rows ) top = sel - rows + 1;
	}

	void Draw()
	{
		if( !Visible()) return;
		UI_FillRect( x, y, w, h, 0xFF2E3428 );
		Box( x, y, w, h, 0x00000000, true );
		if( !shown.Count())
		{
			Text( Font(), x + S( 6 ), y + S( 3 ), w - S( 12 ), rowH, "Nothing matches. Type part of a command's or setting's name.", DimText );
			return;
		}
		DragThumb();
		int lw = w - BarW(); // the rows leave room for the scroll bar
		int nameW = Q_min( lw / 3, S( 200 )), valW = S( 90 );
		const char *alias = T( "(alias)" );
		NoTranslate raw; // command names and their engine descriptions, as they are
		for( int i = 0; i < rows && top + i < shown.Count(); i++ )
		{
			const sugg_t &e = shown[top + i];
			int ry = y + S( 3 ) + i * rowH;
			bool hot = top + i == sel || ( !dragThumb && UI_CursorInRect( x, ry, lw, rowH ));
			if( hot ) UI_FillRect( x + S( 2 ), ry, lw - S( 4 ), rowH, SelectionBG );
			Text( Font(), x + S( 6 ), ry, nameW - S( 8 ), rowH, e.name.String(), BrightText );
			char v[96] = "";
			if( e.kind == 1 ) snprintf( v, sizeof( v ), "= %s", e.value.String());
			else if( e.kind == 2 ) Q_strncpy( v, alias, sizeof( v ));
			Text( Font(), x + nameW, ry, valW - S( 6 ), rowH, v, BaseText );
			Text( Font(), x + nameW + valW, ry, lw - nameW - valW - S( 8 ), rowH, e.desc.String(), DimText );
		}
		if( HasBar())
		{
			int sbx = BarX();
			UI_FillRect( sbx, y + S( 2 ), S( 12 ), h - S( 4 ), ControlBG );
			int ty, th;
			Thumb( ty, th );
			Box( sbx, ty, S( 12 ), th, ControlDarkBG, true );
		}
	}

	int RowAtCursor() const
	{
		if( !UI_CursorInRect( x, y, w - BarW(), h )) return -1;
		int i = top + ( uiStatic.cursorY - y - S( 3 )) / Q_max( 1, rowH );
		return shown.IsValidIndex( i ) ? i : -1;
	}
	void Scroll( int d ) { top = bound( 0, top + d, Q_max( 0, shown.Count() - rows )); }
	void Move( int d )
	{
		if( !shown.Count()) return;
		sel = bound( 0, sel + d, shown.Count() - 1 );
	}
};

// ---------------------------------------------------------------------
// history pane
class CConsoleHistory : public CMenuBaseItem
{
public:
	CConsoleHistory() : m_iScroll( 0 ), m_iSerial( ~0u ), m_iWidth( -1 ), m_flNextSync( 0 ), m_bDragThumb( false ), m_iThumbGrab( 0 ) {}

	void Draw() override;
	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override { m_bDragThumb = false; m_bSelecting = false; return true; }
	bool MouseMove( int x, int y ) override;
	void Scroll( int rows );
	void PageScroll( int dir ) { Scroll( dir * Q_max( 1, VisibleRows() - 1 )); }
	void Sync( bool force = false );

	// selection (whole rows, like picking lines in the Windows console) and copying
	bool HasSelection() const { return m_iSelA >= 0 && m_Rows.IsValidIndex( m_iSelA ) && m_Rows.IsValidIndex( m_iSelB ); }
	void ClearSelection() { m_iSelA = m_iSelB = -1; }
	void SelectAll() { if( m_Rows.Count()) { m_iSelA = 0; m_iSelB = m_Rows.Count() - 1; } }
	void Copy( bool all );
	bool bClicked = false; // tells the window to give the typing line its focus back

private:
	int RowH() const { return FontTall() + S( 3 ); }
	int VisibleRows() const { return Q_max( 1, ( m_scSize.h - S( 6 )) / Q_max( 1, RowH())); }
	int MaxScroll() const { return Q_max( 0, m_Rows.Count() - VisibleRows()); }
	void Rebuild( int textW );
	void Process( int from, int textW );
	const char *m_pLastStart = NULL; // first engine piece of the last logical line
	int m_iLastFirstRow = 0;         // its first display row
	void AddWrapped( const char *line, unsigned int color, int textW, const conspan_t *spans = NULL );

	CUtlVector<conrow_t> m_Rows; // display rows, wrapped to the pane
	int m_iScroll;               // rows up from the bottom
	unsigned int m_iSerial;
	int m_iWidth;
	double m_flNextSync;
	bool m_bDragThumb;
	int m_iThumbGrab; // where on the thumb the pointer holds it
	// the scroll bar's thumb: its top and height (track from m_scPos.y + S( 2 ), h - S( 4 ) tall)
	void Thumb( int &ty, int &th ) const
	{
		const int rows = VisibleRows(), track = m_scSize.h - S( 4 ), n = m_Rows.Count();
		th = n > rows ? Q_max( S( 16 ), track * rows / n ) : track;
		ty = m_scPos.y + S( 2 ) + ( n > rows ? ( track - th ) * ( n - rows - m_iScroll ) / Q_max( 1, n - rows ) : 0 );
	}
	int m_iSelA = -1, m_iSelB = -1;
	bool m_bSelecting = false;
	int RowAt( int y ) const
	{
		int first = m_Rows.Count() - VisibleRows() - m_iScroll;
		int r = first + ( y - m_scPos.y - S( 3 )) / Q_max( 1, RowH());
		return bound( 0, r, m_Rows.Count() - 1 );
	}
};

static unsigned int LineColor( const char *s )
{
	if( !strncmp( s, "Error", 5 ) || strstr( s, "ERROR" )) return 0xFFFF7864;
	if( !strncmp( s, "Warning", 7 )) return 0xFFFFC864;
	if( s[0] == ']' ) return BrightText; // what you typed
	return BaseText;
}

void CConsoleHistory::AddWrapped( const char *line, unsigned int color, int textW, const conspan_t *spans )
{
	NoTranslate raw; // measured as it is drawn: as printed
	char buf[1024];
	const char *p = line;
	if( !*p )
	{
		conrow_t r; r.text = ""; r.color = color; r.cont = false; r.nspan = 0;
		m_Rows.AddToTail( r );
		return;
	}
	bool cont = false;
	while( *p )
	{
		int len = strlen( p );
		int fit = len;
		snprintf( buf, sizeof( buf ), "%s", p );
		if( TextWide( Font(), buf ) > textW )
		{
			// longest prefix that fits, broken at a space when there is one
			int lo = 1, hi = Q_min( len, (int)sizeof( buf ) - 1 );
			fit = 1;
			while( lo <= hi )
			{
				int mid = ( lo + hi ) / 2;
				snprintf( buf, sizeof( buf ), "%.*s", mid, p );
				if( TextWide( Font(), buf ) <= textW ) { fit = mid; lo = mid + 1; }
				else hi = mid - 1;
			}
			while( fit > 0 && ( p[fit] & 0xC0 ) == 0x80 ) fit--; // utf-8 boundary
			int sp = fit;
			while( sp > 0 && p[sp] != ' ' ) sp--;
			if( sp > fit / 2 ) fit = sp + 1;
			if( fit <= 0 ) fit = 1;
		}
		conrow_t r;
		r.text.SetDirect( p, fit );
		r.color = color;
		r.cont = cont;
		r.nspan = 0;
		if( spans && spans->n )
		{
			// the color in force where this row starts, then the changes inside it
			int start = p - line, end = start + fit;
			unsigned int cur = 0;
			for( int k = 0; k < spans->n && spans->at[k] <= start; k++ ) cur = spans->col[k];
			if( cur ) { r.at[0] = 0; r.col[0] = cur; r.nspan = 1; }
			for( int k = 0; k < spans->n && r.nspan < 12; k++ )
				if( spans->at[k] > start && spans->at[k] < end )
				{
					r.at[r.nspan] = spans->at[k] - start;
					r.col[r.nspan++] = spans->col[k];
				}
		}
		cont = true;
		m_Rows.AddToTail( r );
		p += fit;
	}
}

// adds engine lines [from, n) as display rows; wrapped engine lines are joined back first.
// Remembers where the last logical line starts: the engine can still append to it.
void CConsoleHistory::Process( int from, int textW )
{
	con_window_api_t *api = ConApi();
	int n = api->NumLines();
	CUtlString line;
	conspan_t spans;
	spans.n = 0;
	const char *lineStart = NULL;
	int lineFirstRow = m_Rows.Count();
	for( int i = from; i < n; i++ )
	{
		int len = 0, wrapped = 0;
		const char *s = api->Line( i, &len, &wrapped );
		if( !lineStart ) { lineStart = s; lineFirstRow = m_Rows.Count(); }
		char tmp[2048];
		int o = 0;
		for( int k = 0; k < len && s[k] && o < (int)sizeof( tmp ) - 1; k++ )
		{
			if( s[k] == '^' && k + 1 < len && s[k + 1] >= '0' && s[k + 1] <= '9' )
			{
				if( spans.n < 12 )
				{
					int at = line.Length() + o;
					if( spans.n && spans.at[spans.n - 1] == at ) spans.n--; // ^7^1: the last one wins
					spans.at[spans.n] = at;
					spans.col[spans.n++] = CodeColor( s[k + 1] );
				}
				k++;
				continue;
			}
			tmp[o++] = s[k] == '\t' ? ' ' : s[k];
		}
		tmp[o] = 0;
		line += tmp;
		if( wrapped && i < n - 1 ) continue; // the engine cut it at its own width: join it back
		m_pLastStart = lineStart;
		m_iLastFirstRow = lineFirstRow;
		AddWrapped( line.String(), LineColor( line.String()), textW, &spans );
		line = "";
		spans.n = 0;
		lineStart = NULL;
	}
}

void CConsoleHistory::Rebuild( int textW )
{
	m_Rows.RemoveAll();
	ClearSelection();
	m_pLastStart = NULL;
	m_iLastFirstRow = 0;
	if( ConApi()) Process( 0, textW );
}

void CConsoleHistory::Sync( bool force )
{
	con_window_api_t *api = ConApi();
	if( !api ) return;
	int textW = m_scSize.w - S( 22 );
	if( textW <= 0 ) return;
	unsigned int serial = api->Serial();
	if( !force && serial == m_iSerial && textW == m_iWidth ) return;
	m_iSerial = serial;
	int oldCount = m_Rows.Count();

	if( textW != m_iWidth || !m_pLastStart )
	{
		m_iWidth = textW;
		Rebuild( textW ); // new width: everything wraps differently
	}
	else
	{
		// only what's new: find the last line we showed, redo it (it may have grown) and add the rest
		int n = api->NumLines(), k = -1;
		for( int i = n - 1; i >= 0 && i >= n - 8192; i-- )
		{
			int len, wr;
			if( api->Line( i, &len, &wr ) == m_pLastStart ) { k = i; break; }
		}
		if( k < 0 || m_iLastFirstRow > m_Rows.Count())
			Rebuild( textW );
		else
		{
			m_Rows.RemoveMultipleFromTail( m_Rows.Count() - m_iLastFirstRow );
			if( HasSelection() && Q_max( m_iSelA, m_iSelB ) >= m_Rows.Count()) ClearSelection();
			Process( k, textW );
		}
		// keep it bounded (the engine already forgot the oldest lines)
		if( m_Rows.Count() > 20000 )
		{
			int cut = m_Rows.Count() - 16000;
			m_Rows.RemoveMultiple( 0, cut );
			m_iLastFirstRow -= cut;
			ClearSelection();
		}
	}

	// reading older text: keep the same text in view while new lines come in
	if( m_iScroll > 0 && oldCount > 0 )
		m_iScroll += m_Rows.Count() - oldCount;
	m_iScroll = bound( 0, m_iScroll, MaxScroll());
}

void CConsoleHistory::Scroll( int rows )
{
	m_iScroll = bound( 0, m_iScroll + rows, MaxScroll());
}

void CConsoleHistory::Draw()
{
	Sync();
	if( m_bDragThumb ) // every frame: also while the pointer is past the pane's edge
	{
		// the thumb stays under the pointer, where it was grabbed (also while new lines come in)
		if( !g_bCursorDown ) m_bDragThumb = false;
		else if( m_Rows.Count() > VisibleRows())
		{
			int ty, th;
			Thumb( ty, th );
			const int n = m_Rows.Count(), rows = VisibleRows(), range = Q_max( 1, m_scSize.h - S( 4 ) - th );
			int top = bound( 0, ( uiStatic.cursorY - m_iThumbGrab - m_scPos.y - S( 2 )) * ( n - rows ) / range, n - rows );
			m_iScroll = n - rows - top;
		}
	}
	const int x = m_scPos.x, y = m_scPos.y, w = m_scSize.w, h = m_scSize.h;
	Box( x, y, w, h, 0xFF2E3428, false ); // sunken, darker than the window

	if( !ConApi())
	{
		Text( Font(), x + S( 6 ), y + S( 4 ), w - S( 12 ), RowH(), "This engine doesn't share its console text.", DimText );
		return;
	}

	int rows = VisibleRows();
	int first = m_Rows.Count() - rows - m_iScroll;
	int ry = y + S( 3 );
	NoTranslate raw; // the console's own text, as the game printed it
	for( int r = 0; r < rows; r++ )
	{
		int i = first + r;
		if( m_Rows.IsValidIndex( i ))
		{
			bool sel = HasSelection() && i >= Q_min( m_iSelA, m_iSelB ) && i <= Q_max( m_iSelA, m_iSelB );
			if( sel ) UI_FillRect( x + S( 2 ), ry, w - S( 18 ), RowH(), SelectionBG );
			const conrow_t &row = m_Rows[i];
			if( sel || !row.nspan )
				Text( Font(), x + S( 6 ), ry, w - S( 22 ), RowH(), row.text.String(), sel ? BrightText : row.color );
			else
			{
				// in pieces, each in its color
				const char *t = row.text.String();
				int tl = strlen( t ), tx = x + S( 6 ), right = x + w - S( 16 );
				int pos = 0;
				unsigned int cur = row.color;
				for( int k = 0; k <= row.nspan && pos < tl; k++ )
				{
					int end = k < row.nspan ? Q_min( (int)row.at[k], tl ) : tl;
					if( end > pos && tx < right )
					{
						char piece[1024];
						snprintf( piece, sizeof( piece ), "%.*s", end - pos, t + pos );
						Text( Font(), tx, ry, right - tx, RowH(), piece, cur );
						tx += TextWide( Font(), piece );
						pos = end;
					}
					if( k < row.nspan ) cur = row.col[k] ? row.col[k] : row.color;
				}
			}
		}
		ry += RowH();
	}

	// scroll bar
	int sbw = S( 12 ), sbx = x + w - sbw - S( 2 );
	UI_FillRect( sbx, y + S( 2 ), sbw, h - S( 4 ), ControlBG );
	if( m_Rows.Count() > rows )
	{
		int ty, th;
		Thumb( ty, th );
		Box( sbx, ty, sbw, th, ControlDarkBG, true );
	}
}

bool CConsoleHistory::KeyDown( int key )
{
	if( key == K_MWHEELUP ) { Scroll( WheelRows()); return true; }
	if( key == K_MWHEELDOWN ) { Scroll( -WheelRows()); return true; }
	if( key == K_PGUP ) { PageScroll( 1 ); return true; }
	if( key == K_PGDN ) { PageScroll( -1 ); return true; }
	if( UI::Key::IsLeftMouse( key ) && UI_CursorInRect( m_scPos, m_scSize ))
	{
		int sbw = S( 12 ), sbx = m_scPos.x + m_scSize.w - sbw - S( 2 );
		if( uiStatic.cursorX >= sbx )
		{
			// on the thumb: held where it was grabbed; beside it: the thumb jumps under the pointer and
			// is held there (like the lists' scroll bars)
			int ty, th;
			Thumb( ty, th );
			const bool on = uiStatic.cursorY >= ty && uiStatic.cursorY < ty + th;
			m_iThumbGrab = on ? uiStatic.cursorY - ty : th / 2;
			m_bDragThumb = true;
		}
		else if( m_Rows.Count())
		{
			int r = RowAt( uiStatic.cursorY );
			if( EngFuncs::KEY_IsDown( K_SHIFT ) && HasSelection()) m_iSelB = r; // extend
			else m_iSelA = m_iSelB = r;
			m_bSelecting = true;
		}
		bClicked = true;
		return true;
	}
	return false;
}

void CConsoleHistory::Copy( bool all )
{
	if( !m_Rows.Count()) return;
	int a = 0, b = m_Rows.Count() - 1;
	if( !all )
	{
		if( !HasSelection()) return;
		a = Q_min( m_iSelA, m_iSelB ); b = Q_max( m_iSelA, m_iSelB );
	}
	CUtlString out;
	for( int i = a; i <= b; i++ )
	{
		if( i > a && !m_Rows[i].cont ) out += "\n";
		out += m_Rows[i].text.String();
	}
	UI_CopyToClipboard( out.String());
}

bool CConsoleHistory::MouseMove( int x, int y )
{
	if( m_bSelecting )
	{
		// past the top / bottom edge: scroll while selecting
		if( uiStatic.cursorY < m_scPos.y ) Scroll( 1 );
		else if( uiStatic.cursorY > m_scPos.y + m_scSize.h ) Scroll( -1 );
		m_iSelB = RowAt( bound( m_scPos.y, uiStatic.cursorY, m_scPos.y + m_scSize.h - 1 ));
	}
	return CMenuBaseItem::MouseMove( x, y );
}

// ---------------------------------------------------------------------
// entry line: Enter runs, Up/Down history, Tab completes, Page Up/Down scroll the history
class CConsoleEntry : public CSteamEntry
{
public:
	typedef CSteamEntry BaseClass;
	bool KeyDown( int key ) override;
	void Char( int key ) override
	{
		// the console key opens / closes the window, don't type it: ` ~ and on Mac keyboards
		// § and ± (UTF-8 C2 A7 / C2 B1, they come one byte at a time)
		if( key == '`' || key == '~' ) return;
		if( m_bLead )
		{
			m_bLead = false;
			if( key == 0xA7 || key == 0xB1 ) return;
			BaseClass::Char( 0xC2 );
		}
		else if( key == 0xC2 ) { m_bLead = true; return; }
		else if( key == 0xA7 || key == 0xB1 ) return;
		BaseClass::Char( key );
	}
	bool m_bLead = false;
	void SetText( const char *s ) { SetBuffer( s ); }

	CConsoleHistory *pHistory = NULL;
	CConsoleSuggest *pSugg = NULL;
	void Accept( int i )
	{
		if( !pSugg || !pSugg->shown.IsValidIndex( i )) return;
		char buf[160];
		snprintf( buf, sizeof( buf ), "%s ", pSugg->shown[i].name.String());
		SetText( buf );
		pSugg->browse = false;
		pSugg->Clear();
	}
	CEventCallback onSubmit;
	CUtlVector<CUtlString> history;
	int iHistory = -1; // -1: the line being typed
};

bool CConsoleEntry::KeyDown( int key )
{
	// with suggestions open: arrows pick one, Tab / Enter put it in the line, Esc closes them
	if( pSugg && pSugg->shown.Count())
	{
		if( key == K_DOWNARROW ) { pSugg->Move( pSugg->sel < 0 ? 1 : 1 ); if( pSugg->sel < 0 ) pSugg->sel = 0; return true; }
		if( key == K_UPARROW && pSugg->sel >= 0 ) { if( pSugg->sel == 0 ) pSugg->sel = -1; else pSugg->Move( -1 ); return true; }
		if( key == K_PGDN ) { pSugg->Move( Q_max( 1, pSugg->rows - 1 )); return true; }
		if( key == K_PGUP ) { pSugg->Move( -Q_max( 1, pSugg->rows - 1 )); return true; }
		if( key == K_TAB ) { Accept( pSugg->sel >= 0 ? pSugg->sel : 0 ); return true; }
		if(( key == K_ENTER || key == K_KP_ENTER ) && pSugg->sel >= 0 ) { Accept( pSugg->sel ); return true; }
	}
	if( key == K_ESCAPE && pSugg && pSugg->Visible())
	{
		pSugg->browse = false;
		pSugg->Clear();
		return true;
	}
	if( key == K_ENTER || key == K_KP_ENTER )
	{
		if( onSubmit ) onSubmit( this );
		return true;
	}
	if( key == K_UPARROW || key == K_DOWNARROW )
	{
		if( !history.Count()) return true;
		if( key == K_UPARROW )
			iHistory = iHistory < 0 ? history.Count() - 1 : Q_max( 0, iHistory - 1 );
		else if( iHistory >= 0 )
			iHistory = iHistory + 1 < history.Count() ? iHistory + 1 : -1;
		SetText( iHistory >= 0 ? history[iHistory].String() : "" );
		return true;
	}
	if( key == K_TAB )
	{
		con_window_api_t *api = ConApi();
		if( api && GetBuffer()[0] )
		{
			char buf[256];
			Q_strncpy( buf, GetBuffer(), sizeof( buf ));
			api->Complete( buf, sizeof( buf ));
			SetText( buf );
			if( pHistory ) pHistory->Scroll( -100000 );
		}
		return true;
	}
	if( pHistory && ( key == K_PGUP || key == K_PGDN || key == K_MWHEELUP || key == K_MWHEELDOWN ))
		return pHistory->KeyDown( key );
	return BaseClass::KeyDown( key );
}

// ---------------------------------------------------------------------
// right-click menu of the history pane
class CConsolePopup : public CSteamPopup
{
public:
	CConsoleHistory *pHistory = NULL;
	void Open( int x, int y )
	{
		m_iRowH = S( 22 );
		int w = S( 60 );
		for( int i = 0; i < 3; i++ ) w = Q_max( w, TextWide( Font(), Item( i )) + S( 30 ));
		m_Size = Size( w, m_iRowH * 3 + 4 );
		m_Pos = Point( Q_min( x, ScreenWidth - w - 2 ), Q_min( y, ScreenHeight - m_Size.h - 2 ));
		m_iHover = -1;
		m_bSkipRelease = true; // the release of the right button that opened it
		g_pSteamPopup = this;
	}
	void Close() { if( g_pSteamPopup == this ) g_pSteamPopup = NULL; }
	bool Enabled( int i ) const { return i != 0 || ( pHistory && pHistory->HasSelection()); }
	const char *Item( int i ) const { return i == 0 ? "Copy" : i == 1 ? "Copy all" : "Clear console"; }
	void DrawPopup() override
	{
		Box( m_Pos.x, m_Pos.y, m_Size.w, m_Size.h, ControlBG, true );
		for( int i = 0; i < 3; i++ )
		{
			int ry = m_Pos.y + 2 + i * m_iRowH;
			bool on = Enabled( i );
			if( i == m_iHover && on ) UI_FillRect( m_Pos.x + 2, ry, m_Size.w - 4, m_iRowH, SelectionBG );
			if( on ) Text( Font(), m_Pos.x + S( 14 ), ry, m_Size.w - S( 16 ), m_iRowH, Item( i ), i == m_iHover ? BrightText : BaseText );
			else DisabledText( Font(), m_Pos.x + S( 14 ), ry, m_Size.w - S( 16 ), m_iRowH, Item( i ));
		}
	}
	bool PopupMouseMove( int x, int y ) override
	{
		m_iHover = UI_CursorInRect( m_Pos, m_Size ) ? ( y - m_Pos.y - 2 ) / Q_max( 1, m_iRowH ) : -1;
		return true;
	}
	bool PopupKey( int key, bool down ) override
	{
		if( key == K_ESCAPE ) { if( !down ) Close(); return true; }
		if( !UI::Key::IsLeftMouse( key ) && key != K_MOUSE2 ) return true;
		if( down ) { m_bSkipRelease = false; return true; }
		if( m_bSkipRelease ) { m_bSkipRelease = false; return true; } // just opened: stay open
		int hit = UI_CursorInRect( m_Pos, m_Size ) && uiStatic.cursorY >= m_Pos.y + 2 ? ( uiStatic.cursorY - m_Pos.y - 2 ) / Q_max( 1, m_iRowH ) : -1;
		if( hit >= 0 && hit < 3 && !Enabled( hit )) return true; // greyed out: keep the menu open
		Close();
		if( !pHistory ) return true;
		if( hit == 0 ) pHistory->Copy( false );
		else if( hit == 1 ) pHistory->Copy( true );
		else if( hit == 2 ) { EngFuncs::ClientCmd( false, "clear\n" ); pHistory->ClearSelection(); }
		return true;
	}
private:
	Point m_Pos; Size m_Size;
	int m_iRowH = 22, m_iHover = -1;
	bool m_bSkipRelease = false;
};

class CSteamConsole : public CSteamFrame
{
public:
	typedef CSteamFrame BaseClass;
	CSteamConsole() : BaseClass( "SteamConsole" ) { SetDialogSize( 680, 460 ); m_bFromGame = false; }

	void Open( bool fromGame );
	void OnClose() override;
	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override;
	void Draw() override;
	void Char( int ch ) override;
	bool IsOpen() const { return m_bOpen; }

private:
	void _Init() override;
	void Submit();
	void Layout( int W, int H );
	void SavePlace();

	CConsoleHistory historyPane;
	CConsoleEntry entry;
	CSteamButton submit, commands;
	CConsoleSuggest sugg;
	CUtlString m_LastTyped;
	void ToggleCommands();
	CConsolePopup popup;
	bool m_bFromGame;
	bool m_bOpen = false;
	bool m_bResizing = false;
	Point m_ResStart;
	int m_iResW, m_iResH;
};

#define CONWIN_MIN_W 420
#define CONWIN_MIN_H 260

void CSteamConsole::Layout( int W, int H )
{
	historyPane.SetRect( 12, 34, W - 24, H - 34 - 48 );
	entry.SetRect( 12, H - 38, W - 24 - 92 - 92, 24 );
	commands.SetRect( W - 12 - 84 - 92, H - 38, 84, 24 );
	submit.SetRect( W - 12 - 84, H - 38, 84, 24 );
}

void CSteamConsole::_Init()
{
	szTitle = L( "GameUI_Console" );
	if( !szTitle || !strcmp( szTitle, "GameUI_Console" )) szTitle = "Console";
	bSizeable = true; // drag the bottom-right corner

	// where you left it last time
	EngFuncs::CvarRegister( "con_window_rect", "", FCVAR_ARCHIVE );
	int x, y, w, h;
	if( sscanf( EngFuncs::GetCvarString( "con_window_rect" ), "%d %d %d %d", &x, &y, &w, &h ) == 4 && w >= CONWIN_MIN_W && h >= CONWIN_MIN_H )
	{
		SetDialogSize( w, h );
		pos.x = x; pos.y = y;
		m_bCentered = true;
	}

	AddItem( historyPane );
	entry.iMaxLength = 255;
	entry.pHistory = &historyPane;
	entry.onSubmit = VoidCb( &CSteamConsole::Submit );
	AddItem( entry );

	const char *sub = L( "GameUI_Submit" );
	submit.szName = ( sub && strcmp( sub, "GameUI_Submit" )) ? sub : "Submit";
	submit.onReleased = VoidCb( &CSteamConsole::Submit );
	AddItem( submit );
	commands.szName = "Commands";
	commands.onReleased = VoidCb( &CSteamConsole::ToggleCommands );
	AddItem( commands );
	entry.pSugg = &sugg;
	Layout( m_iW, m_iH );
	popup.pHistory = &historyPane;
}

void CSteamConsole::SavePlace()
{
	char buf[64];
	snprintf( buf, sizeof( buf ), "%d %d %d %d", (int)pos.x, (int)pos.y, m_iW, m_iH );
	EngFuncs::CvarSetString( "con_window_rect", buf );
}

// every command and setting, filtered by what is in the line (click one to put it there)
void CSteamConsole::ToggleCommands()
{
	sugg.browse = !sugg.browse;
	sugg.Refresh( ConApi(), entry.GetBuffer());
	sugg.sel = -1; sugg.top = 0;
	SetCursorToItem( entry );
}

void CSteamConsole::Submit()
{
	sugg.browse = false;
	sugg.Clear();
	const char *cmd = entry.GetBuffer();
	while( *cmd == ' ' ) cmd++;
	if( !*cmd ) return;
	char line[300];
	Q_strncpy( line, cmd, sizeof( line ));
	Con_Printf( "] %s\n", line );
	if( !entry.history.Count() || strcmp( entry.history.Tail().String(), line ))
		entry.history.AddToTail( CUtlString( line ));
	if( entry.history.Count() > 64 ) entry.history.Remove( 0 );
	entry.iHistory = -1;
	entry.SetText( "" );
	historyPane.ClearSelection();
	historyPane.Scroll( -100000 ); // jump to the newest text
	EngFuncs::ClientCmdF( false, "%s\n", line );
}

void CSteamConsole::Open( bool fromGame )
{
	m_bFromGame = fromGame;
	m_bOpen = true;
	Show();
	DisableTransition(); // at once, no fade
	historyPane.Sync( true );
	historyPane.Scroll( -100000 );
	SetCursorToItem( entry );
}

void CSteamConsole::OnClose()
{
	m_bOpen = false;
	popup.Close();
	SavePlace();
	Hide();
	// opened with the console key while playing: back to the game, like Windows
	if( m_bFromGame && CL_IsActive())
		UI_CloseMenu();
}

bool CSteamConsole::KeyDown( int key )
{
	bool cmd = EngFuncs::KEY_IsDown( K_WIN ) || EngFuncs::KEY_IsDown( K_CTRL );
	// Cmd+C / Ctrl+C: copy the selected lines (without a selection the typing line handles it)
	if( cmd && ( key == 'c' || key == 'C' ) && historyPane.HasSelection())
	{
		historyPane.Copy( false );
		return true;
	}
	// Cmd+A: select the whole history
	if( EngFuncs::KEY_IsDown( K_WIN ) && ( key == 'a' || key == 'A' ))
	{
		historyPane.SelectAll();
		return true;
	}
	if( g_pSteamPopup && g_pSteamPopup->PopupKey( key, true ))
		return true;
	if( sugg.Visible() && UI_CursorInRect( sugg.x, sugg.y, sugg.w, sugg.h ))
	{
		if( key == K_MWHEELUP || key == K_MWHEELDOWN ) { sugg.Scroll( key == K_MWHEELUP ? -WheelRows() : WheelRows()); return true; }
		if( UI::Key::IsLeftMouse( key ))
		{
			if( sugg.ClickBar()) return true;
			int i = sugg.RowAtCursor();
			if( i >= 0 ) entry.Accept( i );
			SetCursorToItem( entry );
			return true;
		}
		return true;
	}
	if( key == K_MOUSE2 && UI_CursorInRect( historyPane.GetRenderPosition(), historyPane.GetRenderSize()))
	{
		popup.Open( uiStatic.cursorX, uiStatic.cursorY );
		return true;
	}
	// the resize grip in the bottom-right corner
	if( UI::Key::IsLeftMouse( key ) && UI_CursorInRect( m_scPos.x + m_scSize.w - S( 16 ), m_scPos.y + m_scSize.h - S( 16 ), S( 16 ), S( 16 )))
	{
		m_bResizing = true;
		m_ResStart = Point( uiStatic.cursorX, uiStatic.cursorY );
		m_iResW = m_iW; m_iResH = m_iH;
		return true;
	}
	if( key == K_MWHEELUP || key == K_MWHEELDOWN )
	{
		if( UI_CursorInRect( historyPane.GetRenderPosition(), historyPane.GetRenderSize()))
			return historyPane.KeyDown( key );
	}
	return BaseClass::KeyDown( key );
}

bool CSteamConsole::KeyUp( int key )
{
	if( UI::Key::IsLeftMouse( key ) && m_bResizing )
	{
		m_bResizing = false;
		SavePlace();
		return true;
	}
	bool r = BaseClass::KeyUp( key );
	if( UI::Key::IsLeftMouse( key ))
	{
		historyPane.KeyUp( key );
		SavePlace(); // after moving it by the title
		if( historyPane.bClicked )
		{
			historyPane.bClicked = false;
			SetCursorToItem( entry ); // keep typing in the line
		}
	}
	return r;
}

// Ctrl/Cmd+letter come as control characters while typing: 3 = C, 1 = A
void CSteamConsole::Char( int ch )
{
	if( ch == 3 && historyPane.HasSelection()) { historyPane.Copy( false ); return; }
	if( ch == 1 && EngFuncs::KEY_IsDown( K_WIN )) { historyPane.SelectAll(); return; }
	BaseClass::Char( ch );
}

void CSteamConsole::Draw()
{
	if( m_bResizing )
	{
		int nw = m_iResW + ( uiStatic.cursorX - m_ResStart.x ) / uiStatic.scaleY;
		int nh = m_iResH + ( uiStatic.cursorY - m_ResStart.y ) / uiStatic.scaleY;
		nw = bound( CONWIN_MIN_W, nw, (int)( uiStatic.width ) - (int)pos.x );
		nh = bound( CONWIN_MIN_H, nh, 768 - (int)pos.y );
		if( nw != m_iW || nh != m_iH )
		{
			SetDialogSize( nw, nh );
			Layout( nw, nh );
			VidInit();
		}
	}
	BaseClass::Draw();

	// what is typed changed: new suggestions
	if( strcmp( m_LastTyped.String(), entry.GetBuffer()))
	{
		m_LastTyped = entry.GetBuffer();
		sugg.Refresh( ConApi(), entry.GetBuffer());
	}
	if( sugg.Visible())
	{
		Point hp = historyPane.GetRenderPosition(); Size hs = historyPane.GetRenderSize();
		sugg.Layout( hp.x, hp.y + hs.h, hs.w, hs.h );
		sugg.Draw();
	}
}

void UI_SteamConsole_Menu( void );
void UI_ConsoleCopyAll_f( void );
ADD_MENU3( menu_console, CSteamConsole, UI_SteamConsole_Menu );

// menu_console [fromgame]: opens the Console window, or closes it when it's open
void UI_SteamConsole_Menu( void )
{
	if( !menu_console ) return;
	bool fromGame = EngFuncs::CmdArgc() > 1 && !strcmp( EngFuncs::CmdArgv( 1 ), "fromgame" );
	// the console key while it's the window in front closes it; behind another window it comes to the front
	if( !fromGame && menu_console->IsOpen() && menu_console->IsVisible() && uiStatic.menu.Current() == menu_console )
	{
		menu_console->OnClose();
		return;
	}
	if( !CL_IsActive() && !EngFuncs::GetCvarFloat( "cl_background" ))
		EngFuncs::KEY_SetDest( KEY_MENU );
	menu_console->Open( fromGame );
}

// console_copy: puts the whole console text on the clipboard
void UI_ConsoleCopyAll_f( void )
{
	con_window_api_t *api = ConApi();
	if( !api ) return;
	CUtlString out;
	int n = api->NumLines();
	for( int i = 0; i < n; i++ )
	{
		int len = 0, wrapped = 0;
		const char *l = api->Line( i, &len, &wrapped );
		CUtlString part; part.SetDirect( l, len );
		out += part.String();
		if( !wrapped ) out += "\n";
	}
	UI_CopyToClipboard( out.String());
}
ADD_COMMAND( console_copy, UI_ConsoleCopyAll_f );
