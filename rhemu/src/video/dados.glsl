// Um bloco só para todos os passos do vídeo (Dados de src/video/plano.hpp).
layout(std140, binding = 0) uniform Dados {
    vec4 destino;    // x, y, largura e altura na tela, em pixels
    vec4 fonte;      // largura e altura da imagem, e 1 ÷ cada uma
    vec4 extra;      // o filtro (tv.glsl): x modo, y linhas, z máscara ou grade, w curvatura
    uvec4 con[4];    // constantes do FSR 1 (EASU ou RCAS)
};
