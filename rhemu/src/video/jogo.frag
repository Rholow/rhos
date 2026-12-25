#version 450
// RH-Emu — S7 e Prompt U1: a imagem do jogo na tela, com o filtro escolhido (tv.glsl): suave, nítido, sem filtro, linhas de TV,
// TV de tubo, TV de tubo leve ou tela de portátil. A imagem vem em B, G, R, X.
#include "dados.glsl"
layout(binding = 0) uniform sampler2D imagem;
layout(location = 0) out vec4 cor;
// fonte.zw é 1 ÷ o tamanho da textura: no FSR que estica (plano.hpp), a imagem ocupa só um canto dela.
#define AMOSTRA(uv) texture(imagem, (uv) * (fonte.xy * fonte.zw)).bgr
#include "tv.glsl"

void main() {
    vec2 p = (gl_FragCoord.xy - destino.xy) * fonte.xy / destino.zw;
    cor = vec4(clamp(rh_filtro(p, fonte.xy, destino.zw / fonte.xy, gl_FragCoord.xy, extra), 0.0, 1.0), 1.0);
}
