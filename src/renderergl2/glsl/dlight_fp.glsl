uniform sampler2D u_DiffuseMap;
uniform int       u_AlphaTest;

varying vec2      var_Tex1;
varying vec4      var_Color;


void main()
{
	vec4 color = texture2D(u_DiffuseMap, var_Tex1);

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
}
