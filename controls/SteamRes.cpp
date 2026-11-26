/*
SteamRes -- reads Valve VGUI2 layout files (the .res files in resource and servers)

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.
*/
#include "SteamRes.h"
#include "BaseMenu.h"
#include "Utils.h"

const char *SteamL( const char *token, const char *fallback )
{
	if( !token || !*token )
		return fallback ? fallback : "";
	const char *key = token[0] == '#' ? token + 1 : token;
	const char *s = L( key );
	if( !s || !*s || !strcmp( s, key ))
		return fallback ? fallback : ( token[0] == '#' ? key : token );
	return s;
}

bool CSteamRes::Load( const char *path )
{
	Clear();

	int len = 0;
	char *file = (char *)EngFuncs::COM_LoadFile( path, &len );
	if( !file )
		return false;

	char token[1024], key[64];
	char *p = file;
	int depth = 0;
	steamres_ctl_t *cur = NULL;

	// "File/Name.res" { "Control" { "key" "value" ... } ... }
	p = EngFuncs::COM_ParseFile( p, token, sizeof( token ));	// file name
	if( p ) p = EngFuncs::COM_ParseFile( p, token, sizeof( token ));
	if( !p || strcmp( token, "{" ))
	{
		EngFuncs::COM_FreeFile( file );
		return false;
	}
	depth = 1;

	while( depth > 0 && ( p = EngFuncs::COM_ParseFile( p, token, sizeof( token ))))
	{
		if( token[0] == '[' )	// [$WIN32] style conditions: ignore
			continue;

		if( !strcmp( token, "}" ))
		{
			depth--;
			if( depth == 1 )
				cur = NULL;
			continue;
		}

		Q_strncpy( key, token, sizeof( key ));
		p = EngFuncs::COM_ParseFile( p, token, sizeof( token ));
		if( !p )
			break;

		if( !strcmp( token, "{" ))
		{
			depth++;
			if( depth == 2 && m_iCount < (int)( sizeof( m_Ctl ) / sizeof( m_Ctl[0] )))
			{
				cur = &m_Ctl[m_iCount++];
				memset( cur, 0, sizeof( *cur ));
				Q_strncpy( cur->name, key, sizeof( cur->name ));
				cur->visible = cur->enabled = true;
				cur->w = cur->h = -1;
			}
			else cur = NULL;	// nested blocks (e.g. column lists) aren't used
			continue;
		}

		if( !cur || depth != 2 )
			continue;

		if( !stricmp( key, "ControlName" )) Q_strncpy( cur->control, token, sizeof( cur->control ));
		else if( !stricmp( key, "fieldName" )) Q_strncpy( cur->name, token, sizeof( cur->name ));
		else if( !stricmp( key, "xpos" )) Q_strncpy( cur->xs, token, sizeof( cur->xs ));
		else if( !stricmp( key, "ypos" )) Q_strncpy( cur->ys, token, sizeof( cur->ys ));
		else if( !stricmp( key, "wide" )) cur->w = atoi( token );
		else if( !stricmp( key, "tall" )) cur->h = atoi( token );
		else if( !stricmp( key, "visible" )) cur->visible = atoi( token ) != 0;
		else if( !stricmp( key, "enabled" )) cur->enabled = atoi( token ) != 0;
		else if( !stricmp( key, "wrap" )) cur->wrap = atoi( token ) != 0;
		else if( !stricmp( key, "default" )) cur->isDefault = atoi( token ) != 0;
		else if( !stricmp( key, "dulltext" ) && atoi( token )) cur->textState = 1;
		else if( !stricmp( key, "brighttext" ) && atoi( token )) cur->textState = 2;
		else if( !stricmp( key, "autoResize" )) cur->autoResize = atoi( token );
		else if( !stricmp( key, "pinCorner" )) cur->pinCorner = atoi( token );
		else if( !stricmp( key, "labelText" )) Q_strncpy( cur->label, token, sizeof( cur->label ));
		else if( !stricmp( key, "textAlignment" )) Q_strncpy( cur->align, token, sizeof( cur->align ));
	}

	EngFuncs::COM_FreeFile( file );
	m_bLoaded = m_iCount > 0;
	return m_bLoaded;
}

const steamres_ctl_t *CSteamRes::Find( const char *name ) const
{
	for( int i = 0; i < m_iCount; i++ )
	{
		if( !stricmp( m_Ctl[i].name, name ))
			return &m_Ctl[i];
	}
	return NULL;
}

int CSteamRes::Coord( const char *s, int parentSize, int size )
{
	if( !s || !*s )
		return 0;
	if( s[0] == 'r' || s[0] == 'R' )	// distance from the right/bottom edge
		return parentSize - atoi( s + 1 );
	if( s[0] == 'c' || s[0] == 'C' )	// offset from the center
		return parentSize / 2 + atoi( s + 1 );
	(void)size;
	return atoi( s );
}

bool CSteamRes::Rect( const char *name, int parentW, int parentH, int &x, int &y, int &w, int &h ) const
{
	const steamres_ctl_t *c = Find( name );
	if( !c || c == Root())
		return false;
	w = c->w;
	h = c->h;
	x = Coord( c->xs, parentW, w );
	y = Coord( c->ys, parentH, h );
	return w > 0 && h > 0;
}

bool CSteamRes::Place( CMenuBaseItem &item, const char *name, int fx, int fy, int fw, int fh ) const
{
	int x, y, w, h;
	if( Rect( name, Wide( 0 ), Tall( 0 ), x, y, w, h ))
	{
		item.SetRect( x, y, w, h );
		return true;
	}
	item.SetRect( fx, fy, fw, fh );
	return false;
}

const char *CSteamRes::Label( const char *name, const char *fallback ) const
{
	const steamres_ctl_t *c = Find( name );
	if( !c || !c->label[0] )
		return fallback;
	if( c->label[0] != '#' )
		return fallback;	// sample text left in the file ("Label", "cs_compound")
	return SteamL( c->label, fallback );
}

bool CSteamRes::Visible( const char *name, bool fallback ) const
{
	const steamres_ctl_t *c = Find( name );
	return c ? c->visible : fallback;
}
