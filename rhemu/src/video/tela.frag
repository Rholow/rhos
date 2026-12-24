#version 450
// RH-Emu — S7: menus e avisos (B, G, R, A) por cima de tudo. Mistura já com o alfa multiplicado: na TV (1080p) a tela de 720p
// cresce 1,5 vez sem borda escura em volta das letras. Misturar com (1, 1 - alfa).
#include "dados.glsl"
layout(binding = 0) uniform sampler2D imagem;
layout(location = 0) out vec4 cor;

vec4 ponto(ivec2 p) {
    vec4 c = texelFetch(imagem, clamp(p, ivec2(0), ivec2(fonte.xy) - 1), 0);
    return vec4(c.bgr * c.a, c.a);
}
void main() {
    vec2 escala = max(destino.zw / fonte.xy, vec2(1.0));
    vec2 p = (gl_FragCoord.xy - destino.xy) * fonte.xy / destino.zw;
    vec2 borda = floor(p + 0.5);
    p = borda + clamp((p - borda) * escala, -0.5, 0.5) - 0.5;
    ivec2 i = ivec2(floor(p));
    vec2 f = p - vec2(i);
    cor = mix(mix(ponto(i), ponto(i + ivec2(1, 0)), f.x), mix(ponto(i + ivec2(0, 1)), ponto(i + ivec2(1, 1)), f.x), f.y);
}
