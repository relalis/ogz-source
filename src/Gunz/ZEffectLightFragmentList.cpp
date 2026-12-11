#include "stdafx.h"

#include "RealSpace2.h"
#include "ZEffectLightFragmentList.h"

ZEffectLightFragmentList::ZEffectLightFragmentList(void)
{
	m_fLifeTime = 1.f;
	m_fVanishTime = .5f;
}

ZEffectLightFragmentList::~ZEffectLightFragmentList(void)
{
}

void ZEffectLightFragmentList::Update(float fElapsed)
{
	for(iterator i=begin();i!=end();)
	{
		ZEFFECTBILLBOARDITEM *p=(ZEFFECTBILLBOARDITEM*)*i;

		p->fElapsedTime+=fElapsed;
		if( p->fElapsedTime > m_fLifeTime )
		{
			delete p;
			i=erase(i);
			continue;
		}

		rvector dir=p->velocity;
		Normalize(dir);

		rvector right;
		CrossProduct(&right, dir, RCameraDirection);
		CrossProduct(&p->normal, dir, right);
		CrossProduct(&p->up, p->normal, dir);

		p->velocity += fElapsed*p->accel;
		p->position += fElapsed*p->velocity;
		p->fOpacity = min(1.f, max(0.f, (m_fLifeTime - p->fElapsedTime) / m_fVanishTime));
		i++;
	}
}

void ZEffectLightFragmentList::BeginState()
{
	RGDevice* pDevice = RGetDevice();

	pDevice->SetRenderState(RGRS_ALPHATESTENABLE,	TRUE);
	pDevice->SetRenderState(RGRS_ZWRITEENABLE, FALSE);

	pDevice->SetRenderState(RGRS_ALPHABLENDENABLE, TRUE);
	pDevice->SetRenderState(RGRS_SRCBLEND, RGBLEND_SRCALPHA);
	pDevice->SetRenderState(RGRS_DESTBLEND, RGBLEND_ONE);

	pDevice->SetTextureStageState( 0, RGTSS_COLORARG1 , RGTA_TEXTURE );
	pDevice->SetTextureStageState( 0, RGTSS_COLOROP	, RGTOP_SELECTARG1 );
	pDevice->SetTextureStageState( 0, RGTSS_ALPHAARG1 , RGTA_DIFFUSE );
	pDevice->SetTextureStageState( 0, RGTSS_ALPHAOP	, RGTOP_SELECTARG1 );

	pDevice->SetSamplerState( 0, RGSAMP_ADDRESSU, RGTADDRESS_CLAMP );
	pDevice->SetSamplerState( 0, RGSAMP_ADDRESSV, RGTADDRESS_CLAMP );

	ZEffectBase::BeginState();
}