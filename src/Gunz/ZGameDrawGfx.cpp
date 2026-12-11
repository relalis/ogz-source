#include "stdafx.h"
#include "ZGameDrawGfx.h"
#include "ShaderGlobals.h"
#include "RealSpace2.h"
#include "Config.h"
#include "ZGame.h"
#include "ZMyCharacter.h"
#include "ZConfiguration.h"
#include "RDynamicLight.h"
#include "ZGameClient.h"
#include "ZWorldItem.h"
#include "RLenzFlare.h"
#include "ZEffectFlashBang.h"
#include "ZStencilLight.h"
#include "RGMain.h"
#include "Portal.h"
#include <fstream>
#include "defer.h"
#include "RUtil.h"
#include "RS2.h"
#include "Renderer.inl"
#include "RBspObject.h"
#include "Monochrome.h"
#include "ShaderUtil.h"

using namespace RealSpace2;

ZGameDrawGfx::ZGameDrawGfx(ZGame& Game) : Game(Game) {}

static void SetProjection()
{
#ifdef PORTAL
	if (g_pPortal->ForcingProjection())
		return;
#endif
	
	RSetProjection(GetFOV(), DEFAULT_NEAR_Z, g_fFarZ);
}

static void SetStatesPreDraw(ZGame& Game)
{
	auto profPreDraw = MBeginProfile("ZGame::OnPreDraw");

	SetProjection();

	bool bTrilinear = RIsTrilinear();

	RGetDevice()->SetSamplerState(0, RGSAMP_MAGFILTER, RGTEXF_LINEAR);
	RGetDevice()->SetSamplerState(0, RGSAMP_MINFILTER, RGTEXF_LINEAR);
	RGetDevice()->SetSamplerState(0, RGSAMP_MIPFILTER, bTrilinear ? RGTEXF_LINEAR : RGTEXF_NONE);
	RGetDevice()->SetSamplerState(1, RGSAMP_MAGFILTER, RGTEXF_LINEAR);
	RGetDevice()->SetSamplerState(1, RGSAMP_MINFILTER, RGTEXF_LINEAR);
	RGetDevice()->SetSamplerState(1, RGSAMP_MIPFILTER, bTrilinear ? RGTEXF_LINEAR : RGTEXF_NONE);

	if (Game.m_bShowWireframe) {
		RGetDevice()->SetRenderState(RGRS_FILLMODE, RGFILL_WIREFRAME);
		RGetDevice()->SetRenderState(RGRS_LIGHTING, FALSE);
		Game.GetWorld()->SetFog(false);
	}
	else {
		RGetDevice()->SetRenderState(RGRS_FILLMODE, RGFILL_SOLID);
		Game.GetWorld()->SetFog(true);
	}

	Game.GetWorld()->GetBsp()->SetWireframeMode(Game.m_bShowWireframe);

	auto Identity = GetIdentityMatrix();
	RSetTransform(RGTS_WORLD, Identity);
	RGetDevice()->SetRenderState(RGRS_ALPHABLENDENABLE, false);
	RGetDevice()->SetRenderState(RGRS_SRCBLEND, RGBLEND_ONE);
	RGetDevice()->SetRenderState(RGRS_DESTBLEND, RGBLEND_ZERO);
	RGetDevice()->SetRenderState(RGRS_ZWRITEENABLE, true);

	RGetDevice()->SetTexture(0, nullptr);
	RGetDevice()->SetTexture(1, nullptr);
	RGetDevice()->SetTextureStageState(0, RGTSS_COLORARG1, RGTA_TEXTURE);
	RGetDevice()->SetTextureStageState(0, RGTSS_COLORARG2, RGTA_DIFFUSE);
	RGetDevice()->SetTextureStageState(0, RGTSS_COLOROP, RGTOP_MODULATE);
	RGetDevice()->SetTextureStageState(0, RGTSS_ALPHAOP, RGTOP_SELECTARG2);
	RGetDevice()->SetTextureStageState(0, RGTSS_ALPHAARG2, RGTA_DIFFUSE);
	RGetDevice()->SetTextureStageState(1, RGTSS_COLOROP, RGTOP_DISABLE);
	RGetDevice()->SetTextureStageState(1, RGTSS_ALPHAOP, RGTOP_DISABLE);
	RGetDevice()->SetFVF(RGFVF_XYZ | RGFVF_NORMAL | RGFVF_TEX1);

	RGetDevice()->SetRenderState(RGRS_CULLMODE, RGCULL_CW);
	RGetDevice()->SetRenderState(RGRS_NORMALIZENORMALS, TRUE);

	if (Game.m_pMyCharacter && ZGetConfiguration()->GetVideo()->bDynamicLight)
	{
		auto pos = Game.m_pMyCharacter->GetPosition();
		RGetDynamicLightManager()->SetPosition(pos);
	}

	MEndProfile(profPreDraw);
}

#define PROFILE_IMPL(expr, name) [&]{ auto name = MBeginProfile(#expr); { expr; } MEndProfile(name); }()
#define PROFILE(expr) PROFILE_IMPL(expr, TOKENIZE(prof, __COUNTER__))

void ZGameDrawGfx::DrawScene()
{
	auto profZGameDraw = MBeginProfile("ZGame::Draw");

	// Draw portals. This must happen before the rest of the draw
	// so that there are no depth values overriding the render
	// of the world from the portals' perspectives.
#ifdef PORTAL
	g_pPortal->PreDraw();
#endif

	GetRGMain().OnPreDrawGame();

	SetStatesPreDraw(Game);

	GetRenderer().PostProcess.Begin();

	{
		// Save the world matrix because, apparently, something in this block mutates it.
		rmatrix OrigWorld = RGetTransform(RGTS_WORLD);

		// Draw the world, i.e. the
		// - Skybox
		// - Static parts of the map
		// - Emblem flags (e.g. the red flags from Mansion).
		PROFILE(Game.GetWorld()->Draw());

		if (Game.GetMapDesc())
			Game.GetMapDesc()->DrawMapDesc();

		if (Game.GetMatch()->GetRoundState() != MMATCH_ROUNDSTATE_PREPARE)
		{
			// Draw all ZObjects, such as players and quest monsters.
			PROFILE(Game.m_ObjectManager.Draw());
			IF_DEBUG(Game.m_render_poly_cnt = RealSpace2::g_poly_render_cnt;);
		}

		RSetTransform(RGTS_WORLD, OrigWorld);
	}

	// Draw world items, such as medkits on the ground and HP, AP, and ammo spawns.
	// This pass draws world items that are below water, since we haven't rendered it yet.
	ZGetWorldItemManager()->Draw(0, Game.GetWorld()->GetWaterHeight(), Game.GetWorld()->IsWaterMap());

	// Draw "weapons," such as grenades and medkits in flight.
	PROFILE(Game.m_WeaponManager.Render());
	// Draw map objects. Not sure what an example of these would be?
	PROFILE(Game.GetWorld()->GetBsp()->DrawObjects());
	// Draw water
	PROFILE(Game.GetWorld()->GetWaters()->Render());

	// Draw effects
	// TODO: Remove whatever code is using the time.
	if (Game.GetMatch()->GetRoundState() != MMATCH_ROUNDSTATE_PREPARE)
		PROFILE(ZGetEffectManager()->Draw(GetGlobalTimeMS()));

	// Draw world items above water.
	PROFILE(ZGetWorldItemManager()->Draw(1, Game.GetWorld()->GetWaterHeight(), Game.GetWorld()->IsWaterMap()));

	// Draw particles
	PROFILE(RGetParticleSystem()->Draw());

	// Draw lens flare from the sun.
	if (RReadyLenzFlare())
		PROFILE(RGetLenzFlare()->Render(RCameraPosition, Game.GetWorld()->GetBsp()));

	PROFILE(GetRGMain().OnDrawGame());

	SetProjection();
	RSetFog(FALSE);

	// Draw the blinding effect of flashbangs
	if (IsActivatedFlashBangEffect())
		PROFILE(ShowFlashBangEffect());

	// Draw dynamic lighting
	if (Z_VIDEO_DYNAMICLIGHT)
		PROFILE(ZGetStencilLight()->Render());

	PROFILE(Game.GetMatch()->OnDrawGameMessage());

	PROFILE(g_pPortal->PostDraw());

	GetRenderer().PostProcess.End();

	MEndProfile(profZGameDraw);
}
#undef PROFILE

void ZGameDrawGfx::Draw()
{
	// Don't render if the device is lost
	if (RIsReadyToRender() == R_NOTREADY)
		return;

	DrawScene();
}