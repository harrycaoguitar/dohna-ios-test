uniform vec4 color;
uniform float threshold;
uniform float threshold2;

in vec2 tex_coord;
out vec4 frag_color;

void main() {
	vec3 bottom = vec3(color.a, threshold, threshold2);
	frag_color = vec4(mix(color.rgb, bottom, tex_coord.y), 1.0);
}
