// Teste do tradutor 6502 com o teste funcional de Klaus Dormann (tests/baixar-externos.sh).
// Roda o teste inteiro pelo despachante:
//   1. interpretador da IR;
//   2. gerador nativo (x86-64 no PC; ARM64 no qemu ou no Switch);
//   3. gerador nativo + cache em disco frio + reotimizador em segundo plano;
//   4. de novo, com o cache já cheio (os blocos vêm do disco, sem traduzir).
// Sucesso = o PC para em $3469 (laço "jmp *" do teste passado).
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

#include "../src/cpu/mos6502.h"

using namespace rh;
using namespace rh::tr;

namespace {

struct Sistema {
    uint8_t ram[65536];
    tr::Despachante* d = nullptr;
};
uint32_t ler8(void* u, uint32_t e) { return ((Sistema*)u)->ram[e & 0xFFFF]; }
void esc8(void* u, uint32_t e, uint32_t v) {
    auto* s = (Sistema*)u;
    s->ram[e & 0xFFFF] = (uint8_t)v;
    s->d->avisar_escrita(e);
}

struct Saida {
    bool passou = false;
    uint32_t pc = 0;
    uint64_t ciclos = 0;
    double ms = 0;
    EstatisticaDespachante est;
};

Saida rodar(const std::vector<uint8_t>& imagem, Execucao ex, CacheTraducao* cache, Reotimizador* reot) {
    static Sistema s;
    std::memcpy(s.ram, imagem.data(), 65536);
    cpu::Mos6502 cpu(cpu::Mos6502::Variante::NMOS, ler8, &s);
    Contexto ctx;
    ctx.usuario = &s;
    ctx.ler8 = ler8;
    ctx.esc8 = esc8;
    ctx.regs[cpu::Mos6502::S] = 0xFF;
    OpcoesDespachante o;
    o.execucao = ex;
    o.cache = cache;
    o.reotimizador = reot;
    Despachante d(cpu, ctx, o);
    s.d = &d;
    auto t0 = std::chrono::steady_clock::now();
    // Fim: a instrução em `pc` salta para ela mesma ("jmp *" ou "bxx *"): sucesso ou armadilha de erro.
    auto armadilha = [&](uint32_t pc) {
        const uint8_t op = s.ram[pc], b1 = s.ram[(pc + 1) & 0xFFFF], b2 = s.ram[(pc + 2) & 0xFFFF];
        if (op == 0x4C) return (uint32_t)(b1 | b2 << 8) == pc;
        return (op & 0x1F) == 0x10 && b1 == 0xFE;
    };
    uint32_t pc = 0x0400;
    uint64_t passos = 0;
    while (passos++ < 200000000ull) {
        uint32_t prox = d.executar(pc);
        if (prox == pc && armadilha(pc)) break;
        pc = prox;
    }
    Saida r;
    r.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    r.pc = pc;
    r.passou = pc == 0x3469;
    r.ciclos = ctx.regs[cpu::Mos6502::CICLOS];
    r.est = d.estatistica();
    return r;
}

void mostrar(const char* nome, const Saida& s) {
    std::printf("%-34s %s pc=%04x ciclos=%llu %.0f ms | traduzidos=%u do_cache=%u reotimizados=%u invalidados=%u "
                "interp=%u\n",
                nome, s.passou ? "PASSOU" : "FALHOU", s.pc, (unsigned long long)s.ciclos, s.ms, s.est.traduzidos,
                s.est.do_cache, s.est.reotimizados_trocados, s.est.invalidados, s.est.no_interpretador);
}

}  // namespace

int main(int argc, char** argv) {
    std::string arq = argc > 1 ? argv[1] : "tests/externos/6502_functional_test.bin";
    std::FILE* f = std::fopen(arq.c_str(), "rb");
    if (!f) {
        std::printf("PULADO: falta %s (rode tests/baixar-externos.sh)\n", arq.c_str());
        return 77;
    }
    std::vector<uint8_t> img(65536);
    size_t n = std::fread(img.data(), 1, img.size(), f);
    std::fclose(f);
    if (n != 65536) { std::printf("arquivo curto\n"); return 1; }

    int falhas = 0;
    auto a = rodar(img, Execucao::Interpretador, nullptr, nullptr);
    mostrar("interpretador da IR", a);
    falhas += !a.passou;

    if (kTemAlvoNativo) {
        auto b = rodar(img, Execucao::Gerador, nullptr, nullptr);
        mostrar(kAlvoNativo == Alvo::X64 ? "gerador x86-64" : "gerador arm64", b);
        falhas += !b.passou;
        if (b.ciclos != a.ciclos) { std::printf("FALHOU: ciclos diferentes do interpretador\n"); falhas++; }

        const std::string pasta = (std::filesystem::temp_directory_path() / "rhemu-teste-cache").string();
        std::filesystem::remove_all(pasta);
        const std::string arquivo = pasta + "/teste6502/6502.rhc";
        uint32_t versao = 1;
        {
            CacheTraducao cache(arquivo, versao);
            cache.abrir();
            Reotimizador reot(&cache, {});
            auto c = rodar(img, Execucao::Gerador, &cache, &reot);
            reot.esperar_fila_vazia();
            mostrar("gerador + cache frio + reotimizador", c);
            std::printf("  cache: %zu blocos, %zu otimizados, reotimizados %zu\n", cache.blocos(),
                        cache.blocos_otimizados(), reot.feitos());
            falhas += !c.passou;
        }
        {
            CacheTraducao cache(arquivo, versao);
            size_t lidos = cache.abrir();
            auto d = rodar(img, Execucao::Gerador, &cache, nullptr);
            mostrar("gerador + cache do disco", d);
            std::printf("  cache: %zu blocos lidos do disco\n", lidos);
            falhas += !d.passou;
            if (d.est.do_cache == 0) { std::printf("FALHOU: nada veio do cache\n"); falhas++; }
            if (d.ciclos != a.ciclos) { std::printf("FALHOU: ciclos diferentes com o cache\n"); falhas++; }
        }
        {
            CacheTraducao outra_versao(arquivo, versao + 1);  // tradutor mudou: o cache velho não vale
            size_t lidos = outra_versao.abrir();
            if (lidos != 0) { std::printf("FALHOU: cache de outra versão foi aceito\n"); falhas++; }
            else std::printf("cache de outra versão do tradutor: descartado (ok)\n");
        }
        std::filesystem::remove_all(pasta);
    }
    std::printf("%s\n", falhas ? "FALHOU" : "OK");
    return falhas ? 1 : 0;
}
