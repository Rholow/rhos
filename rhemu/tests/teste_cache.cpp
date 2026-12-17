// RH-Emu — testes do cache em disco e da thread de tradução (S3).
//
//  1. Arquivo do cache: gravar e ler de novo dá os mesmos blocos; versão diferente, arquivo cortado e
//     um byte trocado fazem o cache ser descartado; o limite tira os blocos velhos primeiro; a sessão
//     sobe a cada abertura; o uso tem meia-vida.
//  2. Os mais usados primeiro: blocos no nível rápido no cache, com usos diferentes, vão para a thread
//     na ordem do uso (do mais usado para o menos usado) e voltam otimizados.
//  3a. Uma ROM livre baixada na hora (240p test suite do NES, licença zlib) duas vezes: a 2ª rodada lê o
//      cache antes da primeira tela, não traduz nada e termina igual (imagem, RAM e registradores).
//  3b. A mesma ROM duas vezes, e a 2ª tem MENOS quadros acima de 33 ms. Os jogos de NES têm poucas centenas
//      de blocos e nenhum quadro deles passa de 33 ms nem com o cache vazio (D-64); por isso esta parte usa
//      uma ROM de estresse gerada aqui (livre, nunca vai para o git) com ~60 mil blocos diferentes, ~1.100
//      novos por quadro. A comparação é exigida ("exigir") no ARM64 pelo qemu com a IR interpretada: no PC
//      x86 a tradução é rápida demais para um quadro de NES passar de 33 ms, e com o gerador ARM64 o próprio
//      qemu traduz cada código gerado na 1ª execução, nas duas rodadas (um custo que o Switch não tem).
// Uso: teste_cache <pasta tests/externos> <pasta temporária> [quadros] [exigir|medir] [cpu da parte 3b]
//      (77 = ROM ausente; rode tests/baixar-externos.sh)
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../src/core/cpu6502/interpretador.hpp"
#include "../src/core/cpu6502/tradutor.hpp"
#include "../src/core/jit/cache_disco.hpp"
#include "../src/core/jit/executor.hpp"
#include "../src/core/nes/nes.hpp"
#include "rhemu/util.hpp"

using namespace rhemu;
namespace fs = std::filesystem;

static int falhas = 0;
static std::string g_cpu;  // "" = padrão do console (tradutor)
#define CONFERE(c, ...)                   \
    do {                                  \
        if (!(c)) {                       \
            std::printf("FALHOU: ");      \
            std::printf(__VA_ARGS__);     \
            std::printf("\n");            \
            falhas++;                     \
        }                                 \
    } while (0)

static bool ler(const std::string& c, std::vector<uint8_t>& d) {
    std::ifstream f(c, std::ios::binary);
    if (!f) return false;
    d.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}

// Um "console" mínimo de 6502: 64 KB de RAM direta, para traduzir blocos de verdade.
struct Mini {
    uint8_t mem[0x10000] = {};
    jit::Mapa mapa;
    jit::Contexto ctx;
    cpu6502::Tradutor trad{false};
    cpu6502::Interpretador ref{false};
    Mini() {
        mapa.preparar(16, 8);
        mapa.ligar(0, 0x10000, mem, true, true);
    }
    // Bloco i em $8000 + 16*i: LDA #i ; STA $10+i ; JMP para o próximo (o último volta ao primeiro).
    void escrever_blocos(int n) {
        for (int i = 0; i < n; i++) {
            const uint32_t a = 0x8000 + 16 * i, prox = i + 1 < n ? a + 16 : 0x8000;
            const uint8_t c[] = {0xA9, (uint8_t)i, 0x85, (uint8_t)(0x10 + i), 0x4C, (uint8_t)prox, (uint8_t)(prox >> 8)};
            std::memcpy(mem + a, c, sizeof c);
        }
    }
};

static jit::Assinatura assinatura_teste(uint32_t tradutor = 1) {
    jit::Assinatura a;
    a.tradutor = tradutor;
    return a;
}

static jit::EntradaCache entrada(Mini& m, uint32_t pc, uint8_t nivel, uint32_t usos) {
    jit::EntradaCache e;
    m.trad.traduzir(pc, m.mapa, e.ir);
    e.pc = pc;
    e.hash = jit::hash_codigo(e.ir.trechos, m.mapa.ler);
    e.nivel = nivel;
    e.usos = usos;
    if (nivel) jit::otimizar(e.ir);
    if (nivel) e.codigo.assign(64, 0x1F), e.sites.push_back({0x1234, 8});
    return e;
}

// ------------------------------------------------------------------ 1
static void teste_arquivo(const std::string& tmp) {
    std::printf("== 1. arquivo do cache ==\n");
    Mini m;
    m.escrever_blocos(8);
    const std::string arq = tmp + "/arquivo/2a03.rhc";
    fs::remove_all(tmp + "/arquivo");
    {
        jit::CacheDisco c(arq, assinatura_teste(), 1u << 20);
        std::string aviso;
        c.abrir(aviso);
        CONFERE(aviso.empty() && c.blocos() == 0 && c.sessao() == 1, "cache novo: aviso '%s', %zu blocos, sessão %u",
                aviso.c_str(), c.blocos(), c.sessao());
        for (int i = 0; i < 8; i++) c.guardar(entrada(m, 0x8000 + 16 * i, i % 2, 10 * i));
        c.usar(0x8000 + 16 * 7, c.por_uso()[0]->hash, 0);  // nada muda com 0
        std::string erro;
        CONFERE(c.salvar(erro), "salvar: %s", erro.c_str());
        CONFERE(fs::exists(arq), "o arquivo %s não existe", arq.c_str());
    }
    {
        jit::CacheDisco c(arq, assinatura_teste(), 1u << 20);
        std::string aviso;
        c.abrir(aviso);
        CONFERE(aviso.empty() && c.blocos() == 8 && c.blocos_otimizados() == 4 && c.sessao() == 2,
                "releitura: aviso '%s', %zu blocos (%zu otimizados), sessão %u", aviso.c_str(), c.blocos(),
                c.blocos_otimizados(), c.sessao());
        const jit::EntradaCache x = entrada(m, 0x8000 + 16 * 3, 1, 30);
        const jit::EntradaCache* y = c.procurar(x.pc, x.hash);
        CONFERE(y && y->ir.insts.size() == x.ir.insts.size() && y->codigo == x.codigo && y->sites.size() == 1 &&
                    y->usos == 30 && y->nivel == 1 && y->ir.trechos.size() == x.ir.trechos.size(),
                "o bloco $8030 não voltou igual");
        CONFERE(c.por_uso().front()->pc == 0x8000 + 16 * 7, "por_uso não começa pelo mais usado");
        // meia-vida: 70 de antes + 100 agora = 35 + 100
        c.usar(0x8000 + 16 * 7, c.por_uso().front()->hash, 100);
        std::string erro;
        c.salvar(erro);
        c.abrir(aviso);
        CONFERE(c.por_uso().front()->usos == 135 && c.por_uso().front()->sessao == 2 && c.sessao() == 3,
                "meia-vida: usos %u (esperado 135), sessão do bloco %u (esperado 2), sessão %u (esperado 3)",
                c.por_uso().front()->usos, c.por_uso().front()->sessao, c.sessao());
    }
    {  // versão diferente do tradutor: descartado
        jit::CacheDisco c(arq, assinatura_teste(2), 1u << 20);
        std::string aviso;
        c.abrir(aviso);
        CONFERE(c.blocos() == 0 && aviso.find("outra versão") != std::string::npos, "versão diferente: %zu blocos, aviso '%s'",
                c.blocos(), aviso.c_str());
    }
    {  // um byte trocado no meio: descartado
        std::vector<uint8_t> d;
        ler(arq, d);
        d[d.size() / 2] ^= 0x40;
        std::string erro;
        gravar_atomico(tmp + "/arquivo/estragado.rhc", d, erro);
        jit::CacheDisco c(tmp + "/arquivo/estragado.rhc", assinatura_teste(), 1u << 20);
        std::string aviso;
        c.abrir(aviso);
        CONFERE(c.blocos() == 0 && aviso.find("corrompido") != std::string::npos, "byte trocado: %zu blocos, aviso '%s'",
                c.blocos(), aviso.c_str());
        d.resize(d.size() - 100);
        gravar_atomico(tmp + "/arquivo/cortado.rhc", d, erro);
        jit::CacheDisco c2(tmp + "/arquivo/cortado.rhc", assinatura_teste(), 1u << 20);
        c2.abrir(aviso);
        CONFERE(c2.blocos() == 0 && !aviso.empty(), "arquivo cortado: %zu blocos", c2.blocos());
    }
    {  // limite: ficam os usados mais recentemente (o bloco 7, usado na sessão 2; os outros, na 1)
        std::string aviso, erro;
        const jit::EntradaCache sete = entrada(m, 0x8000 + 16 * 7, 1, 0);
        jit::CacheDisco d(arq, assinatura_teste(), 4 + 28 + 8 + 8 + sete.bytes_no_disco() + 8);
        d.abrir(aviso);
        d.salvar(erro);
        CONFERE(d.blocos() == 1 && d.procurar(sete.pc, sete.hash) != nullptr,
                "limite: ficaram %zu blocos (esperado só o usado mais recentemente)", d.blocos());
        CONFERE(d.estatistica().descartados_limite == 7, "limite: %u descartados (esperado 7)",
                d.estatistica().descartados_limite);
        jit::CacheDisco e(arq, assinatura_teste(), 1u << 20);
        e.abrir(aviso);
        CONFERE(e.blocos() == 1, "limite: o arquivo ficou com %zu blocos (esperado 1)", e.blocos());
    }
}

// ------------------------------------------------------------------ 2
static void teste_mais_usados(const std::string& tmp) {
    std::printf("== 2. os mais usados primeiro ==\n");
    Mini m;
    constexpr int n = 24;
    m.escrever_blocos(n);
    fs::remove_all(tmp + "/uso");
    jit::CacheDisco c(tmp + "/uso/2a03.rhc", assinatura_teste(), 1u << 20);
    std::string aviso;
    c.abrir(aviso);
    std::vector<uint32_t> usos(n);
    for (int i = 0; i < n; i++) {
        usos[i] = 1 + (uint32_t)((i * 7) % n) * 10;  // todos diferentes
        c.guardar(entrada(m, 0x8000 + 16 * i, 0, usos[i]));
    }
    // Metade fica fora da memória de agora (outro "banco"): mesmo assim a thread otimiza no cache.
    for (int i = n / 2; i < n; i++) m.mem[0x8000 + 16 * i + 1] ^= 0xFF;
    jit::OpcoesExecutor o;
    o.cache = &c;
    o.segundo_plano = true;
    o.fila_pausada = true;
    jit::Executor x(m.trad, m.ref, m.ctx, m.mapa, o);
    x.precarregar();
    CONFERE(x.estatistica().precarregados == n / 2, "precarregados %u (esperado %d)", x.estatistica().precarregados, n / 2);
    x.liberar_fila();
    CONFERE(x.esperar_fila(60), "a thread não terminou em 60 s");
    const auto& ordem = x.estatistica().ordem_fila;
    CONFERE(ordem.size() == (size_t)n, "a thread fez %zu trabalhos (esperado %d)", ordem.size(), n);
    uint32_t anterior = UINT32_MAX;
    bool em_ordem = true;
    for (uint32_t pc : ordem) {
        const uint32_t u = usos[(pc - 0x8000) / 16];
        if (u > anterior) em_ordem = false;
        anterior = u;
    }
    CONFERE(em_ordem, "a thread não seguiu a ordem de uso");
    CONFERE(x.estatistica().trocados == n / 2, "trocados %u (esperado %d)", x.estatistica().trocados, n / 2);
    CONFERE(c.blocos_otimizados() == (size_t)n, "otimizados no cache: %zu de %d", c.blocos_otimizados(), n);
    std::printf("   ordem da thread: %zu blocos, do mais usado (%u usos) ao menos usado (%u). %s\n", ordem.size(),
                usos[(ordem.front() - 0x8000) / 16], usos[(ordem.back() - 0x8000) / 16], x.descrever().c_str());
    // O código continua certo: roda o laço (metade otimizada pela thread, metade traduzida agora).
    for (int i = n / 2; i < n; i++) m.mem[0x8000 + 16 * i + 1] ^= 0xFF;
    x.esquecer_tudo();  // o teste escreveu no código por fora do console
    m.ctx.pc = 0x8000;
    x.rodar(2000);
    bool ok = true;
    for (int i = 0; i < n; i++) ok &= m.mem[0x10 + i] == i;
    CONFERE(ok, "o laço de blocos não escreveu $10..$%02X", 0x10 + n - 1);
}

// ------------------------------------------------------------------ 3
struct Rodada {
    int lentos = 0;         // quadros acima de 33 ms
    double pior_ms = 0, total_ms = 0, abrir_ms = 0;
    uint64_t hash = 0;
    jit::EstatisticaExecutor est;
    size_t blocos_cache = 0;
    std::string status;
};

static uint64_t hash_console(const nes::Console& n) {
    uint64_t h = xxh3(n.imagem(), 256 * 240 * 4);
    std::vector<uint8_t> v(0x800 + 4 * 10 + 4);
    for (uint32_t e = 0; e < 0x800; e++) v[e] = n.ler_ram(e);
    std::memcpy(v.data() + 0x800, n.contexto().regs, 40);
    std::memcpy(v.data() + 0x800 + 40, &n.contexto().pc, 4);
    return h ^ xxh3(v.data(), v.size()) * 3;
}

static Rodada rodar_rom(const std::vector<uint8_t>& rom, const std::string& pasta, int quadros, bool thread = true,
                        const std::string& cpu = "") {
    using relogio = std::chrono::steady_clock;
    Rodada r;
    auto n = std::make_unique<nes::Console>();
    n->definir_cache(pasta, 128ull << 20);
    n->definir_thread(thread);
    if (!cpu.empty()) {
        nes::ModoCpu m;
        if (nes::modo_de_texto(cpu, m)) n->configurar(m, false);
    }
    std::string erro;
    const auto t0 = relogio::now();
    if (!n->carregar(rom, erro)) {
        std::printf("ERRO ao carregar a ROM: %s\n", erro.c_str());
        falhas++;
        return r;
    }
    r.abrir_ms = std::chrono::duration<double, std::milli>(relogio::now() - t0).count();
    r.blocos_cache = n->cache() ? n->cache()->blocos() : 0;
    for (int q = 0; q < quadros; q++) {
        const auto a = relogio::now();
        n->quadro();
        const double ms = std::chrono::duration<double, std::milli>(relogio::now() - a).count();
        r.total_ms += ms;
        if (ms > r.pior_ms) r.pior_ms = ms;
        if (ms > 33.0) r.lentos++;
    }
    r.hash = hash_console(*n);
    // Fim da sessão: espera a thread terminar (para a 2ª rodada achar tudo otimizado) e grava.
    n->esperar_traducao(120);
    r.est = *n->estatistica();
    r.status = n->status();
    n.reset();
    return r;
}

// ROM de estresse (gerada aqui, livre, nunca vai para o git): UxROM (mapper 2) com 16 bancos de 16 KB.
// Os bancos 0 a 14 são uma corrente de blocos curtos e todos diferentes (0 ou 1 instrução sorteada + JMP
// para o próximo); a cada 32 blocos novos, um JSR para um laço de espera no banco fixo (código já
// traduzido). Assim cada quadro roda ~1.100 blocos nunca vistos e o resto do tempo em código conhecido,
// como um jogo grande entrando numa fase nova. O banco fixo ($C000) passa por todos os bancos em volta.
// São ~60 mil blocos.
static std::vector<uint8_t> rom_estresse() {
    constexpr int kBancos = 16, kPorTrecho = 32;
    std::vector<uint8_t> rom(16 + kBancos * 0x4000, 0xEA);
    const uint8_t cab[16] = {'N', 'E', 'S', 0x1A, kBancos, 0, 0x20, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    std::memcpy(rom.data(), cab, 16);
    uint32_t sorteio = 12345;
    auto sorte = [&](uint32_t n) {
        sorteio = sorteio * 1103515245u + 12345u;
        return (sorteio >> 16) % n;
    };
    const uint32_t volta = 0xC00E, espera = 0xC020;
    for (int k = 0; k < kBancos - 1; k++) {
        uint8_t* b = rom.data() + 16 + k * 0x4000;
        uint32_t pos = 0;
        int no_trecho = 0;
        while (pos + 2 + 3 + 3 + 3 < 0x4000 - 16) {
            if (++no_trecho == kPorTrecho) {
                no_trecho = 0;
                b[pos++] = 0x20;  // JSR espera
                b[pos++] = (uint8_t)espera;
                b[pos++] = (uint8_t)(espera >> 8);
            }
            if (sorte(2)) {
                static const uint8_t imm[] = {0xA9, 0x69, 0x29, 0x49, 0x09, 0xE0};  // LDA ADC AND EOR ORA CPX #
                static const uint8_t zp[] = {0x85, 0xA5, 0x65, 0xE6, 0x45};         // STA LDA ADC INC EOR zp
                static const uint8_t um[] = {0x8A, 0x0A, 0x4A, 0x2A, 0x18, 0x38, 0x98};  // sem TAY/LDX: Y é o banco
                switch (sorte(3)) {
                    case 0: b[pos++] = imm[sorte(sizeof imm)]; b[pos++] = (uint8_t)sorte(256); break;
                    case 1: b[pos++] = zp[sorte(sizeof zp)]; b[pos++] = (uint8_t)(0x20 + sorte(0xE0)); break;
                    default: b[pos++] = um[sorte(sizeof um)]; break;
                }
            }
            const uint32_t prox = 0x8000 + pos + 3;
            b[pos++] = 0x4C;
            b[pos++] = (uint8_t)prox;
            b[pos++] = (uint8_t)(prox >> 8);
        }
        b[pos++] = 0x4C;  // fim do banco: volta ao banco fixo
        b[pos++] = (uint8_t)volta;
        b[pos++] = (uint8_t)(volta >> 8);
    }
    uint8_t* f = rom.data() + 16 + (kBancos - 1) * 0x4000;  // banco fixo em $C000
    const uint8_t fixo[] = {
        0x78, 0xD8, 0xA2, 0xFF, 0x9A, 0xA0, 0x00,  // $C000 SEI CLD LDX #$FF TXS LDY #0
        0x98, 0x99, 0x00, 0xC1, 0x4C, 0x00, 0x80,  // $C007 laço: TYA STA $C100,Y (troca o banco) JMP $8000
        0xC8, 0xC0, kBancos - 1, 0xD0, 0xF4,       // $C00E volta: INY CPY #15 BNE laço
        0xA0, 0x00, 0x4C, 0x07, 0xC0,              //        LDY #0 JMP laço
    };
    std::memcpy(f, fixo, sizeof fixo);
    const uint8_t atraso[] = {0xA2, 0x91, 0xCA, 0xD0, 0xFD, 0x60};  // $C020 espera: LDX #145; DEX; BNE -3; RTS
    std::memcpy(f + 0x20, atraso, sizeof atraso);
    for (int i = 0; i < kBancos; i++) f[0x100 + i] = (uint8_t)i;  // tabela dos bancos (sem conflito de barramento)
    f[0x200] = 0x40;                                              // RTI
    const uint16_t vet[3] = {0xC200, 0xC000, 0xC200};             // NMI, RESET, IRQ
    for (int i = 0; i < 3; i++) {
        f[0x3FFA + 2 * i] = (uint8_t)vet[i];
        f[0x3FFB + 2 * i] = (uint8_t)(vet[i] >> 8);
    }
    return rom;
}

static void imprimir(const char* qual, const Rodada& r, int quadros) {
    std::printf("   %s: %d quadros acima de 33 ms (pior %.1f ms, média %.2f ms); abrir %.1f ms com %zu blocos no cache; "
                "%u traduzidos, %u do cache (%u antes da 1ª tela), %u trocados pela thread, código reusado %u, "
                "antecipado %u\n",
                qual, r.lentos, r.pior_ms, r.total_ms / quadros, r.abrir_ms, r.blocos_cache, r.est.traduzidos,
                r.est.do_cache, r.est.precarregados, r.est.trocados, r.est.codigo_reusado, r.est.codigo_antecipado);
}

// 3a. Programa de verdade baixado (240p test suite): o cache funciona e o resultado é o mesmo.
static void teste_rom_baixada(const std::string& externos, const std::string& tmp, bool& sem_rom) {
    std::printf("== 3a. a mesma ROM baixada duas vezes (240pee.nes, 600 quadros) ==\n");
    std::vector<uint8_t> rom;
    if (!ler(externos + "/240pee.nes", rom)) {
        std::printf("240pee.nes ausente em %s (rode tests/baixar-externos.sh)\n", externos.c_str());
        sem_rom = true;
        return;
    }
    const std::string pasta = tmp + "/cache-240pee";
    fs::remove_all(pasta);
    const Rodada a = rodar_rom(rom, pasta, 600);
    const Rodada b = rodar_rom(rom, pasta, 600);
    imprimir("1ª rodada", a, 600);
    imprimir("2ª rodada", b, 600);
    // A pasta do jogo: cache/nes-<xxh3 da ROM sem o cabeçalho>/2a03.rhc
    const std::string nome = jit::pasta_do_jogo("nes", "", rom.data() + 16, rom.size() - 16);
    CONFERE(nome.size() == 20 && nome.rfind("nes-", 0) == 0, "nome da pasta do jogo: %s", nome.c_str());
    CONFERE(fs::exists(pasta + "/" + nome + "/2a03.rhc"), "o cache não está em %s/%s/2a03.rhc", pasta.c_str(), nome.c_str());
    CONFERE(a.blocos_cache == 0 && b.blocos_cache >= 100, "blocos no cache ao abrir: %zu e %zu", a.blocos_cache, b.blocos_cache);
    CONFERE(b.est.precarregados >= b.blocos_cache * 9 / 10, "a 2ª rodada instalou só %u de %zu blocos antes da 1ª tela",
            b.est.precarregados, b.blocos_cache);
    CONFERE(b.est.traduzidos == 0, "a 2ª rodada ainda traduziu %u blocos", b.est.traduzidos);
    CONFERE(a.hash == b.hash, "o jogo terminou diferente nas duas rodadas (%016llx x %016llx)", (unsigned long long)a.hash,
            (unsigned long long)b.hash);
}

// 3b. Quadros acima de 33 ms: a ROM de estresse duas vezes, com a tradução na thread do console (o pior
// caso: o efeito do cache sozinho) e com a thread de tradução (o padrão do app).
static void teste_quadros_lentos(const std::string& tmp, int quadros, bool exigir) {
    const std::vector<uint8_t> rom = rom_estresse();
    for (const bool thread : {false, true}) {
        std::printf("== 3b. ROM de estresse duas vezes (%d quadros, CPU %s), tradução %s ==\n", quadros,
                    g_cpu.empty() ? "tradutor" : g_cpu.c_str(),
                    thread ? "na thread do 3º núcleo (padrão)" : "na thread do console");
        const std::string pasta = tmp + (thread ? "/cache-estresse-thread" : "/cache-estresse");
        fs::remove_all(pasta);
        const Rodada a = rodar_rom(rom, pasta, quadros, thread, g_cpu);
        const Rodada b = rodar_rom(rom, pasta, quadros, thread, g_cpu);
        imprimir("1ª rodada (cache vazio)", a, quadros);
        imprimir("2ª rodada (com cache) ", b, quadros);
        CONFERE(a.hash == b.hash, "a ROM de estresse terminou diferente nas duas rodadas");
        CONFERE(b.est.traduzidos * 20 < a.est.traduzidos, "a 2ª rodada traduziu %u blocos (a 1ª, %u)", b.est.traduzidos,
                a.est.traduzidos);
        if (!exigir) {
            std::printf("   (só medida: neste PC a tradução de um bloco de 6502 custa poucos microssegundos e nenhum "
                        "quadro de NES chega a 33 ms; a comparação é exigida no ARM64 pelo qemu)\n");
            continue;
        }
        if (!thread) {
            CONFERE(b.lentos < a.lentos, "a 2ª rodada teve %d quadros acima de 33 ms; a 1ª, %d", b.lentos, a.lentos);
        } else {
            CONFERE(b.lentos <= a.lentos, "com a thread, a 2ª rodada teve %d quadros acima de 33 ms; a 1ª, %d", b.lentos,
                    a.lentos);
        }
        std::printf("   %d -> %d quadros acima de 33 ms\n", a.lentos, b.lentos);
    }
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("uso: teste_cache <pasta tests/externos> <pasta temporária> [quadros] [exigir|medir] [cpu]\n");
        return 2;
    }
    const std::string externos = argv[1], tmp = argv[2];
    const int quadros = argc > 3 ? std::atoi(argv[3]) : 120;
    const bool exigir = argc > 4 && std::string(argv[4]) == "exigir";
    if (argc > 5) g_cpu = argv[5];
    fs::create_directories(tmp);
    teste_arquivo(tmp);
    teste_mais_usados(tmp);
    bool sem_rom = false;
    teste_rom_baixada(externos, tmp, sem_rom);
    teste_quadros_lentos(tmp, quadros, exigir);
    if (falhas) {
        std::printf("%d falha(s)\n", falhas);
        return 1;
    }
    if (sem_rom) return 77;
    std::printf("cache: tudo certo\n");
    return 0;
}
