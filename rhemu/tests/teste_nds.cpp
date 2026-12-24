// RH-Emu — o Nintendo DS inteiro, pelo mesmo núcleo do app (Prompt 5 da v0.3, D-125 a D-128). A ROM de teste é nossa
// (tests/dados/nds.c, montada por tools/gerar-teste-nds.sh) e desenha cenas sorteadas com tudo o que o 2D e o 3D fazem.
//   console: botões, caneta, som, EEPROM, raiz e divisão, conversa entre os processadores, estado salvo e telas lado a lado;
//   cenas: as 72 cenas, conferidas pelo hash. Os hashes entraram depois de comparar cada tela com a de um emulador de referência;
//   placa: as mesmas, com o 3D no sombreador (OpenGL): a tela tem de ser igual;
//   comparar: o tradutor contra o interpretador, instrução por instrução.
// Uso: teste_nds <modo> <pasta temporária> [lista] [pasta src/core] [--parte k de] [--gravar]
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "consoles.hpp"
#include "dados/nds.hpp"
#ifdef RHEMU_COM_EGL
#include "placa_gl.hpp"
#endif

using namespace consoles;
namespace fs = std::filesystem;

namespace {
std::string gravar_rom(const std::string& pasta) {
    fs::create_directories(pasta);
    const std::string arq = pasta + "/teste.nds";
    std::ofstream(arq, std::ios::binary).write(reinterpret_cast<const char*>(kRomNds), sizeof kRomNds);
    return arq;
}
// O que a ROM anota, em 0x02300000
enum { Quadros, Quadros7, Teclas, CanetaX, CanetaY, CanetaZ, Cena, Antes, Depois = Antes + 2, Tocar = Depois + 2, Fifo, Raiz, Quoc };
uint32_t anotado(Jogo& j, int k) {
    uint32_t v;
    std::memcpy(&v, j.n->memoria_conquistas()[0].p + 0x300000 + 4 * k, 4);
    return v;
}
void escolher(Jogo& j, int cena) {   // solta tudo e segura R com o número da cena nos outros botões
    static const int no[7] = {rhemu::BotaoA, rhemu::BotaoB, rhemu::BotaoSelect, rhemu::BotaoStart, rhemu::BotaoDireita, rhemu::BotaoCima, rhemu::BotaoL};
    uint32_t b = 0;
    for (int k = 0; k < 7; k++) if (cena >> k & 1) b |= 1u << no[k];
    j.rodar(3);
    j.rodar(3, [&](int) { return b; });
    j.rodar(12, [&](int) { return b | 1u << rhemu::BotaoR; });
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
void cenas(const std::string& tmp, const std::string& arq, bool placa, int parte, int de, bool gravar) {
    const auto l = ler_lista(arq);
    int feitas = 0;
    for (int c = parte; c < kCenas; c += de) {
        if (placa && c < 32) continue;   // sem 3D
        Jogo j;   // um jogo novo por cena: uma falha não passa para a seguinte
        if (!j.abrir("nds", gravar_rom(tmp), {{"video3d", placa ? "placa" : "processador"}, {"bios", "livre"}})) return;
        j.rodar(6);
        escolher(j, c);
        CONFERE(anotado(j, Cena) == (uint32_t)c, "a ROM está na cena %u, e não na %d", anotado(j, Cena), c);
        CONFERE((j.n->status().find("OpenGL") != std::string::npos) == placa, "cena %d: %s", c, j.n->status().c_str());
        const std::string h = hex(j.c.hash());
        feitas++;
        ver(j.c, "nds-" + std::to_string(c));
        if (gravar) std::printf("%d %s\n", c, h.c_str());
        else CONFERE(h == l[(size_t)c], "cena %d: tela %s, esperava %s", c, h.c_str(), l[(size_t)c].c_str());
    }
    if (!gravar) std::printf("nds: %d cenas%s\n", feitas, placa ? " na placa" : "");
}

// Volume de um dos lados, para conferir que cada voz sai do seu.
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
};

void console(const std::string& tmp, const std::string& so) {
    for (const char* cpu : {"tradutor", "interpretador"}) {
        if (!so.empty() && so != cpu) continue;
        const std::string rom = gravar_rom(tmp);
        std::vector<uint8_t> save;
        Jogo j;
        if (!j.abrir("nds", rom, {{"cpu", cpu}, {"video3d", "processador"}, {"bios", "livre"}})) return;
        j.rodar(50);   // a ROM leva uns 15 quadros gravando a EEPROM
        CONFERE(j.c.l == 256 && j.c.a == 384, "tela de %u×%u", j.c.l, j.c.a);
        CONFERE(anotado(j, Raiz) == 0x11111111 && anotado(j, Quoc) == 0x5B0020, "raiz %x, divisão %x", anotado(j, Raiz), anotado(j, Quoc));
        CONFERE(anotado(j, Quadros) >= 8 && anotado(j, Quadros7) >= 40, "quadros: %u no ARM9 e %u no ARM7", anotado(j, Quadros), anotado(j, Quadros7));
        CONFERE(anotado(j, Fifo) != 0, "nada na fila entre os processadores");
        CONFERE(anotado(j, Teclas) == 0, "teclas sem ninguém apertar: %x", anotado(j, Teclas));
        const auto aperta = [&](rhemu::Saida& s, uint32_t b, int q) {
            rhemu::Entrada n;
            n.jogador[0].botoes = b;
            for (int k = 0; k < q; k++) j.n->definir_entrada(n), j.n->rodar_quadro(s);
        };
        Lados mudo, som;
        aperta(mudo, 0, 10);
        // Cada botão, no lugar dele do DS (bits 0–9 do KEYINPUT, 10 e 11 = X e Y, 12 = caneta)
        static const int ordem[12] = {rhemu::BotaoA, rhemu::BotaoB, rhemu::BotaoSelect, rhemu::BotaoStart, rhemu::BotaoDireita, rhemu::BotaoEsquerda,
                                      rhemu::BotaoCima, rhemu::BotaoBaixo, rhemu::BotaoR, rhemu::BotaoL, rhemu::BotaoX, rhemu::BotaoY};
        for (int k = 0; k < 12; k++) {
            j.rodar(3, [&](int) { return 1u << ordem[k]; });
            CONFERE(anotado(j, Teclas) == 1u << k, "botão %d: teclas %x", k, anotado(j, Teclas));
        }
        j.rodar(3);
        // Caneta: o cursor anda pelo analógico direito e o R3 encosta
        rhemu::Entrada e;
        e.jogador[0].botoes = 1u << rhemu::BotaoR3;
        const auto pega = [&] { for (int k = 0; k < 3; k++) j.n->definir_entrada(e), j.n->rodar_quadro(j.c); };
        pega();
        const uint32_t x0 = anotado(j, CanetaX), y0 = anotado(j, CanetaY);
        CONFERE((anotado(j, Teclas) & 0x1000) == 0x1000 || anotado(j, Teclas) == 0, "caneta: teclas %x", anotado(j, Teclas));
        CONFERE(x0 > 100 && x0 < 4000 && y0 > 100 && y0 < 4000, "caneta em %u, %u", x0, y0);
        e.jogador[0].analogico[1][0] = 32767, e.jogador[0].analogico[1][1] = -32768;
        pega(), pega();
        CONFERE(anotado(j, CanetaX) > x0 && anotado(j, CanetaY) < y0, "a caneta não andou: %u, %u → %u, %u", x0, y0, anotado(j, CanetaX), anotado(j, CanetaY));
        j.rodar(3);
        // O dedo na tela de toque vale direto na tela de baixo, e só nela
        rhemu::Entrada dedo;
        dedo.jogador[0].toque[0] = 16384, dedo.jogador[0].toque[1] = 8000;
        for (int k = 0; k < 3; k++) j.n->definir_entrada(dedo), j.n->rodar_quadro(j.c);
        CONFERE(anotado(j, CanetaX) == 0, "o dedo na tela de cima valeu como caneta: %u", anotado(j, CanetaX));
        dedo.jogador[0].toque[1] = 24576;
        for (int k = 0; k < 3; k++) j.n->definir_entrada(dedo), j.n->rodar_quadro(j.c);
        CONFERE(std::abs((int)anotado(j, CanetaX) - 2048) < 40 && std::abs((int)anotado(j, CanetaY) - 1536) < 40, "dedo no meio da tela de baixo: %u, %u", anotado(j, CanetaX), anotado(j, CanetaY));
        j.rodar(3);
        CONFERE(anotado(j, CanetaX) == 0, "a caneta não saiu da tela: %u", anotado(j, CanetaX));
        // Som: com R na cena 0, uma amostra em laço à esquerda e a onda quadrada de 440 Hz à direita
        aperta(j.c, 0, 3), aperta(j.c, 1u << rhemu::BotaoR, 5), aperta(som, 1u << rhemu::BotaoR, 60);
        CONFERE(mudo.rms(0) < 50 && mudo.rms(1) < 50, "som sem nada tocando: %.0f e %.0f", mudo.rms(0), mudo.rms(1));
        CONFERE(som.rms(0) > 500 && som.rms(1) > 500, "som fraco: %.0f e %.0f", som.rms(0), som.rms(1));
        const double seg = double(som.n) / j.n->av().taxa_audio;
        CONFERE(std::abs(seg - 60 / j.n->av().fps) < 0.02, "%.3f s de som em 60 quadros", seg);
        // EEPROM: a ROM grava 0xA0 + 3k em 0x140; aberta de novo com o mesmo save, lê o que gravou
        const auto s = j.n->memoria_save();
        CONFERE(s.size() >= 0x148 && s[0x140] == 0xA0 && s[0x141] == 0xA3 && s[0x142] == 0xA6, "save: %zu bytes, %02x %02x", s.size(), s.size() > 0x141 ? s[0x140] : 0, s.size() > 0x141 ? s[0x141] : 0);
        CONFERE((anotado(j, Antes) & 0xFF) != 0xA0 && (anotado(j, Depois) & 0xFFFFFF) == 0xA6A3A0, "EEPROM: antes %x, depois %x", anotado(j, Antes), anotado(j, Depois));
        save.assign(s.begin(), s.end());
        // Estado salvo, com som e 3D
        j.rodar(120);   // o cursor da caneta some
        escolher(j, 33);
        conferir_estado(j, 6);
        std::vector<uint8_t> d;
        j.n->salvar_estado(d);
        d.resize(d.size() - 1);
        CONFERE(!j.n->carregar_estado(d), "aceitou um estado cortado");
        const std::vector<uint32_t> alta = j.c.tela;
        // Lado a lado, com o save de antes: as mesmas duas metades
        Jogo b;
        if (!b.abrir("nds", rom, {{"cpu", cpu}, {"video3d", "processador"}, {"bios", "livre"}, {"telas", "lado"}})) return;
        const auto m = b.n->memoria_save();
        std::copy_n(save.begin(), std::min(save.size(), m.size()), m.begin());
        b.rodar(50);
        CONFERE((anotado(b, Antes) & 0xFFFFFF) == 0xA6A3A0, "o save não voltou: %x", anotado(b, Antes));
        CONFERE(b.c.l == 512 && b.c.a == 192, "lado a lado: %u×%u", b.c.l, b.c.a);
        escolher(b, 33);
        int erradas = 0;
        for (size_t y = 0; y < 192; y++) for (size_t x = 0; x < 256; x++) erradas += b.c.tela[y * 512 + x] != alta[y * 256 + x] || b.c.tela[y * 512 + 256 + x] != alta[(192 + y) * 256 + x];
        CONFERE(!erradas, "lado a lado: %d pixels diferentes", erradas);
    }
    std::printf("nds: console conferido\n");
}
void comparar(const std::string& tmp, int parte, int de) {
    int n = 0;
    for (int c = parte; c < kCenas; c += de, n++) {
        Jogo j;
        if (!j.abrir("nds", gravar_rom(tmp), {{"video3d", "processador"}, {"bios", "livre"}, {"comparar", "1"}})) return;
        j.rodar(6);
        escolher(j, c);
        CONFERE(j.n->parada().empty(), "cena %d: %s", c, j.n->parada().c_str());
    }
    std::printf("nds: %d cenas comparadas\n", n);
}
}  // namespace

int main(int argc, char** argv) {
    const std::string modo = argc > 1 ? argv[1] : "", tmp = argc > 2 ? argv[2] : "tmp-nds", lista = argc > 3 ? argv[3] : "";
    int parte = 0, de = 1;
    bool gravar = false;
    for (int k = 3; k < argc; k++) {
        const std::string a = argv[k];
        if (a == "--parte" && k + 2 < argc) parte = std::atoi(argv[k + 1]), de = std::atoi(argv[k + 2]);
        if (a == "--gravar") gravar = true;
    }
    if (modo == "console") console(tmp, lista);   // o terceiro argumento escolhe um processador só
    else if (modo == "cenas") cenas(tmp, lista, false, parte, de, gravar);
    else if (modo == "comparar") comparar(tmp, parte, de);
    else if (modo == "placa") {
#ifdef RHEMU_COM_EGL
        if (!placa_gl::contexto()) { std::printf("sem OpenGL 4.5 nesta máquina: pulado\n"); return 77; }
        if (argc > 4) placa_gl::pasta_dos_sombreadores = argv[4];
        rhemu::g3d::fabrica_computo_de_teste = placa_gl::computo_gl;
        cenas(tmp, lista, true, parte, de, gravar);
#else
        return 77;
#endif
    } else { std::printf("uso: teste_nds console|cenas|placa|comparar ...\n"); return 2; }
    std::fprintf(gravar ? stderr : stdout, falhas ? "%d falha(s)\n" : "teste_nds: tudo certo\n", falhas);
    return falhas != 0;
}
