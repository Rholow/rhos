// RH-Emu — .chd e .cso (D-120): cada embalagem tem de dar os mesmos setores que a imagem comum, no leitor dos discos de
// dados e no do CD do PS1, e o jogo tem de rodar igual por ela no PS1, no PS2 e no PSP.
// `--gravar <pasta>` só escreve as imagens pequenas, para o dados/imagens.sh embalar com o chdman.
#include <filesystem>
#include <fstream>
#include <iterator>

#include "../src/core/leitor/disco.hpp"
#include "../src/core/leitor/leitor.hpp"
#include "../src/core/ps1/disco.hpp"
#include "consoles.hpp"
#include "dados/imagens-chd.hpp"
#include "dados/ps1-disco.hpp"
#include "disco_ps2.hpp"
#include "imagens_disco.hpp"
#include "imagens_teste.hpp"
#include "ps1_disco.hpp"

using namespace consoles;
using namespace imagens_disco;
namespace fs = std::filesystem;
using rhemu::leitor::Disco;

namespace {
std::string tmp, externos;
void gravar(const std::string& nome, const Bytes& d) {
    std::string e;
    CONFERE(rhemu::gravar_atomico(tmp + "/" + nome, d, e), "%s", e.c_str());
}
Bytes texto(const std::string& s) { return {s.begin(), s.end()}; }
Bytes de_texto(const char* const* linhas, size_t n) {   // base64
    Bytes r;
    uint32_t v = 0;
    int b = 0;
    static const std::string t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t k = 0; k < n; k++)
        for (const char* p = linhas[k]; *p; p++) {
            const size_t i = t.find(*p);
            if (i == t.npos) continue;
            v = v << 6 | (uint32_t)i, b += 6;
            if (b >= 8) b -= 8, r.push_back((uint8_t)(v >> b));
        }
    return r;
}

// Disco de dados: todos os setores, em ordem e aos pulos.
void dados(const std::string& nome, const Bytes& iso, const char* formato) {
    Disco d;
    std::string e;
    if (!d.abrir(tmp + "/" + nome, e)) { CONFERE(false, "%s: %s", nome.c_str(), e.c_str()); return; }
    CONFERE(d.setores() == iso.size() / 2048, "%s: %u setores", nome.c_str(), d.setores());
    CONFERE(d.formato().rfind(formato, 0) == 0, "%s: formato \"%s\"", nome.c_str(), d.formato().c_str());
    uint8_t s[2048];
    int ruins = 0;
    const uint32_t n = d.setores();
    for (uint32_t k = 0; k < n; k++) ruins += !d.ler_setor(k, s) || std::memcmp(s, &iso[k * 2048], 2048);
    for (uint32_t k = 0; k < n; k++) { const uint32_t l = k * 7919 % n; ruins += !d.ler_setor(l, s) || std::memcmp(s, &iso[l * 2048], 2048); }
    CONFERE(!ruins && !d.ler_setor(n, s), "%s: %d setores errados", nome.c_str(), ruins);
}
// CD do PS1: as faixas, o subcanal e os 2.352 bytes de cada setor, das pausas também.
void cd(const std::string& nome, const std::string& certo) {
    rhemu::ps1::Disco a, b;
    std::string e;
    if (!a.abrir(tmp + "/" + certo, e) || !b.abrir(tmp + "/" + nome, e)) { CONFERE(false, "%s: %s", nome.c_str(), e.c_str()); return; }
    CONFERE(a.faixas().size() == b.faixas().size() && a.fim() == b.fim(), "%s: %zu faixas até %d; o certo é %zu até %d", nome.c_str(), b.faixas().size(), b.fim(), a.faixas().size(), a.fim());
    uint8_t x[2352], y[2352];
    int ruins = 0, q = 0;
    for (int32_t l = -3; l < a.fim() + 3; l++) {
        a.ler(l, x), b.ler(l, y), ruins += std::memcmp(x, y, 2352) != 0;
        a.sub_q(l, x), b.sub_q(l, y), q += std::memcmp(x, y, 10) != 0;
    }
    CONFERE(!ruins && !q, "%s: %d setores e %d subcanais errados", nome.c_str(), ruins, q);
}
void recusa(const std::string& nome, const Bytes& d, const char* motivo) {
    gravar(nome, d);
    Disco x;
    std::string e;
    CONFERE(!x.abrir(tmp + "/" + nome, e) && e.find(motivo) != e.npos, "%s: \"%s\"", nome.c_str(), e.c_str());
}
uint64_t jogar(const std::string& console, const std::string& jogo, int quadros, const Opcoes& op) {
    rhemu::Pastas p;
    p.bios = externos + "/ps1/bios", p.saves = tmp + "/saves", p.dados = tmp + "/dados";
    fs::remove_all(p.saves), fs::remove_all(p.dados);
    Jogo j;
    if (!j.abrir(console, tmp + "/" + jogo, op, p)) return 0;
    uint64_t h = 0;
    for (int k = 0; k < quadros; k++) j.n->rodar_quadro(j.c), h = h * 31 + j.c.hash();
    CONFERE(j.n->parada().empty(), "%s: %s", jogo.c_str(), j.n->parada().c_str());
    return h * 31 + j.c.hash_som;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (argc > 2 && std::string(argv[1]) == "--gravar") {
        tmp = argv[2];
        gravar("dvd.iso", dvd_pequeno()), gravar("cd.dados", cd_pequeno()), gravar("cd.cue", texto(cue_pequeno("cd.dados")));
        return falhas;
    }
    if (argc < 3) return 2;
    tmp = argv[1], externos = argv[2];
    if (!fs::exists(externos + "/ps1/bios/openbios.bin")) return std::printf("sem tests/externos: pulado\n"), 77;
    fs::remove_all(tmp), fs::create_directories(tmp);

    // ---- as imagens pequenas, pelos .chd do chdman (zlib, LZMA, zstd, Huffman e FLAC) e por .cso
    const Bytes dvd = dvd_pequeno();
    gravar("dvd.iso", dvd), gravar("cd.dados", cd_pequeno()), gravar("cd.cue", texto(cue_pequeno("cd.dados")));
    dados("dvd.iso", dvd, "ISO");
    for (const auto& c : kChds) {
        const std::string n = c.nome;
        gravar(n, de_texto(c.linhas, c.n));
        if (n.rfind("dvd", 0) == 0) dados(n, dvd, "CHD (2048");
        else {
            cd(n, "cd.cue");
            Disco a, b;
            std::string e;
            uint8_t x[2048], y[2048];
            CONFERE(a.abrir(tmp + "/cd.cue", e) && b.abrir(tmp + "/" + n, e) && b.formato().rfind("CHD de CD", 0) == 0 && b.setores() == kCdDados, "%s: %s", n.c_str(), e.c_str());
            for (uint32_t k = 0; k < kCdDados; k++) CONFERE(a.ler_setor(k, x) && b.ler_setor(k, y) && !std::memcmp(x, y, 2048), "%s: setor %u", n.c_str(), k);
        }
    }
    for (const auto& [b, a] : {std::pair{2048u, 0}, {2048u, 4}, {16384u, 0}, {4096u, 11}}) gravar("dvd.cso", cso(dvd, b, a)), dados("dvd.cso", dvd, "CSO");
    gravar("cru.chd", chd(dvd, 4096, 2048, {})), dados("cru.chd", dvd, "CHD (2048");

    // ---- o que não abre diz por quê
    const Bytes c1 = cso(dvd);
    Bytes r = c1;
    r[20] = 3, recusa("v3.cso", r, "versão");
    r = c1, r.resize(100), recusa("curto.cso", r, "cortado");
    r = c1, r[16] = 3, recusa("bloco.cso", r, "estragado");
    r = de_texto(kChds[0].linhas, kChds[0].n), r.resize(60), recusa("curto.chd", r, ".chd");
    recusa("outro.zso", texto("ZISO" + std::string(60, 0)), "zso estragado");
    {   // um bloco estragado no meio: o setor falha, sem derrubar nada
        r = c1;
        for (size_t k = r.size() / 2; k < r.size(); k++) r[k] ^= 0x5A;
        gravar("meio.cso", r);
        Disco d;
        std::string e;
        uint8_t s[2048];
        CONFERE(d.abrir(tmp + "/meio.cso", e), "%s", e.c_str());
        for (uint32_t k = 0; k < d.setores(); k++) d.ler_setor(k, s);
        r = de_texto(kChds[0].linhas, kChds[0].n);
        for (size_t k = 400; k < 900 && k < r.size(); k++) r[k] ^= 0x5A;
        gravar("meio.chd", r);
        if (Disco x; x.abrir(tmp + "/meio.chd", e)) for (uint32_t k = 0; k < x.setores(); k++) x.ler_setor(k, s);
    }

    // ---- jogando: o disco do PS1 (dados, XA e faixa de áudio), o do PS2 e, com os programas livres, um do PSP
    const auto exe = ps1_disco::exe_de(kPs1Disco, std::size(kPs1Disco), 0x80010000);
    ps1_disco::gravar(tmp, exe);
    gravar("teste.chd", chd_de_cd(ps1_disco::montar(exe).d, {{(size_t)ps1_disco::kFaixa2, false, 0}, {(size_t)(ps1_disco::kPausa + ps1_disco::kSetoresAudio), true, ps1_disco::kPausa}}));
    cd("teste.chd", "teste.cue");
    const Opcoes sem_bios;
    const uint64_t p1 = jogar("ps1", "teste.cue", 700, sem_bios);
    CONFERE(p1 && jogar("ps1", "teste.chd", 700, sem_bios) == p1, "PS1: pelo .chd saiu diferente");
    const Bytes iso = disco_ps2::montar_iso();
    gravar("ps2.iso", iso), gravar("ps2.cso", cso(iso)), gravar("ps2.chd", chd(iso, 4096, 2048, {}));
    const Opcoes ps2 = {{"video3d", "processador"}, {"vu_thread", "0"}};
    const uint64_t p2 = jogar("ps2", "ps2.iso", 60, ps2);
    CONFERE(p2 && jogar("ps2", "ps2.cso", 60, ps2) == p2 && jogar("ps2", "ps2.chd", 60, ps2) == p2, "PS2: pelo .cso ou .chd saiu diferente");
    std::ifstream f(externos + "/pspautotests/demos/cubevfpu.prx", std::ios::binary);
    const Bytes prog((std::istreambuf_iterator<char>(f)), {});
    const Bytes psp = ::montar_iso({{"UMD_DATA.BIN", Bytes(16, 0x41)}, {"PSP_GAME/PARAM.SFO", sfo("TEST00000", "TESTE")}, {"PSP_GAME/SYSDIR/EBOOT.BIN", prog}});
    gravar("psp.iso", psp), gravar("psp.cso", cso(psp)), gravar("psp.chd", chd(psp, 4096, 2048, {}));
    const Opcoes op = {{"video3d", "processador"}, {"teste", "1"}};
    const uint64_t p3 = jogar("psp", "psp.iso", 60, op);
    CONFERE(p3 && jogar("psp", "psp.cso", 60, op) == p3 && jogar("psp", "psp.chd", 60, op) == p3, "PSP: pelo .cso ou .chd saiu diferente");
    for (const char* n : {"psp.cso", "psp.chd", "ps2.cso", "ps2.chd", "teste.chd"}) {
        const std::string s = rhemu::leitor::sistema_do_disco(tmp + "/" + n);
        CONFERE(s == (n[1] == 'e' ? "ps1" : n[2] == '2' ? "ps2" : "psp"), "%s: sistema \"%s\"", n, s.c_str());
    }
    std::printf("PS1: %016llx, PS2: %016llx, PSP: %016llx\n", (unsigned long long)p1, (unsigned long long)p2, (unsigned long long)p3);
    fs::remove_all(tmp);
    std::printf(falhas ? "%d falha(s)\n" : "teste_imagens: tudo certo\n", falhas);
    return falhas ? 1 : 0;
}
