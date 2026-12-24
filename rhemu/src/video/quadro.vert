#version 450
// RH-Emu — S7: um retângulo que cobre a janela de desenho inteira (4 vértices, sem dados). Os sombreadores de fragmento se
// guiam só pelo gl_FragCoord (linha 0 em cima), então o sentido do eixo Y daqui não importa.
void main() {
    gl_Position = vec4((gl_VertexID & 1) * 2 - 1, (gl_VertexID >> 1) * 2 - 1, 0.0, 1.0);
}
