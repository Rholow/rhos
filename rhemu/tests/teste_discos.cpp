// RH-Emu — a troca de disco (D-387): a tampa aberta e fechada como cada console a mostra ao jogo (PS1, PS2, Dreamcast com um
// programa nosso no disco, tests/dados/*-troca.c; Saturn pelo próprio bloco de CD), o estado salvo que lembra o disco, o reinício e a
// lista de discos do leitor (.m3u e irmãos pelo nome).
// Uso: teste_discos <pasta temporária>
#include <filesystem>

#include "../src/core/dc/leitor_gd.hpp"
#include "../src/core/leitor/pacote.hpp"
#include "../src/core/sat/cd.hpp"
#include "../src/core/sistemas.hpp"
#include "consoles.hpp"
#include "dados/troca.hpp"
#include "dc_disco.hpp"
#include "disco_ps2.hpp"
#include "ps1_disco.hpp"
#include "rhemu/estados.hpp"
#include "sat_disco.hpp"

using namespace consoles;
namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;
using dc_disco::gravar;
using dc_disco::texto;

namespace {
std::string tmp;
Bytes numero(uint32_t n) { Bytes b(2048); b[0] = (uint8_t)n; return b; }
Bytes bytes(const uint32_t* w, size_t n) { Bytes b(4 * n); std::memcpy(b.data(), w, b.size()); return b; }

std::string ps1(int n) {
    const std::string p = tmp + "/ps1/" + std::to_string(n);
    fs::create_directories(p);
    ps1_disco::gravar(p, ps1_disco::exe_de(kTrocaPs1, std::size(kTrocaPs1), 0x80010000));
    std::fstream f(p + "/teste.bin", std::ios::in | std::ios::out | std::ios::binary);
    f.seekp(60 * 2352 + 24), f.write(reinterpret_cast<const char*>(numero((uint32_t)n).data()), 2048);
    return p + "/teste.cue";
}
std::string ps2(int n) {
    const Bytes prog = bytes(kTrocaPs2, std::size(kTrocaPs2));
    std::vector<uint32_t> elf = {0x464C457F, 0x00010101, 0, 0, 8 << 16 | 2, 1, 0x100000, 52, 0, 0x20924001, 32 << 16 | 52, 40 << 16 | 1, 0,
                                 1, 84, 0x100000, 0x100000, (uint32_t)prog.size(), (uint32_t)prog.size(), 7, 16};
    elf.insert(elf.end(), std::begin(kTrocaPs2), std::end(kTrocaPs2));
    return gravar(tmp, "ps2-" + std::to_string(n) + ".iso", disco_ps2::montar_iso(elf.data(), elf.size(), numero((uint32_t)n)));
}
std::string dc(int n) {
    Bytes d = dc_disco::dados(0, false, bytes(kTrocaDc, std::size(kTrocaDc)), numero((uint32_t)n));
    return gravar(tmp, "dc-" + std::to_string(n) + ".iso", d);
}
std::string saturn(int n) { return sat_disco::gravar_cue(tmp + "/sat/" + std::to_string(n), n - 1); }

rhemu::Pastas pastas(const std::string& nome) {
    rhemu::Pastas p;
    p.bios = tmp + "/bios", p.saves = tmp + "/saves-" + nome, p.dados = tmp + "/dados-" + nome;
    return p;
}
struct Console { std::string id; Opcoes op; std::vector<std::string> discos; };
Jogo abrir(const Console& c, const std::string& nome) {
    Jogo j;
    fs::remove_all(tmp + "/saves-" + nome);
    if (j.abrir(c.id, c.discos[0], c.op, pastas(nome))) j.n->definir_discos(c.discos, 0);
    return j;
}
std::string escrito(Jogo& j, const Console& c) {   // o que o programa escreveu, a partir da primeira linha dele
    std::string t;
    if (c.id == "dc") {
        const auto v = j.n->memoria_conquistas();
        const auto nota = [&](uint32_t k) { uint32_t x; std::memcpy(&x, v[0].p + 0x200000 + 4 * k, 4); return x; };
        const uint32_t passo = nota(0);
        char b[96];
        for (uint32_t k = 0; k < passo; k++) {
            const uint32_t n = 1 + k / 2 * 8;
            if (k % 2 == 0) {
                if (k) std::snprintf(b, sizeof b, "fechada %x %x tipo %x\n", nota(n - 4), nota(n - 3), nota(n - 1)), t += b;
                std::snprintf(b, sizeof b, "disco %x %x\n", nota(n), nota(n + 1)), t += b;
            } else std::snprintf(b, sizeof b, "aberta %x tipo %x\n", nota(n + 2), nota(n + 3)), t += b;
        }
        return t;
    }
    if (c.id == "ps2") j.n->definir_opcao("teste", "1");
    t = j.n->status();
    const size_t p = t.find("troca\n");
    return p == t.npos ? "" : t.substr(p + 6);
}
bool ate(Jogo& j, const Console& c, const std::string& quero, int quadros) {
    std::string t;
    for (int k = 0; k < quadros; k++) {
        if (!j.rodar(1)) return false;
        if (k % 4 == 0 && (t = escrito(j, c)).find(quero) == 0) return true;
    }
    CONFERE(false, "%s: escreveu\n%s\no certo é\n%s", c.id.c_str(), escrito(j, c).c_str(), quero.c_str());
    return false;
}

void trocar(const Console& c, const std::string& antes, const std::string& aberta, const std::string& depois) {
    std::string erro;
    Jogo j = abrir(c, "a");
    if (!j.n || !ate(j, c, antes, 1200)) return;
    CONFERE(!j.n->trocar_disco(5, erro) && !erro.empty() && j.n->disco_atual() == 0, "%s: trocou por um disco que não existe", c.id.c_str());
    // A tampa abre, fica aberta e só depois o disco novo aparece.
    const bool foi = j.n->trocar_disco(1, erro);
    CONFERE(foi, "%s: %s", c.id.c_str(), erro.c_str());
    if (!foi) return;
    if (!ate(j, c, antes + aberta, rhemu::Core::kQuadrosTampa - 5)) return;
    const std::string meio = tmp + "/meio.state", fim = tmp + "/fim.state";
    CONFERE(rhemu::salvar_estado_arquivo(*j.n, meio, erro), "%s: %s", c.id.c_str(), erro.c_str());
    if (!ate(j, c, antes + aberta + depois, 900)) return;
    CONFERE(j.n->disco_atual() == 1, "%s: disco %zu", c.id.c_str(), j.n->disco_atual());
    // O estado lembra o disco: num console aberto agora com o disco 1, ele volta com o 2 no leitor e o jogo segue igual.
    CONFERE(rhemu::salvar_estado_arquivo(*j.n, fim, erro), "%s: %s", c.id.c_str(), erro.c_str());
    Jogo k = abrir(c, "b");
    if (!k.n || !k.rodar(3)) return;
    CONFERE(rhemu::carregar_estado_arquivo(*k.n, fim, erro) && k.n->disco_atual() == 1, "%s: o estado do disco 2 (%s)", c.id.c_str(), erro.c_str());
    const size_t dj = j.quadros.size(), dk = k.quadros.size();
    if (!j.rodar(30) || !k.rodar(30)) return;
    CONFERE(std::equal(j.quadros.begin() + (long)dj, j.quadros.end(), k.quadros.begin() + (long)dk), "%s: o estado do disco 2 seguiu diferente", c.id.c_str());
    // Salvo com a tampa aberta: ao carregar ela fecha, com o disco que ia entrar.
    CONFERE(rhemu::carregar_estado_arquivo(*k.n, meio, erro) && k.n->disco_atual() == 1, "%s: o estado do meio da troca (%s)", c.id.c_str(), erro.c_str());
    if (c.id == "dc") ate(k, c, antes + aberta + depois, 900);   // no PS1 e no PS2, o texto do programa não faz parte do estado
    else k.rodar(60);
    // Sem o disco 2 na lista, o estado dele é recusado com o motivo.
    Jogo s = abrir(c, "c");
    s.n->definir_discos({c.discos[0]}, 0);
    CONFERE(!rhemu::carregar_estado_arquivo(*s.n, fim, erro) && erro.find("disco 2") != erro.npos, "%s: sem o disco 2: \"%s\"", c.id.c_str(), erro.c_str());
    // Reiniciar começa pelo disco que está no leitor, como no console.
    j.n->reiniciar();
    const size_t d = antes.rfind("disco ");
    std::string dois = antes;
    dois[d + 6] = '2';
    if (c.id == "ps2") dois = "disco 02\n";
    if (!j.rodar(1)) return;
    bool ok = false;
    for (int q = 0; q < 1200 && !ok; q++) { j.rodar(1); const std::string t = escrito(j, c); ok = t.size() >= dois.size() && t.compare(t.size() - dois.size(), dois.size(), dois) == 0 && (c.id != "dc" || t == dois); }
    CONFERE(ok, "%s: depois de reiniciar\n%s", c.id.c_str(), escrito(j, c).c_str());
    std::printf("%s: troca de disco conferida\n", c.id.c_str());
}

void saturn_cd() {
    rhemu::sat::BlocoCd b;
    b.mudou = [](void*) {};
    std::string erro;
    CONFERE(b.disco.abrir(saturn(1), erro), "%s", erro.c_str());
    b.reiniciar(0);
    uint64_t t = 0;
    const auto andar = [&](uint64_t n) { for (const uint64_t f = t + n; t < f;) t = std::min(f, std::max(t + 1, b.evento())), b.andar(t); };
    const auto cmd = [&](uint16_t a, uint16_t c = 0, uint16_t d = 0, uint16_t e = 0) { b.e.hirq &= (uint16_t)~1; b.esc(0x18, a, t), b.esc(0x1C, c, t), b.esc(0x20, d, t), b.esc(0x24, e, t); andar(b.hz / 1000); return b.e.resp[0]; };
    cmd(0xE000), b.e.hirq = 0;
    CONFERE(cmd(0x0000) >> 8 == rhemu::sat::BlocoCd::Pausa && b.e.autenticado, "saturn: situação %x", b.e.resp[0]);
    b.abrir_tampa();
    CONFERE((b.e.hirq & b.Dchg) && (cmd(0x0000) >> 8 & 15) == rhemu::sat::BlocoCd::Aberto && !b.e.autenticado, "saturn: tampa aberta: %x, HIRQ %x", b.e.resp[0], b.e.hirq);
    cmd(0x1000, 150, 0, 16), andar(b.hz / 10);   // tocar com a tampa aberta não faz nada
    CONFERE((cmd(0x0000) >> 8 & 15) == rhemu::sat::BlocoCd::Aberto, "saturn: %x", b.e.resp[0]);
    b.e.hirq = 0;
    CONFERE(b.disco.abrir(saturn(2), erro), "%s", erro.c_str());
    b.fechar_tampa(t);
    CONFERE(b.e.hirq & b.Dchg, "saturn: sem o aviso do disco novo");
    CONFERE((cmd(0x0000) >> 8 & 15) == rhemu::sat::BlocoCd::Procurando, "saturn: %x", b.e.resp[0]);
    andar(b.hz);
    CONFERE((cmd(0x0000) >> 8 & 15) == rhemu::sat::BlocoCd::Pausa, "saturn: %x", b.e.resp[0]);
    std::printf("saturn: bloco de CD conferido\n");
}

void gd_registradores() {
    rhemu::dc::Disco d;
    std::string erro;
    uint32_t toca = 1, fad = 200, ini = 0, fim = 0, voltas = 0, pos = 0;
    uint8_t girando = 1;
    rhemu::dc::LeitorGd l(d, {toca, fad, ini, fim, voltas, pos, girando});
    CONFERE(d.abrir(dc(1), erro), "%s", erro.c_str());
    const auto pacote = [&](std::initializer_list<int> p) {
        uint8_t c[12] = {};
        std::copy(p.begin(), p.end(), c);
        l.esc(0x9C, 0xA0, 0);
        for (int k = 0; k < 12; k += 2) l.esc(0x80, (uint32_t)(c[k] | c[k + 1] << 8), 0);
        l.andar(0, 0);
        return l.ler(0x9C);
    };
    CONFERE((l.ler(0x8C) & 15) == 3 && !(pacote({0}) & 1), "gd: estado %x", l.ler(0x8C));
    l.esc(0x9C, 0xA0, 0);   // no meio de um pacote
    d = rhemu::dc::Disco(), l.abrir_tampa();
    CONFERE(l.ler(0x8C) == 6 && l.irq() && (l.ler(0x9C) & 1) && !toca, "gd: tampa aberta %x", l.ler(0x8C));
    CONFERE(pacote({0}) & 1, "gd: um comando com a tampa aberta passou");
    pacote({0x13, 0, 0, 0, 10});
    l.ler(0x80);
    CONFERE((l.ler(0x80) & 0xFF) == 2, "gd: o motivo não é \"não está pronto\"");
    CONFERE(d.abrir(dc(2), erro), "%s", erro.c_str());
    l.fechar_tampa();
    CONFERE((l.ler(0x8C) & 15) == 2, "gd: tampa fechada %x", l.ler(0x8C));
    CONFERE(l.e.sentido == 6 && l.e.asc == 0x28, "gd: sem o aviso do disco novo");
    pacote({0x13, 0, 0, 0, 10});
    l.ler(0x80);
    CONFERE((l.ler(0x80) & 0xFF) == 6, "gd: o motivo não é \"disco trocado\"");
    for (int k = 0; k < 3; k++) l.ler(0x80);
    CONFERE(!(pacote({0}) & 1), "gd: o disco novo não ficou pronto");
    std::printf("dc: leitor pelos registradores conferido\n");
}

void listas() {
    namespace pacote = rhemu::leitor::pacote;
    const std::string p = tmp + "/lista/ps1";
    fs::create_directories(p + "/sub");
    for (const char* n : {"Jogo (Disc 1).cue", "Jogo (Disc 1).bin", "Jogo (Disc 2).chd", "Jogo (Disc 2).iso", "Jogo (Disc 10).cue", "Jogo (Disc 3) (Rev 1).cue", "Outro (Disc 2).cue",
                          "Solto CD1.iso", "Solto CD2.iso", "sozinho.iso", "Discoteca 2.iso", "Discoteca 3.iso", "sub/a.chd", "sub/b.chd"}) gravar(p, n, texto("x"));
    const auto lista = [&](const std::string& c, size_t qual, const std::vector<std::string>& certo) {
        size_t q = 99;
        std::string s, e;
        const auto v = pacote::discos(p + "/" + c, q, &e);
        for (const std::string& x : v) s += x.substr(p.size() + 1) + "\n";
        bool ok = v.size() == certo.size() && q == qual;
        for (size_t k = 0; ok && k < v.size(); k++) ok = v[k] == p + "/" + certo[k];
        CONFERE(ok, "%s: disco %zu de\n%s(%s)", c.c_str(), q, s.c_str(), e.c_str());
    };
    const std::vector<std::string> tres = {"Jogo (Disc 1).cue", "Jogo (Disc 2).chd", "Jogo (Disc 10).cue"};
    lista("Jogo (Disc 1).cue", 0, tres), lista("Jogo (Disc 2).chd", 1, tres), lista("Jogo (Disc 10).cue", 2, tres);
    lista("Jogo (Disc 3) (Rev 1).cue", 0, {"Jogo (Disc 3) (Rev 1).cue"});
    lista("Solto CD2.iso", 1, {"Solto CD1.iso", "Solto CD2.iso"});
    lista("sozinho.iso", 0, {"sozinho.iso"}), lista("Discoteca 2.iso", 0, {"Discoteca 2.iso"});
    // O .m3u: comentário, BOM, fim de linha do Windows, pasta com \ e um arquivo que não está no cartão.
    gravar(p, "lista.m3u", texto("\xEF\xBB\xBF#EXTM3U\r\n\r\n  sub\\b.chd \r\nnao-tem.cue\r\n./sub/a.chd\r\nlista.m3u"));
    lista("lista.m3u", 0, {"sub/b.chd", "sub/a.chd"});
    CONFERE(pacote::jogo(p + "/lista.m3u") == p + "/sub/b.chd", "o .m3u não virou o primeiro disco");
    CONFERE(rhemu::sistema_do_caminho(p + "/lista.m3u") == "disco", "o .m3u não é um disco");
    gravar(p, "vazia.m3u", texto("# nada\nnao-tem.cue\n"));
    size_t q = 0;
    std::string e;
    CONFERE(pacote::discos(p + "/vazia.m3u", q, &e).empty() && !e.empty() && pacote::jogo(p + "/vazia.m3u", &e).empty(), "um .m3u sem discos abriu");
    std::printf("listas de discos conferidas\n");
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    tmp = argv[1];
    fs::remove_all(tmp), fs::create_directories(tmp + "/bios");
    listas(), saturn_cd(), gd_registradores();
    trocar({"ps1", {{"tty", "1"}}, {ps1(1), ps1(2)}}, "disco 1\n", "aberta 10\nler 580\n", "fechada 02\nid 2\ndisco 2\n");
    trocar({"ps2", {{"video3d", "processador"}}, {ps2(1), ps2(2)}}, "disco 01\n", "aberta, tipo 00\npronto 06\nmexeram 01\nmexeram 00\n", "fechada, tipo 14\nmexeram 01\ndisco 02\n");
    trocar({"dc", {{"video3d", "processador"}, {"bios", "livre"}}, {dc(1), dc(2)}}, "disco 1 2\n", "aberta 102 tipo 0\n", "fechada 106 2 tipo 10\ndisco 2 2\n");
    {   // o Saturn inteiro: troca, estado e reinício sem parar
        std::string erro;
        Jogo j = abrir({"saturn", {{"video3d", "processador"}, {"bios", "livre"}}, {saturn(1), saturn(2)}}, "s");
        if (j.n && j.rodar(120)) {
            CONFERE(j.n->trocar_disco(1, erro) && j.rodar(40) && rhemu::salvar_estado_arquivo(*j.n, tmp + "/sat.state", erro) && j.rodar(120), "saturn: %s", erro.c_str());
            CONFERE(rhemu::carregar_estado_arquivo(*j.n, tmp + "/sat.state", erro) && j.rodar(120) && j.n->disco_atual() == 1, "saturn: %s", erro.c_str());
            j.n->reiniciar(), j.rodar(60);
        }
    }
    return fim("discos");
}
