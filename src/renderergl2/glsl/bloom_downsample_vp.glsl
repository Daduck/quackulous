attribute vec4 attr_Position;
attribute vec4 attr_TexCoord0;

varying vec2 var_TexCoords;

void main()
{
	gl_Position = attr_Position;
	var_TexCoords = attr_TexCoord0.xy;
}
