/*
WindowSystem.cpp -- window system
Copyright (C) 2019 a1batross

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/

#include "Primitive.h"
#include "WindowSystem.h"
#include "BaseWindow.h"
#include "con_nprint.h"
#include "SteamUI.h"

void CWindowStack::VidInit( bool calledOnce )
{
	// now recalc all the menus in stack
	FOR_EACH_LL( stack, i )
	{
		CMenuBaseWindow *item = stack[i];

		if( item )
		{
			int cursor, cursorPrev;
			bool valid = false;

			// HACKHACK: Save cursor values when VidInit is called once
			// this don't let menu "forget" actual cursor values after, for example, window resizing
			if( calledOnce
				&& item->GetCursor() > 0 // ignore 0, because useless
				&& item->GetCursor() < item->ItemCount()
				&& item->GetCursorPrev() > 0
				&& item->GetCursorPrev() < item->ItemCount() )
			{
				valid = true;
				cursor = item->GetCursor();
				cursorPrev = item->GetCursorPrev();
			}

			// do vid restart for all pushed elements
			item->VidInit();

			item->Reload();

			if( valid )
			{
				// don't notify menu widget about cursor changes
				item->SetCursor( cursorPrev, false );
				item->SetCursor( cursor, false );
			}
		}
	}
}

void CWindowStack::Print( const char *tag )
{
	Con_Printf( "%s: %d window(s)\n", tag, stack.Count() );
	FOR_EACH_LL( stack, i )
	{
		CMenuBaseWindow *w = stack[i];
		Con_Printf( "  %s%s flags 0x%x%s\n", w->szName ? w->szName : "(no name)", i == active ? " (current)" : "",
			w->iFlags, FBitSet( w->iFlags, QMF_HIDDEN ) ? " hidden" : "" );
	}
}

bool CWindowStack::IsVisible( const CMenuBaseWindow *menu ) const
{
	if( menu == Current() )
		return true;

	if( FBitSet( menu->iFlags, QMF_HIDDEN ))
		return false;

	// for some reason const_cast need here
	if( stack.Find( const_cast<CMenuBaseWindow*>( menu )) == stack.InvalidIndex())
		return false;

	return true;
}

void CWindowStack::Update( )
{
	if( !IsActive() )
		return;

	CUtlVector<CMenuBaseWindow *> drawList( 16 );
	CUtlVector<int> removeList( 16 );

	// no current window: the last one is closing (only its animation is left to draw)
	bool stop = Current() ? Current()->IsRoot() : false;

	// always add current window
	if( Current() )
		drawList.AddToTail( Current() );

	FOR_EACH_LL_BACK( stack, i )
	{
		stack[i]->Think(); // any window must think

		if( i == active )
			continue; // will be added last

		if( stack[i]->eTransitionType )
		{
			drawList.AddToTail( stack[i] );
			continue;
		}

		if( FBitSet( stack[i]->iFlags, QMF_CLOSING ))
		{
			// it's better to not change stack while we traverse it
			ClearBits( stack[i]->iFlags, QMF_CLOSING );
			removeList.AddToTail( i );
			continue;
		}

		// minimized windows
		if( stack[i]->iFlags & QMF_HIDDEN )
			continue;

		if( stop ) // we don't need to search windows to draw
			continue;

		// maximized, no need to go further anymore,
		// but we need to check for closing windows, so don't break
		if( stack[i]->IsRoot() )
		{
			stop = true;
		}
		else
		{
			// start region test
			bool inside = false;

			Rect window( stack[i]->GetRenderPosition(), stack[i]->GetRenderSize() );

			if( !inside )
			{
				FOR_EACH_VEC( drawList, j )
				{
					if( drawList[j]->eTransitionType )
						continue; // skip animating window

					Rect drawnWindow( drawList[j]->GetRenderPosition(), drawList[j]->GetRenderSize() );

					if( drawnWindow.IsInside( window ))
						inside = true;
				}
			}

			// region test complete
			if( inside )
				continue;
		}

		// add to draw list
		drawList.AddToTail( stack[i] );
	}

	FOR_EACH_VEC( removeList, j )
	{
		stack.Remove( removeList[j] );
	}

	FOR_EACH_VEC_BACK( drawList, k )
	{
		CMenuBaseWindow *window = drawList[k];

		if( window->eTransitionType > CMenuBaseWindow::ANIM_CLOSING )
		{
			if( window->DrawAnimation( ) )
				window->DisableTransition();
		}

		if( !window->eTransitionType )
			drawList[k]->Draw();

		if( k != drawList.Count() - 1 )
		{
			window = drawList[k+1];

			if( window->eTransitionType == CMenuBaseWindow::ANIM_CLOSING )
			{
				if( window->DrawAnimation( ) )
					window->DisableTransition();
			}
		}
	}

	if( ui_show_window_stack && ui_show_window_stack->value )
	{
		con_nprint_t con;
		con.index = 0;
		con.time_to_live = 0.01f;
		con.color[0] = con.color[1] = con.color[2] = 1.0f;

		Con_NXPrintf( &con, "Stack:\n" );

		FOR_EACH_LL( stack, l )
		{
			con.index++;
			if( active == l )
			{
				con.color[0] = 0.0f;
				con.color[1] = 1.0f;
				con.color[2] = 0.0f;
			}
			else if( FBitSet( stack[l]->iFlags, QMF_CLOSING ))
			{
				// bloody :)
				con.color[0] = 1.0f;
				con.color[1] = 0.0f;
				con.color[2] = 0.0f;
			}
			else
			{
				con.color[0] = con.color[1] = con.color[2] = 1.0f;
			}

			char visible = '-';
			if( drawList.Find( stack[l] ) != drawList.InvalidIndex() )
				visible = '+';

			if( stack[l]->IsRoot() )
			{
				Con_NXPrintf( &con, "%c %p - %s\n", visible, stack[l], stack[l]->szName );
			}
			else
			{
				Con_NXPrintf( &con, "%c     %p - %s\n", visible, stack[l], stack[l]->szName );
			}
		}
	}
}

void CWindowStack::Add( CMenuBaseWindow *menu )
{
	if( menu == Current() )
		return; // do nothing

	if( stack.IsValidIndex( active ))
	{
		if( stack[active]->IsRoot() && menu->IsRoot() )
		{
			stack[active]->EnableTransition( CMenuBaseWindow::ANIM_CLOSING );
		}
	}

	// check if menu already in stack and set it active
	int i;
	if( ( i = stack.Find( menu )) != stack.InvalidIndex() )
	{
		active = i;
		ClearBits( menu->iFlags, QMF_CLOSING );
		return;
	}

	active = stack.AddToTail( menu );
	ClearBits( menu->iFlags, QMF_CLOSING );

	if( this == &uiStatic.menu ) // hack!
	{
		uiStatic.firstDraw = true;

		EngFuncs::KEY_SetDest( KEY_MENU );
	}
}

void CWindowStack::Remove( CMenuBaseWindow *menu )
{
	int min;
	int idx = stack.Find( menu );

	if( idx == stack.InvalidIndex() )
	{
		Con_DPrintf( "CWindowStack::Remove: can't remove not opened window\n" );
	}

	if( this == &uiStatic.menu ) // hack!
		min = 1; // main menu can't close last menu
	else
		min = 0;


	if( stack.Count() > min )
	{
		SetBits( menu->iFlags, QMF_CLOSING );
		bool found = false;
		FOR_EACH_LL_BACK( stack, i )
		{
			if( !FBitSet( stack[i]->iFlags, QMF_CLOSING ))
			{
				found = true;
				active = i; // maybe isn't best solution

				if( stack[active]->IsRoot() && menu->IsRoot() )
					stack[active]->EnableTransition( CMenuBaseWindow::ANIM_OPENING );

				// notify new active window about changed mouse position
				stack[active]->MouseMove( uiStatic.cursorX, uiStatic.cursorY );

				break;
			}
		}
		// the last window closed (the team menu after picking a team): nothing is active now. It stayed
		// "active" while closing, Update never removes the active window, so it stayed in the list for
		// good: closing the Esc menu later kept the keys on this invisible window (stuck in game)
		if( !found )
		{
			active = stack.InvalidIndex();
			// and its closing animation is only played over a window below it: with none it never
			// ended and the window was never removed. Removed on the next update.
			menu->DisableTransition();
		}
	}
	else
	{
		if( CL_IsActive() )
		{
			UI_CloseMenu();
		}
		else
		{
			EngFuncs::KEY_SetDest( KEY_CONSOLE );
		}
	}

	// hacks for demos and some environments where we can't play them on background
	if( this == &uiStatic.menu && uiStatic.m_fDemosPlayed && uiStatic.m_iOldMenuDepth == stack.Count() - 1 )
	{
		EngFuncs::ClientCmd( false, "demos\n" );
		uiStatic.m_fDemosPlayed = false;
		uiStatic.m_iOldMenuDepth = 0;
	}
}

void CWindowStack::InputMethodResized( void )
{
	if( Current() && Current()->ItemAtCursor() )
	{
		Current()->ItemAtCursor()->_Event( QM_IMRESIZED );
	}
}

// Like the Windows game's GameUI: with a dialog in front you can still click the main menu
// and the other open dialogs. Message boxes keep the input to themselves.
CMenuBaseWindow *CWindowStack::WindowAt( int x, int y, bool *isRoot )
{
	*isRoot = false;
	CMenuBaseWindow *cur = Current();
	if( !cur || cur->IsRoot() || !cur->AllowsClickThrough())
		return NULL;
	if( UI_CursorInRect( cur->GetRenderPosition(), cur->GetRenderSize()))
		return NULL; // inside the front window: the normal way
	// the other dialogs, front to back (the stack tail is the most recent)
	FOR_EACH_LL_BACK( stack, i )
	{
		CMenuBaseWindow *w = stack[i];
		if( w == cur || FBitSet( w->iFlags, QMF_HIDDEN|QMF_CLOSING ))
			continue;
		if( w->IsRoot())
		{
			*isRoot = true; // the main menu behind everything
			return w;
		}
		if( w->AllowsClickThrough() && UI_CursorInRect( w->GetRenderPosition(), w->GetRenderSize()))
			return w;
	}
	return NULL;
}

void CWindowStack::KeyUpEvent( int key )
{
	if( mouseTarget && UI::Key::IsMouse( key ))
	{
		CMenuBaseWindow *t = mouseTarget;
		mouseTarget = NULL;
		if( stack.Find( t ) != stack.InvalidIndex())
		{
			t->KeyUp( key );
			return;
		}
	}
	if( Current() ) Current()->KeyUp( key );
}

void CWindowStack::KeyDownEvent( int key )
{
	// an open list / right-click menu gets every click, also where it hangs over its dialog's edge:
	// there the click went to what is behind it (the list's scrollbar couldn't be used at all)
	if( UI::Key::IsMouse( key ) && !( g_pSteamPopup && Current( )))
	{
		bool isRoot;
		CMenuBaseWindow *w = WindowAt( uiStatic.cursorX, uiStatic.cursorY, &isRoot );
		if( w )
		{
			if( UI::Key::IsMouseWheel( key ))
			{
				w->KeyDown( key ); // scroll what's under the pointer
				return;
			}
			if( !isRoot )
			{
				// bring that dialog to the front
				int i = stack.Find( w );
				stack.Remove( i );
				active = stack.AddToTail( w );
			}
			// the main menu: click its item, the dialogs stay open
			w->MouseMove( uiStatic.cursorX, uiStatic.cursorY );
			mouseTarget = w;
			w->KeyDown( key );
			return;
		}
	}
	if( Current() ) Current()->KeyDown( key );
}

void CWindowStack::CharEvent( int key )
{
	if( Current() ) Current()->Char( key );
}

void CWindowStack::MouseEvent( int x, int y )
{
	if( Current() ) Current()->MouseMove( x, y );
	// hovering the main menu items behind a dialog lights them up, like on Windows
	bool isRoot;
	CMenuBaseWindow *w = WindowAt( x, y, &isRoot );
	if( w && isRoot ) w->MouseMove( x, y );
}

