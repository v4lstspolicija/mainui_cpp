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
// the Custom tab's window: wider for the picture on the right, taller for its three groups
static const int CUSTOM_EXTRA_W = 226;
static const int CUSTOM_EXTRA_H = 70;
static const int CUSTOM_TAB = 7;
static const int GAME_TAB = 8; // weapon, kill feed, radar, own crosshair: the same big window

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

// the Game tab's own crosshair (client xhair_*), drawn like the game draws it (sizes for a 480 high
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
		float k = S( 100 ) / 100.0f * 2.25f;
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
	CSteamPage pMulti, pKeys, pMouse, pAudio, pVideo, pVoice, pLock, pAdv, pGame;
	// lock (Windows' OptionsSubAdvanced: content lock, addons, original models, detail textures)
	CSteamLabel lLockHead, lLockText, lLockPw, lLockStatus, lContentHead, lContentNote;
	CSteamEntry lockPw;
	CSteamButton btnLock;
	CSteamCheck addonsFolder, originalModels;
	char m_szLockStatus[160];
	void LockPressed();
	void UpdateLockStatus();
	CSteamButton btnOK, btnCancel, btnApply;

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
	CSteamCheck voiceEnable, micBoost;
	CSteamLabel lTransmit, lReceive, lMilesVoice;
	CSteamSlider voiceTransmit, voiceReceive;
	CSteamButton btnTestMic;
	CMicMeter micMeter;

	// advanced (Steam's "Lock" tab: content lock, add-ons folder and "original models" did nothing
	// here or repeated the Multiplayer tab, so it holds the HUD and menu settings now)
	CSteamCheck detailTex, devConsole, macFKeys, steamLogin;
	CSteamLabel lHudSection, lHudScale, lHudText, lDim, lOther;
	CSteamCombo hudScale, hudColor;
	CSteamSlider hudText, menuDim;
	CSteamLabel lHudColor;
	CSteamButton btnHudColor;
	CHudColorPreview hudPreview;
	void UpdateHudPreview();
	// optional own Steam Web API key (cstrike/steam_api_key.txt, read by the launcher):
	// empty = download the ready server list from the kit website
	CSteamLabel lApiKey, lApiKeyNote;
	CSteamEntry apiKey;
	CSteamLabel lListSrc;
	CSteamLabel lServers;
	CMenuBitmap macArt;   // resource/mac.png: the picture of this Mac version (Custom page)
	void FitToTab();      // the Custom page is bigger (room for the picture): the window follows the tab
	CSteamButton btnKeyLink, btnListInfo;
	CSteamMessageBox listInfoBox;
	CSteamCombo listSrc; // ui_serverlist_src

	// game: how the weapon is held, kill feed, radar, own crosshair
	CSteamLabel lWeapon, lVmFov, lVmX, lVmY, lVmZ, lBob, lFeed, lFeedLines, lRadar, lRadarZoom, lXhair, lXSize, lXGap, lXThick, lXNote;
	CSteamSlider vmFov, vmX, vmY, vmZ, xSize, xGap, xThick;
	CSteamCombo bobStyle, feedLines, radarZoom;
	CSteamCheck feedInfo, feedOwn, radarNames, radarDeaths, xOn, xDot, xT, xPad, xDynamic;
	COwnCrosshairPreview xPreview;
	CSteamButton btnGameReset;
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

	CSteamPage *pages[] = { &pMulti, &pKeys, &pMouse, &pAudio, &pVideo, &pVoice, &pLock, &pAdv, &pGame };
	const char *names[] = { "GameUI_Multiplayer", "GameUI_Keyboard", "GameUI_Mouse", "GameUI_Audio", "GameUI_Video", "GameUI_Voice", "Lock", "Custom", "Game" };
	for( int i = 0; i < 9; i++ )
	{
		pages[i]->SetRect( PAGE_X, PAGE_Y, OPT_W - PAGE_X * 2, OPT_H - PAGE_Y - 46 );
		AddItem( *pages[i] );
		// Valve's last tab is "Lock" (content lock and other content options); "Custom" is ours
		tabs.AddPage( i >= 6 ? names[i] : L( names[i] ), pages[i] );
	}
	SET_EVENT_MULTI( tabs.onChanged, { CSteamOptions::s_pThis->FitToTab(); });

	// ---- Lock (OptionsSubAdvanced.res)
	LabelAt( pLock, lLockHead, Loc( "#GameUI_ContentLock", "Content lock" ), 40, 12, 300, 22 );
	lLockHead.color = BrightText;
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
	lContentHead.color = BrightText;
	addonsFolder.szName = Loc( "#GameUI_AddonsFolder", "Allow custom addon content" );
	addonsFolder.LinkCvar( "fs_mount_addon" ); // the cstrike_addon folder
	Track( addonsFolder );
	Place( pLock, addonsFolder, 40, 168, 400, 24 );
	originalModels.szName = Loc( "#GameUI_OriginalModels", "Enable original models" );
	originalModels.bInvert = true;
	originalModels.LinkCvar( "fs_mount_hd" ); // off: the HD models (cstrike_hd)
	Track( originalModels );
	Place( pLock, originalModels, 40, 192, 400, 24 );
	LabelAt( pLock, lContentNote, Loc( "#GameUI_ContentRestart", "Note: changing some content options will cause the game to exit and restart." ), 40, 250, 440, 36, true );
	lContentNote.bSmall = true;
	lContentNote.color = DimText;
	UpdateLockStatus();

	// ---- Multiplayer (cstrike/resource/OptionsSubMultiplayer.res)
	LabelAt( pMulti, lName, L( "GameUI_PlayerName" ), 40, 28, 150, 24 );
	name.LinkCvar( "name" );
	name.iMaxLength = 32;
	Track( name );
	Place( pMulti, name, 40, 52, 196, 24 );

	LabelAt( pMulti, lSpray, L( "GameUI_SpraypaintImage" ), 40, 94, 200, 24 );
	Place( pMulti, logoImage, 40, 120, 64, 64 );
	Place( pMulti, sprayList, 112, 120, 124, 24 );
	Place( pMulti, sprayColor, 112, 150, 96, 24 );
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
	Place( pMulti, btnSprayColor, 212, 150, 24, 24 );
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
	Place( pMulti, btnImportSpray, 112, 180, 124, 24 );
	for( size_t i = 0; i < V_ARRAYSIZE( s_LogoColors ); i++ )
	{
		char val[32];
		snprintf( val, sizeof( val ), "%d %d %d", s_LogoColors[i].r, s_LogoColors[i].g, s_LogoColors[i].b );
		sprayColor.AddItem( Loc( s_LogoColors[i].name, s_LogoColors[i].name + 7 ), val );
	}
	sprayList.onChanged = VoidCb( &CSteamOptions::UpdateLogoPreview );
	sprayColor.onChanged = VoidCb( &CSteamOptions::UpdateLogoPreview );
	LabelAt( pMulti, lSprayNote, L( "GameUI_SpraypaintServerNote" ), 40, 212, 230, 44, true );
	lSprayNote.bSmall = true;
	lSprayNote.color = DimText;

	LabelAt( pMulti, lCrosshair, L( "GameUI_CrosshairDescription" ), 281, 94, 181, 24 );
	Place( pMulti, crossImage, 281, 120, 64, 64 );
	Place( pMulti, crossSize, 354, 120, 108, 24 );
	crossSize.AddItem( Loc( "#Cstrike_Auto", "Auto-size" ), "auto" );
	crossSize.AddItem( Loc( "#Cstrike_Small", "Small" ), "small" );
	crossSize.AddItem( Loc( "#Cstrike_Medium", "Medium" ), "medium" );
	crossSize.AddItem( Loc( "#Cstrike_Large", "Large" ), "large" );
	crossSize.LinkCvar( "cl_crosshair_size" );
	crossSize.onChanged = VoidCb( &CSteamOptions::UpdateCrosshairPreview );
	Track( crossSize );
	Place( pMulti, crossColor, 354, 150, 80, 24 );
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
	Place( pMulti, btnCrossColor, 438, 150, 24, 24 );
	for( size_t i = 0; i < V_ARRAYSIZE( s_CrosshairColors ); i++ )
		crossColor.AddItem( Loc( s_CrosshairColors[i].name, s_CrosshairColors[i].fallback ), s_CrosshairColors[i].value );
	crossColor.LinkCvar( "cl_crosshair_color" );
	crossColor.onChanged = VoidCb( &CSteamOptions::UpdateCrosshairPreview );
	Track( crossColor );
	crossTrans.szName = L( "GameUI_Translucent" );
	crossTrans.LinkCvar( "cl_crosshair_translucent" );
	crossTrans.onChanged = VoidCb( &CSteamOptions::UpdateCrosshairPreview );
	Track( crossTrans );
	Place( pMulti, crossTrans, 281, 188, 181, 24 );

	btnAdvanced.szName = L( "GameUI_AdvancedEllipsis" );
	btnAdvanced.onReleased = UI_SteamMPAdvanced_Menu;
	Place( pMulti, btnAdvanced, 40, 260, 120, 24 );
	// CS 1.6's high quality models are the HD pack (cstrike_hd); cl_himodels did nothing for CS models.
	// The same setting as "Enable original models" on the Lock page, the other way round
	hiModels.szName = Loc( "#GameUI_HDModels", "Enable HD models" ); // Steam CS 1.6 (cstrike_hd)
	hiModels.LinkCvar( "fs_mount_hd" );
	Track( hiModels );
	Place( pMulti, hiModels, 190, 259, 300, 24 );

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
		"Advanced > Pointer acceleration (trackpad: System Settings > Trackpad > Tracking speed).", 34, 268, 440, 60, true );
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
	LabelAt( pAudio, lMiles, L( "GameUI_Miles_Audio" ), 6, 270, 480, 72, true );
	lMiles.bSmall = true;
	lMiles.color = DimText;

	// ---- Video (OptionsSubVideo.res)
	LabelAt( pVideo, lRenderer, L( "GameUI_Renderer" ), 40, 16, 90, 24 );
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
	Place( pVideo, renderer, 140, 16, 180, 24 );
	LabelAt( pVideo, lRes, L( "GameUI_Resolution" ), 40, 50, 90, 24 );
	Place( pVideo, resolution, 140, 50, 180, 24 );
	// like Steam's: "Display mode" Normal / Widescreen picks which shape of resolutions the list above shows
	// (Widescreen: every wider one, Mac screens included: a MacBook's 1470x956 is neither 16:9 nor 16:10)
	LabelAt( pVideo, lDisplay, L( "GameUI_DisplayMode" ), 40, 84, 90, 24 );
	// "Normal" = the old square-ish 4:3 screens (1024x768); the Steam game's wide ones are 16:9 and 16:10
	// (Mac screens, 1.54 to 1.6, go with 16:10)
	aspect.AddItem( "Normal (4:3)", "4:3" );
	aspect.AddItem( "Widescreen (16:9)", "16:9" );
	aspect.AddItem( "Widescreen (16:10)", "16:10" );
	aspect.onChanged = VoidCb( &CSteamOptions::FillResolutions );
	Place( pVideo, aspect, 140, 84, 180, 24 );
	windowed.szName = L( "GameUI_Windowed" );
	windowed.bInvert = true;
	windowed.LinkCvar( "fullscreen" );
	Place( pVideo, windowed, 140, 116, 200, 24 );
	wideFov.szName = L( "GameUI_WidescreenFOV" );
	wideFov.LinkCvar( "r_adjust_fov" ); // engine: the view widened to the screen's shape (off: 4:3 cut)
	Track( wideFov );
	Place( pVideo, wideFov, 140, 140, 280, 24 );
	vsync.szName = L( "GameUI_VSync" )[0] != 'G' ? L( "GameUI_VSync" ) : "Wait for vertical sync";
	vsync.LinkCvar( "gl_vsync" );
	Track( vsync );
	Place( pVideo, vsync, 140, 164, 280, 24 );
	filtering.szName = L( "GameUI_TextureFiltering" );
	filtering.bInvert = true;
	filtering.LinkCvar( "gl_texture_nearest" );
	Track( filtering );
	Place( pVideo, filtering, 140, 188, 280, 24 );
	// where Windows' "Shaders" box was (the newer Steam renderer, nothing like it here): the scene
	// drawn at 1.5x and scaled down + 16x anisotropic filtering (engine r_high_quality), off by default
	shaders.szName = "High quality picture (uses more GPU)";
	shaders.LinkCvar( "r_high_quality" );
	Track( shaders );
	Place( pVideo, shaders, 140, 212, 300, 24 );
	LabelAt( pVideo, lBright, L( "GameUI_Brightness" ), 40, 242, 90, 24 );
	brightness.Setup( 0.0f, 3.0f, 13 );
	brightness.LinkCvar( "brightness" );
	Track( brightness );
	Place( pVideo, brightness, 140, 242, 300, 36 );
	LabelAt( pVideo, lGamma, L( "GameUI_Gamma" ), 40, 283, 90, 24 );
	gamma.Setup( 1.8f, 3.0f, 13 );
	gamma.LinkCvar( "gamma" );
	Track( gamma );
	Place( pVideo, gamma, 140, 283, 300, 36 );
	LabelAt( pVideo, lVidNote, L( "GameUI_VideoRestart" ), 40, 315, 450, 48, true );
	lVidNote.bSmall = true;
	lVidNote.color = DimText;

	// ---- Voice (OptionsSubVoice.res)
	voiceEnable.szName = L( "GameUI_EnableVoice" );
	voiceEnable.LinkCvar( "voice_enable" );
	Track( voiceEnable );
	Place( pVoice, voiceEnable, 33, 32, 300, 28 );
	micBoost.szName = L( "GameUI_BoostMicrophone" );
	micBoost.LinkCvar( "voice_boost" ); // engine: microphone x2, in the test and in games
	Track( micBoost );
	Place( pVoice, micBoost, 33, 66, 250, 28 );
	LabelAt( pVoice, lTransmit, L( "GameUI_VoiceTransmitVolume" ), 42, 102, 220, 24 );
	voiceTransmit.LinkCvar( "voice_transmit_scale" );
	Track( voiceTransmit );
	Place( pVoice, voiceTransmit, 40, 122, 420, 36 );
	LabelAt( pVoice, lReceive, L( "GameUI_VoiceReceiveVolume" ), 40, 160, 220, 24 );
	voiceReceive.LinkCvar( "voice_scale" );
	Track( voiceReceive );
	Place( pVoice, voiceReceive, 40, 180, 420, 36 );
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
	Place( pVoice, micMeter, 40, 226, 158, 32 );
	Place( pVoice, btnTestMic, 40, 258, 160, 24 );
	LabelAt( pVoice, lMilesVoice, L( "GameUI_Miles_Voice" ), 43, 296, 400, 48, true );
	lMilesVoice.bSmall = true;
	lMilesVoice.color = DimText;

	// ---- Custom: settings of this Mac build (was Steam's "Lock" content-lock tab)
	LabelAt( pAdv, lHudSection, "HUD and menus", 30, 8, 300, 22 );
	lHudSection.color = BrightText;
	LabelAt( pAdv, lHudScale, "HUD size", 40, 32, 130, 24 );
	hudScale.AddItem( "Like Windows (auto)", "0" );
	hudScale.AddItem( "Medium", "1.5" );
	hudScale.AddItem( "Small (screen pixels)", "1" );
	hudScale.LinkCvar( "hud_scale" );
	Track( hudScale );
	Place( pAdv, hudScale, 180, 32, 200, 24 );

	// HUD color (health, armor, money, timer...) with a preview from the HUD's own sprites
	LabelAt( pAdv, lHudColor, "HUD color", 40, 62, 130, 24 );
	hudColor.LinkCvar( "hud_color" );
	hudColor.onChanged = VoidCb( &CSteamOptions::UpdateHudPreview );
	Track( hudColor );
	Place( pAdv, hudColor, 180, 62, 172, 24 );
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
	Place( pAdv, btnHudColor, 356, 62, 24, 24 );
	Place( pAdv, hudPreview, 180, 90, 280, 36 );

	LabelAt( pAdv, lHudText, "HUD text size", 40, 134, 130, 24 );
	hudText.Setup( 0.75f, 2.0f, 6 );
	hudText.LinkCvar( "hud_ttf_size" );
	Track( hudText );
	Place( pAdv, hudText, 180, 130, 260, 36 );
	LabelAt( pAdv, lDim, "Darken the game behind the menu", 40, 166, 140, 36, true );
	menuDim.Setup( 0.0f, 1.0f, 6 );
	menuDim.LinkCvar( "ui_ingame_dim" );
	Track( menuDim );
	Place( pAdv, menuDim, 180, 166, 260, 36 );

	LabelAt( pAdv, lOther, "Other", 30, 210, 300, 22 );
	lOther.color = BrightText;
	detailTex.szName = L( "GameUI_DetailTextures" );
	detailTex.LinkCvar( "r_detailtextures" );
	Track( detailTex );
	Place( pLock, detailTex, 40, 216, 300, 24 );
	// GoldSrc's "Enable developer console" (here the engine needs -console at start)
	devConsole.szName = Loc( "#GameUI_DeveloperConsoleCheck", "Enable developer console (~ / \xc2\xa7 key)" );
	devConsole.LinkCvar( "ui_mac_console" );
	Track( devConsole );
	Place( pAdv, devConsole, 40, 232, 440, 24 );
	// the Mac's top row as F1-F12 while playing (engine mac_fkeys, platform/apple/mac_keys.m)
	macFKeys.szName = "While playing, top row keys are F1-F12 (volume etc. need fn)";
	macFKeys.LinkCvar( "mac_fkeys" );
	Track( macFKeys );
	Place( pAdv, macFKeys, 40, 254, 440, 24 );

	// servers and Steam: the login, where the Internet list comes from, the own key
	LabelAt( pAdv, lServers, "Servers and Steam", 30, 288, 300, 22 );
	lServers.color = BrightText;
	// real Steam login on Steam-protected servers (engine cl_ticket_generator "steam"): the
	// launcher's steam_broker gets the tickets from the running Steam client
	steamLogin.szName = "Log in to servers with my Steam account (Steam must be running)";
	steamLogin.LinkCvar( "ui_steam_login" );
	Track( steamLogin );
	Place( pAdv, steamLogin, 40, 310, 440, 24 );
	LabelAt( pAdv, lListSrc, "Server list from", 40, 340, 130, 24 );
	listSrc.AddItem( "Automatic (recommended)", "0" );
	listSrc.AddItem( "Ready-made list (our server / GitHub)", "1" );
	listSrc.AddItem( "Build my own (needs a key)", "2" );
	listSrc.LinkCvar( "ui_serverlist_src" );
	Track( listSrc );
	Place( pAdv, listSrc, 180, 340, 300, 24 );
	LabelAt( pAdv, lApiKey, "Steam Web API key", 40, 370, 130, 24 );
	apiKey.bHideInput = true;
	apiKey.iMaxLength = 64;
	Place( pAdv, apiKey, 180, 370, 112, 24 );
	// where to get one, and what the list is (simple words)
	btnKeyLink.szName = "Get a key";
	SET_EVENT( btnKeyLink.onReleased, EngFuncs::ShellExecute( "https://steamcommunity.com/dev/apikey", NULL, false ));
	Place( pAdv, btnKeyLink, 298, 370, 84, 24 );
	btnListInfo.szName = "How it works";
	btnListInfo.onReleased = VoidCb( &CSteamOptions::ShowListInfo );
	Place( pAdv, btnListInfo, 388, 370, 92, 24 );
	listInfoBox.szTitle = "Server list";
	listInfoBox.SetDialogSize( 540, 420 );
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
		"While you browse, the game also probes servers and hides any that still look fake. The "
		"ticks below the list can also hide bot servers and the countries you choose.\n\n"
		"If a download fails - our server and the GitHub mirror both unreachable, or no internet "
		"- the game keeps the last list it had, so the Internet tab is never empty. A brand-new "
		"install that has no list yet uses a built-in list that ships with the game. Servers that "
		"stop answering for two weeks drop off." );
	listInfoBox.SetButtons( L( "GameUI_OK" ), NULL );
	listInfoBox.Link( this );

	// the picture of this Mac version, right of the settings
	macArt.SetPicture( "resource/mac.png" );
	Place( pAdv, macArt, 512 - PAGE_X, 14, 208, 208 );

	InitGamePage();

	// ---- buttons
	btnOK.szName = L( "GameUI_OK" );
	btnCancel.szName = L( "GameUI_Cancel" );
	btnApply.szName = L( "GameUI_Apply" );
	btnOK.bDefault = true;
	SET_EVENT_MULTI( btnOK.onReleased, { CSteamOptions::s_pThis->Apply(); EngFuncs::CvarSetValue( "voice_test", 0 ); CSteamOptions::s_pThis->Hide(); });
	btnCancel.onReleased = VoidCb( &CSteamOptions::Cancel );
	btnApply.onReleased = VoidCb( &CSteamOptions::Apply );
	btnOK.SetRect( OPT_W - 3 * 80 - 4, OPT_H - 36, 72, 24 );
	btnCancel.SetRect( OPT_W - 2 * 80 - 4, OPT_H - 36, 72, 24 );
	btnApply.SetRect( OPT_W - 80 - 4, OPT_H - 36, 72, 24 );
	AddItem( btnOK );
	AddItem( btnCancel );
	AddItem( btnApply );
}

// what NextClient-style clients let a player set up, all off / as the original until changed. The
// sliders work at once: with a game running behind the menu the weapon moves while dragging
void CSteamOptions::InitGamePage()
{
	LabelAt( pGame, lWeapon, "Weapon in your hands", 30, 8, 300, 22 );
	lWeapon.color = BrightText;
	struct { CSteamLabel &l; const char *text; CSteamSlider &s; const char *cvar; float mn, mx, snap; int ticks; } sl[] =
	{
		{ lVmFov, "Near / far", vmFov, "viewmodel_fov", 70, 110, 2, 5 },
		{ lVmX, "Left / right", vmX, "viewmodel_offset_x", -5, 5, 0.5f, 11 },
		{ lVmY, "Back / forward", vmY, "viewmodel_offset_y", -5, 5, 0.5f, 11 },
		{ lVmZ, "Down / up", vmZ, "viewmodel_offset_z", -5, 5, 0.5f, 11 },
	};
	int y = 32;
	for( auto &e : sl )
	{
		LabelAt( pGame, e.l, e.text, 40, y, 110, 24 );
		e.s.Setup( e.mn, e.mx, e.ticks );
		e.s.flSnap = e.snap;
		e.s.LinkCvar( e.cvar );
		Track( e.s );
		Place( pGame, e.s, 150, y, 220, 30 );
		y += 32;
	}
	LabelAt( pGame, lBob, "While walking", 40, y, 110, 24 );
	bobStyle.AddItem( "Swings (original)", "0" );
	bobStyle.AddItem( "Side to side", "2" );
	bobStyle.AddItem( "Steady", "1" );
	bobStyle.LinkCvar( "cl_bobstyle" );
	Track( bobStyle );
	Place( pGame, bobStyle, 156, y, 208, 24 );

	LabelAt( pGame, lFeed, "Kill messages", 30, 200, 300, 22 );
	lFeed.color = BrightText;
	LabelAt( pGame, lFeedLines, "Lines at most", 40, 224, 110, 24 );
	feedLines.AddItem( "4 (original)", "4" );
	feedLines.AddItem( "6", "6" );
	feedLines.AddItem( "8", "8" );
	feedLines.AddItem( "10", "10" );
	feedLines.LinkCvar( "hud_deathnotice_max" );
	Track( feedLines );
	Place( pGame, feedLines, 156, 224, 208, 24 );
	feedOwn.szName = "Dark bar behind your own kills and deaths";
	feedOwn.LinkCvar( "hud_deathnotice_own" );
	Track( feedOwn );
	Place( pGame, feedOwn, 40, 250, 340, 24 );
	feedInfo.szName = "Who helped, and how (servers that send it)";
	feedInfo.LinkCvar( "hud_deathnotice_info" );
	Track( feedInfo );
	Place( pGame, feedInfo, 40, 272, 340, 24 );

	LabelAt( pGame, lRadar, "Radar", 30, 306, 300, 22 );
	lRadar.color = BrightText;
	LabelAt( pGame, lRadarZoom, "Zoom", 40, 330, 110, 24 );
	radarZoom.AddItem( "Original", "1" );
	radarZoom.AddItem( "Closer (1.5x)", "1.5" );
	radarZoom.AddItem( "Closest (2x)", "2" );
	radarZoom.AddItem( "Wider (0.75x)", "0.75" );
	radarZoom.LinkCvar( "cl_radar_zoom" );
	Track( radarZoom );
	Place( pGame, radarZoom, 156, 330, 208, 24 );
	radarNames.szName = "Teammates' names";
	radarNames.LinkCvar( "cl_radar_names" );
	Track( radarNames );
	Place( pGame, radarNames, 40, 356, 160, 24 );
	radarDeaths.szName = "X where they fell";
	radarDeaths.LinkCvar( "cl_radar_deaths" );
	Track( radarDeaths );
	Place( pGame, radarDeaths, 210, 356, 170, 24 );

	// right column: the own crosshair
	LabelAt( pGame, lXhair, "Your own crosshair", 410, 8, 300, 22 );
	lXhair.color = BrightText;
	struct { CSteamCheck &c; const char *text, *cvar; int x, y; } ck[] =
	{
		{ xOn, "Use it instead of the original one", "xhair_enable", 420, 32 },
		{ xDot, "Dot in the middle", "xhair_dot", 420, 262 },
		{ xT, "No top line (T)", "xhair_t", 570, 262 },
		{ xPad, "Dark edges", "xhair_pad", 420, 284 },
		{ xDynamic, "Opens when firing", "xhair_dynamic_scale", 570, 284 },
	};
	for( auto &e : ck )
	{
		e.c.szName = e.text;
		e.c.LinkCvar( e.cvar );
		e.c.onChanged = VoidCb( &CSteamOptions::UpdateOwnCrosshair );
		Track( e.c );
		Place( pGame, e.c, e.x, e.y, e.x == 420 ? ( &e.c == &xOn ? 300 : 146 ) : 160, 24 );
	}
	Place( pGame, xPreview, 420, 62, 290, 96 );
	struct { CSteamLabel &l; const char *text; CSteamSlider &s; const char *cvar; float mn, mx; } xs[] =
	{
		{ lXSize, "Length", xSize, "xhair_size", 1, 12 },
		{ lXGap, "Gap", xGap, "xhair_gap", -4, 8 },
		{ lXThick, "Thickness", xThick, "xhair_thick", 0, 4 },
	};
	y = 166;
	for( auto &e : xs )
	{
		LabelAt( pGame, e.l, e.text, 420, y, 80, 24 );
		e.s.Setup( e.mn, e.mx, (int)( e.mx - e.mn ) + 1 );
		e.s.flSnap = 0.5f;
		e.s.LinkCvar( e.cvar );
		e.s.onChanged = VoidCb( &CSteamOptions::UpdateOwnCrosshair );
		Track( e.s );
		Place( pGame, e.s, 500, y, 210, 30 );
		y += 32;
	}
	LabelAt( pGame, lXNote, "Its color is the crosshair color of the Multiplayer tab.", 420, 310, 290, 24, true );
	lXNote.bSmall = true;
	lXNote.color = DimText;

	btnGameReset.szName = "All as original";
	btnGameReset.onReleased = VoidCb( &CSteamOptions::ResetGamePage );
	Place( pGame, btnGameReset, 590, 356, 120, 24 );
}

void CSteamOptions::UpdateOwnCrosshair()
{
	sscanf( crossColor.GetValue(), "%d %d %d", &xPreview.r, &xPreview.g, &xPreview.b );
	xPreview.a = crossTrans.bChecked ? 160 : 255;
	xPreview.on = xOn.bChecked;
	xPreview.size = xSize.flValue; xPreview.gap = xGap.flValue; xPreview.thick = xThick.flValue;
	xPreview.dot = xDot.bChecked; xPreview.tshape = xT.bChecked; xPreview.pad = xPad.bChecked;
}

// the tab's items only; like any other change it is kept with OK / Apply and undone with Cancel
void CSteamOptions::ResetGamePage()
{
	struct { CSteamSlider &s; float v; } sl[] = { { vmFov, 90 }, { vmX, 0 }, { vmY, 0 }, { vmZ, 0 }, { xSize, 4 }, { xGap, 0 }, { xThick, 0 } };
	for( auto &e : sl ) { e.s.flValue = e.v; e.s.SetCvarValue( e.v ); }
	CSteamCheck *ck[] = { &feedInfo, &feedOwn, &radarNames, &radarDeaths, &xOn, &xDot, &xT, &xPad, &xDynamic };
	for( CSteamCheck *c : ck ) { c->bChecked = false; c->SetCvarValue( 0.0f ); }
	bobStyle.SelectValue( "0" ); bobStyle.SetCvarString( "0" );
	feedLines.SelectValue( "4" ); feedLines.SetCvarString( "4" );
	radarZoom.SelectValue( "1" ); radarZoom.SetCvarString( "1" );
	UpdateOwnCrosshair();
}

void CSteamOptions::FitToTab()
{
	bool custom = tabs.Selected() == CUSTOM_TAB || tabs.Selected() == GAME_TAB;
	if( tabs.Selected() == GAME_TAB ) UpdateOwnCrosshair(); // the color may have changed on Multiplayer
	int w = OPT_W + ( custom ? CUSTOM_EXTRA_W : 0 ), h = OPT_H + ( custom ? CUSTOM_EXTRA_H : 0 );
	if( w == m_iW && h == m_iH ) return;
	m_iW = w; m_iH = h;
	tabs.SetRect( 8, 32, w - 16, h - 32 - 44 );
	CSteamPage *pages[] = { &pMulti, &pKeys, &pMouse, &pAudio, &pVideo, &pVoice, &pLock, &pAdv, &pGame };
	for( CSteamPage *pg : pages ) pg->SetRect( PAGE_X, PAGE_Y, w - PAGE_X * 2, h - PAGE_Y - 46 );
	btnOK.SetRect( w - 3 * 80 - 4, h - 36, 72, 24 );
	btnCancel.SetRect( w - 2 * 80 - 4, h - 36, 72, 24 );
	btnApply.SetRect( w - 80 - 4, h - 36, 72, 24 );
	VidInit();
}

void CSteamOptions::Show()
{
	EngFuncs::CvarSetValue( "ui_steam_login", !stricmp( EngFuncs::GetCvarString( "cl_ticket_generator" ), "steam" ) ? 1.0f : 0.0f );
	BaseClass::Show(); // Init + VidInit + Reload of all cvar-linked items
	FitToTab(); // opened on the Custom tab: its bigger size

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
	snprintf( m_szKeyNote, sizeof( m_szKeyNote ), "Press the key or mouse button for %s (%s). Esc or a click elsewhere cancels.",
		action, slot ? "alternate" : "key" );
}

void CSteamOptions::StopCapture()
{
	m_bCapturing = false;
	keysModel.iCaptureLine = -1;
}

bool CSteamOptions::KeyDown( int key )
{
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
