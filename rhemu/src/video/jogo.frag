#version 450
// RH-Emu — S7: a imagem do jogo na tela, com o filtro nítido (pixels inteiros, com a borda suavizada em um pixel da tela) ou
// suave (bilinear). A imagem vem em B, G, R, X.
#include "dados.glsl"
layout(binding = 0) uniform sampler2D imagem;
layout(location = 0) out vec4 cor;

void main() {
    vec2 p = (gl_FragCoord.xy - destino.xy) * fonte.xy / destino.zw;
    if (extra.x > 0.5) {
        vec2 borda = floor(p + 0.5);
        vec2 escala = max(destino.zw / fonte.xy, vec2(1.0));
        p = borda + clamp((p - borda) * escala, -0.5, 0.5);
    }
    cor = vec4(texture(imagem, p * fonte.zw).bgr, 1.0);
}
