#version 450
// One vertex format for fills, lines and point symbols:
//   pos  - position inside the tile, 0..1
//   ext  - extrusion in screen pixels (line half-width along the normal, symbol corner); 0 for fills
//   minz - zoom at which the vertex is fully visible; it fades in over the 0.7 zoom before (negative: max zoom)
//   h    - height above the ground in metres (extruded buildings)
// The flat screen position is then turned, raised onto the terrain and tilted as geo::Camera::tilt does (3D view).
layout(location = 0) in vec2 pos;
layout(location = 1) in vec2 ext;
layout(location = 2) in vec4 color;
layout(location = 3) in float minz;
layout(location = 4) in float h;

layout(set = 0, binding = 0) uniform sampler2D heights;  // metres (geo::HeightField)

layout(push_constant) uniform PC {
  vec2 origin;    // tile origin in flat framebuffer pixels
  float k;        // framebuffer pixels per tile unit
  float zoom;
  vec2 inv_half;  // 2 / framebuffer size
  float alpha;
  float px;       // framebuffer pixels per logical pixel
  vec2 centre;    // screen centre, framebuffer pixels
  float sin_p, cos_p;
  float dist;     // camera height over the centre, framebuffer pixels
  float zscale;   // framebuffer pixels per metre
  float sin_b, cos_b;  // bearing
  vec2 hoff;      // height texel of the tile origin
  float hk;       // height texels per tile unit
  float hs;       // framebuffer pixels per metre of ground (exaggerated); 0 = flat
  float h0;       // ground height at the pivot, metres
} pc;

layout(location = 0) out vec4 v_color;
layout(location = 1) out vec2 v_tile;

layout(constant_id = 0) const bool linear_heights = false;

float ground(vec2 t) {
  ivec2 n = textureSize(heights, 0);
  if (linear_heights) return textureLod(heights, (t + 0.5) / vec2(n), 0.0).r;
  vec2 u = clamp(t, vec2(0.0), vec2(n - 1));
  ivec2 i = min(ivec2(u), n - 2);
  vec2 f = u - vec2(i);
  float a = texelFetch(heights, i, 0).r, b = texelFetch(heights, i + ivec2(1, 0), 0).r;
  float c = texelFetch(heights, i + ivec2(0, 1), 0).r, d = texelFetch(heights, i + ivec2(1, 1), 0).r;
  return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

void main() {
  vec2 p = pc.origin + pos * pc.k + ext * pc.px;
  float X0 = p.x - pc.centre.x, Y0 = p.y - pc.centre.y;
  float X = X0 * pc.cos_b + Y0 * pc.sin_b, Y = -X0 * pc.sin_b + Y0 * pc.cos_b;
  float z = h * pc.zscale;
  if (pc.hs != 0.0) z += (ground(pc.hoff + pos * pc.hk) - pc.h0) * pc.hs;
  float Yp = Y * pc.cos_p - z * pc.sin_p, Zp = Y * pc.sin_p + z * pc.cos_p;
  float w = max(0.02, (pc.dist - Zp) / pc.dist);
  gl_Position = vec4((pc.centre * w + vec2(X, Yp)) * pc.inv_half - w, w - 0.02, w);
  // a negative minz is a max zoom instead: the vertex shows up to -minz and fades out over the 0.4 zoom before
  float vis = minz < 0.0 ? clamp((-minz - pc.zoom) / 0.4, 0.0, 1.0) : clamp((pc.zoom - (minz - 0.7)) / 0.7, 0.0, 1.0);
  v_color = vec4(color.rgb, color.a * pc.alpha * vis);
  v_tile = pos;
}
