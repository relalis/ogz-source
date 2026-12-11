#include "stdafx.h"
#include "ZGame.h"
#include "ZStencilLight.h"
#include "RealSpace2.h"
#include "RMeshUtil.h"
#include "RBspObject.h"

#define CORRECTION		0.01f
#define SLSEGMENT		8
#define MAXLSID			60000
#define SLNITER			8
#define SLBASERADIUS	150

using namespace RealSpace2;

bool bInverse = false;

ZStencilLight* ZGetStencilLight() { return ZStencilLight::GetInstance(); }

ZStencilLight::ZStencilLight()
{
	m_id = 1;
	m_pTex = NULL;
	Mesh = CreateSphere(1, SLSEGMENT, SLSEGMENT);
}

ZStencilLight::~ZStencilLight()
{
	Destroy();
}

void ZStencilLight::Destroy()
{
	if(m_pTex)
	{
		RDestroyBaseTexture(m_pTex);
		m_pTex = NULL;
	}

	for (map<int, LightSource*>::iterator iter = m_LightSource.begin(); iter != m_LightSource.end(); )
	{
		LightSource* pLS = iter->second;
		SAFE_DELETE(pLS);
		iter = m_LightSource.erase(iter);
	}
	LightSource::Release();

	Mesh.Destroy();
}


void ZStencilLight::PreRender()
{
	RGDevice* pd3dDevice = RGetDevice();

	pd3dDevice->SetFVF( LIGHT_BSP_FVF );

	pd3dDevice->SetRenderState( RGRS_TEXTUREFACTOR, 0xffffffff );

	pd3dDevice->SetTextureStageState( 0, RGTSS_COLORARG1, RGTA_TEXTURE );
	pd3dDevice->SetTextureStageState( 0, RGTSS_COLOROP,   RGTOP_MODULATE);
	pd3dDevice->SetTextureStageState( 0, RGTSS_COLORARG2, RGTA_DIFFUSE );
	pd3dDevice->SetTextureStageState( 0, RGTSS_ALPHAARG1, RGTA_DIFFUSE );
	pd3dDevice->SetTextureStageState( 0, RGTSS_ALPHAOP,   RGTOP_SELECTARG1 );

	pd3dDevice->SetSamplerState( 0, RGSAMP_ADDRESSU, RGTADDRESS_CLAMP );
	pd3dDevice->SetSamplerState( 0, RGSAMP_ADDRESSV, RGTADDRESS_CLAMP );

	pd3dDevice->SetTextureStageState( 1, RGTSS_COLORARG1, RGTA_TEXTURE );
	pd3dDevice->SetTextureStageState( 1, RGTSS_COLOROP,   RGTOP_MODULATE);
	pd3dDevice->SetTextureStageState( 1, RGTSS_COLORARG2, RGTA_CURRENT );
	pd3dDevice->SetTextureStageState( 1, RGTSS_ALPHAARG1, RGTA_CURRENT );
	pd3dDevice->SetTextureStageState( 1, RGTSS_ALPHAOP,   RGTOP_SELECTARG1);

	pd3dDevice->SetRenderState( RGRS_AMBIENT, 0);
	pd3dDevice->LightEnable( 0, FALSE );
	pd3dDevice->LightEnable( 1, FALSE );
	pd3dDevice->SetRenderState( RGRS_LIGHTING, FALSE );

	pd3dDevice->SetRenderState(RGRS_ALPHABLENDENABLE, true );
	pd3dDevice->SetRenderState(RGRS_SRCBLEND, RGBLEND_SRCALPHA);
	pd3dDevice->SetRenderState(RGRS_DESTBLEND, RGBLEND_ONE);

	RSetTransform(RGTS_WORLD, IdentityMatrix());
}

void ZStencilLight::RenderStencil()
{
	RGDevice* dev = RGetDevice();

	dev->SetRenderState(RGRS_STENCILFUNC, RGCMP_ALWAYS);

	// update world matrix
	rmatrix world;
	GetIdentityMatrix(world);
	world._11 = m_Radius;
	world._22 = m_Radius;
	world._33 = m_Radius;
	world._41 = m_Position.x;
	world._42 = m_Position.y;
	world._43 = m_Position.z;
	RSetTransform(RGTS_WORLD, world);

	// render stencil
	dev->SetRenderState(RGRS_STENCILPASS, RGSTENCILOP_INCR);
	dev->SetRenderState(RGRS_CULLMODE, RGCULL_CW);
	Mesh.Draw();

	dev->SetRenderState(RGRS_STENCILPASS, RGSTENCILOP_DECR);
	dev->SetRenderState(RGRS_CULLMODE, RGCULL_CCW);
	Mesh.Draw();
}

void ZStencilLight::RenderStencil(const rvector& p, float raidus)
{
	RGDevice* dev = RGetDevice();
 
	dev->SetRenderState(RGRS_STENCILFUNC, RGCMP_ALWAYS);

	// update world matrix
	rmatrix world;
	GetIdentityMatrix(world);
	world._11 = raidus;
	world._22 = raidus;
	world._33 = raidus;
	world._41 = p.x;
	world._42 = p.y;
	world._43 = p.z;
	RSetTransform(RGTS_WORLD, world);

	if(bInverse)
	{
		dev->SetRenderState(RGRS_STENCILPASS, RGSTENCILOP_INCR);
		dev->SetRenderState(RGRS_CULLMODE, RGCULL_CCW);
		Mesh.Draw();

		dev->SetRenderState(RGRS_STENCILPASS, RGSTENCILOP_DECR);
		dev->SetRenderState(RGRS_CULLMODE, RGCULL_CW);
		Mesh.Draw();
	}
	else
	{
		dev->SetRenderState(RGRS_STENCILPASS, RGSTENCILOP_INCR);
		dev->SetRenderState(RGRS_CULLMODE, RGCULL_CW);
		Mesh.Draw();

		dev->SetRenderState(RGRS_STENCILPASS, RGSTENCILOP_DECR);
		dev->SetRenderState(RGRS_CULLMODE, RGCULL_CCW);
		Mesh.Draw();
	}	
	bInverse = false;
}
 
void ZStencilLight::RenderLight()
{
	RGDevice* dev = RGetDevice();

	static bool init = false;
	if(!init)
	{
		m_VBuffer[0].p		= { 0.0f - CORRECTION, 0.0f - CORRECTION, 0, 1.0f };
		m_VBuffer[0].color	= 0xFFFFFFFF;	m_VBuffer[0].tu		= 0.0f;	m_VBuffer[0].tv		= 0.0f;
		// right top
		m_VBuffer[1].p		= { RGetScreenWidth() + CORRECTION, 0.0f - CORRECTION, 0, 1.0f };
		m_VBuffer[1].color	= 0xFFFFFFFF;	m_VBuffer[1].tu		= 1.0f;	m_VBuffer[1].tv		= 0.0f;
		// right bottom
		m_VBuffer[2].p		= { RGetScreenWidth() + CORRECTION, RGetScreenHeight() + CORRECTION, 0, 1.0f };
		m_VBuffer[2].color	= 0xFFFFFFFF;	m_VBuffer[2].tu		= 1.0f;	m_VBuffer[2].tv		= 1.0f;
		// left bottom
		m_VBuffer[3].p		= { 0.0f - CORRECTION, static_cast<float>(RGetScreenHeight()), 0, 1.0f };
		m_VBuffer[3].color	= 0xFFFFFFFF;	m_VBuffer[3].tu		= 0.0f;	m_VBuffer[3].tv		= 1.0f;

		init = true;
	}

 	RSetWBuffer(FALSE);
	dev->SetRenderState(RGRS_SRCBLEND, RGBLEND_SRCALPHA);

	dev->SetTextureStageState(0,RGTSS_COLORARG1, RGTA_TFACTOR);
	dev->SetTextureStageState(0,RGTSS_COLORARG2, RGTA_DIFFUSE);
	dev->SetTextureStageState(0,RGTSS_COLOROP, RGTOP_MODULATE);
	dev->SetTextureStageState(0,RGTSS_ALPHAARG1, RGTA_TFACTOR);
	dev->SetTextureStageState(0,RGTSS_ALPHAARG2, RGTA_DIFFUSE);
	dev->SetTextureStageState(0,RGTSS_ALPHAOP, RGTOP_MODULATE);

  	dev->SetRenderState(RGRS_TEXTUREFACTOR, 0x05FF7722);

  	dev->SetRenderState(RGRS_STENCILFUNC, RGCMP_LESSEQUAL);

	dev->SetFVF( RTLVertexType );
	dev->DrawPrimitiveUP( RGPT_TRIANGLEFAN, 2, m_VBuffer, sizeof(RTLVertex) );

	RSetWBuffer(TRUE);
}

void ZStencilLight::PostRender()
{
	RGDevice* pd3dDevice=RGetDevice();

	pd3dDevice->SetRenderState(RGRS_ZFUNC, RGCMP_LESSEQUAL );

	pd3dDevice->SetRenderState(RGRS_ALPHABLENDENABLE, false );
	pd3dDevice->SetRenderState(RGRS_SRCBLEND, RGBLEND_ONE);
	pd3dDevice->SetRenderState(RGRS_DESTBLEND, RGBLEND_ZERO);
	pd3dDevice->SetRenderState(RGRS_ZWRITEENABLE, true );
	pd3dDevice->SetTexture(0, nullptr);
	pd3dDevice->SetTexture(1, nullptr);
	pd3dDevice->SetTextureStageState( 0, RGTSS_COLORARG1, RGTA_TEXTURE );
	pd3dDevice->SetTextureStageState( 0, RGTSS_COLORARG2, RGTA_DIFFUSE);
	pd3dDevice->SetTextureStageState( 0, RGTSS_COLOROP,   RGTOP_MODULATE );
	pd3dDevice->SetTextureStageState( 0, RGTSS_ALPHAOP,   RGTOP_SELECTARG1 );
	pd3dDevice->SetTextureStageState( 0, RGTSS_ALPHAARG2, RGTA_DIFFUSE );
	pd3dDevice->SetTextureStageState( 1, RGTSS_COLOROP,   RGTOP_DISABLE );
	pd3dDevice->SetTextureStageState( 1, RGTSS_ALPHAOP,   RGTOP_DISABLE );
	pd3dDevice->SetRenderState(RGRS_CULLMODE, RGCULL_CCW);

	pd3dDevice->SetSamplerState( 0, RGSAMP_ADDRESSU, RGTADDRESS_WRAP );
	pd3dDevice->SetSamplerState( 0, RGSAMP_ADDRESSV, RGTADDRESS_WRAP );

	pd3dDevice->SetFVF(RGFVF_XYZ | RGFVF_NORMAL | RGFVF_TEX1 );

	pd3dDevice->SetRenderState(RGRS_STENCILFUNC, RGCMP_ALWAYS);
} 

void ZStencilLight::Render()
{
	if(m_LightSource.size()<=0) return;

	PreRender();
	for( map<int, LightSource*>::iterator iter = m_LightSource.begin(); iter != m_LightSource.end(); ++iter)
	{			
		LightSource* pLS = iter->second;
		if(!isInViewFrustum(pLS->pos, RGetViewFrustum())) continue;

		RGLight light;
		light.Type			= RGLIGHT_POINT;
		light.Ambient.r		= 0.1f;
		light.Ambient.g		= 0.1f;
		light.Ambient.b		= 0.1f;
		light.Specular.r	= 1.0f;
		light.Specular.g	= 1.0f;
		light.Specular.b	= 1.0f;
		light.Attenuation0	= 0.05f; 
		light.Attenuation1	= 0.002f; 
		light.Attenuation2	= 0.0f; 

		light.Range			= 300.f;
		light.Position		= pLS->pos;

		float fPower = pLS->bAttenuation ? 
			pLS->power * cos(float(GetGlobalTimeMS()-pLS->attenuationTime)/(pLS->deadTime-pLS->attenuationTime)*.5*PI)
			: pLS->power;
		fPower = min(1.f,max(0.f,fPower));

		light.Diffuse.r		= fPower;
		light.Diffuse.g		= .5*fPower;
		light.Diffuse.b		= .25*fPower;

		ZGetGame()->GetWorld()->GetBsp()->DrawLight(&light);
	}
	
	PostRender();
	return;

	if(m_LightSource.size()<=0) return;

	for( int i = 0; i < SLNITER; ++i )
	{		
		PreRender();
		for( map<int, LightSource*>::iterator iter = m_LightSource.begin(); iter != m_LightSource.end(); ++iter)
		{			
			LightSource* pLS = iter->second;
			if(!isInViewFrustum(pLS->pos, RGetViewFrustum())) continue;
			float radius = SLBASERADIUS*pLS->power;
			for(int j = 0 ; j < i; ++j ) radius = radius*0.95f;
			auto vec = pLS->pos - RCameraPosition;
			if (MagnitudeSq(vec) < radius*radius) bInverse = true;
			RenderStencil( pLS->pos, radius );
		}	
		RenderLight();
	}
	PostRender();
}

int ZStencilLight::AddLightSource(const rvector& p, float power )
{
	LightSource* pNew = new LightSource;
	pNew->bAttenuation = false;
	pNew->pos = p;
	pNew->power = power;
	m_LightSource.insert( map<int,LightSource*>::value_type(m_id,pNew) );
	int rid = m_id;
	m_id = m_id>=MAXLSID?1:m_id+1;
	return rid;
}

int ZStencilLight::AddLightSource(const rvector& p, float power,	DWORD lastTime )
{
	LightSource* pNew = new LightSource;
	pNew->bAttenuation = true;
 	pNew->pos = p;
	pNew->power = power;
	pNew->attenuationTime = GetGlobalTimeMS();
	pNew->deadTime = pNew->attenuationTime + lastTime;
	m_LightSource.insert( map<int,LightSource*>::value_type(m_id,pNew) );
	int rid = m_id;
	m_id = m_id>=MAXLSID?1:m_id+1;
	DMLog("light %d added\n", rid);
	return rid;
}

bool ZStencilLight::SetLightSourcePosition( int id, const rvector& p )
{
	map<int, LightSource*>::iterator iter = m_LightSource.find(id);
	if(iter!=m_LightSource.end()) {
		LightSource* pLS = iter->second;
		if(pLS != NULL)
		{ 
			pLS->pos = p;
			return true;
		}
	}
	return false;
}

bool ZStencilLight::DeleteLightSource( int id )
{
	map<int, LightSource*>::iterator iter = m_LightSource.find(id);
	if(iter!=m_LightSource.end()) {
		LightSource* pLS = iter->second;
		if(pLS != NULL)
		{ 
			SAFE_DELETE(pLS);
			m_LightSource.erase(iter);
			return true;
		}
	}
	return false;
}

bool ZStencilLight::DeleteLightSource( int id, DWORD lastTime )
{
	map<int, LightSource*>::iterator iter = m_LightSource.find(id);
	if(iter!=m_LightSource.end()) {
		LightSource* pLS = iter->second;
		if(pLS != NULL)
		{ 
			pLS->bAttenuation = true;
			pLS->attenuationTime = GetGlobalTimeMS();
			pLS->deadTime = pLS->attenuationTime + lastTime;
			return true;
		}
	}
	return false;
}

void ZStencilLight::Update()
{
	for( map<int, LightSource*>::iterator iter = m_LightSource.begin(); iter != m_LightSource.end(); )
	{
		LightSource* pLS = iter->second;
		if(pLS->bAttenuation)
		{
			if(pLS->deadTime <= GetGlobalTimeMS())
			{
				DMLog("light %d deleted\n",iter->first);
				SAFE_DELETE(pLS);
				iter = m_LightSource.erase(iter);
				continue;
			}
		}
		++iter;
	}
}