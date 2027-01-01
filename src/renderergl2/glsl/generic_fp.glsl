uniform sampler2D u_DiffuseMap;
uniform int       u_AlphaTest;

#if defined(USE_SOFT_PARTICLES)
uniform sampler2D u_ScreenDepthMap;
uniform vec4      u_ViewInfo; // x = zFar/zNear, y = zFar, z = invFadeDist (0 = off), w = isAdditive
#endif

varying vec2      var_DiffuseTex;

varying vec4      var_Color;


void main()
{
	vec4 color  = texture2D(u_DiffuseMap, var_DiffuseTex);
	gl_FragColor = color * var_Color;

	if (u_AlphaTest == 1)
	{
		if (gl_FragColor.a <= 0.0) discard;
	}
	else if (u_AlphaTest == 2)
	{
		if (gl_FragColor.a >= 0.5) discard;
	}
	else if (u_AlphaTest == 3)
	{
		if (gl_FragColor.a < 0.5) discard;
	}

#if defined(USE_SOFT_PARTICLES)
	if (u_ViewInfo.z > 0.0)
	{
		float sceneZDivW = texture2D(u_ScreenDepthMap, gl_FragCoord.xy * r_FBufScale).r;
		float sceneDepth = 1.0 / mix(u_ViewInfo.x, 1.0, sceneZDivW);
		float fragDepth  = 1.0 / mix(u_ViewInfo.x, 1.0, gl_FragCoord.z);
		float fade = clamp((sceneDepth - fragDepth) * u_ViewInfo.y * u_ViewInfo.z, 0.0, 1.0);
		if (u_ViewInfo.w > 0.5)
			gl_FragColor.rgb *= fade;
		else
			gl_FragColor.a *= fade;
	}
#endif
}
