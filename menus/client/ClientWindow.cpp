/*
ClientWindow.cpp - base client menu window
Copyright (C) 2018 a1batross
Copyright (C) 2026 $_Vladislav

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/

#include "BaseMenu.h"
#include "ClientWindow.h"
#include "SteamUI.h"

using SteamUI::ZoomScope;

// the in-game menus (team, class, buy, MOTD) can be moved by their title strip and made bigger or
// smaller at the bottom-right corner (double-click it: back to normal); all of them share one place
// and size: ui_zoom_ingame, ui_ingame_x / ui_ingame_y (offset from the middle of the screen)
static const int CW_W = 1024 - 100, CW_H = 768 - 100;
static cvar_t *s_pZoom, *s_pOffX, *s_pOffY;
static int s_iSerial;
static bool s_bDrag, s_bZoom;
static Point s_Start;
static float s_flStartZoom, s_flStartX, s_flStartY, s_flLastCorner = -100000.0f;
static float s_flPosX, s_flPosY; // where the last layout put the window (virtual units)

static void ClientCvars()
{
	if( s_pZoom ) return;
	s_pZoom = EngFuncs::CvarRegister( "ui_zoom_ingame", "1", FCVAR_ARCHIVE );
	s_pOffX = EngFuncs::CvarRegister( "ui_ingame_x", "0", FCVAR_ARCHIVE );
	s_pOffY = EngFuncs::CvarRegister( "ui_ingame_y", "0", FCVAR_ARCHIVE );
}

float CClientWindow::Zoom()
{
	ClientCvars();
	float vw = ScreenWidth / SteamUI::BaseScaleX(), vh = ScreenHeight / SteamUI::BaseScaleY();
	float fit = Q_min( vw / CW_W, vh / CW_H );
	return bound( 0.6f, s_pZoom ? s_pZoom->value : 1.0f, Q_max( 0.6f, fit ));
}

static void SetClientLayout( float zoom, float offX, float offY )
{
	EngFuncs::CvarSetValue( "ui_zoom_ingame", (int)( zoom * 100.0f + 0.5f ) / 100.0f );
	EngFuncs::CvarSetValue( "ui_ingame_x", (int)offX );
	EngFuncs::CvarSetValue( "ui_ingame_y", (int)offY );
	s_iSerial++;
}

void CClientWindow::VidInit()
{
	float z = Zoom();
	size.w = CW_W;
	size.h = CW_H;
	{
		ZoomScope normal( 1.0f );
		float vw = ScreenWidth / uiStatic.scaleX, vh = ScreenHeight / uiStatic.scaleY;
		float w = CW_W * z, h = CW_H * z;
		float x = ( vw - w ) / 2 + ( s_pOffX ? s_pOffX->value : 0 );
		float y = ( vh - h ) / 2 + ( s_pOffY ? s_pOffY->value : 0 );
		x = bound( 0.0f, x, Q_max( 0.0f, vw - w ));
		y = bound( 0.0f, y, Q_max( 0.0f, vh - h ));
		pos.x = s_flPosX = x;
		pos.y = s_flPosY = y;
		_VidInit();
		CalcPosition();
	}
	ZoomScope zoom( z );
	CalcSizes();
	VidInitItems();
	roundCornerSize = Size( 16, 16 ).Scale();

	iTitleHeight = 96 * uiStatic.scaleY;
	iGap = 2 * uiStatic.scaleY > 1 ? 4 * uiStatic.scaleY : 1;
	m_iLayoutSerial = s_iSerial;
}

void CClientWindow::Draw()
{
	// moving / zooming (another in-game menu may have been moved: lay out again)
	if( s_bDrag || s_bZoom )
	{
		if( !g_bCursorDown )
			s_bDrag = s_bZoom = false;
		else
		{
			float bx = SteamUI::BaseScaleX(), by = SteamUI::BaseScaleY();
			float vw = ScreenWidth / bx, vh = ScreenHeight / by;
			float dx = ( uiStatic.cursorX - s_Start.x ) / bx, dy = ( uiStatic.cursorY - s_Start.y ) / by;
			if( s_bDrag )
				SetClientLayout( Zoom(), s_flStartX + dx, s_flStartY + dy );
			else
			{
				// the top-left corner stays, the bottom-right one follows the pointer
				float w0 = CW_W * s_flStartZoom, h0 = CW_H * s_flStartZoom;
				float z = s_flStartZoom * (( w0 + dx ) / w0 + ( h0 + dy ) / h0 ) * 0.5f;
				z = bound( 0.6f, z, Q_max( 0.6f, Q_min( vw / CW_W, vh / CW_H )));
				float left = s_flStartX + ( vw - w0 ) / 2, top = s_flStartY + ( vh - h0 ) / 2;
				SetClientLayout( z, left - ( vw - CW_W * z ) / 2, top - ( vh - CW_H * z ) / 2 );
			}
		}
	}
	if( m_iLayoutSerial != s_iSerial )
		VidInit();

	ZoomScope zoom( Zoom( ));

	UI_DrawPic( m_scPos, roundCornerSize, uiColorBlack, "gfx/vgui/round_corner_nw.tga", QM_DRAWTRANS );
	UI_DrawPic( m_scPos + Size( m_scSize.w - roundCornerSize.w, 0 ), roundCornerSize, uiColorBlack, "gfx/vgui/round_corner_ne.tga", QM_DRAWTRANS );
	UI_DrawPic( m_scPos + Size( 0, m_scSize.h - roundCornerSize.h ), roundCornerSize, uiColorBlack, "gfx/vgui/round_corner_sw.tga", QM_DRAWTRANS );
	UI_DrawPic( m_scPos + ( m_scSize - roundCornerSize ), roundCornerSize, uiColorBlack, "gfx/vgui/round_corner_se.tga", QM_DRAWTRANS );

	UI_FillRect( m_scPos + Size( roundCornerSize.w, 0 ), Size( m_scSize.w - roundCornerSize.w * 2, roundCornerSize.h ), uiColorBlack );
	UI_FillRect( m_scPos + Size( 0, roundCornerSize.h ), Size( m_scSize.w, iTitleHeight - roundCornerSize.h ), uiColorBlack );

	// the gap under the title: an empty strip showed the bright sky through it like a broken line
	UI_FillRect( m_scPos + Size( 0, iTitleHeight ), Size( m_scSize.w, iGap ), PackAlpha( uiPromptTextColor, 110 ));
	UI_FillRect( m_scPos + Size( 0, iTitleHeight + iGap ), Size( m_scSize.w, m_scSize.h - roundCornerSize.h - iTitleHeight - iGap ), uiColorBlack );
	UI_FillRect( m_scPos + Size( roundCornerSize.w, m_scSize.h - roundCornerSize.h ), Size( m_scSize.w - roundCornerSize.w * 2, roundCornerSize.h ), uiColorBlack );

	UI_DrawPic( m_scPos + roundCornerSize, roundCornerSize * 4, PackAlpha( uiPromptTextColor, 255 ), "gfx/vgui/CS_logo.tga", QM_DRAWTRANS );

	UI_DrawString( font, m_scPos + Size( roundCornerSize.w * 6, roundCornerSize.h ), Size( m_scSize.w - roundCornerSize.w * 6, roundCornerSize.h * 4 ),
	               szName, PackAlpha( uiPromptTextColor, 255 ), m_scChSize, QM_LEFT, ETF_NOSIZELIMIT );

	BaseClass::Draw();

	// resize grip at the bottom-right corner
	int d = Q_max( 1, (int)( 2 * uiStatic.scaleY )), st = Q_max( 2, (int)( 4 * uiStatic.scaleY ));
	for( int i = 0; i < 3; i++ )
		for( int j = 0; j <= i; j++ )
			UI_FillRect( m_scPos.x + m_scSize.w - st * 2 - j * st, m_scPos.y + m_scSize.h - st * 2 - ( i - j ) * st, d, d, PackAlpha( uiPromptTextColor, 160 ));
}

bool CClientWindow::MouseMove( int x, int y )
{
	ZoomScope zoom( Zoom( ));
	return BaseClass::MouseMove( x, y );
}

void CClientWindow::Char( int key )
{
	ZoomScope zoom( Zoom( ));
	BaseClass::Char( key );
}

bool CClientWindow::KeyDown( int key )
{
	if ( eTransitionType == ANIM_CLOSING )
		return false;

	ZoomScope zoom( Zoom( ));

	if( UI::Key::IsLeftMouse( key ))
	{
		int c = (int)( 20 * uiStatic.scaleY );
		ClientCvars();
		if( UI_CursorInRect( m_scPos.x + m_scSize.w - c, m_scPos.y + m_scSize.h - c, c, c ))
		{
			if( uiStatic.realTime - s_flLastCorner < 400.0f )
			{
				s_flLastCorner = -100000.0f;
				SetClientLayout( 1.0f, 0, 0 ); // double-click: normal size, in the middle
				return true;
			}
			s_flLastCorner = uiStatic.realTime;
			s_bZoom = true;
		}
		else if( UI_CursorInRect( m_scPos.x, m_scPos.y, m_scSize.w, iTitleHeight ))
		{
			// the title strip, unless a button is there
			bool onItem = false;
			FOR_EACH_VEC( m_pItems, i )
				if( m_pItems[i]->IsVisible() && UI_CursorInRect( m_pItems[i]->GetRenderPosition(), m_pItems[i]->GetRenderSize()))
					onItem = true;
			if( !onItem ) s_bDrag = true;
		}
		if( s_bDrag || s_bZoom )
		{
			s_Start = Point( uiStatic.cursorX, uiStatic.cursorY );
			s_flStartZoom = Zoom();
			float vw = ScreenWidth / SteamUI::BaseScaleX(), vh = ScreenHeight / SteamUI::BaseScaleY();
			// from where the window really is (it stops at the screen edges)
			s_flStartX = s_flPosX - ( vw - CW_W * s_flStartZoom ) / 2;
			s_flStartY = s_flPosY - ( vh - CW_H * s_flStartZoom ) / 2;
			return true;
		}
	}

	// a window's own Enter (the MOTD's OK) first: the focused text area took Enter and nothing happened
	if ( key == K_KP_ENTER && keys[K_ENTER] )
		key = K_ENTER;
	// team / class menu: Enter = auto assign / auto select, straight into the game
	if ( ( key == K_ENTER || key == K_KP_ENTER ) && m_iEnterKey && keyButtons[m_iEnterKey] &&
		!( keyButtons[m_iEnterKey]->iFlags & ( QMF_GRAYED | QMF_INACTIVE | QMF_HIDDEN ) ) )
		key = m_iEnterKey;
	if ( ( key == K_ENTER || key == K_KP_ENTER ) && !keys[K_ENTER] )
	{
		CMenuBaseItem *item = ItemAtCursor();
		if ( item && !( item->iFlags & ( QMF_GRAYED | QMF_INACTIVE ) ) )
		{
			item->_Event( QM_PRESSED );
			item->_Event( QM_RELEASED );
			return true;
		}
	}

	if ( key >= 0 && key < 256 && ( keys[key] || keyButtons[key] ) )
	{
		CMenuBaseItem *item = keyButtons[key] ? keyButtons[key] : ( m_iNumBtns ? buttons[0] : (CMenuBaseItem *)this );
		if ( item )
		{
			if ( keyButtons[key] )
			{
				static_cast<CMenuAction *>( keyButtons[key] )->onPressed( item );
			}
			else
			{
				( keys[key] )( item );
			}
			return true;
		}
	}

	return BaseClass::KeyDown( key );
}

bool CClientWindow::KeyUp( int key )
{
	if( UI::Key::IsLeftMouse( key ) && ( s_bDrag || s_bZoom ))
	{
		s_bDrag = s_bZoom = false;
		return true;
	}
	ZoomScope zoom( Zoom( ));
	return BaseClass::KeyUp( key );
}

CMenuAction *CClientWindow::AddButton( int key, const char *name, Point pos, CEventCallback callback )
{
	CMenuAction *act = new CMenuAction();

	act->pos = pos;
	act->onPressed = callback;
	act->SetBackground( 0U, PackRGBA( 255, 0, 0, 64 ) );
	if ( *name == '&' ) // fast hack
		name++;
	act->SetText( name );
	act->SetCharSize( QM_SMALLERFONT );
	act->size = Size( 250, 32 );
	act->bDrawStroke = true;
	act->m_bLimitBySize = true;
	act->colorStroke = uiInputTextColor;
	act->iStrokeWidth = 1;
	act->eFocusAnimation = QM_HIGHLIGHTIFFOCUS;
	act->eTextAlignment = QM_LEFT;
	act->SetTextInsetX( 8 );

	if ( key > 0 && key < 256 )
	{
		keys[key] = callback;
		keyButtons[key] = act;

		if ( key >= 'a' && key <= 'z' )
		{
			int upper = key - 'a' + 'A';
			keys[upper] = callback;
			keyButtons[upper] = act;
		}
		else if ( key >= 'A' && key <= 'Z' )
		{
			int lower = key - 'A' + 'a';
			keys[lower] = callback;
			keyButtons[lower] = act;
		}
	}

	if ( m_iNumBtns >= 256 )
	{
		Host_Error( "Too many client window buttons!" );
	}

	buttons[m_iNumBtns++] = act;

	AddItem( act );

	return act;
}
