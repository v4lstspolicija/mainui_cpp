/*
JoinClass.cpp - Character class selection menu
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
#include "PlayerModelView.h"

// the gun in the model's hands: the server precached the p_ models, so the engine knows their index
// (Sys_GetNativeObject "ModelIndexAPI"); it follows the right hand in the menu's own pose
struct model_index_api_t { int version; int (*ModelIndex)( const char *name ); };

static void HoldWeapon( CMenuPlayerModelView &view, const char *weapon )
{
	view.weaponModel = 0;
	cvar_t *on = EngFuncs::CvarRegister( "ui_class_weapon", "1", FCVAR_ARCHIVE );
	if( !view.ent || ( on && !on->value ) || !EngFuncs::textfuncs.pfnGetNativeObject )
		return;
	model_index_api_t *api = (model_index_api_t *)EngFuncs::textfuncs.pfnGetNativeObject( "ModelIndexAPI" );
	if( !api || api->version < 1 )
		return;
	view.weaponModel = api->ModelIndex( weapon );
	if( !view.weaponModel )
		return;
}

class CClientJoinClass : public CClientWindow
{
public:
	typedef CClientWindow BaseClass;
	CClientJoinClass() : BaseClass( "CClientJoinClass" ) {}

	CEventCallback MakeCb( const char *cmd )
	{
		return CEventCallback( MenuCb( &CClientJoinClass::classPressedCb ), (void*)cmd );
	}

	CEventCallback MakeFocusCb( const char *cmd )
	{
		return CEventCallback( MenuCb( &CClientJoinClass::classFocusCb ), (void*)cmd );
	}

	void _Init();
	void Reload();

	CMenuAction *AddButton( int key, const char *name, const char *modelname, Point pos );

	bool hasCzero;
	CMenuPlayerModelView player;
	CMenuAction name; // "THE PHOENIX FACTION", like the Windows class menu
	CMenuAction text;

	void ConfirmSelection()
	{
		UI_CloseClientMenu();
		EngFuncs::ClientCmd( false, command );
	}

protected:
	const char *m_szDefaultClass;

private:
	CUtlString command;

	void classFocusCb( void *pExtra )
	{
		player.Show();
		name.Show();
		text.Show();
		const char *sz = (const char *)pExtra;
		const char *loctext = NULL;
		const char *locname = NULL;
		CUtlString model;
		
		struct ClassEntry {
			const char *modelT;
			const char *modelCT;
			const char *labelT;
			const char *labelCT;
			int joinClass;
			const char *nameT;
			const char *nameCT;
		};

		static constexpr int JOINCLASS_AUTO_CS = 5;
		static constexpr int JOINCLASS_AUTO_CZ = 6;

		static const ClassEntry classTable[] =
		{
			{ "terror",   "urban",    "Cstrike_Terror_Label", "Cstrike_Urban_Label", 1, "Cstrike_Terror_Name", "Cstrike_Urban_Name" },
			{ "leet",     "gsg9",     "Cstrike_Leet_Label", "Cstrike_GSG9_Label", 2, "Cstrike_Leet_Name", "Cstrike_GSG9_Name" },
			{ "arctic",   "sas",      "Cstrike_Arctic_Label", "Cstrike_SAS_Label", 3, "Cstrike_Arctic_Name", "Cstrike_SAS_Name" },
			{ "guerilla", "gign",     "Cstrike_Guerilla_Label", "Cstrike_GIGN_Label", 4, "Cstrike_Guerilla_Name", "Cstrike_GIGN_Name" },
		};

		static const ClassEntry czeroClass = { "militia",  "spetsnaz", "Cstrike_Militia_Label", "Cstrike_Spetsnaz_Label", 5, "Cstrike_Militia_Name", "Cstrike_Spetsnaz_Name" };

		static constexpr int TOTAL_CLASSES = (int)(sizeof(classTable) / sizeof(classTable[0]));

		bool showModel = true;

		if( !strcmp( sz, "t_random" ) || !strcmp( sz, "ct_random" ) )
		{
			int joinClass = hasCzero ? JOINCLASS_AUTO_CZ : JOINCLASS_AUTO_CS;
			command.Format( "joinclass %d", joinClass );
			loctext = L( "Cstrike_AutoSelect_Label" );
			locname = L( "Cstrike_Autoselect_Name" );
			showModel = false;
		}
		else if( hasCzero && !strcmp( sz, czeroClass.modelT ) )
		{
			command.Format( "joinclass %d", czeroClass.joinClass );
			loctext = L( czeroClass.labelT );
			locname = L( czeroClass.nameT );
		}
		else if( hasCzero && !strcmp( sz, czeroClass.modelCT ) )
		{
			command.Format( "joinclass %d", czeroClass.joinClass );
			loctext = L( czeroClass.labelCT );
			locname = L( czeroClass.nameCT );
		}
		else
		{
			int idx;
			for( idx = 0; idx < TOTAL_CLASSES; idx++ )
			{
				const ClassEntry &entry = classTable[idx];
				if( !strcmp( sz, entry.modelT ) )
				{
					command.Format( "joinclass %d", entry.joinClass );
					loctext = L( entry.labelT );
					locname = L( entry.nameT );
					break;
				}

				if( !strcmp( sz, entry.modelCT ) )
				{
					command.Format( "joinclass %d", entry.joinClass );
					loctext = L( entry.labelCT );
					locname = L( entry.nameCT );
					break;
				}
			}

			if( idx >= TOTAL_CLASSES )
				showModel = false;
		}

		if( !loctext )
			loctext = "";
		text.SetText( loctext );
		// a missing string comes back as its key: show nothing then
		name.SetText( locname && strncmp( locname, "Cstrike_", 8 ) ? locname : "" );

		if( showModel && ui_showclassmodels && ui_showclassmodels->value ) // try to load model
		{
			player.ent = EngFuncs::GetPlayerModel();
			if( player.ent )
			{
				model.Format( "models/player/%s/%s.mdl", sz, sz );
				player.hPlayerImage = 0;
				player.eOverrideMode = CMenuPlayerModelView::PMV_SHOWMODEL;
				EngFuncs::SetModel( player.ent, model );
				if( !player.ent->model )
				{
					showModel = false;
				}
				else
				{
					// holding the team's rifle, like in the game (ui_class_weapon 0: empty-handed)
					bool ct = false;
					for( int i = 0; i < TOTAL_CLASSES; i++ )
						if( !strcmp( sz, classTable[i].modelCT )) ct = true;
					if( !strcmp( sz, czeroClass.modelCT )) ct = true;
					HoldWeapon( player, ct ? "models/p_m4a1.mdl" : "models/p_ak47.mdl" );
				}
			}
			else
			{
				showModel = false;
			}
		}
		else
		{
			showModel = false;
		}

		if( !showModel )
		{
			model.Format( "gfx/vgui/%s.tga", sz );

			player.hPlayerImage = EngFuncs::PIC_Load( model );
			player.eOverrideMode = CMenuPlayerModelView::PMV_SHOWIMAGE;
		}
	}

	void classPressedCb( void *pExtra )
	{
		classFocusCb( pExtra );
		ConfirmSelection();
	}
};

static class CClientJoinClassT: public CClientJoinClass
{
	typedef CClientJoinClass BaseClass;
public:
	void _Init();
} uiJoinClassT;

static class CClientJoinClassCT: public CClientJoinClass
{
	typedef CClientJoinClass BaseClass;
public:
	void _Init();
} uiJoinClassCT;

void CClientJoinClass::_Init()
{

	// the Windows class menu (classes/*.res): the 256x196 class picture in a 300x196 box with
	// a thin border, the class name under it and the description under that (640x480 sizes
	// times 1.6 here). The 3D model is shown in it (ui_class_model 0 = the Windows picture)
	player.SetRect( 400, 180, 480, 314 );
	player.backgroundColor = uiColorBlack;
	player.colorStroke = PackRGBA( 255, 255, 255, 56 );
	player.iStrokeWidth = 1;
	player.eFocusAnimation = QM_NOFOCUSANIMATION;
	player.bDrawAsPlayer = false;
	player.iFlags |= QMF_MOUSEONLY;
	player.m_bCanCaptureFocus = false;

	name.SetRect( 400, 506, 520, 32 );
	name.SetBackground( 0U );
	name.iFlags |= QMF_INACTIVE;
	name.SetCharSize( QM_SMALLERFONT );
	name.eTextAlignment = QM_LEFT;
	name.m_bLimitBySize = true;

	text.SetRect( 400, 544, 520, 150 );
	text.SetBackground( 0U );
	text.iFlags |= QMF_INACTIVE;
	text.SetCharSize( QM_TINYFONT );
	text.eTextAlignment = QM_TOPLEFT;

	szName = L( "Cstrike_Join_Class" );
	AddItem( player );
	AddItem( name );
	AddItem( text );
}

void CClientJoinClass::Reload()
{
	keys[0].Reset();

	text.SetText( "" );
	name.SetText( "" );
	player.eOverrideMode = CMenuPlayerModelView::PMV_SHOWIMAGE;
	player.hPlayerImage = 0;
	player.ent = EngFuncs::GetPlayerModel();
	if( player.ent )
	{
		player.ent->angles[1] += 15;
	}

	if( m_szDefaultClass )
		classFocusCb( (void*)m_szDefaultClass );
}


CMenuAction *CClientJoinClass::AddButton( int key, const char *name, const char *modelname, Point pos )
{
	CMenuAction *act = CClientWindow::AddButton( key, name, pos, MakeCb( modelname ) );
	act->onGotFocus = MakeFocusCb( modelname );
	return act;
}

void CClientJoinClassT::_Init()
{
	m_szDefaultClass = "terror";
	AddButton( '1', L( "Cstrike_Terror" ), "terror",
		Point( 100, 180 ));
	AddButton( '2', L( "Cstrike_L337_Krew" ), "leet",
		Point( 100, 230 ));
	AddButton( '3', L( "Cstrike_Arctic" ), "arctic",
		Point( 100, 280 ));
	AddButton( '4', L( "Cstrike_Guerilla" ), "guerilla",
		Point( 100, 330 ));
	if( hasCzero )
	{
		AddButton( '5', L( "Cstrike_Militia" ), "militia",
			Point( 100, 380 ));
		m_iEnterKey = '6';
		AddButton( '6', L( "Cstrike_Auto_Select" ), "t_random",
			Point( 100, 430 ));
	}
	else
	{
		m_iEnterKey = '5';
		AddButton( '5', L( "Cstrike_Auto_Select" ), "t_random",
			Point( 100, 430 ));
	}

	BaseClass::_Init();
}

void CClientJoinClassCT::_Init()
{
	m_szDefaultClass = "urban";
	AddButton( '1', L( "Cstrike_Urban" ), "urban",
		Point( 100, 180 ));
	AddButton( '2', L( "Cstrike_GSG9" ), "gsg9",
		Point( 100, 230 ));
	AddButton( '3', L( "Cstrike_SAS" ), "sas",
		Point( 100, 280 ));
	AddButton( '4', L( "Cstrike_GIGN" ), "gign",
		Point( 100, 330 ));
	if( hasCzero )
	{
		AddButton( '5', L( "Cstrike_Spetsnaz" ), "spetsnaz",
			Point( 100, 380 ));
		m_iEnterKey = '6';
		AddButton( '6', L( "Cstrike_Auto_Select" ), "ct_random",
			Point( 100, 430 ));
	}
	else
	{
		m_iEnterKey = '5';
		AddButton( '5', L( "Cstrike_Auto_Select" ), "ct_random",
			Point( 100, 430 ));
	}

	BaseClass::_Init();
}

void UI_JoinClassT_Show( int param1, int param2 )
{
	uiJoinClassT.hasCzero = param1;
	EngFuncs::KEY_SetDest( KEY_MENU );
	uiJoinClassT.Show();
}

void UI_JoinClassCT_Show( int param1, int param2 )
{
	uiJoinClassCT.hasCzero = param1;
	EngFuncs::KEY_SetDest( KEY_MENU );
	uiJoinClassCT.Show();
}
