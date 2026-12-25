// RH-Emu — Prompt U1 (D-202): o programa dos filtros no OpenGL ES 2 de reserva (video_gl.cpp), com o mesmo tv.glsl do
// jogo.frag. Fica aqui para o teste da nuvem (tests/teste_video.cpp) compilar exatamente o mesmo texto.
#pragma once
#include <string>

namespace rhemu::video {

// Atributos a_pos (-1 a 1) e a_tex (0 a 1, linha 0 da imagem em v = 0).
inline const char* kVertGles =
    "attribute vec2 a_pos; attribute vec2 a_tex; varying vec2 v_tex;\n"
    "void main() { v_tex = a_tex; gl_Position = vec4(a_pos, 0.0, 1.0); }\n";

// Uniformes: u_tex (a imagem do jogo, B, G, R, X, com filtro linear), u_fonte (largura e altura dela), u_escala (pixels da
// tela por pixel do jogo) e u_extra (Dados.extra de plano.hpp).
inline std::string fonte_gles_filtros(const std::string& tv) {
    return "precision highp float; varying vec2 v_tex; uniform sampler2D u_tex; uniform vec2 u_fonte; uniform vec2 u_escala;\n"
           "uniform vec4 u_extra;\n#define AMOSTRA(uv) texture2D(u_tex, uv).bgr\n" + tv +
           "\nvoid main() { gl_FragColor = vec4(clamp(rh_filtro(v_tex * u_fonte, u_fonte, u_escala, gl_FragCoord.xy, u_extra), 0.0, 1.0), 1.0); }\n";
}

}  // namespace rhemu::video
