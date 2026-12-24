#version 450
// RH-Emu — S7: FSR 1 da AMD (third_party/fsr, MIT), primeiro passo: EASU, que amplia a imagem do jogo (B, G, R, X) para uma
// imagem do tamanho certo (R, G, B).
#define A_GPU 1
#define A_GLSL 1
#include "ffx_a.h"
#include "dados.glsl"
layout(binding = 0) uniform sampler2D imagem;
layout(location = 0) out vec4 cor;
#define FSR_EASU_F 1
AF4 FsrEasuRF(AF2 p) { return textureGather(imagem, p, 2); }
AF4 FsrEasuGF(AF2 p) { return textureGather(imagem, p, 1); }
AF4 FsrEasuBF(AF2 p) { return textureGather(imagem, p, 0); }
#include "ffx_fsr1.h"

void main() {
    vec3 c;
    FsrEasuF(c, uvec2(gl_FragCoord.xy), con[0], con[1], con[2], con[3]);
    cor = vec4(c, 1.0);
}
