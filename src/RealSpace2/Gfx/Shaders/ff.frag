#version 450
#extension GL_GOOGLE_include_directive : require
#include "ff_common.glsl"

layout(set = 1, binding = 0) uniform sampler2D tex0;
layout(set = 1, binding = 1) uniform sampler2D tex1;
layout(set = 1, binding = 2) uniform sampler2D tex2;
layout(set = 1, binding = 3) uniform sampler2D tex3;

layout(location = 0) in vec4 vDiffuse;
layout(location = 1) in vec4 vSpecular;
layout(location = 2) in vec4 vTc0;
layout(location = 3) in vec4 vTc1;
layout(location = 4) in vec4 vTc2;
layout(location = 5) in vec4 vTc3;
layout(location = 6) in vec2 vFogClip;
layout(location = 7) flat in vec4 vFlatDiffuse;

layout(location = 0) out vec4 outColor;

vec4 sampleStage(int s, vec4 tc) {
	vec2 uv = tc.xy;
	if (f4.z != 0) uv = gl_PointCoord;
	if (s == 0) return texture(tex0, uv);
	if (s == 1) return texture(tex1, uv);
	if (s == 2) return texture(tex2, uv);
	return texture(tex3, uv);
}

vec4 getTc(int s) {
	if (s == 0) return vTc0;
	if (s == 1) return vTc1;
	if (s == 2) return vTc2;
	return vTc3;
}

vec4 getArg(int a, vec4 diffuse, vec4 specular, vec4 current, vec4 texel, vec4 temp, vec4 tfactor, vec4 constant) {
	int sel = a & 0xF;
	vec4 v;
	if (sel == 0) v = diffuse;
	else if (sel == 1) v = current;
	else if (sel == 2) v = texel;
	else if (sel == 3) v = tfactor;
	else if (sel == 4) v = specular;
	else if (sel == 5) v = temp;
	else v = constant;
	if ((a & 0x10) != 0) v = vec4(1.0) - v;
	if ((a & 0x20) != 0) v = vec4(v.a);
	return v;
}

// op codes follow the texture-op numbering of the original API
vec3 colorOp(int op, vec3 a1, vec3 a2, vec3 a0, float diffA, float texA, float facA, float curA, vec4 A1, vec4 A2) {
	if (op == 2) return a1;
	if (op == 3) return a2;
	if (op == 4 || op == 17) return a1 * a2;
	if (op == 5) return a1 * a2 * 2.0;
	if (op == 6) return a1 * a2 * 4.0;
	if (op == 7) return a1 + a2;
	if (op == 8) return a1 + a2 - 0.5;
	if (op == 9) return (a1 + a2 - 0.5) * 2.0;
	if (op == 10) return a1 - a2;
	if (op == 11) return a1 + a2 - a1 * a2;
	if (op == 12) return a1 * diffA + a2 * (1.0 - diffA);
	if (op == 13) return a1 * texA + a2 * (1.0 - texA);
	if (op == 14) return a1 * facA + a2 * (1.0 - facA);
	if (op == 15) return a1 + a2 * (1.0 - texA);
	if (op == 16) return a1 * curA + a2 * (1.0 - curA);
	if (op == 18) return a1 + A1.a * a2;
	if (op == 19) return a1 * a2 + vec3(A1.a);
	if (op == 20) return (1.0 - A1.a) * a2 + a1;
	if (op == 21) return (1.0 - a1) * a2 + vec3(A1.a);
	if (op == 24) { float d = 4.0 * dot(a1 - 0.5, a2 - 0.5); return vec3(clamp(d, 0.0, 1.0)); }
	if (op == 25) return a0 + a1 * a2;
	if (op == 26) return a0 * a1 + (1.0 - a0) * a2;
	return a1;
}

float alphaOp(int op, float a1, float a2, float a0, float diffA, float texA, float facA, float curA) {
	if (op == 2) return a1;
	if (op == 3) return a2;
	if (op == 4 || op == 17 || op == 18 || op == 19 || op == 20 || op == 21) return a1 * a2;
	if (op == 5) return a1 * a2 * 2.0;
	if (op == 6) return a1 * a2 * 4.0;
	if (op == 7) return a1 + a2;
	if (op == 8) return a1 + a2 - 0.5;
	if (op == 9) return (a1 + a2 - 0.5) * 2.0;
	if (op == 10) return a1 - a2;
	if (op == 11) return a1 + a2 - a1 * a2;
	if (op == 12) return a1 * diffA + a2 * (1.0 - diffA);
	if (op == 13) return a1 * texA + a2 * (1.0 - texA);
	if (op == 14) return a1 * facA + a2 * (1.0 - facA);
	if (op == 15) return a1 + a2 * (1.0 - texA);
	if (op == 16) return a1 * curA + a2 * (1.0 - curA);
	if (op == 25) return a0 + a1 * a2;
	if (op == 26) return a0 * a1 + (1.0 - a0) * a2;
	return a1;
}

bool alphaCompare(int func, float a, float ref) {
	// 1 never, 2 less, 3 equal, 4 lessequal, 5 greater, 6 notequal, 7 greaterequal, 8 always
	if (func == 1) return false;
	if (func == 2) return a < ref;
	if (func == 3) return a == ref;
	if (func == 4) return a <= ref;
	if (func == 5) return a > ref;
	if (func == 6) return a != ref;
	if (func == 7) return a >= ref;
	return true;
}

void main() {
	if (f4.x != 0 && vFogClip.y < 0.0) discard;

	vec4 diffuse = f5.w != 0 ? vFlatDiffuse : vDiffuse;
	vec4 specular = vSpecular;
	vec4 current = diffuse;
	vec4 temp = vec4(0.0);

	for (int s = 0; s < 4; s++) {
		if (stages[s].color.x == 1) break;   // a DISABLE colour op terminates the cascade
		vec4 tc = getTc(s);
		if ((stages[s].misc.w & 256) != 0 && stages[s].misc.z == 0) { /* already divided in the vertex stage */ }
		vec4 texel = sampleStage(s, tc);
		vec4 c = stages[s].constant;
		vec4 A1 = getArg(stages[s].color.y, diffuse, specular, current, texel, temp, texFactor, c);
		vec4 A2 = getArg(stages[s].color.z, diffuse, specular, current, texel, temp, texFactor, c);
		vec4 A0 = getArg(stages[s].color.w, diffuse, specular, current, texel, temp, texFactor, c);
		vec3 rgb = colorOp(stages[s].color.x, A1.rgb, A2.rgb, A0.rgb, diffuse.a, texel.a, texFactor.a, current.a, A1, A2);
		float a = current.a;
		if (stages[s].alpha.x != 1) {
			vec4 B1 = getArg(stages[s].alpha.y, diffuse, specular, current, texel, temp, texFactor, c);
			vec4 B2 = getArg(stages[s].alpha.z, diffuse, specular, current, texel, temp, texFactor, c);
			vec4 B0 = getArg(stages[s].alpha.w, diffuse, specular, current, texel, temp, texFactor, c);
			a = alphaOp(stages[s].alpha.x, B1.a, B2.a, B0.a, diffuse.a, texel.a, texFactor.a, current.a);
		}
		vec4 result = vec4(rgb, a);
		if (stages[s].misc.x == 5) temp = result; else current = result;
	}

	vec4 color = current;
	if (f1.z != 0) color.rgb += specular.rgb;
	color = clamp(color, 0.0, 1.0);

	if (f3.w != 0 && fogParams.w > 0.0) {
		float d = vFogClip.x;
		float f;
		int mode = int(fogParams.w + 0.5);
		if (mode == 3) f = (fogParams.y - d) / max(fogParams.y - fogParams.x, 1e-6);
		else if (mode == 1) f = exp(-d * fogParams.z);
		else f = exp(-(d * fogParams.z) * (d * fogParams.z));
		f = clamp(f, 0.0, 1.0);
		color.rgb = mix(fogColor.rgb, color.rgb, f);
	}

	if (f3.x != 0) {
		float ref = float(f3.z) / 255.0;
		if (!alphaCompare(f3.y, color.a, ref)) discard;
	}
	outColor = color;
}
