/*
SteamUI.cpp -- VGUI2 (Steam GoldSrc GameUI) look-alike widgets for mainui

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
*/
#include "SteamUI.h"
#include "FontRenderer.h"
#include "FontManager.h"
#include "Utils.h"
#include "keydefs.h"
#include "Scissor.h"
#include "utflib.h"

CSteamPopup *g_pSteamPopup = NULL;

namespace SteamUI
{
static HFont s_hFont, s_hSmall;
static float s_flScale = -1.0f;

// window zoom (drag a window's bottom-right corner): while a zoomed window lays out, draws or takes
// input, uiStatic.scaleX/Y are multiplied by its zoom, so every length and font grows with it
static int s_iZoomDepth;
static float s_flBaseX, s_flBaseY;

ZoomScope::ZoomScope( float zoom )
{
	sx = uiStatic.scaleX;
	sy = uiStatic.scaleY;
	if( s_iZoomDepth++ == 0 )
	{
		s_flBaseX = sx;
		s_flBaseY = sy;
	}
	uiStatic.scaleX = s_flBaseX * zoom;
	uiStatic.scaleY = s_flBaseY * zoom;
}

ZoomScope::~ZoomScope()
{
	uiStatic.scaleX = sx;
	uiStatic.scaleY = sy;
	s_iZoomDepth--;
}

float BaseScaleY() { return s_iZoomDepth ? s_flBaseY : uiStatic.scaleY; }
float BaseScaleX() { return s_iZoomDepth ? s_flBaseX : uiStatic.scaleX; }

int S( int v )
{
	return (int)( v * uiStatic.scaleY + 0.5f );
}

// fonts by pixel height (zoomed windows use other sizes); the font manager deletes all fonts
// when the screen scale changes, so the list starts again then
static struct { int tall; HFont font; } s_Fonts[16];
static int s_iNextFont;
static int s_iFontsGen = -1;

static HFont FontOfTall( int tall )
{
	// the list holds while the font manager keeps its fonts (it deletes them all for a new screen
	// scale): starting it again on any scale change made second fonts with the same texture names,
	// and freeing one of them took the text of the other away
	if( s_iFontsGen != g_FontMgr->m_iGeneration )
	{
		memset( s_Fonts, 0, sizeof( s_Fonts ));
		s_iNextFont = 0;
		s_iFontsGen = g_FontMgr->m_iGeneration;
	}
	for( int i = 0; i < 16; i++ )
		if( s_Fonts[i].font && s_Fonts[i].tall == tall )
			return s_Fonts[i].font;
	HFont f = CFontBuilder( "Tahoma", tall, 0 ).Create();
	s_Fonts[s_iNextFont].tall = tall;
	s_Fonts[s_iNextFont].font = f;
	s_iNextFont = ( s_iNextFont + 1 ) % 16;
	return f;
}

void VidInitFonts()
{
	if( s_flScale != uiStatic.scaleY || !s_hFont )
	{
		s_hFont  = FontOfTall( FontTall());
		s_hSmall = FontOfTall( SmallTall());
		s_flScale = uiStatic.scaleY;
	}
}

HFont Font()      { VidInitFonts(); return s_hFont; }
HFont SmallFont() { VidInitFonts(); return s_hSmall; }

// a font's own height (Font() and SmallFont() of another zoom may be the same font)
static int TallOf( HFont f )
{
	int t = g_FontMgr->GetFontTall( f );
	return t > 0 ? t : FontTall();
}
int FontTall()    { return Q_max( 10, (int)( 13 * uiStatic.scaleY + 0.5f )); } // VGUI Tahoma 16
int SmallTall()   { return Q_max( 9, (int)( 11.5f * uiStatic.scaleY + 0.5f )); } // VGUI Tahoma 13

int TextWide( HFont f, const char *s )
{
	if( !s || !*s ) return 0;
	return g_FontMgr->GetTextWideScaled( f, s, TallOf( f ));
}

// ui_fitlog 1: every text cut to fit is written to the console once (finding labels too small for their text)
static void FitLog( const char *in, int need, int avail )
{
	static cvar_t *cv;
	static unsigned int seen[1024];
	static int numSeen;
	if( !cv ) cv = EngFuncs::CvarRegister( "ui_fitlog", "0", 0 );
	if( !cv || !cv->value ) return;
	unsigned int h = 2166136261u;
	for( const char *p = in; *p; p++ ) h = ( h ^ (unsigned char)*p ) * 16777619u;
	h ^= (unsigned int)avail * 2654435761u;
	for( int i = 0; i < numSeen; i++ ) if( seen[i] == h ) return;
	if( numSeen < (int)( sizeof( seen ) / sizeof( seen[0] ))) seen[numSeen++] = h;
	float sc = uiStatic.scaleY > 0 ? uiStatic.scaleY : 1.0f;
	Con_Printf( "[fit] needs %d, has %d: %s\n", (int)( need / sc + 0.5f ), (int)( avail / sc + 0.5f ), in );
}

// text cut to fit the width, ending in "..." like VGUI labels (binary search: drawn every frame)
static const char *FitText( HFont f, const char *in, int avail, char *buf, size_t size )
{
	if( !in || !*in ) return in;
	in = T( in ); // translated before it is cut to fit
	int need = TextWide( f, in );
	if( need <= avail ) return in;
	FitLog( in, need, avail );
	int n = Q_min( (int)strlen( in ), (int)size - 4 );
	int lo = 0, hi = n, best = 0;
	char tmp[1024];
	while( lo <= hi )
	{
		int mid = ( lo + hi ) / 2, cut = mid;
		while( cut > 0 && ( in[cut] & 0xC0 ) == 0x80 ) cut--; // utf-8 boundary
		snprintf( tmp, sizeof( tmp ), "%.*s...", cut, in );
		if( TextWide( f, tmp ) <= avail ) { best = cut; lo = mid + 1; }
		else hi = mid - 1;
	}
	while( best > 0 && in[best - 1] == ' ' ) best--;
	if( best <= 0 ) return "";
	snprintf( buf, size, "%.*s...", best, in );
	return buf;
}

void Bevel( int x, int y, int w, int h, bool raised )
{
	unsigned int tl = raised ? BorderBright : BorderDark;
	unsigned int br = raised ? BorderDark : BorderBright;
	int t = Q_max( 1, (int)uiStatic.scaleY );
	UI_FillRect( x, y, w, t, tl );              // top
	UI_FillRect( x, y, t, h, tl );              // left
	UI_FillRect( x, y + h - t, w, t, br );      // bottom
	UI_FillRect( x + w - t, y, t, h, br );      // right
}

void Bevel( Point p, Size s, bool raised )
{
	Bevel( p.x, p.y, s.w, s.h, raised );
}

void Box( int x, int y, int w, int h, unsigned int fill, bool raised )
{
	UI_FillRect( x, y, w, h, fill );
	Bevel( x, y, w, h, raised );
}

void Text( HFont f, int x, int y, int w, int h, const char *s, unsigned int col, uint justify, bool wrap )
{
	if( !s || !*s ) return;
	s = T( s ); // before it is fitted to the box
	int tall = TallOf( f );
	uint flags = ETF_FORCECOL;
	char fit[1024];
	// too long for its box: the smaller font first, cut with "..." only if even that is too long
	if( !wrap && w > 0 && f != SmallFont() && TextWide( f, s ) > w && TextWide( SmallFont(), s ) <= w )
	{
		f = SmallFont();
		tall = TallOf( f );
	}
	if( !wrap && w > 0 )
		s = FitText( f, s, w, fit, sizeof( fit )); // nothing ever runs outside its box
	if( !s || !*s ) return;
	if( !wrap )
	{
		flags |= ETF_NO_WRAP | ETF_NOSIZELIMIT;
		y -= Q_max( 1, S( 2 )); // Tahoma sits low in mainui's line box
	}
	UI_DrawString( f, x, y, w, h, s, col, tall, justify, flags );
}

void DisabledText( HFont f, int x, int y, int w, int h, const char *s, uint justify )
{
	int o = Q_max( 1, (int)uiStatic.scaleY );
	Text( f, x + o, y + o, w, h, s, DisabledShadow, justify );
	Text( f, x, y, w, h, s, BorderDark, justify );
}

void Arrow( int cx, int cy, int size, bool up, unsigned int col )
{
	// stacked lines make a solid triangle
	int half = Q_max( 2, size / 2 );
	for( int i = 0; i < half; i++ )
	{
		int len = ( half - i ) * 2 - 1;
		int y = up ? cy + half / 2 - i : cy - half / 2 + i;
		UI_FillRect( cx - len / 2, y, len, 1, col );
	}
}

void Check( int x, int y, int size, unsigned int col )
{
	// Marlett "a" style tick
	int t = Q_max( 2, size / 6 );
	int x0 = x + size / 6, y0 = y + size / 2;
	int n1 = size / 4;
	for( int i = 0; i < n1; i++ )
		UI_FillRect( x0 + i, y0 + i - t / 2, 1, t + 1, col );
	int x1 = x0 + n1;
	int n2 = size / 2;
	for( int i = 0; i < n2; i++ )
		UI_FillRect( x1 + i, y0 + n1 - i - t / 2, 1, t + 1, col );
}

void CloseGlyph( int x, int y, int size, unsigned int col )
{
	int t = Q_max( 2, size / 7 );
	for( int i = 0; i < size; i++ )
	{
		UI_FillRect( x + i, y + i, t, 1, col );
		UI_FillRect( x + size - i - t, y + i, t, 1, col );
	}
}
} // namespace SteamUI

using namespace SteamUI;

// ---------------------------------------------------------------------
// CSteamFrame

static const int FRAME_TITLE_H = 28;

CSteamFrame::CSteamFrame( const char *name ) : BaseClass( name )
{
	szTitle = "";
	bModalDim = false;
	bShowClose = true;
	bSizeable = false;
	bResizable = false;
	m_iMinW = m_iMinH = 0;
	m_bFrameResize = false;
	m_bZooming = false;
	m_flZoomStart = 1.0f;
	m_flLastGripClick = -100000.0f;
	m_pZoomCvar = NULL;
	m_iResizeW = m_iResizeH = 0;
	m_iW = 512;
	m_iH = 400;
	m_bDragging = false;
	m_bClosePressed = false;
	m_bCentered = false;
	iFlags |= QMF_DIALOG;
	bAllowDrag = false; // we drag ourselves (title bar only)
}

float CSteamFrame::Zoom()
{
	if( !CanZoom( ))
		return 1.0f;
	if( !m_pZoomCvar )
	{
		char name[64] = "ui_zoom_";
		size_t o = strlen( name );
		for( const char *c = szName ? szName : "window"; *c && o + 1 < sizeof( name ); c++ )
			if( isalnum( (unsigned char)*c ) || *c == '_' ) name[o++] = tolower( (unsigned char)*c );
		name[o] = 0;
		m_pZoomCvar = EngFuncs::CvarRegister( name, "1", FCVAR_ARCHIVE );
		if( !m_pZoomCvar ) return 1.0f;
	}
	// never bigger than the screen
	float fit = Q_min( uiStatic.width / (float)Q_max( 1, m_iW ), 768.0f / (float)Q_max( 1, m_iH ));
	return bound( 0.6f, m_pZoomCvar->value, Q_max( 0.6f, Q_min( 2.5f, fit )));
}

void CSteamFrame::SetZoom( float z )
{
	if( !m_pZoomCvar ) Zoom();
	if( !m_pZoomCvar ) return;
	z = (int)( z * 100.0f + 0.5f ) / 100.0f;
	if( fabs( z - m_pZoomCvar->value ) < 0.005f ) return;
	EngFuncs::CvarSetValue( m_pZoomCvar->name, z );
	VidInit();
}

void CSteamFrame::Center()
{
	float z = Zoom();
	pos.x = ( uiStatic.width - m_iW * z ) / 2;
	pos.y = ( 768 - m_iH * z ) / 2;
	size.w = m_iW;
	size.h = m_iH;
}

void CSteamFrame::_VidInit()
{
	VidInitFonts();
	if( !m_bCentered )
	{
		Center();
		m_bCentered = true;
	}
	size.w = m_iW;
	size.h = m_iH;
	// keep on screen after resolution changes (and zoom changes)
	float z = Zoom();
	int w = (int)( m_iW * z ), h = (int)( m_iH * z );
	if( pos.x + w > uiStatic.width ) pos.x = uiStatic.width - w;
	if( pos.y + h > 768 ) pos.y = 768 - h;
	if( pos.x < 0 ) pos.x = 0;
	if( pos.y < 0 ) pos.y = 0;
}

// the window's place at the normal scale, its size and everything in it at its zoom
void CSteamFrame::VidInit()
{
	{
		ZoomScope normal( 1.0f );
		_VidInit();
		CalcPosition();
	}
	ZoomScope zoom( Zoom( ));
	CalcSizes();
	VidInitItems();
}

void CSteamFrame::Char( int key )
{
	ZoomScope zoom( Zoom( ));
	BaseClass::Char( key );
}

void CSteamFrame::Think()
{
	ZoomScope zoom( Zoom( ));
	BaseClass::Think();
}

void UI_LoadDeferredData( void );

void CSteamFrame::Show()
{
	// strings and .scr variables must be loaded before any _Init() reads them
	UI_LoadDeferredData();

	// opened from the console/bind while playing: bring up the game menu behind it,
	// like GameUI does
	if( !uiStatic.menu.IsActive())
	{
		EngFuncs::KEY_SetDest( KEY_MENU );
		UI_Main_Menu();
		uiStatic.nextFrameActive = false;
	}
	BaseClass::Show();
}

void CSteamFrame::Hide()
{
	if( g_pSteamPopup ) g_pSteamPopup = NULL;
	BaseClass::Hide();
}

void CSteamFrame::Draw()
{
	if( m_bZooming )
	{
		if( !g_bCursorDown )
			m_bZooming = false;
		else
		{
			// the corner follows the pointer: both ways averaged, the window's corner stays where it is
			// the dragged edges follow the pointer (any edge or corner); the opposite side stays put
			float base = BaseScaleY();
			float w0 = m_iW * m_flZoomStart * base, h0 = m_iH * m_flZoomStart * base;
			float dx = uiStatic.cursorX - m_ZoomStart.x, dy = uiStatic.cursorY - m_ZoomStart.y;
			float kx = 0, ky = 0; int nk = 0;
			if( m_iEdge & 2 ) { kx = ( w0 + dx ) / w0; nk++; }
			else if( m_iEdge & 1 ) { kx = ( w0 - dx ) / w0; nk++; }
			if( m_iEdge & 8 ) { ky = ( h0 + dy ) / h0; nk++; }
			else if( m_iEdge & 4 ) { ky = ( h0 - dy ) / h0; nk++; }
			float k = nk ? ( kx + ky ) / nk : 1.0f;
			SetZoom( m_flZoomStart * k );
			float z = Zoom();
			if( m_iEdge & 1 ) pos.x = m_PosStart.x + m_iW * ( m_flZoomStart - z );
			if( m_iEdge & 4 ) pos.y = m_PosStart.y + m_iH * ( m_flZoomStart - z );
		}
	}
	if( m_bFrameResize )
	{
		if( !g_bCursorDown )
			m_bFrameResize = false;
		else
		{
			int dx = (int)(( uiStatic.cursorX - m_ResizeStart.x ) / uiStatic.scaleY );
			int dy = (int)(( uiStatic.cursorY - m_ResizeStart.y ) / uiStatic.scaleY );
			int nw = m_iResizeW + (( m_iEdge & 2 ) ? dx : ( m_iEdge & 1 ) ? -dx : 0 );
			int nh = m_iResizeH + (( m_iEdge & 8 ) ? dy : ( m_iEdge & 4 ) ? -dy : 0 );
			// left / top: the window grows that way, its right / bottom side stays
			int right = m_PosStart.x + m_iResizeW, bottom = m_PosStart.y + m_iResizeH;
			nw = bound( m_iMinW, nw, Q_max( m_iMinW, ( m_iEdge & 1 ) ? right : (int)uiStatic.width - (int)pos.x ));
			nh = bound( m_iMinH, nh, Q_max( m_iMinH, ( m_iEdge & 4 ) ? bottom : 768 - (int)pos.y ));
			if( m_iEdge & 1 ) pos.x = right - nw;
			if( m_iEdge & 4 ) pos.y = bottom - nh;
			if( nw != m_iW || nh != m_iH )
			{
				SetDialogSize( nw, nh );
				OnResized();
				VidInit();
			}
		}
	}
	if( m_bDragging )
	{
		int nx = m_PosStart.x + ( uiStatic.cursorX - m_DragStart.x ) / uiStatic.scaleY;
		int ny = m_PosStart.y + ( uiStatic.cursorY - m_DragStart.y ) / uiStatic.scaleY;
		if( nx != pos.x || ny != pos.y )
		{
			pos.x = nx;
			pos.y = ny;
			// full relayout so nested pages follow the window
			VidInit();
		}
	}

	if( bModalDim )
		UI_FillRect( 0, 0, ScreenWidth, ScreenHeight, 0x60000000 );

	ZoomScope zoom( Zoom( ));
	const int x = m_scPos.x, y = m_scPos.y, w = m_scSize.w, h = m_scSize.h;

	// body + lit/unlit outer border
	Box( x, y, w, h, ControlBG, true );

	// title
	bool focused = true;
	{
		char fit[512];
		Text( Font(), x + S( 28 ), y + S( 6 ), w - S( 60 ), S( 18 ), FitText( Font(), szTitle, w - S( 60 ), fit, sizeof( fit )), focused ? BrightText : TitleDim );
	}

	// Steam icon at the title start (resource/icon_steam.tga from the Steam client)
	{
		static HIMAGE hIcon = 0;
		static bool tried = false;
		if( !tried )
		{
			hIcon = EngFuncs::PIC_Load( "resource/icon_steam.tga", 0 );
			tried = true;
		}
		if( hIcon )
		{
			EngFuncs::PIC_Set( hIcon, 255, 255, 255 );
			EngFuncs::PIC_DrawTrans( x + S( 8 ), y + S( 7 ), S( 16 ), S( 16 ));
		}
	}

	// close button
	if( bShowClose )
	{
		int bs = S( 18 );
		int bx = x + w - bs - S( 6 ), by = y + S( 5 );
		bool hover = UI_CursorInRect( bx, by, bs, bs );
		Box( bx, by, bs, bs, ControlBG, !( hover && m_bClosePressed ));
		CloseGlyph( bx + S( 4 ), by + S( 4 ), bs - S( 8 ), hover ? BrightText : BaseText );
	}

	// resize grip dots (zoom on the windows that can't be resized)
	if( bSizeable || bResizable || CanZoom( ))
	for( int i = 0; i < 3; i++ )
		for( int j = 0; j <= i; j++ )
			UI_FillRect( x + w - S( 6 ) - j * S( 4 ), y + h - S( 6 ) - ( i - j ) * S( 4 ), Q_max( 1, S( 2 )), Q_max( 1, S( 2 )), BorderBright );

	CMenuItemsHolder::Draw();

	if( g_pSteamPopup )
		g_pSteamPopup->DrawPopup();
}

bool CSteamFrame::MouseMove( int x, int y )
{
	ZoomScope zoom( Zoom( ));
	if( g_pSteamPopup )
	{
		g_pSteamPopup->PopupMouseMove( x, y );
		return true;
	}
	return BaseClass::MouseMove( x, y );
}

// the visible control under the pointer, looking inside pages
static CMenuBaseItem *WheelTarget( CMenuItemsHolder *h )
{
	for( int i = h->ItemCount() - 1; i >= 0; i-- )
	{
		CMenuBaseItem *it = h->GetItemByIndex( i );
		if( !it || !it->IsVisible() || !UI_CursorInRect( it->GetRenderPosition(), it->GetRenderSize()))
			continue;
		CMenuItemsHolder *sub = dynamic_cast<CMenuItemsHolder *>( it );
		if( sub )
		{
			CMenuBaseItem *in = WheelTarget( sub );
			if( in ) return in;
			continue;
		}
		return it;
	}
	return NULL;
}

bool CSteamFrame::KeyDown( int key )
{
	ZoomScope zoom( Zoom( ));
	if( g_pSteamPopup && g_pSteamPopup->PopupKey( key, true ))
		return true;

	// the wheel / trackpad scrolls what is under the pointer (it went to the control with the focus:
	// the server list didn't move, another list did)
	if( key == K_MWHEELUP || key == K_MWHEELDOWN )
	{
		CMenuBaseItem *t = WheelTarget( this );
		if( t && t->KeyDown( key ))
			return true;
	}

	if( UI::Key::IsEscape( key ))
	{
		OnClose();
		return true;
	}

	if( UI::Key::IsLeftMouse( key ))
	{
		int bs = S( 18 );
		int bx = m_scPos.x + m_scSize.w - bs - S( 6 ), by = m_scPos.y + S( 5 );
		if( bShowClose && UI_CursorInRect( bx, by, bs, bs ))
		{
			m_bClosePressed = true;
			return true;
		}
		// any edge or corner: resize (or zoom, on the windows with a fixed layout)
		m_iEdge = 0;
		if( UI_CursorInRect( m_scPos.x, m_scPos.y, m_scSize.w, m_scSize.h ))
		{
			int m = S( 5 ), c = S( 16 );
			int cx = uiStatic.cursorX - m_scPos.x, cy = uiStatic.cursorY - m_scPos.y;
			bool L = cx < m, R = cx >= m_scSize.w - m, T = cy < m, B = cy >= m_scSize.h - m;
			if(( L || R ) && ( cy < c || cy >= m_scSize.h - c )) { T = cy < c; B = !T; } // corners: both ways
			if(( T || B ) && ( cx < c || cx >= m_scSize.w - c )) { L = cx < c; R = !L; }
			m_iEdge = ( L ? 1 : 0 ) | ( R ? 2 : 0 ) | ( T ? 4 : 0 ) | ( B ? 8 : 0 );
			bool grip = UI_CursorInRect( m_scPos.x + m_scSize.w - S( 16 ), m_scPos.y + m_scSize.h - S( 16 ), S( 16 ), S( 16 ));
			if( grip ) m_iEdge = 2 | 8;
			if( m_iEdge && !grip && ( bResizable || CanZoom( )))
			{
				m_PosStart = Point( pos.x, pos.y );
				if( bResizable )
				{
					m_bFrameResize = true;
					m_ResizeStart = Point( uiStatic.cursorX, uiStatic.cursorY );
					m_iResizeW = m_iW;
					m_iResizeH = m_iH;
				}
				else
				{
					m_bZooming = true;
					m_ZoomStart = Point( uiStatic.cursorX, uiStatic.cursorY );
					m_flZoomStart = Zoom();
				}
				return true;
			}
		}
		// the bottom-right corner: resize (Windows windows can be made bigger there)
		if( bResizable && UI_CursorInRect( m_scPos.x + m_scSize.w - S( 16 ), m_scPos.y + m_scSize.h - S( 16 ), S( 16 ), S( 16 )))
		{
			m_PosStart = Point( pos.x, pos.y );
			m_bFrameResize = true;
			m_ResizeStart = Point( uiStatic.cursorX, uiStatic.cursorY );
			m_iResizeW = m_iW;
			m_iResizeH = m_iH;
			return true;
		}
		if( CanZoom() && UI_CursorInRect( m_scPos.x + m_scSize.w - S( 16 ), m_scPos.y + m_scSize.h - S( 16 ), S( 16 ), S( 16 )))
		{
			if( uiStatic.realTime - m_flLastGripClick < 400.0f )
			{
				m_flLastGripClick = -100000.0f;
				SetZoom( 1.0f ); // double-click: normal size
				return true;
			}
			m_flLastGripClick = uiStatic.realTime;
			m_PosStart = Point( pos.x, pos.y );
			m_bZooming = true;
			m_ZoomStart = Point( uiStatic.cursorX, uiStatic.cursorY );
			m_flZoomStart = Zoom();
			return true;
		}
		// a control placed in the title bar (the server list's "How to spot a fake server?") gets its
		// click: it isn't the start of dragging the window
		bool onControl = false;
		FOR_EACH_VEC( m_pItems, i )
		{
			CMenuBaseItem *it = m_pItems[i];
			Point ip = it->GetRenderPosition();
			Size is = it->GetRenderSize();
			if( it->IsVisible() && !( it->iFlags & ( QMF_INACTIVE | QMF_GRAYED )) && ip.y < m_scPos.y + S( FRAME_TITLE_H ) &&
				UI_CursorInRect( ip.x, ip.y, is.w, is.h ))
				onControl = true;
		}
		if( !onControl && UI_CursorInRect( m_scPos.x, m_scPos.y, m_scSize.w, S( FRAME_TITLE_H )))
		{
			m_bDragging = true;
			m_DragStart = Point( uiStatic.cursorX, uiStatic.cursorY );
			m_PosStart = pos;
			return true;
		}
	}

	return BaseClass::KeyDown( key );
}

bool CSteamFrame::KeyUp( int key )
{
	ZoomScope zoom( Zoom( ));
	if( g_pSteamPopup && g_pSteamPopup->PopupKey( key, false ))
		return true;

	if( UI::Key::IsLeftMouse( key ))
	{
		if( m_bZooming )
		{
			m_bZooming = false;
			return true;
		}
		if( m_bFrameResize )
		{
			m_bFrameResize = false;
			return true;
		}
		if( m_bDragging )
		{
			m_bDragging = false;
			return true;
		}
		if( m_bClosePressed )
		{
			m_bClosePressed = false;
			int bs = S( 18 );
			int bx = m_scPos.x + m_scSize.w - bs - S( 6 ), by = m_scPos.y + S( 5 );
			if( UI_CursorInRect( bx, by, bs, bs ))
				OnClose();
			return true;
		}
	}
	return BaseClass::KeyUp( key );
}

// ---------------------------------------------------------------------
// CSteamLabel

unsigned int CSteamLabel::BaseTextColor() { return BaseText; }
unsigned int CSteamLabel::DimTextColor() { return DimText; }

CSteamLabel::CSteamLabel()
{
	color = BaseText;	// VGUI2 Label normal state (FgColor); dull ones use DimText
	bSmall = false;
	bWrap = false;
	justify = QM_LEFT;
	iFlags |= QMF_INACTIVE;
}

void CSteamLabel::Draw()
{
	if( iFlags & QMF_GRAYED )
	{
		DisabledText( bSmall ? SmallFont() : Font(), m_scPos.x, m_scPos.y, m_scSize.w, m_scSize.h, szName, justify );
		return;
	}
	// one-line labels never run out of their box (long server names in Game Info)
	char fit[512];
	const char *t = bWrap ? szName : FitText( bSmall ? SmallFont() : Font(), szName, m_scSize.w, fit, sizeof( fit ));
	Text( bSmall ? SmallFont() : Font(), m_scPos.x, m_scPos.y, m_scSize.w, m_scSize.h, t, color,
		bWrap ? ( justify | QM_TOP ) : justify, bWrap );
}

// ---------------------------------------------------------------------
// CSteamCard

void CSteamCard::Draw()
{
	UI_FillRect( m_scPos.x, m_scPos.y, m_scSize.w, m_scSize.h, 0x16000000 );
	Bevel( m_scPos.x, m_scPos.y, m_scSize.w, m_scSize.h, false );
}

// ---------------------------------------------------------------------
// CSteamRichText

void CSteamRichText::Draw()
{
	if( !numSections ) { CSteamLabel::Draw(); return; }
	Layout( m_scPos.x, m_scPos.y, m_scSize.w, true );
}

// how many lines UI_DrawString makes of a text this wide (its word wrap, line breaks included)
static int WrapLines( HFont f, const char *s, int tall, int w )
{
	int lines = 0, i = 0;
	while( s[i] )
	{
		lines++;
		int j = i, wide = 0, space = -1;
		utfstate_t state;
		while( s[j] )
		{
			if( s[j] == '\n' ) { j++; break; }
			uint32_t ch = state.Decode((uint8_t)s[j] );
			if( !ch ) { j++; continue; }
			int cw = g_FontMgr->GetCharacterWidthScaled( f, ch, tall );
			if( wide + cw > w )
			{
				if( space > i ) j = space + 1;
				break;
			}
			if( ch == ' ' ) space = j;
			wide += cw;
			j++;
		}
		if( j == i ) j++; // a letter wider than the box: never stuck
		i = j;
	}
	return lines;
}

int CSteamRichText::Layout( int x, int y, int w, bool draw )
{
	const char *all = T( szName );
	if( !all || !*all ) return 0;
	// the paragraphs
	enum { MAXP = 32 };
	const char *ps[MAXP]; int pl[MAXP], n = 0;
	for( const char *p = all; *p && n < MAXP; )
	{
		const char *e = strstr( p, "\n\n" );
		ps[n] = p; pl[n] = e ? (int)( e - p ) : (int)strlen( p ); n++;
		if( !e ) break;
		p = e + 2;
	}
	HFont f = Font(), hf = Font();
	int tall = TallOf( f ), gap = S( 8 ), pad = S( 10 ), top = y;
	char buf[2048];
	auto para = [&]( int i, int px, int pw, bool trim ) -> int
	{
		int len = Q_min( pl[i], (int)sizeof( buf ) - 1 );
		memcpy( buf, ps[i], len ); buf[len] = 0;
		while( len > 0 && ( buf[len - 1] == ' ' || buf[len - 1] == '\n' )) buf[--len] = 0;
		if( trim && len > 0 && ( buf[len - 1] == ':' || ( len >= 3 && !strcmp( buf + len - 3, "\xef\xbc\x9a" ))))
		{
			// cut back to the end of the sentence before (". " "! " "? " or a CJK full stop)
			int cut = 0;
			for( int k = len - 2; k > 0; k-- )
			{
				if(( buf[k] == '.' || buf[k] == '!' || buf[k] == '?' ) && buf[k + 1] == ' ' ) { cut = k + 1; break; }
				if( k >= 2 && !memcmp( buf + k - 2, "\xe3\x80\x82", 3 )) { cut = k + 1; break; }
			}
			buf[cut] = 0;
			len = cut;
		}
		if( !len ) return 0;
		int h = WrapLines( f, buf, tall, pw ) * tall;
		if( draw ) UI_DrawString( f, px, y, pw, h + tall, buf, BaseText, tall, QM_LEFT | QM_TOP, ETF_FORCECOL );
		return h;
	};
	for( int i = 0; i < n; )
	{
		const SteamSection *sec = NULL;
		for( int k = 0; k < numSections; k++ )
			if( sections[k].first == i ) sec = &sections[k];
		if( !sec )
		{
			bool before = false; // just before a box
			for( int k = 0; k < numSections; k++ ) if( sections[k].first == i + 1 ) before = true;
			int h = para( i, x, w, before );
			if( h ) y += h + gap;
			i++;
			continue;
		}
		int y0 = y, last = Q_min( sec->last, n - 1 );
		// the box's height first, then the box under the text
		int saveY = y;
		bool saveDraw = draw;
		draw = false;
		y += pad + TallOf( hf ) + S( 6 );
		for( int k = i; k <= last; k++ ) { int h = para( k, x + pad, w - pad * 2, false ); if( h ) y += h + S( 6 ); }
		int boxH = y - y0 + pad - S( 6 );
		draw = saveDraw;
		y = saveY;
		if( draw )
		{
			UI_FillRect( x, y0, w, boxH, 0x16000000 );
			Bevel( x, y0, w, boxH, false );
			Text( hf, x + pad, y0 + pad, w - pad * 2, TallOf( hf ), sec->title, BrightControl );
		}
		y += pad + TallOf( hf ) + S( 6 );
		for( int k = i; k <= last; k++ ) { int h = para( k, x + pad, w - pad * 2, false ); if( h ) y += h + S( 6 ); }
		y = y0 + boxH + gap;
		i = last + 1;
	}
	return y - top - gap;
}

// ---------------------------------------------------------------------
// CSteamCopyLabel

void UI_CopyToClipboard( const char *text ); // ServerBrowser.cpp

CSteamCopyLabel::CSteamCopyLabel()
{
	iFlags &= ~QMF_INACTIVE;
	szCopy = NULL;
	m_flCopiedAt = -100000.0f;
}

bool CSteamCopyLabel::OverText() const
{
	if( !szName || !*szName || ( iFlags & QMF_INACTIVE )) return false;
	int tw = Q_min( TextWide( bSmall ? SmallFont() : Font(), szName ), m_scSize.w );
	return uiStatic.cursorX >= m_scPos.x && uiStatic.cursorX < m_scPos.x + tw + S( 4 )
		&& uiStatic.cursorY >= m_scPos.y && uiStatic.cursorY < m_scPos.y + m_scSize.h;
}

bool CSteamCopyLabel::KeyDown( int key )
{
	if( UI::Key::IsLeftMouse( key ) && OverText( ))
	{
		const char *t = szCopy && *szCopy ? szCopy : szName;
		UI_CopyToClipboard( t );
		m_flCopiedAt = uiStatic.realTime;
		return true;
	}
	return BaseClass::KeyDown( key );
}

void CSteamCopyLabel::Draw()
{
	if( !szName || !*szName ) return;
	HFont f = bSmall ? SmallFont() : Font();
	int tall = bSmall ? SmallTall() : FontTall();
	bool hover = OverText();
	bool copied = uiStatic.realTime - m_flCopiedAt < 1500.0f;
	int tw = Q_min( TextWide( f, szName ), m_scSize.w );

	// the hint goes right of the text when there is room, else over its end
	const char *hint = copied ? "Copied" : hover ? "click to copy" : NULL;
	int hw = hint ? TextWide( SmallFont(), hint ) + S( 8 ) : 0;
	int textW = m_scSize.w;
	if( hint && tw + hw > m_scSize.w ) textW = Q_max( S( 20 ), m_scSize.w - hw );

	Text( f, m_scPos.x, m_scPos.y, textW, m_scSize.h, szName, hover ? BrightText : color, QM_LEFT );
	if( hover )
	{
		int uy = m_scPos.y + ( m_scSize.h + tall ) / 2 - Q_max( 1, S( 2 ));
		UI_FillRect( m_scPos.x, uy, Q_min( tw, textW ), Q_max( 1, S( 1 )), BrightText );
	}
	if( hint )
	{
		int hx = m_scPos.x + Q_min( tw, textW ) + S( 8 );
		Text( SmallFont(), hx, m_scPos.y, hw, m_scSize.h, hint, copied ? 0xFF8CD25A : DimText, QM_LEFT );
	}
}

// ---------------------------------------------------------------------
// CSteamLink

CSteamLink::CSteamLink()
{
	iFlags &= ~QMF_INACTIVE;
	bSmall = true;
}

bool CSteamLink::OverText() const
{
	if( !szName || !*szName || !IsVisible( )) return false;
	int tw = Q_min( TextWide( SmallFont(), szName ), m_scSize.w );
	return uiStatic.cursorX >= m_scPos.x + m_scSize.w - tw - S( 2 ) && uiStatic.cursorX < m_scPos.x + m_scSize.w
		&& uiStatic.cursorY >= m_scPos.y && uiStatic.cursorY < m_scPos.y + m_scSize.h;
}

bool CSteamLink::KeyDown( int key )
{
	if( UI::Key::IsLeftMouse( key ) && OverText( ))
	{
		_Event( QM_RELEASED );
		return true;
	}
	return BaseClass::KeyDown( key );
}

void CSteamLink::Draw()
{
	if( !szName || !*szName ) return;
	bool hover = OverText();
	int tw = Q_min( TextWide( SmallFont(), szName ), m_scSize.w );
	int x = m_scPos.x + m_scSize.w - tw;
	Text( SmallFont(), x, m_scPos.y, tw + S( 2 ), m_scSize.h, szName, hover ? BrightText : color, QM_LEFT );
	if( hover )
	{
		int uy = m_scPos.y + ( m_scSize.h + SmallTall()) / 2 - Q_max( 1, S( 1 ));
		UI_FillRect( x, uy, tw, Q_max( 1, S( 1 )), BrightText );
	}
}

// ---------------------------------------------------------------------
// CSteamProgress

float CSteamProgress::GetValue() const
{
	float v = m_szCvar ? m_flFloor + ( 1.0f - m_flFloor ) * bound( 0.0f, EngFuncs::GetCvarFloat( m_szCvar ) / 100.0f, 1.0f ) : m_flValue;
	return bound( 0.0f, v, 1.0f );
}

void CSteamProgress::Draw()
{
	// darker sunken track, 8px segments with 4px gaps in BrightControlText
	Box( m_scPos.x, m_scPos.y, m_scSize.w, m_scSize.h, WindowBG, false );
	int seg = S( 8 ), gap = S( 4 ), x0 = m_scPos.x + S( 3 ), inner = m_scSize.w - S( 6 );
	// the bar slides to the value (the engine's loading value jumps 0 -> 40 -> 100)
	float target = GetValue();
	float dt = m_iLastTime ? ( uiStatic.realTime - m_iLastTime ) / 1000.0f : 1.0f;
	m_iLastTime = uiStatic.realTime;
	if( m_flShown < 0 || target < m_flShown - 0.3f || dt > 0.5f )
		m_flShown = target; // a new stage, or the window was away
	else if( target > m_flShown )
		m_flShown = Q_min( target, m_flShown + Q_max( 0.002f, ( target - m_flShown ) * Q_min( 1.0f, dt * 7.0f )));
	int end = x0 + (int)( inner * bound( 0.0f, m_flShown, 1.0f ));
	end = Q_max( end, x0 + seg ); // one segment from the start: the window is working, nothing came yet
	for( int x = x0; x < end; x += seg + gap )
		UI_FillRect( x, m_scPos.y + S( 3 ), Q_min( seg, x0 + inner - x ), m_scSize.h - S( 6 ), BrightControl );
}

// ---------------------------------------------------------------------
// CSteamButton

CSteamButton::CSteamButton()
{
	bDefault = false;
}

bool CSteamButton::KeyDown( int key )
{
	if(( UI::Key::IsLeftMouse( key ) && UI_CursorInRect( m_scPos, m_scSize )) ||
		( UI::Key::IsEnter( key ) && !FBitSet( iFlags, QMF_MOUSEONLY ) && this == m_pParent->ItemAtCursor()))
	{
		_Event( QM_PRESSED );
		return true;
	}
	return false;
}

bool CSteamButton::KeyUp( int key )
{
	if( !m_bPressed )
		return false;

	if( UI::Key::IsLeftMouse( key ) || UI::Key::IsEnter( key ))
	{
		bool inside = !UI::Key::IsLeftMouse( key ) || UI_CursorInRect( m_scPos, m_scSize );
		m_bPressed = false;
		if( inside )
		{
			PlayLocalSound( uiStatic.sounds[SND_LAUNCH] );
			_Event( QM_RELEASED );
		}
		return true;
	}
	return false;
}

void CSteamButton::Draw()
{
	const int x = m_scPos.x, y = m_scPos.y, w = m_scSize.w, h = m_scSize.h;
	bool grayed = iFlags & QMF_GRAYED;
	bool hover = !grayed && UI_CursorInRect( m_scPos, m_scSize );
	bool down = m_bPressed && hover;

	UI_FillRect( x, y, w, h, ControlBG );
	if( bDefault || ( !grayed && this == m_pParent->ItemAtCursor() && FBitSet( iFlags, QMF_HASKEYBOARDFOCUS )))
	{
		// VGUI's default/focused button: a 1-pixel dark frame inside the button (UI_DrawRectangle
		// drew the menu's thick outline outside it, a heavy black border)
		int t = Q_max( 1, S( 1 ));
		UI_FillRect( x, y, w, t, BorderSelection );
		UI_FillRect( x, y + h - t, w, t, BorderSelection );
		UI_FillRect( x, y, t, h, BorderSelection );
		UI_FillRect( x + w - t, y, t, h, BorderSelection );
		Bevel( x + t, y + t, w - 2 * t, h - 2 * t, !down );
	}
	else Bevel( x, y, w, h, !down );

	int o = down ? Q_max( 1, S( 1 )) : 0;
	// a small button ("..." of the color pickers): the 6 px margins left no room for its text
	int pad = w < S( 48 ) ? S( 1 ) : S( 6 );
	ETextAlignment align = w < S( 48 ) ? QM_CENTER : QM_LEFT;
	if( grayed )
		DisabledText( Font(), x + pad, y, w - 2 * pad, h, szName, align );
	else
		Text( Font(), x + pad + o, y + o, w - 2 * pad, h, szName, hover ? BrightText : BaseText, align );
}

// ---------------------------------------------------------------------
// CSteamCheck

CSteamCheck::CSteamCheck()
{
	bChecked = false;
	bInvert = false;
	bUpdateImmediately = false;
}

void CSteamCheck::UpdateEditable()
{
	bChecked = bInvert ? !CvarValue() : !!CvarValue();
}

bool CSteamCheck::KeyDown( int key )
{
	if( UI::Key::IsLeftMouse( key ) && UI_CursorInRect( m_scPos, m_scSize ))
	{
		_Event( QM_PRESSED );
		return true;
	}
	return false;
}

bool CSteamCheck::KeyUp( int key )
{
	bool hit = ( UI::Key::IsLeftMouse( key ) && m_bPressed && UI_CursorInRect( m_scPos, m_scSize )) ||
		( UI::Key::IsEnter( key ) && this == m_pParent->ItemAtCursor());
	m_bPressed = false;
	if( !hit )
		return false;

	bChecked = !bChecked;
	if( m_szCvarName )
		SetCvarValue( bInvert ? !bChecked : bChecked );
	_Event( QM_RELEASED );
	_Event( QM_CHANGED );
	PlayLocalSound( uiStatic.sounds[SND_GLOW] );
	return true;
}

void CSteamCheck::Draw()
{
	int bs = S( 14 );
	int bx = m_scPos.x + S( 4 ), by = m_scPos.y + ( m_scSize.h - bs ) / 2;
	bool grayed = iFlags & QMF_GRAYED;

	Box( bx, by, bs, bs, WindowBG, false );
	if( bChecked )
		Check( bx + S( 1 ), by + S( 1 ), bs - S( 2 ), grayed ? DimText : BrightControl );

	int tx = bx + bs + S( 6 );
	if( grayed )
		DisabledText( Font(), tx, m_scPos.y, m_scSize.w - ( tx - m_scPos.x ), m_scSize.h, szName );
	else
		Text( Font(), tx, m_scPos.y, m_scSize.w - ( tx - m_scPos.x ), m_scSize.h, szName,
			UI_CursorInRect( m_scPos, m_scSize ) ? BrightText : BaseText );
}

// ---------------------------------------------------------------------
// CSteamSlider

CSteamSlider::CSteamSlider()
{
	flMin = 0.0f;
	flMax = 1.0f;
	flValue = 0.0f;
	iTicks = 11;
	flSnap = 0.0f;
	m_bDragging = false;
	szMinLabel = szMaxLabel = NULL;
	bUpdateImmediately = true;
}

void CSteamSlider::UpdateEditable()
{
	flValue = bound( flMin, CvarValue(), flMax );
}

void CSteamSlider::SetFromCursor()
{
	int pad = S( 6 );
	int x0 = m_scPos.x + pad, x1 = m_scPos.x + m_scSize.w - pad;
	float frac = (float)( uiStatic.cursorX - x0 ) / (float)Q_max( 1, x1 - x0 );
	frac = bound( 0.0f, frac, 1.0f );
	float v = flMin + frac * ( flMax - flMin );
	if( flSnap > 0.0f ) v = bound( flMin, (float)floor( v / flSnap + 0.5f ) * flSnap, flMax );
	if( v != flValue )
	{
		flValue = v;
		if( m_szCvarName ) SetCvarValue( flValue );
		_Event( QM_CHANGED );
	}
}

bool CSteamSlider::KeyDown( int key )
{
	if( UI::Key::IsLeftMouse( key ) && UI_CursorInRect( m_scPos, m_scSize ))
	{
		m_bDragging = true;
		SetFromCursor();
		return true;
	}
	float step = ( flMax - flMin ) / Q_max( 1, iTicks - 1 );
	if( this == m_pParent->ItemAtCursor() && ( UI::Key::IsLeftArrow( key ) || UI::Key::IsRightArrow( key )))
	{
		flValue = bound( flMin, flValue + ( UI::Key::IsLeftArrow( key ) ? -step : step ), flMax );
		if( m_szCvarName ) SetCvarValue( flValue );
		_Event( QM_CHANGED );
		return true;
	}
	return false;
}

bool CSteamSlider::KeyUp( int key )
{
	if( UI::Key::IsLeftMouse( key ) && m_bDragging )
	{
		m_bDragging = false;
		_Event( QM_RELEASED );
		return true;
	}
	return false;
}

void CSteamSlider::Think()
{
	if( m_bDragging )
		SetFromCursor();
	BaseClass::Think();
}

void CSteamSlider::Draw()
{
	int pad = S( 6 );
	int x0 = m_scPos.x + pad, x1 = m_scPos.x + m_scSize.w - pad;
	int trackY = m_scPos.y + S( 8 );
	int t = Q_max( 1, S( 1 ));

	// track: sunken 2px groove
	UI_FillRect( x0, trackY, x1 - x0, Q_max( 2, S( 3 )), SliderTrack );
	UI_FillRect( x0, trackY + Q_max( 2, S( 3 )), x1 - x0, t, BorderBright );

	// ticks
	if( iTicks > 1 )
	{
		for( int i = 0; i < iTicks; i++ )
		{
			int tx = x0 + ( x1 - x0 ) * i / ( iTicks - 1 );
			UI_FillRect( tx, trackY + S( 12 ), t, S( 5 ), SliderTick );
		}
	}

	// handle
	float frac = ( flMax > flMin ) ? ( flValue - flMin ) / ( flMax - flMin ) : 0.0f;
	int hx = x0 + (int)(( x1 - x0 ) * frac );
	int hw = S( 8 ), hh = S( 18 );
	Box( hx - hw / 2, trackY - S( 6 ), hw, hh, ControlBG, true );

	// min/max captions (OptionsSubAudio style) below the ticks
	if( szMinLabel )
		Text( SmallFont(), m_scPos.x, trackY + S( 18 ), m_scSize.w / 2, S( 14 ), szMinLabel, DimText );
	if( szMaxLabel )
		Text( SmallFont(), m_scPos.x + m_scSize.w / 2, trackY + S( 18 ), m_scSize.w / 2, S( 14 ), szMaxLabel, DimText, QM_RIGHT );
}

// ---------------------------------------------------------------------
// CSteamEntry

CSteamEntry::CSteamEntry()
{
	eTextAlignment = QM_LEFT;
	colorBase = BaseText;
	colorFocus = BrightText;
}

void CSteamEntry::VidInit()
{
	font = Font();
	charSize = 16;
	BaseClass::VidInit();
	m_scChSize = FontTall();
	iRealWidth = m_scSize.w - S( 8 );
}

void CSteamEntry::Draw()
{
	const int x = m_scPos.x, y = m_scPos.y, w = m_scSize.w, h = m_scSize.h;
	bool focused = this == m_pParent->ItemAtCursor();

	Box( x, y, w, h, WindowBG, false );

	// the text in one font and size while typing (Text() would switch to the small font or cut it
	// with "..." when it gets long: the name jumped around), scrolled by pixels so the cursor is
	// always in the box
	const char *buf = GetBuffer();
	int len = strlen( buf );
	char text[UI_MAX_FIELD_LINE];
	if( bHideInput )
	{
		int n = 0;
		for( int i = 0; i < len && n < (int)sizeof( text ) - 1; i++ ) text[n++] = '*';
		text[n] = 0;
	}
	else Q_strncpy( text, buf, sizeof( text ));
	len = strlen( text );

	HFont f = Font();
	int tall = FontTall();
	int room = w - S( 8 ) - Q_max( 2, S( 2 ));
	int cur = bound( 0, iCursor, len );
	m_iViewScroll = bound( 0, m_iViewScroll, len );
	if( cur < m_iViewScroll ) m_iViewScroll = cur;
	while( m_iViewScroll < cur && g_FontMgr->GetTextWideScaled( f, text + m_iViewScroll, tall, cur - m_iViewScroll ) > room )
		m_iViewScroll++;
	// room again at the end (text deleted): show as much as fits before the cursor
	while( m_iViewScroll > 0 && g_FontMgr->GetTextWideScaled( f, text + m_iViewScroll - 1, tall, len - m_iViewScroll + 1 ) <= room )
		m_iViewScroll--;

	int tx = x + S( 4 );
	UI::Scissor::PushScissor( Point( x + 1, y + 1 ), Size( w - 2, h - 2 ));
	const char *shown = text + m_iViewScroll;
	unsigned int col = ( iFlags & QMF_GRAYED ) ? BorderDark : BaseText;
	if( !focused ) bAllSelected = false; // clicked elsewhere
	if( bAllSelected && *shown ) // Cmd+A: the text on the selection colour
		UI_FillRect( tx, y + S( 3 ), g_FontMgr->GetTextWideScaled( f, shown, tall, strlen( shown )), h - S( 6 ), SelectionBG );
	if( *shown )
		UI_DrawString( f, tx, y - Q_max( 1, S( 2 )), 4096, h, shown, col, tall, QM_LEFT, ETF_FORCECOL | ETF_NO_WRAP | ETF_NOSIZELIMIT );

	// the cursor: steady while typing, blinking when idle
	if( strcmp( m_szLastText, buf ) || m_iLastCursor != iCursor )
	{
		Q_strncpy( m_szLastText, buf, sizeof( m_szLastText ));
		m_iLastCursor = iCursor;
		m_iEditTime = uiStatic.realTime;
	}
	bool steady = uiStatic.realTime - m_iEditTime < 600;
	if( focused && !( iFlags & QMF_GRAYED ) && ( steady || (( uiStatic.realTime - m_iEditTime ) % 1060 ) < 530 ))
	{
		int c = cur - m_iViewScroll;
		int cx = tx + ( c > 0 ? g_FontMgr->GetTextWideScaled( f, shown, tall, c ) : 0 );
		UI_FillRect( cx, y + S( 4 ), Q_max( 1, S( 1 )), h - S( 8 ), BaseText );
	}
	UI::Scissor::PopScissor();
}

// ---------------------------------------------------------------------
// CSteamCombo

CSteamCombo::CSteamCombo()
{
	m_iSel = 0;
	m_iHover = -1;
	m_iTop = 0;
	m_bOpen = false;
	iVisibleRows = 10;
	m_iRowH = 18;
	bMulti = false;
	m_bBarDrag = false;
	m_iBarGrab = 0;
	bSearch = false;
	m_szFind[0] = 0;
	m_szMarks[0] = m_szMarkText[0] = 0;
	bUpdateImmediately = false;
}

void CSteamCombo::SetMarks( const char *marks )
{
	// only whole two-letter codes, each once; the field shows "RU, RO, BY"
	m_szMarks[0] = m_szMarkText[0] = 0;
	for( const char *p = marks; *p; )
	{
		while( *p && !isalpha( (unsigned char)*p )) p++;
		char code[3] = { 0, 0, 0 };
		int n = 0;
		for( ; isalpha( (unsigned char)*p ); p++, n++ )
			if( n < 2 ) code[n] = toupper( (unsigned char)*p );
		if( n != 2 || Marked( code ) || strlen( m_szMarks ) + 4 > sizeof( m_szMarks )) continue;
		if( m_szMarks[0] ) { V_strncat( m_szMarks, " ", sizeof( m_szMarks )); V_strncat( m_szMarkText, ", ", sizeof( m_szMarkText )); }
		V_strncat( m_szMarks, code, sizeof( m_szMarks ));
		V_strncat( m_szMarkText, code, sizeof( m_szMarkText ));
	}
	if( !m_szMarks[0] ) Q_strncpy( m_szMarkText, "none", sizeof( m_szMarkText ));
}

bool CSteamCombo::Marked( const char *value ) const
{
	for( const char *p = m_szMarks; *p; p += p[2] ? 3 : 2 )
		if( p[0] == value[0] && p[1] == value[1] ) return true;
	return false;
}

void CSteamCombo::Choose( int i )
{
	if( !bMulti ) { Select( i, true ); Close(); return; }
	if( !m_Values.IsValidIndex( i )) return;
	const char *v = m_Values[i];
	char marks[804];
	if( Marked( v ))
	{
		marks[0] = 0;
		for( const char *p = m_szMarks; *p; p += p[2] ? 3 : 2 )
			if( p[0] != v[0] || p[1] != v[1] ) { char c[4] = { p[0], p[1], ' ', 0 }; V_strncat( marks, c, sizeof( marks )); }
	}
	else snprintf( marks, sizeof( marks ), "%s %s", m_szMarks, v );
	SetMarks( marks );
	_Event( QM_CHANGED );
}

CSteamCombo::~CSteamCombo()
{
	if( g_pSteamPopup == this ) g_pSteamPopup = NULL;
	Clear();
}

void CSteamCombo::Clear()
{
	FOR_EACH_VEC( m_Names, i ) delete[] m_Names[i];
	FOR_EACH_VEC( m_Values, i ) delete[] m_Values[i];
	m_Names.RemoveAll();
	m_Values.RemoveAll();
	m_iSel = 0;
}

void CSteamCombo::AddItem( const char *text, const char *value )
{
	m_Names.AddToTail( StringCopy( text ));
	m_Values.AddToTail( StringCopy( value ? value : text ));
}

void CSteamCombo::SetItemText( int i, const char *text )
{
	if( !m_Names.IsValidIndex( i )) return;
	delete[] m_Names[i];
	m_Names[i] = StringCopy( text );
}

void CSteamCombo::Select( int i, bool event )
{
	if( !m_Names.IsValidIndex( i )) return;
	bool changed = i != m_iSel;
	m_iSel = i;
	if( m_szCvarName ) SetCvarString( GetValue());
	if( event && changed ) _Event( QM_CHANGED );
}

bool CSteamCombo::SelectValue( const char *value, bool event )
{
	FOR_EACH_VEC( m_Values, i )
	{
		if( !stricmp( m_Values[i], value ))
		{
			Select( i, event );
			return true;
		}
	}
	return false;
}

bool CSteamCombo::SelectValueFloat( float value, bool event )
{
	FOR_EACH_VEC( m_Values, i )
	{
		if( fabs( atof( m_Values[i] ) - value ) < 0.001f )
		{
			Select( i, event );
			return true;
		}
	}
	return false;
}

void CSteamCombo::UpdateEditable()
{
	SelectValue( CvarString(), false );
}

void CSteamCombo::UpdateShown( void )
{
	m_Shown.RemoveAll();
	// with check boxes: the ticked ones first
	for( int pass = bMulti ? 0 : 1; pass < 2; pass++ )
		FOR_EACH_VEC( m_Names, i )
		{
			if( bMulti && Marked( m_Values[i] ) != ( pass == 0 )) continue;
			if( m_szFind[0] && !strcasestr( m_Names[i], m_szFind ) && stricmp( m_Values[i], m_szFind )) continue;
			m_Shown.AddToTail( i );
		}
	m_iTop = 0;
	m_iHover = m_Shown.Count() ? 0 : -1;
	// typing a code or the start of a name: that entry first under the cursor
	if( m_szFind[0] )
		for( int pass = 0; pass < 2; pass++ )
			FOR_EACH_VEC( m_Shown, k )
				if( pass == 0 ? !stricmp( m_Values[m_Shown[k]], m_szFind ) : !strncasecmp( m_Names[m_Shown[k]], m_szFind, strlen( m_szFind )))
				{
					m_iHover = k;
					m_iTop = bound( 0, k - Rows() + 1, Q_max( 0, m_Shown.Count() - Rows()));
					return;
				}
}

void CSteamCombo::Open()
{
	if( !m_Names.Count()) return;
	m_bOpen = true;
	m_iRowH = S( 18 );
	m_bBarDrag = false;
	m_szFind[0] = 0;
	UpdateShown();
	int rows = Rows();
	// as wide as the longest choice (the field itself shows "..." when it's narrower)
	int lw = m_scSize.w;
	FOR_EACH_VEC( m_Names, i ) lw = Q_max( lw, TextWide( Font(), m_Names[i] ) + S( bMulti ? 36 : 16 ) + BarWidth());
	lw = Q_min( lw, ScreenWidth - 4 );
	m_ListPos = Point( 0, 0 );
	m_ListSize = Size( lw, ListY() + rows * m_iRowH + 1 );
	m_ListPos = Point( Q_min( m_scPos.x, ScreenWidth - lw - 2 ), m_scPos.y + m_scSize.h );
	if( m_ListPos.y + m_ListSize.h > ScreenHeight )
		m_ListPos.y = Q_max( 0, m_scPos.y - m_ListSize.h );
	if( !bMulti )
	{
		m_iTop = bound( 0, m_iSel - rows / 2, m_Names.Count() - rows );
		m_iHover = m_iSel;
	}
	g_pSteamPopup = this;
}

void CSteamCombo::Close()
{
	m_bOpen = false;
	if( g_pSteamPopup == this ) g_pSteamPopup = NULL;
}

bool CSteamCombo::KeyDown( int key )
{
	if( iFlags & QMF_GRAYED ) return false;
	if( UI::Key::IsLeftMouse( key ) && UI_CursorInRect( m_scPos, m_scSize ))
	{
		if( m_bOpen ) Close(); else Open();
		PlayLocalSound( uiStatic.sounds[SND_GLOW] );
		return true;
	}
	if( this == m_pParent->ItemAtCursor())
	{
		if( UI::Key::IsEnter( key )) { Open(); return true; }
	}
	return false;
}

bool CSteamCombo::KeyUp( int key )
{
	return false;
}

int CSteamCombo::BarWidth() const
{
	return m_Names.Count() > iVisibleRows ? S( 18 ) : 0;
}

void CSteamCombo::BarThumb( int &ty, int &th ) const
{
	int n = m_Shown.Count(), rows = Rows(), y = ListY(), h = rows * m_iRowH;
	th = n > rows ? Q_min( h, Q_max( S( 28 ), h * rows / n )) : h;
	ty = y + ( n > rows ? ( h - th ) * m_iTop / ( n - rows ) : 0 );
	if( m_bBarDrag ) // held: exactly under the pointer
		ty = bound( y, uiStatic.cursorY - m_iBarGrab, y + h - th );
}

// every frame while the bar is held: the pointer may be anywhere
void CSteamCombo::DragBar( void )
{
	if( !m_bBarDrag ) return;
	if( !g_bCursorDown ) { m_bBarDrag = false; return; }
	int n = m_Shown.Count(), rows = Rows(), ty, th;
	BarThumb( ty, th );
	int range = rows * m_iRowH - th;
	if( range > 0 && n > rows )
		m_iTop = bound( 0, (( ty - ListY()) * ( n - rows ) + range / 2 ) / range, n - rows );
}

bool CSteamCombo::PopupMouseMove( int x, int y )
{
	if( m_bBarDrag ) { DragBar(); return true; }
	if( x >= m_ListPos.x + m_ListSize.w - BarWidth()) return true; // on the bar: no entry is under the pointer
	if( UI_CursorInRect( m_ListPos, m_ListSize ) && y >= ListY())
	{
		int k = m_iTop + ( y - ListY()) / m_iRowH;
		if( m_Shown.IsValidIndex( k )) m_iHover = k;
	}
	return true;
}

bool CSteamCombo::PopupKey( int key, bool down )
{
	if( !m_bOpen ) return false;
	int rows = Rows(), n = m_Shown.Count();

	if( UI::Key::IsMouseWheel( key ))
	{
		if( down )
			m_iTop = bound( 0, m_iTop + ( key == K_MWHEELUP ? -1 : 1 ) * WheelRows(), Q_max( 0, n - rows ));
		return true;
	}

	if( UI::Key::IsLeftMouse( key ))
	{
		if( !down ) { m_bBarDrag = false; return true; }
		if( UI_CursorInRect( m_ListPos, m_ListSize ))
		{
			if( uiStatic.cursorY < ListY()) return true; // the search box: typing works at once anyway
			// the scrollbar (and a little beside it) never picks an entry
			if( BarWidth() && uiStatic.cursorX >= m_ListPos.x + m_ListSize.w - BarWidth() - S( 4 ))
			{
				int ty, th;
				BarThumb( ty, th );
				m_iBarGrab = uiStatic.cursorY >= ty && uiStatic.cursorY < ty + th ? uiStatic.cursorY - ty : th / 2;
				m_bBarDrag = true;
				DragBar();
				return true;
			}
			int k = m_iTop + ( uiStatic.cursorY - ListY()) / m_iRowH;
			if( !m_Shown.IsValidIndex( k )) return true; // the empty space under a few matches
			Choose( m_Shown[k] );
			PlayLocalSound( uiStatic.sounds[SND_LAUNCH] );
			return true;
		}
		// clicked on the combo itself or outside: just close
		Close();
		return true;
	}

	if( !down ) return true;

	if( UI::Key::IsEscape( key ))
	{
		// first the typed text goes, then the list
		if( m_szFind[0] ) { m_szFind[0] = 0; UpdateShown(); }
		else Close();
		return true;
	}
	if( UI::Key::IsUpArrow( key )) { m_iHover = Q_max( 0, m_iHover - 1 ); }
	else if( UI::Key::IsDownArrow( key )) { m_iHover = Q_min( n - 1, m_iHover + 1 ); }
	else if( UI::Key::IsEnter( key ))
	{
		if( m_Shown.IsValidIndex( m_iHover )) Choose( m_Shown[m_iHover] );
		return true;
	}
	else if( bSearch && ( key == K_BACKSPACE || key == K_DEL ))
	{
		int len = strlen( m_szFind );
		if( len ) { m_szFind[len - 1] = 0; UpdateShown(); }
		return true;
	}
	else if( bSearch && (( key >= 'a' && key <= 'z' ) || ( key == ' ' && m_szFind[0] ) || key == '-' || key == '\'' ))
	{
		int len = strlen( m_szFind );
		if( len < (int)sizeof( m_szFind ) - 1 ) { m_szFind[len] = key; m_szFind[len + 1] = 0; UpdateShown(); }
		return true;
	}
	else if( key >= 'a' && key <= 'z' )
	{
		// a letter jumps to the next entry starting with it, like Windows lists
		for( int k = 1; k <= n; k++ )
		{
			int i = ( m_iHover + k ) % n;
			if( tolower( (unsigned char)m_Names[m_Shown[i]][0] ) == key ) { m_iHover = i; break; }
		}
	}
	else return true;

	if( m_iHover < 0 ) return true;
	if( m_iHover < m_iTop ) m_iTop = m_iHover;
	if( m_iHover >= m_iTop + rows ) m_iTop = m_iHover - rows + 1;
	return true;
}

void CSteamCombo::DrawPopup()
{
	if( !m_bOpen ) return;
	DragBar();
	int rows = Rows(), bar = BarWidth(), y = ListY();

	Box( m_ListPos.x, m_ListPos.y, m_ListSize.w, m_ListSize.h, ControlBG, true );
	if( bSearch )
	{
		int bx = m_ListPos.x + 2, by = m_ListPos.y + 2, bw = m_ListSize.w - 4;
		Box( bx, by, bw, m_iRowH, WindowBG, false );
		if( m_szFind[0] ) Text( Font(), bx + S( 4 ), by, bw - S( 8 ), m_iRowH, m_szFind, BrightText );
		else Text( Font(), bx + S( 8 ), by, bw - S( 12 ), m_iRowH, "Type to search", DimText );
		if( (int)( uiStatic.realTime / 500 ) & 1 )
			UI_FillRect( bx + S( 4 ) + ( m_szFind[0] ? TextWide( Font(), m_szFind ) + 1 : 0 ), by + S( 3 ), Q_max( 1, S( 1 )), m_iRowH - S( 6 ), BrightText );
		if( !m_Shown.Count())
			Text( Font(), m_ListPos.x + S( 8 ), y, m_ListSize.w - S( 12 ) - bar, m_iRowH, "Nothing found", DimText );
	}
	for( int r = 0; r < rows; r++ )
	{
		int k = m_iTop + r;
		if( !m_Shown.IsValidIndex( k ) || !m_Names.IsValidIndex( m_Shown[k] )) break;
		int i = m_Shown[k];
		int ry = y + r * m_iRowH;
		bool hl = k == m_iHover;
		if( hl ) UI_FillRect( m_ListPos.x + 1, ry, m_ListSize.w - 2 - bar, m_iRowH, SelectionBG );
		int tx = S( 4 );
		if( bMulti )
		{
			int bs = S( 12 ), bx = m_ListPos.x + S( 4 ), by = ry + ( m_iRowH - bs ) / 2;
			Box( bx, by, bs, bs, WindowBG, false );
			if( Marked( m_Values[i] )) Check( bx + S( 1 ), by + S( 1 ), bs - S( 2 ), BrightControl );
			tx += bs + S( 6 );
		}
		Text( Font(), m_ListPos.x + tx, ry, m_ListSize.w - tx - S( 4 ) - bar, m_iRowH, m_Names[i], hl ? BrightText : BaseText );
	}
	if( bar )
	{
		int bx = m_ListPos.x + m_ListSize.w - bar - 1, ty, th;
		UI_FillRect( bx, y, bar, rows * m_iRowH, WindowBG );
		BarThumb( ty, th );
		Box( bx, ty, bar, th, ControlBG, true );
	}
}

void CSteamCombo::Draw()
{
	const int x = m_scPos.x, y = m_scPos.y, w = m_scSize.w, h = m_scSize.h;
	bool grayed = iFlags & QMF_GRAYED;
	int bw = h; // arrow button is square

	Box( x, y, w, h, WindowBG, false );
	char fit[256];
	const char *text = bMulti ? FitText( Font(), GetText(), w - bw - S( 6 ), fit, sizeof( fit )) : GetText();
	if( grayed )
		DisabledText( Font(), x + S( 4 ), y, w - bw - S( 6 ), h, text );
	else
		Text( Font(), x + S( 4 ), y, w - bw - S( 6 ), h, text, BaseText );

	// arrow button
	int bx = x + w - bw + S( 1 ), by = y + S( 1 );
	Box( bx, by, bw - S( 2 ), h - S( 2 ), ControlBG, !m_bOpen );
	Arrow( bx + ( bw - S( 2 )) / 2, by + ( h - S( 2 )) / 2, S( 8 ), false, grayed ? BorderDark : DimText );
}

// ---------------------------------------------------------------------
// CSteamTabs

CSteamTabs::CSteamTabs()
{
	m_iActive = 0;
	iTabHeight = 24;
	bFixedTabWidth = false;
	iTabWidth = 76;
}

void CSteamTabs::AddPage( const char *name, CMenuBaseItem *page )
{
	tab_t t = { name, page };
	m_Tabs.AddToTail( t );
	if( page && m_Tabs.Count() - 1 != m_iActive )
		page->Hide();
}

void CSteamTabs::Select( int i )
{
	if( !m_Tabs.IsValidIndex( i )) return;
	m_iActive = i;
	FOR_EACH_VEC( m_Tabs, j )
	{
		if( !m_Tabs[j].page ) continue;
		if( j == i ) m_Tabs[j].page->Show();
		else m_Tabs[j].page->Hide();
	}
	_Event( QM_CHANGED );
}

int CSteamTabs::TabW( int i ) const
{
	if( bFixedTabWidth )
		return S( iTabWidth );
	// the usual padding, less when all the tabs wouldn't fit in the box (Options' 8th tab stuck out)
	int text = 0, n = m_Tabs.Count();
	FOR_EACH_VEC( m_Tabs, j ) text += TextWide( Font(), m_Tabs[j].name );
	int avail = m_scSize.w - S( 8 ) - n * S( 2 );
	int pad = n > 0 ? ( avail - text ) / n : S( 24 );
	pad = Q_max( S( 6 ), Q_min( S( 24 ), pad ));
	return TextWide( Font(), m_Tabs[i].name ) + pad;
}

int CSteamTabs::TabX( int i ) const
{
	int x = m_scPos.x + S( 4 );
	for( int j = 0; j < i; j++ )
		x += TabW( j ) + S( 2 );
	return x;
}

bool CSteamTabs::KeyDown( int key )
{
	if( !UI::Key::IsLeftMouse( key )) return false;
	int th = S( iTabHeight );
	FOR_EACH_VEC( m_Tabs, i )
	{
		if( UI_CursorInRect( TabX( i ), m_scPos.y, TabW( i ), th ))
		{
			if( i != m_iActive )
			{
				Select( i );
				PlayLocalSound( uiStatic.sounds[SND_GLOW] );
			}
			return true;
		}
	}
	return false;
}

void CSteamTabs::Draw()
{
	const int x = m_scPos.x, y = m_scPos.y, w = m_scSize.w, h = m_scSize.h;
	int th = S( iTabHeight );

	// sheet body below the tabs: raised panel
	Bevel( x, y + th - 1, w, h - th + 1, true );

	FOR_EACH_VEC( m_Tabs, i )
	{
		bool active = i == m_iActive;
		int tx = TabX( i ), tw = TabW( i );
		int ty = active ? y : y + S( 2 );
		int tH = active ? th : th - S( 2 );
		bool hover = UI_CursorInRect( tx, y, tw, th );

		UI_FillRect( tx, ty, tw, tH, ControlBG );
		// lit top/left, dark right; no bottom for the active tab (it opens into the sheet)
		int t = Q_max( 1, (int)uiStatic.scaleY );
		UI_FillRect( tx, ty, tw, t, BorderBright );
		UI_FillRect( tx, ty, t, tH, BorderBright );
		UI_FillRect( tx + tw - t, ty, t, tH, BorderDark );
		if( active )
			UI_FillRect( tx + t, y + th - 1, tw - 2 * t, Q_max( 1, S( 1 )) + 1, ControlBG );

		unsigned int col = active ? BrightControl : ( hover ? BrightText : BaseText );
		Text( Font(), tx + S( 6 ), ty, tw - S( 8 ), tH, m_Tabs[i].name, col );
	}
}

// ---------------------------------------------------------------------
// CSteamPage

void CSteamPage::Draw()
{
	CMenuItemsHolder::Draw();
}

// ---------------------------------------------------------------------
// CSteamList

int SteamUI::WheelRows( void )
{
	return EngFuncs::GetCvarFloat( "wheel_fine" ) ? 1 : 3;
}

CSteamList::CSteamList()
{
	m_iResizeCol = -1;
	m_iResizeGrabX = 0;
	szEmptyText = NULL;
	bUserMoved = false;
	bPicked = false;
	iClickCol = -1;
	iDispCols = 0;
	bCleanCells = false;
	bShowScrollBar = true;
	bFramedHintText = false;
	m_bThumbDrag = false;
	m_iThumbGrab = 0;
	iDescFirst = -1;
	m_iSecondCol = -1;
	m_bSecondAscend = true;
	m_bBodyArmed = m_bBodyDragged = false;
	m_iBodyGrabY = m_iBodyGrabTop = 0;
}

void CSteamList::ScrollTo( int top )
{
	int count = m_pModel ? m_pModel->GetRows() : 0;
	iTopItem = bound( 0, top, Q_max( 0, count - iNumRows ));
}

void CSteamList::ThumbRect( int &ty, int &th )
{
	int count = m_pModel ? m_pModel->GetRows() : 0;
	th = count > iNumRows ? Q_min( sbarSize.h, Q_max( S( 28 ), sbarSize.h * iNumRows / count )) : sbarSize.h; // (12 was hard to hit in a long list)
	ty = sbarPos.y + ( count > iNumRows ? ( sbarSize.h - th ) * iTopItem / ( count - iNumRows ) : 0 );
	// held: exactly under the pointer, not in steps of a row
	if( m_bThumbDrag && count > iNumRows )
		ty = bound( sbarPos.y, uiStatic.cursorY - m_iThumbGrab, sbarPos.y + sbarSize.h - th );
}

bool CSteamList::KeyDown( int key )
{
	bUserMoved = true;
	if( UI::Key::IsUpArrow( key ) || UI::Key::IsDownArrow( key ) || key == K_PGUP || key == K_PGDN || key == K_HOME || key == K_END )
		bPicked = true; // keys move a selection: show it
	// Windows lists: the wheel scrolls three rows and leaves the selection alone
	if( key == K_MWHEELUP || key == K_MWHEELDOWN )
	{
		ScrollTo( iTopItem + ( key == K_MWHEELUP ? -WheelRows() : WheelRows()));
		return true;
	}
	if( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ))
	{
		if( UI_CursorInRect( upArrow, arrow )) { ScrollTo( iTopItem - 1 ); return true; }
		if( UI_CursorInRect( downArrow, arrow )) { ScrollTo( iTopItem + 1 ); return true; }
		// (a little beside it counts too: a near miss picked the row there, or dragged the rows the other way)
		int miss = m_pModel && m_pModel->GetRows() > iNumRows ? S( 6 ) : 0;
		if( UI_CursorInRect( sbarPos.x - miss, sbarPos.y, sbarSize.w + miss, sbarSize.h ))
		{
			int ty, th;
			ThumbRect( ty, th );
			// beside the thumb: it jumps under the pointer and is held, like a Mac scrollbar (a page
			// per click there made a near miss with a trackpad jump around)
			bool on = uiStatic.cursorY >= ty && uiStatic.cursorY < ty + th;
			m_iThumbGrab = on ? uiStatic.cursorY - ty : th / 2;
			m_bThumbDrag = true;
			UpdateDrag();
			return true;
		}
		int edge = ResizeEdgeAt();
		if( edge >= 0 )
		{
			m_iResizeCol = edge;
			m_iResizeGrabX = uiStatic.cursorX;
			for( int i = 0; i < iDispCols; i++ ) m_flResizeStart[i] = m_Disp[i].width;
			return true;
		}
		if( UI_CursorInRect( m_scPos, headerSize ))
			return true; // sorting happens on release
	}
	// arm drag-to-scroll anywhere in the rows (touchpad): a real drag only past a threshold,
	// so a tap still falls through to select the row on release
	if( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ) && UI_CursorInRect( boxPos, boxSize ))
	{
		m_bBodyArmed = true; m_bBodyDragged = false;
		m_iBodyGrabY = uiStatic.cursorY; m_iBodyGrabTop = iTopItem;
	}
	return BaseClass::KeyDown( key );
}

bool CSteamList::MouseMove( int x, int y )
{
	if( m_iResizeCol >= 0 )
	{
		if( !g_bCursorDown ) { m_iResizeCol = -1; return true; }
		float d = ( uiStatic.cursorX - m_iResizeGrabX ) * 100.0f / Q_max( 1, S( 100 ));
		int i = m_iResizeCol;
		const float minW = 16.0f;
		if( m_Disp[i].fixed )
			m_Disp[i].width = Q_max( minW, m_flResizeStart[i] + d );     // the stretching column gives or takes the space
		else if( m_Disp[i + 1].fixed )
			m_Disp[i + 1].width = Q_max( minW, m_flResizeStart[i + 1] - d ); // widen the stretching column by narrowing the next
		return true;
	}
	UpdateDrag();
	return true;
}

// Called every frame from Draw: the menu only passes the pointer's moves to a list while the
// pointer is inside it, so a drag stopped as soon as the finger drifted past the edge (the
// scrollbar is right at the edge)
void CSteamList::UpdateDrag( void )
{
	// drag-to-scroll the rows (touchpad / no mouse): past a small threshold it becomes a real
	// drag — the content follows the finger, like a phone list; a shorter move stays a click
	if( m_bBodyArmed )
	{
		if( !g_bCursorDown ) { m_bBodyArmed = false; }
		else
		{
			int dy = uiStatic.cursorY - m_iBodyGrabY;
			if( !m_bBodyDragged && ( dy < 0 ? -dy : dy ) > S( 6 )) { m_bBodyDragged = true; bUserMoved = true; }
			if( m_bBodyDragged && m_scChSize > 0 )
				ScrollTo( m_iBodyGrabTop - dy / m_scChSize );
			if( m_bBodyDragged ) return;
		}
	}
	if( m_bThumbDrag )
	{
		bUserMoved = true;
		if( !g_bCursorDown ) { m_bThumbDrag = false; return; }
		int count = m_pModel ? m_pModel->GetRows() : 0;
		int ty, th;
		ThumbRect( ty, th );
		int range = sbarSize.h - th;
		if( range > 0 && count > iNumRows )
			ScrollTo(( uiStatic.cursorY - m_iThumbGrab - sbarPos.y ) * ( count - iNumRows ) / range );
	}
}

void CSteamList::VidInit()
{
	font = SmallFont();
	charSize = 13;
	BaseClass::VidInit();
	m_scChSize = S( 15 ); // row height (ListPanel)
	// recompute geometry for our row height
	headerSize.w = m_scSize.w;
	headerSize.h = S( 18 );
	boxPos.x = m_scPos.x;
	boxPos.y = m_scPos.y + headerSize.h;
	boxSize.w = m_scSize.w - S( 18 );
	boxSize.h = m_scSize.h - headerSize.h;
	iNumRows = Q_max( 1, ( boxSize.h - 2 ) / m_scChSize );
	arrow = Size( S( 18 ), S( 18 ));
	upArrow = Point( m_scPos.x + m_scSize.w - arrow.w, m_scPos.y );
	downArrow = Point( m_scPos.x + m_scSize.w - arrow.w, m_scPos.y + m_scSize.h - arrow.h );
	sbarPos = Point( upArrow.x, upArrow.y + arrow.h );
	sbarSize = Size( arrow.w, downArrow.y - sbarPos.y );
}

void CSteamList::SetDisplayColumn( int i, int modelColumn, const char *header, float width, bool fixed, const char *constText )
{
	if( i < 0 || i >= MAX_TABLE_COLUMNS ) return;
	m_Disp[i].model = modelColumn;
	m_Disp[i].header = header;
	m_Disp[i].width = width;
	m_Disp[i].fixed = fixed;
	m_Disp[i].constText = constText;
	if( i + 1 > iDispCols ) iDispCols = i + 1;
}

int CSteamList::DisplayWidths( int listW, int *widths )
{
	int cols = iDispCols ? iDispCols : ( m_pModel ? m_pModel->GetColumns() : 0 );
	int fixed = 0; float dyn = 0;
	for( int i = 0; i < cols; i++ )
	{
		bool f = iDispCols ? m_Disp[i].fixed : columns[i].fStaticWidth;
		float w = iDispCols ? m_Disp[i].width : columns[i].flWidth;
		if( f ) fixed += S( w ); else dyn += w;
	}
	int rest = Q_max( 0, listW - fixed );
	for( int i = 0; i < cols; i++ )
	{
		bool f = iDispCols ? m_Disp[i].fixed : columns[i].fStaticWidth;
		float w = iDispCols ? m_Disp[i].width : columns[i].flWidth;
		widths[i] = f ? S( w ) : ( dyn > 0 ? (int)( rest * w / dyn ) : 0 );
	}
	return cols;
}

// a 1-pixel-scaled frame inside the given box (UI_DrawRectangle draws the menu's thick outline
// outside the box, which turned these small icons into white blocks)
static void ThinFrame( int x, int y, int w, int h, unsigned int c )
{
	int t = Q_max( 1, S( 1 ));
	UI_FillRect( x, y, w, t, c );
	UI_FillRect( x, y + h - t, w, t, c );
	UI_FillRect( x, y, t, h, c );
	UI_FillRect( x + w - t, y, t, h, c );
}

static void DrawHeaderIcon( const char *token, int x, int y, int w, int h )
{
	int cx = x + w / 2, cy = y + h / 2, s = S( 10 );
	unsigned int c = BaseText;
	if( !strcmp( token, "#lock" ))
	{
		// padlock: an open-bottom shackle above a solid body with a keyhole
		int bw = s * 4 / 5, bh = s / 2, bx = cx - bw / 2, by = cy - bh / 2 + s / 6;
		int sw = bw * 3 / 5, sx = cx - sw / 2, sy = by - s * 2 / 5;
		ThinFrame( sx, sy, sw, s * 2 / 5 + S( 1 ), c );
		UI_FillRect( bx, by, bw, bh, c );
		UI_FillRect( cx - Q_max( 1, S( 1 )) / 2, by + bh / 3, Q_max( 1, S( 1 )), bh / 3 + 1, ControlBG );
	}
	else if( !strcmp( token, "#bots" ))
	{
		// robot head: antenna, square face, two eyes, mouth
		int hw = s * 4 / 5, hh = s * 3 / 5, hx = cx - hw / 2, hy = cy - hh / 2 + s / 8;
		int t = Q_max( 1, S( 1 ));
		UI_FillRect( cx - t / 2, hy - s / 4, t, s / 4, c );
		UI_FillRect( cx - t, hy - s / 4 - t, t * 2, t * 2, c );
		ThinFrame( hx, hy, hw, hh, c );
		int e = Q_max( 2, S( 2 ));
		UI_FillRect( hx + hw / 4 - e / 2, hy + hh / 3 - e / 2, e, e, c );
		UI_FillRect( hx + hw * 3 / 4 - e / 2, hy + hh / 3 - e / 2, e, e, c );
		UI_FillRect( hx + hw / 4, hy + hh * 2 / 3, hw / 2, t, c );
	}
	else if( !strcmp( token, "#steam" ))
	{
		// "Steam only": a round badge with an S (a plain mark, not Valve's logo)
		int r = s / 2 + S( 1 );
		for( int dy = -r; dy <= r; dy++ )
		{
			int half = (int)sqrtf( (float)( r * r - dy * dy ));
			UI_FillRect( cx - half, cy + dy, half * 2 + 1, 1, c );
		}
		Text( SmallFont(), cx - r, cy - r, r * 2 + 1, r * 2 + 1, "S", ControlBG, QM_CENTER );
	}
	else if( !strcmp( token, "#secure" ))
	{
		for( int i = 0; i < s; i++ )
		{
			int half = ( i < s / 2 ) ? s / 2 : s / 2 - ( i - s / 2 );
			UI_FillRect( cx - half, cy - s / 2 + i, half * 2, 1, c );
		}
	}
}

static const char *CleanCell( const char *in, char *buf, size_t size )
{
	if( !in ) return in;
	const char *bs = strchr( in, '\\' );
	if( bs )
	{
		snprintf( buf, size, "%.*s / %s", (int)( bs - in ), in, bs + 1 );
		return buf;
	}
	size_t len = strlen( in );
	if( len > 3 && !strcmp( in + len - 3, " ms" ))
	{
		snprintf( buf, size, "%.*s", (int)( len - 3 ), in );
		return buf;
	}
	return in;
}

bool CSteamList::CellAtCursor( int &row, int &col )
{
	row = col = -1;
	if( !m_pModel || !UI_CursorInRect( boxPos, boxSize ) || UI_CursorInRect( sbarPos, sbarSize ))
		return false;
	row = iTopItem + ( uiStatic.cursorY - boxPos.y ) / Q_max( 1, m_scChSize );
	if( row >= m_pModel->GetRows()) { row = -1; return false; }
	int widths[MAX_TABLE_COLUMNS];
	int cols = DisplayWidths( m_scSize.w - arrow.w, widths );
	int cx = m_scPos.x;
	for( int i = 0; i < cols; i++ )
	{
		if( uiStatic.cursorX >= cx && uiStatic.cursorX < cx + widths[i] ) { col = i; break; }
		cx += widths[i];
	}
	return true;
}

bool CSteamList::KeyUp( int key )
{
	bUserMoved = true; // the row under the mouse is selected on release
	bool rowClick = false;
	if( UI::Key::IsLeftMouse( key ) && ( m_bBodyDragged || m_bBodyArmed ))
	{
		bool dragged = m_bBodyDragged;
		m_bBodyArmed = m_bBodyDragged = false;
		if( dragged ) return true; // a drag-scroll, not a click: don't select or sort
	}
	if( UI::Key::IsLeftMouse( key ) && m_iResizeCol < 0 && !m_bThumbDrag && UI_CursorInRect( boxPos, boxSize ) &&
		m_pModel && iTopItem + ( uiStatic.cursorY - boxPos.y ) / Q_max( 1, m_scChSize ) < m_pModel->GetRows())
	{
		bPicked = true; // a click on a row (not the scrollbar / header / empty space)
		rowClick = !UI_CursorInRect( sbarPos, sbarSize );
		int widths[MAX_TABLE_COLUMNS];
		int cols = DisplayWidths( m_scSize.w - arrow.w, widths );
		int cx = m_scPos.x;
		iClickCol = -1;
		for( int i = 0; i < cols; i++ )
		{
			if( uiStatic.cursorX >= cx && uiStatic.cursorX < cx + widths[i] ) { iClickCol = i; break; }
			cx += widths[i];
		}
	}
	if( rowClick && onRowClick )
	{
		iScrollBarSliding = false;
		bool r = BaseClass::KeyUp( key ); // selects the row first
		onRowClick( this );
		return r;
	}
	if( UI::Key::IsLeftMouse( key ) && m_iResizeCol >= 0 )
	{
		m_iResizeCol = -1;
		return true; // a resize, not a click on the header (no sorting)
	}
	if( UI::Key::IsLeftMouse( key ))
	{
		bool wasDrag = m_bThumbDrag;
		m_bThumbDrag = false;
		iScrollBarSliding = false;
		// arrows and the scrollbar were handled on press (the base table would jump 5 rows here)
		if( wasDrag || UI_CursorInRect( upArrow, arrow ) || UI_CursorInRect( downArrow, arrow ) || UI_CursorInRect( sbarPos, sbarSize ))
			return true;
	}
	if( UI::Key::IsLeftMouse( key ) && FBitSet( iFlags, QMF_HASMOUSEFOCUS ) && UI_CursorInRect( m_scPos, headerSize ))
	{
		iScrollBarSliding = false;
		if( !bAllowSorting || !m_pModel ) return true;
		int widths[MAX_TABLE_COLUMNS];
		int cols = DisplayWidths( m_scSize.w - arrow.w, widths );
		int cx = m_scPos.x;
		for( int i = 0; i < cols; i++ )
		{
			int cw = ( i == cols - 1 ) ? m_scPos.x + m_scSize.w - arrow.w - cx : widths[i];
			if( UI_CursorInRect( cx, m_scPos.y, cw, headerSize.h ))
			{
				int mc = iDispCols ? m_Disp[i].model : i;
				if( mc >= 0 )
				{
					// Shift+click: a second sort (again: turned round, once more: gone). A plain click
					// on one of the two turns it round, on another column: sorted by that alone
					bool first = mc != iDescFirst;
					if( EngFuncs::KEY_IsDown( K_SHIFT ) && GetSortingColumn() != -1 && GetSortingColumn() != mc &&
						( m_iSecondCol != mc ? SetSecondSort( mc, first ) :
						m_bSecondAscend == first ? SetSecondSort( mc, !first ) : SetSecondSort( -1 ))) ;
					else if( GetSortingColumn() == mc ) SwapOrder();
					else if( m_iSecondCol == mc ) SetSecondSort( mc, !m_bSecondAscend );
					else { SetSecondSort( -1 ); SetSortingColumn( mc, first ); }
					if( !bPicked ) { SetTopItem( 0 ); bUserMoved = true; } // a new order: show its start
					_Event( QM_CHANGED );
					PlayLocalSound( uiStatic.sounds[SND_GLOW] );
				}
				break;
			}
			cx += cw;
		}
		return true;
	}
	return BaseClass::KeyUp( key );
}

bool CSteamList::SetSecondSort( int column, bool ascend )
{
	if( !m_pModel || !m_pModel->SecondSort( column, ascend )) { m_iSecondCol = -1; return false; }
	bool changed = column != m_iSecondCol || ascend != m_bSecondAscend;
	m_iSecondCol = column;
	m_bSecondAscend = ascend;
	if( changed && GetSortingColumn() != -1 ) SetSortingColumn( GetSortingColumn(), IsAscend());
	return true;
}

void CSteamList::Draw()
{
	UpdateDrag();
	const int x = m_scPos.x, y = m_scPos.y, w = m_scSize.w, h = m_scSize.h;
	int count = m_pModel ? m_pModel->GetRows() : 0;
	int listW = w - arrow.w;

	// the model can shrink between frames (server list refresh / spam filter):
	// keep the scroll position and selection inside it
	if( iTopItem > count - iNumRows ) iTopItem = count - iNumRows;
	if( iTopItem < 0 ) iTopItem = 0;
	if( iCurItem >= count ) iCurItem = count - 1;

	Box( x, y, w, h, WindowBG, false );

	int widths[MAX_TABLE_COLUMNS];
	int cols = DisplayWidths( listW, widths );
	const char *hoverTip = NULL;

	// header buttons
	{
		int cx = x;
		for( int i = 0; i < cols; i++ )
		{
			int cw = ( i == cols - 1 ) ? x + listW - cx : widths[i];
			Box( cx, y, cw, headerSize.h, ControlBG, true );
			const char *t = iDispCols ? m_Disp[i].header : szHeaderTexts[i];
			int mc = iDispCols ? m_Disp[i].model : i;
			// the sorted columns are marked: yellow text, an arrow and a yellow line under the header;
			// with two, 1 and 2 tell which comes first
			bool two = m_iSecondCol != -1;
			int rank = mc < 0 ? 0 : mc == m_iSortingColumn ? 1 : mc == m_iSecondCol ? 2 : 0;
			bool icon = t && t[0] == '#' && ( !strcmp( t, "#lock" ) || !strcmp( t, "#bots" ) || !strcmp( t, "#secure" ) || !strcmp( t, "#steam" ));
			if( icon )
			{
				DrawHeaderIcon( t, cx, y, cw, headerSize.h );
				if( UI_CursorInRect( cx, y, cw, headerSize.h ))
					hoverTip = !strcmp( t, "#lock" ) ? "Password protected" : !strcmp( t, "#bots" ) ? "Has bots" :
						!strcmp( t, "#steam" ) ? "Steam only: you need Steam login (Options > Extras) to join" : "Anti-cheat (VAC secured)";
			}
			else
			{
				char fit[256];
				int avail = cw - ( rank ? S( two ? 21 : 18 ) : S( 8 ));
				Text( SmallFont(), cx + S( 4 ), y, avail, headerSize.h, FitText( SmallFont(), t, avail, fit, sizeof( fit )), rank ? BrightControl : BaseText );
				if( rank )
				{
					Arrow( cx + cw - S( two ? 6 : 8 ), y + headerSize.h / 2, S( 7 ), rank == 1 ? m_bAscend : m_bSecondAscend, BrightControl );
					if( two ) Text( SmallFont(), cx + cw - S( 17 ), y, S( 8 ), headerSize.h, rank == 1 ? "1" : "2", BrightControl );
				}
				else if( iDescFirst != -1 && !two && mc >= 0 && UI_CursorInRect( cx, y, cw, headerSize.h ))
					hoverTip = "Shift+click: sort by this column too";
			}
			if( rank )
				UI_FillRect( cx + S( 2 ), y + headerSize.h - S( 3 ), cw - S( 4 ), Q_max( 1, S( 2 )), BrightControl );
			cx += cw;
		}
		if( !cols )
			Box( x, y, listW, headerSize.h, ControlBG, true );
	}

	// rows
	int rowH = m_scChSize;
	int ry = boxPos.y + 1;
	UI::Scissor::PushScissor( Point( x + 1, boxPos.y ), Size( listW - 2, boxSize.h - 1 ));
	for( int r = 0; r < iNumRows; r++ )
	{
		int i = iTopItem + r;
		if( i >= count ) break;
		bool sel = bPicked && i == iCurItem;
		if( sel )
			UI_FillRect( x + 1, ry, listW - 2, rowH, SelectionBG );

		int cx = x;
		for( int c = 0; c < cols; c++ )
		{
			int cw = ( c == cols - 1 ) ? x + listW - cx : widths[c];
			int mc = iDispCols ? m_Disp[c].model : c;
			unsigned int col = sel ? BrightText : BaseText;
			if( mc < 0 )
			{
				if( m_Disp[c].constText )
				{
					char fit[256];
					Text( SmallFont(), cx + S( 4 ), ry, cw - S( 6 ), rowH, FitText( SmallFont(), m_Disp[c].constText, cw - S( 6 ), fit, sizeof( fit )), col );
				}
			}
			else
			{
				const char *cell = m_pModel->GetCellText( i, mc );
				ECellType type = m_pModel->GetCellType( i, mc );
				if( type != CELL_TEXT )
				{
					if( cell && *cell )
					{
						int is = Q_min( cw, rowH ) - S( 4 );
						UI_DrawPic( cx + ( cw - is ) / 2, ry + ( rowH - is ) / 2, is, is, uiColorWhite, cell, QM_DRAWTRANS );
					}
				}
				else if( cell && ( !strcmp( cell, "#bots" ) || !strcmp( cell, "#secure" ) || !strcmp( cell, "#steam" )))
				{
					DrawHeaderIcon( cell, cx, ry, cw, rowH ); // same icons as the column headers
					if( !strcmp( cell, "#steam" ) && UI_CursorInRect( cx, ry, cw, rowH ))
						hoverTip = "Steam only: you need Steam login (Options > Extras) to join";
				}
				else
				{
					char buf[256];
					if( bCleanCells ) cell = CleanCell( cell, buf, sizeof( buf ));
					// truncate with "..." like VGUI's ListPanel
					char fit[256];
					Q_strncpy( fit, cell ? cell : "", sizeof( fit ));
					int avail = cw - S( 6 );
					if( TextWide( SmallFont(), fit ) > avail )
					{
						int len = strlen( fit );
						while( len > 0 )
						{
							len--;
							while( len > 0 && ( fit[len] & 0xC0 ) == 0x80 ) len--; // utf-8 boundary
							fit[len] = 0;
							char tmp[260];
							snprintf( tmp, sizeof( tmp ), "%s...", fit );
							if( TextWide( SmallFont(), tmp ) <= avail )
							{
								Q_strncpy( fit, tmp, sizeof( fit ));
								break;
							}
						}
					}
					Text( SmallFont(), cx + S( 4 ), ry, cw - S( 6 ), rowH, fit, col );
				}
			}
			cx += cw;
		}
		ry += rowH;
	}
	UI::Scissor::PopScissor();

	if( count == 0 && szEmptyText )
		Text( Font(), x + S( 8 ), boxPos.y + S( 6 ), listW - S( 16 ), S( 20 ), szEmptyText, BaseText );

	// scrollbar
	Box( upArrow.x, upArrow.y, arrow.w, arrow.h, ControlBG, true );
	Arrow( upArrow.x + arrow.w / 2, upArrow.y + arrow.h / 2, S( 8 ), true, DimText );
	UI_FillRect( sbarPos.x, sbarPos.y, sbarSize.w, sbarSize.h, ControlDarkBG );
	Box( downArrow.x, downArrow.y, arrow.w, arrow.h, ControlBG, true );
	Arrow( downArrow.x + arrow.w / 2, downArrow.y + arrow.h / 2, S( 8 ), false, DimText );
	if( m_bThumbDrag && !g_bCursorDown )
		m_bThumbDrag = false;
	if( count > iNumRows )
	{
		int ty, th;
		ThumbRect( ty, th );
		Box( sbarPos.x, ty, sbarSize.w, th, ControlBG, true );
	}

	// what the header icons mean, shown while the mouse is over one (like a Windows tooltip)
	if( hoverTip && m_iResizeCol < 0 )
	{
		int tw = TextWide( SmallFont(), hoverTip ) + S( 10 ), th = S( 18 );
		int tx = Q_min( uiStatic.cursorX + S( 12 ), ScreenWidth - tw - 2 ), ty = uiStatic.cursorY + S( 18 );
		UI_FillRect( tx, ty, tw, th, ControlDarkBG );
		ThinFrame( tx, ty, tw, th, BorderBright );
		Text( SmallFont(), tx + S( 5 ), ty, tw - S( 10 ), th, hoverTip, BrightText );
	}
}

int CSteamList::ResizeEdgeAt( void )
{
	if( !iDispCols || !UI_CursorInRect( m_scPos, headerSize )) return -1;
	int widths[MAX_TABLE_COLUMNS];
	int cols = DisplayWidths( m_scSize.w - arrow.w, widths );
	int cx = m_scPos.x, grab = Q_max( 3, S( 4 ));
	for( int i = 0; i < cols - 1; i++ )
	{
		cx += widths[i];
		if( abs( uiStatic.cursorX - cx ) <= grab )
		{
			// only edges that can move: a fixed column, or the stretching one next to a fixed one
			if( m_Disp[i].fixed || m_Disp[i + 1].fixed ) return i;
			return -1;
		}
	}
	return -1;
}

// ---------------------------------------------------------------------
// CSteamMessageBox

CSteamMessageBox::CSteamMessageBox() : BaseClass( "SteamMessageBox" )
{
	bModalDim = false;
	m_bOneButton = false;
	SetDialogSize( 330, 140 );
	ok.szName = "OK";
	cancel.szName = "Cancel";
}

void CSteamMessageBox::SetButtons( const char *okText, const char *cancelText )
{
	ok.szName = okText;
	if( cancelText ) cancel.szName = cancelText;
	m_bOneButton = cancelText == NULL;
}

void CSteamMessageBox::_Init()
{
	message.bWrap = true;
	message.SetRect( 20, 40, m_iW - 40, Q_max( 52, m_iH - 96 )); // taller boxes: more text
	AddItem( message );

	ok.onReleased.pExtra = this;
	SET_EVENT_MULTI( ok.onReleased,
	{
		CSteamMessageBox *self = (CSteamMessageBox *)pExtra;
		self->Hide();
		self->onPositive( self );
	});
	cancel.onReleased.pExtra = this;
	SET_EVENT_MULTI( cancel.onReleased,
	{
		CSteamMessageBox *self = (CSteamMessageBox *)pExtra;
		self->OnClose();
	});

	AddItem( ok );
	if( !m_bOneButton )
		AddItem( cancel );
	if( !(bool)onPositive ) onPositive = CEventCallback::NoopCb;
	if( !(bool)onNegative ) onNegative = CEventCallback::NoopCb;
}

void CSteamMessageBox::_VidInit()
{
	if( message.numSections )
	{
		// as tall as the text needs (it differs by language), at most the screen's height
		VidInitFonts();
		int unit = Q_max( 1, S( 1000 ));
		int w, need;
		// text too tall for the screen in this language: make the box wider instead of letting the
		// text run under the buttons
		for( ;; )
		{
			w = m_iW - 40;
			need = (int)((long long)message.Layout( 0, 0, S( w ), false ) * 1000 / unit ) + 8;
			if( 40 + need + 52 <= 740 || m_iW >= 980 ) break;
			m_iW = Q_min( 980, m_iW + 60 );
		}
		m_iH = Q_min( 40 + need + 52, 740 );
		message.SetRect( 20, 40, w, m_iH - 92 );
	}
	BaseClass::_VidInit();
	int bw = Q_max( 72, TextWide( Font(), ok.szName ) / Q_max( 1.0f, uiStatic.scaleY ) + 24 );
	int cw = Q_max( 72, TextWide( Font(), cancel.szName ) / Q_max( 1.0f, uiStatic.scaleY ) + 24 );
	if( m_bOneButton )
		ok.SetRect( m_iW - bw - 16, m_iH - 40, bw, 24 );
	else
	{
		cancel.SetRect( m_iW - cw - 16, m_iH - 40, cw, 24 );
		ok.SetRect( m_iW - cw - 16 - 8 - bw, m_iH - 40, bw, 24 );
	}
	ok.bDefault = true;
}

void CSteamMessageBox::OnClose()
{
	Hide();
	onNegative( this );
}

bool CSteamMessageBox::KeyDown( int key )
{
	if( UI::Key::IsEnter( key ) && !g_pSteamPopup )
	{
		Hide();
		onPositive( this );
		return true;
	}
	return BaseClass::KeyDown( key );
}
