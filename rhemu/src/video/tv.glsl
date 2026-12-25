// RH-Emu — Prompt U1 (D-200 a D-204): os filtros da imagem do jogo, escritos aqui do zero, num passo só. O mesmo texto vai no
// jogo.frag (deko3d e testes, GLSL 450) e no OpenGL ES 2 de reserva (video_gl.cpp, GLSL 100): por isso só float, sem int, sem
// texelFetch. Quem inclui define AMOSTRA(uv): a cor (r, g, b) da imagem do jogo em uv (0 a 1), com o filtro bilinear.
//
//   p     ponto na imagem do jogo, em pixels dela (0 a tam)
//   tam   largura e altura da imagem do jogo
//   esc   pixels da tela por pixel do jogo (x, y)
//   tela  o ponto na tela (gl_FragCoord.xy): a máscara de fósforo segue os pixels da tela
//   ex    x: modo (0 suave, 1 nítido, 2 sem filtro, 3 linhas de TV, 4 TV de tubo, 5 TV de tubo leve, 6 tela de portátil);
//         y: o quanto as linhas apertam; z: a máscara (1 = nenhuma) ou a grade do portátil; w: a curvatura

// Pixel nítido: o pixel inteiro, com a borda suavizada em um pixel da tela.
vec2 rh_nitido(vec2 p, vec2 esc) {
    vec2 b = floor(p + 0.5);
    return b + clamp((p - b) * max(esc, vec2(1.0)), -0.5, 0.5);
}

// Linhas de TV: o feixe de cada linha (gaussiano, mais fino com y maior), com a cor da linha e o pixel nítido na horizontal.
// Imagens de 400 linhas ou mais (alta resolução, entrelaçado) usam a metade, para a linha caber em 2 pixels da tela.
vec3 rh_linhas(vec2 p, vec2 tam, vec2 esc, float aperto) {
    float meio = esc.y < 2.0 ? 0.5 : 1.0;
    float y = p.y * meio;
    float f = fract(y) - 0.5;
    float cy = (floor(y) + 0.5) / meio;
    vec3 c = AMOSTRA(vec2(rh_nitido(p, esc).x, cy) / tam);
    float feixe = exp2(-aperto * f * f);
    return c * feixe * (1.0 + 0.06 * aperto);   // o mesmo brilho médio de antes das linhas
}

// Máscara de fósforo (grade de abertura): R, G e B em colunas da tela, de 3 em 3.
vec3 rh_mascara(vec2 tela, float fundo) {
    float m = mod(floor(tela.x), 3.0);
    vec3 cor = vec3(1.0 - step(0.5, m), step(0.5, m) * (1.0 - step(1.5, m)), step(1.5, m));
    return mix(vec3(fundo), vec3(1.0), cor) * (3.0 / (1.0 + 2.0 * fundo));
}

vec3 rh_filtro(vec2 p, vec2 tam, vec2 esc, vec2 tela, vec4 ex) {
    if (ex.x < 0.5) return AMOSTRA(clamp(p, vec2(0.5), tam - 0.5) / tam);   // suave (sem ler fora da imagem)
    if (ex.x < 1.5) return AMOSTRA(rh_nitido(p, esc) / tam);               // nítido
    if (ex.x < 2.5) return AMOSTRA((floor(p) + 0.5) / tam);                // sem filtro: o vizinho mais próximo
    if (ex.x < 3.5) return rh_linhas(p, tam, esc, ex.y);                   // linhas de TV
    if (ex.x < 5.5) {                                                      // TV de tubo e TV de tubo leve
        vec2 uv = p / tam;
        float borda = 1.0;
        if (ex.w > 0.0) {   // a tela curva: o centro cresce, os cantos fogem e ficam pretos, com a borda suave
            vec2 c = uv * 2.0 - 1.0;
            c *= 1.0 + ex.w * vec2(c.y * c.y, c.x * c.x);
            uv = c * 0.5 + 0.5;
            vec2 d = min(uv, 1.0 - uv) * tam * esc;   // distância à borda, em pixels da tela
            borda = clamp(min(d.x, d.y), 0.0, 1.0);
            borda *= pow(clamp(16.0 * uv.x * uv.y * (1.0 - uv.x) * (1.0 - uv.y), 0.0, 1.0), 0.12);   // os cantos mais escuros
        }
        uv = clamp(uv, vec2(0.0), vec2(1.0));
        vec3 c = rh_linhas(uv * tam, tam, esc, ex.y);
        vec3 luz = AMOSTRA(uv);                                   // o brilho que vaza do fósforo aceso
        c += luz * luz * (1.0 - ex.z) * 0.5;
        return c * rh_mascara(tela, ex.z) * borda;
    }
    // Tela de portátil: a grade do LCD entre os pixels (some quando o pixel do jogo tem menos de 2 pixels da tela).
    vec2 q = fract(p);
    vec2 d = min(q, 1.0 - q) * esc;
    float grade = 1.0 - ex.z * (1.0 - clamp(min(d.x, d.y) * 1.5, 0.0, 1.0)) * smoothstep(1.5, 3.0, min(esc.x, esc.y));
    return AMOSTRA((floor(p) + 0.5) / tam) * grade * (1.0 + ex.z * 0.35);
}
