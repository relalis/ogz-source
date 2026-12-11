#include "stdafx.h"
#include <stdio.h>
#include <math.h>
#include <tchar.h>

#include "MXml.h"

#include "RealSpace2.h"
#include "RMesh.h"
#include "RMeshMgr.h"

#include "MDebug.h"

#include "RAnimationMgr.h"
#include "RVisualMeshMgr.h"

#include "MZFileSystem.h"
#include "FileInfo.h"

#include "RShaderMgr.h"

#ifndef _PUBLISH

#define __BP(i,n)	MBeginProfile(i,n);
#define __EP(i)		MEndProfile(i);

#else

#define __BP(i,n) ;
#define __EP(i) ;

#endif

_NAMESPACE_REALSPACE2_BEGIN

void RMesh::SetMtrlUvAni_ON()
{
	if( m_pVisualMesh && m_pVisualMesh->m_bUVAni) {

		rmatrix mat;
		GetIdentityMatrix(mat);

		float add_t = GetGlobalTimeMS() / 1000.f;

		mat._31 = add_t * m_pVisualMesh->m_fUAniValue;
		mat._32 = add_t * m_pVisualMesh->m_fVAniValue;

		RGetDevice()->SetTransform( RGTS_TEXTURE0, static_cast<const RGMatrix*>(mat));
		RGetDevice()->SetTextureStageState( 0, RGTSS_TEXTURETRANSFORMFLAGS, RGTTFF_COUNT2 ); 
		RGetDevice()->SetTextureStageState( 0, RGTSS_TEXCOORDINDEX, 0 );
	}
}

void RMesh::SetMtrlUvAni_OFF()
{
	if( m_pVisualMesh && m_pVisualMesh->m_bUVAni) {//off

		RGetDevice()->SetTextureStageState( 0, RGTSS_TEXTURETRANSFORMFLAGS, RGTTFF_DISABLE );

	}
}


void RMesh::SetShaderDiffuseMap_OFF()
{
	RGetDevice()->SetRenderState(RGRS_ALPHABLENDENABLE, FALSE);
}

void RMesh::SetShaderAlphaMap_OFF()
{
	RGetDevice()->SetRenderState( RGRS_ALPHABLENDENABLE, FALSE );
	RGetDevice()->SetRenderState( RGRS_ALPHATESTENABLE,  FALSE );

	RGetDevice()->SetTextureStageState( 0, RGTSS_COLOROP, RGTOP_MODULATE );
	RGetDevice()->SetTextureStageState( 0, RGTSS_ALPHAOP, RGTOP_MODULATE );
	RGetDevice()->SetTextureStageState( 0, RGTSS_COLORARG1, RGTA_TEXTURE );
	RGetDevice()->SetTextureStageState( 0, RGTSS_COLORARG2, RGTA_DIFFUSE );

	RGetDevice()->SetTextureStageState( 1, RGTSS_COLOROP, RGTOP_DISABLE );
	RGetDevice()->SetTextureStageState( 1, RGTSS_ALPHAOP, RGTOP_DISABLE );

	RGetDevice()->SetRenderState( RGRS_TEXTUREFACTOR, RGCOLOR_COLORVALUE(1.f,1.f,1.f,1.f));
}

void RMesh::SetShaderAdditiveMap_OFF()
{
	RGDevice* dev = RGetDevice();

	dev->SetRenderState( RGRS_ALPHABLENDENABLE, FALSE );
	dev->SetRenderState( RGRS_ALPHATESTENABLE,  FALSE );
	dev->SetRenderState( RGRS_DESTBLEND, RGBLEND_INVSRCALPHA );
	dev->SetRenderState( RGRS_ZWRITEENABLE, TRUE);

	if(RGetFog())
		dev->SetRenderState( RGRS_FOGENABLE, TRUE );
}

void RMesh::SetShaderNormalMap_OFF()
{

}

void RMesh::SetShaderAlphaTestMap_OFF()
{
	RGDevice* dev = RGetDevice();
	dev->SetRenderState( RGRS_ALPHATESTENABLE, FALSE );
}

void RMesh::SetShaderDiffuseMap(RMtrl* pMtrl,DWORD color)
{
	RGDevice* dev = RGetDevice();

	dev->SetRenderState( RGRS_ALPHATESTENABLE, FALSE );

	dev->SetRenderState( RGRS_ALPHABLENDENABLE,   FALSE );
	dev->SetRenderState( RGRS_SRCBLEND,  RGBLEND_SRCALPHA );
	dev->SetRenderState( RGRS_DESTBLEND, RGBLEND_INVSRCALPHA );

	if(color == 0x0000ff00) {

		dev->SetTextureStageState( 0, RGTSS_COLORARG1, RGTA_TEXTURE );
		dev->SetTextureStageState( 0, RGTSS_COLORARG2, RGTA_DIFFUSE );
		dev->SetTextureStageState( 0, RGTSS_ALPHAOP,   RGTOP_SELECTARG1 );
		dev->SetTextureStageState( 0, RGTSS_ALPHAARG1, RGTA_TEXTURE );

		if( m_LitVertexModel || GetToolMesh()) 
			dev->SetTextureStageState( 0, RGTSS_COLOROP,   RGTOP_MODULATE );
		else {
			dev->SetTextureStageState( 0, RGTSS_COLOROP,   RGTOP_MODULATE2X );
		}
	}
	else {

		dev->SetRenderState( RGRS_TEXTUREFACTOR, color);

		dev->SetTextureStageState( 0, RGTSS_COLOROP,   RGTOP_BLENDTEXTUREALPHA );
		dev->SetTextureStageState( 0, RGTSS_COLORARG1, RGTA_TEXTURE );
		dev->SetTextureStageState( 0, RGTSS_COLORARG2, RGTA_TFACTOR );
		dev->SetTextureStageState( 0, RGTSS_ALPHAOP,   RGTOP_SELECTARG1 );
		dev->SetTextureStageState( 0, RGTSS_ALPHAARG1, RGTA_TEXTURE );

		dev->SetTextureStageState( 1, RGTSS_COLORARG1, RGTA_DIFFUSE );
		dev->SetTextureStageState( 1, RGTSS_COLORARG2, RGTA_CURRENT );
		dev->SetTextureStageState( 1, RGTSS_ALPHAOP,   RGTOP_DISABLE );

		if( m_LitVertexModel || GetToolMesh()) 
			dev->SetTextureStageState( 1, RGTSS_COLOROP,   RGTOP_MODULATE );
		else {
			dev->SetTextureStageState( 1, RGTSS_COLOROP,   RGTOP_MODULATE2X );
		}
	}
}

void RMesh::SetShaderAlphaTestMap(int value,float fVis)
{
	RGDevice* dev = RGetDevice();

	BYTE _ref = (BYTE)value;

	if(fVis == 1.f) {
		dev->SetRenderState( RGRS_ALPHABLENDENABLE, FALSE );
	}
	else {

		dev->SetRenderState( RGRS_ALPHABLENDENABLE, TRUE );
		dev->SetRenderState( RGRS_SRCBLEND,  RGBLEND_SRCALPHA );
		dev->SetRenderState( RGRS_DESTBLEND, RGBLEND_INVSRCALPHA );
	}

	dev->SetRenderState( RGRS_ALPHATESTENABLE, TRUE );
	dev->SetRenderState( RGRS_ALPHAREF, _ref );

	dev->SetRenderState( RGRS_ALPHAFUNC, RGCMP_GREATEREQUAL );

	if(m_isNPCMesh || m_isCharacterMesh && !GetToolMesh())
		dev->SetTextureStageState( 0, RGTSS_COLOROP,   RGTOP_MODULATE2X );
	else
		dev->SetTextureStageState( 0, RGTSS_COLOROP,   RGTOP_MODULATE );

	dev->SetTextureStageState( 0, RGTSS_ALPHAOP,   RGTOP_MODULATE );
}

void RMesh::SetShaderAlphaMap()
{
	RGDevice* dev = RGetDevice();

	dev->SetRenderState( RGRS_ALPHABLENDENABLE, TRUE );
	dev->SetRenderState( RGRS_SRCBLEND,  RGBLEND_SRCALPHA );
	dev->SetRenderState( RGRS_DESTBLEND, RGBLEND_INVSRCALPHA );

	dev->SetRenderState( RGRS_ALPHATESTENABLE, TRUE );
	dev->SetRenderState( RGRS_ALPHAREF, 0x04 );
	dev->SetRenderState( RGRS_ALPHAFUNC, RGCMP_GREATEREQUAL );

	if(m_isNPCMesh || m_isCharacterMesh && !GetToolMesh())
		dev->SetTextureStageState( 0, RGTSS_COLOROP,   RGTOP_MODULATE2X );
	else
		dev->SetTextureStageState( 0, RGTSS_COLOROP,   RGTOP_MODULATE );

	dev->SetTextureStageState( 0, RGTSS_ALPHAOP,   RGTOP_MODULATE );
}

void RMesh::SetShaderAdditiveMap()
{
	RGDevice* dev = RGetDevice();

	dev->SetRenderState( RGRS_ALPHABLENDENABLE, TRUE);
	dev->SetRenderState( RGRS_SRCBLEND,  RGBLEND_SRCALPHA);
	dev->SetRenderState( RGRS_DESTBLEND, RGBLEND_ONE);
	dev->SetRenderState( RGRS_ZWRITEENABLE, FALSE);

	dev->SetRenderState( RGRS_ALPHATESTENABLE,  TRUE );
	dev->SetRenderState( RGRS_ALPHAREF,         0x04 );
	dev->SetRenderState( RGRS_ALPHAFUNC,  RGCMP_GREATEREQUAL );

	if(RGetFog())
		dev->SetRenderState( RGRS_FOGENABLE, FALSE );

	dev->SetTextureStageState( 0, RGTSS_COLOROP,   RGTOP_SELECTARG1 );
	dev->SetTextureStageState( 0, RGTSS_ALPHAOP,   RGTOP_SELECTARG2 );
		
}

void RMesh::SetShaderNormalMap()
{
	RGDevice* dev = RGetDevice();

	dev->SetRenderState( RGRS_ALPHABLENDENABLE, FALSE);

	if(m_isNPCMesh || m_isCharacterMesh && !GetToolMesh())
		dev->SetTextureStageState( 0, RGTSS_COLOROP,   RGTOP_MODULATE2X );
	else
		dev->SetTextureStageState( 0, RGTSS_COLOROP,   RGTOP_MODULATE );

	dev->SetTextureStageState( 0, RGTSS_ALPHAOP,   RGTOP_MODULATE );
}

int RMesh::GetCharacterMtrlMode(RMtrl* pMtrl,float vis_alpha)
{
	if(pMtrl) {

		vis_alpha = min(vis_alpha,m_fVis);

		if( pMtrl->m_bDiffuseMap ) {
			return -1;
		} else if( pMtrl->m_bAlphaMap || vis_alpha != 1.f) {
			return eRRenderNode_Alpha;
		} else if( pMtrl->m_bAdditive ) {
			return eRRenderNode_Add;
		} else {
			return -1;
		}
	}
	return -1;
}

void RMesh::SetCharacterMtrl_ON(RMtrl* pMtrl,RMeshNode* pMNode,float vis_alpha,DWORD color)
{
	RGDevice* dev = RGetDevice();

	RGColorValue _color;

	_color.r = 0.6f;
	_color.g = 0.6f;
	_color.b = 0.6f;
	_color.a = 1;

	if( m_pVisualMesh && !pMNode->m_bNpcWeaponMeshNode ) { 
		_color = m_pVisualMesh->m_NPCBlendColor; 
	}

	pMNode->SetMtrl(pMtrl,min(GetMeshNodeVis(pMNode),m_fVis) ,m_isNPCMesh ,_color);

	dev->SetRenderState(RGRS_CULLMODE, RGCULL_CCW );
	dev->SetRenderState( RGRS_ALPHABLENDENABLE, FALSE);

	if(pMtrl) {

		if(pMtrl->m_bAlphaTestMap && m_is_map_object)
			m_LitVertexModel = true;

		vis_alpha = min(vis_alpha,m_fVis);

		dev->SetTextureStageState( 0, RGTSS_COLORARG1, RGTA_TEXTURE );
		dev->SetTextureStageState( 0, RGTSS_ALPHAARG1, RGTA_TEXTURE );

		if(m_LitVertexModel) {
			DWORD _c  = RGCOLOR_COLORVALUE(1.f,1.f,1.f,vis_alpha);
			dev->SetRenderState( RGRS_TEXTUREFACTOR, _c);
			dev->SetTextureStageState( 0, RGTSS_COLORARG2, RGTA_DIFFUSE );
			dev->SetTextureStageState( 0, RGTSS_ALPHAARG2, RGTA_TFACTOR );
		}
		else {
			dev->SetTextureStageState( 0, RGTSS_COLORARG2, RGTA_DIFFUSE );
			dev->SetTextureStageState( 0, RGTSS_ALPHAARG2, RGTA_DIFFUSE );
		}

		if( m_LitVertexModel || GetToolMesh() )
			dev->SetTextureStageState( 0, RGTSS_COLOROP,   RGTOP_MODULATE);
		else
			dev->SetTextureStageState( 0, RGTSS_COLOROP,   RGTOP_MODULATE2X );

		dev->SetTextureStageState( 0, RGTSS_ALPHAOP,   RGTOP_MODULATE);

		if(pMtrl->m_bTwoSided) {
			dev->SetRenderState(RGRS_CULLMODE, RGCULL_NONE);
		}
		
		if( pMtrl->m_bDiffuseMap ) {
			SetShaderDiffuseMap(pMtrl,color);
		}

		if( pMtrl->m_bAlphaMap || vis_alpha != 1.f) {
			if(!pMtrl->m_bAlphaTestMap)
				SetShaderAlphaMap();
		}

		if( pMtrl->m_bAdditive ) {
			SetShaderAdditiveMap();
		}

		if( pMtrl->m_bAlphaTestMap ) {
			SetShaderAlphaTestMap( pMtrl->m_nAlphaTestValue ,vis_alpha );
		}
	}

	if( GetTextureRenderOnOff() && pMtrl )
		dev->SetTexture( 0, pMtrl->GetTexture());
	else
		dev->SetTexture( 0, NULL);

	if( m_nSpRenderMode==1 )
	{
		dev->SetTexture( 0, NULL);
		dev->SetRenderState(RGRS_SRCBLEND, RGBLEND_ZERO); 
		dev->SetRenderState(RGRS_DESTBLEND, RGBLEND_ONE);
		dev->SetRenderState(RGRS_ZFUNC, RGCMP_LESSEQUAL);
	}
	else if( m_nSpRenderMode==2 )
	{
		dev->SetRenderState(RGRS_ZFUNC, RGCMP_EQUAL); 
	}

	SkyBoxMtrlOn();
}

void RMesh::SetCharacterMtrl_OFF(RMtrl* pMtrl,float vis_alpha)
{
	RGDevice* dev = RGetDevice();

	SkyBoxMtrlOff();

	if(pMtrl) {

		vis_alpha = min(vis_alpha,m_fVis);

		if( pMtrl->m_bAdditive ) {
			SetShaderAdditiveMap_OFF();
		}

		if(pMtrl->m_bTwoSided) {
			dev->SetRenderState(RGRS_CULLMODE, RGCULL_CCW);
		}

		if( pMtrl->m_bAlphaTestMap ) {
			SetShaderAlphaTestMap_OFF();
		}
	}

	if( m_nSpRenderMode==1 )
	{
		dev->SetRenderState(RGRS_SRCBLEND, RGBLEND_SRCALPHA); 
		dev->SetRenderState(RGRS_DESTBLEND, RGBLEND_INVSRCALPHA); 
	}
	else if( m_nSpRenderMode==2 )
	{
		dev->SetRenderState(RGRS_ZFUNC, RGCMP_LESSEQUAL);
	}

	dev->SetRenderState( RGRS_ALPHABLENDENABLE, FALSE);
	dev->SetRenderState( RGRS_ALPHATESTENABLE , FALSE);

	dev->SetTextureStageState( 0, RGTSS_COLORARG1, RGTA_TEXTURE );
	dev->SetTextureStageState( 0, RGTSS_ALPHAARG1, RGTA_TEXTURE );
	dev->SetTextureStageState( 0, RGTSS_COLORARG2, RGTA_DIFFUSE );
	dev->SetTextureStageState( 0, RGTSS_ALPHAARG2, RGTA_DIFFUSE );
	dev->SetRenderState( RGRS_TEXTUREFACTOR, 0xffffffff);

}

rmatrix tmpWrd,tmpView;

void RMesh::SkyBoxMtrlOn()
{
	if( mbSkyBox ) 
	{
		RGDevice* dev = RGetDevice();

		dev->SetRenderState( RGRS_LIGHTING, FALSE	 );
		RSetWBuffer( FALSE );
		dev->SetRenderState( RGRS_ZWRITEENABLE, FALSE );

		dev->SetSamplerState( 0, RGSAMP_MINFILTER, RGTEXF_LINEAR );
		dev->SetSamplerState( 0, RGSAMP_MAGFILTER, RGTEXF_LINEAR );

		dev->SetTextureStageState( 0, RGTSS_COLOROP,   RGTOP_SELECTARG1 );
		dev->SetTextureStageState( 0, RGTSS_COLORARG1, RGTA_TEXTURE );
	}
}

void RMesh::SkyBoxMtrlOff()
{
	if( mbSkyBox )
	{
		RGDevice* dev = RGetDevice();

		RSetWBuffer( TRUE );
		dev->SetRenderState( RGRS_ZWRITEENABLE, TRUE );
	}
}

_NAMESPACE_REALSPACE2_END

#undef __BP
#undef __EP
