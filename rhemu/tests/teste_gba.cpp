// RH-Emu — teste do núcleo do Game Boy Advance (S4b, D-83): ARM7TDMI traduzido com vídeo, som, DMA e timers derivados
// do SkyEmu e a BIOS livre do Cult-of-GBA.
//  1. telas de ROMs livres com hash fixo, conferido ponto a ponto com o mGBA (D-83): gba-tests (paleta, texto, CPU,
//     memória, saves), 240p Test Suite e µCity Advance;
//  2. o vídeo sozinho: fundos afins, bitmap, mosaico, janelas, misturas e sprites girados;
//  3. EEPROM e relógio do cartucho (programa nosso, dados/gba-cartucho.c);
//  4. a CPU de referência e o modo de comparação dão os mesmos quadros; estado e cache em disco funcionam.
// Uso: teste_gba <pasta tests/externos> <pasta temporária> [rápido]
#include <cstdio>
#include <filesystem>

#include "../src/core/gba/ppu.hpp"
#include "consoles.hpp"
#include "dados/gba-cartucho.hpp"

using namespace consoles;
using rhemu::BotaoB;
using rhemu::BotaoBaixo;
using rhemu::BotaoDireita;
using rhemu::BotaoStart;

namespace {

std::string pasta;
bool rapido = false;

struct Tela { int quadro; uint64_t hash; };

uint32_t roteiro(int q) {
    if (q >= 100 && q % 90 < 6) return 1u << BotaoStart;
    if (q % 90 >= 30 && q % 90 < 36) return 1u << BotaoB;
    if (q % 90 >= 50 && q % 90 < 80) return 1u << (q % 180 < 90 ? BotaoDireita : BotaoBaixo);
    return 0;
}

void telas(const std::string& nome, std::initializer_list<Tela> t, const Opcoes& ops = {}, double rms_min = -1) {
    const std::string arq = pasta + "/" + nome;
    if (!tem(arq)) return;
    Jogo j;
    if (!j.abrir("gba", arq, ops)) return;
    for (const Tela& x : t) {
        if (!j.rodar(x.quadro - (int)j.quadros.size(), roteiro)) return;
        ver(j.c, std::filesystem::path(arq).stem().string() + "." + std::to_string(x.quadro));
        CONFERE(j.c.hash() == x.hash, "%s, quadro %d: tela %016llx, o certo é %016llx", nome.c_str(), x.quadro,
                (unsigned long long)j.c.hash(), (unsigned long long)x.hash);
    }
    if (rms_min >= 0) CONFERE(j.c.rms() > rms_min, "%s: som RMS %.0f", nome.c_str(), j.c.rms());
    std::printf("%s: %zu quadros, som RMS %.0f\n", nome.c_str(), j.quadros.size(), j.c.rms());
}

// Vídeo sem a CPU: memória cheia de números de uma sequência fixa e os registradores de cada modo.
void video() {
    static rhemu::gba::Ppu p;
    struct Caso { const char* nome; uint64_t hash; std::initializer_list<std::pair<uint16_t, uint16_t>> regs; };
    const Caso casos[] = {
        {"modo 0, janelas", 0x3fe809e22ac8c075, {{0x00, 0xFF00}, {0x08, 0x0400}, {0x0A, 0x4581}, {0x0C, 0x868A}, {0x0E, 0xC74F}, {0x10, 13}, {0x12, 77}, {0x18, 300}, {0x40, 0x20A0}, {0x42, 0xE040}, {0x44, 0x1080}, {0x46, 0x3090}, {0x48, 0x173B}, {0x4A, 0x2F1D}, {0x4C, 0x2131}, {0x50, 0x3FC1}, {0x52, 0x0C0A}}},
        {"modo 1, afim que se repete", 0x64dc3e380096dff1, {{0x00, 0x1741}, {0x08, 0x0040}, {0x0A, 0x0681}, {0x0C, 0xA90A}, {0x20, 0x00C0}, {0x22, 0xFFE0}, {0x24, 0x0030}, {0x26, 0x0123}, {0x28, 0x1234}, {0x2C, 0x4000}, {0x4C, 0x0043}, {0x50, 0x00BF}, {0x54, 7}}},
        {"modo 2, dois afins", 0x7217540bfd637e8c, {{0x00, 0x1C02}, {0x0C, 0x4204}, {0x0E, 0x2985}, {0x20, 0x0180}, {0x26, 0x0080}, {0x30, 0x0100}, {0x32, 0x0040}, {0x34, 0xFFC0}, {0x36, 0x0100}, {0x50, 0x2844}, {0x52, 0x0808}}},
        {"modo 4, escurecendo", 0x5e89958042b46331, {{0x00, 0x1414}, {0x0C, 0x0040}, {0x20, 0x0100}, {0x26, 0x0100}, {0x4C, 0x1122}, {0x50, 0x00D4}, {0x54, 5}}},
        {"modo 5, girado", 0x0b3220e7119a4554, {{0x00, 0x1405}, {0x20, 0x00B0}, {0x22, 0x0020}, {0x24, 0xFFE0}, {0x26, 0x00B0}}},
    };
    for (const Caso& c : casos) {
        p.reiniciar();
        uint32_t s = 0x2545F491;
        auto sorteio = [&] { return s ^= s << 13, s ^= s >> 17, s ^= s << 5; };
        for (uint8_t& b : p.e.pal) b = (uint8_t)sorteio();
        for (uint32_t k = 0; k < sizeof p.e.vram; k++) p.e.vram[k] = (sorteio() & 7) < 3 ? 0 : (uint8_t)(k * 7 + (k >> 6));
        for (uint8_t& b : p.e.oam) b = (uint8_t)sorteio();
        for (auto [r, v] : c.regs) p.escrever(r, v);
        for (int q = 0; q < 2; q++)
            for (int y = 0; y < 228; y++) {
                p.comecar_linha(y);
                if (y % 3 == 0) p.desenhar_ate(y);  // em trechos dá o mesmo que de uma vez
                p.fim_linha();
            }
        Captura t;
        rhemu::Quadro q{};
        q.pixels = p.tela(), q.largura = 240, q.altura = 160, q.passo = 960;
        t.video(q);
        ver(t, std::string("ppu ") + c.nome);
        CONFERE(t.hash() == c.hash, "vídeo, %s: %016llx, o certo é %016llx", c.nome, (unsigned long long)t.hash(), (unsigned long long)c.hash);
    }
}

void cartucho(const std::string& tmp) {
    std::filesystem::create_directories(tmp);
    const std::string arq = tmp + "/cartucho";
    if (FILE* f = std::fopen(arq.c_str(), "wb")) {
        std::fwrite(kGbaCartucho, 1, sizeof kGbaCartucho, f);
        std::fclose(f);
    }
    for (const char* cpu : {"tradutor", "interpretador"}) {
        Jogo j;
        if (!j.abrir("gba", arq, {{"cpu", cpu}})) return;
        j.rodar(3);
        auto s = j.n->memoria_save();
        CONFERE(s.size() == 0x2000, "EEPROM: %zu bytes", s.size());
        if (s.size() < 32) return;
        const uint8_t certo[8] = {0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF1};
        CONFERE(!std::memcmp(&s[8], certo, 8), "EEPROM (%s): gravação %02x %02x %02x", cpu, s[8], s[9], s[10]);
        CONFERE(!std::memcmp(&s[16], certo, 8), "EEPROM (%s): leitura %02x %02x %02x", cpu, s[16], s[17], s[18]);
        CONFERE(s[0] == 0xFF && s[32] == 0xFF, "EEPROM (%s): gravou no bloco errado", cpu);
        const uint8_t* h = &s[24];
        CONFERE(h[0] >= 0x24 && h[1] >= 1 && h[1] <= 0x12 && h[2] >= 1 && h[2] <= 0x31 && h[3] < 7 && h[4] < 0x24 && h[5] < 0x60 && h[6] < 0x60 && h[7] == 0x5A,
                "relógio (%s): %02x-%02x-%02x (%x) %02x:%02x:%02x %02x", cpu, h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7]);
    }
    std::filesystem::remove_all(tmp);
}

// Tradutor e referência dão os mesmos quadros; comparação sem diferença; estado.
void motores(const std::string& nome, int quadros, const Opcoes& ops = {}) {
    const std::string arq = pasta + "/" + nome;
    if (!tem(arq)) return;
    auto com = [&](const char* k, const char* v) {
        Opcoes o = ops;
        o.push_back({k, v});
        return o;
    };
    Jogo ref, trad, comp;
    if (!ref.abrir("gba", arq, com("cpu", "interpretador")) || !trad.abrir("gba", arq, ops) || !comp.abrir("gba", arq, com("comparar", "1"))) return;
    if (!ref.rodar(quadros, roteiro) || !trad.rodar(quadros, roteiro)) return;
    const int fora = fora_do_lugar(ref.quadros, trad.quadros, 1);
    if (!comp.rodar(quadros / 3, roteiro)) return;
    std::printf("%s: %d quadros, %d diferentes da CPU de referência; som RMS %.0f (%.0f)\n", nome.c_str(), quadros, fora, trad.c.rms(), ref.c.rms());
    CONFERE(fora * 50 <= quadros, "%s: %d de %d quadros diferentes da CPU de referência", nome.c_str(), fora, quadros);
    CONFERE(std::fabs(trad.c.rms() - ref.c.rms()) <= 0.05 * ref.c.rms() + 1, "%s: som diferente", nome.c_str());
    const double por_quadro = double(trad.c.amostras) / quadros;
    CONFERE(por_quadro > 540 && por_quadro < 552, "%s: amostras por quadro: %.1f", nome.c_str(), por_quadro);
    conferir_estado(trad, 40, roteiro);
}

void cache(const std::string& nome, const std::string& tmp) {
    const std::string arq = pasta + "/" + nome;
    if (!tem(arq)) return;
    std::filesystem::remove_all(tmp);
    std::vector<uint64_t> q[2];
    for (int v = 0; v < 2; v++) {
        Jogo j;
        if (!j.abrir("gba", arq, {{"cache", tmp}, {"thread", "1"}}) || !j.rodar(90)) return;
        q[v] = j.quadros;
        j.n->descarregar_jogo();
    }
    CONFERE(fora_do_lugar(q[0], q[1], 1) <= 1, "%s: quadros diferentes com o cache em disco", nome.c_str());
    std::filesystem::remove_all(tmp);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("uso: teste_gba <externos> <temporária> [rápido]\n");
        return 2;
    }
    pasta = argv[1];
    const std::string tmp = argv[2];
    rapido = argc > 3;
    video();
    cartucho(tmp + "-cartucho");
    const uint64_t passou = 0x5b38ad69a85f376b;  // "All tests passed"
    telas("gba-tests/shades.gba", {{10, 0x020966bd90c2cf31}});
    telas("gba-tests/stripes.gba", {{10, 0x733ce911582cd817}});
    telas("gba-tests/hello.gba", {{10, 0x25c66ef0dd1ba2cb}});
    for (const char* n : {"arm", "thumb", "memory", "bios", "none"}) telas(std::string("gba-tests/") + n + ".gba", {{60, passou}});
    // Flash: identificação, apagar, gravar e trocar de banco passam; o 006 pede uma escrita de 16 bits em endereço
    // ímpar do save, que nenhum jogo faz e o tradutor não distingue (D-83).
    for (const char* n : {"flash64", "flash128"}) telas(std::string("gba-tests/") + n + ".gba", {{60, 0x6b6ea09bb528814f}});
    telas("gba/240pee_mb.gba", {{60, 0xc68610c3ed41b6d4}, {120, 0xb42909b765d08c5c}, {300, 0xd0d7c0d366a967a6}, {600, 0xd6d7c487c1acc8db}});
    telas("gba/ucity-advance.gba", {{60, 0xb254bec0a8cff944}, {300, 0xf63b184241b41c28}}, {}, 500);
    motores("gba/240pee_mb.gba", rapido ? 150 : 400);
    motores("gba/ucity-advance.gba", rapido ? 150 : 400);
    cache("gba/ucity-advance.gba", tmp + "-cache");
    std::printf("%d falha(s)\n", falhas);
    return falhas ? 1 : 0;
}
