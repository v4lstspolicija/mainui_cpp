/*
BuyMenu.cpp - Counter-Strike buy menu UI implementation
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
#include "utlstring.h"
#include "ScrollView.h"
#include "CheckBox.h"
#include "PlayerModelView.h" // cl_entity_t, model_t

struct BuyMenuWeaponInfo
{
	const char *name, *image, *command, *name2;
};

static void NormalizeTranslationString( const char *source, CUtlString &result )
{
	result.SetValue( "" );
	for ( const char *t = source; *t; ++t )
	{
		if ( t[0] == '\\' && t[1] == 'n' )
		{
			result.Append( "\n" );
			++t;
			continue;
		}

		char temp[2] = { *t, '\0' };
		result.Append( temp );
	}
}

static const char *TranslateStringIfFound( const char *key )
{
	const char *translated = L( key );
	return translated == key ? NULL : translated;
}


// the parts of a GoldSrc model file (.mdl, studio.h) the weapon view reads, by their own names: the
// engine's studio.h clashes with the menu's com_model.h
namespace mdlfile
{
struct header { int id, version; char name[64]; int length; float eye[3], mins[3], maxs[3], bbmin[3], bbmax[3]; int flags,
	numbones, boneindex, numbonecontrollers, bonecontrollerindex, numhitboxes, hitboxindex, numseq, seqindex, numseqgroups,
	seqgroupindex, numtextures, textureindex, texturedataindex, numskinref, numskinfamilies, skinindex, numbodyparts, bodypartindex; };
struct bone { char name[32]; int parent, flags, bonecontroller[6]; float value[6], scale[6]; };
struct seqdesc { char label[32]; float fps; int flags, activity, actweight, numevents, eventindex, numframes, numpivots, pivotindex,
	motiontype, motionbone; float linearmovement[3]; int automoveposindex, automoveangleindex; float bbmin[3], bbmax[3];
	int numblends, animindex, blendtype[2]; float blendstart[2], blendend[2]; int blendparent, seqgroup; };
struct anim { unsigned short offset[6]; };
union animvalue { struct { byte valid, total; } num; short value; };
struct bodypart { char name[64]; int nummodels, base, modelindex; };
struct model { char name[64]; int type; float radius; int nummesh, meshindex, numverts, vertinfoindex, vertindex; };
struct mesh { int numtris, triindex, skinref, numnorms, normindex; };
}

// the weapon in 3D (its world model, models/w_*.mdl) in the picture's place, stood up like the picture (FindPose); drag
// it with the mouse to turn it yourself. ui_buy_model 0 = the pictures as before. Items without
// a model of their own (night vision) keep the picture
class CBuyMenuWeaponView : public CMenuBaseItem
{
public:
	CBuyMenuWeaponView() { iFlags |= QMF_MOUSEONLY; eFocusAnimation = QM_NOFOCUSANIMATION; }
	bool Load( const char *image )
	{
		static const struct { const char *image, *model; } models[] =
		{
			{ "glock18", "glock18" }, { "usp45", "usp" }, { "p228", "p228" }, { "deserteagle", "deagle" },
			{ "elites", "elite" }, { "fiveseven", "fiveseven" }, { "m3", "m3" }, { "xm1014", "xm1014" },
			{ "mac10", "mac10" }, { "tmp", "tmp" }, { "mp5", "mp5" }, { "ump45", "ump45" }, { "p90", "p90" },
			{ "galil", "galil" }, { "famas", "famas" }, { "ak47", "ak47" }, { "m4a1", "m4a1" }, { "scout", "scout" },
			{ "sg552", "sg552" }, { "aug", "aug" }, { "awp", "awp" }, { "g3sg1", "g3sg1" }, { "sg550", "sg550" },
			{ "m249", "m249" }, { "kevlar", "kevlar" }, { "kevlar_helmet", "assault" }, { "flashbang", "flashbang" },
			{ "hegrenade", "hegrenade" }, { "smokegrenade", "smokegrenade" }, { "defuser", "thighpack" },
			{ "shield", "shield" },
		};
		model = NULL;
		if( !EngFuncs::GetCvarFloat( "ui_buy_model" ))
			return false;
		for( const auto &m : models )
		{
			if( stricmp( m.image, image ))
				continue;
			ent = EngFuncs::GetPlayerModel();
			if( !ent )
				return false;
			char path[64];
			snprintf( path, sizeof( path ), "models/w_%s.mdl", m.model );
			memset( &ent->curstate, 0, sizeof( ent->curstate ));
			memset( &ent->latched, 0, sizeof( ent->latched ));
			ent->model = NULL;
			EngFuncs::SetModel( ent, path );
			ent->curstate.weaponmodel = 0;
			if( !ent->model )
				return false;
			model = ent->model;
			ent->index = 0;
			ent->player = false;
			ent->curstate.number = 1;
			ent->curstate.scale = 1.0f;
			ent->curstate.framerate = 1.0f;
			ent->curstate.effects |= EF_FULLBRIGHT;
			ent->curstate.rendermode = kRenderNormal;
			ent->curstate.renderamt = 255;
			ent->curstate.animtime = gpGlobals->time;
			// the stock M249 fools the rules: its ammo box is the heaviest part (so it would end up on
			// top) and its bipod skews the box around it (the barrel ~10 degrees off its line)
			bool m249 = !stricmp( m.model, "m249" );
			posed = FindPose( m249 ? -10.0f : 0.0f, m249 );
			yaw = posed ? 0.0f : 90.0f;
			lastTime = uiStatic.realTime;
			return true;
		}
		return false;
	}
	// the world models lie on the ground, flat side up and turned any way: find how to stand one up
	// like the buy menu's pictures, the barrel level and to the right, the grip down. From the model's
	// own shape (custom models too): the narrowest box around it from above gives the barrel line, the
	// side most of its area is on is the top and its heavier end the stock
	bool FindPose( float tilt, bool flip )
	{
		static float vx[4096][3];
		const byte *base = (const byte *)model->cache.data;
		const mdlfile::header *hdr = (const mdlfile::header *)base;
		if( !hdr || hdr->id != ( ( 'T' << 24 ) | ( 'S' << 16 ) | ( 'D' << 8 ) | 'I' ) || hdr->numbones < 1 || hdr->numbones > 32
			|| hdr->numseq < 1 || hdr->numbodyparts < 1 )
			return false;
		const mdlfile::seqdesc *seq = (const mdlfile::seqdesc *)( base + hdr->seqindex );
		if( seq->seqgroup != 0 )
			return false;
		// the bones in the first frame of the first sequence
		const mdlfile::bone *bones = (const mdlfile::bone *)( base + hdr->boneindex );
		const mdlfile::anim *anim = (const mdlfile::anim *)( base + seq->animindex );
		float bm[32][3][4];
		for( int b = 0; b < hdr->numbones; b++ )
		{
			float v[6];
			for( int j = 0; j < 6; j++ )
			{
				v[j] = bones[b].value[j];
				if( anim[b].offset[j] )
				{
					const mdlfile::animvalue *av = (const mdlfile::animvalue *)( (const byte *)&anim[b] + anim[b].offset[j] );
					v[j] += ( av->num.valid > 0 ? av[1].value : av[av->num.valid].value ) * bones[b].scale[j];
				}
			}
			float sr = sinf( v[3] ), cr = cosf( v[3] ), sp = sinf( v[4] ), cp = cosf( v[4] ), sy = sinf( v[5] ), cy = cosf( v[5] );
			float m[3][4] = {
				{ cp * cy, sr * sp * cy - cr * sy, cr * sp * cy + sr * sy, v[0] },
				{ cp * sy, sr * sp * sy + cr * cy, cr * sp * sy - sr * cy, v[1] },
				{ -sp, sr * cp, cr * cp, v[2] } };
			int par = bones[b].parent;
			for( int i = 0; i < 3; i++ )
				for( int j = 0; j < 4; j++ )
					bm[b][i][j] = ( par >= 0 && par < b )
						? bm[par][i][0] * m[0][j] + bm[par][i][1] * m[1][j] + bm[par][i][2] * m[2][j] + ( j == 3 ? bm[par][i][3] : 0.0f )
						: m[i][j];
		}
		const mdlfile::bodypart *bp = (const mdlfile::bodypart *)( base + hdr->bodypartindex );
		if( bp->nummodels < 1 )
			return false;
		const mdlfile::model *sm = (const mdlfile::model *)( base + bp->modelindex );
		int nv = sm->numverts;
		if( nv < 3 || nv > 4096 )
			return false;
		const float (*verts)[3] = (const float (*)[3])( base + sm->vertindex );
		const byte *vinfo = base + sm->vertinfoindex;
		float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
		for( int k = 0; k < nv; k++ )
		{
			int b = vinfo[k] < hdr->numbones ? vinfo[k] : 0;
			for( int i = 0; i < 3; i++ )
			{
				vx[k][i] = bm[b][i][0] * verts[k][0] + bm[b][i][1] * verts[k][1] + bm[b][i][2] * verts[k][2] + bm[b][i][3];
				lo[i] = Q_min( lo[i], vx[k][i] );
				hi[i] = Q_max( hi[i], vx[k][i] );
			}
		}
		// only a model lying flat (its thinnest side up)
		if( hi[2] - lo[2] >= Q_min( hi[0] - lo[0], hi[1] - lo[1] ))
			return false;
		// the barrel line: the narrowest box around it seen from above, its long side
		float best = 1e18f, L[2] = { 1, 0 }, H[2] = { 0, 1 }, l0 = 0, l1 = 0, h0 = 0, h1 = 0;
		for( int d = 0; d < 180; d++ )
		{
			float c = cosf( d * M_PI / 180 ), sn = sinf( d * M_PI / 180 );
			float a0 = 1e9f, a1 = -1e9f, b0 = 1e9f, b1 = -1e9f;
			for( int k = 0; k < nv; k++ )
			{
				float a = vx[k][0] * c + vx[k][1] * sn, b = -vx[k][0] * sn + vx[k][1] * c;
				a0 = Q_min( a0, a ); a1 = Q_max( a1, a ); b0 = Q_min( b0, b ); b1 = Q_max( b1, b );
			}
			if(( a1 - a0 ) * ( b1 - b0 ) < best )
			{
				best = ( a1 - a0 ) * ( b1 - b0 );
				if( b1 - b0 > a1 - a0 )
				{
					L[0] = -sn; L[1] = c; H[0] = -c; H[1] = -sn;
					l0 = b0; l1 = b1; h0 = -a1; h1 = -a0;
				}
				else
				{
					L[0] = c; L[1] = sn; H[0] = -sn; H[1] = c;
					l0 = a0; l1 = a1; h0 = b0; h1 = b1;
				}
			}
		}
		// where its area is: the top (the body; the grip and magazine stick out below) and the stock
		// (the barrel is the thin end)
		const mdlfile::mesh *mesh = (const mdlfile::mesh *)( base + sm->meshindex );
		double area = 0, ca = 0, ch = 0;
		for( int m = 0; m < sm->nummesh; m++ )
		{
			const short *cmd = (const short *)( base + mesh[m].triindex );
			for( int n; ( n = *cmd++ ); )
			{
				bool fan = n < 0;
				n = abs( n );
				int first = -1, prev2 = -1, prev = -1;
				for( int i = 0; i < n; i++, cmd += 4 )
				{
					int v = cmd[0];
					if( v < 0 || v >= nv )
						continue;
					if( first < 0 ) first = v;
					if( i >= 2 && prev >= 0 && prev2 >= 0 )
					{
						int t[3] = { fan ? first : prev2, prev, v };
						float pa[3], ph[3];
						for( int q = 0; q < 3; q++ )
						{
							pa[q] = vx[t[q]][0] * L[0] + vx[t[q]][1] * L[1];
							ph[q] = vx[t[q]][0] * H[0] + vx[t[q]][1] * H[1];
						}
						double ar = fabs(( pa[1] - pa[0] ) * ( ph[2] - ph[0] ) - ( ph[1] - ph[0] ) * ( pa[2] - pa[0] )) * 0.5;
						area += ar;
						ca += ar * ( pa[0] + pa[1] + pa[2] ) / 3;
						ch += ar * ( ph[0] + ph[1] + ph[2] ) / 3;
					}
					prev2 = prev;
					prev = v;
				}
			}
		}
		if( area <= 0 )
			return false;
		if(( ch / area < ( h0 + h1 ) * 0.5f ) != flip )
		{
			H[0] = -H[0]; H[1] = -H[1];
			float t = h0; h0 = -h1; h1 = -t;
		}
		if( ca / area > ( l0 + l1 ) * 0.5f )
		{
			L[0] = -L[0]; L[1] = -L[1];
			float t = l0; l0 = -l1; l1 = -t;
		}
		if( tilt )
		{
			float t = tilt * M_PI / 180, c = cosf( t ), sn = sinf( t );
			float nl[2] = { L[0] * c + H[0] * sn, L[1] * c + H[1] * sn };
			H[0] = -nl[1] * ( L[0] * H[1] - L[1] * H[0] ); H[1] = nl[0] * ( L[0] * H[1] - L[1] * H[0] );
			L[0] = nl[0]; L[1] = nl[1];
			l0 = h0 = 1e9f; l1 = h1 = -1e9f;
			for( int k = 0; k < nv; k++ )
			{
				float a = vx[k][0] * L[0] + vx[k][1] * L[1], b = vx[k][0] * H[0] + vx[k][1] * H[1];
				l0 = Q_min( l0, a ); l1 = Q_max( l1, a ); h0 = Q_min( h0, b ); h1 = Q_max( h1, b );
			}
		}
		// the barrel to the screen's right (-y), the top up (+z), the rest towards or away from the camera
		float l3[3] = { L[0], L[1], 0 }, h3[3] = { H[0], H[1], 0 }, n3[3] = { 0, 0, L[0] * H[1] - L[1] * H[0] };
		float tl[3] = { 0, -1, 0 }, th[3] = { 0, 0, 1 }, tn[3] = { -1, 0, 0 };
		for( int i = 0; i < 3; i++ )
			for( int j = 0; j < 3; j++ )
				pose[i][j] = tl[i] * l3[j] + th[i] * h3[j] + tn[i] * n3[j];
		float ml = ( l0 + l1 ) * 0.5f, mh = ( h0 + h1 ) * 0.5f;
		for( int i = 0; i < 2; i++ )
			center[i] = L[i] * ml + H[i] * mh;
		center[2] = ( lo[2] + hi[2] ) * 0.5f;
		lenL = l1 - l0; lenH = h1 - h0; lenN = hi[2] - lo[2];
		return true;
	}
	bool KeyDown( int key ) override
	{
		if( model && UI::Key::IsLeftMouse( key ) && UI_CursorInRect( m_scPos, m_scSize ))
		{
			dragging = true;
			prevX = uiStatic.cursorX;
			return true;
		}
		return CMenuBaseItem::KeyDown( key );
	}
	bool KeyUp( int key ) override
	{
		if( UI::Key::IsLeftMouse( key ))
			dragging = false;
		return CMenuBaseItem::KeyUp( key );
	}
	void Draw() override
	{
		UI_FillRect( m_scPos, m_scSize, PackRGBA( 0, 0, 0, 160 ));
		UI_DrawRectangleExt( m_scPos, m_scSize, uiInputTextColor, 1 );
		ent = EngFuncs::GetPlayerModel();
		if( !model || !ent || ent->model != model || rendering )
			return;

		float dt = Q_max( 0, Q_min( uiStatic.realTime - lastTime, 100 )) / 1000.0f;
		lastTime = uiStatic.realTime;
		if( dragging )
		{
			yaw += ( uiStatic.cursorX - prevX ) / uiStatic.scaleX * 0.8f;
			prevX = uiStatic.cursorX;
		}
		else if( !posed )
			yaw += dt * 24.0f;
		// stood up like the picture it stays still until dragged
		yaw = fmodf( yaw, 360.0f );

		ref_viewpass_t rvp;
		memset( &rvp, 0, sizeof( rvp ));
		rvp.viewport[0] = m_scPos.x; rvp.viewport[1] = m_scPos.y;
		rvp.viewport[2] = m_scSize.w; rvp.viewport[3] = m_scSize.h;
		rvp.fov_x = 30.0f;
		float x = rvp.viewport[2] / tanf( rvp.fov_x * M_PI / 360.0f );
		rvp.fov_y = atanf( rvp.viewport[3] / x ) * 360.0f / M_PI;
		// a little from above
		rvp.viewangles[0] = posed ? 6.0f : 12.0f;
		if( posed )
		{
			DrawPosed( rvp );
			return;
		}

		// the world models stand upright with the barrel along x: yaw 90 is the side view
		// (muzzle to the left); it turns like on a turntable
		vec3_t ang = { 0.0f, yaw, 0.0f };
		vec3_t fwd, right, up;
		{
			float sp = sinf( ang[0] * M_PI / 180 ), cp = cosf( ang[0] * M_PI / 180 );
			float sy = sinf( ang[1] * M_PI / 180 ), cy = cosf( ang[1] * M_PI / 180 );
			float sr = sinf( ang[2] * M_PI / 180 ), cr = cosf( ang[2] * M_PI / 180 );
			fwd[0] = cp * cy; fwd[1] = cp * sy; fwd[2] = -sp;
			right[0] = -sr * sp * cy + cr * sy; right[1] = -sr * sp * sy - cr * cy; right[2] = -sr * cp;
			up[0] = cr * sp * cy + sr * sy; up[1] = cr * sp * sy - sr * cy; up[2] = cr * cp;
		}
		float c[3], size[3];
		for( int i = 0; i < 3; i++ )
		{
			c[i] = ( model->mins[i] + model->maxs[i] ) * 0.5f;
			size[i] = model->maxs[i] - model->mins[i];
		}
		// the longest side fills most of the box's width as it turns past side-on; the other
		// sides fit the height
		float longest = Q_max( size[0], Q_max( size[1], size[2] )), other = Q_min( size[0], Q_min( size[1], size[2] ));
		float tx = tanf( rvp.fov_x * 0.5f * M_PI / 180.0f ), ty = tanf( rvp.fov_y * 0.5f * M_PI / 180.0f );
		float dist = Q_max( 8.0f, Q_max( longest * 0.5f / tx * 1.12f, other * 0.5f / ty * 1.3f ));
		// the camera looks down 12 degrees: the model's centre on that line
		float target[3] = { dist * cosf( 12.0f * M_PI / 180 ), 0.0f, -dist * sinf( 12.0f * M_PI / 180 ) };
		for( int i = 0; i < 3; i++ )
		{
			float rc = fwd[i] * c[0] - right[i] * c[1] + up[i] * c[2];
			ent->origin[i] = ent->curstate.origin[i] = target[i] - rc;
			ent->angles[i] = ent->curstate.angles[i] = ang[i];
		}

		EngFuncs::ClearScene();
		rendering = true;
		EngFuncs::CL_CreateVisibleEntity( ET_NORMAL, ent );
		EngFuncs::RenderScene( &rvp );
		rendering = false;
	}
	// stood up like the picture (FindPose), turning about the up axis
	void DrawPosed( ref_viewpass_t &rvp )
	{
		float sy = sinf( yaw * M_PI / 180 ), cy = cosf( yaw * M_PI / 180 );
		float R[3][3];
		for( int j = 0; j < 3; j++ )
		{
			R[0][j] = cy * pose[0][j] - sy * pose[1][j];
			R[1][j] = sy * pose[0][j] + cy * pose[1][j];
			R[2][j] = pose[2][j];
		}
		// the engine's angles for it (yaw, pitch, roll applied as for any entity; pitch is flipped
		// for studio models)
		float p = asinf( Q_max( -1.0f, Q_min( 1.0f, -R[2][0] ))), y, r;
		if( fabsf( cosf( p )) > 1e-3f )
		{
			y = atan2f( R[1][0], R[0][0] );
			r = atan2f( R[2][1], R[2][2] );
		}
		else
		{
			y = 0;
			r = atan2f( -R[1][2], R[1][1] );
		}
		float tx = tanf( rvp.fov_x * 0.5f * M_PI / 180.0f ), ty = tanf( rvp.fov_y * 0.5f * M_PI / 180.0f );
		float wide = sqrtf( lenL * lenL + lenN * lenN );
		float dist = Q_max( 8.0f, Q_max( wide * 0.5f / tx * 1.12f, lenH * 0.5f / ty * 1.4f ));
		float target[3] = { dist * cosf( 6.0f * M_PI / 180 ), 0.0f, -dist * sinf( 6.0f * M_PI / 180 ) };
		float ang[3] = { -p * 180.0f / (float)M_PI, y * 180.0f / (float)M_PI, r * 180.0f / (float)M_PI };
		for( int i = 0; i < 3; i++ )
		{
			float rc = R[i][0] * center[0] + R[i][1] * center[1] + R[i][2] * center[2];
			ent->origin[i] = ent->curstate.origin[i] = target[i] - rc;
			ent->angles[i] = ent->curstate.angles[i] = ang[i];
		}
		EngFuncs::ClearScene();
		rendering = true;
		EngFuncs::CL_CreateVisibleEntity( ET_NORMAL, ent );
		EngFuncs::RenderScene( &rvp );
		rendering = false;
	}
	bool HasModel() const { return model != NULL; }
private:
	bool posed = false;
	float pose[3][3], center[3], lenL = 0, lenH = 0, lenN = 0;
	cl_entity_t *ent = NULL;
	model_t *model = NULL;
	float yaw = 90.0f;
	int lastTime = 0, prevX = 0;
	bool dragging = false, rendering = false;
};

class CClientBaseBuyMenu : public CClientWindow
{
public:
	virtual void Init()
	{
		if( !WasInit() )
		{
			CClientWindow::Init();

			CMenuAction *cancelBtn;
			if( eAmmoClass == BUY_EQUIPMENT )
			{
				cancelBtn = AddButton( '0', L("Cstrike_Cancel"), Point( 100, 580 ), CEventCallback( MenuCb( &CClientBaseBuyMenu::cancelPressedCb ), nullptr ) );
			}
			else
			{
				cancelBtn = AddButton( '0', L("Cstrike_Cancel"), Point( 100, 530 ), CEventCallback( MenuCb( &CClientBaseBuyMenu::cancelPressedCb ), nullptr ) );
			}
			cancelBtn->onGotFocus = MenuCb( &CClientBaseBuyMenu::cancelFocusCb );

			previewBackground.SetSize( 400, 200 );
			previewBackground.SetCoord( 400, 180 );
			previewBackground.SetRenderMode( QM_DRAWNORMAL );
			previewBackground.colorBase = PackRGBA( 0, 0, 0, 160 );
			previewBackground.Hide();
			previewBackground.iFlags |= QMF_INACTIVE;
			AddItem( previewBackground );

		bitmap.SetSize( 400, 200 );
		bitmap.SetCoord( 400, 180 );
		bitmap.bDrawStroke = true;
		bitmap.bKeepAspectRatio = true;
		bitmap.SetRenderMode( QM_DRAWTRANS );
		bitmap.colorStroke  = uiInputTextColor;
		bitmap.iStrokeWidth = 1;
		bitmap.iFlags |= QMF_INACTIVE;
		AddItem( bitmap );

		weaponView.SetSize( 400, 200 );
		weaponView.SetCoord( 400, 180 );
		weaponView.Hide();
		AddItem( weaponView );

		int startH = 400;
		Point pt( 400, startH );

		priceLabel.SetInactive( true );
			priceLabel.pos = pt;
			priceLabel.m_bLimitBySize = false;
			priceLabel.SetText( L("CStrike_PriceLabel") );
			priceLabel.SetCharSize( QM_TINYFONT );
			AddItem( priceLabel );
			int height = g_FontMgr->GetFontTall( priceLabel.font );
			pt.y += height;

			originLabel.SetInactive( true );
			originLabel.pos = pt;
			originLabel.m_bLimitBySize = false;
			if( eAmmoClass == BUY_EQUIPMENT )
				originLabel.SetText( L("Cstrike_DescriptionLabel") );
			else originLabel.SetText( L("CStrike_OriginLabel") );
			originLabel.SetCharSize( QM_TINYFONT );
			AddItem( originLabel );
			pt.y += height;

			if( eAmmoClass != BUY_EQUIPMENT )
			{
				calibreLabel.SetInactive( true );
				calibreLabel.pos = pt;
				calibreLabel.m_bLimitBySize = false;
				calibreLabel.SetText( L("CStrike_CalibreLabel") );
				calibreLabel.SetCharSize( QM_TINYFONT );
				AddItem( calibreLabel );
				pt.y += height;

				clipLabel.SetInactive( true );
				clipLabel.pos = pt;
				clipLabel.m_bLimitBySize = false;
				clipLabel.SetText( L("CStrike_ClipCapacityLabel") );
				clipLabel.SetCharSize( QM_TINYFONT );
				AddItem( clipLabel );
				pt.y += height;

				rofLabel.SetInactive( true );
				rofLabel.pos = pt;
				rofLabel.m_bLimitBySize = false;
				rofLabel.SetText( L("CStrike_RateOfFireLabel") );
				rofLabel.SetCharSize( QM_TINYFONT );
				AddItem( rofLabel );
				pt.y += height;

				weightLabel.SetInactive( true );
				weightLabel.pos = pt;
				weightLabel.m_bLimitBySize = false;
				weightLabel.SetText( L("CStrike_WeightEmptyLabel") );
				weightLabel.SetCharSize( QM_TINYFONT );
				AddItem( weightLabel );
				pt.y += height;

				projectLabel.SetInactive( true );
				projectLabel.pos = pt;
				projectLabel.m_bLimitBySize = false;
				projectLabel.SetText( L("CStrike_ProjectileWeightLabel") );
				projectLabel.SetCharSize( QM_TINYFONT );
				AddItem( projectLabel );
				pt.y += height;

				muzzlevelLabel.SetInactive( true );
				muzzlevelLabel.pos = pt;
				muzzlevelLabel.m_bLimitBySize = false;
				muzzlevelLabel.SetText( L("CStrike_MuzzleVelocityLabel") );
				muzzlevelLabel.SetCharSize( QM_TINYFONT );
				AddItem( muzzlevelLabel );
				pt.y += height;

				muzzleenLabel.SetInactive( true );
				muzzleenLabel.pos = pt;
				muzzleenLabel.m_bLimitBySize = false;
				muzzleenLabel.SetText( L("CStrike_MuzzleEnergyLabel") );
				muzzleenLabel.SetCharSize( QM_TINYFONT );
				AddItem( muzzleenLabel );
				pt.y += height;
			}

			pt = Point( 600, startH );

			priceLabel_.SetInactive( true );
			priceLabel_.pos = pt;
			priceLabel_.m_bLimitBySize = false;
			priceLabel_.SetCharSize( QM_TINYFONT );
			AddItem( priceLabel_ );
			pt.y += height;

			originLabel_.SetInactive( true );
			originLabel_.pos = pt;
			originLabel_.m_bLimitBySize = eAmmoClass == BUY_EQUIPMENT;
			originLabel_.SetCharSize( QM_TINYFONT );
			originLabel_.SetSize( 300, 999 );
			AddItem( originLabel_ );
			pt.y += height;

			if( eAmmoClass != BUY_EQUIPMENT )
			{
				calibreLabel_.SetInactive( true );
				calibreLabel_.pos = pt;
				calibreLabel_.m_bLimitBySize = false;
				calibreLabel_.SetCharSize( QM_TINYFONT );
				AddItem( calibreLabel_ );
				pt.y += height;

				clipLabel_.SetInactive( true );
				clipLabel_.pos = pt;
				clipLabel_.m_bLimitBySize = false;
				clipLabel_.SetCharSize( QM_TINYFONT );
				AddItem( clipLabel_ );
				pt.y += height;

				rofLabel_.SetInactive( true );
				rofLabel_.pos = pt;
				rofLabel_.m_bLimitBySize = false;
				rofLabel_.SetCharSize( QM_TINYFONT );
				AddItem( rofLabel_ );
				pt.y += height;

				weightLabel_.SetInactive( true );
				weightLabel_.pos = pt;
				weightLabel_.m_bLimitBySize = false;
				weightLabel_.SetCharSize( QM_TINYFONT );
				AddItem( weightLabel_ );
				pt.y += height;

				projectLabel_.SetInactive( true );
				projectLabel_.pos = pt;
				projectLabel_.m_bLimitBySize = false;
				projectLabel_.SetCharSize( QM_TINYFONT );
				AddItem( projectLabel_ );
				pt.y += height;

				muzzlevelLabel_.SetInactive( true );
				muzzlevelLabel_.pos = pt;
				muzzlevelLabel_.m_bLimitBySize = false;
				muzzlevelLabel_.SetCharSize( QM_TINYFONT );
				AddItem( muzzlevelLabel_ );
				pt.y += height;

				muzzleenLabel_.SetInactive( true );
				muzzleenLabel_.pos = pt;
				muzzleenLabel_.m_bLimitBySize = false;
				muzzleenLabel_.SetCharSize( QM_TINYFONT );
				AddItem( muzzleenLabel_ );
				pt.y += height;
			}
		}
	}

	virtual void Reload()
	{
		previewBackground.Hide();
		bitmap.SetPicture( NULL );
		bitmap.colorBase = 0x0;
		priceLabel_.SetText( "" );
		originLabel_.SetText( "" );
		calibreLabel_.SetText( "" );
		clipLabel_.SetText( "" );
		rofLabel_.SetText( "" );
		weightLabel_.SetText( "" );
		projectLabel_.SetText( "" );
		muzzlevelLabel_.SetText( "" );
		muzzleenLabel_.SetText( "" );
		weightLabel.SetText( L( "CStrike_WeightEmptyLabel" ) );

		if( numWeapons > 0 )
		{
			weaponFocusCb( &weapons[0] );
		}
	}

	void cancelPressedCb( void *pExtra )
	{
		UI_CloseClientMenu();
	}

	void cancelFocusCb( void *pExtra )
	{
		previewBackground.Hide();
		bitmap.Hide();
		weaponView.Hide();
		priceLabel.Hide();
		originLabel.Hide();
		calibreLabel.Hide();
		clipLabel.Hide();
		rofLabel.Hide();
		weightLabel.Hide();
		projectLabel.Hide();
		muzzlevelLabel.Hide();
		muzzleenLabel.Hide();

		priceLabel_.Hide();
		originLabel_.Hide();
		calibreLabel_.Hide();
		clipLabel_.Hide();
		rofLabel_.Hide();
		weightLabel_.Hide();
		projectLabel_.Hide();
		muzzlevelLabel_.Hide();
		muzzleenLabel_.Hide();
	}

	void AddWeapon( BuyMenuWeaponInfo info )
	{
		weapons[numWeapons] = info;

		int key = '1' + numWeapons;
		Point pt;
		pt.x = 100;
		pt.y = 180 + numWeapons * 50;

		CUtlString labelKey;
		labelKey.Format( "Cstrike_%s", info.name );

		CEventCallback pressCb = MenuCb( &CClientBaseBuyMenu::weaponPressedCb );
		pressCb.pExtra = &weapons[numWeapons];

		CMenuAction *btn = AddButton( key, L( labelKey.String() ), pt, pressCb );
		btn->onPressed.pExtra = &weapons[numWeapons];

		btn->onGotFocus = MenuCb( &CClientBaseBuyMenu::weaponFocusCb );
		btn->onGotFocus.pExtra = &weapons[numWeapons];

		numWeapons++;
	}

	CMenuBitmap previewBackground;
	CMenuBitmap bitmap;
	CBuyMenuWeaponView weaponView;
	CMenuAction priceLabel, priceLabel_;
	CMenuAction originLabel, originLabel_;
	CMenuAction calibreLabel, calibreLabel_;
	CMenuAction clipLabel, clipLabel_;
	CMenuAction rofLabel, rofLabel_;
	CMenuAction weightLabel, weightLabel_;
	CMenuAction projectLabel, projectLabel_;
	CMenuAction muzzlevelLabel, muzzlevelLabel_;
	CMenuAction muzzleenLabel, muzzleenLabel_;

	BuyMenuWeaponInfo weapons[10];
	int numWeapons = 0;

	enum ammoClass_e
	{
		BUY_NONE,
		BUY_PRIMAMMO,
		BUY_SECAMMO,
		BUY_EQUIPMENT
	} eAmmoClass = BUY_NONE;

	void weaponFocusCb( void *pExtra )
	{
		BuyMenuWeaponInfo *weapon = (BuyMenuWeaponInfo*)pExtra;

		previewBackground.Show();
		bitmap.Show();
		priceLabel.Show();
		originLabel.Show();

		priceLabel_.Show();
		originLabel_.Show();

		if( eAmmoClass != BUY_EQUIPMENT )
		{
			calibreLabel.Show();
			clipLabel.Show();
			rofLabel.Show();
			weightLabel.Show();
			projectLabel.Show();
			muzzlevelLabel.Show();
			muzzleenLabel.Show();

			calibreLabel_.Show();
			clipLabel_.Show();
			rofLabel_.Show();
			weightLabel_.Show();
			projectLabel_.Show();
			muzzlevelLabel_.Show();
			muzzleenLabel_.Show();
		}

		CUtlString labelKey;
		labelKey.Format( "%s_%sPrice", eAmmoClass == BUY_EQUIPMENT ? "Cstrike" : "CStrike", weapon->name2 );
		priceLabel_.SetText( L( labelKey.String() ) );

		if( eAmmoClass == BUY_EQUIPMENT )
		{
			CUtlString descriptionKey;
			descriptionKey.Format( "Cstrike_%sDescription", weapon->name2 );
			CUtlString translatedDescription;
			NormalizeTranslationString( L( descriptionKey.String() ), translatedDescription );
			originLabel_.SetText( translatedDescription.String() );
		}
		else
		{
			CUtlString key;
			key.Format( "CStrike_%sOrigin", weapon->name2 );
			originLabel_.SetText( L( key.String() ) );

			key.Format( "CStrike_%sCalibre", weapon->name2 );
			calibreLabel_.SetText( L( key.String() ) );

			key.Format( "CStrike_%sClipCapacity", weapon->name2 );
			clipLabel_.SetText( L( key.String() ) );

			key.Format( "CStrike_%sRateOfFire", weapon->name2 );
			rofLabel_.SetText( L( key.String() ) );

			key.Format( "CStrike_%sWeightEmpty", weapon->name2 );
			const char *tr = TranslateStringIfFound( key.String() );
			if( tr )
			{
				weightLabel.SetText( L( "CStrike_WeightEmptyLabel" ) );
			}
			else
			{
				weightLabel.SetText( L( "CStrike_WeightLoadedLabel" ) );
				key.Format( "CStrike_%sWeightLoaded", weapon->name2 );
				tr = TranslateStringIfFound( key.String() );
			}

			if( !tr )
			{
				tr = key.String();
			}

			weightLabel_.SetText( L( tr ) );

			key.Format( "CStrike_%sProjectileWeight", weapon->name2 );
			projectLabel_.SetText( L( key.String() ) );

			key.Format( "CStrike_%sMuzzleVelocity", weapon->name2 );
			muzzlevelLabel_.SetText( L( key.String() ) );

			key.Format( "CStrike_%sMuzzleEnergy", weapon->name2 );
			muzzleenLabel_.SetText( L( key.String() ) );
		}

		CUtlString imagePath;
		imagePath.Format( "gfx/vgui/%s.tga", weapon->image );
		bitmap.SetPicture( imagePath.String() );
		bitmap.colorBase = uiColorWhite;
		if( weaponView.Load( weapon->image ))
		{
			bitmap.Hide();
			previewBackground.Hide();
			weaponView.Show();
		}
		else weaponView.Hide();
	}

	void weaponPressedCb( void *pExtra )
	{
		BuyMenuWeaponInfo *weapon = (BuyMenuWeaponInfo*)pExtra;
		confirmCb( (void*)weapon->command );
	}

	void confirmCb( void *pExtra )
	{
		const char *command = (const char*)pExtra;
		EngFuncs::ClientCmd( true, command );

		if( EngFuncs::GetCvarFloat( "ui_cs_autofill" ))
		{
			switch( eAmmoClass )
			{
			case BUY_NONE:
				break;
			case BUY_PRIMAMMO: EngFuncs::ClientCmd( false, "primammo" ); break;
			case BUY_SECAMMO:  EngFuncs::ClientCmd( false, "secammo" ); break;
			case BUY_EQUIPMENT: break;
			}
		}
		UI_CloseClientMenu();
	}
};
// "Auto buy ammo" as a button of the buy menu (same box, colours and font as AUTO-BUY / RE-BUY above it)
// with a small tick square, not the old menu's checkbox picture that didn't belong here
class CBuyMenuToggle : public CMenuCheckBox
{
public:
	void VidInit() override
	{
		CMenuCheckBox::VidInit();
		colorBase.SetDefault( uiPromptTextColor );
	}
	void Draw() override
	{
		bool hover = FBitSet( iFlags, QMF_HASMOUSEFOCUS ) || this == m_pParent->ItemAtCursor();
		if( hover )
			UI_FillRect( m_scPos, m_scSize, PackRGBA( 255, 0, 0, 64 ));
		UI_DrawRectangleExt( m_scPos, m_scSize, uiInputTextColor, 1 );

		int box = m_scSize.h / 2;
		int inset = (int)( 8 * uiStatic.scaleX );
		Point bp( m_scPos.x + inset, m_scPos.y + ( m_scSize.h - box ) / 2 );
		UI_DrawRectangleExt( bp, Size( box, box ), uiInputTextColor, 1 );
		if( bChecked )
		{
			int in = Q_max( 2, box / 4 );
			UI_FillRect( bp.x + in, bp.y + in, box - in * 2, box - in * 2, uiPromptTextColor );
		}
		Point tp( bp.x + box + inset, m_scPos.y );
		UI_DrawString( font, tp, Size( m_scSize.w - ( tp.x - m_scPos.x ), m_scSize.h ), szName,
			hover ? uiColorWhite : (unsigned int)colorBase, m_scChSize, QM_LEFT, ETF_SHADOW | ETF_NOSIZELIMIT );
	}
};

class CClientMainBuyMenu : public CClientWindow {
public:
	virtual void _Init() override;

	void SetTeam( int team ) { m_iTeam = team; }
	int GetTeam() const { return m_iTeam; }

private:
	CMenuAction categoriesTitle;
	CMenuBitmap columnDivider;
	CBuyMenuToggle autoFill;
	int m_iTeam = TEAM_TERRORIST;
};
class CClientPistolsTMenu         : public CClientBaseBuyMenu { virtual void _Init() override; };
class CClientPistolsCTMenu        : public CClientBaseBuyMenu { virtual void _Init() override; };
class CClientShotgunsMenu         : public CClientBaseBuyMenu { virtual void _Init() override; };
class CClientSubMachineGunsTMenu  : public CClientBaseBuyMenu { virtual void _Init() override; };
class CClientSubMachineGunsCTMenu : public CClientBaseBuyMenu { virtual void _Init() override; };
class CClientRiflesTMenu          : public CClientBaseBuyMenu { virtual void _Init() override; };
class CClientRiflesCTMenu         : public CClientBaseBuyMenu { virtual void _Init() override; };
class CClientMachineGunsMenu      : public CClientBaseBuyMenu { virtual void _Init() override; };
class CClientItemTMenu            : public CClientBaseBuyMenu { virtual void _Init() override; };
class CClientItemCTMenu           : public CClientBaseBuyMenu { virtual void _Init() override; };

template <typename T>
void Menu_Show( void )
{
	EngFuncs::KEY_SetDest( KEY_MENU );
	static T menu;
	menu.Show();
}

template <typename T>
void Menu_Show( int team )
{
	EngFuncs::KEY_SetDest( KEY_MENU );
	static T menu;
	menu.Show();
}

template <>
void Menu_Show<CClientMainBuyMenu>( int team )
{
	EngFuncs::KEY_SetDest( KEY_MENU );
	static CClientMainBuyMenu menu;
	menu.SetTeam( team );
	menu.Show();
}

template <typename T, typename CT>
void Menu_Show_Team( int num ) { num == TEAM_TERRORIST ? Menu_Show<T>() : Menu_Show<CT>(); }

template <typename T, typename CT>
void Menu_Show_Team( CMenuBaseItem *item, void * ) {
	item->Parent()->Hide();
	CClientMainBuyMenu *menu = static_cast<CClientMainBuyMenu *>( item->Parent() );
	if( menu && menu->GetTeam() == TEAM_TERRORIST )
		Menu_Show<T>();
	else
		Menu_Show<CT>();
}

void UI_BuyMenu_Show( int param1, int param2 ) { Menu_Show<CClientMainBuyMenu>( param2 ); }
void UI_BuyMenu_Pistol_Show( int param1, int param2 ) { Menu_Show_Team<CClientPistolsTMenu, CClientPistolsCTMenu>( param2 ); }
void UI_BuyMenu_Shotgun_Show( int param1, int param2 ) { Menu_Show<CClientShotgunsMenu>( param2 ); }
void UI_BuyMenu_Submachine_Show( int param1, int param2 ) { Menu_Show_Team<CClientSubMachineGunsTMenu, CClientSubMachineGunsCTMenu>( param2 ); }
void UI_BuyMenu_Rifle_Show( int param1, int param2 ) { Menu_Show_Team<CClientRiflesTMenu, CClientRiflesCTMenu>( param2 ); }
void UI_BuyMenu_Machinegun_Show( int param1, int param2 ) { Menu_Show_Team<CClientMachineGunsMenu, CClientMachineGunsMenu>( param2 ); }
void UI_BuyMenu_Item_Show( int param1, int param2 ) { Menu_Show_Team<CClientItemTMenu, CClientItemCTMenu>( param2 ); }

void CClientMainBuyMenu::_Init()
{
	szName = L("Cstrike_Buy_Menu");
	const int buttonsTopY = 190;
	const int buttonsStepY = 50;
	const int buttonHeight = 32;
	const int leftButtonsCount = 9; // 1..8 + 0 cancel

	categoriesTitle.SetInactive( true );
	categoriesTitle.SetText( L( "Cstrike_Select_Category" ) );
	categoriesTitle.SetCharSize( QM_SMALLERFONT );
	categoriesTitle.pos = Point( 100, 150 );
	categoriesTitle.size = Size( 250, 24 );
	categoriesTitle.colorBase = uiPromptTextColor;
	categoriesTitle.m_bLimitBySize = false;
	AddItem( categoriesTitle );

	columnDivider.SetCoord( 375, buttonsTopY );
	columnDivider.SetSize( 2, ( leftButtonsCount - 1 ) * buttonsStepY + buttonHeight );
	columnDivider.SetRenderMode( QM_DRAWNORMAL );
	columnDivider.colorBase = PackAlpha( uiInputTextColor, 128 );
	AddItem( columnDivider );

	Point pt = Point( 100, buttonsTopY );
	AddButton( '1', L( "Cstrike_Pistols" ), pt, Menu_Show_Team<CClientPistolsTMenu, CClientPistolsCTMenu> );
	pt.y += 50;
	AddButton( '2', L( "Cstrike_Shotguns" ), pt, Menu_Show_Team<CClientShotgunsMenu, CClientShotgunsMenu> );
	pt.y += 50;
	AddButton( '3', L( "Cstrike_SubMachineGuns" ), pt, Menu_Show_Team<CClientSubMachineGunsTMenu, CClientSubMachineGunsCTMenu> );
	pt.y += 50;
	AddButton( '4', L( "Cstrike_Rifles" ), pt, Menu_Show_Team<CClientRiflesTMenu, CClientRiflesCTMenu> );
	pt.y += 50;
	AddButton( '5', L( "Cstrike_MachineGuns" ), pt, Menu_Show_Team<CClientMachineGunsMenu, CClientMachineGunsMenu> );
	pt.y += 50;
	AddButton( '6', L( "Cstrike_Prim_Ammo" ), pt, ExecAndHide( "primammo" ) );
	pt.y += 50;
	AddButton( '7', L( "Cstrike_Sec_Ammo" ), pt, ExecAndHide( "secammo" ));
	pt.y += 50;
	AddButton( '8', L( "Cstrike_Equipment" ), pt, Menu_Show_Team<CClientItemTMenu, CClientItemCTMenu> );
	pt.y += 50;
	AddButton( '0', L( "Cstrike_Cancel" ), pt, CEventCallback( []( CMenuBaseItem *, void * ) { UI_CloseClientMenu(); } ) );

	pt.x = 400;
	pt.y = buttonsTopY;
	AddButton( 'A', L( "Cstrike_BuyMenuAutobuy" ), pt, ExecAndHide( "autobuy" ) );
	pt.y += 50;
	AddButton( 'R', L( "Cstrike_BuyMenuRebuy" ), pt, ExecAndHide( "rebuy" ) );
	pt.y += 50;

	autoFill.szName = L( "Auto buy ammo" );
	autoFill.pos = pt;
	autoFill.size = Size( 250, 32 );
	autoFill.SetCharSize( QM_SMALLERFONT );
	autoFill.colorBase = uiPromptTextColor;
	autoFill.LinkCvar( "ui_cs_autofill" );
	autoFill.onChanged = CMenuEditable::WriteCvarCb;

	AddItem( autoFill );
}
void CClientPistolsTMenu::_Init()
{
	szName = L( "Cstrike_PistolsLabel" );
	eAmmoClass = BUY_SECAMMO;

	AddWeapon( BuyMenuWeaponInfo{ "Glock18", "glock18", "glock", "Glock" });
	AddWeapon( BuyMenuWeaponInfo{ "USP45", "usp45", "usp", "USP45" });
	AddWeapon( BuyMenuWeaponInfo{ "P228", "p228", "p228", "P228" });
	AddWeapon( BuyMenuWeaponInfo{ "DesertEagle", "deserteagle", "deagle", "DesertEagle" });
	AddWeapon( BuyMenuWeaponInfo{ "Elites", "elites", "elites", "Elites" });

}
void CClientPistolsCTMenu::_Init()
{
	szName = L( "Cstrike_PistolsLabel" );
	eAmmoClass = BUY_SECAMMO;

	AddWeapon( BuyMenuWeaponInfo{ "Glock18", "glock18", "glock", "Glock" });
	AddWeapon( BuyMenuWeaponInfo{ "USP45", "usp45", "usp", "USP45" });
	AddWeapon( BuyMenuWeaponInfo{ "P228", "p228", "p228", "P228" });
	AddWeapon( BuyMenuWeaponInfo{ "DesertEagle", "deserteagle", "deagle", "DesertEagle" });
	AddWeapon( BuyMenuWeaponInfo{ "FiveSeven", "fiveseven", "fiveseven", "FiveSeven" });
}
void CClientShotgunsMenu::_Init()
{
	szName = L( "Cstrike_ShotgunsLabel" );
	eAmmoClass = BUY_PRIMAMMO;

	AddWeapon( BuyMenuWeaponInfo{ "m3", "m3", "m3", "M3" });
	AddWeapon( BuyMenuWeaponInfo{ "xm1014", "xm1014", "xm1014",	"XM1014" });
}

void CClientSubMachineGunsTMenu::_Init()
{
	szName = L( "Cstrike_SubmachinegunsLabel" );
	eAmmoClass = BUY_PRIMAMMO;

	AddWeapon( BuyMenuWeaponInfo{ "MAC10", "mac10", "mac10", "Mac10" });
	AddWeapon( BuyMenuWeaponInfo{ "MP5", "mp5", "mp5", "MP5" });
	AddWeapon( BuyMenuWeaponInfo{ "UMP45", "ump45", "ump45", "UMP45" });
	AddWeapon( BuyMenuWeaponInfo{ "P90", "p90", "p90", "P90" });
}
void CClientSubMachineGunsCTMenu::_Init()
{
	szName = L( "Cstrike_SubmachinegunsLabel" );
	eAmmoClass = BUY_PRIMAMMO;

	AddWeapon( BuyMenuWeaponInfo{ "Tmp", "tmp", "tmp", "TMP" });
	AddWeapon( BuyMenuWeaponInfo{ "MP5", "mp5", "mp5", "MP5" });
	AddWeapon( BuyMenuWeaponInfo{ "UMP45", "ump45", "ump45", "UMP45" });
	AddWeapon( BuyMenuWeaponInfo{ "P90", "p90", "p90", "P90" });
}
void CClientRiflesTMenu::_Init()
{
	szName = L( "Cstrike_RiflesLabel" );
	eAmmoClass = BUY_PRIMAMMO;

	AddWeapon( BuyMenuWeaponInfo{ "Galil", "galil", "galil", "Galil" });
	AddWeapon( BuyMenuWeaponInfo{ "AK47", "ak47", "ak47", "AK47" });
	AddWeapon( BuyMenuWeaponInfo{ "Scout_TER", "scout", "scout", "Scout" });
	AddWeapon( BuyMenuWeaponInfo{ "SG552", "sg552", "sg552", "SG552" });
	AddWeapon( BuyMenuWeaponInfo{ "AWP_TER", "awp", "awp", "AWP" });
	AddWeapon( BuyMenuWeaponInfo{ "G3SG1", "g3sg1", "g3sg1", "G3SG1" });

}
void CClientRiflesCTMenu::_Init()
{
	szName = L( "Cstrike_RiflesLabel" );
	eAmmoClass = BUY_PRIMAMMO;

	AddWeapon( BuyMenuWeaponInfo{ "Famas", "famas", "famas", "Famas" });
	AddWeapon( BuyMenuWeaponInfo{ "Scout_CT", "scout", "scout", "Scout" });
	AddWeapon( BuyMenuWeaponInfo{ "M4A1", "m4a1", "m4a1", "M4A1" });
	AddWeapon( BuyMenuWeaponInfo{ "Aug", "aug", "aug", "Aug" });
	AddWeapon( BuyMenuWeaponInfo{ "SG550", "sg550", "sg550", "SG550" });
	AddWeapon( BuyMenuWeaponInfo{ "AWP_CT", "awp", "awp", "AWP" });

}
void CClientMachineGunsMenu::_Init()
{
	szName = L( "Cstrike_MachinegunsLabel" );
	eAmmoClass = BUY_PRIMAMMO;

	AddWeapon( BuyMenuWeaponInfo{ "M249", "m249", "m249", "M249" });
}
void CClientItemTMenu::_Init()
{
	szName = L( "Cstrike_EquipmentLabel" );
	eAmmoClass = BUY_EQUIPMENT;

	AddWeapon( BuyMenuWeaponInfo{ "Kevlar", "kevlar", "vest", "Kevlar" });
	AddWeapon( BuyMenuWeaponInfo{ "Kevlar_Helmet", "kevlar_helmet", "vesthelm", "KevlarHelmet" });
	AddWeapon( BuyMenuWeaponInfo{ "Flashbang", "flashbang", "flash", "Flashbang" });
	AddWeapon( BuyMenuWeaponInfo{ "HE_Grenade", "hegrenade", "hegren", "HEGrenade" });
	AddWeapon( BuyMenuWeaponInfo{ "Smoke_Grenade", "smokegrenade", "sgren", "SmokeGrenade" });
	AddWeapon( BuyMenuWeaponInfo{ "NightVision_Button_TER", "nightvision", "nvgs", "Nightvision" });
}
void CClientItemCTMenu::_Init()
{
	szName = L( "Cstrike_EquipmentLabel" );
	eAmmoClass = BUY_EQUIPMENT;

	AddWeapon( BuyMenuWeaponInfo{ "Kevlar", "kevlar", "vest", "Kevlar" });
	AddWeapon( BuyMenuWeaponInfo{ "Kevlar_Helmet", "kevlar_helmet", "vesthelm", "KevlarHelmet" });
	AddWeapon( BuyMenuWeaponInfo{ "Flashbang", "flashbang", "flash", "Flashbang" });
	AddWeapon( BuyMenuWeaponInfo{ "HE_Grenade", "hegrenade", "hegren", "HEGrenade" });
	AddWeapon( BuyMenuWeaponInfo{ "Smoke_Grenade", "smokegrenade", "sgren", "SmokeGrenade" });
	AddWeapon( BuyMenuWeaponInfo{ "Defuser", "defuser", "defuser", "Defuser" });
	AddWeapon( BuyMenuWeaponInfo{ "NightVision_Button_CT", "nightvision", "nvgs", "Nightvision" });
	AddWeapon( BuyMenuWeaponInfo{ "Shield", "shield", "shield", "Shield" });
}
