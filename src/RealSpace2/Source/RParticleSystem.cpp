#include "stdafx.h"
#include "RParticleSystem.h"
#include "RealSpace2.h"
#include "MDebug.h"

_USING_NAMESPACE_REALSPACE2
_NAMESPACE_REALSPACE2_BEGIN

const u32 POINTVERTEX::FVF = RGFVF_XYZ | RGFVF_DIFFUSE;

RGVertexBuffer* RParticleSystem::m_pVB=NULL;
DWORD RParticleSystem::m_dwBase=DISCARD_COUNT;

bool RParticle::Update(float fTimeElapsed)
{
	velocity+=accel*fTimeElapsed;
	position+=velocity*fTimeElapsed;
	ftime+=fTimeElapsed;

	return true;
}

RParticles::RParticles()
{
	m_Texture = 0;
}

RParticles::~RParticles()
{
	Destroy();
}

bool RParticles::Create(const char *szTextureName,float fSize)
{
	m_Texture = RCreateBaseTexture( szTextureName );
	m_fSize=fSize;

	if( m_Texture == 0 )
	{
		return false;
	}
	return true;
}

void RParticles::Destroy()
{
	RDestroyBaseTexture(m_Texture);
	Clear();
}

void RParticles::Clear()
{
    while(size())
	{
		delete *begin();
		erase(begin());
    }
}


inline DWORD FtoDW( FLOAT f ) { return *((DWORD*)&f); }

#define LIFETIME	500.f
bool RParticles::Draw()
{
 	if(size()==0)
		return true;

	RGDevice* pd3dDevice=RGetDevice();

	HRESULT hr;

	pd3dDevice->SetRenderState( RGRS_POINTSIZE,     FtoDW(m_fSize) );

	pd3dDevice->SetTexture(0,m_Texture->GetTexture());

	POINTVERTEX* pVertices;
	DWORD        dwNumParticlesToRender = 0;

	RParticleSystem::m_dwBase += FLUSH_COUNT;

	if(RParticleSystem::m_dwBase >= DISCARD_COUNT)
		RParticleSystem::m_dwBase = 0;

	if( FAILED( RParticleSystem::m_pVB->Lock( RParticleSystem::m_dwBase * sizeof(POINTVERTEX), FLUSH_COUNT * sizeof(POINTVERTEX),
		(VOID**) &pVertices, RParticleSystem::m_dwBase ? RGLOCK_NOOVERWRITE : RGLOCK_DISCARD ) ) )
	{
		return false;
	}


	pd3dDevice->SetTextureStageState( 0, RGTSS_COLOROP, RGTOP_MODULATE );
	pd3dDevice->SetTextureStageState( 0, RGTSS_COLORARG1, RGTA_TEXTURE );
	pd3dDevice->SetTextureStageState( 0, RGTSS_COLORARG2, RGTA_DIFFUSE );
	pd3dDevice->SetTextureStageState( 0, RGTSS_ALPHAOP, RGTOP_SELECTARG1 );
	pd3dDevice->SetTextureStageState( 0, RGTSS_ALPHAARG1, RGTA_DIFFUSE );
//*/

	for(iterator i=begin();i!=end();i++)
	{
		RParticle*   pParticle=*i;
		rvector vPos(pParticle->position);

		rvector vVel(pParticle->velocity);
		FLOAT       fLength = Magnitude(vVel);
		UINT        dwSteps;

		dwSteps = 1;

		// Render each particle a bunch of times to get a blurring effect
		for( DWORD j = 0; j < dwSteps; j++ )
		{
			pVertices->v     = vPos;
            if(!isInViewFrustum(vPos,m_fSize,RGetViewFrustum())) continue;	// viewfrustum culling

			color_r32 czero{ 0, 0, 0, 0 };
			color_r32 cone{ 1, 1, 1, 1 };

			color_r32 color = Lerp(cone, czero, pParticle->ftime / LIFETIME);

			pVertices->color = static_cast<u32>(color);
			pVertices++;

			if( ++dwNumParticlesToRender == FLUSH_COUNT)
			{
				RParticleSystem::m_pVB->Unlock();

				if(FAILED( hr = pd3dDevice->DrawPrimitive( RGPT_POINTLIST, RParticleSystem::m_dwBase, dwNumParticlesToRender)))
					return false;

				RParticleSystem::m_dwBase += FLUSH_COUNT;

				if(RParticleSystem::m_dwBase >= DISCARD_COUNT)
					RParticleSystem::m_dwBase = 0;

				if( FAILED( hr = RParticleSystem::m_pVB->Lock( RParticleSystem::m_dwBase * sizeof(POINTVERTEX), FLUSH_COUNT * sizeof(POINTVERTEX),
					(VOID**) &pVertices, RParticleSystem::m_dwBase ? RGLOCK_NOOVERWRITE : RGLOCK_DISCARD ) ) )
				{
					return false;
				}

				dwNumParticlesToRender = 0;
			}
			vPos += vVel;
		}
	}

	// Unlock the vertex buffer
	RParticleSystem::m_pVB->Unlock();

	// Render any remaining particles
	if( dwNumParticlesToRender )
	{
		if(FAILED(hr = pd3dDevice->DrawPrimitive( RGPT_POINTLIST, RParticleSystem::m_dwBase, dwNumParticlesToRender )))
			return false;
	}

	return true;
}

bool RParticles::Update(float fTime)
{
	for(iterator i=begin();i!=end();)
	{
		RParticle *pp=*i;
		if ( (pp->ftime > LIFETIME ) || (pp->Update(fTime) == false) )
		{
			delete pp;
			iterator j=i;
			i++;
			erase(j);
		}
		else
		{
            i++;
		}
	}
	return true;
}

RParticleSystem::RParticleSystem()
{
}

RParticleSystem::~RParticleSystem()
{
	Destroy();
}

void RParticleSystem::Destroy()
{
	while(size())
	{
		delete *begin();
		erase(begin());
	}

	Invalidate();
}

bool RParticleSystem::Restore()
{
	RGDevice* pd3dDevice=RGetDevice();

	HRESULT hr;
	if(FAILED(hr = pd3dDevice->CreateVertexBuffer( DISCARD_COUNT * 
		sizeof(POINTVERTEX), RGUSAGE_DYNAMIC | RGUSAGE_WRITEONLY | RGUSAGE_POINTS, 
		POINTVERTEX::FVF, RGPOOL_DEFAULT, &RParticleSystem::m_pVB ,NULL)))
	{
		return false;
	}

	RParticleSystem::m_dwBase=0;
	return true;
}

bool RParticleSystem::Invalidate()
{
	SAFE_RELEASE( RParticleSystem::m_pVB );
	return true;
}

void RParticleSystem::BeginState()
{
	RGDevice* pd3dDevice=RGetDevice();

	// Set the render states for using point sprites
	pd3dDevice->SetRenderState( RGRS_POINTSPRITEENABLE, TRUE );
	pd3dDevice->SetRenderState( RGRS_POINTSCALEENABLE,  TRUE );
	pd3dDevice->SetRenderState( RGRS_POINTSIZE_MIN, FtoDW(0.00f) );
	pd3dDevice->SetRenderState( RGRS_POINTSCALE_A,  FtoDW(0.00f) );
	pd3dDevice->SetRenderState( RGRS_POINTSCALE_B,  FtoDW(0.00f) );
	pd3dDevice->SetRenderState( RGRS_POINTSCALE_C,  FtoDW(1.00f) );

	pd3dDevice->SetRenderState( RGRS_ALPHABLENDENABLE, TRUE );
	pd3dDevice->SetRenderState( RGRS_SRCBLEND,  RGBLEND_ONE );
	pd3dDevice->SetRenderState( RGRS_DESTBLEND, RGBLEND_ONE );
	pd3dDevice->SetRenderState( RGRS_LIGHTING,  FALSE );
	pd3dDevice->SetRenderState( RGRS_CULLMODE,  RGCULL_NONE );
	pd3dDevice->SetRenderState( RGRS_SHADEMODE, RGSHADE_FLAT );

	pd3dDevice->SetRenderState( RGRS_ZWRITEENABLE, FALSE);


	// Set up the vertex buffer to be rendered
	pd3dDevice->SetStreamSource( 0, RParticleSystem::m_pVB, 0, sizeof(POINTVERTEX) );
	pd3dDevice->SetFVF( POINTVERTEX::FVF );

	rmatrix World;
	GetIdentityMatrix(World);
	RSetTransform(RGTS_WORLD, World);
}

void RParticleSystem::EndState()
{
	RGDevice* pd3dDevice=RGetDevice();
	// Reset render states
	pd3dDevice->SetRenderState( RGRS_POINTSPRITEENABLE, FALSE );
	pd3dDevice->SetRenderState( RGRS_POINTSCALEENABLE,  FALSE );
	pd3dDevice->SetRenderState( RGRS_ZWRITEENABLE, TRUE);
	pd3dDevice->SetRenderState( RGRS_SHADEMODE, RGSHADE_GOURAUD );

	pd3dDevice->SetStreamSource( 0, NULL , 0, 0 );	
}

bool RParticleSystem::Draw()
{
	BeginState();
	for(iterator i=begin();i!=end();i++)
	{
		RParticles *pParticles=*i;
		pParticles->Draw();
	}
	EndState();
	return true;
}

bool RParticleSystem::Update(float fTime)
{
	for(iterator i=begin();i!=end();i++)
	{
		RParticles *pParticles=*i;
		pParticles->Update(fTime);
	}

	return true;
}

RParticles *RParticleSystem::AddParticles(const char *szTextureName,float fSize)
{
	RParticles *pp=new RParticles;
	if( !(pp->Create(szTextureName,fSize)) )
	{
		return NULL ;
	}
	push_back(pp);
	
	return pp;
}

_NAMESPACE_REALSPACE2_END