#version 450
#extension GL_GOOGLE_include_directive : require
#include "ff_common.glsl"

layout(location = 0) in vec4 inPos;
layout(location = 1) in vec4 inWeights;
layout(location = 2) in vec3 inNormal;
layout(location = 3) in vec4 inDiffuse;
layout(location = 4) in vec4 inSpecular;
layout(location = 5) in vec4 inTc0;
layout(location = 6) in vec4 inTc1;
layout(location = 7) in vec4 inTc2;
layout(location = 8) in vec4 inTc3;

layout(location = 0) out vec4 vDiffuse;
layout(location = 1) out vec4 vSpecular;
layout(location = 2) out vec4 vTc0;
layout(location = 3) out vec4 vTc1;
layout(location = 4) out vec4 vTc2;
layout(location = 5) out vec4 vTc3;
layout(location = 6) out vec2 vFogClip;   // x = eye depth, y = user clip distance
layout(location = 7) flat out vec4 vFlatDiffuse;

vec4 tcSet(int i) {
	if (i == 0) return inTc0;
	if (i == 1) return inTc1;
	if (i == 2) return inTc2;
	return inTc3;
}

vec3 pickColor(int src, vec3 mat, vec4 c1, vec4 c2) {
	// 0 = material, 1 = COLOR1 (diffuse), 2 = COLOR2 (specular)
	if (f1.y != 0) {
		if (src == 1 && f0.w != 0) return c1.rgb;
		if (src == 2 && f1.x != 0) return c2.rgb;
	}
	return mat;
}

void main() {
	vec4 posObj = inPos;
	vec4 posEye;
	vec3 normalEye;
	vec3 normalObj = inNormal;
	vec4 clip;

	if (f0.x != 0) {
		// Pre-transformed (screen-space) vertices. Pixel centres are at integer coordinates, as in
		// the original API, hence the +0.5 offset.
		float x = (posObj.x + 0.5) * viewport.z * 2.0 - 1.0;
		float y = 1.0 - (posObj.y + 0.5) * viewport.w * 2.0;
		float w = 1.0 / posObj.w;
		clip = vec4(x * w, y * w, posObj.z * w, w);
		posEye = vec4(posObj.xyz, 1.0);
		normalEye = normalObj;
	} else if (f5.y != 0 && f5.x > 0) {
		// Vertex blending
		float wsum = 0.0;
		vec4 pw = vec4(0.0);
		vec3 nw = vec3(0.0);
		for (int i = 0; i < 4; i++) {
			if (i >= f5.x + 1) break;
			float wgt;
			if (i < f5.x) { wgt = inWeights[i]; wsum += wgt; } else { wgt = 1.0 - wsum; }
			vec4 p = world[i] * vec4(posObj.xyz, 1.0);
			pw += wgt * p;
			nw += wgt * mat3(world[i]) * normalObj;
		}
		posEye = view * pw;
		normalEye = mat3(view) * nw;
		clip = proj * posEye;
	} else {
		posEye = wv * vec4(posObj.xyz, 1.0);
		clip = wvp * vec4(posObj.xyz, 1.0);
		normalEye = mat3(wv) * normalObj;
	}
	if (f4.y != 0 || f0.y != 0) {
		float l = length(normalEye);
		if (l > 0.0) normalEye /= l;
	}
	gl_Position = clip;
	vFogClip = vec2(f0.x != 0 ? clip.w : -posEye.z * 0.0 + clip.w, 0.0);

	// User clip plane 0 is given in world space.
	if (f4.x != 0) {
		vec4 wp = world[0] * vec4(posObj.xyz, 1.0);
		vFogClip.y = dot(clipPlane, wp);
	} else {
		vFogClip.y = 1.0;
	}

	vec4 diffuse = f0.w != 0 ? inDiffuse : vec4(1.0);
	vec4 specular = f1.x != 0 ? inSpecular : vec4(0.0, 0.0, 0.0, 0.0);

	if (f0.y != 0 && f0.x == 0) {
		vec3 mdiff = pickColor(f2.x, matDiffuse.rgb, inDiffuse, inSpecular);
		vec3 mamb = pickColor(f2.y, matAmbient.rgb, inDiffuse, inSpecular);
		vec3 mspec = pickColor(f2.z, matSpecular.rgb, inDiffuse, inSpecular);
		vec3 memis = pickColor(f2.w, matEmissive.rgb, inDiffuse, inSpecular);
		vec3 dsum = vec3(0.0);
		vec3 asum = globalAmbient.rgb;
		vec3 ssum = vec3(0.0);
		for (int i = 0; i < 8; i++) {
			if (i >= f1.w) break;
			int t = lights[i].type.x;
			if (t == 0) continue;
			vec3 ldir;
			float att = 1.0;
			if (t == 3) {
				ldir = -normalize(mat3(view) * lights[i].direction.xyz);
			} else {
				vec3 lp = (view * vec4(lights[i].position.xyz, 1.0)).xyz;
				vec3 d = lp - posEye.xyz;
				float dist = length(d);
				if (dist > lights[i].position.w) continue;
				ldir = d / max(dist, 1e-6);
				float denom = lights[i].atten.x + lights[i].atten.y * dist + lights[i].atten.z * dist * dist;
				att = 1.0 / max(denom, 1e-6);
				if (t == 2) {
					vec3 sd = normalize(mat3(view) * lights[i].direction.xyz);
					float rho = dot(-ldir, sd);
					float cosHalfTheta = lights[i].atten.w;
					float cosHalfPhi = lights[i].cone.x;
					if (rho <= cosHalfPhi) att = 0.0;
					else if (rho < cosHalfTheta) att *= pow((rho - cosHalfPhi) / max(cosHalfTheta - cosHalfPhi, 1e-6), lights[i].direction.w);
				}
			}
			float ndl = max(dot(normalEye, ldir), 0.0);
			dsum += att * ndl * lights[i].diffuse.rgb;
			asum += att * lights[i].ambient.rgb;
			if (f1.z != 0 && ndl > 0.0 && matSpecular.w > 0.0) {
				vec3 vdir = f4.w != 0 ? normalize(-posEye.xyz) : vec3(0.0, 0.0, -1.0);
				vec3 hv = normalize(ldir + vdir);
				float ndh = max(dot(normalEye, hv), 0.0);
				ssum += att * pow(ndh, matSpecular.w) * lights[i].specular.rgb;
			}
		}
		vec3 c = memis + mamb * asum + mdiff * dsum;
		diffuse = vec4(clamp(c, 0.0, 1.0), (f2.x == 1 && f1.y != 0 && f0.w != 0) ? inDiffuse.a : matDiffuse.a);
		specular = vec4(clamp(mspec * ssum, 0.0, 1.0), 0.0);
	}
	vDiffuse = diffuse;
	vSpecular = specular;
	vFlatDiffuse = diffuse;

	// Texture coordinates
	vec4 outTc[4];
	for (int s = 0; s < 4; s++) {
		int idx = stages[s].misc.y;
		int mode = stages[s].misc.z;
		vec4 tc;
		if (mode == 1) {            // camera space normal
			tc = vec4(normalEye, 1.0);
		} else if (mode == 2) {     // camera space position
			tc = vec4(posEye.xyz, 1.0);
		} else if (mode == 3) {     // camera space reflection vector
			vec3 i = normalize(posEye.xyz);
			tc = vec4(reflect(i, normalEye), 1.0);
		} else {
			tc = tcSet(idx);
		}
		int ttff = stages[s].misc.w & 0xFF;
		if (ttff != 0) {
			vec4 v = tc;
			if (mode == 0) {
				if (ttff == 1) v = vec4(tc.x, 1.0, 0.0, 0.0);
				else if (ttff == 2) v = vec4(tc.x, tc.y, 1.0, 0.0);
				else if (ttff == 3) v = vec4(tc.x, tc.y, tc.z, 1.0);
			}
			vec4 r = texMat[s] * v;
			if ((stages[s].misc.w & 256) != 0) {
				// projected: divide by the last used component
				float d = ttff == 1 ? r.y : (ttff == 2 ? r.z : (ttff == 3 ? r.w : r.w));
				if (d != 0.0) r = vec4(r.xyz / d, 1.0);
			}
			tc = r;
		}
		outTc[s] = tc;
	}
	vTc0 = outTc[0]; vTc1 = outTc[1]; vTc2 = outTc[2]; vTc3 = outTc[3];

	float ps = pointParams.x;
	if (pointParams.w != 0.0) {
		float d = length(posEye.xyz);
		ps = viewport.y * ps * sqrt(1.0 / max(pointScale.x + pointScale.y * d + pointScale.z * d * d, 1e-6));
	}
	gl_PointSize = clamp(ps, max(pointParams.y, 1.0), max(pointParams.z, 1.0));
}
