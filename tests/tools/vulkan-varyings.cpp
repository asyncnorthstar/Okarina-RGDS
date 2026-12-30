// Synthetic output mappings for the live Vulkan shader pairs.
#include "play-glsl.h"
#include <cassert>

int main() {
  const std::string vertex = R"(#version 450
out vec4 pica_o0;
out vec4 pica_o1;
out vec4 pica_o2;
out vec4 pica_o3;
out vec4 pica_o6;
void main() {
  pica_o0 = vec4(0.0);
  pica_o1 = vec4(1.0);
  pica_o2 = vec4(2.0);
  pica_o3 = vec4(3.0);
  pica_o6 = vec4(6.0);
  gl_Position = vec4(pica_o3.xy, pica_o6.zw);
}
)";
  const std::string fragment = R"(#version 450
in vec4 pica_o0;
in vec4 pica_o1;
in vec4 pica_o2;
in vec4 pica_o3;
in vec4 pica_o6;
layout(location = 0) out vec4 pica_colour;
vec2 coords() { return pica_o2.xy; }
void main() { pica_colour = vec4(coords(), pica_o6.zw); }
)";
  auto vs = vertex, fs = fragment;
  trim_varyings(vs, fs);
  auto vert = play_glsl(vs.c_str(), true);
  auto frag = play_glsl(fs.c_str(), false);
  for (int i : {0, 1, 3}) {
    auto name = "vec4 pica_o" + std::to_string(i);
    assert(vert.find("out " + name) == std::string::npos);
    assert(vert.find(name) != std::string::npos);
    assert(frag.find("//in " + name) != std::string::npos);
    assert(frag.find("layout(location=" + std::to_string(i) + ")") == std::string::npos);
  }
  assert(vert.find("gl_Position = vec4(pica_o3.xy, pica_o6.zw);") != std::string::npos);
  const auto group = play_glsl((vs + InstanceMarker).c_str(), true);
  assert(vert.find("gl_InstanceIndex") == std::string::npos);
  assert(frag.find("gl_InstanceIndex") == std::string::npos);
  assert(group.find("DrawData draws[" + std::to_string(PlayInstances) + "]") != std::string::npos);
  const auto select = "pica_record = gl_InstanceIndex == " + std::to_string(PlayInstances) +
                      " ? gl_VertexIndex / " + std::to_string(PlayGroupVertices) +
                      " : gl_InstanceIndex; guest_main();";
  assert(vert.find("gl_Position.z =") == std::string::npos);
  assert(group.find("gl_Position.z =") == std::string::npos);
  assert(group.find(select) != std::string::npos);
  for (std::string name : {"c", "pica_b", "pica_depth", "pica_squash"})
    assert(group.find("#define " + name + " draws[pica_record]." + name + "\n") !=
           std::string::npos);
  for (int i : {2, 6}) {
    auto location = "layout(location=" + std::to_string(i) + ") ";
    auto name = "vec4 pica_o" + std::to_string(i);
    assert(vert.find(location + "out " + name) != std::string::npos);
    assert(frag.find(location + "in " + name) != std::string::npos);
  }

  // A learned pipeline goes through the pair selection again on restore.
  auto stored_vs = vs, stored_fs = fs;
  trim_varyings(vs, fs);
  assert(vs == stored_vs && fs == stored_fs);

  // A different fragment shader needs a distinct vertex stage key. The
  // unmodified offline converter keeps every binding for embedded SPIR-V.
  vs = vertex;
  fs = fragment;
  fs.replace(fs.find("pica_o2.xy"), 7, "pica_o1");
  trim_varyings(vs, fs);
  assert(vs != stored_vs && vs.find("out vec4 pica_o1;") != std::string::npos);
  assert(play_glsl(vertex.c_str(), true).find("out vec4 pica_o0;") != std::string::npos);
  assert(play_glsl(fragment.c_str(), false).find("in vec4 pica_o0;") != std::string::npos);

  // The Android boot compiler needs constant indices on both register
  // banks, including in the instanced shader. Leave other loops alone.
  const std::string clear =
      "  for (int i = 0; i < 16; ++i) {\n"
      "    r[i] = vec4(0.0);\n"
      "    o[i] = vec4(0.0);\n"
      "  }\n";
  auto shader = vertex;
  shader.insert(shader.find("  pica_o0 ="), clear);
  std::string stores;
  for (int i = 0; i < 16; ++i) {
    auto n = std::to_string(i);
    stores += "  r[" + n + "] = vec4(0.0); o[" + n + "] = vec4(0.0);\n";
  }
  for (const auto &source : {shader, shader + InstanceMarker}) {
    auto expected = play_glsl(source.c_str(), true);
    expected.replace(expected.find(clear), clear.size(), stores);
    assert(play_glsl(source.c_str(), true, true) == expected);
  }
  shader.replace(shader.find("r[i]"), 4, "r[0]");
  assert(play_glsl(shader.c_str(), true, true) == play_glsl(shader.c_str(), true));
  assert(play_glsl(fragment.c_str(), false, true) == play_glsl(fragment.c_str(), false));

  // Consecutive copies go away. Preserve a buffer update and alpha scaling.
  const std::string copy =
      "  {\n"
      "    vec3 x0 = prev.rgb;\n"
      "    float y0 = prev.a;\n"
      "    prev = clamp(vec4((x0) * 1.0, (y0) * 1.0), 0.0, 1.0);\n"
      "  }\n";
  auto buffered = copy, scaled = copy;
  buffered.insert(buffered.find("    vec3"), "    buf.a = prev.a;\n");
  scaled.replace(scaled.find("(y0) * 1.0"), 10, "(y0) * 2.0");
  const auto original = "#version 450\n" + copy + buffered + scaled + copy;
  assert(play_glsl(original.c_str(), false).ends_with(buffered + scaled));

  // Re-registering a restored material may select either driver path.
  for (char n = '0'; n <= '2'; ++n) {
    const auto name = std::string("pica_sampler") + n;
    const auto original = std::string("#version 450\nuniform float pica_bias[3];\n") +
        "uniform sampler2D " + name + ";\nvec4 sample_texture() {\n" +
        "  return texture(" + name + ", vec2(0.0), pica_bias[" + n + "]);\n}\n";
    auto stored = original;
    sampler_source(stored, true);
    assert(stored != original);
    const auto direct = play_glsl(stored.c_str(), false);
    assert(direct.find("texture(" + name + ", vec2(0.0));") != std::string::npos);
    sampler_source(stored, true);
    assert(play_glsl(stored.c_str(), false) == direct);
    sampler_source(stored, false);
    assert(stored == original);
    const auto fallback = play_glsl(stored.c_str(), false);
    assert(fallback.find("texture(" + name + ", vec2(0.0), pica_bias[" + n + "]);") != std::string::npos);
  }
  sampler_source(fs, true);
  assert(!fs.ends_with(SamplerMarker));
  auto unused = fragment + "uniform float pica_bias[3];\n";
  sampler_source(unused, true);
  assert(!unused.ends_with(SamplerMarker));
}
