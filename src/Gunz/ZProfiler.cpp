#include "stdafx.h"
#include "ZProfiler.h"


ZProfiler::ZProfiler(void) : m_nRingHead(0)
{
	m_dwLastTime = GetGlobalTimeMS();
	for(int i=0;i<FRAME_RING_BUFFER_SIZE;i++)
	{
		m_dwRingBuffer[i].dwElapsed = 0;
		m_dwRingBuffer[i].dwTime = m_dwLastTime;
	}
}

ZProfiler::~ZProfiler(void)
{
}

void ZProfiler::Update()
{
	DWORD dwCurrent = GetGlobalTimeMS();
	DWORD dwElapsed = dwCurrent - m_dwLastTime;

	m_dwRingBuffer[m_nRingHead].dwTime = dwCurrent;
	m_dwRingBuffer[m_nRingHead].dwElapsed = dwElapsed;
	m_nRingHead = (m_nRingHead +1) % FRAME_RING_BUFFER_SIZE;

	m_dwLastTime = dwCurrent;
}

void ZProfiler::Render()
{
	static v4 v[FRAME_RING_BUFFER_SIZE];
	int nRingIndex = m_nRingHead;
	for(int i=0;i<FRAME_RING_BUFFER_SIZE;i++)
	{
		v[i].x = i;
		v[i].y = RGetScreenHeight()-m_dwRingBuffer[nRingIndex].dwElapsed;
		v[i].z = 0;
		v[i].w = 1;
		nRingIndex = (nRingIndex +1) % FRAME_RING_BUFFER_SIZE;
	}

	RGetDevice()->SetFVF( RGFVF_XYZRHW );
	RGetDevice()->SetRenderState(RGRS_ZENABLE, FALSE );
	RGetDevice()->SetRenderState(RGRS_CULLMODE, RGCULL_NONE);
	RGetDevice()->SetTextureStageState( 0, RGTSS_COLORARG1, RGTA_TFACTOR);
	RGetDevice()->SetTextureStageState( 0, RGTSS_COLOROP,   RGTOP_SELECTARG1 );
	RGetDevice()->SetTextureStageState( 0, RGTSS_ALPHAARG1, RGTA_TFACTOR);
	RGetDevice()->SetTextureStageState( 0, RGTSS_ALPHAOP,   RGTOP_SELECTARG1 );
	RGetDevice()->SetTextureStageState( 1, RGTSS_COLOROP,   RGTOP_DISABLE );
	RGetDevice()->SetTextureStageState( 1, RGTSS_ALPHAOP,   RGTOP_DISABLE );
	RGetDevice()->SetRenderState(RGRS_TEXTUREFACTOR ,   0xff00ffff);
	RGetDevice()->DrawPrimitiveUP(RGPT_LINESTRIP,FRAME_RING_BUFFER_SIZE-1,&v,sizeof(v4));
}