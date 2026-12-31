#version 450
// The fast variants sample the whole source. Only the final panel rotates it.
layout(constant_id = 0) const int direct = 0;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 colour;
layout(binding = 0) uniform sampler2D source;
layout(push_constant) uniform Blit {
  ivec2 size;   // visible attachment or canvas extent
  ivec2 place;
  int mode;
};

// The game draws directly into an attachment with reversed rows. Apply
// the DisplayTransfer reversal and panel rotation together. The crop
// selects the first columns of the attachment, before rotation.
// GX 2x1 averages integer channels before display scaling.
vec3 pairAt(ivec2 p) {
  ivec2 q = ivec2(p.x * 2, p.y);
  uvec3 a = uvec3(round(texelFetch(source, q, 0).rgb * 255.0));
  uvec3 b = uvec3(round(texelFetch(source, q + ivec2(1, 0), 0).rgb * 255.0));
  return vec3((a + b) / 2u) / 255.0;
}

void main() {
  if (direct != 0) {
    colour = vec4(texture(source, uv).rgb, 1.0);
    return;
  }
  vec2 extent = vec2(textureSize(source, 0));
  if ((mode & 255) == 3) {
    colour = texture(source, uv * vec2(size) / extent);
    colour.a *= float(255 - (mode >> 8)) / 255.0;
    return;
  }
  // HUD and dialogue backdrops stay in guest orientation for a second game pass.
  // The final panel rotates the completed image, including the HUD.
  bool backdrop = (mode & 8) != 0;
  int filterMode = mode & 7;
  vec2 tc = backdrop ? uv : 1.0 - uv.yx;
  vec2 target = vec2(backdrop ? place : place.yx);
  if (filterMode == 0) {
    colour = vec4(texture(source, tc * vec2(size) / extent).rgb, 1.0);
    return;
  }
  if (filterMode == 4) {
    colour = vec4(pairAt(clamp(ivec2(tc * vec2(size)), ivec2(0), size - 1)), 1.0);
    return;
  }
  // Same area weights as app/jni/blit.h, in attachment coordinates.
  vec2 ratio = vec2(size) / target;
  vec2 pixel = floor(tc * target);
  vec2 a = pixel * ratio, b = (pixel + 1.0) * ratio;
  vec2 first = floor(a);
  if (filterMode == 2) {
    vec2 sampleAt = first + 0.5 + max(b - first - 1.0, vec2(0)) / ratio;
    colour = vec4(texture(source, sampleAt / extent).rgb, 1.0);
    return;
  }
  vec3 sum = vec3(0);
  for (int j = 0; j < 4; ++j) {
    float y = first.y + float(j);
    float wy = min(b.y, y + 1.0) - max(a.y, y);
    if (wy <= 0.0) break;
    for (int i = 0; i < 4; ++i) {
      float x = first.x + float(i);
      float wx = min(b.x, x + 1.0) - max(a.x, x);
      if (wx <= 0.0) break;
      ivec2 q = clamp(ivec2(x, y), ivec2(0), size - 1);
      sum += wx * wy * (filterMode >= 4 ? pairAt(q) : texelFetch(source, q, 0).rgb);
    }
  }
  colour = vec4(sum / (ratio.x * ratio.y), 1.0);
}
