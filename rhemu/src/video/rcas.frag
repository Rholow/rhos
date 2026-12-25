#version 450
// RH-Emu — S7: FSR 1 da AMD (third_party/fsr, MIT), segundo passo: RCAS, a nitidez, direto na tela.
#define A_GPU 1
#define A_GLSL 1
#include "ffx_a.h"
#include "dados.glsl"
layout(binding = 0) uniform sampler2D imagem;
layout(location = 0) out vec4 cor;
#define FSR_RCAS_F 1
AF4 FsrRcasLoadF(ASU2 p) { return texelFetch(imagem, clamp(p, ivec2(0), ivec2(destino.zw) - 1), 0); }
void FsrRcasInputF(inout AF1 r, inout AF1 g, inout AF1 b) {}
#include "ffx_fsr1.h"

void main() {
    vec3 c;
    FsrRcasF(c.r, c.g, c.b, uvec2(gl_FragCoord.xy - destino.xy), con[0]);
    cor = extra.y > 0.5 ? vec4(c.bgr, 1.0) : vec4(c, 1.0);   // B, G, R quando o jogo.frag ainda vai esticar (Prompt U1)
}
