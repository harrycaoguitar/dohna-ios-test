uniform vec4 color;
uniform float threshold;
uniform vec3 fill_color;
uniform vec2 arc_degrees;

in vec2 tex_coord;
out vec4 frag_color;

void main() {
	float distance = length((tex_coord - vec2(0.5)) * (2.0 * color.g));
	bool covered = threshold > 0.5
		? distance <= color.r
		: abs(distance - color.r) <= color.b;
	if (!covered)
		discard;
	vec2 p = tex_coord - vec2(0.5);
	if (arc_degrees.y < 360.0 && dot(p, p) > 0.0) {
		float angle = mod(degrees(atan(p.y, p.x)) - arc_degrees.x, 360.0);
		if (angle > arc_degrees.y)
			discard;
	}
	frag_color = vec4(fill_color, color.a);
}
