// RH-Emu — S7 (D-114): Pré-converter e Otimizar em todos os consoles com tradutor.
//
// Para cada console, com um programa livre de verdade: (1) roda N quadros sem pré-converter e guarda o cache; (2) pré-converte
// numa pasta limpa, em fatias e com uma parada no meio; (3) confere quanto do código que o jogo usou já estava pronto; (4) roda os
// mesmos quadros com o cache pré-convertido: imagem e som têm de sair iguais. No fim, os consoles sem núcleo dizem por quê.
// Uso: teste_preconverter_todos <tests/externos> <pasta temporária> <cartucho de teste do SNES> [console...]
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include "../src/core/jit/descoberta.hpp"
#define XXH_INLINE_ALL
#include "../third_party/xxhash.h"
#include "rhemu/core.hpp"
#include "dados/nds.hpp"
#include "sat_disco.hpp"
#include "disco_ps2.hpp"
#include "imagens_teste.hpp"
#include "rhemu/preconversao.hpp"

using namespace rhemu;
namespace fs = std::filesystem;

static int falhas = 0;
#define CONFERE(c, ...) do { if (!(c)) std::printf("FALHOU: "), std::printf(__VA_ARGS__), std::printf("\n"), falhas++; } while (0)

struct Soma final : Saida {
    uint64_t h = 1;
    void video(const Quadro& q) override {
        const auto* p = static_cast<const uint8_t*>(q.pixels);
        for (unsigned y = 0; p && y < q.altura; y++) h = XXH3_64bits_withSeed(p + y * q.passo, q.largura * bytes_por_pixel(q.formato), h);
    }
    void audio(const int16_t* a, size_t n) override { h = XXH3_64bits_withSeed(a, n * 4, h); }
};

struct Caso { std::string sistema, jogo, bios; int quadros; double minimo; };   // mínimo: parte do código usado que a varredura acha

static std::unique_ptr<Core> abrir(const Caso& c, const std::string& raiz, bool montar, std::string& erro) {
    Pastas p;
    p.bios = raiz + "/bios", p.saves = raiz + "/saves", p.dados = raiz + "/dados";
    auto n = abrir_nucleo(c.sistema, p, erro);
    if (!n) return n;
    if (montar) n->definir_opcao("preconverter", "1");
    n->definir_opcao("cache", raiz + "/cache"), n->definir_opcao("cache_mb", "128"), n->definir_opcao("video3d", "processador"), n->definir_opcao("thread", "0");
    n->definir_opcao("vu_thread", "0");
    if (!n->carregar_jogo(c.jogo, erro)) n.reset();
    return n;
}
static uint64_t jogar(const Caso& c, const std::string& raiz, std::string& status) {
    std::string erro;
    Soma s;
    auto n = abrir(c, raiz, false, erro);
    CONFERE(n, "%s: %s", c.sistema.c_str(), erro.c_str());
    if (!n) return 0;
    Entrada e;
    for (int q = 0; q < c.quadros; q++) {
        e.jogador[0].botoes = q % 40 < 6 ? (q / 40 % 3 == 0 ? 1u << BotaoStart : q / 40 % 3 == 1 ? 1u << BotaoA : 1u << BotaoBaixo) : 0;
        n->definir_entrada(e), n->rodar_quadro(s);
    }
    status = n->status();
    return s.h;
}
static double ms(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); }

static void conferir(const Caso& c, const std::string& tmp) {
    const std::string sem = tmp + "/" + c.sistema + "-sem", com = tmp + "/" + c.sistema + "-com";
    for (const auto& r : {sem, com}) {
        fs::remove_all(r);
        for (const char* p : {"/bios", "/saves", "/dados", "/cache"}) fs::create_directories(r + p);
        if (!c.bios.empty()) fs::copy(c.bios, r + "/bios", fs::copy_options::overwrite_existing);
    }
    std::string st, erro;
    const uint64_t h = jogar(c, sem, st);

    CONFERE(situacao_cache(c.jogo, com + "/cache").tem_tradutor && !situacao_cache(c.jogo, com + "/cache").preconvertido, "%s: situação antes", c.sistema.c_str());
    auto t = criar_trabalho(TipoTrabalho::PreConverter, c.jogo, com + "/cache", 128u << 20);
    const auto t0 = std::chrono::steady_clock::now();
    bool parou = false;
    for (int k = 0; !t->passo(20) && k < 20000; k++)
        if (!parou && t->estado().fase == EstadoTrabalho::Traduzindo && t->estado().feitos * 3 > t->estado().total) t->suspender(), parou = true;
    std::printf("%s\n", t->relatorio().c_str());
    CONFERE(t->estado().fase == EstadoTrabalho::Pronto, "%s: não terminou", c.sistema.c_str());
    const SituacaoCache s = situacao_cache(c.jogo, com + "/cache");
    CONFERE(s.preconvertido && s.blocos_pre > 0 && s.sistema == c.sistema, "%s: situação \"%s\"", c.sistema.c_str(), s.texto.c_str());

    // Do código que o jogo rodou nestas páginas, quanto já estava pronto.
    std::vector<jit::ParteCodigo> pa, pb;
    {
        auto a = abrir(c, sem, true, erro), b = abrir(c, com, true, erro);
        if (!a || !b) return void(falhas++);
        a->partes_de_codigo(pa), b->partes_de_codigo(pb);
        CONFERE(!pa.empty() && pa.size() == pb.size(), "%s: sem partes", c.sistema.c_str());
        if (pa.empty() || pb.empty()) return;
        jit::CacheDisco ca(pa[0].arquivo, pa[0].assinatura, 256u << 20), cb(pb[0].arquivo, pb[0].assinatura, 256u << 20);
        std::string aviso;
        ca.abrir(aviso, false), cb.abrir(aviso, false);
        CONFERE(aviso.empty(), "%s: %s", c.sistema.c_str(), aviso.c_str());
        // Só o que está no cartucho ou no programa do disco: o que o jogo copia para a RAM não existe antes de jogar.
        size_t todos = 0, tinha = 0, fora = 0;
        const jit::Mapa& m = *pa[0].mapa;
        const auto& fx = pa[0].opcoes.faixas;
        for (const jit::EntradaCache* e : ca.por_uso()) {
            const uint32_t pg = (e->pc & m.mascara_end()) >> m.bits_pagina;
            const bool dentro = fx.empty() || std::any_of(fx.begin(), fx.end(), [&](const auto& f) { return e->pc >= f.first && e->pc < f.second; });
            if (!dentro || (pa[0].opcoes.so_rom && m.esc[pg])) { fora++; continue; }
            todos++;
            if (cb.procurar(e->pc, e->hash)) tinha++;
            else if (getenv("VER")) std::printf("   falta %08x (%u usos)\n", e->pc, e->usos);
        }
        const double parte = todos ? (double)tinha / todos : 0;
        std::printf("   %s: %zu de %zu blocos usados do programa já estavam prontos (%.0f%%); %zu em RAM; pré-converter levou %.0f ms\n", c.sistema.c_str(), tinha, todos, parte * 100, fora, ms(t0));
        CONFERE(parte >= c.minimo, "%s: só %.0f%% (mínimo %.0f%%)", c.sistema.c_str(), parte * 100, c.minimo * 100);
    }
    CONFERE(jogar(c, com, st) == h, "%s: a imagem ou o som mudaram com o jogo pré-convertido", c.sistema.c_str());

    auto o = criar_trabalho(TipoTrabalho::Otimizar, c.jogo, com + "/cache", 128u << 20);
    for (int k = 0; !o->passo(50) && k < 20000; k++) {}
    CONFERE(o->estado().fase == EstadoTrabalho::Pronto || o->estado().fase == EstadoTrabalho::NadaAFazer, "%s: %s", c.sistema.c_str(), o->relatorio().c_str());
}

int main(int argc, char** argv) {
    if (argc < 4) return 2;
    const std::string x = argv[1], tmp = argv[2];
    if (!fs::exists(x + "/gb/ucity.gbc")) return std::printf("sem tests/externos: pulado\n"), 77;
    std::vector<Caso> casos = {
        {"snes", argv[3], "", 240, 0.5},
        {"gb", x + "/gb/gb240p.gb", "", 300, 0.5},
        {"gbc", x + "/gb/ucity.gbc", "", 300, 0.5},
        {"gba", x + "/gba/ucity-advance.gba", "", 240, 0.5},
        {"sms", x + "/sega/SMSTestSuite.sms", "", 300, 0.5},
        {"gg", x + "/sega/GGTestSuite.gg", "", 300, 0.5},
        {"md", x + "/sega/sgdk.md", "", 300, 0.5},
        {"ps1", x + "/ps1/240p/240pTestSuitePS1-EMU.cue", x + "/ps1/bios/openbios.bin", 900, 0.2},
        {"ps2", tmp + "/ps2.iso", "", 200, 0.3},
        {"psp", tmp + "/psp.iso", "", 120, 0.3},
        {"n64", x + "/n64/N64NICCC/N64NICCC.N64", "", 120, 0.3},
        {"nds", tmp + "/teste.nds", "", 120, 0.3},
        {"dc", tmp + "/dc/teste.gdi", "", 200, 0.3},
        {"saturn", tmp + "/sat/teste.cue", "", 200, 0.3},
    };
    // PS2: o disco do teste ps2-disco. PSP: um programa livre do pspautotests dentro de uma ISO.
    fs::create_directories(tmp);
    const auto gravar = [](const std::string& c, const std::vector<uint8_t>& d) { std::ofstream(c, std::ios::binary).write((const char*)d.data(), (std::streamsize)d.size()); };
    gravar(tmp + "/ps2.iso", disco_ps2::montar_iso());
    gravar(tmp + "/teste.nds", {reinterpret_cast<const uint8_t*>(kRomNds), reinterpret_cast<const uint8_t*>(kRomNds) + sizeof kRomNds});
    dc_disco::gravar_gdi(tmp + "/dc"), sat_disco::gravar_cue(tmp + "/sat");
    std::ifstream f(x + "/pspautotests/demos/cubevfpu.prx", std::ios::binary);
    const std::vector<uint8_t> prog((std::istreambuf_iterator<char>(f)), {});
    gravar(tmp + "/psp.iso", ::montar_iso({{"UMD_DATA.BIN", std::vector<uint8_t>(16, 0x41)}, {"PSP_GAME/PARAM.SFO", sfo("TEST00000", "TESTE")}, {"PSP_GAME/SYSDIR/EBOOT.BIN", prog}}));
    std::set<std::string> so(argv + 4, argv + argc);
    for (const Caso& c : casos)
        if (so.empty() || so.count(c.sistema)) {
            if (!fs::exists(c.jogo)) { CONFERE(false, "falta %s", c.jogo.c_str()); continue; }
            conferir(c, tmp);
        }
    // Consoles que ainda não rodam: a biblioteca diz por quê, e o trabalho termina sem erro.
    if (so.empty() || so.count("outros")) {
        const std::string d = tmp + "/outros/jogos/3ds";
        fs::create_directories(d);
        std::ofstream(d + "/a.3ds", std::ios::binary) << std::string(0x100, '\1') + "NCSD" + std::string(0x3000, '\0');
        const SituacaoCache s = situacao_cache(d + "/a.3ds", tmp + "/outros/cache");
        CONFERE(!s.tem_tradutor && s.texto.find("ainda não roda") != std::string::npos, "3ds: \"%s\"", s.texto.c_str());
        auto t = criar_trabalho(TipoTrabalho::PreConverter, d + "/a.3ds", tmp + "/outros/cache", 1u << 20);
        t->passo(10);
        CONFERE(t->estado().fase == EstadoTrabalho::SemTradutor, "3ds: %s", t->relatorio().c_str());
        auto z = criar_trabalho(TipoTrabalho::PreConverter, x + "/gb/ucity.gbc", tmp + "/outros/cache", 0);
        z->passo(10);
        CONFERE(z->relatorio().find("cache_mb=0") != std::string::npos, "cache desligado: %s", z->relatorio().c_str());
    }
    std::printf("pré-converter em todos: %s\n", falhas ? "FALHOU" : "ok");
    return falhas ? 1 : 0;
}
