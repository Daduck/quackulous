uniform sampler2D u_TextureMap;
uniform vec2      u_InvTexRes;
uniform vec4      u_BloomParams; // w = filterRadius

varying vec2      var_TexCoords;

void main()
{
	float r = u_BloomParams.w;
	vec2 d = u_InvTexRes * r;
	vec2 uv = var_TexCoords;

	// 9-tap 3x3 tent filter
	vec3 s = vec3(0.0);
	s += texture2D(u_TextureMap, uv + vec2(-d.x,  d.y)).rgb * 1.0;
	s += texture2D(u_TextureMap, uv + vec2( 0.0,  d.y)).rgb * 2.0;
	s += texture2D(u_TextureMap, uv + vec2( d.x,  d.y)).rgb * 1.0;

	s += texture2D(u_TextureMap, uv + vec2(-d.x,  0.0)).rgb * 2.0;
	s += texture2D(u_TextureMap, uv).rgb                    * 4.0;
	s += texture2D(u_TextureMap, uv + vec2( d.x,  0.0)).rgb * 2.0;

	s += texture2D(u_TextureMap, uv + vec2(-d.x, -d.y)).rgb * 1.0;
	s += texture2D(u_TextureMap, uv + vec2( 0.0, -d.y)).rgb * 2.0;
	s += texture2D(u_TextureMap, uv + vec2( d.x, -d.y)).rgb * 1.0;

	gl_FragColor = vec4(s * (1.0 / 16.0), 1.0);
}
