// RH-Emu — o que os núcleos da S4b têm em comum (D-81): as opções da CPU traduzida (cpu, comparar, cache, cache_mb,
// thread), o cache em disco por processador, o medidor e o status. Um console com duas CPUs (Mega Drive) tem duas
// CpuTraduzida no mesmo jogo.
#pragma once
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "jit/cache_disco.hpp"
#include "jit/descoberta.hpp"
#include "jit/executor.hpp"
#include "otimiza.hpp"
#include "rhemu/core.hpp"
#include "rhemu/medidor.hpp"

namespace rhemu {

struct OpcoesCpu {
    Otimiza ot;              // D-475: as otimizações que o dono liga
    jit::Motor motor = jit::motor_padrao();
    bool dos_chips = false;  // cpu=chips: a CPU do emulador de onde vieram os chips, quando ele tem uma (testes)
    bool comparar = false;
    bool thread = false;
    bool laco_espera = true; // laco_espera=0: roda todas as voltas dos laços de espera (D-245)
    bool conta_arm64 = false;  // conta_arm64=1: o status traz as instruções ARM64 por operação da IR (medição no PC, D-250)
    bool so_mapa = false;    // preconverter=1: só monta o console; o cache não abre (D-114)
    std::string pasta_cache;
    uint64_t limite = 1ull << 40;

    // Devolve true se a chave é uma destas; `refazer` = os executores precisam ser criados de novo.
    bool definir(const std::string& k, const std::string& v, bool& refazer) {
        refazer = false;
        const bool nao = v == "0" || v == "nao" || v == "não" || v == "false";
        if (k == "cpu") {
            jit::Motor m = motor;
            bool dc = false;
            if (v == "tradutor" || v == "jit") m = jit::motor_padrao();
            else if (v == "ir") m = jit::Motor::InterpretadorIR;
            else if (v == "interpretador" || v == "interp") m = jit::Motor::Referencia;
            else if (v == "chips") dc = true;
            else return true;
            refazer = m != motor || dc != dos_chips;
            motor = m;
            dos_chips = dc;
        } else if (k == "comparar") {
            refazer = comparar == nao;
            comparar = !nao;
        } else if (k == "laco_espera") {
            refazer = laco_espera == nao;
            laco_espera = !nao;
        } else if (k == "conta_arm64") {
            refazer = conta_arm64 == nao;
            conta_arm64 = !nao;
        } else if (k == "preconverter") {
            so_mapa = !nao;
        } else if (k == "cache") {
            pasta_cache = v;
        } else if (k == "cache_mb") {
            limite = (uint64_t)std::strtoull(v.c_str(), nullptr, 10) << 20;
        } else if (k == "thread") {
            thread = !nao;
        } else {
            return ot.definir(k, v);
        }
        return true;
    }
};

struct CpuTraduzida {
    jit::Contexto ctx;
    jit::Mapa mapa;
    std::unique_ptr<jit::CacheDisco> cache;  // antes do exec: o executor usa o cache até ser destruído
    std::unique_ptr<jit::Executor> exec;
    std::string aviso;
    std::string arquivo;        // do cache deste jogo; vazio = sem cache
    jit::Assinatura assinatura;
    // Laços de espera: ciclos pulados por segundo do console, contados a cada 60 quadros (D-248).
    uint64_t pulados_antes = 0, pulados_seg = 0;
    uint32_t quadros_pulados = 0;
    bool conta_arm64 = false;

    void contar_quadro() {   // uma vez por rodar_quadro
        if (++quadros_pulados < 60) return;
        pulados_seg = ctx.espera_pulados - pulados_antes, pulados_antes = ctx.espera_pulados, quadros_pulados = 0;
    }
    std::string texto_espera() const {
        if (!mapa.espera || !exec) return {};
        if (!exec->laco_espera()) return "Laços de espera: não são pulados\n";
        return "Laços de espera: " + std::to_string(exec->estatistica().lacos_espera) + " achados; " + std::to_string(pulados_seg) +
               " ciclos pulados por segundo (" + std::to_string(ctx.espera_pulados) + " desde o começo)\n";
    }

    void abrir_cache(const OpcoesCpu& o, const std::string& pasta_jogo, const jit::Tradutor& t) {
        fechar();
        arquivo.clear();
        if (o.pasta_cache.empty() || o.limite == 0) return;
        jit::Assinatura& a = assinatura = {};
        a.tradutor = t.versao();
        a.bits_pagina = mapa.bits_pagina;
        a.mascara_end = mapa.mascara_end();
        a.despacho_rapido = jit::OpcoesExecutor{}.despacho_rapido;
        arquivo = o.pasta_cache + "/" + pasta_jogo + "/" + t.nome() + ".rhc";
        if (o.so_mapa) return;
        cache = std::make_unique<jit::CacheDisco>(arquivo, a, o.limite);
        cache->abrir(aviso);
    }
    void criar(const OpcoesCpu& o, jit::Tradutor& t, jit::Referencia& r, size_t memoria = 16u << 20) {
        jit::OpcoesExecutor e;
        e.motor = o.motor;
        e.memoria = memoria;
        e.cache = cache.get();
        e.segundo_plano = o.thread;
        e.laco_espera = o.laco_espera;
        conta_arm64 = o.conta_arm64;
        exec.reset();
        exec = std::make_unique<jit::Executor>(t, r, ctx, mapa, e);
        exec->comparar(o.comparar && o.motor != jit::Motor::Referencia);
    }
    // Para partes_de_codigo: o que é igual em todos os consoles. Falta dizer as entradas, os bancos e as faixas.
    jit::ParteCodigo parte(const char* nome, jit::Tradutor& t) const {
        jit::ParteCodigo p;
        p.nome = nome, p.trad = &t, p.mapa = &mapa, p.arquivo = arquivo, p.assinatura = assinatura;
        return p;
    }
    void salvar_cache() {
        if (!cache) return;
        if (exec) {
            exec->receber();
            exec->exportar_para_cache();
        }
        std::string erro;
        if (cache->mudou()) cache->salvar(erro);
    }
    void fechar() {
        salvar_cache();
        exec.reset();
        cache.reset();
        aviso.clear();
    }
    // Troca uma faixa de páginas do mapa (`ler`/`esc` nulos = chip); só mexe no executor se algo mudou.
    void ligar(uint32_t ini, uint32_t n, uint8_t* ler, uint8_t* esc) {
        const uint32_t tp = mapa.tamanho_pagina(), p0 = ini >> mapa.bits_pagina;
        const uint32_t np = (n + tp - 1) >> mapa.bits_pagina;
        uint8_t** ml = mapa.ler.data() + p0;
        uint8_t** me = mapa.esc.data() + p0;
        bool mudou = false;
        for (uint32_t k = 0; k < np; k++) {
            const size_t o = (size_t)k << mapa.bits_pagina;
            uint8_t* l = ler ? ler + o : nullptr;
            uint8_t* e = esc ? esc + o : nullptr;
            mudou |= (ml[k] != l) | (me[k] != e);
            ml[k] = l;
            me[k] = e;
        }
        if (mudou && exec) exec->mapa_mudou(p0, (n + tp - 1) >> mapa.bits_pagina);
    }
    std::string status() const {
        std::string s = exec ? exec->descrever() : std::string();
        s += texto_espera();
        if (conta_arm64 && exec) s += exec->relatorio_arm64();
        if (!aviso.empty()) s += "Aviso do cache: " + aviso + "\n";
        return s;
    }
};

// Base dos núcleos: medidor com as partes cpu, video e audio (nos consoles em que os chips andam dentro da CPU, o
// tempo deles entra em "cpu", como no SNES).
class NucleoTraduzido : public Core {
public:
    void ligar_medidor(Medidor* m) override {
        medidor_ = m;
        if (!m) return;
        m->definir_partes({"cpu", "video", "audio"});
        parte_cpu_ = m->indice("cpu");
        parte_video_ = m->indice("video");
        parte_audio_ = m->indice("audio");
    }

    void quadro_atrasado(bool sim) override { op_.ot.pulo.atrasado(sim); }

protected:
    void entregar(Saida& s, const void* pixels, unsigned l, unsigned a, size_t passo) {
        Medidor::Trecho t(medidor_, parte_video_);
        Quadro q;
        q.pixels = pixels;
        q.largura = l;
        q.altura = a;
        q.passo = passo;
        q.formato = FormatoPixel::XRGB8888;
        s.video(q);
    }
    void entregar_som(Saida& s) {
        Medidor::Trecho t(medidor_, parte_audio_);
        if (!som_.empty()) s.audio(som_.data(), som_.size() / 2);
        som_.clear();
    }
    // Direções opostas juntas travam alguns jogos.
    static uint32_t sem_opostas(uint32_t b) {
        if ((b >> BotaoCima & 1) && (b >> BotaoBaixo & 1)) b &= ~(1u << BotaoBaixo);
        if ((b >> BotaoEsquerda & 1) && (b >> BotaoDireita & 1)) b &= ~(1u << BotaoDireita);
        return b;
    }

    OpcoesCpu op_;
    std::vector<int16_t> som_;  // estéreo a 48 kHz deste quadro
    Medidor* medidor_ = nullptr;
    int parte_cpu_ = -1, parte_video_ = -1, parte_audio_ = -1;
};

}  // namespace rhemu
