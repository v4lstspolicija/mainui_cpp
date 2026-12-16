/*
SteamUI.h -- VGUI2 (Steam GoldSrc GameUI) look-alike widgets for mainui
Colors and fonts come from valve/resource/TrackerScheme.res of the Steam build.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
*/
#pragma once
#ifndef STEAMUI_H
#define STEAMUI_H

#include "BaseMenu.h"
#include "BaseItem.h"
#include "BaseWindow.h"
#include "ItemsHolder.h"
#include "Field.h"
#include "Table.h"
#include "utlvector.h"

namespace SteamUI
{
// TrackerScheme.res "Colors"
enum : unsigned int
{
	BaseText        = 0xFFD8DED3, // 216 222 211
	BrightText      = 0xFFFFFFFF,
	DimText         = 0xFFA0AA95, // 160 170 149
	BrightControl   = 0xFFC4B550, // 196 181 80
	DimListText     = 0xFF758666, // 117 134 102
	ControlBG       = 0xFF4C5844, // 76 88 68
	ControlDarkBG   = 0xFF5A6A50, // 90 106 80
	WindowBG        = 0xFF3E4637, // 62 70 55
	SelectionBG     = 0xFF958831, // 149 136 49
	TitleDim        = 0xFF889180, // 136 145 128
	SliderTick      = 0xFF7F8C7F, // 127 140 127
	SliderTrack     = 0xFF1F1F1F, // 31 31 31
	BorderBright    = 0xFF889180, // 136 145 128
	BorderDark      = 0xFF282E22, // 40 46 34
	BorderSelection = 0xFF000000,
	DisabledShadow  = 0xFF75806F,
};

// fonts: "Default" Tahoma 16, "DefaultSmall" Tahoma 13
HFont Font();
HFont SmallFont();
int FontTall();
int SmallTall();
void VidInitFonts();

int WheelRows( void ); // rows per wheel event: 3 for a mouse notch, 1 for a trackpad step
int S( int v ); // scale a 1024x768-space length to screen pixels

// zoom of one window: uiStatic.scaleX/Y times zoom until the end of the scope
struct ZoomScope
{
	ZoomScope( float zoom );
	~ZoomScope();
	float sx, sy;
};
float BaseScaleY(); // uiStatic.scaleY without any window zoom
float BaseScaleX();

void Bevel( int x, int y, int w, int h, bool raised );          // 1px lit/unlit border
void Bevel( Point p, Size s, bool raised );
void Box( int x, int y, int w, int h, unsigned int fill, bool raised );
void Text( HFont f, int x, int y, int w, int h, const char *s, unsigned int col, uint justify = QM_LEFT, bool wrap = false );
void DisabledText( HFont f, int x, int y, int w, int h, const char *s, uint justify = QM_LEFT );
void Arrow( int cx, int cy, int size, bool up, unsigned int col ); // small filled triangle
void Check( int x, int y, int size, unsigned int col );
void CloseGlyph( int x, int y, int size, unsigned int col );
int TextWide( HFont f, const char *s );
}

// popup that wants to see input first (open combo box list)
class CSteamPopup
{
public:
	virtual ~CSteamPopup() {}
	virtual void DrawPopup() = 0;
	virtual bool PopupKey( int key, bool down ) = 0; // return true to eat
	virtual bool PopupMouseMove( int x, int y ) = 0;
};
extern CSteamPopup *g_pSteamPopup;



// ---------------------------------------------------------------------
// Frame: a movable VGUI window with title and close button
class CSteamFrame : public CMenuBaseWindow
{
public:
	typedef CMenuBaseWindow BaseClass;
	CSteamFrame( const char *name );

	void Draw() override;
	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override;
	bool MouseMove( int x, int y ) override;
	void Char( int key ) override;
	void Think() override;
	void VidInit() override;
	void Show() override;
	void Hide() override;

	void SetDialogSize( int w, int h ) { m_iW = w; m_iH = h; }

	// windows without a layout of their own for other sizes zoom instead: drag the bottom-right
	// corner (double-click it: back to 100%), remembered per window in ui_zoom_<name>
	bool CanZoom() const { return !bResizable && !bSizeable; }
	float Zoom();
	bool AllowsClickThrough() const override { return !bModalDim; }
	void Center();

	// called on close button / escape
	virtual void OnClose() { Hide(); }

	const char *szTitle;
	bool bModalDim;   // dim everything behind (message boxes)
	bool bShowClose;
	bool bSizeable;   // draws the resize grip (VGUI Frame::SetSizeable)
	bool bResizable;  // the user may drag the bottom-right corner (never below m_iMinW x m_iMinH)
	int m_iMinW, m_iMinH;

protected:
	void _VidInit() override;
	virtual void OnResized() {} // m_iW / m_iH changed by the user: lay the controls out again
	int m_iW, m_iH;
	bool m_bFrameResize;
	bool m_bZooming;
	float m_flZoomStart, m_flLastGripClick;
	Point m_ZoomStart;
	cvar_t *m_pZoomCvar;
	void SetZoom( float z );
	Point m_ResizeStart;
	int m_iEdge = 0; // edges being dragged: 1 left, 2 right, 4 top, 8 bottom
	int m_iResizeW, m_iResizeH;
	bool m_bDragging;
	Point m_DragStart;
	Point m_PosStart;
	bool m_bClosePressed;
	bool m_bCentered;
};

// Label
class CSteamLabel : public CMenuBaseItem
{
public:
	CSteamLabel();
	void Draw() override;
	// VGUI Label color states from .res files: 0 normal, 1 dull (LabelDimText), 2 bright
	void SetTextState( int state ) { color = state == 1 ? DimTextColor() : BaseTextColor(); }
	static unsigned int BaseTextColor();
	static unsigned int DimTextColor();
	unsigned int color;
	bool bSmall;
	bool bWrap;
	uint justify;
};

// a value that copies itself (an IP, a download address): the pointer over it underlines it and
// says "click to copy", a click puts it on the clipboard and says "Copied"
class CSteamCopyLabel : public CSteamLabel
{
public:
	typedef CSteamLabel BaseClass;
	CSteamCopyLabel();
	void Draw() override;
	bool KeyDown( int key ) override;
	const char *szCopy; // what goes on the clipboard (NULL: the shown text)
private:
	bool OverText() const;
	float m_flCopiedAt;
};

// a link: small text, right-aligned in its box, underlined under the pointer; a click fires onReleased
class CSteamLink : public CSteamLabel
{
public:
	typedef CSteamLabel BaseClass;
	CSteamLink();
	void Draw() override;
	bool KeyDown( int key ) override;
private:
	bool OverText() const;
};

// ProgressBar: sunken track, BrightControlText segments (vgui2 ProgressBar)
class CSteamProgress : public CMenuBaseItem
{
public:
	CSteamProgress() { iFlags |= QMF_INACTIVE; m_flValue = 0; m_szCvar = NULL; m_flFloor = 0; m_flShown = -1; m_iLastTime = 0; }
	void LinkCvar( const char *cvar ) { m_szCvar = cvar; }
	void SetValue( float v ) { m_szCvar = NULL; m_flValue = v; }
	// a cvar's 0..100 drawn from this point on (after a part already shown filled)
	void SetFloor( float f ) { m_flFloor = f; }
	void Reset() { m_flShown = -1; } // the next value is drawn at once, not slid to
	float GetValue() const;
	void Draw() override;
private:
	float m_flValue;
	const char *m_szCvar;	// value is cvar / 100
	float m_flFloor;
	float m_flShown;	// what is drawn: slides up to the value instead of jumping
	int m_iLastTime;
};

// Push button
class CSteamButton : public CMenuBaseItem
{
public:
	typedef CMenuBaseItem BaseClass;
	CSteamButton();
	void Draw() override;
	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override;
	bool bDefault; // draws black selection border
	bool IsHovered() const { return UI_CursorInRect( m_scPos, m_scSize ); }
};

// Check button (box + label)
class CSteamCheck : public CMenuEditable
{
public:
	typedef CMenuEditable BaseClass;
	CSteamCheck();
	void Draw() override;
	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override;
	void UpdateEditable() override;
	void LinkCvar( const char *name ) override
	{
		CMenuEditable::LinkCvar( name, CMenuEditable::CVAR_VALUE );
	}
	bool bChecked;
	bool bInvert; // checked == cvar 0
};

// Horizontal slider with tick marks (CCvarSlider)
class CSteamSlider : public CMenuEditable
{
public:
	typedef CMenuEditable BaseClass;
	CSteamSlider();
	void Draw() override;
	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override;
	void Think() override;
	void UpdateEditable() override;
	void LinkCvar( const char *name ) override
	{
		CMenuEditable::LinkCvar( name, CMenuEditable::CVAR_VALUE );
	}
	void Setup( float mn, float mx, int ticks = 11 ) { flMin = mn; flMax = mx; iTicks = ticks; }
	float flMin, flMax, flValue;
	int iTicks;
	float flSnap; // > 0: dragging lands on multiples of it (the "as original" value is easy to hit)
	const char *szMinLabel, *szMaxLabel;
private:
	bool m_bDragging;
	void SetFromCursor();
};

// Text entry (wraps CMenuField editing logic)
class CSteamEntry : public CMenuField
{
public:
	typedef CMenuField BaseClass;
	CSteamEntry();
	void VidInit() override;
	void Draw() override;
private:
	int m_iViewScroll = 0;          // first character shown (pixels decide, not the field's own scroll)
	char m_szLastText[256] = "";    // to see typing: the cursor stays on while it happens
	int m_iLastCursor = -1;
	int m_iEditTime = 0;
};

// Combo box (drop-down list)
class CSteamCombo : public CMenuEditable, public CSteamPopup
{
public:
	typedef CMenuEditable BaseClass;
	CSteamCombo();
	~CSteamCombo();
	void Draw() override;
	bool KeyDown( int key ) override;
	bool KeyUp( int key ) override;
	void UpdateEditable() override;

	void DrawPopup() override;
	bool PopupKey( int key, bool down ) override;
	bool PopupMouseMove( int x, int y ) override;

	void Clear();
	void AddItem( const char *text, const char *value ); // strings are copied
	void SetItemText( int i, const char *text );
	bool IsPopupOpen() const { return m_bOpen; }
	const char *ItemText( int i ) const { return m_Names.IsValidIndex( i ) ? m_Names[i] : ""; }
	const char *ItemValue( int i ) const { return m_Values.IsValidIndex( i ) ? m_Values[i] : ""; }
	int Count() const { return m_Names.Count(); }
	int GetSelected() const { return m_iSel; }
	const char *GetValue() const { return m_Values.IsValidIndex( m_iSel ) ? m_Values[m_iSel] : ""; }
	const char *GetValue( int i ) const { return m_Values.IsValidIndex( i ) ? m_Values[i] : ""; }
	const char *GetText() const { return bMulti ? m_szMarkText : m_Names.IsValidIndex( m_iSel ) ? m_Names[m_iSel] : ""; }
	// many choices at once: a check box in front of each, the list stays open; values are two-letter
	// codes, the ticked ones are kept as "RU RO BY"
	bool bMulti;
	const char *Marks() const { return m_szMarks; }
	void SetMarks( const char *marks );
	bool Marked( const char *value ) const;
	void Choose( int i ); // a click / Enter on entry i
	void Select( int i, bool event = false );
	bool SelectValue( const char *value, bool event = false );
	bool SelectValueFloat( float value, bool event = false );

	void LinkCvar( const char *name ) override
	{
		CMenuEditable::LinkCvar( name, CMenuEditable::CVAR_STRING );
	}

	int iVisibleRows;
private:
	void Open();
	void Close();
	CUtlVector<char*> m_Names;
	CUtlVector<char*> m_Values;
	char m_szMarks[800], m_szMarkText[1200];
	int m_iSel;
	int m_iHover;
	int m_iTop;
	bool m_bOpen;
	Point m_ListPos;
	Size m_ListSize;
	int m_iRowH;
	// the list's scrollbar (when it has more than iVisibleRows)
	int BarWidth() const;
	void BarThumb( int &ty, int &th ) const;
	void DragBar( void );
	bool m_bBarDrag;
	int m_iBarGrab;
	// the entries shown: all, or those with the typed text. m_iTop and m_iHover count in this list
	CUtlVector<int> m_Shown;
	char m_szFind[32];
	int ListY() const { return m_ListPos.y + 1 + ( bSearch ? m_iRowH + 4 : 0 ); } // under the search box
	int Rows() const { return Q_min( iVisibleRows, m_Names.Count()); }
	void UpdateShown( void );
public:
	bool bSearch; // long lists: type to find an entry (its text, or its exact value: "LV")
};

// Property sheet tab strip. Pages are separate holders added to the same window.
class CSteamTabs : public CMenuBaseItem
{
public:
	typedef CMenuBaseItem BaseClass;
	CSteamTabs();
	void AddPage( const char *name, CMenuBaseItem *page );
	void Draw() override;
	bool KeyDown( int key ) override;
	void Select( int i );
	int Selected() const { return m_iActive; }
	int iTabHeight; // in 1024x768 units
	bool bFixedTabWidth; // servers dialog style (equal widths)
	int iTabWidth;
private:
	struct tab_t { const char *name; CMenuBaseItem *page; };
	CUtlVector<tab_t> m_Tabs;
	int m_iActive;
	int TabX( int i ) const; // in screen pixels
	int TabW( int i ) const;
};

// A page: a holder that positions children relative to itself
class CSteamPage : public CMenuItemsHolder
{
public:
	typedef CMenuItemsHolder BaseClass;
	CSteamPage() : BaseClass() { iFlags &= ~QMF_INACTIVE; }
	void Draw() override;
	bool IsWindow() override { return false; }
	bool ForwardsEvents() override { return true; }
};

// List panel (column header, rows, scrollbar) on top of CMenuTable's model/logic
class CSteamList : public CMenuTable
{
public:
	typedef CMenuTable BaseClass;
	CSteamList();
	void VidInit() override;
	void Draw() override;
	bool KeyUp( int key ) override;
	bool KeyDown( int key ) override;
	bool MouseMove( int x, int y ) override;
	const char *szEmptyText;

	// optional display layout: display column i shows model column map (-1 = constant text)
	// header text may be "#lock", "#bots" or "#secure" for the classic icons
	void SetDisplayColumn( int i, int modelColumn, const char *header, float width, bool fixed, const char *constText = NULL );
	int iDispCols;
	bool bCleanCells; // "8\25" -> "8 / 25", "46 ms" -> "46"
	bool bUserMoved;  // set on the user's clicks, keys, wheel and thumb drags; the owner clears it
	bool bPicked;     // the user picked a row (click / keys): only then a row is shown selected
	int iDescFirst;   // this model column starts descending on its first click (-1 none)
	// a second sort (Shift+click on a header), if the model has it; -1: none
	bool SetSecondSort( int column, bool ascend = true );
	int iClickCol;    // the column of the last row click (display column, -1 none)
	bool CellAtCursor( int &row, int &col ); // the row / column under the mouse (false: not on a row)
	CEventCallback onRowClick; // a left click released on a row (after it is selected)
private:
	struct dispcol_t { int model; const char *header; float width; bool fixed; const char *constText; };
	dispcol_t m_Disp[MAX_TABLE_COLUMNS];
	int DisplayWidths( int listW, int *widths );
	// VGUI scrolling: wheel scrolls the view, the thumb follows the mouse
	void ScrollTo( int top );
	void ThumbRect( int &ty, int &th );
	void UpdateDrag( void ); // every frame: the pointer may be outside the list
	bool m_bThumbDrag;
	int m_iThumbGrab;
	int m_iSecondCol;
	bool m_bSecondAscend;
	// drag anywhere in the rows to scroll (touchpad / no mouse): armed on press, becomes a real
	// drag only past a small threshold so a tap still selects the row
	bool m_bBodyArmed, m_bBodyDragged;
	int m_iBodyGrabY, m_iBodyGrabTop;
	// dragging a column header's right edge changes the column's width
	int ResizeEdgeAt( void );
	int m_iResizeCol;
	int m_iResizeGrabX;
	float m_flResizeStart[MAX_TABLE_COLUMNS];
};

// a box behind a group of settings (a sunken frame, a little darker); added before its
// settings so they draw on top; clicks go through it
class CSteamCard : public CMenuBaseItem
{
public:
	CSteamCard() { iFlags |= QMF_INACTIVE; }
	void Draw() override;
};

// a help text in boxes: the paragraphs (split at blank lines, after translation) first .. last
// go into a box under a title; the others stay plain. A plain paragraph just before a box loses
// its last sentence if that ends in ':' (it would only repeat the box's title)
struct SteamSection { const char *title; int first, last; };
class CSteamRichText : public CSteamLabel
{
public:
	CSteamRichText() : sections( NULL ), numSections( 0 ) {}
	void Draw() override;
	int Layout( int x, int y, int w, bool draw ); // the height it needs, in screen pixels
	const SteamSection *sections;
	int numSections;
};

// VGUI message box ("Quit game?" etc.)
class CSteamMessageBox : public CSteamFrame
{
public:
	typedef CSteamFrame BaseClass;
	CSteamMessageBox();
	void SetMessage( const char *msg ) { message.szName = msg; }
	// the message in boxes; the window's height then follows the text (in any language)
	void SetSections( const SteamSection *s, int n ) { message.sections = s; message.numSections = n; }
	void SetButtons( const char *ok, const char *cancel ); // cancel == NULL: one button
	CEventCallback onPositive;
	CEventCallback onNegative;
	void OnClose() override;
	bool KeyDown( int key ) override;
protected:
	void _Init() override;
	void _VidInit() override;
	CSteamRichText message;
	CSteamButton ok, cancel;
	bool m_bOneButton;
};

namespace SteamUI {
// right-click menu (the server list: Connect / View server info / Add to favorites; Options:
// a setting's console name and reset)
class CSteamContextMenu : public CSteamPopup
{
public:
	CSteamContextMenu() { m_iCount = 0; m_iHover = -1; m_pOwner = NULL; }
	// item-holder callbacks (VoidCb) run on pOwner->Parent(), so pOwner must be an item of the window
	void SetOwner( CMenuBaseItem *pOwner ) { m_pOwner = pOwner; }
	void Open( int x, int y )
	{
		// as wide as the longest item ("Blacklist every server on this IP" didn't fit in 190)
		int w = S( 190 ), rh = S( 22 );
		for( int i = 0; i < m_iCount; i++ )
			w = Q_max( w, TextWide( Font(), m_Text[i] ) + S( 30 ));
		m_Pos = Point( Q_min( x, ScreenWidth - w - 2 ), Q_min( y, ScreenHeight - rh * m_iCount - 4 ));
		m_Size = Size( w, rh * m_iCount + 4 );
		m_iRowH = rh;
		m_iHover = -1;
		g_pSteamPopup = this;
	}
	void Close() { if( g_pSteamPopup == this ) g_pSteamPopup = NULL; }
	void Reset() { m_iCount = 0; }
	void Add( const char *text, CEventCallback cb, bool enabled = true )
	{
		if( m_iCount >= 8 ) return;
		m_Text[m_iCount] = text; m_Cb[m_iCount] = cb; m_bEnabled[m_iCount] = enabled; m_iCount++;
	}
	void DrawPopup() override
	{
		Box( m_Pos.x, m_Pos.y, m_Size.w, m_Size.h, ControlBG, true );
		for( int i = 0; i < m_iCount; i++ )
		{
			int ry = m_Pos.y + 2 + i * m_iRowH;
			bool hl = i == m_iHover && m_bEnabled[i];
			if( hl ) UI_FillRect( m_Pos.x + 2, ry, m_Size.w - 4, m_iRowH, SelectionBG );
			if( m_bEnabled[i] )
				Text( Font(), m_Pos.x + S( 18 ), ry, m_Size.w - S( 20 ), m_iRowH, m_Text[i], hl ? BrightText : BaseText );
			else
				DisabledText( Font(), m_Pos.x + S( 18 ), ry, m_Size.w - S( 20 ), m_iRowH, m_Text[i] );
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
		if( !UI::Key::IsLeftMouse( key ) && !( key == K_MOUSE2 )) return true;
		if( down ) return true;
		int hit = UI_CursorInRect( m_Pos, m_Size ) ? ( uiStatic.cursorY - m_Pos.y - 2 ) / Q_max( 1, m_iRowH ) : -1;
		Close();
		if( hit >= 0 && hit < m_iCount && m_bEnabled[hit] && m_pOwner && m_pOwner->Parent() )
		{
			EngFuncs::PlayLocalSound( uiStatic.sounds[SND_LAUNCH] );
			m_Cb[hit]( m_pOwner );
		}
		return true;
	}
private:
	Point m_Pos; Size m_Size;
	int m_iRowH, m_iCount, m_iHover;
	CMenuBaseItem *m_pOwner;
	const char *m_Text[8];
	CEventCallback m_Cb[8];
	bool m_bEnabled[8];
};
}
using SteamUI::CSteamContextMenu;

#endif // STEAMUI_H
