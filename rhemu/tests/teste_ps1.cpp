// RH-Emu — teste do núcleo do PlayStation (S4b, D-84): R3000A e GTE traduzidos com GPU, SPU, CD-ROM, MDEC e portas
// derivados do ares. A BIOS é a OpenBIOS baixada, no lugar da do dono, e a que vai dentro do app.
//  1. ps1-tests: a VRAM inteira com hash fixo, conferido ponto a ponto com as capturas do console que vêm junto
//     (D-84), e os testes que escrevem "pass" e "fail" pela BIOS;
//  2. um CD montado aqui (ps1_disco.hpp, com o programa dados/ps1-disco.c): partida pelo SYSTEM.CNF, dados por DMA e
//     pela porta, cartão de memória, controle, faixa de áudio e XA (com a frequência de cada tom);
//  3. a 240p Test Suite, imagem de CD de terceiros: telas fixas;
//  4. a CPU de referência e o modo de comparação dão os mesmos quadros; estado e cache em disco funcionam.
// Uso: teste_ps1 <pasta tests/externos> <pasta temporária> [rápido]
#include "externos.hpp"
#include <filesystem>

#include "consoles.hpp"
#include "dados/ps1-disco.hpp"
#include "ps1_disco.hpp"

namespace rhemu {
const uint16_t* vram_ps1(const Core& c);
}

using namespace consoles;
using rhemu::BotaoB;
using rhemu::BotaoBaixo;
using rhemu::BotaoStart;

namespace {

std::string pasta;
rhemu::Pastas pastas;
bool rapido = false;

struct Som final : rhemu::Saida {
    std::vector<int16_t> s;
    void video(const rhemu::Quadro&) override {}
    void audio(const int16_t* p, size_t n) override { s.insert(s.end(), p, p + 2 * n); }
};

// Força de um tom (Goertzel, 0 a 1 em relação à energia do trecho).
double tom(const std::vector<int16_t>& s, size_t ini, size_t n, int canal, double hz) {
    if (s.size() < 2 * (ini + n)) return 0;
    const double w = 2 * 3.14159265358979 * hz / 44100, c = 2 * std::cos(w);
    double a = 0, b = 0, e = 0;
    for (size_t k = 0; k < n; k++) {
        const double x = s[2 * (ini + k) + (size_t)canal], t = x + c * a - b;
        b = a, a = t, e += x * x;
    }
    return e > 0 ? (a * a + b * b - c * a * b) * 2 / (double(n) * e) : 0;
}

uint64_t hash_vram(const rhemu::Core& n, int l, int a) {
    const uint16_t* v = rhemu::vram_ps1(n);
    std::vector<uint16_t> t;
    for (int y = 0; y < a; y++)
        for (int x = 0; x < l; x++) t.push_back(v[y * 1024 + x] & 0x7FFF);
    return rhemu::xxh3(t.data(), t.size() * 2);
}

void vram(const std::string& nome, int quadros, uint64_t certo, int l = 1024, int a = 512) {
    const std::string arq = pasta + "/ps1/tests/" + nome + ".exe";
    if (!tem(arq)) return;
    Jogo j;
    if (!j.abrir("ps1", arq, {}, pastas) || !j.rodar(quadros)) return;
    ver(j.c, std::filesystem::path(arq).stem().string());
    const uint64_t h = hash_vram(*j.n, l, a);
    if (const char* p = std::getenv("VER_TELAS"))
        if (FILE* f = std::fopen((std::string(p) + "/" + std::filesystem::path(arq).stem().string() + ".vram").c_str(), "wb")) {
            std::fwrite(rhemu::vram_ps1(*j.n), 2, 1024 * 512, f);
            std::fclose(f);
        }
    std::printf("%s: vram %016llx\n", nome.c_str(), (unsigned long long)h);
    CONFERE(h == certo, "%s: VRAM %016llx, a certa é %016llx", nome.c_str(), (unsigned long long)h, (unsigned long long)certo);
}

int contar(const std::string& t, const char* p) {
    int n = 0;
    for (size_t o = 0; (o = t.find(p, o)) != t.npos; o++) n++;
    return n;
}

void escrito(const std::string& nome, int quadros, int passam) {
    const std::string arq = pasta + "/ps1/tests/" + nome + ".exe";
    if (!tem(arq)) return;
    Jogo j;
    if (!j.abrir("ps1", arq, {{"tty", "1"}}, pastas) || !j.rodar(quadros)) return;
    const std::string t = j.n->status();
    const int p = contar(t, "pass - "), f = contar(t, "fail - ");
    std::printf("%s: %d passaram, %d falharam\n", nome.c_str(), p, f);
    CONFERE(p == passam && f == 0, "%s: %d de %d passaram, %d falharam:\n%s", nome.c_str(), p, passam, f, t.c_str());
}

void disco(const std::string& tmp) {
    std::filesystem::remove_all(tmp);
    std::filesystem::create_directories(tmp);
    const auto exe = ps1_disco::exe_de(kPs1Disco, std::size(kPs1Disco), 0x80010000);
    char soma[16];
    std::snprintf(soma, sizeof soma, "%08x", ps1_disco::soma_certa());
    const std::string certo = std::string("disco proprio\ninit 2\nid 3\nid2 241\nfaixas 0102\nfaixa 2 em 0014\nfim em 0018\n"
                                          "parametro ruim 510\ndma ") + soma + "\nporta " + soma +
                              "\ncabecalho 02\ngrava cartao 000047\nle cartao 000047\ndiferentes 00\ncontrole 41ffff\n"
                              "toca 3\ntocando a faixa 02\npausa 2\nxa 3\npausa 2\nfim\n";
    for (bool dois : {false, true}) {  // um .bin só e um .bin por faixa
        if (rapido && dois) break;
        const std::string cue = ps1_disco::gravar(tmp, exe, dois);
        std::string erro;
        auto n = rhemu::abrir_nucleo("ps1", pastas, erro);
        if (!n) {
            CONFERE(false, "%s", erro.c_str());
            return;
        }
        n->definir_opcao("tty", "1");
        n->definir_opcao("controle", "digital");
        if (!n->carregar_jogo(cue, erro)) {
            CONFERE(false, "%s", erro.c_str());
            return;
        }
        Som s;
        size_t toca = 0, xa = 0;
        int q = 0;
        std::string t;
        for (; q < 1500 && t.find("\nfim\n") == t.npos; q++) {
            n->rodar_quadro(s);
            t = n->status();
            if (!toca && t.find("\ntoca ") != t.npos) toca = s.s.size() / 2;
            if (!xa && t.find("\nxa ") != t.npos) xa = s.s.size() / 2;
        }
        const size_t p = t.find("disco proprio");
        CONFERE(p != t.npos && t.substr(p) == certo, "%s: escreveu\n%s\no certo é\n%s", cue.c_str(), t.c_str(), certo.c_str());
        // 90 quadros de faixa e 100 de XA: meio segundo do fim de cada trecho
        const double f[4] = {tom(s.s, toca + 40000, 22050, 0, 441), tom(s.s, toca + 40000, 22050, 1, 882),
                             tom(s.s, xa + 45000, 22050, 0, 450), tom(s.s, xa + 45000, 22050, 1, 900)};
        std::printf("%s: %d quadros; tons da faixa %.3f %.3f, do XA %.3f %.3f\n", cue.c_str(), q, f[0], f[1], f[2], f[3]);
        for (double v : f) CONFERE(v > 0.97, "%s: tom fora: %.3f", cue.c_str(), v);
        auto m = n->memoria_save();
        CONFERE(m.size() == 128 * 1024 && m[0] == 'M' && m[1] == 'C', "cartão de memória sem formato");
        int ruins = 0;
        for (size_t k = 0; k < 128 && m.size() > 101 * 128; k++) ruins += m[100 * 128 + k] != (uint8_t)(k * 7 + 3);
        CONFERE(!ruins, "cartão de memória: %d bytes errados", ruins);
    }
    // Estado no meio da leitura e do som
    Jogo j;
    if (!j.abrir("ps1", tmp + "/teste.cue", {}, pastas) || !j.rodar(rapido ? 560 : 760)) return;
    conferir_estado(j, 60);
}

uint32_t roteiro(int q) {
    if (q < 500) return 0;
    if (q % 60 < 4) return 1u << (q % 120 < 60 ? BotaoBaixo : BotaoB);
    if (q % 300 >= 150 && q % 300 < 154) return 1u << BotaoStart;
    return 0;
}

const char* const k240p = "ps1/240p/240pTestSuitePS1-EMU.cue";

void telas240p() {
    const std::string arq = pasta + "/" + k240p;
    if (!tem(arq)) return;
    Jogo j;
    if (!j.abrir("ps1", arq, {}, pastas)) return;
    struct Tela { int quadro; uint64_t hash; };
    for (const Tela& x : {Tela{950, 0x8e6bad722fd330ff}, Tela{1100, 0x2f276c516b6d94ee}, Tela{1500, 0xc5c23900981b917a}}) {
        if (rapido && x.quadro > 950) break;
        if (!j.rodar(x.quadro - (int)j.quadros.size(), [](int q) { return q < 960 ? 0 : roteiro(q); })) return;
        ver(j.c, "240p." + std::to_string(x.quadro));
        CONFERE(j.c.hash() == x.hash, "240p, quadro %d: tela %016llx, o certo é %016llx", x.quadro,
                (unsigned long long)j.c.hash(), (unsigned long long)x.hash);
    }
}

// Tradutor e referência dão os mesmos quadros; comparação sem diferença.
void motores(const std::string& arq, int quadros, int comparados) {
    if (!tem(arq)) return;
    Jogo ref, trad, comp;
    if (!ref.abrir("ps1", arq, {{"cpu", "interpretador"}}, pastas) || !trad.abrir("ps1", arq, {}, pastas) ||
        !comp.abrir("ps1", arq, {{"comparar", "1"}}, pastas))
        return;
    if (!ref.rodar(quadros, roteiro) || !trad.rodar(quadros, roteiro) || !comp.rodar(comparados, roteiro)) return;
    const int fora = fora_do_lugar(ref.quadros, trad.quadros, 1);
    const std::string nome = std::filesystem::path(arq).filename().string();
    std::printf("%s: %d quadros, %d diferentes da CPU de referência; som RMS %.0f (%.0f)\n", nome.c_str(), quadros, fora, trad.c.rms(), ref.c.rms());
    CONFERE(fora * 50 <= quadros, "%s: %d de %d quadros diferentes da CPU de referência", nome.c_str(), fora, quadros);
    CONFERE(std::fabs(trad.c.rms() - ref.c.rms()) <= 0.05 * ref.c.rms() + 1, "%s: som diferente", nome.c_str());
    const double por_quadro = double(trad.c.amostras) / quadros;
    CONFERE(por_quadro > 734 && por_quadro < 740, "%s: amostras por quadro: %.1f", nome.c_str(), por_quadro);
}

void cache(const std::string& arq, const std::string& tmp) {
    if (!tem(arq)) return;
    std::filesystem::remove_all(tmp);
    std::vector<uint64_t> q[2];
    for (int v = 0; v < 2; v++) {
        Jogo j;
        if (!j.abrir("ps1", arq, {{"cache", tmp}, {"thread", "1"}}, pastas) || !j.rodar(200)) return;
        q[v] = j.quadros;
        j.n->descarregar_jogo();
    }
    CONFERE(fora_do_lugar(q[0], q[1], 1) <= 2, "quadros diferentes com o cache em disco");
    std::filesystem::remove_all(tmp);
}

// D-380: sem a BIOS do dono, o jogo abre com a OpenBIOS que vai dentro do app, e a imagem é a mesma.
void sem_bios() {
    const rhemu::Pastas antes = pastas;
    pastas.bios = pasta + "/ps1/240p";   // sem nenhuma BIOS
    std::string erro;
    auto n = rhemu::abrir_nucleo("ps1", pastas, erro);
    CONFERE(n && n->carregar_jogo(pasta + "/" + k240p, erro) && n->status().find("OpenBIOS (livre") != std::string::npos, "sem BIOS: \"%s\"", erro.c_str());
    vram("gpu/triangle/triangle", 300, 0x0c9e7529952c0851);
    vram("gpu/transparency/transparency", 300, 0x187c559b8f7a6b51, 320, 240);
    if (!rapido) vram("mdec/mdec-24bit", 300, 0x01c2b5e47170d2a5), escrito("spu/memory-transfer/memory-transfer", 400, 9);
    pastas = antes;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("uso: teste_ps1 <externos> <temporária> [rápido]\n");
        return 2;
    }
    pasta = argv[1];
    const std::string tmp = argv[2];
    rapido = argc > 3;
    pastas.bios = pasta + "/ps1/bios";
    pular_sem_externo(pastas.bios + "/openbios.bin");
    sem_bios();
    vram("gpu/triangle/triangle", 300, 0x0c9e7529952c0851);
    vram("gpu/quad/quad", 300, 0x26cd9876420eed27);
    vram("gpu/transparency/transparency", 300, 0x187c559b8f7a6b51, 320, 240);
    vram("mdec/mdec-15bit", 300, 0x9ba305a0be0de861);
    vram("mdec/mdec-24bit", 300, 0x01c2b5e47170d2a5);
    if (!rapido) {
        vram("gpu/rectangles/rectangles", 300, 0x3fe1b2dc1c027bf5);
        vram("gpu/clipping/clipping", 300, 0xb15df46d0e9f2f7c);
        vram("gpu/clut-cache/clut-cache", 300, 0x69945bb783ad1001);
        vram("gpu/texture-overflow/texture-overflow", 300, 0x7c7651114542bf27);
        vram("gpu/vram-to-vram-overlap/vram-to-vram-overlap", 300, 0x1f8e9e95b38bd24d);
        vram("gpu/lines/lines", 300, 0x32dbfa65ad061716);  // 64 pontos de um traço diferem da captura (D-84)
        vram("mdec/mdec-4bit", 300, 0x132cc75d82699f56);
        vram("mdec/mdec-8bit", 300, 0xd4c7609bebf2e9c6);
        escrito("spu/memory-transfer/memory-transfer", 400, 9);
        escrito("dma/otc-test/otc-test", 400, 15);
        escrito("gpu/mask-bit/mask-bit", 400, 5);
    }
    escrito("gpu/gp0-e1/gp0-e1", 400, 10);
    disco(tmp + "-disco");
    {   // o disco nosso (CD-ROM, cartão, controle, XA) também com a BIOS de dentro do app
        const rhemu::Pastas antes = pastas;
        pastas.bios = pasta + "/ps1/240p";
        disco(tmp + "-disco");
        pastas = antes;
    }
    telas240p();
    motores(tmp + "-disco/teste.cue", rapido ? 500 : 1100, rapido ? 420 : 900);
    if (!rapido) motores(pasta + "/" + k240p, 1200, 700);
    cache(pasta + "/ps1/tests/gpu/quad/quad.exe", tmp + "-cache");
    std::filesystem::remove_all(tmp + "-disco");
    return fim("ps1");
}
