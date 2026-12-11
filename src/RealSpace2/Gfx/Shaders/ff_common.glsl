// Fixed-function pipeline state, shared by ff.vert and ff.frag.
// Matrices follow the engine's row-vector convention: the matrix is uploaded as-is and
// multiplied as  M * v  in GLSL (GLSL reads the row-major memory as the transpose).
struct StageState {
	ivec4 color;   // op, arg1, arg2, arg0
	ivec4 alpha;   // op, arg1, arg2, arg0
	ivec4 misc;    // resultArg, texCoordIndex, tciMode, ttff
	vec4 constant;
};
struct LightState {
	ivec4 type;    // x = type (0 = disabled, 1 point, 2 spot, 3 directional)
	vec4 diffuse;
	vec4 specular;
	vec4 ambient;
	vec4 position;   // w = range
	vec4 direction;  // w = falloff
	vec4 atten;      // xyz = attenuation 0..2, w = cos(theta/2)
	vec4 cone;       // x = cos(phi/2)
};

layout(std140, set = 0, binding = 0) uniform FF {
	mat4 wvp;
	mat4 wv;
	mat4 view;
	mat4 proj;
	mat4 world[4];
	mat4 texMat[4];
	vec4 viewport;         // x = width, y = height, z = 1/width, w = 1/height
	vec4 matDiffuse;
	vec4 matAmbient;
	vec4 matSpecular;      // w = power
	vec4 matEmissive;
	vec4 globalAmbient;
	vec4 fogColor;
	vec4 fogParams;        // x = start, y = end, z = density, w = mode (0 none, 1 exp, 2 exp2, 3 linear)
	vec4 texFactor;
	vec4 clipPlane;
	vec4 pointParams;      // x = size, y = min, z = max, w = scale enable
	vec4 pointScale;       // x = A, y = B, z = C
	ivec4 f0;              // x = rhw, y = lighting, z = hasNormal, w = hasDiffuse
	ivec4 f1;              // x = hasSpecular, y = colorVertex, z = specularEnable, w = numLights
	ivec4 f2;              // x = diffuse src, y = ambient src, z = specular src, w = emissive src
	ivec4 f3;              // x = alphaTest, y = alphaFunc, z = alphaRef, w = fogEnable
	ivec4 f4;              // x = clipEnable, y = normalizeNormals, z = pointSprite, w = localViewer
	ivec4 f5;              // x = blendWeights (0 = none), y = vertexBlend enabled, z = stagesActive, w = flatShade
	StageState stages[4];
	LightState lights[8];
};
