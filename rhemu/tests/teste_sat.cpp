// RH-Emu — o Saturn inteiro, pelo mesmo núcleo do app (Prompt 5 da v0.3, D-133 a D-137). O programa de teste é nosso
// (tests/dados/sat.c, montado por tools/gerar-teste-sat.sh), entra pelo disco com a BIOS livre e desenha cenas sorteadas com o
// que o VDP1 e o VDP2 fazem.
//   console: botões, controle 3D, save, som, 68000, segundo SH-2, DSP do SCU, interrupções, relógio e estado salvo;
//   disco: .cue, .chd e .iso, lidos pela porta e por DMA, e a música do disco;
//   cartucho: o cartucho de ROM do KOF '95 e do Ultraman, com um conteúdo nosso (D-388);
//   espera: quantos ciclos o SH-2 paga em cada memória (D-392), medidos por ele mesmo;
//   cenas: as 72 cenas, conferidas pelo hash. Os hashes entraram depois de cada tela sair igual, ponto por ponto, à de um emulador
//          de referência;
//   placa: as mesmas, com o desenho nos sombreadores (OpenGL): a tela tem de ser igual;
//   comparar: o tradutor contra o interpretador, instrução por instrução, nos dois SH-2 e no 68000.
// Uso: teste_sat <modo> <pasta temporária> [lista] [pasta src/core] [--parte k de] [--gravar]
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "../src/core/g3d/fila_video.hpp"
#include "consoles.hpp"
#include "dados/sat-cart.hpp"
#include "dados/sat-chd.hpp"
#include "dados/sat-espera.hpp"
#include "rhemu/util.hpp"
#include "sat_disco.hpp"
#ifdef RHEMU_COM_EGL
#include "placa_gl.hpp"
#endif

using namespace consoles;
namespace fs = std::filesystem;

namespace {
using Bytes = sat_disco::Bytes;
using sat_disco::gravar;
using sat_disco::gravar_cue;
using sat_disco::texto;

// O que o programa anota, em 0x060F0000
enum { Quadros, Teclas, Eixos, Cena, Antes, Depois, Arm, DiscoPio, DiscoDma, Toc, Relogio, Unidade, Escravo, Dsp, Linhas, Horas, Pronto };
uint32_t anotado(Jogo& j, int k) {   // a RAM alta, com os bytes na ordem do console
    const uint8_t* p = j.n->memoria_conquistas()[1].p + 0xF0000 + 4 * k;
    return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}
bool esperar(Jogo& j) {   // até a primeira tela
    for (int k = 0; k < 400 && !anotado(j, Pronto); k++) if (!j.rodar(1)) return false;
    CONFERE(anotado(j, Pronto), "o programa não ficou pronto");
    return anotado(j, Pronto) != 0;
}
std::string hex(uint64_t v) {
    char b[20];
    std::snprintf(b, sizeof b, "%016llx", (unsigned long long)v);
    return b;
}
constexpr int kCenas = 72;
std::string pasta(const std::string& tmp, int parte) { return tmp + "/" + std::to_string(parte); }   // as partes rodam ao mesmo tempo
std::vector<std::string> ler_lista(const std::string& arq) {
    std::vector<std::string> r(kCenas);
    std::ifstream f(arq);
    for (std::string l; std::getline(f, l);) {
        if (l.empty() || l[0] == '#') continue;
        std::istringstream s(l);
        int c = 0;
        std::string h;
        s >> c >> h;
        if (c >= 0 && c < kCenas) r[(size_t)c] = h;
    }
    return r;
}
void cenas(const std::string& tmp, const std::string& arq, bool placa, int parte, int de, bool gravar_lista) {
    const auto l = ler_lista(arq);
    int feitas = 0;
    for (int c = parte; c < kCenas; c += de) {
        Jogo j;   // um jogo novo por cena: uma falha não passa para a seguinte
        if (!j.abrir("saturn", gravar_cue(pasta(tmp, parte), c), {{"video3d", placa ? "placa" : "processador"}, {"bios", "livre"}}) || !esperar(j)) return;
        j.rodar(4 + (c & 1));
        CONFERE(anotado(j, Cena) == (uint32_t)c, "o programa está na cena %u, e não na %d", anotado(j, Cena), c);
        CONFERE((j.n->status().find("OpenGL e OpenGL") != std::string::npos) == placa, "cena %d: %s", c, j.n->status().c_str());
        const std::string h = hex(j.c.hash());
        feitas++;
        ver(j.c, "sat-" + std::to_string(c));
        if (gravar_lista) std::printf("%d %s\n", c, h.c_str());
        else CONFERE(h == l[(size_t)c], "cena %d: tela %s, esperava %s", c, h.c_str(), l[(size_t)c].c_str());
    }
    if (!gravar_lista) std::printf("saturn: %d cenas%s\n", feitas, placa ? " na placa" : "");
}

// Volume e altura de cada lado.
struct Lados final : rhemu::Saida {
    double e[2] = {};
    uint64_t n = 0;
    int cruza[2] = {};
    int16_t antes[2] = {};
    void video(const rhemu::Quadro&) override {}
    void audio(const int16_t* s, size_t q) override {
        for (size_t k = 0; k < q; k++)
            for (int l = 0; l < 2; l++) {
                const int16_t v = s[2 * k + (size_t)l];
                e[l] += double(v) * v, cruza[l] += antes[l] < 0 && v >= 0, antes[l] = v;
            }
        n += q;
    }
    double rms(int l) const { return n ? std::sqrt(e[l] / double(n)) : 0; }
    double hz(int l) const { return n ? cruza[l] * 44100.0 / double(n) : 0; }
};
void aperta(Jogo& j, rhemu::Saida& s, uint32_t b, int q) {
    rhemu::Entrada n;
    n.jogador[0].botoes = b;
    for (int k = 0; k < q; k++) j.n->definir_entrada(n), j.n->rodar_quadro(s);
}

void console(const std::string& tmp, const std::string& so) {
    for (const char* cpu : {"tradutor", "interpretador"}) {
        if (!so.empty() && so != cpu) continue;
        Bytes save;
        Jogo j;
        const std::string jogo = gravar_cue(tmp + "/" + cpu);
        const Opcoes op = {{"cpu", cpu}, {"video3d", "processador"}, {"bios", "livre"}, {"controle", "padrao"}};
        if (!j.abrir("saturn", jogo, op) || !esperar(j)) return;
        j.rodar(3);
        CONFERE(j.c.l == 320 && j.c.a == 224, "tela de %u×%u", j.c.l, j.c.a);
        CONFERE(anotado(j, Teclas) == 0 && anotado(j, Eixos) == 0, "sem ninguém apertar: %x, eixos %x", anotado(j, Teclas), anotado(j, Eixos));
        CONFERE(anotado(j, Dsp) == 680090, "a conta do DSP do SCU deu %u", anotado(j, Dsp));
        // Uma interrupção de quadro e uma de linha por quadro, o relógio do processador, o 68000 e o outro SH-2 andando
        const uint32_t q0 = anotado(j, Quadros), t0 = anotado(j, Relogio), a0 = anotado(j, Arm), l0 = anotado(j, Linhas), e0 = anotado(j, Escravo);
        j.rodar(30);
        CONFERE(anotado(j, Quadros) - q0 == 30 && anotado(j, Linhas) - l0 == 30, "%u e %u interrupções em 30 quadros", anotado(j, Quadros) - q0, anotado(j, Linhas) - l0);
        CONFERE(std::abs((anotado(j, Relogio) - t0) / (26874100.0 / 128) - 30 / j.n->av().fps) < 0.002, "o relógio andou %u em 30 quadros", anotado(j, Relogio) - t0);
        CONFERE(anotado(j, Arm) - a0 > 100000 && anotado(j, Escravo) - e0 > 500000, "o 68000 contou %u e o outro SH-2, %u", anotado(j, Arm) - a0, anotado(j, Escravo) - e0);
        // Cada botão, no lugar dele do controle
        static const std::pair<int, uint32_t> ordem[13] = {{rhemu::BotaoB, 0x400}, {rhemu::BotaoA, 0x100}, {rhemu::BotaoR, 0x200}, {rhemu::BotaoY, 0x40}, {rhemu::BotaoX, 0x20}, {rhemu::BotaoL, 0x10}, {rhemu::BotaoStart, 0x800},
                                                           {rhemu::BotaoCima, 0x1000}, {rhemu::BotaoBaixo, 0x2000}, {rhemu::BotaoEsquerda, 0x4000}, {rhemu::BotaoDireita, 0x8000}, {rhemu::BotaoL2, 8}, {rhemu::BotaoR2, 0x80}};
        for (const auto& [b, v] : ordem) {
            j.rodar(3, [&, x = b](int) { return 1u << x; });
            CONFERE(anotado(j, Teclas) == v, "botão %d: %x, esperava %x", b, anotado(j, Teclas), v);
        }
        rhemu::Entrada an;
        an.jogador[0].analogico[0][0] = -32768, an.jogador[0].analogico[0][1] = 32767;
        for (int k = 0; k < 3; k++) j.n->definir_entrada(an), j.n->rodar_quadro(j.c);
        CONFERE(anotado(j, Teclas) == 0x6000 && anotado(j, Eixos) == 0, "o analógico no controle comum: %x, eixos %x", anotado(j, Teclas), anotado(j, Eixos));
        // R escolheu a cena 0 (nenhum outro botão). Trocar de cena com o jogo andando: B, Y e X = 0, 2 e 3
        const uint32_t treze = 1u << rhemu::BotaoB | 1u << rhemu::BotaoY | 1u << rhemu::BotaoX;
        j.rodar(3, [&](int) { return treze; }), j.rodar(8, [&](int) { return treze | 1u << rhemu::BotaoR2; }), j.rodar(3);
        CONFERE(anotado(j, Cena) == 13, "pedi a cena 13 e veio a %u", anotado(j, Cena));
        // Som: 441 Hz em 8 bits à esquerda e 882 Hz em 16 bits à direita
        Lados mudo, som, depois;
        aperta(j, j.c, 0, 60), aperta(j, mudo, 0, 10), aperta(j, j.c, 1u << rhemu::BotaoL2, 6);
        aperta(j, som, 1u << rhemu::BotaoL2, 60), aperta(j, j.c, 0, 10), aperta(j, depois, 0, 10);
        CONFERE(mudo.rms(0) < 1 && mudo.rms(1) < 1 && depois.rms(0) < 1 && depois.rms(1) < 1, "som sem nada tocando: %.0f %.0f %.0f %.0f", mudo.rms(0), mudo.rms(1), depois.rms(0), depois.rms(1));
        CONFERE(som.rms(0) > 1000 && som.rms(1) > 1000, "som fraco: %.0f e %.0f", som.rms(0), som.rms(1));
        CONFERE(std::abs(som.hz(0) - 441) < 3 && std::abs(som.hz(1) - 882) < 3, "altura: %.1f e %.1f Hz", som.hz(0), som.hz(1));
        CONFERE(std::abs(double(som.n) / 44100 - 60 / j.n->av().fps) < 0.02, "%.3f s de som em 60 quadros", double(som.n) / 44100);
        // Save: o programa grava 300 bytes pelas chamadas da BIOS; aberto de novo com a mesma memória, lê o que gravou
        const auto s = j.n->memoria_save();
        CONFERE(s.size() >= 0x8000 && !std::memcmp(s.data(), "BackUpRam Format", 16), "save: %zu bytes", s.size());
        CONFERE(anotado(j, Antes) == 0 && anotado(j, Depois) > 0xFFFF, "save: antes %x, depois %x", anotado(j, Antes), anotado(j, Depois));
        save.assign(s.begin(), s.end());
        // Estado salvo, com som tocando e o quadro sendo desenhado
        conferir_estado(j, 6, [](int k) { return 1u << rhemu::BotaoL2 | (k & 1 ? 1u << rhemu::BotaoCima : 0); });
        std::vector<uint8_t> d;
        j.n->salvar_estado(d);
        d.resize(d.size() - 1);
        CONFERE(!j.n->carregar_estado(d), "aceitou um estado cortado");
        // Outra vez, com o save de antes e o controle 3D
        Jogo b;
        Opcoes op3 = op;
        op3.back().second = "3d";
        if (!b.abrir("saturn", jogo, op3)) return;
        const auto m = b.n->memoria_save();
        std::copy_n(save.begin(), std::min(save.size(), m.size()), m.begin());
        if (!esperar(b)) return;
        CONFERE(anotado(b, Antes) == 0x0108272E, "o save não voltou: %x", anotado(b, Antes));
        rhemu::Entrada e;
        e.jogador[0].analogico[0][0] = 32767, e.jogador[0].analogico[0][1] = -32768, e.jogador[0].botoes = 1u << rhemu::BotaoL2;
        for (int k = 0; k < 3; k++) b.n->definir_entrada(e), b.n->rodar_quadro(b.c);
        CONFERE(anotado(b, Eixos) == 0xFF0000FF, "analógico para cima e para a direita, com L: %x", anotado(b, Eixos));
        CONFERE(anotado(b, Teclas) & 8, "o L do controle 3D também é botão: %x", anotado(b, Teclas));
    }
    std::printf("saturn: console conferido\n");
}

void disco(const std::string& tmp) {
    gravar_cue(tmp);
    gravar(tmp, "teste.iso", sat_disco::dados()), gravar(tmp, "teste.chd", dc_disco::de_base64(kChdSat, std::size(kChdSat)));
    const uint32_t certo = sat_disco::conta(sat_disco::arquivo());
    for (const char* nome : {"teste.cue", "teste.chd", "teste.iso"}) {
        const bool com_musica = std::string(nome) != "teste.iso";
        Jogo j;
        if (!j.abrir("saturn", tmp + "/" + nome, {{"video3d", "processador"}, {"bios", "livre"}}) || !esperar(j)) return;
        CONFERE(anotado(j, DiscoPio) == certo && anotado(j, DiscoDma) == certo, "%s: o arquivo veio %x pela porta e %x por DMA; o certo é %x", nome, anotado(j, DiscoPio), anotado(j, DiscoDma), certo);
        if (!com_musica) { CONFERE(anotado(j, Toc) == 0xFFFFFFFF, "%s: faixa 2 em %x", nome, anotado(j, Toc)); continue; }
        CONFERE(anotado(j, Toc) == (0x01u << 24 | (sat_disco::kLba2 + 150)), "%s: a faixa 2 começa em %x", nome, anotado(j, Toc));
        Lados mudo, som, depois;
        aperta(j, mudo, 0, 10), aperta(j, j.c, 1u << rhemu::BotaoBaixo, 90), aperta(j, som, 1u << rhemu::BotaoBaixo, 60);
        aperta(j, j.c, 0, 20), aperta(j, depois, 0, 10);
        CONFERE(mudo.rms(0) < 1 && depois.rms(0) < 1 && som.rms(1) < 1, "%s: som fora de hora: %.0f, %.0f e %.0f", nome, mudo.rms(0), depois.rms(0), som.rms(1));
        CONFERE(som.rms(0) > 1000 && std::abs(som.hz(0) - 735) < 3, "%s: a música saiu com volume %.0f a %.1f Hz", nome, som.rms(0), som.hz(0));
        std::vector<uint8_t> e;
        CONFERE(j.n->salvar_estado(e) && j.n->carregar_estado(e), "%s: estado salvo", nome);
    }
    // A região sai do disco: com E, o console é europeu, a 50 quadros
    Jogo e;
    if (e.abrir("saturn", gravar_cue(tmp + "/pal", 0, 'E'), {{"video3d", "processador"}, {"bios", "livre"}}) && esperar(e)) CONFERE(std::abs(e.n->av().fps - 50) < 0.1, "disco europeu a %.2f quadros", e.n->av().fps);
    // O que não é jogo é recusado com o motivo
    std::string erro;
    auto n = rhemu::abrir_nucleo("saturn", {}, erro);
    gravar(tmp, "vazio.iso", Bytes(40 * 2048));
    CONFERE(n && !n->carregar_jogo(tmp + "/vazio.iso", erro) && erro.find("Saturn") != erro.npos, "disco vazio: \"%s\"", erro.c_str());
    std::printf("saturn: discos conferidos\n");
}
void comparar(const std::string& tmp, int parte, int de) {
    int n = 0;
    for (int c = parte; c < kCenas; c += de, n++) {
        Jogo j;
        if (!j.abrir("saturn", gravar_cue(pasta(tmp, parte), c), {{"video3d", "processador"}, {"bios", "livre"}, {"comparar", "1"}}) || !esperar(j)) return;
        j.rodar(4);
        CONFERE(j.n->parada().empty(), "cena %d: %s", c, j.n->parada().c_str());
    }
    std::printf("saturn: %d cenas comparadas\n", n);
}
}  // namespace

// O cartucho de ROM (D-388): lido, repetido, por DMA e com código dentro; nas duas ordens de bytes; sem o arquivo o jogo abre e avisa.
void cartucho(const std::string& tmp) {
    std::vector<uint8_t> rom(0x200000);
    for (size_t k = 0; k < rom.size(); k++) rom[k] = (uint8_t)(k * 7 + (k >> 8) * 13);
    const uint8_t dobro[8] = {0x34, 0x4C, 0x00, 0x0B, 0x60, 0x43, 0x00, 0x09};   // add r4,r4 / rts / mov r4,r0 / nop
    std::copy_n(dobro, 8, rom.begin() + 0x1000);
    for (size_t o = 0x2000; o < 0x2100; o += 4) rom[o] = 0, rom[o + 1] = 0x0B, rom[o + 2] = 0, rom[o + 3] = 9;   // o que um programa tem
    std::vector<uint8_t> trocada = rom;
    for (size_t k = 0; k < rom.size(); k += 2) std::swap(trocada[k], trocada[k + 1]);
    const auto w = [&](size_t o) { return (uint32_t)rom[o] << 24 | rom[o + 1] << 16 | rom[o + 2] << 8 | rom[o + 3]; };
    uint32_t soma = 0;
    for (size_t k = 0; k < 0x400; k += 4) soma = soma * 31 + w(0x100 + k);
    struct Caso { const char *serial, *onde; const std::vector<uint8_t>* rom; const char* cpu; };
    int n = 0;
    for (const Caso& c : {Caso{"T-3101G   ", "mpr-18811-mx.ic1", &rom, "tradutor"}, Caso{"T-13308G  ", "bios/mpr-19367-mx.bin", &trocada, "tradutor"}, Caso{"RH-TESTE  ", "teste.ic1", &rom, "interpretador"},
                          Caso{"MK-81088  ", "", &rom, "tradutor"}, Caso{"T-16103H  ", "", &rom, "tradutor"}}) {
        const std::string p = tmp + "/" + std::to_string(n++), jogo = gravar_cue(p, 0, 'U', kCartSat, c.serial);
        fs::create_directories(p + "/bios");
        if (*c.onde) gravar(p, c.onde, *c.rom);
        rhemu::Pastas pastas;
        pastas.bios = p + "/bios";
        while (!rhemu::tomar_aviso().empty()) {}
        Jogo j;
        if (!j.abrir("saturn", jogo, {{"cpu", c.cpu}, {"video3d", "processador"}, {"bios", "livre"}}, pastas) || !j.rodar(60)) { CONFERE(false, "%s não abriu", c.serial); continue; }
        const std::string aviso = rhemu::tomar_aviso();
        if (!*c.onde) {
            CONFERE(anotado(j, 0) == 0xFFFFFFFF && anotado(j, 4) == 0xFFFF, "%s sem cartucho: %08x, %x", c.serial, anotado(j, 0), anotado(j, 4));
            CONFERE((aviso.find("mpr-18811-mx.ic1") != std::string::npos) == (c.serial[0] == 'M'), "%s: aviso \"%s\"", c.serial, aviso.c_str());
            continue;
        }
        CONFERE(aviso.empty() && j.n->status().find("cartucho do jogo") != std::string::npos, "%s: %s", c.serial, j.n->status().c_str());
        CONFERE(anotado(j, 0) == w(0x10) && anotado(j, 1) == w(0x10) && anotado(j, 2) == w(0x10) && anotado(j, 5) == w(0x10), "%s: %08x %08x %08x %08x", c.serial, anotado(j, 0), anotado(j, 1), anotado(j, 2), anotado(j, 5));
        CONFERE(anotado(j, 3) == ((w(0x10) & 0xFFFF) << 16 | rom[0x13]) && anotado(j, 4) == 0xFFFF, "%s: %08x, %x", c.serial, anotado(j, 3), anotado(j, 4));
        CONFERE(anotado(j, 6) == soma, "%s: por DMA %08x, e não %08x", c.serial, anotado(j, 6), soma);
        CONFERE(anotado(j, 7) == 10 && anotado(j, 8) == 0x600D600D, "%s: a função do cartucho deu %u, fim %08x", c.serial, anotado(j, 7), anotado(j, 8));
        std::vector<uint8_t> e;
        CONFERE(j.n->salvar_estado(e) && j.rodar(5) && j.n->carregar_estado(e) && j.rodar(5) && e.size() < 8u << 20, "%s: estado de %zu bytes", c.serial, e.size());
    }
}

// A espera das memórias (D-392): RAM baixa, RAM alta, VDP1 e cartucho, cada uma fora do cache e pelo cache.
void espera(const std::string& tmp) {
    static constexpr uint32_t certo[4][8] = {{7, 0, 6, 0, 14, 0, 5, 0}, {14, 0, 6, 0, 28, 0, 10, 0}, {3, 3, 0, 0, 2, 2, 2, 2}, {10, 10, 0, 0, 4, 4, 4, 4}};
    static constexpr const char* tipo[4] = {"leitura de 16", "leitura de 32", "escrita de 16", "escrita de 32"};
    for (const char* cpu : {"tradutor", "interpretador"}) {
        Jogo j;
        if (!j.abrir("saturn", gravar_cue(tmp + "/" + cpu, 0, 'U', kEsperaSat), {{"cpu", cpu}, {"video3d", "processador"}, {"bios", "livre"}}) || !j.rodar(60)) return;
        CONFERE(anotado(j, 32) == 0x600D600D, "%s: o programa não terminou", cpu);
        for (int t = 0; t < 4; t++)
            for (int k = 0; k < 8; k++) CONFERE(anotado(j, t * 8 + k) == certo[t][k], "%s, %s, memória %d: %u ciclos, esperava %u", cpu, tipo[t], k, anotado(j, t * 8 + k), certo[t][k]);
    }
}

int main(int argc, char** argv) {
    if (const char* t = std::getenv("RHEMU_TESTE_VIDEO_THREAD")) rhemu::g3d::FilaVideo::de_fabrica = *t != '0';   // D-407
    const std::string modo = argc > 1 ? argv[1] : "", tmp = argc > 2 ? argv[2] : "tmp-sat", lista = argc > 3 ? argv[3] : "";
    int parte = 0, de = 1;
    bool lista_nova = false;
    for (int k = 3; k < argc; k++) {
        const std::string a = argv[k];
        if (a == "--parte" && k + 2 < argc) parte = std::atoi(argv[k + 1]), de = std::atoi(argv[k + 2]);
        if (a == "--gravar") lista_nova = true;
    }
    if (modo == "console") console(tmp, lista);   // o terceiro argumento escolhe um processador só
    else if (modo == "disco") disco(tmp);
    else if (modo == "cartucho") cartucho(tmp);
    else if (modo == "espera") espera(tmp);
    else if (modo == "cue") gravar_cue(tmp);    // para o tools/gerar-teste-sat.sh embalar em .chd
    else if (modo == "cenas") cenas(tmp, lista, false, parte, de, lista_nova);
    else if (modo == "comparar") comparar(tmp, parte, de);
    else if (modo == "placa") {
#ifdef RHEMU_COM_EGL
        if (!placa_gl::contexto()) { std::printf("sem OpenGL 4.5 nesta máquina: pulado\n"); return 77; }
        if (argc > 4) placa_gl::pasta_dos_sombreadores = argv[4];
        rhemu::g3d::fabrica_computo_de_teste = placa_gl::computo_gl;
        cenas(tmp, lista, true, parte, de, lista_nova);
#else
        return 77;
#endif
    } else { std::printf("uso: teste_sat console|disco|cartucho|espera|cenas|placa|comparar ...\n"); return 2; }
    std::fprintf(lista_nova ? stderr : stdout, falhas ? "%d falha(s)\n" : "teste_sat: tudo certo\n", falhas);
    return falhas != 0;
}
