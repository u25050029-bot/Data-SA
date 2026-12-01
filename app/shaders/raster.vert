#version 450
// One image tile as a grid of quads made from the vertex index (no vertex buffer), turned, raised onto the
// terrain and tilted like map.vert. Flat it is one quad (grid 1); on raised terrain the cells come
// farthest first, so nearer hills paint over the ones behind them.
layout(set = 1, binding = 0) uniform sampler2D heights;

layout(push_constant) uniform PC {
  vec2 origin;    // tile top-left, flat framebuffer pixels
  float k;        // tile side, framebuffer pixels
  float alpha;
  vec2 inv_half;  // 2 / framebuffer size
  vec2 uv0;       // part of the image to show (a parent tile standing in shows one quarter, ...)
  float uvk;
  float grid;     // cells per side
  vec2 centre;
  float sin_p, cos_p;
  float dist;
  float sin_b, cos_b;
  float hk;
  vec2 hoff;
  float hs, h0;
  int order;      // bit 0: columns are the outer loop; bit 1: the outer loop runs backwards
} pc;

layout(location = 0) out vec2 v_uv;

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
  const vec2 c[6] = vec2[](vec2(0, 0), vec2(1, 0), vec2(0, 1), vec2(1, 0), vec2(1, 1), vec2(0, 1));
  int G = int(pc.grid + 0.5);
  int cell = gl_VertexIndex / 6;
  int o = cell / G, i = cell - o * G;
  if ((pc.order & 2) != 0) o = G - 1 - o;
  ivec2 ci = (pc.order & 1) != 0 ? ivec2(o, i) : ivec2(i, o);
  vec2 q = (vec2(ci) + c[gl_VertexIndex % 6]) / float(G);
  vec2 p = pc.origin + q * pc.k;
  float X0 = p.x - pc.centre.x, Y0 = p.y - pc.centre.y;
  float X = X0 * pc.cos_b + Y0 * pc.sin_b, Y = -X0 * pc.sin_b + Y0 * pc.cos_b;
  float z = pc.hs != 0.0 ? (ground(pc.hoff + q * pc.hk) - pc.h0) * pc.hs : 0.0;
  float Yp = Y * pc.cos_p - z * pc.sin_p, Zp = Y * pc.sin_p + z * pc.cos_p;
  float w = max(0.02, (pc.dist - Zp) / pc.dist);
  gl_Position = vec4((pc.centre * w + vec2(X, Yp)) * pc.inv_half - w, 0.0, w);
  v_uv = pc.uv0 + q * pc.uvk;
}
