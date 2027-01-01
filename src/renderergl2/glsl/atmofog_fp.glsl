uniform sampler2D u_ScreenDepthMap;

uniform vec3      u_ViewOrigin;
uniform vec4      u_ViewInfo;      // x = zFar / zNear, y = zFar
uniform vec4      u_AtmoFogParams; // x = density, y = startDist, z = maxOpacity, w = heightFalloff
uniform vec4      u_AtmoFogColor;  // rgb = linear fog color, a = base height Z

varying vec2      var_DepthTex;
varying vec3      var_ViewDir;

void main()
{
	float sampleZDivW = texture2D(u_ScreenDepthMap, var_DepthTex).r;
	if (sampleZDivW >= 0.9999)
	{
		discard;
	}

	float depth = 1.0 / mix(u_ViewInfo.x, 1.0, sampleZDivW);
	float dist = depth * u_ViewInfo.y;
	float worldZ = u_ViewOrigin.z + var_ViewDir.z * depth;

	float heightTerm = exp(-max(worldZ - u_AtmoFogColor.a, 0.0) * u_AtmoFogParams.w);
	float d = max(dist - u_AtmoFogParams.y, 0.0);
	float fogFactor = clamp(1.0 - exp(-d * u_AtmoFogParams.x * heightTerm), 0.0, u_AtmoFogParams.z);

	if (fogFactor <= 0.001)
	{
		discard;
	}

	gl_FragColor = vec4(u_AtmoFogColor.rgb, fogFactor);
}
