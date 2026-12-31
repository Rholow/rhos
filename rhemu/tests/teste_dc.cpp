// RH-Emu — o Dreamcast inteiro, pelo mesmo núcleo do app (Prompt 5 da v0.3, D-129 a D-132). O programa de teste é nosso
// (tests/dados/dc.c, montado por tools/gerar-teste-dc.sh) e desenha cenas sorteadas com o que o PowerVR2 faz.
//   console: botões, gatilhos, analógico, VMU, som, ARM7, interrupção, relógio e estado salvo;
//   disco: .gdi, .cue, .chd e .iso, lidos pelas chamadas da BIOS (pela porta e por DMA), e a música do disco;
//   cenas: as 72 cenas, conferidas pelo hash. Os hashes entraram depois de comparar cada tela com a de um emulador de referência;
//   placa: as mesmas, com o desenho no sombreador (OpenGL): a tela tem de ser igual;
//   comparar: o tradutor contra o interpretador, instrução por instrução.
// Uso: teste_dc <modo> <pasta temporária> [lista] [pasta src/core] [--parte k de] [--gravar]
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "../src/core/g3d/fila_video.hpp"
#include "consoles.hpp"
#include "dados/dc-chd.hpp"
#include "dados/dc-mmu.hpp"
#include "dc_disco.hpp"
#ifdef RHEMU_COM_EGL
#include "placa_gl.hpp"
#endif

using namespace consoles;
namespace fs = std::filesystem;

namespace {
using Bytes = dc_disco::Bytes;
using dc_disco::gravar;
using dc_disco::texto;
std::string programa(const std::string& tmp) { return gravar(tmp, "teste.elf", dc_disco::elf()); }

// O que o programa anota, em 0x8C200000
enum { Quadros, Teclas, Eixos, Cena, Antes, Depois, Arm, DiscoPio, DiscoDma, Toc, Relogio, Unidade, Pronto, RegPio, RegDma, RegToc, RegErro, RegModo, RegEstado };
uint32_t anotado(Jogo& j, int k) {
    uint32_t v;
    std::memcpy(&v, j.n->memoria_conquistas()[0].p + 0x200000 + 4 * k, 4);
    return v;
}
bool esperar(Jogo& j) {   // até a primeira tela
    for (int k = 0; k < 400 && !anotado(j, Pronto); k++) if (!j.rodar(1)) return false;
    CONFERE(anotado(j, Pronto), "o programa não ficou pronto");
    return anotado(j, Pronto) != 0;
}
// Segura o gatilho direito com o número da cena nos outros botões, até ela estar na tela.
void escolher(Jogo& j, int cena) {
    static const int no[7] = {rhemu::BotaoB, rhemu::BotaoA, rhemu::BotaoY, rhemu::BotaoX, rhemu::BotaoStart, rhemu::BotaoCima, rhemu::BotaoEsquerda};
    uint32_t b = 0;
    for (int k = 0; k < 7; k++) if (cena >> k & 1) b |= 1u << no[k];
    j.rodar(3, [&](int) { return b; });
    j.rodar(8, [&](int) { return b | 1u << rhemu::BotaoR2; });
    j.rodar(4);
}
std::string hex(uint64_t v) {
    char b[20];
    std::snprintf(b, sizeof b, "%016llx", (unsigned long long)v);
    return b;
}
constexpr int kCenas = 72;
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
        if (!j.abrir("dc", programa(tmp), {{"video3d", placa ? "placa" : "processador"}, {"bios", "livre"}, {"cabo", "vga"}}) || !esperar(j)) return;
        escolher(j, c);
        CONFERE(anotado(j, Cena) == (uint32_t)c, "o programa está na cena %u, e não na %d", anotado(j, Cena), c);
        CONFERE((j.n->status().find("OpenGL") != std::string::npos) == placa, "cena %d: %s", c, j.n->status().c_str());
        const std::string h = hex(j.c.hash());
        feitas++;
        ver(j.c, "dc-" + std::to_string(c));
        if (gravar_lista) std::printf("%d %s\n", c, h.c_str());
        else CONFERE(h == l[(size_t)c], "cena %d: tela %s, esperava %s", c, h.c_str(), l[(size_t)c].c_str());
    }
    if (!gravar_lista) std::printf("dc: %d cenas%s\n", feitas, placa ? " na placa" : "");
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
        const Opcoes op = {{"cpu", cpu}, {"video3d", "processador"}, {"bios", "livre"}};
        if (!j.abrir("dc", programa(tmp), op) || !esperar(j)) return;
        j.rodar(3);
        CONFERE(j.c.l == 640 && j.c.a == 480, "tela de %u×%u", j.c.l, j.c.a);
        CONFERE(anotado(j, Teclas) == 0 && (anotado(j, Eixos) & 0xFFFF) == 0 && anotado(j, Eixos) >> 16 == 0x8080, "sem ninguém apertar: %x, eixos %x", anotado(j, Teclas), anotado(j, Eixos));
        // Uma interrupção por quadro, o relógio a 12,5 MHz e o ARM7 andando
        const uint32_t q0 = anotado(j, Quadros), t0 = anotado(j, Relogio), a0 = anotado(j, Arm);
        j.rodar(30);
        CONFERE(anotado(j, Quadros) - q0 == 30, "%u interrupções em 30 quadros", anotado(j, Quadros) - q0);
        CONFERE(std::abs((anotado(j, Relogio) - t0) / 12.5e6 - 30 / j.n->av().fps) < 0.002, "o relógio andou %u em 30 quadros", anotado(j, Relogio) - t0);
        CONFERE(anotado(j, Arm) - a0 > 100000, "o ARM7 contou %u", anotado(j, Arm) - a0);
        // Cada botão, no lugar dele do controle: B, A, Start, Cima, Baixo, Esquerda, Direita, Y, X
        static const std::pair<int, uint32_t> ordem[9] = {{rhemu::BotaoA, 2}, {rhemu::BotaoB, 4}, {rhemu::BotaoStart, 8}, {rhemu::BotaoCima, 0x10}, {rhemu::BotaoBaixo, 0x20},
                                                          {rhemu::BotaoEsquerda, 0x40}, {rhemu::BotaoDireita, 0x80}, {rhemu::BotaoX, 0x200}, {rhemu::BotaoY, 0x400}};
        for (const auto& [b, v] : ordem) {
            j.rodar(3, [&, x = b](int) { return 1u << x; });
            CONFERE(anotado(j, Teclas) == v, "botão %d: %x, esperava %x", b, anotado(j, Teclas), v);
        }
        rhemu::Entrada e;
        e.jogador[0].analogico[0][0] = 32767, e.jogador[0].analogico[0][1] = -32768;
        for (int k = 0; k < 3; k++) j.n->definir_entrada(e), j.n->rodar_quadro(j.c);
        CONFERE(anotado(j, Eixos) == 0x00FF0000, "analógico para cima e para a direita: %x", anotado(j, Eixos));
        // Som: com o gatilho esquerdo, 441 Hz em 8 bits à esquerda e 882 Hz em 16 bits à direita
        Lados mudo, som, depois;
        aperta(j, mudo, 0, 10), aperta(j, j.c, 1u << rhemu::BotaoL2, 6);
        CONFERE(anotado(j, Eixos) >> 8 == 0x8080FF, "gatilho esquerdo: %x", anotado(j, Eixos));
        aperta(j, som, 1u << rhemu::BotaoL2, 60), aperta(j, j.c, 0, 10), aperta(j, depois, 0, 10);
        CONFERE(mudo.rms(0) < 1 && mudo.rms(1) < 1 && depois.rms(0) < 1 && depois.rms(1) < 1, "som sem nada tocando: %.0f %.0f %.0f %.0f", mudo.rms(0), mudo.rms(1), depois.rms(0), depois.rms(1));
        CONFERE(som.rms(0) > 2000 && som.rms(1) > 2000, "som fraco: %.0f e %.0f", som.rms(0), som.rms(1));
        CONFERE(std::abs(som.hz(0) - 441) < 3 && std::abs(som.hz(1) - 882) < 3, "altura: %.1f e %.1f Hz", som.hz(0), som.hz(1));
        CONFERE(std::abs(double(som.n) / 44100 - 60 / j.n->av().fps) < 0.02, "%.3f s de som em 60 quadros", double(som.n) / 44100);
        // VMU: o programa grava o bloco 100; aberto de novo com o mesmo save, lê o que gravou
        const auto s = j.n->memoria_save();
        CONFERE(s.size() >= 0x20000 && s[100 * 512] == 0 && s[100 * 512 + 1] == 1 && s[100 * 512 + 510] == 0xFF, "VMU: %zu bytes, %02x %02x %02x", s.size(), s[100 * 512], s[100 * 512 + 1], s[100 * 512 + 510]);
        CONFERE(anotado(j, Antes) == 0 && anotado(j, Depois) != 0, "VMU: antes %x, depois %x", anotado(j, Antes), anotado(j, Depois));
        save.assign(s.begin(), s.end());
        // Estado salvo, com som tocando e o quadro sendo desenhado
        escolher(j, 5);
        conferir_estado(j, 6, [](int k) { return 1u << rhemu::BotaoL2 | (k & 1 ? 1u << rhemu::BotaoCima : 0); });
        std::vector<uint8_t> d;
        j.n->salvar_estado(d);
        d.resize(d.size() - 1);
        CONFERE(!j.n->carregar_estado(d), "aceitou um estado cortado");
        Jogo b;
        if (!b.abrir("dc", programa(tmp), op)) return;
        const auto m = b.n->memoria_save();
        std::copy_n(save.begin(), std::min(save.size(), m.size()), m.begin());
        if (!esperar(b)) return;
        CONFERE(anotado(b, Antes) == 0x03020100, "a VMU não voltou: %x", anotado(b, Antes));
    }
    std::printf("dc: console conferido\n");
}

void disco(const std::string& tmp) {
    dc_disco::gravar_gdi(tmp);
    gravar(tmp, "teste.iso", dc_disco::dados(0, false)), gravar(tmp, "teste.chd", dc_disco::de_base64(kChdDc, std::size(kChdDc)));
    // O mesmo GD-ROM como o Redump grava: um .cue com as duas áreas
    gravar(tmp, "cue1.bin", dc_disco::cru(dc_disco::faixa1(), 0));
    Bytes pausa(150 * 2352);
    const Bytes m = dc_disco::musica();
    pausa.insert(pausa.end(), m.begin(), m.end());
    gravar(tmp, "cue2.bin", pausa);
    gravar(tmp, "teste.cue", texto("REM SINGLE-DENSITY AREA\nFILE \"cue1.bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\nFILE \"cue2.bin\" BINARY\n  TRACK 02 AUDIO\n    INDEX 00 00:00:00\n    INDEX 01 00:02:00\n"
                                   "REM HIGH-DENSITY AREA\nFILE \"faixa03.bin\" BINARY\n  TRACK 03 MODE1/2352\n    INDEX 01 00:00:00\n"));
    const uint32_t certo = dc_disco::conta(dc_disco::arquivo());
    for (const char* nome : {"teste.gdi", "teste.cue", "teste.chd", "teste.iso"}) {
        const bool gd = std::string(nome) != "teste.iso";
        Jogo j;
        if (!j.abrir("dc", tmp + "/" + nome, {{"video3d", "processador"}, {"bios", "livre"}}) || !esperar(j)) return;
        CONFERE(anotado(j, DiscoPio) == certo && anotado(j, DiscoDma) == certo, "%s: o arquivo veio %x pela porta e %x por DMA; o certo é %x", nome, anotado(j, DiscoPio), anotado(j, DiscoDma), certo);
        CONFERE((anotado(j, Unidade) >> 8 & 0xFF) == (gd ? 0x80u : 0x10u), "%s: tipo do disco %x", nome, anotado(j, Unidade));
        // O mesmo sem a BIOS, pelos registradores do leitor (D-384)
        CONFERE(anotado(j, RegPio) == certo && anotado(j, RegDma) == certo, "%s, pelos registradores: %x pela porta e %x por DMA; o certo é %x", nome, anotado(j, RegPio), anotado(j, RegDma), certo);
        CONFERE(anotado(j, RegErro) == 0x10520 && anotado(j, RegModo) == 0x33332222, "%s: motivo do erro %x e modo %x", nome, anotado(j, RegErro), anotado(j, RegModo));
        CONFERE(anotado(j, RegEstado) == (gd ? 0x03418001u : 0x01411001u), "%s: estado do leitor %x", nome, anotado(j, RegEstado));
        if (!gd) continue;
        CONFERE(anotado(j, RegToc) == (0x5Eu << 24 | 0xB0u << 16 | 0x41), "%s: a faixa 3 começa em %x pelos registradores", nome, anotado(j, RegToc));
        CONFERE(anotado(j, Toc) == (0x41u << 24 | 45150), "%s: a faixa 3 começa em %x", nome, anotado(j, Toc));
        Lados mudo, som, depois;
        aperta(j, mudo, 0, 10), aperta(j, j.c, 1u << rhemu::BotaoBaixo, 60), aperta(j, som, 1u << rhemu::BotaoBaixo, 60);
        aperta(j, j.c, 0, 20), aperta(j, depois, 0, 10);
        CONFERE(mudo.rms(0) < 1 && depois.rms(0) < 1 && som.rms(1) < 1, "%s: som fora de hora: %.0f, %.0f e %.0f", nome, mudo.rms(0), depois.rms(0), som.rms(1));
        CONFERE(som.rms(0) > 2000 && std::abs(som.hz(0) - 735) < 3, "%s: a música saiu com volume %.0f a %.1f Hz", nome, som.rms(0), som.hz(0));
        std::vector<uint8_t> e;
        CONFERE(j.n->salvar_estado(e) && j.n->carregar_estado(e), "%s: estado salvo", nome);
    }
    // O que não é jogo é recusado com o motivo
    std::string erro;
    auto n = rhemu::abrir_nucleo("dc", {}, erro);
    gravar(tmp, "vazio.iso", Bytes(40 * 2048));
    CONFERE(n && !n->carregar_jogo(tmp + "/vazio.iso", erro) && erro.find("Dreamcast") != erro.npos, "disco vazio: \"%s\"", erro.c_str());
    std::printf("dc: discos conferidos\n");
}
void comparar(const std::string& tmp, int parte, int de) {
    int n = 0;
    for (int c = parte; c < kCenas; c += de, n++) {
        Jogo j;
        if (!j.abrir("dc", programa(tmp), {{"video3d", "processador"}, {"bios", "livre"}, {"comparar", "1"}}) || !esperar(j)) return;
        escolher(j, c);
        CONFERE(j.n->parada().empty(), "cena %d: %s", c, j.n->parada().c_str());
    }
    std::printf("dc: %d cenas comparadas\n", n);
}
}  // namespace

// D-383: a MMU do SH-4 (tests/dados/dc-mmu.c), como os jogos de Windows CE usam: no tradutor, no interpretador e um contra o outro.
void mmu(const std::string& tmp, const std::string& modo) {
    const std::string rom = gravar(tmp, "mmu.elf", dc_disco::elf(kProgramaDcMmu, sizeof kProgramaDcMmu));
    Opcoes op = {{"cpu", modo == "interpretador" ? modo : "tradutor"}, {"video3d", "processador"}, {"bios", "livre"}};
    if (modo == "comparar") op.push_back({"comparar", "1"});
    Jogo j;
    if (!j.abrir("dc", rom, op)) return;
    for (int k = 0; k < 60 && !anotado(j, 0); k++) {
        if (!j.rodar(1)) return;
        if (k == 0) { std::vector<uint8_t> e; CONFERE(j.n->salvar_estado(e) && j.n->carregar_estado(e), "estado com a MMU"); }
    }
    CONFERE(anotado(j, 0) == 1, "a MMU parou no meio: erros %08x, exceção %x em %08x, PC %08x", anotado(j, 1), anotado(j, 3), anotado(j, 4), anotado(j, 5));
    for (int k = 0; k < 32; k++) if (anotado(j, 1) >> k & 1) CONFERE(false, "MMU, conferência %d: %08x, esperava %08x", k, anotado(j, 16 + 2 * k), anotado(j, 17 + 2 * k));
    CONFERE(!anotado(j, 2) && !anotado(j, 3), "MMU: %x, exceção inesperada %x em %08x (PC %08x)", anotado(j, 2), anotado(j, 3), anotado(j, 4), anotado(j, 5));
    std::printf("dc: MMU conferida (%s)\n%s", modo.c_str(), j.n->status().c_str());
}

int main(int argc, char** argv) {
    if (const char* t = std::getenv("RHEMU_TESTE_VIDEO_THREAD")) rhemu::g3d::FilaVideo::de_fabrica = *t != '0';   // D-407
    const std::string modo = argc > 1 ? argv[1] : "", tmp = argc > 2 ? argv[2] : "tmp-dc", lista = argc > 3 ? argv[3] : "";
    int parte = 0, de = 1;
    bool lista_nova = false;
    for (int k = 3; k < argc; k++) {
        const std::string a = argv[k];
        if (a == "--parte" && k + 2 < argc) parte = std::atoi(argv[k + 1]), de = std::atoi(argv[k + 2]);
        if (a == "--gravar") lista_nova = true;
    }
    if (modo == "console") console(tmp, lista);   // o terceiro argumento escolhe um processador só
    else if (modo == "disco") disco(tmp);
    else if (modo == "mmu") mmu(tmp, lista);
    else if (modo == "gdi") dc_disco::gravar_gdi(tmp, false);    // para o tools/gerar-teste-dc.sh embalar em .chd (o chdman não entende as aspas)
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
    } else { std::printf("uso: teste_dc console|disco|cenas|placa|comparar ...\n"); return 2; }
    std::fprintf(lista_nova ? stderr : stdout, falhas ? "%d falha(s)\n" : "teste_dc: tudo certo\n", falhas);
    return falhas != 0;
}
