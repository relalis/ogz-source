#!/usr/bin/env python3
"""Mechanical rename of the engine's Direct3D-style identifiers to the in-repo RGfx names.
Idempotent. Only identifiers are touched; no logic is changed."""
import re, sys, os

TYPES = [
 ('LPDIRECT3DDEVICE9','RGDevice*'),('LPDIRECT3DDEVICE8','RGDevice*'),
 ('LPDIRECT3DTEXTURE9','RGTexture*'),('LPDIRECT3DTEXTURE8','RGTexture*'),
 ('LPDIRECT3DVERTEXBUFFER9','RGVertexBuffer*'),('LPDIRECT3DINDEXBUFFER9','RGIndexBuffer*'),
 ('LPDIRECT3DSURFACE9','RGSurface*'),('LPDIRECT3DVERTEXDECLARATION9','RGVertexDeclaration*'),
 ('LPDIRECT3DVERTEXSHADER9','RGVertexShader*'),('LPDIRECT3DPIXELSHADER9','RGPixelShader*'),
 ('LPDIRECT3D9','RGContext*'),
 ('IDirect3DDevice9','RGDevice'),('IDirect3D9','RGContext'),('IDirect3DTexture9','RGTexture'),
 ('IDirect3DSurface9','RGSurface'),('IDirect3DVertexBuffer9','RGVertexBuffer'),
 ('IDirect3DIndexBuffer9','RGIndexBuffer'),('IDirect3DVertexDeclaration9','RGVertexDeclaration'),
 ('IDirect3DVertexShader9','RGVertexShader'),('IDirect3DPixelShader9','RGPixelShader'),
 ('IDirect3DStateBlock9','RGStateBlock'),('IDirect3DQuery9','RGQuery'),
 ('D3DLIGHT9','RGLight'),('D3DMATERIAL9','RGMaterial'),('D3DVIEWPORT9','RGViewport'),
 ('D3DLOCKED_RECT','RGLockedRect'),('D3DSURFACE_DESC','RGSurfaceDesc'),
 ('D3DVERTEXBUFFER_DESC','RGVertexBufferDesc'),('D3DINDEXBUFFER_DESC','RGIndexBufferDesc'),
 ('D3DVERTEXELEMENT9','RGVertexElement'),('D3DCAPS9','RGCaps'),('D3DDISPLAYMODE','RGDisplayMode'),
 ('D3DADAPTER_IDENTIFIER9','RGAdapterIdentifier'),('D3DMATRIX','RGMatrix'),
 ('D3DCOLORVALUE','RGColorValue'),('D3DCOLOR','RGColor'),('D3DRECT','RGRect'),('D3DVECTOR','RGVector'),
 ('D3DPRESENT_PARAMETERS','RGPresentParameters'),
 ('D3DXVECTOR2','v2'),('D3DXVECTOR3','v3'),('D3DXVECTOR4','v4'),('D3DXQUATERNION','rquaternion'),
 ('D3DXMATRIX','rmatrix'),
]
INCLUDE_RE = re.compile(r'^\s*#\s*include\s*[<"](d3d9\.h|d3dx9\.h|d3dx9math\.h|d3d9types\.h|d3dx9tex\.h|dxerr\.h|DxErr\.h|d3d8\.h|d3dx8\.h)[>"].*$', re.I | re.M)

def convert(text):
    t = text
    for a, b in TYPES:
        t = re.sub(r'\b' + re.escape(a) + r'\b', b, t)
    t = re.sub(r'\bD3D_(?=[A-Z])', 'RG_', t)                # D3D_OK
    t = re.sub(r'\bD3D(?=[A-Z0-9]+_)', 'RG', t)             # D3DRS_xxx, D3DFMT_xxx, D3DERR_xxx ...
    t = re.sub(r'\bD3D(?=[A-Z][A-Z0-9]*\b)(?!X)', 'RG', t)  # D3DFORMAT, D3DPOOL, ...
    t = t.replace('RGDECL_END()', 'RGDECL_END()')
    t = INCLUDE_RE.sub('#include "RGfx.h"', t)
    return t

def main(roots):
    changed = 0
    for root in roots:
        for dp, dn, fn in os.walk(root):
            dn[:] = [d for d in dn if d not in ('sdk', 'Gfx', 'Sample', '.git')]
            for f in fn:
                if not f.endswith(('.cpp', '.h', '.inl', '.hpp')): continue
                p = os.path.join(dp, f)
                try: s = open(p, encoding='utf-8', errors='surrogateescape').read()
                except Exception: continue
                n = convert(s)
                if n != s:
                    open(p, 'w', encoding='utf-8', errors='surrogateescape', newline='').write(n)
                    changed += 1
    print('files changed:', changed)

if __name__ == '__main__':
    main(sys.argv[1:])
