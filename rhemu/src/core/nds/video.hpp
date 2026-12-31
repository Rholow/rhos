// RH-Emu — vídeo do Nintendo DS sem o 3D (D-126): os nove bancos de VRAM e os dois motores 2D, por linha. Os registradores
// seguem o MAME (nintendo/nds.cpp, BSD-3) e a documentação pública (GBATEK); o desenho foi escrito aqui.
#pragma once
#include <cstdint>
#include <cstring>

namespace rhemu::nds {

// Quem enxerga a VRAM. Cada visão é uma tabela de páginas de 16 KB.
enum Visao : uint8_t { VisABg, VisAObj, VisBBg, VisBObj, VisLcdc, VisArm7, VisTex, VisTexPal, VisABgExt, VisAObjExt, VisBBgExt, VisBObjExt, kVisoes };
constexpr uint8_t kPaginasVisao[kVisoes] = {32, 16, 8, 8, 41, 16, 32, 6, 2, 1, 2, 1};
constexpr uint32_t kTamVram = 0xA4000, kMaxPaginas = 41;

class Vram {
public:
    Vram() { reiniciar(); }
    void reiniciar();
    bool controle(int banco, uint8_t v);   // VRAMCNT_A..I; true = mudou, e falta o refazer()
    void refazer();                        // remonta as visões
    uint8_t cnt(int banco) const { return e.cnt[banco]; }
    uint8_t estado7() const { return (uint8_t)((e.cnt[2] & 0x87) == 0x82) | (uint8_t)((e.cnt[3] & 0x87) == 0x82) << 1; }

    const uint8_t* pag(Visao v, uint32_t p) const { return pag_[v][p]; }   // nunca nulo
    uint8_t ler8(Visao v, uint32_t a) const { return pag_[v][a >> 14][a & 0x3FFF]; }
    uint16_t ler16(Visao v, uint32_t a) const { uint16_t r; std::memcpy(&r, pag_[v][a >> 14] + (a & 0x3FFE), 2); return r; }
    uint16_t bancos(Visao v, uint32_t p) const { return quais_[v][p]; }
    void esc(Visao v, uint32_t a, uint32_t val, uint32_t larg);
    // Muda quando os bancos de textura mudam. Com um banco ligado às texturas ninguém escreve nele, então basta isto.
    uint32_t versao_textura() const { return versao_tex_; }
    void texturas_mudaram();   // o conteúdo foi trocado por fora (estado salvo)

    struct Estado { uint8_t cnt[9]; uint8_t sobra[7]; alignas(8) uint8_t mem[kTamVram]; } e;
    // D-404: a cópia de onde a segunda thread de vídeo desenha. esc() marca a página de 4 KB que mudou.
    uint8_t suja[kTamVram >> 12] = {};
    bool mudou = false;
    int juntas() const { return njunta_; }
    void copiar_juntas(const Vram& v) { std::memcpy(junta_, v.junta_, sizeof(junta_[0]) * (size_t)v.njunta_); }
    static constexpr uint32_t kBase[9] = {0, 0x20000, 0x40000, 0x60000, 0x80000, 0x90000, 0x94000, 0x98000, 0xA0000};
    static constexpr uint32_t kTam[9] = {0x20000, 0x20000, 0x20000, 0x20000, 0x10000, 0x4000, 0x4000, 0x8000, 0x4000};

private:
    void por(Visao v, uint32_t p, int banco, uint32_t dentro);
    uint8_t* pag_[kVisoes][kMaxPaginas] = {};   // D-241: o primeiro refazer() compara com o que havia antes
    uint16_t quais_[kVisoes][kMaxPaginas] = {};
    uint32_t versao_tex_ = 1;
    alignas(8) uint8_t vazia_[0x4000] = {};
    alignas(8) uint8_t junta_[4][0x4000];   // páginas com dois bancos ao mesmo tempo
    int njunta_ = 0;
};

// Um pixel: 6 bits por cor (0–5, 8–13, 16–21); o bit 15 da memória é o mais baixo do verde. Na linha do 3D, os bits 24–28 são a transparência.
inline uint32_t cor18(uint32_t c) { return (c & 0x1F) << 1 | (c & 0x3E0) << 4 | (c >> 7 & 0x100) | (c & 0x7C00) << 7; }

class Motor2d {
public:
    Motor2d(bool a, const Vram& v) : a_(a), v_(v) { reiniciar(); }
    void reiniciar() { std::memset(&e, 0, sizeof e); for (int k = 0; k < 2; k++) e.ref[k].pa = e.ref[k].pd = 0x100; }
    void ligar(const uint8_t* paleta, const uint8_t* oam) { pal_ = paleta, oam_ = oam; }
    uint32_t ler(uint32_t o) const;                       // 16 bits
    void esc(uint32_t o, uint16_t v, uint16_t masc);
    void comecar_quadro();
    // Desenha a linha com os planos, os objetos e o 3D (sem o brilho geral). `tres`: a linha do 3D, ou nulo.
    void linha(int y, uint32_t* sai, const uint32_t* tres);
    void andar_janelas(int y);                             // liga e desliga as janelas na vertical, como linha() faz (repetir não muda nada)
    void fim_linha();                                      // anda as referências dos planos girados
    void brilho(uint32_t* linha) const;

    struct Afim { int16_t pa, pb, pc, pd; int32_t x, y, xi, yi; };
    struct Estado {
        uint32_t dispcnt;
        uint16_t bg[4], hofs[4], vofs[4], winh[2], winv[2], winin, winout, mosaico, bldcnt, bldalpha, bldy, mbright;
        Afim ref[2];
        uint8_t janela_v[2];
    } e;

private:
    void texto(int bg, int y, uint32_t* s) const;
    void afim(int bg, int tipo, uint32_t* s) const;
    void objetos(int y);
    void janelas(int y, uint8_t* w);
    uint16_t cor_pal(uint32_t i) const { uint16_t r; std::memcpy(&r, pal_ + 2 * i, 2); return r; }
    const bool a_;
    const Vram& v_;
    const uint8_t *pal_ = nullptr, *oam_ = nullptr;
    // Linha dos objetos: cor (bit 15 = há pixel), prioridade, mistura (0 normal, 1 semi, 2+n bitmap com peso n) e janela.
    uint32_t ocor_[256];
    uint8_t opri_[256], omist_[256], ojan_[256], omos_[256];
    bool tem_obj_ = false, tem_jan_obj_ = false;
    int linha_ = 0;
};

}  // namespace rhemu::nds
