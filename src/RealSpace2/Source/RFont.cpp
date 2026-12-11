#include "stdafx.h"
#include "RFont.h"
#include <tchar.h>
#include "MDebug.h"
#include "MProfiler.h"
#include "VertexTypes.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_GLYPH_H
#include FT_OUTLINE_H
#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

_NAMESPACE_REALSPACE2_BEGIN

constexpr auto RFONT_TEXTURE_SIZE = 512;
constexpr auto RFONT_CELL_SIZE = 32;

// ---------------------------------------------------------------------------
// FreeType font backend (replaces the GDI/GDI+ text rendering of the Windows build).
// ---------------------------------------------------------------------------

struct RFontHandle
{
	std::vector<FT_Face> Faces;	// primary face first, then fallbacks for missing glyphs
	int PixelHeight = 0;
	bool Bold = false;
	bool Italic = false;
};

static FT_Library g_FTLibrary;

static bool FileExists(const std::string& Path)
{
	FILE* f = fopen(Path.c_str(), "rb");
	if (!f) return false;
	fclose(f);
	return true;
}

static std::string Lower(std::string s)
{
	for (auto& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
	return s;
}

static std::vector<std::string> FontSearchDirs()
{
	std::vector<std::string> Dirs;
	if (auto* Env = getenv("GUNZ_FONT_DIR"))
		Dirs.push_back(Env);
	Dirs.push_back("Font");
	Dirs.push_back("font");
	Dirs.push_back(".");
	Dirs.push_back("/System/Library/Fonts");
	Dirs.push_back("/System/Library/Fonts/Supplemental");
	Dirs.push_back("/Library/Fonts");
	if (auto* Home = getenv("HOME"))
		Dirs.push_back(std::string(Home) + "/Library/Fonts");
	Dirs.push_back("/usr/share/fonts/truetype/dejavu");
	Dirs.push_back("/usr/share/fonts/truetype/liberation");
	Dirs.push_back("/usr/share/fonts/truetype/noto");
	Dirs.push_back("/usr/share/fonts/opentype/noto");
	return Dirs;
}

// Looks for a font file by family name, then falls back to a sensible default.
static std::string FindFontFile(const char* FamilyName, bool Bold)
{
	const auto Dirs = FontSearchDirs();
	std::vector<std::string> Names;

	auto AddFamily = [&](const std::string& Family) {
		for (auto* Ext : { ".ttf", ".otf", ".ttc" })
		{
			if (Bold) Names.push_back(Family + "bd" + Ext), Names.push_back(Family + " Bold" + Ext);
			Names.push_back(Family + Ext);
		}
	};

	if (FamilyName && *FamilyName)
	{
		std::string F = FamilyName;
		AddFamily(F);
		AddFamily(Lower(F));
	}
	// Defaults (stand-ins for the Windows fonts the original game relies on).
	for (auto* F : { "GunzFont", "Arial", "Helvetica", "HelveticaNeue", "DejaVuSans", "LiberationSans-Regular", "NotoSans-Regular" })
		AddFamily(F);

	for (auto& Dir : Dirs)
		for (auto& Name : Names)
		{
			auto Path = Dir + "/" + Name;
			if (FileExists(Path)) return Path;
		}
	return {};
}

// Fonts consulted when the primary one lacks a glyph (CJK etc.).
static std::vector<std::string> FindFallbackFiles()
{
	std::vector<std::string> Out;
	const auto Dirs = FontSearchDirs();
	for (auto* Name : { "AppleGothic.ttf", "Arial Unicode.ttf", "AppleSDGothicNeo.ttc", "PingFang.ttc", "NotoSansCJK-Regular.ttc",
		"NotoSansCJKkr-Regular.otf", "DejaVuSans.ttf", "NotoSans-Regular.ttf" })
		for (auto& Dir : Dirs)
		{
			auto Path = Dir + "/" + Name;
			if (FileExists(Path)) { Out.push_back(Path); break; }
		}
	return Out;
}

static RFontHandle* CreateFontHandle(const char* FamilyName, int PixelHeight, bool Bold, bool Italic)
{
	if (!g_FTLibrary && FT_Init_FreeType(&g_FTLibrary) != 0)
	{
		mlog("FreeType initialisation failed\n");
		return nullptr;
	}

	auto Primary = FindFontFile(FamilyName, Bold);
	if (Primary.empty())
	{
		mlog("Could not find a font file for \"%s\" (set GUNZ_FONT_DIR to a directory containing a TrueType font)\n",
			FamilyName ? FamilyName : "");
		return nullptr;
	}

	auto* Handle = new RFontHandle;
	Handle->PixelHeight = PixelHeight;
	Handle->Bold = Bold;
	Handle->Italic = Italic;

	auto AddFace = [&](const std::string& Path) {
		FT_Face Face;
		if (FT_New_Face(g_FTLibrary, Path.c_str(), 0, &Face) != 0)
			return;
		if (FT_Set_Pixel_Sizes(Face, 0, PixelHeight) != 0)
		{
			FT_Done_Face(Face);
			return;
		}
		Handle->Faces.push_back(Face);
	};

	AddFace(Primary);
	for (auto& Path : FindFallbackFiles())
		if (Path != Primary)
			AddFace(Path);

	if (Handle->Faces.empty())
	{
		delete Handle;
		return nullptr;
	}
	return Handle;
}

static void DestroyFontHandle(RFontHandle* Handle)
{
	if (!Handle) return;
	for (auto Face : Handle->Faces)
		FT_Done_Face(Face);
	delete Handle;
}

// Loads and renders a glyph into Face->glyph. Returns false if no face has it.
static bool LoadGlyph(RFontHandle* Font, u32 CodePoint, FT_Face* OutFace)
{
	for (auto Face : Font->Faces)
	{
		auto Index = FT_Get_Char_Index(Face, CodePoint);
		if (Index == 0 && Face != Font->Faces.back())
			continue;

		FT_Matrix Shear{ 0x10000, 0x4000, 0, 0x10000 };
		FT_Set_Transform(Face, Font->Italic ? &Shear : nullptr, nullptr);

		if (FT_Load_Glyph(Face, Index, FT_LOAD_DEFAULT | FT_LOAD_TARGET_NORMAL) != 0)
			continue;
		if (Font->Bold && !(Face->style_flags & FT_STYLE_FLAG_BOLD) && Face->glyph->format == FT_GLYPH_FORMAT_OUTLINE)
			FT_Outline_Embolden(&Face->glyph->outline, Font->PixelHeight * 64 / 24);
		if (FT_Render_Glyph(Face->glyph, FT_RENDER_MODE_NORMAL) != 0)
			continue;
		*OutFace = Face;
		return true;
	}
	return false;
}

RFontTexture::RFontTexture() 
{ 
	m_pTexture = NULL;
	m_CellInfo = NULL;
}

RFontTexture::~RFontTexture()
{
	Destroy();
}

bool RFontTexture::Create() 
{
	m_nWidth = RFONT_TEXTURE_SIZE;
	m_nHeight = RFONT_TEXTURE_SIZE;
	HRESULT hr = RGetDevice()->CreateTexture(m_nWidth, m_nHeight, 1, 0, RGFMT_A8R8G8B8, RGPOOL_MANAGED, &m_pTexture,NULL);
	if(hr!=RG_OK) return false;

	m_nX = m_nWidth / RFONT_CELL_SIZE;
	m_nY = m_nHeight / RFONT_CELL_SIZE;

	m_nCell = m_nX * m_nY;
	m_CellInfo = new RFONTTEXTURECELLINFO[m_nCell];
	m_PriorityQueue.clear();
	for(int i=0;i<m_nCell;i++) {
		m_CellInfo[i].nID = 0;
		m_CellInfo[i].nIndex = i;
		m_PriorityQueue.push_back(&m_CellInfo[i]);
	}

	m_LastUsedID = 0;

	m_pBitmapBits.assign(RFONT_CELL_SIZE * RFONT_CELL_SIZE, 0);

	return true;
}

void RFontTexture::Destroy() {
	SAFE_RELEASE(m_pTexture);
	SAFE_DELETE_ARRAY(m_CellInfo);
}

void BlitRect(BYTE* pDest, int x1,int y1,int x2,int y2,int w, int h, u32* pBitmapBits, int Pitch)
{
	if(pDest==NULL) return;

	u32* pDestTemp = NULL;

	int by=0;
	int bx=0;

	for(int y=y1; y<y2; y++) {
		pDestTemp = (u32*)(pDest+(y*Pitch));
		bx = 0;
		for(int x=x1; x<x2; x++) {

			u32 dwPixel = pBitmapBits[(w * by) + (bx)];
			if (!(dwPixel & 0xff000000) && (dwPixel & 0x00ffffff))
				dwPixel |= 0xff000000;

			*(pDestTemp+x) = dwPixel;

			bx++;
		}
		by++;
	}
}


bool RFontTexture::UploadTexture(RCHARINFO *pCharInfo,u32* pBitmapBits,int w,int h)
{
	RGLockedRect d3dlr;
	HRESULT hr = m_pTexture->LockRect(0,&d3dlr,NULL,NULL);

	if(hr == RG_OK)
	{
		m_LastUsedID++;

		RFONTTEXTURECELLINFO *pInfo = *(m_PriorityQueue.begin());
		pInfo->nID = m_LastUsedID;
		pInfo->itr = m_PriorityQueue.begin();

		int x = pInfo->nIndex % GetCellCountX();
		int y = pInfo->nIndex / GetCellCountX();

		int _x = x*RFONT_CELL_SIZE;
		int _y = y*RFONT_CELL_SIZE;

		BlitRect((BYTE*)d3dlr.pBits, _x, _y, _x+w, _y+h, RFONT_CELL_SIZE, RFONT_CELL_SIZE, pBitmapBits, d3dlr.Pitch);

		hr = m_pTexture->UnlockRect(0);

		m_PriorityQueue.splice(m_PriorityQueue.end(),m_PriorityQueue,m_PriorityQueue.begin());

		pCharInfo->nFontTextureID = pInfo->nID;
		pCharInfo->nFontTextureIndex = pInfo->nIndex;
		pCharInfo->nWidth = w;

		return true;
	}

	return false;
}

bool RFontTexture::IsNeedUpdate(int nIndex, int nID)
{
	if(nIndex==-1) return true;
	if(m_CellInfo[nIndex].nID == nID) {
		m_PriorityQueue.splice(m_PriorityQueue.end(),m_PriorityQueue,m_CellInfo[nIndex].itr);
		return false;
	}
	return true;
}

static u32 PackARGB(u32 Color, u32 Coverage)
{
	// Color is ARGB; its own alpha scales the coverage.
	u32 A = ((Color >> 24) * Coverage) / 255;
	return (A << 24) | (Color & 0x00FFFFFF);
}

// Source-over of Color (with coverage) onto an ARGB pixel.
static void Over(u32& Dst, u32 Color, u32 Coverage)
{
	u32 SrcA = ((Color >> 24) * Coverage) / 255;
	if (!SrcA) return;
	u32 DstA = Dst >> 24;
	u32 OutA = SrcA + DstA * (255 - SrcA) / 255;
	auto Mix = [&](int Shift) -> u32 {
		u32 S = (Color >> Shift) & 0xFF, D = (Dst >> Shift) & 0xFF;
		return OutA ? (S * SrcA + D * DstA * (255 - SrcA) / 255) / OutA : 0;
	};
	Dst = (OutA << 24) | (Mix(16) << 16) | (Mix(8) << 8) | Mix(0);
}

int RFontTexture::GetCharWidth(RFontHandle* hFont, u32 CodePoint)
{
	FT_Face Face;
	if (!hFont || !LoadGlyph(hFont, CodePoint, &Face))
		return hFont ? hFont->PixelHeight / 2 : 0;
	return static_cast<int>((Face->glyph->advance.x + 32) >> 6);
}

bool RFontTexture::MakeFontBitmap(RFontHandle* hFont, RCHARINFO *pInfo, u32 CodePoint,
	int nOutlineStyle, u32 nColorArg1, u32 nColorArg2)
{
	std::fill(m_pBitmapBits.begin(), m_pBitmapBits.end(), 0u);

	FT_Face Face;
	int nWidth = GetCharWidth(hFont, CodePoint);
	if (hFont && LoadGlyph(hFont, CodePoint, &Face))
	{
		auto& Glyph = *Face->glyph;
		const int Ascent = static_cast<int>(Face->size->metrics.ascender >> 6);
		const int Pad = nOutlineStyle == 1 ? 1 : 0;
		const int OriginX = Glyph.bitmap_left + Pad;
		const int OriginY = Ascent - Glyph.bitmap_top + Pad;

		// Coverage plane of the glyph, sized to the cell.
		std::vector<u8> Cov(RFONT_CELL_SIZE * RFONT_CELL_SIZE, 0);
		for (unsigned row = 0; row < Glyph.bitmap.rows; ++row)
			for (unsigned col = 0; col < Glyph.bitmap.width; ++col)
			{
				int x = OriginX + int(col), y = OriginY + int(row);
				if (x < 0 || y < 0 || x >= RFONT_CELL_SIZE || y >= RFONT_CELL_SIZE) continue;
				u8 v;
				if (Glyph.bitmap.pixel_mode == FT_PIXEL_MODE_MONO)
					v = (Glyph.bitmap.buffer[row * Glyph.bitmap.pitch + (col >> 3)] & (0x80 >> (col & 7))) ? 255 : 0;
				else
					v = Glyph.bitmap.buffer[row * Glyph.bitmap.pitch + col];
				Cov[y * RFONT_CELL_SIZE + x] = v;
			}

		auto Plot = [&](int dx, int dy, u32 Color) {
			for (int y = 0; y < RFONT_CELL_SIZE; ++y)
				for (int x = 0; x < RFONT_CELL_SIZE; ++x)
				{
					int sx = x - dx, sy = y - dy;
					if (sx < 0 || sy < 0 || sx >= RFONT_CELL_SIZE || sy >= RFONT_CELL_SIZE) continue;
					u32 c = Cov[sy * RFONT_CELL_SIZE + sx];
					if (c) Over(m_pBitmapBits[y * RFONT_CELL_SIZE + x], Color, c);
				}
		};

		if (nOutlineStyle == 0)
		{
			Plot(0, 0, 0xFFFFFFFF);
		}
		else if (nOutlineStyle == 1)
		{
			// Outline: dilate the coverage by one pixel and draw it in the outline colour first.
			std::vector<u8> Dil(Cov.size(), 0);
			for (int y = 0; y < RFONT_CELL_SIZE; ++y)
				for (int x = 0; x < RFONT_CELL_SIZE; ++x)
				{
					u8 m = 0;
					for (int oy = -1; oy <= 1; ++oy)
						for (int ox = -1; ox <= 1; ++ox)
						{
							int sx = x + ox, sy = y + oy;
							if (sx < 0 || sy < 0 || sx >= RFONT_CELL_SIZE || sy >= RFONT_CELL_SIZE) continue;
							m = std::max(m, Cov[sy * RFONT_CELL_SIZE + sx]);
						}
					Dil[y * RFONT_CELL_SIZE + x] = m;
				}
			for (size_t i = 0; i < Dil.size(); ++i)
				if (Dil[i]) Over(m_pBitmapBits[i], nColorArg2, Dil[i]);
			Plot(0, 0, nColorArg1);
		}
		else if (nOutlineStyle == 2)
		{
			Plot(1, 1, nColorArg2);
			Plot(0, 0, nColorArg1);
			if (CodePoint >= '0' && CodePoint <= '9')
				nWidth++;
		}
	}

	nWidth = std::min(nWidth, RFONT_CELL_SIZE);
	return UploadTexture(pInfo, m_pBitmapBits.data(), nWidth, RFONT_CELL_SIZE);
}

RFontTexture g_FontTexture;

bool RFontCreate()
{
	return g_FontTexture.Create();
}

void RFontDestroy()
{
	g_FontTexture.Destroy();
	RCHARINFO::Release();
}

constexpr auto RFONT_VERTEXCOUNT = 4;
using FONT2DVERTEX = ScreenSpaceColorTexVertex;
constexpr auto RGFVF_FONT2DVERTEX = ScreenSpaceColorTexFVF;

constexpr auto MAX_FONT_BUFFER = 4000;

static	int				g_nFontCount = 0;
static	FONT2DVERTEX	g_FontVertexBuffer[4 * MAX_FONT_BUFFER];
static	u16				g_FontIndexBuffer[6 * MAX_FONT_BUFFER];

RFont::RFont()
{
}

RFont::~RFont()
{
	Destroy();
}

bool RFont::Create(const TCHAR* szFontName, int nHeight, bool bBold, bool bItalic,
	int nOutlineStyle, int nCacheSize, bool bAntiAlias, u32 nColorArg1, u32 nColorArg2)
{
	m_nOutlineStyle = nOutlineStyle;
	// Point size to pixels at the 96 DPI the Windows build assumed.
	nHeight *= 96;
	nHeight /= 72;

	m_nHeight = nHeight;

	m_ColorArg1 = nColorArg1;
	m_ColorArg2 = nColorArg2;
	m_bAntiAlias = bAntiAlias;

	m_hFont = CreateFontHandle(szFontName, nHeight, bBold, bItalic);
	if (m_hFont == NULL)
		return false;

	m_pFontTexture = &g_FontTexture;
	if (m_pFontTexture->GetTexture() == NULL)
		m_pFontTexture->Create();

	ASSERT(nHeight <= RFONT_CELL_SIZE);

	return true;
}

void RFont::Destroy()
{
	DestroyFontHandle(m_hFont);
	m_hFont = NULL;

	while (m_CharInfoMap.size())
	{
		RCHARINFO* pCharInfo = m_CharInfoMap.begin()->second;
		delete pCharInfo;
		m_CharInfoMap.erase(m_CharInfoMap.begin());
	}
}

bool RFont::m_bInFont = false;

bool RFont::BeginFont()
{
	if(m_bInFont) return true;

	auto pDevice = RGetDevice();

	pDevice->SetRenderState( RGRS_ALPHABLENDENABLE, TRUE);
	pDevice->SetRenderState( RGRS_SRCBLEND,   RGBLEND_SRCALPHA );
	pDevice->SetRenderState( RGRS_DESTBLEND,  RGBLEND_INVSRCALPHA );
	pDevice->SetRenderState( RGRS_ALPHATESTENABLE,  FALSE );
	pDevice->SetRenderState( RGRS_ALPHAREF,         0x08 );
	pDevice->SetRenderState( RGRS_ALPHAFUNC,  RGCMP_GREATEREQUAL );

	constexpr bool bFiltering = true;

	if (bFiltering) {
		pDevice->SetSamplerState( 0, RGSAMP_MINFILTER, RGTEXF_LINEAR );
		pDevice->SetSamplerState( 0, RGSAMP_MAGFILTER, RGTEXF_LINEAR );
	}
	else{
		pDevice->SetSamplerState( 0, RGSAMP_MINFILTER, RGTEXF_POINT );
		pDevice->SetSamplerState( 0, RGSAMP_MAGFILTER, RGTEXF_POINT );
	}

	pDevice->SetRenderState( RGRS_LIGHTING,   FALSE );
	pDevice->SetRenderState( RGRS_SPECULARENABLE,   FALSE );
	pDevice->SetRenderState( RGRS_FILLMODE,   RGFILL_SOLID );
	pDevice->SetRenderState( RGRS_CULLMODE,   RGCULL_NONE );
	pDevice->SetRenderState( RGRS_STENCILENABLE,    FALSE );
	pDevice->SetRenderState( RGRS_CLIPPING,         TRUE );
	pDevice->SetRenderState( RGRS_CLIPPLANEENABLE,  FALSE );
	pDevice->SetRenderState( RGRS_VERTEXBLEND,      FALSE );
	pDevice->SetRenderState( RGRS_INDEXEDVERTEXBLENDENABLE, FALSE );
	pDevice->SetRenderState( RGRS_FOGENABLE,        FALSE );

	pDevice->SetTextureStageState( 0, RGTSS_COLOROP,   RGTOP_MODULATE );
	pDevice->SetTextureStageState( 0, RGTSS_COLORARG1, RGTA_TEXTURE );
	pDevice->SetTextureStageState( 0, RGTSS_COLORARG2, RGTA_DIFFUSE );

	pDevice->SetTextureStageState( 0, RGTSS_ALPHAOP,   RGTOP_MODULATE );
	pDevice->SetTextureStageState( 0, RGTSS_ALPHAARG1, RGTA_TEXTURE );
	pDevice->SetTextureStageState( 0, RGTSS_ALPHAARG2, RGTA_DIFFUSE );

	pDevice->SetSamplerState( 0, RGSAMP_MIPFILTER, RGTEXF_NONE );

	pDevice->SetTextureStageState( 0, RGTSS_TEXCOORDINDEX, 0 );
	pDevice->SetTextureStageState( 0, RGTSS_TEXTURETRANSFORMFLAGS, RGTTFF_DISABLE );
	pDevice->SetTextureStageState( 1, RGTSS_COLOROP,   RGTOP_DISABLE );
	pDevice->SetTextureStageState( 1, RGTSS_ALPHAOP,   RGTOP_DISABLE );

	RGetDevice()->SetFVF(RGFVF_FONT2DVERTEX);
	RGetDevice()->SetTexture(0,g_FontTexture.GetTexture());

	g_nFontCount = 0;

	m_bInFont = true;

	return true;
}

bool RFont::EndFont()
{
	if(!m_bInFont) return true;

	if(g_nFontCount)
	{
		auto hr = RGetDevice()->DrawIndexedPrimitiveUP(RGPT_TRIANGLELIST,0,g_nFontCount*4,g_nFontCount*2,
			g_FontIndexBuffer,RGFMT_INDEX16,g_FontVertexBuffer,sizeof(FONT2DVERTEX));

		ASSERT(hr==RG_OK);

		g_nFontCount = 0;
	}

	
	RGetDevice()->SetSamplerState( 0, RGSAMP_MINFILTER, RGTEXF_LINEAR );
	RGetDevice()->SetSamplerState( 0, RGSAMP_MAGFILTER, RGTEXF_LINEAR );

	m_bInFont = false;
	return true;
}

// Narrow strings are interpreted as UTF-8 (invalid bytes fall back to Latin-1);
// wide strings are UTF-16/UTF-32 depending on the platform's wchar_t.
static u32 NextCodePoint(const char*& p, const char* end)
{
	auto b = [&](int i) { return static_cast<unsigned char>(p[i]); };
	u32 c = b(0);
	int n = 1;
	if (c >= 0xC2 && c < 0xE0) n = 2, c &= 0x1F;
	else if (c >= 0xE0 && c < 0xF0) n = 3, c &= 0x0F;
	else if (c >= 0xF0 && c < 0xF5) n = 4, c &= 0x07;
	if (n > 1)
	{
		if (p + n > end) { n = 1; c = b(0); }
		else
		{
			for (int i = 1; i < n; ++i)
			{
				if ((b(i) & 0xC0) != 0x80) { n = 1; c = b(0); break; }
				c = (c << 6) | (b(i) & 0x3F);
			}
		}
	}
	p += n;
	return c;
}

static u32 NextCodePoint(const wchar_t*& p, const wchar_t* end)
{
	u32 c = static_cast<u32>(*p++);
	if (sizeof(wchar_t) == 2 && c >= 0xD800 && c < 0xDC00 && p < end)
	{
		u32 lo = static_cast<u32>(*p++);
		c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
	}
	return c;
}

static size_t len(const char* str) {
	return strlen(str);
}

static size_t len(const wchar_t* str) {
	return wcslen(str);
}

template <typename CharT>
void RFont::DrawTextImpl(float x, float y, const BasicStringView<CharT>& Text,
	u32 dwColor, float fScale)
{
	if (Text.empty())
		return;

	bool bPrevInFont = false;

	BeginFont();

	const CharT* p = Text.data();
	const CharT* const end = p + Text.size();

	while (p < end)
	{
		const u32 key = NextCodePoint(p, end);

		auto i = m_CharInfoMap.find(key);

		RCHARINFO *pInfo = NULL;
		if (i == m_CharInfoMap.end()) {
			pInfo = new RCHARINFO;
			bool bRet = m_pFontTexture->MakeFontBitmap(m_hFont, pInfo, key,
				m_nOutlineStyle, m_ColorArg1, m_ColorArg2);
			if (bRet)
				m_CharInfoMap.insert(RCHARINFOMAP::value_type(key, pInfo));
			else {
				SAFE_DELETE(pInfo);
			}
		}
		else
		{
			pInfo = i->second;
			if (m_pFontTexture->IsNeedUpdate(pInfo->nFontTextureIndex, pInfo->nFontTextureID)) {
				m_pFontTexture->MakeFontBitmap(m_hFont, pInfo, key,
					m_nOutlineStyle, m_ColorArg1, m_ColorArg2);
			}
		}

		if (pInfo != NULL) {
			static FONT2DVERTEX vertices[RFONT_VERTEXCOUNT];
			u16 indices[6] = { 3, 0, 2, 0, 1, 2 };
			// 0 3
			// 1 2

			int nWidth = min(RFONT_CELL_SIZE, pInfo->nWidth);
			int w = int(nWidth * fScale);
			int h = int(RFONT_CELL_SIZE * fScale);

			if (x + w > RGetViewport()->X && x < RGetViewport()->X + RGetViewport()->Width &&
				y + h > RGetViewport()->Y && y < RGetViewport()->Y + RGetViewport()->Height)
			{
				vertices[0].pos = { x, y, 0, 1 };
				vertices[1].pos = { x, y + h, 0, 1 };
				vertices[2].pos = { x + w, y + h, 0, 1 };
				vertices[3].pos = { x + w, y, 0, 1 };

				int nCellX = pInfo->nFontTextureIndex % m_pFontTexture->GetCellCountX();
				int nCellY = pInfo->nFontTextureIndex / m_pFontTexture->GetCellCountX();

				float fMinX = (float)(.5f + nCellX*RFONT_CELL_SIZE) / (float)m_pFontTexture->GetWidth();
				float fMaxX = (float)(.5f + nCellX*RFONT_CELL_SIZE + nWidth) / (float)m_pFontTexture->GetWidth();
				float fMinY = (float)(.5f + nCellY*RFONT_CELL_SIZE) / (float)m_pFontTexture->GetHeight();
				float fMaxY = (float)(.5f + (nCellY + 1)*RFONT_CELL_SIZE) / (float)m_pFontTexture->GetHeight();

				vertices[0].tu = fMinX; vertices[0].tv = fMinY;
				vertices[1].tu = fMinX; vertices[1].tv = fMaxY;
				vertices[2].tu = fMaxX; vertices[2].tv = fMaxY;
				vertices[3].tu = fMaxX; vertices[3].tv = fMinY;

				vertices[0].color = vertices[1].color = vertices[2].color = vertices[3].color = dwColor;

				for (int i = 0; i<6; i++) {
					indices[i] += g_nFontCount * 4;
				}

				memcpy(g_FontVertexBuffer + g_nFontCount * 4, vertices, sizeof(vertices));
				memcpy(g_FontIndexBuffer + g_nFontCount * 6, indices, sizeof(indices));
				g_nFontCount++;
			}

			if (m_nOutlineStyle == 1)
				x += min(int(pInfo->nWidth*fScale + 1), RFONT_CELL_SIZE);
			else
				x += (pInfo->nWidth*fScale);

		}

	}

	if (!bPrevInFont)
		EndFont();
}

void RFont::DrawText(float x, float y, const StringView& Text, u32 Color, float Scale) {
	return DrawTextImpl(x, y, Text, Color, Scale);
}
void RFont::DrawText(float x, float y, const WStringView& Text, u32 Color, float Scale) {
	return DrawTextImpl(x, y, Text, Color, Scale);
}

template <typename CharT>
int RFont::GetTextWidthImpl(const CharT* szText, int nSize)
{
	if (!nSize || !szText || !szText[0]) return 0;
	if (nSize == -1) nSize = static_cast<int>(len(szText));

	int nWidth = 0;

	const CharT* p = szText;
	const CharT* const end = szText + nSize;

	while (p < end)
	{
		const u32 key = NextCodePoint(p, end);

		auto i = m_CharInfoMap.find(key);

		int nCurWidth;
		if (i == m_CharInfoMap.end()) {
			nCurWidth = m_pFontTexture->GetCharWidth(m_hFont, key);
			auto* pInfo = new RCHARINFO;
			pInfo->nWidth = nCurWidth;
			pInfo->nFontTextureIndex = -1;
			m_CharInfoMap.emplace(key, pInfo);
		}
		else
		{
			nCurWidth = (*i->second).nWidth;
		}

		nWidth += nCurWidth;
	}

	return nWidth;
}

int RFont::GetTextWidth(const char * szText, int nSize)
{
	return GetTextWidthImpl(szText, nSize);
}

int RFont::GetTextWidth(const wchar_t * szText, int nSize)
{
	return GetTextWidthImpl(szText, nSize);
}

_NAMESPACE_REALSPACE2_END
