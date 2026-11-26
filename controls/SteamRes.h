/*
SteamRes -- reads Valve VGUI2 layout files (the .res files in resource and servers)

The Steam GoldSrc GameUI and server browser lay out every window from these
files. Reading the copies in the player's own Half-Life install puts our
controls exactly where Windows puts them. When a file is missing, the dialog
keeps the built-in layout it passes as a fallback.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
*/
#pragma once
#ifndef STEAMRES_H
#define STEAMRES_H

#include "BaseItem.h"

struct steamres_ctl_t
{
	char name[48];
	char control[32];
	char label[128];
	char align[16];
	char xs[16], ys[16];	// raw xpos/ypos: may be "r20" (from the right) or "c-10" (from the center)
	int w, h;
	bool visible;
	bool enabled;
	bool wrap;
	bool isDefault;
	int textState;	// 0 normal, 1 dull (dim), 2 bright
	int autoResize;	// 0 none, 1 grow right edge... 3 both (VGUI AutoResize_e)
	int pinCorner;	// 0 top-left, 1 top-right, 2 bottom-left, 3 bottom-right
};

class CSteamRes
{
public:
	CSteamRes() { Clear(); }
	void Clear() { m_iCount = 0; m_bLoaded = false; }

	// loads a file through the game filesystem; false if it is missing or unreadable
	bool Load( const char *path );
	bool IsLoaded() const { return m_bLoaded; }

	// the first block in the file is the window itself
	const steamres_ctl_t *Root() const { return m_iCount ? &m_Ctl[0] : NULL; }
	const steamres_ctl_t *Find( const char *name ) const;

	// window size from the file, or the fallback
	int Wide( int fallback ) const { return Root() && Root()->w > 0 ? Root()->w : fallback; }
	int Tall( int fallback ) const { return Root() && Root()->h > 0 ? Root()->h : fallback; }

	// position of a control inside a parent of the given size; false if not in the file
	bool Rect( const char *name, int parentW, int parentH, int &x, int &y, int &w, int &h ) const;

	// SetRect() from the file (parent = the window), else from the fallback rect
	// returns whether the file had the control
	bool Place( CMenuBaseItem &item, const char *name, int fx, int fy, int fw, int fh ) const;

	// localized labelText of a control, or the fallback when absent
	const char *Label( const char *name, const char *fallback ) const;

	bool Visible( const char *name, bool fallback ) const;

private:
	static int Coord( const char *s, int parentSize, int size );
	steamres_ctl_t m_Ctl[96];
	int m_iCount;
	bool m_bLoaded;
};

// localized string; when the token isn't in any loaded language file, the fallback
const char *SteamL( const char *token, const char *fallback );

#endif // STEAMRES_H
