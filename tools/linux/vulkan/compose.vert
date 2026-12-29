#version 450
// The fast variants sample the whole source. Only the final panel rotates it.
layout(constant_id = 0) const int direct = 0;
layout(location = 0) out vec2 uv;
void main() {
  uv = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
  gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
  if (direct == 1) uv = 1.0 - uv.yx;
}
