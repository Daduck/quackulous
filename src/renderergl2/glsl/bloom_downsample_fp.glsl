uniform sampler2D u_TextureMap;
uniform vec2      u_InvTexRes;
uniform vec4      u_BloomParams; // x = threshold, y = knee, z = intensity, w = filterRadius

varying vec2      var_TexCoords;

vec3 SafeColor(vec3 c)
{
	c = max(c, vec3(0.0));
	// guard against NaN/Inf from HDR buffers
	if (!(c.r < 65504.0)) c.r = 0.0;
	if (!(c.g < 65504.0)) c.g = 0.0;
	if (!(c.b < 65504.0)) c.b = 0.0;
	return c;
}

float Luminance(vec3 c)
{
	return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

vec3 Prefilter(vec3 c)
{
	float threshold = u_BloomParams.x;
	float knee = max(u_BloomParams.y, 0.0001);
	float brightness = max(c.r, max(c.g, c.b));
	float soft = brightness - threshold + knee;
	soft = clamp(soft, 0.0, 2.0 * knee);
	soft = soft * soft / (4.0 * knee + 0.00001);
	float contribution = max(soft, brightness - threshold) / max(brightness, 0.00001);
	return c * max(contribution, 0.0);
}

void main()
{
	vec2 texel = u_InvTexRes;
	vec2 uv = var_TexCoords;

	// Jimenez 13-tap downsample (Call of Duty: Advanced Warfare)
	vec3 a = SafeColor(texture2D(u_TextureMap, uv + vec2(-2.0,  2.0) * texel).rgb);
	vec3 b = SafeColor(texture2D(u_TextureMap, uv + vec2( 0.0,  2.0) * texel).rgb);
	vec3 c = SafeColor(texture2D(u_TextureMap, uv + vec2( 2.0,  2.0) * texel).rgb);

	vec3 d = SafeColor(texture2D(u_TextureMap, uv + vec2(-2.0,  0.0) * texel).rgb);
	vec3 e = SafeColor(texture2D(u_TextureMap, uv).rgb);
	vec3 f = SafeColor(texture2D(u_TextureMap, uv + vec2( 2.0,  0.0) * texel).rgb);

	vec3 g = SafeColor(texture2D(u_TextureMap, uv + vec2(-2.0, -2.0) * texel).rgb);
	vec3 h = SafeColor(texture2D(u_TextureMap, uv + vec2( 0.0, -2.0) * texel).rgb);
	vec3 i = SafeColor(texture2D(u_TextureMap, uv + vec2( 2.0, -2.0) * texel).rgb);

	vec3 j = SafeColor(texture2D(u_TextureMap, uv + vec2(-1.0,  1.0) * texel).rgb);
	vec3 k = SafeColor(texture2D(u_TextureMap, uv + vec2( 1.0,  1.0) * texel).rgb);
	vec3 l = SafeColor(texture2D(u_TextureMap, uv + vec2(-1.0, -1.0) * texel).rgb);
	vec3 m = SafeColor(texture2D(u_TextureMap, uv + vec2( 1.0, -1.0) * texel).rgb);

	vec3 result;

#if defined(USE_PREFILTER)
	// Karis average weighting to suppress single-pixel HDR fireflies
	vec3 g0 = (a + b + d + e) * 0.25;
	vec3 g1 = (b + c + e + f) * 0.25;
	vec3 g2 = (d + e + g + h) * 0.25;
	vec3 g3 = (e + f + h + i) * 0.25;
	vec3 g4 = (j + k + l + m) * 0.25;

	float w0 = 1.0 / (1.0 + Luminance(g0));
	float w1 = 1.0 / (1.0 + Luminance(g1));
	float w2 = 1.0 / (1.0 + Luminance(g2));
	float w3 = 1.0 / (1.0 + Luminance(g3));
	float w4 = 1.0 / (1.0 + Luminance(g4));

	result = (g0 * w0 * 0.125 + g1 * w1 * 0.125 + g2 * w2 * 0.125 + g3 * w3 * 0.125 + g4 * w4 * 0.5)
	       / max(w0 * 0.125 + w1 * 0.125 + w2 * 0.125 + w3 * 0.125 + w4 * 0.5, 0.0001);
	result = Prefilter(result);
#else
	result = e * 0.125;
	result += (a + c + g + i) * 0.03125;
	result += (b + d + f + h) * 0.0625;
	result += (j + k + l + m) * 0.125;
#endif

	gl_FragColor = vec4(SafeColor(result), 1.0);
}
