/*
FreeTypeFont.cpp -- freetype2 font renderer
Copyright (C) 2017 a1batross

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/
#if !defined(_WIN32) && defined(MAINUI_USE_FREETYPE)
#include <stdarg.h>
#include <stdint.h>

#include "FontManager.h"
#include "FreeTypeFont.h"
#include "Utils.h"

FT_Library CFreeTypeFont::m_Library;

/* round a 26.6 pixel coordinate to the nearest larger integer */
#define PIXEL(x) ((((x)+63) & -64)>>6)


CFreeTypeFont::CFreeTypeFont() : CBaseFont(),
	face()
{

}

CFreeTypeFont::~CFreeTypeFont()
{
	for( int i = 0; i < 3; i++ )
		if( m_fallback[i] ) FT_Done_Face( m_fallback[i] );
}

bool CFreeTypeFont::Create(const char *name, int tall, int weight, int blur, float brighten, int outlineSize, int scanlineOffset, float scanlineScale, int flags)
{
	char font_face_path[256];
	int font_face_length;

	Q_strncpy( m_szName, name, sizeof( m_szName ) );
	m_iTall = tall;
	m_iWeight = weight;
	m_iFlags = flags;

	m_iBlur = blur;
	m_fBrighten = brighten;

	m_iOutlineSize = outlineSize;

	m_iScanlineOffset = scanlineOffset;
	m_fScanlineScale = scanlineScale;

	if( !g_FontMgr->FindFontDataFile( name, tall, weight, flags, font_face_path, sizeof( font_face_path )))
	{
		Con_Printf( "Unable to find font named %s\n", name );
		m_szName[0] = 0;
		return false;
	}

	m_pFontData = g_FontMgr->LoadFontDataFile( font_face_path, &font_face_length );

	if( !m_pFontData )
	{
		Con_Printf( "Unable to read font file %s!\n", font_face_path );
		return false;
	}

	if( FT_New_Memory_Face( m_Library, m_pFontData, font_face_length, 0, &face ))
	{
		Con_Printf( "Unable to create font %s!\n", font_face_path );
		return false;
	}

	FT_Set_Pixel_Sizes( face, 0, tall );
	m_iAscent = PIXEL(face->size->metrics.ascender );
	m_iHeight = PIXEL( face->size->metrics.height );
	// make sure the cell also covers the rounded-up descent, otherwise glyphs that sit
	// right at the bottom (Tahoma '_' at 12px) are clipped away completely
	{
		int descent = ( -face->size->metrics.descender + 63 ) >> 6;
		if( m_iHeight < m_iAscent + descent + 1 )
			m_iHeight = m_iAscent + descent + 1;
	}
	m_iMaxCharWidth = PIXEL(face->size->metrics.max_advance );

	return true;
}

void CFreeTypeFont::GetCharRGBA(int ch, Point pt, Size sz, unsigned char *rgba, Size &drawSize )
{
	FT_Face f = FaceFor( ch );
	FT_UInt idx = FT_Get_Char_Index( f, ch );
	FT_Error error;

	{
		int a, b, c;
		GetCharABCWidths( ch, a, b, c );
	}

	if(( error = FT_Load_Glyph( f, idx, FT_LOAD_RENDER | FT_LOAD_TARGET_NORMAL )))
	{
		Con_Printf( "Error in FT_Load_Glyph: %x\n", error );
		return;
	}

	const FT_GlyphSlot slot = f->glyph;

	// see where we should start rendering
	const int pushDown = m_iAscent - slot->bitmap_top;
	const int pushLeft = slot->bitmap_left;
	const int bitmap_pitch = slot->bitmap.pitch < 0 ? -slot->bitmap.pitch : slot->bitmap.pitch;

	// set where we start copying from
	int ystart = 0;
	if( pushDown < 0 )
		ystart = -pushDown;

	int xstart = 0;
	if( pushLeft < 0 )
		xstart = -pushLeft;

	int yend = slot->bitmap.rows;
	if( pushDown + yend > sz.h )
		yend += sz.h - ( pushDown + yend );

	int xend = slot->bitmap.width;
	if( pushLeft + xend > sz.w )
		xend += sz.w - ( pushLeft + xend );

	const uint8_t *buf = &slot->bitmap.buffer[ ystart * bitmap_pitch ];
	uint8_t *dst = rgba + 4 * sz.w * ( ystart + pushDown );

	for( int j = ystart; j < yend; j++, dst += 4 * sz.w, buf += bitmap_pitch )
	{
		uint32_t *xdst = (uint32_t*)(dst + 4 * ( m_iBlur + m_iOutlineSize ));
		for( int i = xstart; i < xend; i++, xdst++ )
		{
			*xdst = 0; // initialize with black and null alpha
			if( slot->bitmap.pixel_mode == FT_PIXEL_MODE_MONO )
			{
				if( buf[i >> 3] & ( 0x80 >> ( i & 7 )))
					*xdst = PackRGBA( 0xFF, 0xFF, 0xFF, 0xFF );
			}
			else if( slot->bitmap.pixel_mode == FT_PIXEL_MODE_GRAY )
			{
				if( buf[i] > 0 ) // paint white and alpha
					*xdst = PackRGBA( 0xFF, 0xFF, 0xFF, buf[i] );
			}
			else
			{
				if(( i & 1 ) ^ ( j & 1 )) // small emo texture for unsupported modes
					*xdst = PackRGBA( 0xFF, 0x00, 0xFF, 0xFF );
				else
					*xdst = PackRGBA( 0x00, 0x00, 0x00, 0xFF );
			}
		}
	}

	drawSize.w = xend - xstart + m_iBlur * 2 + m_iOutlineSize * 2;
	drawSize.h = yend - ystart + m_iBlur * 2 + m_iOutlineSize * 2;

	ApplyBlur( sz, rgba );
	ApplyOutline( Point( xstart, ystart ), sz, rgba );
	ApplyScanline( sz, rgba );
	ApplyStrikeout( sz, rgba );
}

void CFreeTypeFont::GetCharABCWidthsNoCache(int ch, int &a, int &b, int &c)
{
	FT_Face f = FaceFor( ch );
	if( FT_Load_Char( f, ch, FT_LOAD_DEFAULT ) )
	{
		a = 0;
		b = PIXEL(face->bbox.xMax);
		c = 0;
	}
	else
	{
		a = PIXEL(f->glyph->metrics.horiBearingX);
		b = PIXEL(f->glyph->metrics.width);
		c = PIXEL(f->glyph->metrics.horiAdvance -
			 f->glyph->metrics.horiBearingX -
			 f->glyph->metrics.width);
	}
}

bool CFreeTypeFont::HasChar(int ch) const
{
	return FT_Get_Char_Index( FaceFor( ch ), ch ) != 0;
}

FT_Face CFreeTypeFont::FaceFor( int ch ) const
{
	if( ch < 0x80 || !face || FT_Get_Char_Index( face, ch ))
		return face;
#ifdef __APPLE__
	if( !m_bFallbackTried )
	{
		m_bFallbackTried = true;
		static const char *files[3] =
		{
			"/System/Library/Fonts/Hiragino Sans GB.ttc",          // Chinese
			"/System/Library/Fonts/Supplemental/Arial Unicode.ttf", // nearly everything else
			"/System/Library/Fonts/AppleSDGothicNeo.ttc",          // Korean
		};
		for( int i = 0; i < 3; i++ )
		{
			if( FT_New_Face( m_Library, files[i], 0, &m_fallback[i] ))
				m_fallback[i] = NULL;
			else
				FT_Set_Pixel_Sizes( m_fallback[i], 0, m_iTall );
		}
	}
	for( int i = 0; i < 3; i++ )
		if( m_fallback[i] && FT_Get_Char_Index( m_fallback[i], ch ))
			return m_fallback[i];
#endif
	return face;
}

#endif // WIN32 && MAINUI_USE_FREETYPE
