/*
SteamOptions.cpp -- Steam CS 1.6 "Options" dialog (GameUI OptionsDialog look-alike)
Page layouts follow valve/resource/OptionsSub*.res and cstrike/resource/OptionsSubMultiplayer.res

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
*/
#include "SteamUI.h"
#include "KbActListModel.h"
#include "BMPUtils.h"
#include "keydefs.h"
#include "utlvector.h"

using namespace SteamUI;

void UI_SteamMPAdvanced_Menu( void );

static const int OPT_W = 532;
static const int OPT_H = 444;
static const int PAGE_X = 10;
static const int PAGE_Y = 58;
// the Multiplayer and Extras tabs' window: wider for a third column (Multiplayer: the weapon in your
// hands; Extras: the picture, kill messages and radar), taller for the crosshair's shape / Extras's groups
static const int CUSTOM_EXTRA_W = 226;
static const int CUSTOM_EXTRA_H = 132; // Extras: its two columns of boxes
static const int MULTI_EXTRA_H = 84;   // Multiplayer
static const int EXTRAS_MORE_W = 30;   // Extras: a little wider again (its right column)
#define MAC_PORT_VERSION "1.4"         // shown in About (the GitHub release)
static const int CUSTOM_TAB = 7;
static const int MULTI_TAB = 0;
static const int VIDEO_TAB = 4;

// spray colors of the GoldSrc GameUI (OptionsSubMultiplayer)
static const struct { const char *name; int r, g, b; } s_LogoColors[] =
{
	{ "#Valve_Orange",    255, 120, 24 },
	{ "#Valve_Yellow",    225, 180, 24 },
	{ "#Valve_Blue",        0,  60, 255 },
	{ "#Valve_Ltblue",      0, 167, 255 },
	{ "#Valve_Green",       0, 167,   0 },
	{ "#Valve_Red",       255,  43,   0 },
	{ "#Valve_Brown",     123,  73,   0 },
	{ "#Valve_Ltgray",    100, 100, 100 },
	{ "#Valve_Dkgray",     36,  36,  36 },
};

static const struct { const char *name; const char *fallback; const char *value; } s_CrosshairColors[] =
{
	{ "#Cstrike_Green",  "Green",      "50 250 50" },
	{ "#Cstrike_Red",    "Red",        "250 50 50" },
	{ "#Cstrike_Blue",   "Blue",       "50 50 250" },
	{ "#Cstrike_Yellow", "Yellow",     "250 250 50" },
	{ "#Cstrike_Ltblue", "Light blue", "50 250 250" },
};

extern "C" bool Mac_PickSprayImage( char *outName, size_t nameSize, void **outPng, int *outLen ); // MOTDWeb.mm

static const char *Loc( const char *token, const char *fallback )
{
	const char *s = L( token[0] == '#' ? token + 1 : token );
	if( !s || !*s || !strcmp( s, token[0] == '#' ? token + 1 : token ))
		return fallback;
	return s;
}

// ---------------------------------------------------------------------
class CSteamKeysModel : public CMenuKbActListModel
{
public:
	CSteamKeysModel() : CMenuKbActListModel( VIEW_BINDINGS ) { pOwner = NULL; szFilter[0] = 0; iCaptureLine = -1; iCaptureSlot = 0; }
	int iCaptureLine, iCaptureSlot; // the cell waiting for a key (-1 none)
	const char *GetCellText( int line, int column ) override
	{
		if( line == iCaptureLine && column == iCaptureSlot + 1 )
			return "> press a key <";
		return CMenuKbActListModel::GetCellText( line, column );
	}
	CMenuBaseItem *pOwner; // the list: its dialog runs onActivate / onDelete
	char szFilter[64];     // the Find box: actions (or key names) containing this
	// which of an action's two keys is its "Key" (the rest is "Alternate"): the player's choice
	// is kept, not the order of the key numbers (an Alternate set to A jumped into the Key column)
	struct pref_t { char bind[64]; int key; };
	static CUtlVector<pref_t> &Prefs() { static CUtlVector<pref_t> p; return p; }
	static void SetPreferred( const char *bind, int key )
	{
		FOR_EACH_VEC( Prefs(), i ) if( !stricmp( Prefs()[i].bind, bind )) { Prefs()[i].key = key; return; }
		pref_t p; Q_strncpy( p.bind, bind, sizeof( p.bind )); p.key = key; Prefs().AddToTail( p );
	}
	static int Preferred( const char *bind )
	{
		FOR_EACH_VEC( Prefs(), i ) if( !stricmp( Prefs()[i].bind, bind )) return Prefs()[i].key;
		return -1;
	}
	static void Plain( const char *in, char *out, int size ) // the label without colour codes, lower case
	{
		int n = 0;
		for( ; *in && n < size - 1; in++ )
		{
			if( *in == '^' && in[1] >= '0' && in[1] <= '9' ) { in++; continue; }
			out[n++] = ( *in >= 'A' && *in <= 'Z' ) ? *in + 32 : *in;
		}
		out[n] = 0;
	}
	// like the Steam list: keyboard and mouse keys only (controller buttons are
	// bound in controller.cfg and would otherwise hide the real keys), plain names
	void Update() override
	{
		CMenuKbActListModel::Update();
		FOR_EACH_VEC( entries, i )
		{
			entry_t &e = entries[i];
			if( !e.bind[0] ) continue;
			int found = 0, k[2] = { -1, -1 };
			for( int key = 0; key < 256 && found < 2; key++ )
			{
				if( key >= K_JOY1 && key <= K_AUX32 ) continue;
				const char *b = EngFuncs::KEY_GetBinding( key );
				if( b && !stricmp( b, e.bind )) k[found++] = key;
			}
			if( k[1] >= 0 && Preferred( e.bind ) == k[1] ) { int t = k[0]; k[0] = k[1]; k[1] = t; }
			FormatSteamKey( k[0], e.first, sizeof( e.first ));
			FormatSteamKey( k[1], e.second, sizeof( e.second ));
			e.pad[0] = k[0]; e.pad[1] = k[1];
		}
		// kb_act.lst's "=====" rows around each heading: the heading alone reads cleaner
		for( int i = entries.Count() - 1; i >= 0; i-- )
		{
			if( entries[i].bind[0] ) continue;
			char d[128]; Plain( entries[i].display, d, sizeof( d ));
			const char *c = d; while( *c == '=' || *c == ' ' ) c++;
			if( !*c ) entries.Remove( i );
		}
		if( szFilter[0] )
		{
			char f[64]; Plain( szFilter, f, sizeof( f ));
			for( int i = entries.Count() - 1; i >= 0; i-- )
			{
				entry_t &e = entries[i];
				if( !e.bind[0] ) continue;
				char d[128], k1[24], k2[24];
				Plain( e.display, d, sizeof( d )); Plain( e.first, k1, sizeof( k1 )); Plain( e.second, k2, sizeof( k2 ));
				if( !strstr( d, f ) && strcmp( k1, f ) && strcmp( k2, f ) && !strstr( e.bind, f ))
					entries.Remove( i );
			}
			// headings with nothing left under them go too
			for( int i = entries.Count() - 1; i >= 0; i-- )
				if( !entries[i].bind[0] && ( i + 1 >= entries.Count() || !entries[i + 1].bind[0] ))
					entries.Remove( i );
		}
	}
	static void FormatSteamKey( int key, char *out, size_t size )
	{
		out[0] = 0;
		if( key < 0 ) return;
		const char *s = EngFuncs::KeynumToString( key );
		if( !s || !strcmp( s, "<OUT OF RANGE>" )) return;
		if( key == '`' ) s = "` / \xc2\xa7"; // the § key on Mac ISO keyboards
		// names people know (the engine's are MOUSE1, MWHEELUP...)
		static const struct { const char *eng, *nice; } names[] =
		{
			{ "MOUSE1", "Mouse left" }, { "MOUSE2", "Mouse right" }, { "MOUSE3", "Mouse middle" },
			{ "MOUSE4", "Mouse 4" }, { "MOUSE5", "Mouse 5" }, { "MWHEELUP", "Wheel up" }, { "MWHEELDOWN", "Wheel down" },
			{ "ALT", "ALT / OPTION" }, { "FN", "fn" }, { "SPACE", "SPACE" },
		};
		for( size_t i = 0; i < V_ARRAYSIZE( names ); i++ )
			if( !stricmp( s, names[i].eng )) { Q_strncpy( out, names[i].nice, size ); return; }
		int n = 0;
		for( ; s[n] && n < (int)size - 1; n++ ) out[n] = ( s[n] >= 'a' && s[n] <= 'z' ) ? s[n] - 32 : s[n];
		out[n] = 0;
	}
	void OnActivateEntry( int line ) override;
	void OnDeleteEntry( int line ) override;
	CEventCallback onActivate, onDelete;
};

void CSteamKeysModel::OnActivateEntry( int line ) { if( onActivate && pOwner ) onActivate( pOwner ); }
void CSteamKeysModel::OnDeleteEntry( int line ) { if( onDelete && pOwner ) onDelete( pOwner ); }

// "press a key" capture box
class CSteamKeyGrab : public CSteamMessageBox
{
public:
	CSteamKeyGrab() { SetButtons( "Cancel", NULL ); }
	bool KeyDown( int key ) override
	{
		// any key or mouse button (except escape / console) becomes the binding
		if( key == K_ESCAPE || UI::Key::IsConsole( key ))
		{
			Hide();
			return true;
		}
		if( UI::Key::IsLeftMouse( key ) && ok.IsHovered())
		{
			Hide();
			return true;
		}
		Hide();
		onKey( key );
		return true;
	}
	bool KeyUp( int key ) override { return true; }
	void ( *onKey )( int key );
};

// a game-like background for the crosshair / HUD color previews (de_dust: sky over a sand wall),
// so the color is judged against what it is seen on in a game
static void SceneBackground( int x, int y, int w, int h )
{
	const int bands = 24;
	for( int i = 0; i < bands; i++ )
	{
		float f = ( i + 0.5f ) / bands;
		int r, g, b;
		if( f < 0.45f ) { float k = f / 0.45f; r = 96 + (int)( 40 * k ); g = 124 + (int)( 30 * k ); b = 150 + (int)( 20 * k ); }
		else { float k = ( f - 0.45f ) / 0.55f; r = 170 - (int)( 60 * k ); g = 140 - (int)( 50 * k ); b = 96 - (int)( 40 * k ); }
		int y0 = y + h * i / bands, y1 = y + h * ( i + 1 ) / bands;
		UI_FillRect( x, y0, w, y1 - y0, PackRGBA( r, g, b, 255 ));
	}
	Bevel( x, y, w, h, false );
}

// crosshair preview (CS 1.6 cl_crosshair_* look)
class CCrosshairPreview : public CMenuBaseItem
{
public:
	CCrosshairPreview() { iFlags |= QMF_INACTIVE; r = 50; g = 250; b = 50; sizeIdx = 0; translucent = true; }
	void Draw() override
	{
		SceneBackground( m_scPos.x, m_scPos.y, m_scSize.w, m_scSize.h );
		int cx = m_scPos.x + m_scSize.w / 2, cy = m_scPos.y + m_scSize.h / 2;
		static const int gaps[] = { 5, 4, 5, 7 }; // auto, small, medium, large
		static const int lens[] = { 6, 5, 6, 8 };
		int gap = S( gaps[sizeIdx] ), len = S( lens[sizeIdx] ), t = Q_max( 1, S( 1 ));
		unsigned int col = PackRGBA( r, g, b, translucent ? 160 : 255 );
		UI_FillRect( cx - gap - len, cy, len, t, col );
		UI_FillRect( cx + gap, cy, len, t, col );
		UI_FillRect( cx, cy - gap - len, t, len, col );
		UI_FillRect( cx, cy + gap, t, len, col );
	}
	int r, g, b, sizeIdx;
	bool translucent;
};

// the crosshair's own shape (client xhair_*), in the crosshair preview's place when it is on,, drawn like the game draws it (sizes for a 480 high
// picture, here 2.25x: a 1080 screen)
class COwnCrosshairPreview : public CMenuBaseItem
{
public:
	COwnCrosshairPreview() { iFlags |= QMF_INACTIVE; r = 50; g = 250; b = 50; a = 255; size = 4; gap = 0; thick = 0; dot = tshape = pad = on = false; }
	void Draw() override
	{
		SceneBackground( m_scPos.x, m_scPos.y, m_scSize.w, m_scSize.h );
		if( !on ) return;
		int cx = m_scPos.x + m_scSize.w / 2, cy = m_scPos.y + m_scSize.h / 2;
		// sizes of a 1080 screen (2.25x a 480 high one), smaller if it would not fit the box
		float k = Q_min( S( 100 ) / 100.0f * 2.25f, ( Q_min( m_scSize.w, m_scSize.h ) / 2.0f - 2 ) / ( 4 + Q_max( 0.0f, gap ) + size + 1 ));
		int gp = (int)rintf(( 4 + gap ) * k ), len = (int)rintf( size * k ), t = Q_max( 1, (int)rintf( thick * k ));
		int l = cx - gp - t / 2, rt = l + 2 * gp + t, tp = cy - gp - t / 2, bt = tp + 2 * gp + t;
		int x0 = cx - t / 2, y0 = cy - t / 2;
		if( dot ) Part( x0, y0, t, t );
		if( !tshape ) Part( x0, tp - len, t, len );
		Part( x0, bt, t, len );
		Part( l - len, y0, len, t );
		Part( rt, y0, len, t );
	}
	int r, g, b, a;
	float size, gap, thick;
	bool dot, tshape, pad, on;
private:
	void Part( int x, int y, int w, int h )
	{
		if( w <= 0 || h <= 0 ) return;
		if( pad )
		{
			unsigned int c = PackRGBA( 0, 0, 0, a );
			UI_FillRect( x - 1, y - 1, w + 2, 1, c ); UI_FillRect( x - 1, y + h, w + 2, 1, c );
			UI_FillRect( x - 1, y, 1, h, c ); UI_FillRect( x + w, y, 1, h, c );
		}
		UI_FillRect( x, y, w, h, PackRGBA( r, g, b, a ));
	}
};

// spray preview
// ---------------------------------------------------------------------
// color picker (spray and crosshair colors): saturation / brightness square, hue bar, ready colors,
// the color as #RRGGBB; drag in the square or the bar
static void HSVtoRGB( float h, float s, float v, int &r, int &g, int &b )
{
	h = h - floorf( h );
	float c = v * s, x = c * ( 1.0f - fabsf( fmodf( h * 6.0f, 2.0f ) - 1.0f )), m = v - c;
	float rf, gf, bf;
	switch( (int)( h * 6.0f ) % 6 )
	{
	case 0: rf = c; gf = x; bf = 0; break;
	case 1: rf = x; gf = c; bf = 0; break;
	case 2: rf = 0; gf = c; bf = x; break;
	case 3: rf = 0; gf = x; bf = c; break;
	case 4: rf = x; gf = 0; bf = c; break;
	default: rf = c; gf = 0; bf = x; break;
	}
	r = (int)(( rf + m ) * 255 + 0.5f ); g = (int)(( gf + m ) * 255 + 0.5f ); b = (int)(( bf + m ) * 255 + 0.5f );
}

static void RGBtoHSV( int r, int g, int b, float &h, float &s, float &v )
{
	float rf = r / 255.0f, gf = g / 255.0f, bf = b / 255.0f;
	float mx = Q_max( rf, Q_max( gf, bf )), mn = Q_min( rf, Q_min( gf, bf )), d = mx - mn;
	v = mx;
	s = mx > 0 ? d / mx : 0;
	if( d <= 0 ) { h = 0; return; }
	if( mx == rf ) h = fmodf(( gf - bf ) / d, 6.0f );
	else if( mx == gf ) h = ( bf - rf ) / d + 2.0f;
	else h = ( rf - gf ) / d + 4.0f;
	h /= 6.0f;
	if( h < 0 ) h += 1.0f;
}

class CColorArea : public CMenuBaseItem
{
public:
	CColorArea() { h = 0.33f; sat = 0.8f; val = 1.0f; m_iDrag = 0; onChange = NULL; pOwner = NULL; }
	enum { SQ = 200, BAR = 20, GAP = 12, SW = 22 }; // layout units
	static const int NUM_SWATCH = 12;
	static const unsigned char swatch[NUM_SWATCH][3];

	void GetRGB( int &r, int &g, int &b ) const { HSVtoRGB( h, sat, val, r, g, b ); }
	void SetRGB( int r, int g, int b ) { RGBtoHSV( r, g, b, h, sat, val ); }

	bool KeyDown( int key ) override
	{
		if( !UI::Key::IsLeftMouse( key )) return CMenuBaseItem::KeyDown( key );
		int x = uiStatic.cursorX, y = uiStatic.cursorY;
		if( In( x, y, 0, 0, SQ, SQ )) m_iDrag = 1;
		else if( In( x, y, SQ + GAP, 0, BAR, SQ )) m_iDrag = 2;
		else
		{
			for( int i = 0; i < NUM_SWATCH; i++ )
				if( In( x, y, i * ( SW + 4 ), SQ + GAP, SW, SW ))
				{
					SetRGB( swatch[i][0], swatch[i][1], swatch[i][2] );
					Changed();
					return true;
				}
			return CMenuBaseItem::KeyDown( key );
		}
		Track();
		return true;
	}
	bool KeyUp( int key ) override
	{
		if( UI::Key::IsLeftMouse( key ) && m_iDrag ) { Track(); m_iDrag = 0; return true; }
		return CMenuBaseItem::KeyUp( key );
	}
	void Draw() override
	{
		if( m_iDrag ) Track();
		int x0 = m_scPos.x, y0 = m_scPos.y, sq = S( SQ ), bar = S( BAR ), gap = S( GAP );

		// square: x = saturation, y = brightness, in 32 x 32 cells
		const int N = 32;
		for( int j = 0; j < N; j++ )
			for( int i = 0; i < N; i++ )
			{
				int r, g, b;
				HSVtoRGB( h, ( i + 0.5f ) / N, 1.0f - ( j + 0.5f ) / N, r, g, b );
				int cx = x0 + sq * i / N, cy = y0 + sq * j / N;
				UI_FillRect( cx, cy, x0 + sq * ( i + 1 ) / N - cx, y0 + sq * ( j + 1 ) / N - cy, PackRGBA( r, g, b, 255 ));
			}
		Bevel( x0, y0, sq, sq, false );
		int mx = x0 + (int)( sat * sq ), my = y0 + (int)(( 1.0f - val ) * sq ), k = S( 5 );
		UI_DrawRectangleExt( mx - k, my - k, k * 2, k * 2, 0xFF000000, 2 );
		UI_DrawRectangleExt( mx - k + 2, my - k + 2, k * 2 - 4, k * 2 - 4, 0xFFFFFFFF, 1 );

		// hue bar
		int bx = x0 + sq + gap;
		for( int j = 0; j < 64; j++ )
		{
			int r, g, b;
			HSVtoRGB(( j + 0.5f ) / 64, 1, 1, r, g, b );
			int cy = y0 + sq * j / 64;
			UI_FillRect( bx, cy, bar, y0 + sq * ( j + 1 ) / 64 - cy, PackRGBA( r, g, b, 255 ));
		}
		Bevel( bx, y0, bar, sq, false );
		int hy = y0 + (int)( h * sq );
		UI_FillRect( bx - S( 3 ), hy - 1, bar + S( 6 ), 3, 0xFFFFFFFF );

		// chosen color
		int px = bx + bar + gap, pw = m_scSize.w - ( px - x0 );
		int r, g, b;
		GetRGB( r, g, b );
		Box( px, y0, pw, S( 60 ), PackRGBA( r, g, b, 255 ), false );

		// ready colors
		for( int i = 0; i < NUM_SWATCH; i++ )
		{
			int sx = x0 + S( i * ( SW + 4 )), sy = y0 + sq + gap;
			Box( sx, sy, S( SW ), S( SW ), PackRGBA( swatch[i][0], swatch[i][1], swatch[i][2], 255 ), false );
		}
	}
	float h, sat, val;
	void ( *onChange )( void *owner );
	void *pOwner;
private:
	bool In( int x, int y, int lx, int ly, int lw, int lh ) const
	{
		return x >= m_scPos.x + S( lx ) && x < m_scPos.x + S( lx + lw ) && y >= m_scPos.y + S( ly ) && y < m_scPos.y + S( ly + lh );
	}
	void Track()
	{
		float fx = ( uiStatic.cursorX - m_scPos.x ) / (float)S( SQ );
		float fy = ( uiStatic.cursorY - m_scPos.y ) / (float)S( SQ );
		fx = Q_max( 0.0f, Q_min( 1.0f, fx )); fy = Q_max( 0.0f, Q_min( 0.999f, fy ));
		if( m_iDrag == 1 ) { sat = fx; val = 1.0f - fy; }
		else if( m_iDrag == 2 ) h = fy;
		Changed();
	}
	void Changed() { if( onChange ) onChange( pOwner ); }
	int m_iDrag;
};

const unsigned char CColorArea::swatch[CColorArea::NUM_SWATCH][3] =
{
	{ 50, 250, 50 }, { 250, 50, 50 }, { 50, 50, 250 }, { 250, 250, 50 }, { 50, 250, 250 }, { 255, 120, 24 },
	{ 255, 0, 255 }, { 255, 255, 255 }, { 0, 0, 0 }, { 128, 128, 128 }, { 140, 70, 20 }, { 0, 128, 64 },
};

class CSteamColorDialog : public CSteamMessageBox
{
public:
	typedef CSteamMessageBox BaseClass;
	CSteamColorDialog() { SetDialogSize( 330, 340 ); SetButtons( "OK", "Cancel" ); onPicked = NULL; m_bSync = false; }
	void Open( const char *title, const char *rgb, void ( *picked )( int r, int g, int b ))
	{
		int r = 255, g = 255, b = 255;
		sscanf( rgb ? rgb : "", "%d %d %d", &r, &g, &b );
		area.SetRGB( r, g, b );
		szTitle = title;
		onPicked = picked;
		Show();
		SyncHex();
	}
	void ( *onPicked )( int r, int g, int b );
protected:
	void _Init() override
	{
		BaseClass::_Init();
		message.szName = "";
		area.SetRect( 20, 40, 290, 240 );
		area.onChange = []( void *o ) { ((CSteamColorDialog *)o)->SyncHex(); };
		area.pOwner = this;
		AddItem( area );
		hex.iMaxLength = 7;
		hex.SetRect( 20 + CColorArea::SQ + CColorArea::GAP + CColorArea::BAR + CColorArea::GAP, 108, 290 - ( CColorArea::SQ + CColorArea::GAP * 2 + CColorArea::BAR ), 24 );
		hex.onChanged.pExtra = this;
		SET_EVENT_MULTI( hex.onChanged, { ((CSteamColorDialog *)pExtra)->FromHex(); });
		AddItem( hex );
		onPositive.pExtra = this;
		SET_EVENT_MULTI( onPositive,
		{
			CSteamColorDialog *d = (CSteamColorDialog *)pExtra;
			int r = 0; int g = 0; int b = 0;
			d->area.GetRGB( r, g, b );
			if( d->onPicked ) d->onPicked( r, g, b );
		});
	}
public:
	void SyncHex()
	{
		int r, g, b;
		area.GetRGB( r, g, b );
		char buf[16];
		snprintf( buf, sizeof( buf ), "#%02X%02X%02X", r, g, b );
		m_bSync = true;
		hex.SetBuffer( buf );
		m_bSync = false;
	}
	void FromHex()
	{
		if( m_bSync ) return;
		const char *t = hex.GetBuffer();
		if( *t == '#' ) t++;
		unsigned int v;
		if( strlen( t ) == 6 && sscanf( t, "%x", &v ) == 1 )
			area.SetRGB(( v >> 16 ) & 255, ( v >> 8 ) & 255, v & 255 );
	}
	CColorArea area;
	CSteamEntry hex;
	bool m_bSync;
};

// Options > Voice microphone meter (OptionsSubVoice.res MicMeter: mic_meter_dead with mic_meter_live over it,
// cut at the level); the engine's voice_test plays the microphone back and puts its level in voice_test_level.
// It also keeps the test button's text right when the engine stops the test (no microphone, a game starting)
class CMicMeter : public CMenuBaseItem
{
public:
	CMicMeter() { iFlags |= QMF_INACTIVE; hDead = hLive = 0; pButton = NULL; m_bWasOn = false; }
	void Draw() override
	{
		if( !hDead ) hDead = EngFuncs::PIC_Load( "resource/mic_meter_dead.tga" );
		if( !hLive ) hLive = EngFuncs::PIC_Load( "resource/mic_meter_live.tga" );

		bool on = EngFuncs::GetCvarFloat( "voice_test" ) != 0.0f;
		float level = on ? EngFuncs::GetCvarFloat( "voice_test_level" ) : 0.0f;
		level = sqrtf( Q_max( 0.0f, Q_min( 1.0f, level ))); // speech peaks are low: show them like a VU meter

		// the label follows the real state every frame (set only on a change it could stay "Stop")
		if( pButton )
			pButton->szName = on ? L( "GameUI_StopTestMicrophone" ) : L( "GameUI_TestMicrophone" );
		m_bWasOn = on;

		if( hDead )
		{
			EngFuncs::PIC_Set( hDead, 255, 255, 255, 255 );
			EngFuncs::PIC_DrawTrans( m_scPos.x, m_scPos.y, m_scSize.w, m_scSize.h );
		}
		else
			Box( m_scPos.x, m_scPos.y, m_scSize.w, m_scSize.h, 0xFF000000, false );

		int w = (int)( m_scSize.w * level );
		if( w <= 0 )
			return;
		if( hLive )
		{
			int iw = EngFuncs::PIC_Width( hLive ), ih = EngFuncs::PIC_Height( hLive );
			wrect_t rc = { 0, Q_max( 1, (int)( iw * level )), 0, ih };
			EngFuncs::PIC_Set( hLive, 255, 255, 255, 255 );
			EngFuncs::PIC_DrawTrans( m_scPos.x, m_scPos.y, w, m_scSize.h, &rc );
		}
		else
			UI_FillRect( m_scPos.x + 1, m_scPos.y + 1, w - 2, m_scSize.h - 2, PackRGBA( 90, 200, 60, 255 ));
	}
	HIMAGE hDead, hLive;
	CMenuBaseItem *pButton;
	bool m_bWasOn;
};

// hud_color preview: health and money as the game's HUD sprites draw them (sprites/640hud7.spr,
// rectangles of sprites/hud.txt), added over the scene like the HUD is
class CHudColorPreview : public CMenuBaseItem
{
public:
	CHudColorPreview() { iFlags |= QMF_INACTIVE; hSpr = 0; r = 255; g = 160; b = 0; }
	void Draw() override
	{
		// dark like a game scene: the HUD is drawn additive, on the light sky it was almost invisible
		Box( m_scPos.x, m_scPos.y, m_scSize.w, m_scSize.h, PackRGBA( 22, 24, 20, 255 ), false );
		if( !hSpr ) hSpr = LoadHudSprite( "sprites/640hud7.spr" );
		int k = Q_max( 1, S( 1 ));
		int x = m_scPos.x + S( 8 ), y = m_scPos.y + ( m_scSize.h - S( 25 )) / 2;
		if( !hSpr )
		{
			Text( Font(), x, y, m_scSize.w - S( 16 ), S( 25 ), "+ 100     $ 16000", PackRGBA( r, g, b, 255 ));
			return;
		}
		static const wrect_t digits[10] =
		{
			{ 0, 20, 0, 25 }, { 23, 43, 0, 25 }, { 47, 67, 0, 25 }, { 70, 90, 0, 25 }, { 95, 115, 0, 25 },
			{ 119, 139, 0, 25 }, { 144, 164, 0, 25 }, { 169, 189, 0, 25 }, { 192, 212, 0, 25 }, { 216, 236, 0, 25 },
		};
		static const wrect_t cross = { 48, 72, 25, 49 }, dollar = { 192, 210, 25, 50 };
		auto pic = [&]( const wrect_t &rc ) {
			int w = S( rc.right - rc.left ), h = S( rc.bottom - rc.top );
			// the color goes back to white after every draw; the sprite's alpha is the digit's shape
			EngFuncs::PIC_Set( hSpr, r, g, b, 255 );
			EngFuncs::PIC_DrawTrans( x, y, w, h, &rc );
			x += w + k * 2;
		};
		pic( cross );
		pic( digits[1] ); pic( digits[0] ); pic( digits[0] );
		x += S( 26 );
		pic( dollar );
		pic( digits[1] ); pic( digits[6] ); pic( digits[0] ); pic( digits[0] ); pic( digits[0] );
	}
	// the menu's own loader reads an .spr as a spray decal (solid boxes): frame 0 decoded here,
	// white with the brightness as alpha, so it tints and looks like the additive HUD
	static HIMAGE LoadHudSprite( const char *path )
	{
		int len = 0;
		byte *f = EngFuncs::COM_LoadFile( path, &len );
		if( !f ) return 0;
		HIMAGE h = 0;
		const int hdr = 40;
		if( len > hdr + 2 && !memcmp( f, "IDSP", 4 ))
		{
			int pal = f[hdr] | ( f[hdr + 1] << 8 );
			int fr = hdr + 2 + pal * 3;
			if( pal > 0 && pal <= 256 && len >= fr + 20 )
			{
				const byte *palette = f + hdr + 2;
				int w, ht;
				memcpy( &w, f + fr + 12, 4 );
				memcpy( &ht, f + fr + 16, 4 );
				const byte *px = f + fr + 20;
				if( w > 0 && ht > 0 && w <= 1024 && ht <= 1024 && len >= fr + 20 + w * ht )
				{
					int size = 18 + w * ht * 4;
					byte *tga = new byte[size];
					memset( tga, 0, 18 );
					tga[2] = 2;
					tga[12] = w & 255; tga[13] = w >> 8;
					tga[14] = ht & 255; tga[15] = ht >> 8;
					tga[16] = 32; tga[17] = 0x28; // top-left origin, 8 alpha bits
					byte *o = tga + 18;
					for( int i = 0; i < w * ht; i++, o += 4 )
					{
						const byte *c = palette + px[i] * 3;
						byte v = Q_max( c[0], Q_max( c[1], c[2] ));
						o[0] = o[1] = o[2] = 255;
						o[3] = v;
					}
					h = EngFuncs::PIC_Load( "#hudpreview.tga", tga, size, 0 );
					delete[] tga;
				}
			}
		}
		EngFuncs::COM_FreeFile( f );
		return h;
	}
	HIMAGE hSpr;
	int r, g, b;
};

class CLogoPreview : public CMenuBaseItem
{
public:
	CLogoPreview() { iFlags |= QMF_INACTIVE; hImage = 0; r = g = b = 255; }
	void Draw() override
	{
		Box( m_scPos.x, m_scPos.y, m_scSize.w, m_scSize.h, WindowBG, false );
		if( hImage )
		{
			EngFuncs::PIC_Set( hImage, r, g, b );
			EngFuncs::PIC_DrawTrans( m_scPos.x + 1, m_scPos.y + 1, m_scSize.w - 2, m_scSize.h - 2 );
		}
	}
	HIMAGE hImage;
	int r, g, b;
};

// ---------------------------------------------------------------------
// Options tooltips: what a setting does, shown after the mouse rests on it (like Steam's own)
static const struct { const char *cvar, *text; } s_Tips[] =
{
	{ "name", "The name other players see. Servers may add a number if someone already uses it." },
	{ "_pw", "Sent only to the servers you join, for admin or VIP rights (setinfo _pw). Leave empty if you have none." },
	{ "cl_crosshair_size", "How big the standard crosshair is. Auto picks by screen size." },
	{ "cl_crosshair_color", "The standard crosshair's color." },
	{ "cl_crosshair_translucent", "Draws the crosshair see-through, blended with the picture behind it." },
	{ "xhair_enable", "Use your own crosshair shape below instead of the standard one." },
	{ "xhair_size", "How long each line of your crosshair is." },
	{ "xhair_gap", "How far the lines start from the middle." },
	{ "xhair_thick", "How thick the lines are." },
	{ "xhair_dot", "A dot in the middle." },
	{ "xhair_t", "No top line (a T shape)." },
	{ "xhair_pad", "A dark outline, easier to see on bright walls." },
	{ "xhair_dynamic_scale", "The crosshair opens when you move and shoot, like the standard one." },
	{ "viewmodel_fov", "How near or far your weapon looks in your hands." },
	{ "viewmodel_offset_x", "Moves your weapon left or right." },
	{ "viewmodel_offset_y", "Moves your weapon back or forward." },
	{ "viewmodel_offset_z", "Moves your weapon down or up." },
	{ "cl_bobstyle", "How the weapon sways while you walk." },
	{ "viewmodel_lag", "The weapon trails a little behind when you turn." },
	{ "zoom_smooth", "AUG and SG 552 zoom in smoothly instead of at once. Sniper scopes stay instant." },
	{ "m_pitch", "Moving the mouse forward looks down instead of up." },
	{ "look_filter", "Smooths the mouse by averaging two frames. Adds a little delay." },
	{ "sv_aim", "Helps aim at enemies. Only in single player; servers decide for themselves." },
	{ "m_rawinput", "Reads the mouse directly: the Mac's pointer speed and acceleration don't change your aim." },
	{ "cl_low_latency", "Sends your moves 100 times a second, like Steam's CS (off: 72)." },
	{ "sensitivity", "How far the view turns for each move of the mouse." },
	{ "volume", "Volume of the game's sounds." },
	{ "MP3Volume", "Volume of the music." },
	{ "suitvolume", "Volume of the suit voice (Half-Life). Counter-Strike doesn't use it." },
	{ "s_lerping", "Sound quality. High mixes the sounds more smoothly." },
	{ "cl_radio_mute", "Silences radio messages (\"Fire in the hole\", the Z / X / C menus)." },
	{ "gl_msaa_samples", "Smooths the jagged edges of objects. Higher looks better but costs FPS. Used from the next start." },
	{ "fullscreen", "Play in a window instead of full screen." },
	{ "r_adjust_fov", "On wide screens you see more at the sides instead of the picture being cut at the top and bottom." },
	{ "gl_vsync", "Waits for the screen before showing each frame: no tearing, but FPS stops at the screen's rate (60 on most Macs)." },
	{ "gl_texture_nearest", "Off smooths textures; on shows sharp, blocky pixels like old software mode." },
	{ "r_high_quality", "Better lighting and textures. Uses more of the graphics card." },
	{ "brightness", "Makes the whole picture brighter." },
	{ "gamma", "Lifts dark areas without making bright ones brighter." },
	{ "cl_weather", "Rain and snow on maps that have them." },
	{ "cl_corpsestay", "How long dead bodies stay on the ground." },
	{ "cl_minmodels", "Everyone on a team looks the same (the models picked below). Easier to see who is who." },
	{ "cl_min_t", "The model every terrorist gets with the setting above." },
	{ "cl_min_ct", "The model every counter-terrorist gets with the setting above." },
	{ "voice_enable", "Hear other players' voices and talk with your microphone." },
	{ "voice_boost", "Makes your microphone twice as loud." },
	{ "voice_transmit_scale", "How loud your voice is for the others." },
	{ "voice_scale", "How loud other players' voices are for you." },
	{ "voice_duck", "While someone talks, the game's sounds go down to half so you hear them better." },
	{ "hud_scale", "Size of the health, money and ammo numbers." },
	{ "hud_color", "Color of the health, money, ammo and timer." },
	{ "hud_ttf_size", "Size of the HUD text: chat, kill messages and names." },
	{ "ui_ingame_dim", "How dark the game gets behind the menu while you play." },
	{ "r_detailtextures", "Extra fine detail on walls and floors, where the map has it." },
	{ "ui_mac_console", "The console opens with the key left of 1 (~ or \xc2\xa7)." },
	{ "mac_fkeys", "While you play, F1-F12 are game keys. The Mac's volume and brightness keys then need fn (or Cmd)." },
	{ "con_chatcolors", "Chat in the console shows team colors and green like in the game." },
	{ "ui_buy_model", "The buy menu shows each weapon in 3D. Drag it with the mouse to turn it." },
	{ "cl_perf", "A small panel under the radar with FPS, the slowest frame, ping and packet loss." },
	{ "ui_steam_login", "Servers see your real Steam ID. Steam must be running. At your own risk: see the warning." },
	{ "ui_serverlist_src", "Where the Internet tab's server list comes from. The ? button explains each choice." },
	{ "hud_deathnotice_max", "How many kill messages show at once." },
	{ "hud_deathnotice_own", "Your own kills and deaths get a dark bar so you spot them." },
	{ "hud_deathnotice_info", "Shows who helped with a kill, when the server sends it." },
	{ "cl_radar_zoom", "How much of the map the radar shows." },
	{ "cl_radar_map", "What the radar shows under the dots: nothing, the map's overview picture, or a map drawn by the game." },
	{ "cl_radar_names", "Teammates' names next to their dots." },
	{ "cl_radar_health", "A small health bar under each teammate's dot, when the server sends it." },
	{ "cl_radar_deaths", "An X where a teammate died." },
	{ "cl_discord", "Discord shows your map, server and its address, so friends can join you. Needs an App ID (the ? button says how)." },
	{ "discord_appid", "The Application ID of your Discord application. The ? button says how to get one." },
	{ "fs_mount_addon", "Loads custom content from the cstrike_addon folder." },
	{ "fs_mount_hd", "The HD models (cstrike_hd) or the original ones." },
};

// on the tab that is showing: a hidden tab's items still say they are visible
static bool ShownNow( CMenuBaseItem *e )
{
	for( CMenuBaseItem *p = e; p; p = p->Parent())
		if( !p->IsVisible())
			return false;
	return true;
}

static const char *TipFor( const char *cvar )
{
	if( !cvar ) return NULL;
	for( const auto &t : s_Tips )
		if( !strcmp( t.cvar, cvar ))
			return t.text;
	return NULL;
}

// About's picture: the artwork in a Notepad window that now and then types a "tutorial", played
// from resource/about/about.txt ("<picture> <ms>" a line, looping); only the picture on screen is
// loaded. No list: just resource/mac.png.
class CAboutArt : public CMenuBitmap
{
public:
	void Draw() override
	{
		if( !m_bRead ) Read();
		if( m_iSteps > 0 )
		{
			// not drawn for a while (the About window was closed): from the start again
			if( uiStatic.realTime - m_iLastDraw > 500 ) { m_iStep = 0; m_iStepStart = uiStatic.realTime; Use( 0 ); }
			while( uiStatic.realTime - m_iStepStart >= m_iMs[m_iStep] )
			{
				m_iStepStart += m_iMs[m_iStep];
				m_iStep = ( m_iStep + 1 ) % m_iSteps;
			}
			Use( m_iStep );
			m_iLastDraw = uiStatic.realTime;
		}
		CMenuBitmap::Draw();
	}
private:
	enum { MAX_STEPS = 400 };
	void Read()
	{
		m_bRead = true;
		int len = 0;
		char *f = (char *)EngFuncs::COM_LoadFile( "resource/about/about.txt", &len );
		if( !f ) return;
		const char *p = f;
		char name[64], ms[16];
		while( m_iSteps < MAX_STEPS && ( p = EngFuncs::COM_ParseFile( (char *)p, name, sizeof( name ))) != NULL && name[0] )
		{
			if( !( p = EngFuncs::COM_ParseFile( (char *)p, ms, sizeof( ms )))) break;
			snprintf( m_szPic[m_iSteps], sizeof( m_szPic[0] ), "resource/about/%s", name );
			m_iMs[m_iSteps] = Q_max( 20, atoi( ms ));
			m_iSteps++;
		}
		EngFuncs::COM_FreeFile( f );
	}
	void Use( int i )
	{
		if( i == m_iShown ) return;
		// the first picture (the artwork) stays loaded, the typing ones are let go again
		if( m_iShown > 0 && strcmp( m_szPic[m_iShown], m_szPic[0] )) EngFuncs::PIC_Free( m_szPic[m_iShown] );
		szPic = m_szPic[i];
		// hover and click show the same frame (they kept resource/mac.png: the plain picture under the mouse)
		szFocusPic = szPressPic = m_szPic[i];
		m_iShown = i;
	}
	bool m_bRead = false;
	int m_iSteps = 0, m_iStep = 0, m_iShown = -1;
	int m_iMs[MAX_STEPS];
	char m_szPic[MAX_STEPS][40];
	double m_iStepStart = 0, m_iLastDraw = -100000;
};

// About: this Mac version, where it lives and who made the parts it is built on
class CSteamAbout : public CSteamMessageBox
{
public:
	typedef CSteamMessageBox BaseClass;
	CSteamAbout() { SetDialogSize( 520, 488 ); }
protected:
	void _Init() override
	{
		szTitle = "About this game";
		SetMessage( "" );
		SetButtons( L( "GameUI_Close" )[0] != 'G' ? L( "GameUI_Close" ) : "Close", NULL );
		BaseClass::_Init();
		auto add = [this]( CMenuBaseItem &it, int x, int y, int w, int h ) { it.SetRect( x, y, w, h ); AddItem( it ); };
		add( card1, 16, 40, 488, 224 );
		add( card2, 16, 274, 488, 152 );
		art.SetPicture( "resource/mac.png" );
		add( art, 28, 52, 170, 200 ); // the Notepad pictures are 320x375
		name.szName = "Counter-Strike for macOS";
		name.color = SteamUI::BrightControl;
		add( name, 214, 56, 278, 24 );
		snprintf( m_szVer, sizeof( m_szVer ), "%s " MAC_PORT_VERSION, T( "Client version" ));
		ver.szName = m_szVer;
		add( ver, 214, 84, 278, 22 );
		by.szName = "Made for the Mac by v4lstspolicija";
		by.color = SteamUI::DimText;
		add( by, 214, 108, 278, 22 );
		git.szName = "GitHub page";
		SET_EVENT( git.onReleased, EngFuncs::ShellExecute( "https://github.com/v4lstspolicija/cs16-mac", NULL, false ));
		add( git, 214, 150, 140, 26 );
		thanks.szName = "Thanks to";
		thanks.color = SteamUI::BrightControl;
		add( thanks, 28, 280, 464, 22 );
		static const char *who[] =
		{
			"Valve: Counter-Strike 1.6 and the GoldSrc engine",
			"Xash3D FWGS: the open-source engine this game runs on",
			"cs16-client: the open-source game code for Xash3D",
			"ReHLDS project (ReGameDLL_CS)",
			"Everyone who tested the game and reported bugs",
		};
		for( int i = 0; i < 5; i++ )
		{
			credit[i].szName = who[i];
			add( credit[i], 34, 308 + i * 22, 458, 22 );
		}
		url.szName = "github.com/v4lstspolicija/cs16-mac";
		url.color = SteamUI::DimText;
		url.bSmall = true;
		add( url, 18, 451, 300, 20 );
	}
	CSteamCard card1, card2;
	CAboutArt art;
	CSteamLabel name, ver, by, thanks, credit[5], url;
	CSteamButton git;
	char m_szVer[96];
};

class CSteamOptions : public CSteamFrame
{
public:
	typedef CSteamFrame BaseClass;
	CSteamOptions() : BaseClass( "SteamOptions" ) { SetDialogSize( OPT_W, OPT_H ); }

	void OnClose() override { Cancel(); }
	void Show() override;

	void Apply();
	void Cancel();

	// keyboard
	void SetKey();
	void ClearKey();
	void DefaultKeys();
	void ShowDefaultsBox() { defaultsBox.Show(); }
	void ShowListInfo() { listInfoBox.Show(); }
	void ShowDiscordInfo() { discordInfoBox.Show(); }
	// ticking Steam login first warns about the account (VAC), like other unofficial clients do
	void SteamLoginChanged() { if( steamLogin.bChecked ) steamWarnBox.Show(); }
	void SteamLoginCancel()
	{
		steamLogin.bChecked = false;
		EngFuncs::CvarSetValue( "ui_steam_login", 0.0f );
	}
	// right-click on a setting: its console name and value, and back to the game's default
	CSteamContextMenu cvarMenu;
	CMenuEditable *m_pCvarItem = NULL;
	char m_szCvarLine[160], m_szCvarReset[96], m_szCvarDefault[64];
	bool OpenCvarMenu( bool open );
	bool m_bCvarMenuDown = false;
	void ResetCvarItem();
	static void GotKey( int key );
	void KeyRowClicked();
	void FindChanged();
	void StopCapture();
	void FillKeyCombos();
	void SyncKeyCombos();
	void KeyComboChanged( int slot );
	void KeyComboChanged0() { KeyComboChanged( 0 ); }
	void KeyComboChanged1() { KeyComboChanged( 1 ); }
	void KeyRowChanged() { StopCapture(); SyncKeyCombos(); }
	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override;
	void Draw() override;
	// tooltip: the setting under the mouse and since when
	CMenuEditable *m_pTipItem = NULL;
	int m_iTipSince = 0;
	void DrawTip();

	void UpdateCrosshairPreview();
	void UpdateLogoPreview();
	void FillResolutions();
	void UpdateSensText();

	static CSteamOptions *s_pThis;

private:
	void _Init() override;
	void Track( CMenuEditable &e ) { m_Editables.AddToTail( &e ); }
	CUtlVector<CMenuEditable *> m_Editables;

	CSteamTabs tabs;
	CSteamPage pMulti, pKeys, pMouse, pAudio, pVideo, pVoice, pLock, pAdv;
	// lock (Windows' OptionsSubAdvanced: content lock, addons, original models, detail textures)
	CSteamLabel lLockHead, lLockText, lLockPw, lLockStatus, lContentHead, lContentNote;
	CSteamEntry lockPw;
	CSteamButton btnLock;
	CSteamCheck addonsFolder, originalModels;
	char m_szLockStatus[160];
	void LockPressed();
	void UpdateLockStatus();
	CSteamButton btnOK, btnCancel, btnApply;
	// boxes behind the groups of settings (added first: drawn under them)
	CSteamCard cName, cSpray, cAdmin, cCross, cWeapon, cDisplay, cBright, cWorld, cVoice, cMic,
		cHud, cPlay, cFeed, cRadar, cServers, cAudio, cMouse, cSens, cLock, cContent;
	CSteamLabel lDisplayHead, lBrightHead, lVoiceHead, lMicHead;
	CSteamButton btnAbout;
	CSteamAbout aboutBox;
	void PlaceBottom( int w, int h );

	// multiplayer
	CSteamLabel lName, lSpray, lSprayNote, lCrosshair;
	CSteamEntry name;
	CLogoPreview logoImage;
	CSteamCombo sprayList, sprayColor;
	CCrosshairPreview crossImage;
	CSteamCombo crossSize, crossColor;
	CSteamCheck crossTrans, hiModels;
	CSteamButton btnAdvanced;
	CSteamButton btnSprayColor, btnCrossColor, btnImportSpray; // color picker, picture -> spray
	CSteamColorDialog colorDlg;
	void FillSprays( const char *select );
	static void SetComboColor( CSteamCombo &c, bool crosshair, const char *rgb );
	static void SetHudColorCombo( CSteamCombo &c, const char *rgb );

	// keyboard
	CSteamList keyList;
	CSteamKeysModel keysModel;
	CSteamButton btnDefaults, btnSetKey, btnClearKey;
	CSteamKeyGrab grab;
	CSteamMessageBox defaultsBox;
	CSteamLabel lFind, lKeyNote, lKeyCombo, lAltCombo;
	CSteamCombo keyCombo, altCombo; // every key, for the selected action
	bool m_bCapturing = false;
	int m_iSwallowUp = -1; // the key that was bound: its release isn't passed on
	CSteamEntry findKeys;
	int m_iGrabSlot;        // 0 the Key column, 1 Alternate
	char m_szGrabMsg[256];
	char m_szKeyNote[256];
	void StartGrab( int slot );
	char *m_SavedBinds[256];

	// mouse
	CSteamCheck reverseMouse, mouseFilter, autoAim, rawInput, lowLatency;
	CSteamLabel lReverse, lFilter, lAutoAim, lRaw, lLowLat, lSens;
	CSteamLabel lMacMouse, lMacKeys; // Mac tips: the Mac's mouse settings; Cmd = the Mac's keys
	CSteamSlider sensitivity;
	CSteamEntry sensText;

	// audio
	CSteamLabel lSfx, lMp3, lSuit, lQuality, lMiles;
	CSteamSlider sfxVol, mp3Vol, suitVol;
	CSteamCombo quality;
	CSteamCheck muteRadio;

	// video
	CSteamLabel lRenderer, lRes, lDisplay, lBright, lGamma, lVidNote;
	CSteamCombo renderer, resolution, aspect;
	CSteamCheck windowed, wideFov, vsync, filtering, shaders;
	CSteamSlider brightness, gamma;

	// voice
	CSteamCheck voiceEnable, micBoost, voiceDuck;
	CSteamLabel lTransmit, lReceive, lMilesVoice;
	CSteamSlider voiceTransmit, voiceReceive;
	CSteamButton btnTestMic;
	CMicMeter micMeter;

	// advanced (Steam's "Lock" tab: content lock, add-ons folder and "original models" did nothing
	// here or repeated the Multiplayer tab, so it holds the HUD and menu settings now)
	CSteamCheck detailTex, devConsole, macFKeys, steamLogin, chatColors, buyModel, discord;
	CSteamLabel lHudSection, lHudScale, lHudText, lDim, lOther;
	CSteamCombo hudScale, hudColor;
	CSteamCombo language; CSteamLabel lLanguage; // ui_language: the game restarts in it
	CSteamSlider hudText, menuDim;
	CSteamLabel lHudColor;
	CSteamButton btnHudColor;
	CHudColorPreview hudPreview;
	void UpdateHudPreview();
	// optional own Steam Web API key (cstrike/steam_api_key.txt, read by the launcher):
	// empty = download the ready server list from the kit website
	CSteamLabel lApiKey, lApiKeyNote;
	CSteamEntry apiKey, listUrl, adminPw;
	CSteamLabel lAdminPw;
	CSteamLabel lListUrl;
	CSteamLabel lListSrc;
	CSteamLabel lServers;
	void FitToTab();      // the Extras page is bigger (room for the picture): the window follows the tab
	CSteamButton btnKeyLink, btnListInfo;
	CSteamMessageBox listInfoBox, discordInfoBox, steamWarnBox;
	CSteamEntry discordId;
	CSteamLabel lDiscordId;
	CSteamButton btnDiscordInfo;
	CSteamCombo listSrc; // ui_serverlist_src

	// this client's own: weapon in your hands, crosshair shape (Multiplayer), kill feed, radar (Custom)
	CSteamLabel lWeapon, lVmFov, lVmX, lVmY, lVmZ, lBob, lFeed, lFeedLines, lRadar, lRadarZoom, lRadarMap, lXSize, lXGap, lXThick;
	CSteamSlider vmFov, vmX, vmY, vmZ, xSize, xGap, xThick;
	CSteamCombo bobStyle, feedLines, radarZoom, radarMap, vmLag, msaa, zoomSmooth, corpses, minT, minCT;
	CSteamCheck weather, minModels, perfPanel;
	CSteamLabel lWorld, lCorpses, lMinT, lMinCT;
	CSteamLabel lVmLag, lMsaa, lZoom;
	CSteamCheck feedInfo, feedOwn, radarNames, radarHealth, radarDeaths, xOn, xDot, xT, xPad, xDynamic;
	COwnCrosshairPreview xPreview;
	CSteamButton btnGameReset, btnCodeCopy, btnCodePaste;
	CSteamLabel lShare, lShareNote;
	void CodeCopy();
	void CodePaste();
	void InitGamePage();
	void UpdateOwnCrosshair();
	void ResetGamePage();

	CUtlVector<char *> m_LogoFiles;
	int m_iOrigMode, m_iOrigFullscreen;
	char m_szOrigRenderer[64];
};

CSteamOptions *CSteamOptions::s_pThis = NULL;

static void Place( CSteamPage &page, CMenuBaseItem &item, int x, int y, int w, int h )
{
	item.SetRect( x, y, w, h );
	page.AddItem( item );
}

static void LabelAt( CSteamPage &page, CSteamLabel &l, const char *text, int x, int y, int w, int h, bool wrap = false )
{
	l.szName = text;
	l.bWrap = wrap;
	Place( page, l, x, y, w, h );
}

void CSteamOptions::_Init()
{
	s_pThis = this;
	szTitle = L( "GameUI_Options" );
	memset( m_SavedBinds, 0, sizeof( m_SavedBinds ));

	tabs.SetRect( 8, 32, OPT_W - 16, OPT_H - 32 - 44 );
	AddItem( tabs );
	// "ui_opt_tab 1": a page picked from the console (tests, binds)
	EngFuncs::Cmd_AddCommand( "ui_opt_tab", []()
	{
		if( s_pThis && s_pThis->IsVisible() && EngFuncs::CmdArgc() > 1 )
			s_pThis->tabs.Select( atoi( EngFuncs::CmdArgv( 1 )));
	});

	CSteamPage *pages[] = { &pMulti, &pKeys, &pMouse, &pAudio, &pVideo, &pVoice, &pLock, &pAdv };
	const char *names[] = { "GameUI_Multiplayer", "GameUI_Keyboard", "GameUI_Mouse", "GameUI_Audio", "GameUI_Video", "GameUI_Voice", "Lock", "Extras" };
	for( int i = 0; i < 8; i++ )
	{
		pages[i]->SetRect( PAGE_X, PAGE_Y, OPT_W - PAGE_X * 2, OPT_H - PAGE_Y - 46 );
		AddItem( *pages[i] );
		// Valve's last tab is "Lock" (content lock and other content options); "Extras" is ours
		tabs.AddPage( i >= 6 ? names[i] : L( names[i] ), pages[i] );
	}
	SET_EVENT_MULTI( tabs.onChanged, { CSteamOptions::s_pThis->FitToTab(); });

	// the boxes first, so the settings draw on top of them
	struct { CSteamPage &pg; CSteamCard &c; int x, y, w, h; } cards[] =
	{
		{ pMulti, cName, 8, 8, 228, 66 }, { pMulti, cSpray, 8, 82, 228, 222 }, { pMulti, cAdmin, 8, 350, 228, 66 },
		{ pMulti, cCross, 244, 8, 228, 408 }, { pMulti, cWeapon, 480, 8, 250, 408 },
		{ pVideo, cDisplay, 8, 8, 400, 324 }, { pVideo, cBright, 416, 8, 314, 100 }, { pVideo, cWorld, 416, 116, 314, 216 },
		{ pVoice, cVoice, 8, 8, 496, 226 }, { pVoice, cMic, 8, 242, 496, 92 },
		{ pAdv, cHud, 8, 8, 354, 256 }, { pAdv, cPlay, 8, 272, 354, 192 },
		{ pAdv, cFeed, 370, 8, 390, 110 }, { pAdv, cRadar, 370, 126, 390, 118 }, { pAdv, cServers, 370, 252, 390, 212 },
		{ pAudio, cAudio, 24, 6, 464, 258 },
		{ pMouse, cMouse, 16, 20, 488, 142 }, { pMouse, cSens, 16, 190, 488, 76 },
		{ pLock, cLock, 24, 6, 464, 130 }, { pLock, cContent, 24, 140, 464, 108 },
	};
	for( auto &c : cards ) Place( c.pg, c.c, c.x, c.y, c.w, c.h );

	// ---- Lock (OptionsSubAdvanced.res)
	LabelAt( pLock, lLockHead, Loc( "#GameUI_ContentLock", "Content lock" ), 40, 12, 300, 22 );
	lLockHead.color = BrightControl;
	LabelAt( pLock, lLockText, "Hides blood and gore (for younger players). Set a password: the lock can only be turned off with it.", 40, 34, 440, 36, true );
	LabelAt( pLock, lLockPw, "Password:", 40, 76, 76, 24 );
	lockPw.bHideInput = true;
	lockPw.iMaxLength = 32;
	Place( pLock, lockPw, 118, 76, 150, 24 );
	btnLock.onReleased = VoidCb( &CSteamOptions::LockPressed );
	Place( pLock, btnLock, 278, 76, 110, 24 );
	m_szLockStatus[0] = 0;
	LabelAt( pLock, lLockStatus, m_szLockStatus, 40, 104, 440, 24 );
	lLockStatus.bSmall = true;
	lLockStatus.color = DimText;
	LabelAt( pLock, lContentHead, "Game content", 40, 146, 300, 22 );
	lContentHead.color = BrightControl;
	addonsFolder.szName = Loc( "#GameUI_AddonsFolder", "Allow custom addon content" );
	addonsFolder.LinkCvar( "fs_mount_addon" ); // the cstrike_addon folder
	Track( addonsFolder );
	Place( pLock, addonsFolder, 40, 168, 400, 24 );
	originalModels.szName = Loc( "#GameUI_OriginalModels", "Enable original models" );
	originalModels.bInvert = true;
	originalModels.LinkCvar( "fs_mount_hd" ); // off: the HD models (cstrike_hd)
	Track( originalModels );
	Place( pLock, originalModels, 40, 192, 400, 24 );
	LabelAt( pLock, lContentNote, Loc( "#GameUI_ContentRestart", "Note: changing some content options will cause the game to exit and restart." ), 40, 256, 440, 36, true );
	lContentNote.bSmall = true;
	lContentNote.color = DimText;
	UpdateLockStatus();

	// ---- Multiplayer (cstrike/resource/OptionsSubMultiplayer.res)
	LabelAt( pMulti, lName, L( "GameUI_PlayerName" ), 20, 13, 204, 22 );
	lName.color = BrightControl;
	name.LinkCvar( "name" );
	name.iMaxLength = 32;
	Track( name );
	Place( pMulti, name, 20, 40, 204, 24 );

	// language: each name in its own language, so it can be found whatever the game is in now
	LabelAt( pAdv, lLanguage, "Language", 20, 36, 126, 24 );
	language.AddItem( "English", "english" );
	language.AddItem( "Français", "french" );
	language.AddItem( "Español", "spanish" );
	language.AddItem( "Polski", "polish" );
	language.AddItem( "Português (Brasil)", "brazilian" );
	language.AddItem( "Română", "romanian" );
	language.AddItem( "Türkçe", "turkish" );
	language.AddItem( "Русский", "russian" );
	language.AddItem( "Українська", "ukrainian" );
	language.AddItem( "简体中文", "schinese" );
	language.AddItem( "繁體中文", "tchinese" );
	language.LinkCvar( "ui_language" );
	Track( language );
	Place( pAdv, language, 150, 36, 200, 24 );

	LabelAt( pMulti, lSpray, L( "GameUI_SpraypaintImage" ), 20, 87, 204, 22 );
	lSpray.color = BrightControl;
	Place( pMulti, logoImage, 20, 114, 64, 64 );
	Place( pMulti, sprayList, 92, 114, 132, 24 );
	Place( pMulti, sprayColor, 92, 144, 104, 24 );
	btnSprayColor.szName = "...";
	SET_EVENT_MULTI( btnSprayColor.onReleased,
	{
		CSteamOptions *o = CSteamOptions::s_pThis;
		o->colorDlg.Open( "Spray color", o->sprayColor.GetValue(), []( int r, int g, int b )
		{
			char v[32];
			snprintf( v, sizeof( v ), "%d %d %d", r, g, b );
			CSteamOptions::SetComboColor( CSteamOptions::s_pThis->sprayColor, false, v );
			CSteamOptions::s_pThis->UpdateLogoPreview();
		});
	});
	Place( pMulti, btnSprayColor, 200, 144, 24, 24 );
	// any picture or an old tempdecal.wad as a spray (saved in logos/, shown in the list)
	btnImportSpray.szName = "Import image...";
	SET_EVENT_MULTI( btnImportSpray.onReleased,
	{
		char name[64];
		void *png = NULL;
		int len = 0;
		if( !Mac_PickSprayImage( name, sizeof( name ), &png, &len ) || !png )
			return;
		char path[128];
		snprintf( path, sizeof( path ), "logos/%s.png", name );
		EngFuncs::COM_SaveFile( path, png, len );
		free( png );
		CSteamOptions::s_pThis->FillSprays( name );
		CSteamOptions::s_pThis->UpdateLogoPreview();
	});
	Place( pMulti, btnImportSpray, 92, 174, 132, 24 );
	for( size_t i = 0; i < V_ARRAYSIZE( s_LogoColors ); i++ )
	{
		char val[32];
		snprintf( val, sizeof( val ), "%d %d %d", s_LogoColors[i].r, s_LogoColors[i].g, s_LogoColors[i].b );
		sprayColor.AddItem( Loc( s_LogoColors[i].name, s_LogoColors[i].name + 7 ), val );
	}
	sprayList.onChanged = VoidCb( &CSteamOptions::UpdateLogoPreview );
	sprayColor.onChanged = VoidCb( &CSteamOptions::UpdateLogoPreview );
	LabelAt( pMulti, lSprayNote, L( "GameUI_SpraypaintServerNote" ), 20, 212, 204, 84, true );
	lSprayNote.bSmall = true;
	lSprayNote.color = DimText;

	LabelAt( pMulti, lCrosshair, L( "GameUI_CrosshairDescription" ), 256, 13, 204, 22 );
	lCrosshair.color = BrightControl;
	Place( pMulti, crossImage, 256, 40, 64, 64 );
	Place( pMulti, crossSize, 328, 40, 132, 24 );
	crossSize.AddItem( Loc( "#Cstrike_Auto", "Auto-size" ), "auto" );
	crossSize.AddItem( Loc( "#Cstrike_Small", "Small" ), "small" );
	crossSize.AddItem( Loc( "#Cstrike_Medium", "Medium" ), "medium" );
	crossSize.AddItem( Loc( "#Cstrike_Large", "Large" ), "large" );
	crossSize.LinkCvar( "cl_crosshair_size" );
	crossSize.onChanged = VoidCb( &CSteamOptions::UpdateCrosshairPreview );
	Track( crossSize );
	Place( pMulti, crossColor, 328, 70, 104, 24 );
	btnCrossColor.szName = "...";
	SET_EVENT_MULTI( btnCrossColor.onReleased,
	{
		CSteamOptions *o = CSteamOptions::s_pThis;
		o->colorDlg.Open( "Crosshair color", o->crossColor.GetValue(), []( int r, int g, int b )
		{
			char v[32];
			snprintf( v, sizeof( v ), "%d %d %d", r, g, b );
			CSteamOptions::SetComboColor( CSteamOptions::s_pThis->crossColor, true, v );
			CSteamOptions::s_pThis->UpdateCrosshairPreview();
		});
	});
	Place( pMulti, btnCrossColor, 436, 70, 24, 24 );
	for( size_t i = 0; i < V_ARRAYSIZE( s_CrosshairColors ); i++ )
		crossColor.AddItem( Loc( s_CrosshairColors[i].name, s_CrosshairColors[i].fallback ), s_CrosshairColors[i].value );
	crossColor.LinkCvar( "cl_crosshair_color" );
	crossColor.onChanged = VoidCb( &CSteamOptions::UpdateCrosshairPreview );
	Track( crossColor );
	crossTrans.szName = L( "GameUI_Translucent" );
	crossTrans.LinkCvar( "cl_crosshair_translucent" );
	crossTrans.onChanged = VoidCb( &CSteamOptions::UpdateCrosshairPreview );
	Track( crossTrans );
	Place( pMulti, crossTrans, 256, 114, 204, 24 );

	btnAdvanced.szName = L( "GameUI_AdvancedEllipsis" );
	btnAdvanced.onReleased = UI_SteamMPAdvanced_Menu;
	Place( pMulti, btnAdvanced, 8, 314, 228, 26 );
	// CS 1.6's high quality models are the HD pack (cstrike_hd); cl_himodels did nothing for CS models.
	// The same setting as "Enable original models" on the Lock page, the other way round
	hiModels.szName = Loc( "#GameUI_HDModels", "Enable HD models" ); // Steam CS 1.6 (cstrike_hd)
	hiModels.LinkCvar( "fs_mount_hd" );
	Track( hiModels );
	Place( pVideo, hiModels, 20, 260, 376, 22 );
	// the password admin / VIP plugins read from your info (AMX Mod X: setinfo _pw), kept in your
	// config; only servers you join see it
	LabelAt( pMulti, lAdminPw, "Admin / VIP password", 20, 355, 204, 22 );
	lAdminPw.color = BrightControl;
	adminPw.bHideInput = true;
	adminPw.iMaxLength = 32;
	adminPw.LinkCvar( "_pw" );
	Track( adminPw );
	Place( pMulti, adminPw, 20, 382, 204, 24 );

	// ---- Keyboard (OptionsSubKeyboard.res)
	keyList.SetModel( &keysModel );
	keyList.SetupColumn( 0, L( "GameUI_Action" ), 0.56f );
	keyList.SetupColumn( 1, L( "GameUI_KeyButton" ), 0.22f );
	keyList.SetupColumn( 2, L( "GameUI_Alternate" ), 0.22f );
	keyList.bAllowSorting = false;
	keyList.onRowClick = VoidCb( &CSteamOptions::KeyRowClicked ); // a click on a Key / Alternate cell sets that key
	Place( pKeys, keyList, 12, 12, 480, 184 );
	m_szKeyNote[0] = 0;
	lKeyNote.szName = m_szKeyNote;
	lKeyNote.bSmall = true;
	lKeyNote.color = DimText;
	Place( pKeys, lKeyNote, 12, 230, 480, 24 );
	LabelAt( pKeys, lKeyCombo, L( "GameUI_KeyButton" ), 12, 202, 88, 24 );
	Place( pKeys, keyCombo, 102, 202, 138, 24 );
	LabelAt( pKeys, lAltCombo, L( "GameUI_Alternate" ), 250, 202, 80, 24 );
	Place( pKeys, altCombo, 332, 202, 160, 24 );
	keyCombo.iVisibleRows = altCombo.iVisibleRows = 16; // 100+ keys: more of them at once
	FillKeyCombos();
	keyCombo.onChanged = VoidCb( &CSteamOptions::KeyComboChanged0 );
	altCombo.onChanged = VoidCb( &CSteamOptions::KeyComboChanged1 );
	keyList.onChanged = VoidCb( &CSteamOptions::KeyRowChanged );
	LabelAt( pKeys, lFind, "Find:", 124, 262, 34, 24 );
	findKeys.iMaxLength = 30;
	findKeys.onChanged = VoidCb( &CSteamOptions::FindChanged );
	Place( pKeys, findKeys, 158, 262, 140, 24 );
	keysModel.pOwner = &keyList;
	keysModel.onActivate = VoidCb( &CSteamOptions::SetKey );
	keysModel.onDelete = VoidCb( &CSteamOptions::ClearKey );
	btnDefaults.szName = L( "GameUI_UseDefaults" );
	btnDefaults.onReleased = VoidCb( &CSteamOptions::ShowDefaultsBox );
	Place( pKeys, btnDefaults, 12, 262, 105, 24 );
	btnSetKey.szName = L( "GameUI_SetNewKey" );
	btnSetKey.onReleased = VoidCb( &CSteamOptions::SetKey );
	Place( pKeys, btnSetKey, 310, 262, 84, 24 );
	btnClearKey.szName = L( "GameUI_ClearKey" );
	btnClearKey.onReleased = VoidCb( &CSteamOptions::ClearKey );
	Place( pKeys, btnClearKey, 408, 262, 84, 24 );
	// the game takes the keyboard (mac_keys.m in the engine): say how to reach the Mac's keys
	LabelAt( pKeys, lMacKeys, "Mac tip: hold Cmd for the Mac's keys (Cmd+Tab, Cmd+Q, Cmd+F10 mute, Cmd+F11/F12 volume). "
		"Without Cmd all keys are the game's.", 12, 292, 480, 46, true );
	lMacKeys.bSmall = true;
	lMacKeys.color = DimText;

	grab.szTitle = L( "GameUI_Keyboard" );
	grab.SetMessage( L( "GameUI_KeyboardPressKey" )[0] != 'G' ? L( "GameUI_KeyboardPressKey" ) : "Press a key or button to bind to this action." );
	grab.onKey = &CSteamOptions::GotKey;
	grab.Link( this );

	defaultsBox.szTitle = L( "GameUI_KeyboardSettings" );
	defaultsBox.SetMessage( L( "GameUI_KeyboardSettingsText" ));
	defaultsBox.SetButtons( L( "GameUI_OK" ), L( "GameUI_Cancel" ));
	defaultsBox.onPositive = VoidCb( &CSteamOptions::DefaultKeys );
	defaultsBox.Link( this );

	// ---- Mouse (OptionsSubMouse.res)
	reverseMouse.szName = L( "GameUI_ReverseMouse" );
	reverseMouse.onCvarGet.pExtra = &reverseMouse;
	SET_EVENT_MULTI( reverseMouse.onCvarGet,
	{
		CSteamCheck *c = (CSteamCheck *)pSelf;
		c->bChecked = EngFuncs::GetCvarFloat( "m_pitch" ) < 0.0f;
	});
	SET_EVENT_MULTI( reverseMouse.onCvarWrite,
	{
		CSteamCheck *c = (CSteamCheck *)pSelf;
		float p = fabs( EngFuncs::GetCvarFloat( "m_pitch" ));
		if( p == 0.0f ) p = 0.022f;
		EngFuncs::CvarSetValue( "m_pitch", c->bChecked ? -p : p );
	});
	reverseMouse.LinkCvar( "m_pitch" );
	Track( reverseMouse );
	Place( pMouse, reverseMouse, 30, 32, 170, 28 );
	LabelAt( pMouse, lReverse, L( "GameUI_ReverseMouseLabel" ), 208, 34, 300, 24 );

	mouseFilter.szName = L( "GameUI_MouseFilter" );
	mouseFilter.LinkCvar( "look_filter" ); // Xash3D's name for m_filter (averages two frames of mouse input)
	Track( mouseFilter );
	Place( pMouse, mouseFilter, 30, 56, 170, 28 );
	LabelAt( pMouse, lFilter, L( "GameUI_MouseFilterLabel" ), 208, 58, 300, 24 );

	autoAim.szName = L( "GameUI_AutoAim" );
	autoAim.LinkCvar( "sv_aim" );
	Track( autoAim );
	Place( pMouse, autoAim, 30, 80, 170, 24 );
	LabelAt( pMouse, lAutoAim, L( "GameUI_AutoaimLabel" ), 208, 80, 300, 24 );

	rawInput.szName = L( "GameUI_RawInput" );
	rawInput.LinkCvar( "m_rawinput" );
	Track( rawInput );
	Place( pMouse, rawInput, 30, 104, 170, 24 );
	LabelAt( pMouse, lRaw, L( "GameUI_RawInputLabel" ), 208, 104, 300, 24 );

	lowLatency.szName = L( "GameUI_LowLatency" );
	lowLatency.LinkCvar( "cl_low_latency" ); // engine: 100 frames a second instead of 72
	Track( lowLatency );
	Place( pMouse, lowLatency, 30, 128, 170, 24 );
	LabelAt( pMouse, lLowLat, "(100 frames/s like Steam CS; off = old 72)", 208, 128, 300, 24 );

	LabelAt( pMouse, lSens, L( "GameUI_MouseSensitivity" ), 34, 200, 164, 24 );
	sensitivity.Setup( 1.0f, 20.0f, 20 );
	sensitivity.LinkCvar( "sensitivity" );
	sensitivity.onChanged = VoidCb( &CSteamOptions::UpdateSensText );
	Track( sensitivity );
	Place( pMouse, sensitivity, 34, 222, 272, 40 );
	sensText.bNumbersOnly = false;
	sensText.iMaxLength = 6;
	SET_EVENT_MULTI( sensText.onChanged,
	{
		CSteamOptions *self = CSteamOptions::s_pThis;
		float v = atof( ((CSteamEntry *)pSelf)->GetBuffer());
		if( v > 0.0f )
		{
			self->sensitivity.flValue = bound( self->sensitivity.flMin, v, self->sensitivity.flMax );
			self->sensitivity.SetCvarValue( v );
		}
	});
	Place( pMouse, sensText, 320, 222, 48, 24 );
	// the Mac's own mouse settings, and which of them still count in the game
	LabelAt( pMouse, lMacMouse, "Mac tip: with Raw input on, the Mac's pointer speed and acceleration don't change your aim: "
		"set it here only. For the same feel in the menus too, turn off acceleration: System Settings > Mouse > "
		"Advanced > Pointer acceleration (trackpad: System Settings > Trackpad > Tracking speed).", 34, 274, 440, 60, true );
	lMacMouse.bSmall = true;
	lMacMouse.color = DimText;

	// ---- Audio (OptionsSubAudio.res)
	LabelAt( pAudio, lSfx, L( "GameUI_SoundEffectVolume" ), 42, 14, 200, 24 );
	sfxVol.LinkCvar( "volume" );
	Track( sfxVol );
	Place( pAudio, sfxVol, 40, 37, 420, 36 );
	LabelAt( pAudio, lMp3, L( "GameUI_MP3Volume" ), 40, 76, 200, 24 );
	mp3Vol.LinkCvar( "MP3Volume" );
	Track( mp3Vol );
	Place( pAudio, mp3Vol, 40, 98, 420, 36 );
	LabelAt( pAudio, lSuit, L( "GameUI_HEVSuitVolume" ), 40, 140, 200, 24 );
	suitVol.LinkCvar( "suitvolume" );
	Track( suitVol );
	Place( pAudio, suitVol, 40, 163, 420, 36 );
	LabelAt( pAudio, lQuality, L( "GameUI_SoundQuality" ), 40, 200, 179, 24 );
	quality.AddItem( L( "GameUI_High" ), "1" );
	quality.AddItem( L( "GameUI_Low" ), "0" );
	quality.LinkCvar( "s_lerping" );
	Track( quality );
	Place( pAudio, quality, 40, 226, 180, 24 );
	muteRadio.szName = "Mute radio messages";
	muteRadio.LinkCvar( "cl_radio_mute" ); // silences the radio voice lines (z/x/c menus)
	Track( muteRadio );
	Place( pAudio, muteRadio, 240, 226, 230, 24 );
	LabelAt( pAudio, lMiles, L( "GameUI_Miles_Audio" ), 24, 272, 464, 66, true );
	lMiles.bSmall = true;
	lMiles.color = DimText;

	// ---- Video (OptionsSubVideo.res)
	LabelAt( pVideo, lDisplayHead, "Display and graphics", 20, 13, 376, 22 );
	lDisplayHead.color = BrightControl;
	LabelAt( pVideo, lRenderer, L( "GameUI_Renderer" ), 20, 38, 122, 24 );
	for( int i = 0; ; i++ )
	{
		char shortName[64], readable[128];
		if( !EngFuncs::GetRenderers( i, shortName, sizeof( shortName ), readable, sizeof( readable )))
			break;
		// the Mac's two: OpenGL (Apple's, deprecated) and Metal through ANGLE (the launcher points
		// SDL at MacOS/angle); the change applies at the next start
		if( !stricmp( shortName, "gl" )) Q_strncpy( readable, "OpenGL", sizeof( readable ));
		else if( !stricmp( shortName, "gles3compat" )) Q_strncpy( readable, "Metal (ANGLE, testing)", sizeof( readable ));
		renderer.AddItem( readable, shortName );
	}
	Place( pVideo, renderer, 146, 38, 250, 24 );
	LabelAt( pVideo, lRes, L( "GameUI_Resolution" ), 20, 66, 122, 24 );
	Place( pVideo, resolution, 146, 66, 250, 24 );
	// multisample anti-aliasing (engine gl_msaa_samples, used from the next start)
	LabelAt( pVideo, lMsaa, "Smoothing", 20, 122, 122, 24 );
	msaa.AddItem( "Off", "0" );
	msaa.AddItem( "2x", "2" );
	msaa.AddItem( "4x", "4" );
	msaa.AddItem( "8x", "8" );
	msaa.LinkCvar( "gl_msaa_samples" );
	Track( msaa );
	Place( pVideo, msaa, 146, 122, 250, 24 );
	// like Steam's: "Display mode" Normal / Widescreen picks which shape of resolutions the list above shows
	// (Widescreen: every wider one, Mac screens included: a MacBook's 1470x956 is neither 16:9 nor 16:10)
	LabelAt( pVideo, lDisplay, L( "GameUI_DisplayMode" ), 20, 94, 122, 24 );
	// "Normal" = the old square-ish 4:3 screens (1024x768); the Steam game's wide ones are 16:9 and 16:10
	// (Mac screens, 1.54 to 1.6, go with 16:10)
	aspect.AddItem( "Normal (4:3)", "4:3" );
	aspect.AddItem( "Widescreen (16:9)", "16:9" );
	aspect.AddItem( "Widescreen (16:10)", "16:10" );
	aspect.onChanged = VoidCb( &CSteamOptions::FillResolutions );
	Place( pVideo, aspect, 146, 94, 250, 24 );
	windowed.szName = L( "GameUI_Windowed" );
	windowed.bInvert = true;
	windowed.LinkCvar( "fullscreen" );
	Place( pVideo, windowed, 20, 150, 376, 22 );
	wideFov.szName = L( "GameUI_WidescreenFOV" );
	wideFov.LinkCvar( "r_adjust_fov" ); // engine: the view widened to the screen's shape (off: 4:3 cut)
	Track( wideFov );
	Place( pVideo, wideFov, 20, 172, 376, 22 );
	vsync.szName = L( "GameUI_VSync" )[0] != 'G' ? L( "GameUI_VSync" ) : "Wait for vertical sync";
	vsync.LinkCvar( "gl_vsync" );
	Track( vsync );
	Place( pVideo, vsync, 20, 194, 376, 22 );
	filtering.szName = L( "GameUI_TextureFiltering" );
	filtering.bInvert = true;
	filtering.LinkCvar( "gl_texture_nearest" );
	Track( filtering );
	Place( pVideo, filtering, 20, 216, 376, 22 );
	// where Windows' "Shaders" box was (the newer Steam renderer, nothing like it here): the scene
	// drawn at 1.5x and scaled down + 16x anisotropic filtering (engine r_high_quality), off by default
	shaders.szName = "High quality picture (uses more GPU)";
	shaders.LinkCvar( "r_high_quality" );
	Track( shaders );
	Place( pVideo, shaders, 20, 238, 376, 22 );
	LabelAt( pVideo, lBrightHead, "Brightness and gamma", 428, 13, 290, 22 );
	lBrightHead.color = BrightControl;
	LabelAt( pVideo, lBright, L( "GameUI_Brightness" ), 428, 40, 80, 24 );
	brightness.Setup( 0.0f, 3.0f, 13 );
	brightness.LinkCvar( "brightness" );
	Track( brightness );
	Place( pVideo, brightness, 510, 36, 208, 32 );
	LabelAt( pVideo, lGamma, L( "GameUI_Gamma" ), 428, 72, 80, 24 );
	gamma.Setup( 1.8f, 3.0f, 13 );
	gamma.LinkCvar( "gamma" );
	Track( gamma );
	Place( pVideo, gamma, 510, 68, 208, 32 );
	// ---- the game world (client cvars that had no place in the menus)
	{
		const int gx = 428;
		LabelAt( pVideo, lWorld, "In the game", gx, 121, 290, 22 );
		lWorld.color = BrightControl;
		weather.szName = "Weather (rain, snow)";
		weather.LinkCvar( "cl_weather" );
		Track( weather );
		Place( pVideo, weather, gx, 148, 290, 24 );
		LabelAt( pVideo, lCorpses, "Bodies stay", gx, 178, 104, 24 );
		lCorpses.bSmall = true;
		corpses.AddItem( "10 min (original)", "600" );
		corpses.AddItem( "1 minute", "60" );
		corpses.AddItem( "20 seconds", "20" );
		corpses.AddItem( "A few seconds", "0" );
		corpses.LinkCvar( "cl_corpsestay" );
		Track( corpses );
		Place( pVideo, corpses, gx + 106, 178, 184, 24 );
		minModels.szName = "Everyone looks the same:";
		minModels.LinkCvar( "cl_minmodels" );
		Track( minModels );
		Place( pVideo, minModels, gx, 212, 290, 24 );
		LabelAt( pVideo, lMinT, "Terrorists", gx + 10, 240, 90, 24 );
		lMinT.bSmall = true;
		minT.AddItem( "Elite Crew", "1" );
		minT.AddItem( "Guerilla", "5" );
		minT.AddItem( "Arctic", "6" );
		minT.AddItem( "Phoenix", "8" );
		minT.AddItem( "Militia (CZ)", "11" );
		minT.LinkCvar( "cl_min_t" );
		Track( minT );
		Place( pVideo, minT, gx + 100, 240, 190, 24 );
		LabelAt( pVideo, lMinCT, "Counter-T.", gx + 10, 270, 90, 24 );
		lMinCT.bSmall = true;
		minCT.AddItem( "GIGN", "2" );
		minCT.AddItem( "GSG-9", "4" );
		minCT.AddItem( "SAS", "7" );
		minCT.AddItem( "SEAL Team 6", "9" );
		minCT.AddItem( "Spetsnaz (CZ)", "10" );
		minCT.LinkCvar( "cl_min_ct" );
		Track( minCT );
		Place( pVideo, minCT, gx + 100, 270, 190, 24 );

	}
	LabelAt( pVideo, lVidNote, L( "GameUI_VideoRestart" ), 20, 288, 376, 40, true );
	lVidNote.bSmall = true;
	lVidNote.color = DimText;

	// ---- Voice (OptionsSubVoice.res)
	voiceEnable.szName = L( "GameUI_EnableVoice" );
	voiceEnable.LinkCvar( "voice_enable" );
	Track( voiceEnable );
	LabelAt( pVoice, lVoiceHead, "Voice and volume", 20, 13, 470, 22 );
	lVoiceHead.color = BrightControl;
	Place( pVoice, voiceEnable, 20, 38, 470, 24 );
	micBoost.szName = L( "GameUI_BoostMicrophone" );
	micBoost.LinkCvar( "voice_boost" ); // engine: microphone x2, in the test and in games
	Track( micBoost );
	Place( pVoice, micBoost, 20, 62, 470, 24 );
	LabelAt( pVoice, lTransmit, L( "GameUI_VoiceTransmitVolume" ), 20, 116, 300, 24 );
	voiceTransmit.LinkCvar( "voice_transmit_scale" );
	Track( voiceTransmit );
	Place( pVoice, voiceTransmit, 20, 134, 470, 34 );
	LabelAt( pVoice, lReceive, L( "GameUI_VoiceReceiveVolume" ), 20, 170, 300, 24 );
	voiceReceive.LinkCvar( "voice_scale" );
	Track( voiceReceive );
	Place( pVoice, voiceReceive, 20, 188, 470, 34 );
	// Test microphone used to switch voice_loopback, which does nothing outside a server (the server
	// sends your voice back): the engine's voice_test plays the microphone back here, menu included
	btnTestMic.szName = L( "GameUI_TestMicrophone" );
	SET_EVENT_MULTI( btnTestMic.onReleased,
	{
		CSteamButton *b = (CSteamButton *)pSelf;
		bool on = EngFuncs::GetCvarFloat( "voice_test" ) == 0.0f;
		EngFuncs::CvarSetValue( "voice_test", on ? 1.0f : 0.0f );
		b->szName = on ? L( "GameUI_StopTestMicrophone" ) : L( "GameUI_TestMicrophone" );
	});
	micMeter.pButton = &btnTestMic;
	LabelAt( pVoice, lMicHead, "Microphone test", 20, 247, 470, 22 );
	lMicHead.color = BrightControl;
	Place( pVoice, micMeter, 20, 272, 158, 28 );
	Place( pVoice, btnTestMic, 190, 274, 170, 24 );
	LabelAt( pVoice, lMilesVoice, L( "GameUI_Miles_Voice" ), 20, 304, 470, 28, true );
	lMilesVoice.bSmall = true;
	lMilesVoice.color = DimText;
	// engine voice_duck: the game's sounds at half while another player talks (s_mix.c)
	voiceDuck.szName = "Turn the game down while someone talks";
	voiceDuck.LinkCvar( "voice_duck" );
	Track( voiceDuck );
	Place( pVoice, voiceDuck, 20, 86, 470, 24 );

	// ---- Extras: settings of this Mac build (was Steam's "Lock" content-lock tab)
	LabelAt( pAdv, lHudSection, "Language and HUD", 20, 13, 330, 22 );
	lHudSection.color = BrightControl;
	LabelAt( pAdv, lHudScale, "HUD size", 20, 66, 126, 24 );
	hudScale.AddItem( "Like Windows (auto)", "0" );
	hudScale.AddItem( "Medium", "1.5" );
	hudScale.AddItem( "Small (screen pixels)", "1" );
	hudScale.LinkCvar( "hud_scale" );
	Track( hudScale );
	Place( pAdv, hudScale, 150, 66, 200, 24 );

	// HUD color (health, armor, money, timer...) with a preview from the HUD's own sprites
	LabelAt( pAdv, lHudColor, "HUD color", 20, 96, 126, 24 );
	hudColor.LinkCvar( "hud_color" );
	hudColor.onChanged = VoidCb( &CSteamOptions::UpdateHudPreview );
	Track( hudColor );
	Place( pAdv, hudColor, 150, 96, 172, 24 );
	btnHudColor.szName = "...";
	SET_EVENT_MULTI( btnHudColor.onReleased,
	{
		CSteamOptions *o = CSteamOptions::s_pThis;
		o->colorDlg.Open( "HUD color", o->hudColor.GetValue(), []( int r, int g, int b )
		{
			char v[32];
			snprintf( v, sizeof( v ), "%d %d %d", r, g, b );
			CSteamOptions::SetHudColorCombo( CSteamOptions::s_pThis->hudColor, v );
			CSteamOptions::s_pThis->UpdateHudPreview();
		});
	});
	Place( pAdv, btnHudColor, 326, 96, 24, 24 );
	Place( pAdv, hudPreview, 20, 128, 330, 36 );

	LabelAt( pAdv, lHudText, "HUD text size", 20, 172, 126, 36, true );
	hudText.Setup( 0.75f, 2.0f, 6 );
	hudText.LinkCvar( "hud_ttf_size" );
	Track( hudText );
	Place( pAdv, hudText, 150, 172, 200, 34 );
	LabelAt( pAdv, lDim, "Darken the game behind the menu", 20, 210, 126, 40, true );
	menuDim.Setup( 0.0f, 1.0f, 6 );
	menuDim.LinkCvar( "ui_ingame_dim" );
	Track( menuDim );
	Place( pAdv, menuDim, 150, 212, 200, 34 );

	LabelAt( pAdv, lOther, "While playing", 20, 277, 330, 22 );
	lOther.color = BrightControl;
	detailTex.szName = L( "GameUI_DetailTextures" );
	detailTex.LinkCvar( "r_detailtextures" );
	Track( detailTex );
	Place( pLock, detailTex, 40, 216, 300, 24 );
	// GoldSrc's "Enable developer console" (here the engine needs -console at start)
	devConsole.szName = Loc( "#GameUI_DeveloperConsoleCheck", "Enable developer console (~ / \xc2\xa7 key)" );
	devConsole.LinkCvar( "ui_mac_console" );
	Track( devConsole );
	Place( pAdv, devConsole, 20, 302, 330, 24 );
	// the Mac's top row as F1-F12 while playing (engine mac_fkeys, platform/apple/mac_keys.m)
	macFKeys.szName = "Top row keys are F1-F12 (volume etc. need fn)";
	macFKeys.LinkCvar( "mac_fkeys" );
	Track( macFKeys );
	Place( pAdv, macFKeys, 20, 326, 330, 24 );
	chatColors.szName = "Chat in the console in its colors (team, green)";
	chatColors.LinkCvar( "con_chatcolors" );
	Track( chatColors );
	Place( pAdv, chatColors, 20, 350, 330, 24 );
	buyModel.szName = "Buy menu: the weapons in 3D (drag to turn them)";
	buyModel.LinkCvar( "ui_buy_model" );
	Track( buyModel );
	Place( pAdv, buyModel, 20, 374, 330, 24 );
	// was on the Video tab: a HUD extra, so here with the other game extras
	perfPanel.szName = "FPS and ping (small, under the radar)";
	perfPanel.LinkCvar( "cl_perf" );
	Track( perfPanel );
	Place( pAdv, perfPanel, 20, 398, 330, 24 );

	// servers and Steam: the login, where the Internet list comes from, the own key
	LabelAt( pAdv, lServers, "Servers and Steam", 382, 257, 366, 22 );
	lServers.color = BrightControl;
	// real Steam login on Steam-protected servers (engine cl_ticket_generator "steam"): the
	// launcher's steam_broker gets the tickets from the running Steam client
	steamLogin.szName = "Log in with my Steam account (Steam must run)";
	steamLogin.LinkCvar( "ui_steam_login" );
	Track( steamLogin );
	Place( pAdv, steamLogin, 382, 376, 366, 24 );
	steamLogin.onChanged = VoidCb( &CSteamOptions::SteamLoginChanged );
	steamWarnBox.szTitle = "Steam login: at your own risk";
	steamWarnBox.SetDialogSize( 500, 260 );
	steamWarnBox.SetMessage(
		"This logs you in to servers with your real Steam account, so they see your own "
		"Steam ID.\n\n"
		"This game is not made or supported by Valve. Steam can see your account playing "
		"Counter-Strike with a game that isn't Valve's, and that could get the account a VAC "
		"ban - on every VAC-secured game it owns, for good. We know of no such ban, but nobody "
		"can promise it won't happen.\n\n"
		"If your Steam account matters to you, leave this off: most servers let you in "
		"without it." );
	steamWarnBox.SetButtons( "Turn it on", L( "GameUI_Cancel" ));
	steamWarnBox.onNegative = VoidCb( &CSteamOptions::SteamLoginCancel );
	steamWarnBox.Link( this );
	LabelAt( pAdv, lListSrc, "Server list from", 382, 284, 134, 24 );
	listSrc.AddItem( "Automatic (recommended)", "0" );
	listSrc.AddItem( "Ready-made list (our server / GitHub)", "1" );
	listSrc.AddItem( "Build my own (needs a key)", "2" );
	listSrc.AddItem( "Tsarvar's master (ms.tsarvar.com)", "3" );
	listSrc.AddItem( "From a web address (below)", "4" );
	listSrc.LinkCvar( "ui_serverlist_src" );
	Track( listSrc );
	Place( pAdv, listSrc, 516, 284, 204, 24 );
	LabelAt( pAdv, lApiKey, "Steam API key", 382, 314, 134, 24 );
	apiKey.bHideInput = true;
	apiKey.iMaxLength = 64;
	Place( pAdv, apiKey, 516, 314, 128, 24 );
	// where to get one, and what the list is (simple words)
	btnKeyLink.szName = "Get a key";
	SET_EVENT( btnKeyLink.onReleased, EngFuncs::ShellExecute( "https://steamcommunity.com/dev/apikey", NULL, false ));
	Place( pAdv, btnKeyLink, 648, 314, 100, 24 );
	btnListInfo.szName = "?";
	btnListInfo.onReleased = VoidCb( &CSteamOptions::ShowListInfo );
	Place( pAdv, btnListInfo, 724, 284, 24, 24 );
	// a list of its own from a web address (like NextClient's HTTP master): one ip:port per line,
	// or JSON [{"address":"1.2.3.4:27015"}, ...]; kept in serverlist_url.txt
	LabelAt( pAdv, lListUrl, "List web address", 382, 344, 134, 24 );
	listUrl.iMaxLength = 200;
	Place( pAdv, listUrl, 516, 344, 232, 24 );
	listInfoBox.szTitle = "Server list";
	listInfoBox.SetDialogSize( 560, 540 );
	static const SteamSection listParts[] = { { "The \"Server list from\" choices", 2, 6 }, { "Hidden servers and no internet", 7, 8 } };
	listInfoBox.SetSections( listParts, 2 );
	listInfoBox.SetMessage(
		"The Internet tab lists real Counter-Strike 1.6 servers.\n\n"
		"Steam's own list is full of fakes - servers that pretend to have players, or the same "
		"server copied under many names. So this game uses a cleaned-up list instead. The "
		"\"Server list from\" setting picks how you get it:\n\n"
		"1. Automatic (recommended): if you have set a Steam key (below), your Mac builds the "
		"list itself; if not, it downloads our ready-made list. If the key ever fails, it falls "
		"back to the ready-made list.\n\n"
		"2. Ready-made list: always download our list - kept updated with the fakes removed and "
		"published on our server, with a GitHub mirror as backup. Nothing to set up.\n\n"
		"3. Build my own: your Mac asks Steam directly and strips the fakes itself, once a day. "
		"Needs a free Steam Web API key - click \"Get a key\", sign in with Steam, type any name "
		"(for example localhost), agree, and paste the key here.\n\n"
		"4. Tsarvar's master: the list of the classic master server ms.tsarvar.com, "
		"fetched at every start, with the servers that show fake signs hidden.\n\n"
		"5. From a web address: any list on the web - one ip:port per line, or a JSON list with "
		"an \"address\" (ip:port) for each server. Type the address in \"List web address\".\n\n"
		"While you browse, the game also probes servers and hides any that still look fake. The "
		"ticks below the list can also hide bot servers and the countries you choose.\n\n"
		"If a download fails - our server and the GitHub mirror both unreachable, or no internet "
		"- the game keeps the last list it had, so the Internet tab is never empty. A brand-new "
		"install that has no list yet uses a built-in list that ships with the game. Servers that "
		"stop answering for two weeks drop off." );
	listInfoBox.SetButtons( L( "GameUI_OK" ), NULL );
	listInfoBox.Link( this );

	aboutBox.Link( this );
	btnAbout.szName = "About";
	SET_EVENT_MULTI( btnAbout.onReleased, { CSteamOptions::s_pThis->aboutBox.Show(); });
	AddItem( btnAbout );

	InitGamePage();

	// ---- buttons
	btnOK.szName = L( "GameUI_OK" );
	btnCancel.szName = L( "GameUI_Cancel" );
	btnApply.szName = L( "GameUI_Apply" );
	btnOK.bDefault = true;
	SET_EVENT_MULTI( btnOK.onReleased, { CSteamOptions::s_pThis->Apply(); EngFuncs::CvarSetValue( "voice_test", 0 ); CSteamOptions::s_pThis->Hide(); });
	btnCancel.onReleased = VoidCb( &CSteamOptions::Cancel );
	btnApply.onReleased = VoidCb( &CSteamOptions::Apply );
	PlaceBottom( OPT_W, OPT_H );
	AddItem( btnOK );
	AddItem( btnCancel );
	AddItem( btnApply );
}

// what NextClient-style clients let a player set up, all off / as the original until changed. The
// sliders work at once: with a game running behind the menu the weapon moves while dragging
// this client's own settings in the tabs they belong to: the weapon in your hands (Multiplayer, a
// third column), the crosshair's shape (Multiplayer, under the crosshair), kill messages and the
// radar (Custom, right of the HUD settings, under the picture)
void CSteamOptions::InitGamePage()
{
	// ---- Multiplayer, third column: the weapon in your hands
	const int wx = 492;
	LabelAt( pMulti, lWeapon, "Weapon in your hands", wx, 13, 226, 22 );
	lWeapon.color = BrightControl;
	struct { CSteamLabel &l; const char *text; CSteamSlider &s; const char *cvar; float mn, mx, snap; int ticks; } sl[] =
	{
		{ lVmFov, "Near / far", vmFov, "viewmodel_fov", 70, 110, 2, 5 },
		{ lVmX, "Left / right", vmX, "viewmodel_offset_x", -5, 5, 0.5f, 11 },
		{ lVmY, "Back / fwd", vmY, "viewmodel_offset_y", -5, 5, 0.5f, 11 },
		{ lVmZ, "Down / up", vmZ, "viewmodel_offset_z", -5, 5, 0.5f, 11 },
	};
	int y = 40;
	for( auto &e : sl )
	{
		LabelAt( pMulti, e.l, e.text, wx, y, 100, 24 );
		e.l.bSmall = true;
		e.s.Setup( e.mn, e.mx, e.ticks );
		e.s.flSnap = e.snap;
		e.s.LinkCvar( e.cvar );
		Track( e.s );
		Place( pMulti, e.s, wx + 100, y - 4, 126, 30 );
		y += 30;
	}
	LabelAt( pMulti, lBob, "Walking", wx, y + 6, 70, 24 );
	lBob.bSmall = true;
	bobStyle.AddItem( "Swings (original)", "0" );
	bobStyle.AddItem( "Side to side", "2" );
	bobStyle.AddItem( "Steady", "1" );
	bobStyle.LinkCvar( "cl_bobstyle" );
	Track( bobStyle );
	Place( pMulti, bobStyle, wx + 72, y + 6, 154, 24 );
	LabelAt( pMulti, lVmLag, "Turning", wx, y + 36, 70, 24 );
	lVmLag.bSmall = true;
	vmLag.AddItem( "Stays (original)", "0" );
	vmLag.AddItem( "Sways a little", "1" );
	vmLag.AddItem( "Sways more", "2" );
	vmLag.LinkCvar( "viewmodel_lag" );
	Track( vmLag );
	Place( pMulti, vmLag, wx + 72, y + 36, 154, 24 );
	LabelAt( pMulti, lZoom, "Zoom", wx, y + 66, 70, 24 );
	lZoom.bSmall = true;
	zoomSmooth.AddItem( "At once (original)", "0" );
	zoomSmooth.AddItem( "Smooth (AUG, SG 552)", "0.25" );
	zoomSmooth.LinkCvar( "zoom_smooth" );
	Track( zoomSmooth );
	Place( pMulti, zoomSmooth, wx + 72, y + 66, 154, 24 );
	btnGameReset.szName = "As original";
	btnGameReset.onReleased = VoidCb( &CSteamOptions::ResetGamePage );
	Place( pMulti, btnGameReset, wx + 116, y + 98, 110, 24 );

	// your crosshair, weapon, radar, kill message and HUD settings as one code (engine settings_code)
	LabelAt( pMulti, lShare, "Share these settings", wx, y + 140, 226, 22 );
	lShare.color = BrightControl;
	btnCodeCopy.szName = "Copy code";
	btnCodeCopy.onReleased = VoidCb( &CSteamOptions::CodeCopy );
	Place( pMulti, btnCodeCopy, wx, y + 166, 110, 24 );
	btnCodePaste.szName = "Paste code";
	btnCodePaste.onReleased = VoidCb( &CSteamOptions::CodePaste );
	Place( pMulti, btnCodePaste, wx + 116, y + 166, 110, 24 );
	LabelAt( pMulti, lShareNote, "", wx, y + 196, 226, 44, true );
	lShareNote.bSmall = true;
	lShareNote.color = DimText;

	// ---- Multiplayer, under the crosshair: its own shape (the same color and translucency)
	xOn.szName = "My own shape:";
	xOn.LinkCvar( "xhair_enable" );
	xOn.onChanged = VoidCb( &CSteamOptions::UpdateOwnCrosshair );
	Track( xOn );
	Place( pMulti, xOn, 256, 142, 204, 24 );
	Place( pMulti, xPreview, 256, 40, 64, 64 ); // in the original's place while it is on
	struct { CSteamLabel &l; const char *text; CSteamSlider &s; const char *cvar; float mn, mx; } xs[] =
	{
		{ lXSize, "Length", xSize, "xhair_size", 1, 12 },
		{ lXGap, "Gap", xGap, "xhair_gap", -4, 8 },
		{ lXThick, "Thickness", xThick, "xhair_thick", 0, 4 },
	};
	y = 172;
	for( auto &e : xs )
	{
		LabelAt( pMulti, e.l, e.text, 266, y, 70, 24 );
		e.l.bSmall = true;
		e.s.Setup( e.mn, e.mx, (int)( e.mx - e.mn ) + 1 );
		e.s.flSnap = 0.5f;
		e.s.LinkCvar( e.cvar );
		e.s.onChanged = VoidCb( &CSteamOptions::UpdateOwnCrosshair );
		Track( e.s );
		Place( pMulti, e.s, 336, y - 4, 124, 30 );
		y += 30;
	}
	struct { CSteamCheck &c; const char *text, *cvar; int x, y; } ck[] =
	{
		{ xDot, "Dot", "xhair_dot", 266, 266 },
		{ xT, "T shape", "xhair_t", 362, 266 },
		{ xPad, "Outline", "xhair_pad", 266, 290 },
		{ xDynamic, "Opens", "xhair_dynamic_scale", 362, 290 },
	};
	for( auto &e : ck )
	{
		e.c.szName = e.text;
		e.c.LinkCvar( e.cvar );
		e.c.onChanged = VoidCb( &CSteamOptions::UpdateOwnCrosshair );
		Track( e.c );
		Place( pMulti, e.c, e.x, e.y, 96, 24 );
	}

	// ---- Custom, right column under the picture: kill messages and the radar
	const int cx = 382;
	LabelAt( pAdv, lFeed, "Kill messages", cx, 13, 366, 22 );
	lFeed.color = BrightControl;
	LabelAt( pAdv, lFeedLines, "Lines at most", cx, 38, 130, 24 );
	feedLines.AddItem( "4 (original)", "4" );
	feedLines.AddItem( "6", "6" );
	feedLines.AddItem( "8", "8" );
	feedLines.AddItem( "10", "10" );
	feedLines.LinkCvar( "hud_deathnotice_max" );
	Track( feedLines );
	Place( pAdv, feedLines, cx + 134, 38, 130, 24 );
	feedOwn.szName = "Dark bar on your own";
	feedOwn.LinkCvar( "hud_deathnotice_own" );
	Track( feedOwn );
	Place( pAdv, feedOwn, cx, 66, 366, 22 );
	feedInfo.szName = "Who helped (if sent)";
	feedInfo.LinkCvar( "hud_deathnotice_info" );
	Track( feedInfo );
	Place( pAdv, feedInfo, cx, 88, 366, 22 );

	LabelAt( pAdv, lRadar, "Radar", cx, 131, 366, 22 );
	lRadar.color = BrightControl;
	LabelAt( pAdv, lRadarZoom, "Zoom", cx, 156, 130, 24 );
	radarZoom.AddItem( "Original", "1" );
	radarZoom.AddItem( "Closer (1.5x)", "1.5" );
	radarZoom.AddItem( "Closest (2x)", "2" );
	radarZoom.AddItem( "Wider (0.75x)", "0.75" );
	radarZoom.LinkCvar( "cl_radar_zoom" );
	Track( radarZoom );
	Place( pAdv, radarZoom, cx + 134, 156, 204, 24 );
	// the map under the dots, turning with you (client hud/radar_map.cpp): the overview picture of
	// the map, or on maps without one the places you can walk, found as you play
	LabelAt( pAdv, lRadarMap, "Map", cx, 184, 130, 24 );
	radarMap.AddItem( "Off (original)", "0" );
	radarMap.AddItem( "Map picture", "1" );
	radarMap.AddItem( "Drawn by the game", "2" );
	radarMap.LinkCvar( "cl_radar_map" );
	Track( radarMap );
	Place( pAdv, radarMap, cx + 134, 184, 204, 24 );
	radarNames.szName = "Names";
	radarNames.LinkCvar( "cl_radar_names" );
	Track( radarNames );
	Place( pAdv, radarNames, cx, 214, 96, 24 );
	radarHealth.szName = "Health";
	radarHealth.LinkCvar( "cl_radar_health" );
	Track( radarHealth );
	Place( pAdv, radarHealth, cx + 100, 214, 104, 24 );
	radarDeaths.szName = "X fallen";
	radarDeaths.LinkCvar( "cl_radar_deaths" );
	Track( radarDeaths );
	Place( pAdv, radarDeaths, cx + 212, 214, 150, 24 );

	// Discord: the map and server you play on (engine cl_discord.c, the Discord app on this Mac)
	discord.szName = "Show my game in Discord";
	discord.LinkCvar( "cl_discord" );
	Track( discord );
	Place( pAdv, discord, cx, 402, 366, 24 );
	// the game shows in Discord only through an "application" someone made on Discord's site: none
	// comes with the game, everyone can make their own (free, a minute) and put its number here
	LabelAt( pAdv, lDiscordId, "App ID", cx + 22, 430, 108, 24 );
	lDiscordId.bSmall = true;
	discordId.iMaxLength = 21;
	discordId.LinkCvar( "discord_appid" );
	Track( discordId );
	Place( pAdv, discordId, cx + 134, 430, 204, 24 );
	btnDiscordInfo.szName = "?";
	btnDiscordInfo.onReleased = VoidCb( &CSteamOptions::ShowDiscordInfo );
	Place( pAdv, btnDiscordInfo, cx + 342, 430, 24, 24 );
	discordInfoBox.szTitle = "Your game in Discord";
	discordInfoBox.SetDialogSize( 540, 420 );
	static const SteamSection discordParts[] = { { "How to set it up", 1, 1 }, { "What your friends see", 2, 2 } };
	discordInfoBox.SetSections( discordParts, 2 );
	discordInfoBox.SetMessage(
		"Discord shows a game only through an \"application\" made on its website. "
		"None comes with this game: you make your own. It is free and takes a minute.\n\n"
		"1. Open discord.com/developers/applications and log in.\n"
		"2. Click \"New Application\" and name it Counter-Strike (your friends see "
		"\"Playing Counter-Strike\").\n"
		"3. Copy its Application ID (a long number) and paste it in the App ID box here.\n"
		"4. Tick \"Show my game in Discord\" and press Apply. The Discord app must be running.\n\n"
		"Discord then shows the server's name, the map, the server's address (a friend types "
		"connect and the address in the console to join you), how many play and for how long. "
		"The ID is not secret: it only names the game." );
	discordInfoBox.SetButtons( L( "GameUI_OK" ), NULL );
	discordInfoBox.Link( this );
}

// the code is made and read by the engine (settings_code): copy = to the clipboard; paste = takes
// the clipboard's code at once and shows the new values here
void CSteamOptions::CodeCopy()
{
	Apply(); // the values on screen, not the last saved ones
	EngFuncs::ClientCmd( true, "settings_code\n" );
	lShareNote.SetText( "Copied. Send it to a friend: they paste it here." );
}

void CSteamOptions::CodePaste()
{
	char *clip = EngFuncs::GetClipboardData();
	bool ok = clip && !strncasecmp( clip, "CS16-", 5 );
	if( ok )
	{
		EngFuncs::ClientCmd( true, "settings_code paste\n" );
		Reload();
		UpdateCrosshairPreview();
		Apply();
	}
	lShareNote.SetText( ok ? "Taken from the code." : "No code on the clipboard (it starts with CS16-)." );
}

void CSteamOptions::UpdateOwnCrosshair()
{
	sscanf( crossColor.GetValue(), "%d %d %d", &xPreview.r, &xPreview.g, &xPreview.b );
	xPreview.a = crossTrans.bChecked ? 160 : 255;
	xPreview.on = xOn.bChecked;
	xPreview.size = xSize.flValue; xPreview.gap = xGap.flValue; xPreview.thick = xThick.flValue;
	xPreview.dot = xDot.bChecked; xPreview.tshape = xT.bChecked; xPreview.pad = xPad.bChecked;
	// one preview box: the original crosshair, or the own shape when that is on
	if( xOn.bChecked ) { crossImage.Hide(); xPreview.Show(); }
	else { xPreview.Hide(); crossImage.Show(); }
}

// the tab's items only; like any other change it is kept with OK / Apply and undone with Cancel
void CSteamOptions::ResetGamePage()
{
	struct { CSteamSlider &s; float v; } sl[] = { { vmFov, 90 }, { vmX, 0 }, { vmY, 0 }, { vmZ, 0 } };
	for( auto &e : sl ) { e.s.flValue = e.v; e.s.SetCvarValue( e.v ); }
	bobStyle.SelectValue( "0" ); bobStyle.SetCvarString( "0" );
	vmLag.SelectValue( "0" ); vmLag.SetCvarString( "0" );
	zoomSmooth.SelectValue( "0" ); zoomSmooth.SetCvarString( "0" );
}

void CSteamOptions::PlaceBottom( int w, int h )
{
	btnOK.SetRect( w - 3 * 80 - 4, h - 36, 72, 24 );
	btnCancel.SetRect( w - 2 * 80 - 4, h - 36, 72, 24 );
	btnApply.SetRect( w - 80 - 4, h - 36, 72, 24 );
	btnAbout.SetRect( 12, h - 36, 80, 24 );
}

void CSteamOptions::FitToTab()
{
	// Multiplayer and Extras: wider and taller; Video: wider (its right column)
	int t = tabs.Selected();
	bool wide = t == CUSTOM_TAB || t == MULTI_TAB || t == VIDEO_TAB;
	int w = OPT_W + ( wide ? CUSTOM_EXTRA_W : 0 ) + ( t == CUSTOM_TAB ? EXTRAS_MORE_W : 0 );
	int h = OPT_H + ( t == CUSTOM_TAB ? CUSTOM_EXTRA_H : t == MULTI_TAB ? MULTI_EXTRA_H : 0 );
	if( w == m_iW && h == m_iH ) return;
	m_iW = w; m_iH = h;
	tabs.SetRect( 8, 32, w - 16, h - 32 - 44 );
	CSteamPage *pages[] = { &pMulti, &pKeys, &pMouse, &pAudio, &pVideo, &pVoice, &pLock, &pAdv };
	for( CSteamPage *pg : pages ) pg->SetRect( PAGE_X, PAGE_Y, w - PAGE_X * 2, h - PAGE_Y - 46 );
	PlaceBottom( w, h );
	VidInit();
}

void CSteamOptions::Show()
{
	EngFuncs::CvarSetValue( "ui_steam_login", !stricmp( EngFuncs::GetCvarString( "cl_ticket_generator" ), "steam" ) ? 1.0f : 0.0f );
	BaseClass::Show(); // Init + VidInit + Reload of all cvar-linked items
	FitToTab(); // opened on the Extras tab: its bigger size

	{
		char key[65] = "";
		int len = 0;
		char *f = (char *)EngFuncs::COM_LoadFile( "steam_api_key.txt", &len );
		if( f )
		{
			int n = 0;
			for( int i = 0; i < len && n < 64; i++ )
				if( isalnum( (unsigned char)f[i] )) key[n++] = f[i];
			key[n] = 0;
			EngFuncs::COM_FreeFile( f );
		}
		apiKey.SetBuffer( key );
		char url[201] = "";
		char *u = (char *)EngFuncs::COM_LoadFile( "serverlist_url.txt", &len );
		if( u )
		{
			int n = 0;
			for( int i = 0; i < len && n < 200 && u[i] > ' ' && u[i] < 127; i++ ) url[n++] = u[i];
			url[n] = 0;
			EngFuncs::COM_FreeFile( u );
		}
		listUrl.SetBuffer( url );
	}

	m_szKeyNote[0] = 0;
	// snapshot bindings for Cancel
	for( int i = 0; i < 256; i++ )
	{
		delete[] m_SavedBinds[i];
		const char *b = EngFuncs::KEY_GetBinding( i );
		m_SavedBinds[i] = b ? StringCopy( b ) : NULL;
	}
	keysModel.Update();

	// spray list
	FillSprays( NULL );
	{
		int r = 255, g = 120, b = 24;
		sscanf( EngFuncs::GetCvarString( "cl_logocolor" ), "%d %d %d", &r, &g, &b );
		char val[32];
		snprintf( val, sizeof( val ), "%d %d %d", r, g, b );
		SetComboColor( sprayColor, false, val ); // a picked color shows as "Custom"
	}
	UpdateLogoPreview();

	{
		int r = 50, g = 250, b = 50;
		sscanf( EngFuncs::GetCvarString( "cl_crosshair_color" ), "%d %d %d", &r, &g, &b );
		char val[32];
		snprintf( val, sizeof( val ), "%d %d %d", r, g, b );
		SetComboColor( crossColor, true, val );
	}
	UpdateCrosshairPreview();

	SetHudColorCombo( hudColor, EngFuncs::GetCvarString( "hud_color" ));
	UpdateHudPreview();

	// video
	m_iOrigMode = (int)EngFuncs::GetCvarFloat( "vid_mode" );
	m_iOrigFullscreen = (int)EngFuncs::GetCvarFloat( "fullscreen" );
	Q_strncpy( m_szOrigRenderer, EngFuncs::GetCvarString( "r_refdll_loaded" ), sizeof( m_szOrigRenderer ));
	renderer.SelectValue( m_szOrigRenderer );
	{
		int w = EngFuncs::GetCvarFloat( "width" ), h = EngFuncs::GetCvarFloat( "height" );
		float ar = h > 0 ? (float)w / h : 1.333f;
		aspect.Select( ar < 1.4f ? 0 : ar >= 1.7f ? 1 : 2 );
	}
	FillResolutions();
	windowed.bChecked = m_iOrigFullscreen == 0;

	UpdateSensText();
	btnTestMic.szName = EngFuncs::GetCvarFloat( "voice_test" ) ? L( "GameUI_StopTestMicrophone" ) : L( "GameUI_TestMicrophone" );
}

// the list from biggest to smallest. (The engine's order is the screen's own size, its other modes,
// then the classic ones; its numbers are saved in vid_mode, so only the menu's list is sorted)
struct resitem_t { int w, h; char text[64], idx[16]; };
static int CmpRes( const resitem_t *a, const resitem_t *b ) { return a->w != b->w ? b->w - a->w : b->h - a->h; }

void CSteamOptions::FillResolutions()
{
	const char *want = aspect.GetValue();
	char cur[64];
	snprintf( cur, sizeof( cur ), "%d", m_iOrigMode );
	resolution.Clear();
	CUtlVector<resitem_t> list;
	for( int i = 0; ; i++ )
	{
		const char *mode = EngFuncs::GetModeString( i );
		if( !mode ) break;
		int w = 0, h = 0;
		sscanf( mode, "%dx%d", &w, &h );
		if( h > 0 )
		{
			// 4:3 (and 5:4): under 1.4; 16:9: 1.7 and wider; 16:10: between (a Mac's 1.54 too)
			float ar = (float)w / h;
			const char *shape = ar < 1.4f ? "4:3" : ar >= 1.7f ? "16:9" : "16:10";
			if( strcmp( want, shape )) continue;
		}
		resitem_t it;
		it.w = w; it.h = h;
		snprintf( it.idx, sizeof( it.idx ), "%d", i );
		snprintf( it.text, sizeof( it.text ), "%d x %d", w, h );
		list.AddToTail( it );
	}
	list.Sort( CmpRes );
	FOR_EACH_VEC( list, i )
		resolution.AddItem( list[i].text, list[i].idx );
	// this screen has no size of that shape (a MacBook has no 4:3 or 16:9 ones): say so, Apply changes nothing
	if( !resolution.Count())
	{
		resolution.AddItem( "None on this screen", "-1" );
		resolution.SelectValue( "-1" );
		return;
	}
	// the size the game really runs at is the one picked (vid_mode can name another: a full screen at the
	// screen's own size is a bit shorter under a MacBook's notch, 1470x923 for 1470x956)
	int cw = (int)EngFuncs::GetCvarFloat( "width" ), ch = (int)EngFuncs::GetCvarFloat( "height" );
	bool haveCur = false;
	for( int pass = 0; pass < 2 && cw > 0; pass++ ) // the exact size first, then one a notch taller
	for( int i = 0; i < resolution.Count(); i++ )
	{
		int mw = 0, mh = 0;
		sscanf( EngFuncs::GetModeString( atoi( resolution.GetValue( i ))), "%dx%d", &mw, &mh );
		if( mw == cw && ( pass == 0 ? mh == ch : ( mh > ch && mh <= ch + 64 )))
		{
			resolution.Select( i );
			snprintf( cur, sizeof( cur ), "%s", resolution.GetValue( i ));
			m_iOrigMode = atoi( cur );
			return;
		}
	}
	for( int i = 0; i < resolution.Count() && !haveCur; i++ )
		if( !strcmp( resolution.GetValue( i ), cur )) haveCur = true;
	// the window as it is now (dragged to any size: not one of the modes) is there and picked, under its shape
	float car = ch > 0 ? (float)cw / ch : 0;
	const char *cshape = car < 1.4f ? "4:3" : car >= 1.7f ? "16:9" : "16:10";
	if( !haveCur && cw > 0 && ch > 0 && !strcmp( want, cshape ))
	{
		resitem_t it;
		it.w = cw; it.h = ch;
		Q_strncpy( it.idx, "-1", sizeof( it.idx ));
		snprintf( it.text, sizeof( it.text ), "%d x %d (now)", cw, ch );
		list.AddToTail( it );
		list.Sort( CmpRes );
		resolution.Clear();
		FOR_EACH_VEC( list, i )
			resolution.AddItem( list[i].text, list[i].idx );
		resolution.SelectValue( "-1" );
		return;
	}
	if( !resolution.SelectValue( cur ) && resolution.Count())
		resolution.Select( 0 );
}

void CSteamOptions::UpdateSensText()
{
	char buf[16];
	snprintf( buf, sizeof( buf ), "%.2f", sensitivity.flValue );
	sensText.SetBuffer( buf );
}

void CSteamOptions::FillSprays( const char *select )
{
	FOR_EACH_VEC( m_LogoFiles, i ) delete[] m_LogoFiles[i];
	m_LogoFiles.RemoveAll();
	sprayList.Clear();
	int num = 0;
	char **files = EngFuncs::GetFilesList( "logos/*.*", &num, false );
	for( int i = 0; files && i < num; i++ )
	{
		char base[256];
		const char *f = files[i];
		size_t len = strlen( f );
		if( len < 4 ) continue;
		if( stricmp( f + len - 4, ".bmp" ) && stricmp( f + len - 4, ".png" )) continue;
		COM_FileBase( f, base, sizeof( base ));
		if( !stricmp( base, "remapped" )) continue;
		sprayList.AddItem( base, f );
	}
	const char *cur = select ? select : EngFuncs::GetCvarString( "cl_logofile" );
	for( int i = 0; i < sprayList.Count(); i++ )
	{
		if( !stricmp( sprayList.ItemText( i ), cur ))
		{
			sprayList.Select( i );
			return;
		}
	}
	if( sprayList.Count()) sprayList.Select( 0 );
}

// the ready colors, plus "Custom" for one from the color picker (kept when the options are opened again)
void CSteamOptions::SetComboColor( CSteamCombo &c, bool crosshair, const char *rgb )
{
	c.Clear();
	if( crosshair )
	{
		for( size_t i = 0; i < V_ARRAYSIZE( s_CrosshairColors ); i++ )
			c.AddItem( Loc( s_CrosshairColors[i].name, s_CrosshairColors[i].fallback ), s_CrosshairColors[i].value );
	}
	else
	{
		for( size_t i = 0; i < V_ARRAYSIZE( s_LogoColors ); i++ )
		{
			char val[32];
			snprintf( val, sizeof( val ), "%d %d %d", s_LogoColors[i].r, s_LogoColors[i].g, s_LogoColors[i].b );
			c.AddItem( Loc( s_LogoColors[i].name, s_LogoColors[i].name + 7 ), val );
		}
	}
	if( !c.SelectValue( rgb ))
	{
		c.AddItem( "Custom", rgb );
		c.Select( c.Count() - 1 );
	}
}

static const struct { const char *name; const char *value; } s_HudColors[] =
{
	{ "Classic (yellow)", "255 160 0" },
	{ "Green", "50 250 50" },
	{ "Blue", "70 150 255" },
	{ "Red", "250 60 50" },
	{ "White", "255 255 255" },
};

void CSteamOptions::SetHudColorCombo( CSteamCombo &c, const char *rgb )
{
	c.Clear();
	for( size_t i = 0; i < V_ARRAYSIZE( s_HudColors ); i++ )
		c.AddItem( s_HudColors[i].name, s_HudColors[i].value );
	int r = 255, g = 160, b = 0;
	sscanf( rgb ? rgb : "", "%d %d %d", &r, &g, &b );
	char v[32];
	snprintf( v, sizeof( v ), "%d %d %d", r, g, b );
	if( !c.SelectValue( v ))
	{
		c.AddItem( "Custom", v );
		c.Select( c.Count() - 1 );
	}
}

void CSteamOptions::UpdateHudPreview()
{
	int r = 255, g = 160, b = 0;
	sscanf( hudColor.GetValue(), "%d %d %d", &r, &g, &b );
	hudPreview.r = r; hudPreview.g = g; hudPreview.b = b;
}

void CSteamOptions::UpdateCrosshairPreview()
{
	int r = 50, g = 250, b = 50;
	sscanf( crossColor.GetValue(), "%d %d %d", &r, &g, &b );
	crossImage.r = r; crossImage.g = g; crossImage.b = b;
	crossImage.sizeIdx = bound( 0, crossSize.GetSelected(), 3 );
	crossImage.translucent = crossTrans.bChecked;
	UpdateOwnCrosshair(); // the same color
}

void CSteamOptions::UpdateLogoPreview()
{
	const char *file = sprayList.GetValue();
	logoImage.hImage = ( file && *file ) ? EngFuncs::PIC_Load( file, 0 ) : 0;
	int r = 255, g = 255, b = 255;
	sscanf( sprayColor.GetValue(), "%d %d %d", &r, &g, &b );
	bool png = file && strlen( file ) > 4 && !stricmp( file + strlen( file ) - 4, ".png" );
	logoImage.r = png ? 255 : r;
	logoImage.g = png ? 255 : g;
	logoImage.b = png ? 255 : b;
}

void CSteamOptions::Apply()
{
	// fs_mount_hd has two boxes ("Enable HD models" on Video, "Enable original models" on Lock): each
	// wrote its own copy and the later one undid the other, so HD never got turned on. The changed one wins
	const int hdOld = EngFuncs::GetCvarFloat( "fs_mount_hd" ) ? 1 : 0;
	const int srcOld = (int)EngFuncs::GetCvarFloat( "ui_serverlist_src" );
	char langOld[32];
	Q_strncpy( langOld, EngFuncs::GetCvarString( "ui_language" ), sizeof( langOld ));

	FOR_EACH_VEC( m_Editables, i )
		m_Editables[i]->WriteCvar();

	const int hd = ( hiModels.bChecked ? 1 : 0 ) != hdOld ? ( hiModels.bChecked ? 1 : 0 ) : ( originalModels.bChecked ? 0 : 1 );
	EngFuncs::CvarSetValue( "fs_mount_hd", hd );
	hiModels.bChecked = hd; originalModels.bChecked = !hd;
	if( hd != hdOld )
		EngFuncs::ClientCmd( false, "host_writeconfig\n" ); // vfs.cfg now: it applies at the next start

	// the own crosshair has its color in one setting with the see-through part ("r g b a")
	if( xOn.bChecked )
	{
		int r = 50, g = 250, b = 50;
		char v[32];
		sscanf( crossColor.GetValue(), "%d %d %d", &r, &g, &b );
		snprintf( v, sizeof( v ), "%d %d %d %d", r, g, b, crossTrans.bChecked ? 160 : 255 );
		EngFuncs::CvarSetString( "xhair_color", v );
	}

	EngFuncs::CvarSetString( "cl_ticket_generator", EngFuncs::GetCvarFloat( "ui_steam_login" ) ? "steam" : "revemu2013" );

	// spray: copy/remap the chosen logo like the original GameUI does
	const char *file = sprayList.GetValue();
	if( file && *file )
	{
		EngFuncs::CvarSetString( "cl_logofile", sprayList.GetText());
		EngFuncs::CvarSetString( "cl_logocolor", sprayColor.GetValue());
		EngFuncs::DeleteFile( "logos/remapped.png" );
		EngFuncs::DeleteFile( "logos/remapped.bmp" );
		size_t len = strlen( file );
		if( len > 4 && !stricmp( file + len - 4, ".png" ))
		{
			int flen = 0;
			void *data = EngFuncs::COM_LoadFile( file, &flen );
			if( data )
			{
				EngFuncs::COM_SaveFile( "logos/remapped.png", data, flen );
				EngFuncs::COM_FreeFile( data );
				EngFuncs::CvarSetString( "cl_logoext", "png" );
			}
		}
		else if( CBMP *bmp = CBMP::LoadFile( file ))
		{
			byte rgb[3] = { 255, 255, 255 };
			int r, g, b;
			if( sscanf( sprayColor.GetValue(), "%d %d %d", &r, &g, &b ) == 3 )
			{
				rgb[0] = r; rgb[1] = g; rgb[2] = b;
			}
			bmp->RemapLogo( 1, rgb, false );
			bmp->Save( "logos/remapped.bmp" );
			EngFuncs::CvarSetString( "cl_logoext", "bmp" );
			delete bmp;
		}
	}

	// video mode / window / renderer
	int fullscreen = windowed.bChecked ? 0 : 1;
	int mode = atoi( resolution.GetValue());
	if( mode < 0 ) mode = m_iOrigMode; // "(now)": the window stays as it is
	if( renderer.Count() && stricmp( renderer.GetValue(), m_szOrigRenderer ))
	{
		EngFuncs::CvarSetString( "r_refdll", renderer.GetValue());
		// Mac: Metal is used only when picked here (OpenGL is the default)
		EngFuncs::CvarSetValue( "r_metal", !stricmp( renderer.GetValue(), "gles3compat" ) ? 1.0f : 0.0f );
		EngFuncs::CvarSetValue( "r_metal_v2", 1.0f );
	}
	if(( mode != m_iOrigMode || fullscreen != m_iOrigFullscreen ) && EngFuncs::GetCvarFloat( "host_allow_restart" ) != 0.0f )
	{
		// like the Windows game: a new video mode starts the game again, and Options opens on the Video
		// page (changed while running, the menu lost all its text). The mode is saved, then used at the start
		EngFuncs::CvarSetValue( "vid_mode", mode );
		// the engine starts at width x height (vid_mode is only stored)
		int mw = 0, mh = 0;
		const char *ms = EngFuncs::GetModeString( mode );
		if( ms && sscanf( ms, "%dx%d", &mw, &mh ) == 2 && mw > 0 && mh > 0 )
		{
			EngFuncs::CvarSetValue( "width", mw );
			EngFuncs::CvarSetValue( "height", mh );
		}
		EngFuncs::CvarSetValue( "fullscreen", fullscreen );
		EngFuncs::CvarSetValue( "ui_reopen_video", 1 );
		m_iOrigMode = mode;
		m_iOrigFullscreen = fullscreen;
		EngFuncs::ClientCmd( false, "host_writeconfig\nhost_restart\n" );
	}
	else if( stricmp( langOld, EngFuncs::GetCvarString( "ui_language" )) && EngFuncs::GetCvarFloat( "host_allow_restart" ) != 0.0f )
	{
		// the menu, the HUD and the game's messages read their texts at the start: in the new language
		// after a restart (saved in vfs.cfg first), on the server the game was on
		EngFuncs::ClientCmd( false, "host_writeconfig\nhost_restart\n" );
	}
	else if( mode != m_iOrigMode || fullscreen != m_iOrigFullscreen )
	{
		if( fullscreen == 0 && m_iOrigFullscreen != 0 )
			EngFuncs::CvarSetValue( "fullscreen", 0 );
		EngFuncs::ClientCmdF( true, "vid_setmode %i\n", mode );
		EngFuncs::CvarSetValue( "vid_mode", mode );
		if( fullscreen != 0 )
			EngFuncs::CvarSetValue( "fullscreen", fullscreen );
		m_iOrigMode = mode;
		m_iOrigFullscreen = fullscreen;
	}

	// remember the new state as the "original" for a later Cancel
	FOR_EACH_VEC( m_Editables, i )
		m_Editables[i]->Reload();
	for( int i = 0; i < 256; i++ )
	{
		delete[] m_SavedBinds[i];
		const char *b = EngFuncs::KEY_GetBinding( i );
		m_SavedBinds[i] = b ? StringCopy( b ) : NULL;
	}
	EngFuncs::ClientCmd( false, "host_writeconfig\n" );

	// own Steam Web API key: kept in its own file, never in config.cfg
	char key[65];
	int n = 0;
	for( const char *c = apiKey.GetBuffer(); *c && n < 64; c++ )
		if( isalnum( (unsigned char)*c )) key[n++] = *c;
	key[n] = 0;
	// a new key or another list source: the launcher makes / fetches the list again at the next
	// start, not only when it is a day old
	bool changed = srcOld != (int)EngFuncs::GetCvarFloat( "ui_serverlist_src" );
	{
		int olen = 0;
		char *old = (char *)EngFuncs::COM_LoadFile( "steam_api_key.txt", &olen );
		int k = 0;
		if( old ) while( k < olen && isalnum( (unsigned char)old[k] )) k++;
		if( k != n || ( n && strncmp( old, key, n ))) changed = true;
		if( old ) EngFuncs::COM_FreeFile( old );
	}
	if( n )
	{
		strcat( key, "\n" );
		EngFuncs::COM_SaveFile( "steam_api_key.txt", key, n + 1 );
	}
	else
		EngFuncs::DeleteFile( "steam_api_key.txt" );
	// the list's web address: http(s) only, no spaces or quotes (the launcher hands it to curl)
	{
		char url[202];
		int m = 0;
		for( const char *c = listUrl.GetBuffer(); *c && m < 200; c++ )
			if( *c > ' ' && *c < 127 && *c != '"' && *c != '\'' && *c != '\\' && *c != '`' ) url[m++] = *c;
		url[m] = 0;
		if( m && strncasecmp( url, "http://", 7 ) && strncasecmp( url, "https://", 8 )) m = 0;
		int olen = 0;
		char *old = (char *)EngFuncs::COM_LoadFile( "serverlist_url.txt", &olen );
		int k = 0;
		if( old ) while( k < olen && old[k] > ' ' ) k++;
		if( k != m || ( m && strncmp( old, url, m ))) changed = true;
		if( old ) EngFuncs::COM_FreeFile( old );
		if( m ) { url[m] = '\n'; EngFuncs::COM_SaveFile( "serverlist_url.txt", url, m + 1 ); }
		else EngFuncs::DeleteFile( "serverlist_url.txt" );
	}
	if( changed )
		EngFuncs::COM_SaveFile( "steam_list_refresh", "1\n", 2 );
}

void CSteamOptions::Cancel()
{
	FOR_EACH_VEC( m_Editables, i )
		m_Editables[i]->DiscardChanges();
	// restore bindings
	for( int i = 0; i < 256; i++ )
	{
		const char *cur = EngFuncs::KEY_GetBinding( i );
		const char *old = m_SavedBinds[i];
		if(( cur ? cur : "" )[0] == 0 && ( old ? old : "" )[0] == 0 ) continue;
		if( cur && old && !strcmp( cur, old )) continue;
		EngFuncs::KEY_SetBinding( i, old ? old : "" );
	}
	if( EngFuncs::GetCvarFloat( "voice_test" )) EngFuncs::CvarSetValue( "voice_test", 0 );
	Hide();
}

static void UnbindCommand( const char *command )
{
	for( int i = 0; i < 256; i++ )
	{
		const char *b = EngFuncs::KEY_GetBinding( i );
		if( b && !stricmp( b, command ))
			EngFuncs::KEY_SetBinding( i, "" );
	}
}

// the label of an action as the list shows it ("Jump"), or the command itself
static void ActionName( const char *bind, char *out, int size )
{
	static CSteamKeysModel all; // unfiltered
	all.Update();
	FOR_EACH_VEC( all.entries, i )
		if( all.entries[i].bind[0] && !stricmp( all.entries[i].bind, bind ))
		{
			int n = 0;
			for( const char *c = all.entries[i].display; *c && n < size - 1; c++ )
			{
				if( *c == '^' && c[1] >= '0' && c[1] <= '9' ) { c++; continue; }
				out[n++] = *c;
			}
			out[n] = 0;
			return;
		}
	Q_strncpy( out, bind, size );
}

void CSteamOptions::StartGrab( int slot )
{
	int line = keyList.GetCurrentIndex();
	if( !keysModel.IsLineUsable( line ))
	{
		PlayLocalSound( uiStatic.sounds[SND_BUZZ] );
		return;
	}
	m_iGrabSlot = slot;
	char action[96];
	ActionName( keysModel.entries[line].bind, action, sizeof( action ));
	// right in the list, no window: the cell waits for the next key, mouse button or wheel
	keysModel.iCaptureLine = line;
	keysModel.iCaptureSlot = slot;
	m_bCapturing = true;
	snprintf( m_szKeyNote, sizeof( m_szKeyNote ), T( "Press the key or mouse button for %s (%s). Esc or a click elsewhere cancels." ),
		action, slot ? "alternate" : "key" );
}

void CSteamOptions::StopCapture()
{
	m_bCapturing = false;
	keysModel.iCaptureLine = -1;
}

struct cvar_info_api_t { int version; const char *(*Default)( const char *name ); const char *(*Desc)( const char *name ); };

void CSteamOptions::Draw()
{
	BaseClass::Draw();
	DrawTip();
}

// the setting's tooltip after the mouse has rested on it 0.6 s (wrapped, kept on the screen)
void CSteamOptions::DrawTip()
{
	CMenuEditable *hover = NULL;
	if( !g_pSteamPopup && !g_bCursorDown ) // no list or right-click menu open
	{
		FOR_EACH_VEC( m_Editables, i )
		{
			CMenuEditable *e = m_Editables[i];
			if( ShownNow( e ) && e->CvarName() && UI_CursorInRect( e->GetRenderPosition(), e->GetRenderSize()))
			{
				hover = e;
				break;
			}
		}
	}
	if( hover != m_pTipItem )
	{
		m_pTipItem = hover;
		m_iTipSince = uiStatic.realTime;
	}
	const char *tip = hover ? T( TipFor( hover->CvarName())) : NULL; // translated before it is wrapped
	if( !tip || uiStatic.realTime - m_iTipSince < 600 )
		return;

	// words into lines of at most maxw
	HFont f = SmallFont();
	const int maxw = S( 300 ), lineh = S( 16 );
	char lines[8][256];
	int n = 0, widest = 0;
	lines[0][0] = 0;
	for( const char *p = tip; *p && n < 8; )
	{
		while( *p == ' ' ) p++;
		const char *w = p;
		while( *p && *p != ' ' ) p++;
		char word[128];
		int wl = Q_min( (int)( p - w ), (int)sizeof( word ) - 1 );
		memcpy( word, w, wl ); word[wl] = 0;
		if( !wl ) break;
		char test[256];
		snprintf( test, sizeof( test ), "%s%s%s", lines[n], lines[n][0] ? " " : "", word );
		if( lines[n][0] && TextWide( f, test ) > maxw )
		{
			if( ++n >= 8 ) break;
			Q_strncpy( lines[n], word, sizeof( lines[n] ));
		}
		else Q_strncpy( lines[n], test, sizeof( lines[n] ));
	}
	if( n < 8 && lines[n][0] ) n++;
	for( int i = 0; i < n; i++ )
		widest = Q_max( widest, TextWide( f, lines[i] ));
	int tw = widest + S( 12 ), th = n * lineh + S( 8 );
	int tx = Q_min( uiStatic.cursorX + S( 14 ), ScreenWidth - tw - 2 );
	int ty = uiStatic.cursorY + S( 20 );
	if( ty + th > ScreenHeight - 2 ) ty = uiStatic.cursorY - th - S( 6 );
	UI_FillRect( tx, ty, tw, th, ControlDarkBG );
	UI_DrawRectangleExt( tx, ty, tw, th, BorderBright, 1 );
	for( int i = 0; i < n; i++ )
		Text( f, tx + S( 6 ), ty + S( 4 ) + i * lineh, tw - S( 12 ), lineh, lines[i], BrightText );
}

bool CSteamOptions::OpenCvarMenu( bool open )
{
	m_pCvarItem = NULL;
	FOR_EACH_VEC( m_Editables, i )
	{
		CMenuEditable *e = m_Editables[i];
		if( !ShownNow( e ) || !e->CvarName() || !e->CvarName()[0] || !UI_CursorInRect( e->GetRenderPosition(), e->GetRenderSize()))
			continue;
		m_pCvarItem = e;
		break;
	}
	if( !m_pCvarItem || !open )
		return m_pCvarItem != NULL;
	const char *name = m_pCvarItem->CvarName();
	cvar_info_api_t *api = EngFuncs::textfuncs.pfnGetNativeObject ? (cvar_info_api_t *)EngFuncs::textfuncs.pfnGetNativeObject( "CvarInfoAPI" ) : NULL;
	const char *def = api && api->version >= 1 ? api->Default( name ) : NULL;
	snprintf( m_szCvarDefault, sizeof( m_szCvarDefault ), "%s", def ? def : "" );
	snprintf( m_szCvarLine, sizeof( m_szCvarLine ), T( "Console: %s \"%s\"" ), name, EngFuncs::GetCvarString( name ));
	if( def )
		snprintf( m_szCvarReset, sizeof( m_szCvarReset ), T( "Back to the default (\"%.40s\")" ), def );
	else
		snprintf( m_szCvarReset, sizeof( m_szCvarReset ), "Back to the default" );
	cvarMenu.Reset();
	cvarMenu.Add( m_szCvarLine, CEventCallback(), false );
	cvarMenu.Add( m_szCvarReset, VoidCb( &CSteamOptions::ResetCvarItem ), def != NULL && strcmp( def, EngFuncs::GetCvarString( name )));
	cvarMenu.SetOwner( &btnGameReset );
	cvarMenu.Open( uiStatic.cursorX, uiStatic.cursorY );
	return true;
}

// like any change here: shown at once, saved with Apply / OK
void CSteamOptions::ResetCvarItem()
{
	if( !m_pCvarItem )
		return;
	if( m_pCvarItem->CvarType() == CMenuEditable::CVAR_STRING )
		m_pCvarItem->SetCvarString( m_szCvarDefault );
	else
		m_pCvarItem->SetCvarValue( atof( m_szCvarDefault ));
	m_pCvarItem->UpdateEditable();
	UpdateCrosshairPreview();
}

bool CSteamOptions::KeyDown( int key )
{
	if( !m_bCapturing && key == K_MOUSE2 )
	{
		m_bCvarMenuDown = OpenCvarMenu( false ); // opened when the button comes up (the popup takes clicks)
		if( m_bCvarMenuDown ) return true;
	}
	if( !m_bCapturing )
		return BaseClass::KeyDown( key );
	int line = keysModel.iCaptureLine, slot = keysModel.iCaptureSlot;
	m_iSwallowUp = key;
	if( key == K_ESCAPE || UI::Key::IsConsole( key ))
	{
		StopCapture();
		m_szKeyNote[0] = 0;
		return true;
	}
	if( key == K_MOUSE1 )
	{
		// the left button binds only on the waiting cell: a click anywhere else cancels
		int row, col;
		bool onCell = keyList.CellAtCursor( row, col ) && row == line && col == slot + 1;
		StopCapture();
		if( onCell ) GotKey( key );
		else { m_szKeyNote[0] = 0; m_iSwallowUp = -1; return BaseClass::KeyDown( key ); }
		return true;
	}
	StopCapture();
	GotKey( key );
	return true;
}

bool CSteamOptions::KeyUp( int key )
{
	if( key == K_MOUSE2 && m_bCvarMenuDown )
	{
		m_bCvarMenuDown = false;
		OpenCvarMenu( true );
		return true;
	}
	if( key == m_iSwallowUp )
	{
		m_iSwallowUp = -1;
		return true;
	}
	return BaseClass::KeyUp( key );
}

// the dropdowns: every key and mouse button by its shown name; mouse first, then letters,
// numbers, F keys, the rest
void CSteamOptions::FillKeyCombos()
{
	CSteamCombo *c[] = { &keyCombo, &altCombo };
	bool added[256] = {};
	int order[512], n = 0; // (was 256: about 310 go in, it ran over and the lists came out short)
	for( int k = K_MOUSE1; k <= K_MOUSE5; k++ ) order[n++] = k;
	order[n++] = K_MWHEELUP; order[n++] = K_MWHEELDOWN;
	for( int k = 'a'; k <= 'z'; k++ ) order[n++] = k;
	for( int k = '0'; k <= '9'; k++ ) order[n++] = k;
	for( int k = K_F1; k < K_F1 + 12; k++ ) order[n++] = k;
	for( int k = 1; k < 256; k++ ) order[n++] = k;
	for( int i = 0; i < 2; i++ ) { c[i]->Clear(); c[i]->AddItem( "(none)", "-1" ); }
	for( int i = 0; i < n; i++ )
	{
		int k = order[i];
		if( k <= 0 || k > 255 || added[k] || k == K_ESCAPE || ( k >= K_JOY1 && k <= K_AUX32 )) continue;
		if( k >= 'A' && k <= 'Z' ) continue; // the same keys as a-z
		char name[32], val[8];
		CSteamKeysModel::FormatSteamKey( k, name, sizeof( name ));
		if( !name[0] || name[0] == '0' && name[1] == 'X' ) continue;
		added[k] = true;
		snprintf( val, sizeof( val ), "%d", k );
		for( int j = 0; j < 2; j++ ) c[j]->AddItem( name, val );
	}
	SyncKeyCombos();
}

void CSteamOptions::SyncKeyCombos()
{
	int line = keyList.GetCurrentIndex();
	bool ok = keyList.bPicked && keysModel.IsLineUsable( line );
	keyCombo.SetGrayed( !ok );
	altCombo.SetGrayed( !ok );
	char v[8];
	snprintf( v, sizeof( v ), "%d", ok ? keysModel.entries[line].pad[0] : -1 );
	keyCombo.SelectValue( v );
	snprintf( v, sizeof( v ), "%d", ok ? keysModel.entries[line].pad[1] : -1 );
	altCombo.SelectValue( v );
}

void CSteamOptions::KeyComboChanged( int slot )
{
	int line = keyList.GetCurrentIndex();
	if( !keysModel.IsLineUsable( line )) return;
	CSteamCombo &c = slot ? altCombo : keyCombo;
	int k = atoi( c.GetValue( ));
	StopCapture();
	if( k < 0 )
	{
		int cur = keysModel.entries[line].pad[slot];
		if( cur >= 0 ) EngFuncs::KEY_SetBinding( cur, "" );
		char action[96];
		ActionName( keysModel.entries[line].bind, action, sizeof( action ));
		snprintf( m_szKeyNote, sizeof( m_szKeyNote ), "%s has no %s now.", action, slot ? "alternate key" : "key" );
		keysModel.Update();
		SyncKeyCombos();
		return;
	}
	m_iGrabSlot = slot;
	GotKey( k );
}

// "Set new key" / double click / Enter: the empty one of the two, else the Key
void CSteamOptions::SetKey()
{
	int line = keyList.GetCurrentIndex();
	if( !keysModel.IsLineUsable( line ))
	{
		PlayLocalSound( uiStatic.sounds[SND_BUZZ] );
		return;
	}
	const CMenuKbActListModel::entry_t &e = keysModel.entries[line];
	StartGrab( e.pad[0] >= 0 && e.pad[1] < 0 ? 1 : 0 );
}

void CSteamOptions::KeyRowClicked()
{
	int col = keyList.iClickCol;
	if( col == 1 || col == 2 )
		StartGrab( col - 1 );
}

void CSteamOptions::FindChanged()
{
	Q_strncpy( keysModel.szFilter, findKeys.GetBuffer(), sizeof( keysModel.szFilter ));
	keysModel.Update();
	keyList.SetCurrentIndex( 0 );
	keyList.bPicked = false;
}

void CSteamOptions::GotKey( int key )
{
	CSteamOptions *self = s_pThis;
	int line = self->keyList.GetCurrentIndex();
	if( !self->keysModel.IsLineUsable( line )) return;
	CMenuKbActListModel::entry_t e = self->keysModel.entries[line];
	const char *bind = e.bind;
	int slot = self->m_iGrabSlot ? 1 : 0;
	char keyName[32], action[96];
	CSteamKeysModel::FormatSteamKey( key, keyName, sizeof( keyName ));
	ActionName( bind, action, sizeof( action ));

	char old[128] = "";
	const char *ob = EngFuncs::KEY_GetBinding( key );
	if( ob ) Q_strncpy( old, ob, sizeof( old ));
	if( old[0] && !stricmp( old, bind ))
	{
		snprintf( self->m_szKeyNote, sizeof( self->m_szKeyNote ), "%s is already a key for %s.", keyName, action );
		return;
	}

	int other = e.pad[1 - slot];
	if( e.pad[slot] >= 0 ) EngFuncs::KEY_SetBinding( e.pad[slot], "" ); // replaced, the other key stays
	EngFuncs::KEY_SetBinding( key, bind );
	CSteamKeysModel::SetPreferred( bind, slot == 0 ? key : other );

	// a key taken from another action: say so (it was silent, and that action lost its key)
	if( old[0] )
	{
		char was[96];
		ActionName( old, was, sizeof( was ));
		int still[2];
		CMenuKbActListModel::LookupBoundKeys( old, still );
		snprintf( self->m_szKeyNote, sizeof( self->m_szKeyNote ), "%s was the key for %s: now it is %s.%s",
			keyName, was, action, still[0] < 0 ? " That action has no key now." : "" );
	}
	else
		snprintf( self->m_szKeyNote, sizeof( self->m_szKeyNote ), "%s now has %s as its %s.", action, keyName, slot ? "alternate key" : "key" );

	self->keysModel.Update();
	self->SyncKeyCombos();
	EngFuncs::PlayLocalSound( uiStatic.sounds[SND_LAUNCH] );
}

void CSteamOptions::ClearKey()
{
	int line = keyList.GetCurrentIndex();
	if( !keysModel.IsLineUsable( line ))
	{
		PlayLocalSound( uiStatic.sounds[SND_BUZZ] );
		return;
	}
	char action[96];
	ActionName( keysModel.entries[line].bind, action, sizeof( action ));
	UnbindCommand( keysModel.entries[line].bind );
	snprintf( m_szKeyNote, sizeof( m_szKeyNote ), "%s has no key now.", action );
	StopCapture();
	keysModel.Update();
	SyncKeyCombos();
}

void CSteamOptions::DefaultKeys()
{
	char *afile = (char *)EngFuncs::COM_LoadFile( "gfx/shell/kb_def.lst", NULL );
	if( !afile ) return;
	char *pfile = afile;
	char token[1024];
	for( int i = 0; i < 256; i++ ) EngFuncs::KEY_SetBinding( i, "" );
	while(( pfile = EngFuncs::COM_ParseFile( pfile, token, sizeof( token ))) != NULL )
	{
		char key[32];
		Q_strncpy( key, token, sizeof( key ));
		pfile = EngFuncs::COM_ParseFile( pfile, token, sizeof( token ));
		if( !pfile ) break;
		if( key[0] == '\\' && key[1] == '\\' ) { key[0] = '\\'; key[1] = 0; }
		EngFuncs::ClientCmdF( true, "bind \"%s\" \"%s\"\n", key, token );
	}
	EngFuncs::COM_FreeFile( afile );
	keysModel.Update();
}

// ---- content lock: the password's hash in ui_contentlock (saved); blood off while it is set
static void LockHash( const char *pw, char *out, int size )
{
	unsigned long long h = 1469598103934665603ULL;
	const char *salt = "cs16-mac-content-lock:";
	for( const char *c = salt; *c; c++ ) { h ^= (unsigned char)*c; h *= 1099511628211ULL; }
	for( const char *c = pw; *c; c++ ) { h ^= (unsigned char)*c; h *= 1099511628211ULL; }
	snprintf( out, size, "%016llx", h );
}

static void SetBlood( bool on )
{
	const char *v[] = { "violence_hblood", "violence_ablood", "violence_hgibs", "violence_agibs" };
	for( int i = 0; i < 4; i++ ) EngFuncs::CvarSetValue( v[i], on ? 1.0f : 0.0f );
}

static bool ContentLocked( void )
{
	const char *l = EngFuncs::GetCvarString( "ui_contentlock" );
	return l && l[0];
}

// every frame: the violence_* settings aren't saved, so a lock is put back on at every start
void UI_ContentLockFrame( void )
{
	static bool registered;
	if( !registered ) { EngFuncs::CvarRegister( "ui_contentlock", "", FCVAR_ARCHIVE ); registered = true; }
	if( ContentLocked() && EngFuncs::GetCvarFloat( "violence_hblood" ) != 0.0f )
		SetBlood( false );
}

void CSteamOptions::UpdateLockStatus()
{
	bool locked = ContentLocked();
	btnLock.szName = locked ? "Unlock" : "Lock";
	Q_strncpy( m_szLockStatus, locked ? "The content lock is ON: blood is hidden. Enter the password to turn it off."
		: "The content lock is off. Enter a password to turn it on.", sizeof( m_szLockStatus ));
}

void CSteamOptions::LockPressed()
{
	const char *pw = lockPw.GetBuffer();
	if( !pw || !pw[0] )
	{
		Q_strncpy( m_szLockStatus, "Type a password first.", sizeof( m_szLockStatus ));
		PlayLocalSound( uiStatic.sounds[SND_BUZZ] );
		return;
	}
	char h[32];
	LockHash( pw, h, sizeof( h ));
	if( !ContentLocked( ))
	{
		EngFuncs::CvarSetString( "ui_contentlock", h );
		SetBlood( false );
		UpdateLockStatus();
	}
	else if( !strcmp( h, EngFuncs::GetCvarString( "ui_contentlock" )))
	{
		EngFuncs::CvarSetString( "ui_contentlock", "" );
		SetBlood( true );
		UpdateLockStatus();
	}
	else
	{
		Q_strncpy( m_szLockStatus, "Wrong password: the content lock stays on.", sizeof( m_szLockStatus ));
		PlayLocalSound( uiStatic.sounds[SND_BUZZ] );
	}
	lockPw.Clear();
	EngFuncs::ClientCmd( false, "host_writeconfig\n" ); // kept even if the game is closed without OK
}

ADD_MENU( menu_steamoptions, CSteamOptions, UI_SteamOptions_Menu );
