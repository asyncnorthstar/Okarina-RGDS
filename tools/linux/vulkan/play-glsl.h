// Keep offline and live Vulkan stage conversion identical.
#pragma once
#include "scene.h"
#include <string>
#include <string_view>

inline constexpr std::string_view ShaderVersion = "#version 450\n";
inline constexpr char InstanceMarker[] = "\n// Vulkan vertex instances\n";

inline constexpr std::string_view SamplerMarker = "\n// Vulkan sampler bias\n";

inline bool sampler_bias_source(std::string_view source, bool enabled) {
  return enabled && source.find("\nuniform sampler2D pica_sampler") != std::string_view::npos;
}

// The selected interface must be part of the cache key even when
// re-registering a learned material from a different driver.
inline void sampler_source(std::string &fragment, bool enabled) {
  const bool wanted = sampler_bias_source(fragment, enabled);
  if (fragment.ends_with(SamplerMarker) == wanted) return;
  if (wanted) fragment += SamplerMarker;
  else fragment.resize(fragment.size() - SamplerMarker.size());
}

// The PICA translator declares every mapped output in both stages. A Vulkan
// pair only needs the ones its fragment shader reads. Keep the others as
// private vertex variables: any of them can still contribute to gl_Position.
inline void trim_varyings(std::string &vertex, std::string &fragment) {
  // Count every occurrence, including reads in texture helpers. The
  // markers below only change declarations, never the varying names.
  constexpr std::string_view prefix = "pica_o";
  size_t uses[7] = {};
  size_t pos = 0;
  while ((pos = fragment.find(prefix, pos)) != std::string::npos) {
    pos += prefix.size();
    if (pos < fragment.size() && fragment[pos] >= '0' && fragment[pos] <= '6')
      ++uses[fragment[pos] - '0'];
  }
  for (char n = '0'; n <= '6'; ++n) {
    if (uses[n - '0'] != 1) continue;
    const std::string name = std::string("pica_o") + n;
    const auto in = fragment.find("\nin vec4 " + name + ";\n");
    const auto out = vertex.find("\nout vec4 " + name + ";\n");
    if (in == std::string::npos || out == std::string::npos) continue;
    // The markers let rom-recipes.py recover the exact material sources
    // from a snapshot. Replaying a learned pair leaves both texts intact.
    vertex.replace(out + 1, 3, "/*out*/");
    fragment.insert(in + 1, "//");
  }
}

inline std::string play_glsl(const char *text, bool vertex, bool unroll_registers = false) {
  const bool sampler = !vertex && std::string_view(text).ends_with(SamplerMarker);
  const bool instanced = vertex && std::string_view(text).ends_with(InstanceMarker);
  std::string body(ShaderVersion);
  body += instanced ? "struct " : "layout(std140, binding=3) uniform ";
  body += R"(DrawData {
  vec4 c[96], pica_const[6], pica_fog_lut[64], pica_fog_colour;
  float pica_bias[3];
  vec2 pica_depth, pad0, pica_squash, pad1;
  int pica_b, pad2, pad3, pad4;
  float pica_alpha_ref;
  vec4 pica_buffer, pica_lit, pica_light[16], pica_spec[16], pica_lut_d0[64];
};
)";
  // The fragment stage uses record zero. The instance group has already
  // proved its fragment inputs identical. Keep every vertex uniform live.
  if (instanced) {
    body += "layout(std140, binding=3) uniform Batch { DrawData draws[" +
            std::to_string(PlayInstances) + "]; };\n";
    body += R"(int pica_record;
#define c draws[pica_record].c
#define pica_b draws[pica_record].pica_b
#define pica_depth draws[pica_record].pica_depth
#define pica_squash draws[pica_record].pica_squash
)";
  }
  TEST(std::string_view(text).starts_with(ShaderVersion));
  for (const char *p = text + ShaderVersion.size(); *p;) {
    // combiner_glsl clamps every stage. Only this exact block copies both
    // halves without a buffer update. Keep the original text as the key.
    constexpr char copy[] =
        "  {\n"
        "    vec3 x0 = prev.rgb;\n"
        "    float y0 = prev.a;\n"
        "    prev = clamp(vec4((x0) * 1.0, (y0) * 1.0), 0.0, 1.0);\n"
        "  }\n";
    if (!vertex && !strncmp(p, copy, sizeof copy - 1)) {
      p += sizeof copy - 1;
      continue;
    }
    const char *end = strchr(p, '\n');
    std::string line(p, end ? size_t(end - p) : strlen(p));
    p += line.size() + (end != nullptr);
    if (line.starts_with("uniform sampler2D pica_sampler")) {
      TEST(line.ends_with(";") && line.size() == 32);
      body += "layout(binding=" + line.substr(30, 1) + ") ";
    } else if (line.starts_with("uniform ")) {
      TEST(line.starts_with("uniform vec4 c[96]") ||
           line.find(" pica_") != std::string::npos);
      continue;
    } else if (line.starts_with("in vec4 pica_o") || line.starts_with("out vec4 pica_o")) {
      body += "layout(location=" + line.substr(line.find("pica_o") + 6, 1) + ") ";
    } else if (instanced && line.starts_with("void main()")) {
      line.replace(5, 4, "guest_main");
    }
    if (sampler && (line.starts_with("  return texture(") ||
                    line.find("pica_bias") != std::string::npos)) {
      // Remove only the matching final operand emitted by texunit_glsl.
      constexpr std::string_view head = "  return texture(pica_sampler";
      constexpr std::string_view tails[] = {
          "), pica_bias[0]);", "), pica_bias[1]);", "), pica_bias[2]);"};
      TEST(line.starts_with(head) && line.size() > head.size());
      const char n = line[head.size()];
      TEST(n >= '0' && n <= '2' &&
           std::string_view(line).substr(head.size() + 1).starts_with(", vec2("));
      const auto tail = tails[n - '0'];
      TEST(line.ends_with(tail) && line.find(')') == line.size() - tail.size());
      line.replace(line.size() - tail.size(), tail.size(), "));");
      TEST(line.find("pica_bias") == std::string::npos);
    }
    body += line + "\n";
  }
  if (instanced) {
    body += "void main(){ pica_record = gl_InstanceIndex == " + std::to_string(PlayInstances) +
              " ? gl_VertexIndex / " + std::to_string(PlayGroupVertices) + " : gl_InstanceIndex; ";
    body += "guest_main(); }\n";
  }
  // The only variable indices into the translated register banks are
  // in vsh_glsl's reset loop. Constant stores let the SPIR-V optimizer
  // discard work for outputs removed by trim_varyings, even after inlining.
  if (vertex && unroll_registers) {
    constexpr std::string_view loop =
        "  for (int i = 0; i < 16; ++i) {\n"
        "    r[i] = vec4(0.0);\n"
        "    o[i] = vec4(0.0);\n"
        "  }\n";
    const auto pos = body.find(loop);
    if (pos != std::string::npos) {
      std::string stores;
      for (int i = 0; i < 16; ++i) {
        auto n = std::to_string(i);
        stores += "  r[" + n + "] = vec4(0.0); o[" + n + "] = vec4(0.0);\n";
      }
      body.replace(pos, loop.size(), stores);
    }
  }
  return body;
}
