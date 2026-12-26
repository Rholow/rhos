// RH-Emu — os formatos do D-381: .cso versão 2, .zso, .pbp (um e dois discos), .cdi, .cue com .wav, .zip e .7z. Cada embalagem
// tem de dar os mesmos setores (ou bytes) que o arquivo comum, e o jogo tem de rodar igual por ela.
// `--gravar <pasta>` só escreve os arquivos que o dados/setes.sh põe nos .7z.
#include <filesystem>
#include <iterator>

#include "../src/core/dc/disco.hpp"
#include "../src/core/leitor/disco.hpp"
#include "../src/core/leitor/leitor.hpp"
#include "../src/core/leitor/pacote.hpp"
#include "../src/core/ps1/disco.hpp"
#include "../src/core/sistemas.hpp"
#include "consoles.hpp"
#include "dados/ps1-disco.hpp"
#include "dados/setes.hpp"
#include "dc_disco.hpp"
#include "imagens_disco.hpp"
#include "ps1_disco.hpp"

using namespace consoles;
using namespace imagens_disco;
namespace fs = std::filesystem;
namespace pacote = rhemu::leitor::pacote;

namespace {
std::string tmp;
std::string gravar(const std::string& nome, const Bytes& d) {
    std::string e;
    fs::create_directories(fs::path(tmp + "/" + nome).parent_path());
    CONFERE(rhemu::gravar_atomico(tmp + "/" + nome, d, e), "%s", e.c_str());
    return tmp + "/" + nome;
}
Bytes texto(const std::string& s) { return {s.begin(), s.end()}; }
void soma(Bytes& v, const Bytes& d) { v.insert(v.end(), d.begin(), d.end()); }
void le(Bytes& v, uint32_t x, int n) { for (int k = 0; k < n; k++) v.push_back((uint8_t)(x >> 8 * k)); }
Bytes pedaco(const Bytes& d, size_t o, size_t n) { return {d.begin() + (std::ptrdiff_t)o, d.begin() + (std::ptrdiff_t)(o + n)}; }
Bytes apertar(const Bytes& d) {   // deflate sem cabeçalho
    size_t n = 0;
    void* z = tdefl_compress_mem_to_heap(d.data(), d.size(), &n, 256);
    Bytes r((uint8_t*)z, (uint8_t*)z + n);
    mz_free(z);
    return r;
}
// LZ4 simples: procura a repetição mais próxima por uma tabela; as regras do fim do bloco são as do formato.
Bytes lz4(const Bytes& d) {
    Bytes r;
    std::vector<int> tab(4096, -1);
    size_t i = 0, lit = 0;
    const auto comprido = [&](size_t n) { for (n -= 15; n >= 255; n -= 255) r.push_back(255); r.push_back((uint8_t)n); };
    const auto sequencia = [&](size_t ate, size_t atras, size_t tam) {
        const size_t l = ate - lit, m = tam ? tam - 4 : 0;
        r.push_back((uint8_t)(std::min<size_t>(l, 15) << 4 | std::min<size_t>(m, 15)));
        if (l >= 15) comprido(l);
        r.insert(r.end(), d.begin() + (std::ptrdiff_t)lit, d.begin() + (std::ptrdiff_t)ate);
        if (tam) { le(r, (uint32_t)atras, 2); if (m >= 15) comprido(m); }
    };
    while (i + 12 < d.size()) {
        const uint32_t v = d[i] | d[i + 1] << 8 | d[i + 2] << 16 | (uint32_t)d[i + 3] << 24;
        int& t = tab[v * 2654435761u >> 20];
        const int p = std::exchange(t, (int)i);
        if (p < 0 || i - (size_t)p > 65535 || std::memcmp(&d[(size_t)p], &d[i], 4)) { i++; continue; }
        size_t n = 4;
        while (i + n + 5 < d.size() && d[(size_t)p + n] == d[i + n]) n++;
        sequencia(i, i - (size_t)p, n), i += n, lit = i;
    }
    sequencia(d.size(), 0, 0);
    return r;
}
// modo: 1 = CSO, 2 = CSO versão 2 (LZ4 e deflate, um bloco de cada), 3 = ZSO
Bytes ciso(const Bytes& iso, int modo, uint32_t bloco, int alinha) {
    Bytes v = texto(modo == 3 ? "ZISO" : "CISO"), d;
    le(v, 24, 4), le(v, (uint32_t)iso.size(), 4), le(v, 0, 4), le(v, bloco, 4), le(v, modo == 2 ? 2 : 1, 1), le(v, (uint32_t)alinha, 1), le(v, 0, 2);
    const size_t n = (iso.size() + bloco - 1) / bloco, ini = 24 + (n + 1) * 4;
    const auto alinhar = [&] { while ((ini + d.size()) & ((1u << alinha) - 1)) d.push_back(0); };
    for (size_t b = 0; b < n; b++) {
        alinhar();
        const Bytes p = pedaco(iso, b * bloco, std::min<size_t>(bloco, iso.size() - b * bloco));
        const bool l = modo == 3 || (modo == 2 && b % 2);
        Bytes c = l ? lz4(p) : apertar(p);
        const bool cru = c.size() + (1u << alinha) > p.size() || p.size() < bloco;
        if (cru) c = p, c.resize(modo == 2 ? bloco : p.size());
        le(v, (uint32_t)((ini + d.size()) >> alinha) | (modo == 2 ? l && !cru : cru ? 1u : 0u) << 31, 4);
        soma(d, c);
    }
    alinhar();
    le(v, (uint32_t)((ini + d.size()) >> alinha), 4);
    soma(v, d);
    return v;
}
uint8_t bcd(uint32_t v) { return (uint8_t)(v / 10 << 4 | v % 10); }
void msf(uint8_t* p, uint32_t f) { p[0] = bcd(f / 4500), p[1] = bcd(f / 75 % 60), p[2] = bcd(f % 75); }
struct FaixaT { bool audio; uint32_t pausa, setor; Bytes d; };   // d: com a pausa

Bytes psiso(const Bytes& cd, uint32_t faixa2, uint32_t musica2) {
    Bytes v = texto("PSISOIMG0000");
    v.resize(0x100000);
    const uint32_t n = (uint32_t)(cd.size() / 2352);
    uint8_t* t = &v[0x800];
    t[0] = 0x41, t[2] = 0xA0, t[7] = 1, t[10] = 0x01, t[12] = 0xA1, t[17] = 2, t[20] = 0x01, t[22] = 0xA2, msf(t + 27, n + 150);
    t[30] = 0x41, t[32] = 1, msf(t + 37, 150);
    t[40] = 0x01, t[42] = 2, msf(t + 43, faixa2 + 150), msf(t + 47, musica2 + 150);
    size_t i = 0x4000, dados = 0;
    for (size_t o = 0; o < cd.size(); o += 16 * 2352, i += 32) {
        Bytes p = pedaco(cd, o, std::min<size_t>(16 * 2352, cd.size() - o));
        p.resize(16 * 2352);
        Bytes c = apertar(p);
        if (c.size() >= p.size() || i == 0x4000 + 64) c = p;
        Bytes x;
        le(x, (uint32_t)dados, 4), le(x, (uint32_t)c.size(), 4);
        std::copy(x.begin(), x.end(), v.begin() + (std::ptrdiff_t)i);
        dados += c.size();
        soma(v, c);
    }
    return v;
}
Bytes pbp(const std::vector<Bytes>& discos) {
    Bytes v = {0, 'P', 'B', 'P'};
    le(v, 0x10000, 4);
    for (int k = 0; k < 8; k++) le(v, k == 7 ? 0x100 : 0x28, 4);
    v.resize(0x100);
    if (discos.size() == 1) return soma(v, discos[0]), v;
    Bytes t = texto("PSTITLEIMG000000"), q;
    t.resize(0x8000);
    for (size_t k = 0; k < discos.size(); k++) {
        Bytes x;
        le(x, (uint32_t)(t.size() + q.size()), 4);
        std::copy(x.begin(), x.end(), t.begin() + 0x200 + (std::ptrdiff_t)k * 4);
        soma(q, discos[k]), q.resize((q.size() + 0x7FFF) & ~size_t(0x7FFF));
    }
    soma(v, t), soma(v, q);
    return v;
}
Bytes cdi(const std::vector<std::vector<FaixaT>>& sessoes, uint32_t versao, uint32_t segunda = 11702) {
    static const uint8_t marca[20] = {0, 0, 1, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 1, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF};
    Bytes v, h;
    le(h, (uint32_t)sessoes.size(), 2);
    uint32_t lba = 0;
    for (size_t s = 0; s < sessoes.size(); s++) {
        if (s) lba = segunda;
        le(h, (uint32_t)sessoes[s].size(), 2);
        for (const FaixaT& f : sessoes[s]) {
            const uint32_t n = (uint32_t)(f.d.size() / f.setor);
            le(h, 0, 4), h.insert(h.end(), marca, marca + 20), le(h, 0, 4);
            const std::string nome = "C:\\TESTE.CDI";
            le(h, (uint32_t)nome.size(), 1), soma(h, texto(nome)), h.resize(h.size() + 19);
            if (versao == 0x80000006) le(h, 0x80000000, 4), le(h, 0, 4), le(h, 0, 4);
            else le(h, 0, 4);
            le(h, 2, 2), le(h, f.pausa, 4), le(h, n - f.pausa, 4), h.resize(h.size() + 6), le(h, f.audio ? 0 : 2, 4), h.resize(h.size() + 12);
            le(h, lba, 4), le(h, n, 4), h.resize(h.size() + 16), le(h, f.setor == 2352 ? 2 : f.setor == 2336 ? 1 : 0, 4), h.resize(h.size() + 29);
            if (versao != 0x80000004) h.resize(h.size() + 5), le(h, 0xFFFFFFFF, 4), h.resize(h.size() + 78);
            soma(v, f.d), lba += n;
        }
        h.resize(h.size() + (versao == 0x80000004 ? 12 : 13));
    }
    const uint32_t pos = versao == 0x80000006 ? (uint32_t)h.size() + 8 : (uint32_t)v.size();
    soma(v, h), le(v, versao, 4), le(v, pos, 4);
    return v;
}
Bytes wav(const Bytes& som, uint32_t taxa = 44100, uint32_t canais = 2) {
    Bytes v = texto("RIFF");
    le(v, (uint32_t)som.size() + 44, 4), soma(v, texto("WAVELIST")), le(v, 3, 4), soma(v, {1, 2, 3, 0}), soma(v, texto("fmt "));   // um bloco de tamanho ímpar no meio
    le(v, 16, 4), le(v, 1, 2), le(v, canais, 2), le(v, taxa, 4), le(v, taxa * canais * 2, 4), le(v, canais * 2, 2), le(v, 16, 2);
    soma(v, texto("data")), le(v, (uint32_t)som.size(), 4), soma(v, som);
    return v;
}
struct NoZip { std::string nome; Bytes d; bool aperta = true; };
Bytes zip(const std::vector<NoZip>& a, const Bytes& antes = {}) {
    Bytes v = antes, c;
    for (const NoZip& x : a) {
        const Bytes z = x.aperta ? apertar(x.d) : x.d;
        const uint32_t onde = (uint32_t)(v.size() - antes.size()), crc = (uint32_t)mz_crc32(0, x.d.data(), x.d.size());
        const auto comum = [&](Bytes& o) {
            le(o, 20, 2), le(o, 8, 2), le(o, x.aperta ? 8 : 0, 2), le(o, 0, 4);
            le(o, crc, 4), le(o, (uint32_t)z.size(), 4), le(o, (uint32_t)x.d.size(), 4), le(o, (uint32_t)x.nome.size(), 2);
        };
        le(v, 0x04034B50, 4), comum(v), le(v, 4, 2), soma(v, texto(x.nome)), le(v, 0, 4), soma(v, z);
        le(c, 0x02014B50, 4), le(c, 20, 2), comum(c), le(c, 0, 2), le(c, 0, 2), le(c, 0, 2), le(c, 0, 2), le(c, 0, 4), le(c, onde, 4), soma(c, texto(x.nome));
    }
    const uint32_t onde = (uint32_t)(v.size() - antes.size());
    soma(v, c), le(v, 0x06054B50, 4), le(v, 0, 4), le(v, (uint32_t)a.size(), 2), le(v, (uint32_t)a.size(), 2), le(v, (uint32_t)c.size(), 4), le(v, onde, 4), le(v, 3, 2), soma(v, texto("oi!"));
    return v;
}

void dados(const std::string& nome, const Bytes& iso, const char* formato) {
    rhemu::leitor::Disco d;
    std::string e;
    if (!d.abrir(tmp + "/" + nome, e)) { CONFERE(false, "%s: %s", nome.c_str(), e.c_str()); return; }
    const uint32_t n = d.setores();
    CONFERE(n == iso.size() / 2048 && d.formato().rfind(formato, 0) == 0, "%s: %u setores, \"%s\"", nome.c_str(), n, d.formato().c_str());
    uint8_t s[2048];
    int ruins = 0;
    for (uint32_t k = 0; k < n; k++) ruins += !d.ler_setor(k, s) || std::memcmp(s, &iso[k * 2048], 2048);
    for (uint32_t k = 0; k < n; k++) { const uint32_t l = k * 7919 % n; ruins += !d.ler_setor(l, s) || std::memcmp(s, &iso[l * 2048], 2048); }
    CONFERE(!ruins && !d.ler_setor(n, s), "%s: %d setores errados", nome.c_str(), ruins);
}
void cd(const std::string& nome, const std::string& certo) {   // as faixas, o subcanal e os setores do CD do PS1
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
uint64_t jogar(const std::string& console, const std::string& jogo, int quadros) {
    rhemu::Pastas p;
    p.saves = tmp + "/saves", p.dados = tmp + "/dados";
    fs::remove_all(p.saves), fs::remove_all(p.dados);
    Jogo j;
    if (!j.abrir(console, pacote::jogo(tmp + "/" + jogo), {}, p)) return 0;
    uint64_t h = 0;
    for (int k = 0; k < quadros; k++) j.n->rodar_quadro(j.c), h = h * 31 + j.c.hash();
    CONFERE(j.n->parada().empty(), "%s: %s", jogo.c_str(), j.n->parada().c_str());
    return h * 31 + j.c.hash_som;
}
// Os arquivos dos .7z: um texto e dois "cartuchos", um comprimível e outro nem tanto.
Bytes leia() { std::string s; for (int k = 0; k < 400; k++) s += "linha " + std::to_string(k * k) + "\r\n"; return texto(s); }
Bytes outro() { return conteudo(5000, 9); }
Bytes jogo() { Bytes d = conteudo(40976, 5); std::memcpy(d.data(), "NES\x1A", 4); return d; }
size_t abertos() {
    std::error_code ec;
    size_t n = 0;
    for (const auto& x : fs::directory_iterator(tmp + "/abertos", ec)) n += x.is_regular_file();
    return n;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (argc > 2 && std::string(argv[1]) == "--gravar") {
        tmp = argv[2];
        gravar("leia.txt", leia()), gravar("sub/outro.nes", outro()), gravar("sub/jogo.nes", jogo());
        return falhas;
    }
    tmp = argv[1];
    fs::remove_all(tmp), fs::create_directories(tmp);
    pacote::pasta_dos_abertos(tmp + "/abertos");
    std::string e;

    // ---- .cso versão 2 e .zso
    const Bytes dvd = dvd_pequeno();
    for (const int modo : {1, 2, 3})
        for (const auto& [b, a] : {std::pair{2048u, 0}, {2048u, 4}, {16384u, 0}, {4096u, 11}}) {
            const std::string n = modo == 3 ? "dvd.zso" : "dvd.cso";
            gravar(n, ciso(dvd, modo, b, a)), dados(n, dvd, modo == 3 ? "ZSO" : "CSO");
        }
    {   // estragado no meio: os setores falham, sem derrubar nada
        Bytes r = ciso(dvd, 3, 2048, 0);
        for (size_t k = r.size() / 3; k < r.size(); k++) r[k] ^= 0x5A;
        gravar("meio.zso", r);
        rhemu::leitor::Disco d;
        uint8_t s[2048];
        CONFERE(d.abrir(tmp + "/meio.zso", e), "%s", e.c_str());
        for (uint32_t k = 0; k < d.setores(); k++) d.ler_setor(k, s);
    }

    // ---- o CD do PS1 (dados, XA e uma faixa de música) em .cue com .wav, .pbp e .cdi
    const auto exe = ps1_disco::exe_de(kPs1Disco, std::size(kPs1Disco), 0x80010000);
    ps1_disco::gravar(tmp, exe);
    const Bytes bin = ps1_disco::montar(exe).d;
    const size_t f2 = ps1_disco::kFaixa2, corte = f2 * 2352;
    const Bytes d1 = pedaco(bin, 0, corte), d2 = pedaco(bin, corte, bin.size() - corte);
    gravar("dados.bin", d1), gravar("musica.wav", wav(d2));
    const auto cue2 = [](const char* a, const char* tipo) {
        return texto(std::string("FILE \"dados.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\nFILE \"") + a + "\" " + tipo + "\n  TRACK 02 AUDIO\n    INDEX 00 00:00:00\n    INDEX 01 00:02:00\n");
    };
    gravar("onda.cue", cue2("musica.wav", "WAVE"));
    cd("onda.cue", "teste.cue");
    Bytes troca = d2;
    for (size_t k = 0; k + 1 < troca.size(); k += 2) std::swap(troca[k], troca[k + 1]);
    gravar("motorola.bin", troca), gravar("motorola.cue", cue2("motorola.bin", "MOTOROLA"));
    cd("motorola.cue", "teste.cue");
    {   // mono a 22.050 Hz vira o som do CD; um formato que não dá para ler vira silêncio, e o disco abre
        Bytes m;
        for (int k = 0; k < 22050; k++) le(m, (uint32_t)(k % 100 * 100), 2);
        gravar("mono.wav", wav(m, 22050, 1));
        const auto im = rhemu::leitor::Imagem::abrir_faixa(tmp + "/mono.wav", "WAVE", e);
        int16_t s[8] = {};
        CONFERE(im && im->tam == 44100 * 4 && im->ler(20 * 4, s, 16) == 16 && s[0] == 1000 && s[1] == 1000 && s[2] == 1050 && s[4] == 1100, "mono: %d %d %d %d", s[0], s[1], s[2], s[4]);
        gravar("ruim.cue", cue2("musica.wav", "OGG"));
        rhemu::ps1::Disco d;
        CONFERE(d.abrir(tmp + "/ruim.cue", e) && d.faixas().size() == 2, "música que não se lê: %s", e.c_str());
    }
    gravar("um.pbp", pbp({psiso(bin, (uint32_t)f2, (uint32_t)f2 + 150)}));
    cd("um.pbp", "teste.cue");
    CONFERE(rhemu::leitor::Imagem::discos(tmp + "/um.pbp") == 1, "um.pbp: quantos discos");
    Bytes bin2 = bin;
    for (size_t k = corte + 200 * 2352; k < bin2.size(); k++) bin2[k] ^= 0x11;
    gravar("segundo.bin", bin2);
    gravar("segundo.cue", texto("FILE \"segundo.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n  TRACK 02 AUDIO\n    INDEX 00 00:10:00\n    INDEX 01 00:12:00\n"));
    gravar("dois.pbp", pbp({psiso(bin, (uint32_t)f2, (uint32_t)f2 + 150), psiso(bin2, (uint32_t)f2, (uint32_t)f2 + 150)}));
    CONFERE(rhemu::leitor::Imagem::discos(tmp + "/dois.pbp") == 2, "dois.pbp: quantos discos");
    cd("dois.pbp", "teste.cue"), cd("dois.pbp|1", "teste.cue"), cd("dois.pbp|2", "segundo.cue");
    {   // D-387: a lista de discos de um .pbp e de pacotes, com e sem .m3u
        const auto lista = [&](const std::string& c, const std::string& certo) {
            size_t q = 9;
            std::string s;
            for (const std::string& x : pacote::discos(tmp + "/" + c, q, &e)) s += x.substr(tmp.size() + 1) + ";";
            CONFERE(s == certo && q == 0, "%s: %s (disco %zu, %s)", c.c_str(), s.c_str(), q, e.c_str());
        };
        lista("dois.pbp", "dois.pbp|1;dois.pbp|2;"), lista("um.pbp", "um.pbp;");
        const Bytes a = leia(), b = outro();
        gravar("varios.zip", zip({{"J (Disc 2).iso", b}, {"J (Disc 1).iso", a}, {"leia.txt", a}}));
        lista("varios.zip", "varios.zip/J (Disc 1).iso;varios.zip/J (Disc 2).iso;");
        gravar("com-lista.zip", zip({{"d/x.iso", b}, {"d/y.iso", a}, {"d/j.m3u", texto("y.iso\nx.iso\n")}}));
        lista("com-lista.zip", "com-lista.zip/d/y.iso;com-lista.zip/d/x.iso;");
        gravar("Z (Disc 1).zip", zip({{"a.iso", a}})), gravar("Z (Disc 2).zip", zip({{"b.iso", b}}));
        lista("Z (Disc 1).zip", "Z (Disc 1).zip/a.iso;Z (Disc 2).zip/b.iso;");
        gravar("fora.m3u", texto("Z (Disc 2).zip\ndois.pbp|2\num.pbp\n"));
        lista("fora.m3u", "Z (Disc 2).zip/b.iso;dois.pbp|2;um.pbp;");
    }
    CONFERE(!rhemu::leitor::Imagem::abrir(tmp + "/dois.pbp|3", e) && e.find("disco 3") != e.npos, "terceiro disco: \"%s\"", e.c_str());
    for (const uint32_t v : {0x80000004u, 0x80000005u, 0x80000006u}) {
        Bytes inicio(150 * 2352);
        soma(inicio, d1);
        gravar("ps1.cdi", cdi({{{false, 150, 2352, inicio}, {true, 150, 2352, d2}}}, v));
        cd("ps1.cdi", "teste.cue");
    }

    // ---- .cdi do Dreamcast: música na primeira sessão e o jogo na segunda, em 11702, com 2336 e 2048 bytes por setor
    for (const uint32_t setor : {2336u, 2048u}) {
        const Bytes iso = dc_disco::dados(11702, false);
        Bytes f(150 * setor);
        for (size_t k = 0; k < iso.size(); k += 2048) {
            if (setor == 2336) f.insert(f.end(), 8, 0);
            soma(f, pedaco(iso, k, 2048));
            if (setor == 2336) f.insert(f.end(), 280, 0);
        }
        Bytes som(150 * 2352);
        soma(som, dc_disco::musica());
        gravar("dc.cdi", cdi({{{true, 150, 2352, som}}, {{false, 150, setor, f}}}, 0x80000006, 11702));
        rhemu::dc::Disco d;
        uint8_t s[2048];
        int ruins = 0;
        CONFERE(d.abrir(tmp + "/dc.cdi", e) && d.faixas().size() == 2 && !d.gd() && d.base() == 11852, ".cdi do Dreamcast: %s, base %u", e.c_str(), d.base());
        for (uint32_t k = 0; k < iso.size() / 2048; k++) ruins += !d.dados(11852 + k, s) || std::memcmp(s, &iso[k * 2048], 2048);
        CONFERE(!ruins, ".cdi do Dreamcast: %d setores errados", ruins);
        CONFERE(rhemu::leitor::sistema_do_disco(tmp + "/dc.cdi") == "dc", ".cdi do Dreamcast não reconhecido");
    }
    const uint64_t dc_iso = (gravar("dc.iso", dc_disco::dados(0, false)), jogar("dc", "dc.iso", 120));
    CONFERE(dc_iso && jogar("dc", "dc.cdi", 120), "o jogo do Dreamcast não abriu pelo .cdi");

    // ---- .zip e .7z: os bytes, o jogo escolhido e o console
    const std::vector<NoZip> tres = {{"leia.txt", leia()}, {"sub/outro.nes", outro()}, {"sub/jogo.nes", jogo()}, {"__MACOSX/sub/._maior.nes", Bytes(90000)}};
    std::vector<std::string> pacotes = {"jogos/a.zip", "jogos/cru.zip", "jogos/colado.ZIP", "jogos/nes/b.zip"};
    gravar("jogos/a.zip", zip(tres)), gravar("jogos/nes/b.zip", zip(tres)), gravar("jogos/colado.ZIP", zip(tres, Bytes(777, 7)));
    auto crus = tres;
    for (auto& x : crus) x.aperta = false;
    gravar("jogos/cru.zip", zip(crus));
    for (const auto& s : kSetes) pacotes.push_back("jogos/" + std::string(s.nome)), gravar(pacotes.back(), dc_disco::de_base64(s.linhas, s.n));
    for (const std::string& n : pacotes) {
        const std::string c = tmp + "/" + n, j = pacote::jogo(c, &e);
        Bytes d;
        CONFERE(j == c + "/sub/jogo.nes", "%s: escolheu \"%s\" (%s)", n.c_str(), j.c_str(), e.c_str());
        CONFERE(rhemu::ler_arquivo(j, d, e) && d == jogo(), "%s: jogo.nes veio com %zu bytes (%s)", n.c_str(), d.size(), e.c_str());
        CONFERE(rhemu::ler_arquivo(c + "/SUB/OUTRO.NES", d, e) && d == outro(), "%s: outro.nes veio errado (%s)", n.c_str(), e.c_str());
        CONFERE(rhemu::ler_arquivo(c + "/leia.txt", d, e) && d == leia(), "%s: leia.txt veio errado (%s)", n.c_str(), e.c_str());
        CONFERE(rhemu::existe(c + "/leia.txt") && !rhemu::existe(c + "/nada.txt") && !rhemu::ler_arquivo(c + "/nada.txt", d, e), "%s: o que não existe", n.c_str());
        CONFERE(rhemu::sistema_do_caminho(c) == "nes", "%s: console \"%s\"", n.c_str(), rhemu::sistema_do_caminho(c).c_str());
    }
    CONFERE(abertos() == 0, "um cartucho não vai para o cartão");
    gravar("jogos/md/c.zip", zip({{"JOGO.BIN", outro()}})), gravar("jogos/fotos.zip", zip({{"foto.jpg", outro()}}));
    CONFERE(rhemu::sistema_do_caminho(pacote::jogo(tmp + "/jogos/md/c.zip")) == "md" && rhemu::sistema_do_caminho(tmp + "/jogos/fotos.zip").empty(), "o .bin do Mega Drive e o .zip sem jogo");
    {   // estragados e cortados dizem o motivo, sem derrubar nada
        Bytes z = zip(tres), d;
        const Bytes s = dc_disco::de_base64(kSetes[0].linhas, kSetes[0].n);
        for (size_t corta : {size_t(0), size_t(10), z.size() / 2, z.size() - 30}) {
            gravar("jogos/ruim.zip", pedaco(z, 0, corta)), e.clear();
            CONFERE(pacote::jogo(tmp + "/jogos/ruim.zip", &e).empty() && !e.empty(), ".zip cortado em %zu: \"%s\"", corta, e.c_str());
        }
        for (size_t corta : {size_t(20), s.size() / 2, s.size() - 5}) {
            gravar("jogos/ruim.7z", pedaco(s, 0, corta)), e.clear();
            CONFERE(pacote::jogo(tmp + "/jogos/ruim.7z", &e).empty() && !e.empty(), ".7z cortado em %zu: \"%s\"", corta, e.c_str());
        }
        for (size_t k = 100; k < 3000; k += 7) z[k] ^= 0x5A;
        gravar("jogos/meio.zip", z);
        rhemu::ler_arquivo(tmp + "/jogos/meio.zip/sub/jogo.nes", d, e), rhemu::ler_arquivo(tmp + "/jogos/meio.zip/leia.txt", d, e);
        for (const auto& q : kSetes) {
            Bytes b = dc_disco::de_base64(q.linhas, q.n);
            for (size_t k = 40; k < b.size() - 200; k += 97) b[k] ^= 0x5A;
            gravar("jogos/meio.7z", b);
            rhemu::ler_arquivo(tmp + "/jogos/meio.7z/sub/jogo.nes", d, e);
        }
    }

    // ---- discos dentro do pacote: pequeno fica na memória; grande é aberto na pasta, uma vez só
    const uint64_t p1 = jogar("ps1", "teste.cue", 700);
    for (const char* n : {"onda.cue", "um.pbp", "ps1.cdi"}) CONFERE(p1 && jogar("ps1", n, 700) == p1, "PS1: por %s saiu diferente", n);
    const std::vector<NoZip> cd_zip = {{"Jogo/teste.cue", texto("FILE \"teste.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n  TRACK 02 AUDIO\n    INDEX 00 00:10:00\n    INDEX 01 00:12:00\n")}, {"Jogo/teste.bin", bin}, {"Jogo/leia.txt", leia()}};
    Bytes grande = bin;
    grande.resize(9u << 20);
    std::vector<NoZip> g = cd_zip;
    g[1].d = grande;
    gravar("jogos/cd.zip", zip(cd_zip)), gravar("jogos/ps1/grande.zip", zip(g)), gravar("jogos/solto.zip", zip(g));
    g[1].aperta = false;
    gravar("jogos/ps1/direto.zip", zip(g));
    cd("jogos/cd.zip", "teste.cue");
    CONFERE(rhemu::leitor::sistema_do_disco(tmp + "/jogos/solto.zip") == "ps1" && abertos() == 0, "o disco no .zip não foi reconhecido só de olhar");
    CONFERE(jogar("ps1", "jogos/ps1/direto.zip", 60) && abertos() == 0, "sem compressão, o disco é lido direto do .zip");
    int voltas = 0;
    pacote::andamento([&](const std::string&, uint64_t, uint64_t) { return voltas++, false; });
    rhemu::ps1::Disco d;
    CONFERE(!d.abrir(tmp + "/jogos/ps1/grande.zip", e) && e.find("cancelou") != e.npos && voltas == 1 && abertos() == 0, "cancelar: \"%s\", %d", e.c_str(), voltas);
    pacote::andamento([&](const std::string&, uint64_t f, uint64_t t) { return voltas++, f <= t; });
    CONFERE(d.abrir(tmp + "/jogos/ps1/grande.zip", e) && voltas > 3 && abertos() == 1, "disco grande: %s, %d voltas, %zu arquivos", e.c_str(), voltas, abertos());
    const int antes = voltas;
    uint8_t x[2352];
    int ruins = 0;
    CONFERE(d.abrir(tmp + "/jogos/ps1/grande.zip", e) && voltas == antes, "da segunda vez ele já está aberto");
    for (int32_t l = 0; l < (int32_t)(bin.size() / 2352); l++) d.ler(l, x), ruins += std::memcmp(x, &bin[(size_t)l * 2352], 2352) != 0;
    CONFERE(!ruins, "disco grande: %d setores errados", ruins);
    pacote::andamento({});
    d.fechar();
    CONFERE(pacote::apagar_abertos(1) > 0 && abertos() == 0, "apagar os abertos");
    CONFERE(jogar("ps1", "jogos/cd.zip", 700) == p1, "PS1: pelo .zip saiu diferente");

    std::printf("PS1: %016llx\n", (unsigned long long)p1);
    fs::remove_all(tmp);
    std::printf(falhas ? "%d falha(s)\n" : "teste_formatos: tudo certo\n", falhas);
    return falhas ? 1 : 0;
}
