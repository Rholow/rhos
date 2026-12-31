// RH-Emu — S7: o vídeo do app no Switch. O normal é o deko3d, com os sombreadores compilados no build; o OpenGL ES (switch-mesa)
// fica de reserva (D-112).
#pragma once

#include <memory>

#include "../app/app.hpp"

namespace rhemu {

class Video {
public:
    virtual ~Video() = default;
    virtual bool iniciar() = 0;   // false = não abriu (o log diz por quê) e já devolveu tudo
    virtual void subir_jogo(const Quadro& q) = 0;
    virtual void apresentar(bool com_jogo, const app::Tela& tela, bool tela_mudou) = 0;
    // D-371: true = a placa falhou e este vídeo não desenha mais; o app abre outro no lugar.
    virtual bool parou() const { return false; }
    void definir(const app::OpcoesVideo& o) { opcoes_ = o; }
    // Prompt V (D-456): o tamanho em que a tela do app deve ser desenhada (o da tela de agora).
    virtual void tamanho(unsigned& l, unsigned& a) const { l = 1280, a = 720; }
    // Prompt U1: false = este vídeo não tem o filtro (vira Nítido).
    virtual bool tem_filtro(app::Filtro) const { return true; }

protected:
    app::OpcoesVideo opcoes_;
};

std::unique_ptr<Video> video_deko();
std::unique_ptr<Video> video_gl();

}  // namespace rhemu
