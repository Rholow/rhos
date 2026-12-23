#include "rhemu/preconversao.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>

#include "cpu6502/tradutor.hpp"
#include "sistemas.hpp"
#include "jit/cache_disco.hpp"
#include "jit/descoberta.hpp"
#include "jit/fila_traducao.hpp"
#include "leitor/leitor.hpp"
#include "nes/cartucho.hpp"
#include "nes/nes.hpp"
#include "rhemu/util.hpp"

namespace fs = std::filesystem;

namespace rhemu {

namespace {

using Relogio = std::chrono::steady_clock;
double ms_desde(Relogio::time_point t0) { return std::chrono::duration<double, std::milli>(Relogio::now() - t0).count(); }

constexpr double kSalvarCadaMs = 2000;  // grava o cache a cada ~2 s de trabalho (perde pouco se desligar)

std::string pasta_de(const std::string& arquivo) {
    const auto b = arquivo.find_last_of('/');
    return b == std::string::npos ? std::string(".") : arquivo.substr(0, b);
}

std::string marcador(const std::string& arquivo_cache) { return pasta_de(arquivo_cache) + "/preconversao.txt"; }

std::string mb(uint64_t b) {
    char t[32];
    std::snprintf(t, sizeof t, "%.1f MB", b / (1024.0 * 1024.0));
    for (char& c : t)
        if (c == '.') c = ',';
    return t;
}

const jit::ConfigGerador* config_gerador() {
    // Só o aparelho que roda o código ARM64 guarda o código pronto (no PC x86, só a IR; P2).
    static jit::ConfigGerador cfg = [] {
        jit::ConfigGerador c;
        c.bits_pagina = 8;
        c.mascara_end = 0xFFFF;
        c.despacho_rapido = jit::OpcoesExecutor{}.despacho_rapido;
        return c;
    }();
    return jit::motor_padrao() == jit::Motor::Gerador ? &cfg : nullptr;
}

// ------------------------------------------------------------------ NES
// Mapa do NES como fica ao ligar (o mesmo do nes::Console) e as variantes das janelas trocáveis.
struct MapaNes {
    nes::Cartucho cart;
    uint8_t ram[0x800] = {};
    jit::Mapa mapa;
    jit::OpcoesDescoberta opcoes;

    bool montar(const std::vector<uint8_t>& rom, std::string& erro) {
        if (!cart.carregar(rom, erro)) return false;
        cart.reiniciar();
        mapa.preparar(16, 8);
        for (uint32_t e = 0; e < 0x2000; e += 0x800) mapa.ligar(e, 0x800, ram, true, true);
        mapa.ligar(0x6000, 0x2000, cart.prg_ram.data(), true, true);
        for (int i = 0; i < 4; i++) mapa.ligar(0x8000 + i * 0x2000, 0x2000, cart.prg_janela(i), true, false);
        opcoes.so_rom = true;
        opcoes.banco_ini = 0x8000;
        opcoes.banco_fim = 0x10000;
        // Janelas trocáveis por mapper: (primeira janela de 8 KB, quantas janelas por banco).
        std::vector<std::pair<int, int>> grupos;
        switch (cart.mapper) {
            case 1: grupos = {{0, 2}, {2, 2}}; break;   // MMC1: 16 KB em $8000 ou em $C000
            case 2: grupos = {{0, 2}}; break;           // UxROM: 16 KB em $8000
            case 4: grupos = {{0, 1}, {1, 1}, {2, 1}}; break;  // MMC3: 8 KB em $8000, $A000 e $C000
            case 7: grupos = {{0, 4}}; break;           // AxROM: 32 KB
            default: break;                             // NROM, CNROM: PRG fixa
        }
        const size_t n8 = cart.prg.size() / 0x2000;
        for (auto [ini, k] : grupos) {
            for (size_t b = 0; b + k <= n8; b += k) {
                std::vector<jit::TrocaPagina> tr;
                bool igual = true;
                for (int w = 0; w < k; w++) {
                    uint8_t* p = cart.prg.data() + (b + w) * 0x2000;
                    if (p != cart.prg_janela(ini + w)) igual = false;
                    for (uint32_t o = 0; o < 0x2000; o += 0x100)
                        tr.push_back({(uint32_t)(0x8000 + (ini + w) * 0x2000 + o) >> 8, p + o});
                }
                if (!igual) opcoes.variantes.push_back(std::move(tr));
            }
        }
        return true;
    }
};

uint32_t vetor(const jit::Mapa& m, uint32_t end) {
    const uint8_t* p = m.ler[end >> 8];
    const uint8_t* q = m.ler[(end + 1) >> 8];
    return p && q ? (uint32_t)(p[end & 0xFF] | q[(end + 1) & 0xFF] << 8) : 0;
}

class PreConverterNes final : public TrabalhoJogo {
public:
    PreConverterNes(std::string jogo, std::string pasta, uint64_t limite)
        : jogo_(std::move(jogo)), pasta_(std::move(pasta)), limite_(limite) {}

    TipoTrabalho tipo() const override { return TipoTrabalho::PreConverter; }

    bool passo(double max_ms) override {
        const auto t0 = Relogio::now();
        if (est_.terminou()) return true;
        if (!desc_) {
            if (!preparar()) return true;
            if (ms_desde(t0) >= max_ms) return false;
        }
        if (!desc_->percorrido()) {
            est_.fase = EstadoTrabalho::Percorrendo;
            desc_->percorrer(max_ms - ms_desde(t0));
            est_.texto = "percorrendo: " + std::to_string(desc_->total()) + " blocos achados";
            if (!desc_->percorrido()) return false;
        }
        est_.fase = EstadoTrabalho::Traduzindo;
        est_.total = desc_->total();
        if (!cache_) {
            cache_ = std::make_unique<jit::CacheDisco>(arquivo_, nes::Console::assinatura_cache(), limite_);
            std::string aviso;
            cache_->abrir(aviso, false);
            if (!aviso.empty()) aviso_ = aviso;
        }
        const double resta = max_ms - ms_desde(t0);
        const auto t1 = Relogio::now();
        const bool fim = desc_->traduzir(*cache_, config_gerador(), resta > 0.5 ? resta : 0.5);
        trabalho_ms_ += ms_desde(t1);
        est_.feitos = desc_->feitos();
        est_.texto = "traduzindo: " + std::to_string(est_.feitos) + " de " + std::to_string(est_.total) + " blocos";
        if (!fim) {
            if (trabalho_ms_ >= kSalvarCadaMs) {
                gravar();
                trabalho_ms_ = 0;
            }
            return false;
        }
        const bool ok = gravar();
        if (ok) {
            const std::string m = "tradutor=" + std::to_string(nes::Console::assinatura_cache().tradutor) +
                                  "\nblocos=" + std::to_string(desc_->total()) + "\n";
            std::string erro;
            gravar_atomico(marcador(arquivo_), std::vector<uint8_t>(m.begin(), m.end()), erro);
        }
        const uint64_t bytes = cache_->bytes();
        cache_.reset();
        est_.fase = ok ? EstadoTrabalho::Pronto : EstadoTrabalho::Erro;
        est_.texto = ok ? "pré-convertido: " + std::to_string(est_.total) + " blocos, " + mb(bytes)
                        : "ERRO ao gravar o cache: " + erro_;
        return true;
    }

    void suspender() override {
        if (cache_) {
            gravar();
            cache_.reset();
        }
        trabalho_ms_ = 0;
    }

    EstadoTrabalho estado() const override { return est_; }

    std::string relatorio() const override {
        std::string r = "Pré-converter " + jogo_ + ": " + est_.texto;
        if (!info_.sistema.empty()) r += "\n  Jogo: " + leitor::descrever(info_);
        if (desc_) r += "\n  " + desc_->descrever() + ".";
        if (!aviso_.empty()) r += "\n  Aviso do cache: " + aviso_ + ".";
        return r;
    }

private:
    bool preparar() {
        std::vector<uint8_t> rom;
        std::string erro;
        if (!ler_arquivo(jogo_, rom, erro) || !leitor::ler_cartucho(".nes", rom, info_, erro) || !mapa_.montar(rom, erro)) {
            est_.fase = EstadoTrabalho::Erro;
            est_.texto = "ERRO: " + erro;
            return false;
        }
        arquivo_ = nes::Console::arquivo_cache(pasta_, rom);
        desc_ = std::make_unique<jit::Descoberta>(trad_, mapa_.mapa, mapa_.opcoes);
        // Os três vetores (NMI, RESET, IRQ) no mapa de quando liga e, se a janela dos vetores troca de
        // banco (AxROM), em cada banco.
        for (size_t v = 0; v < desc_->variantes(); v++) {
            const jit::Mapa& m = desc_->mapa(v);
            if (v > 0 && m.ler[0xFF] == mapa_.mapa.ler[0xFF]) continue;
            for (uint32_t e : {0xFFFCu, 0xFFFAu, 0xFFFEu}) desc_->semear(vetor(m, e), (int)v);
        }
        est_.fase = EstadoTrabalho::Percorrendo;
        est_.texto = "percorrendo";
        return true;
    }

    bool gravar() {
        if (!cache_ || !cache_->mudou()) return true;
        return cache_->salvar(erro_);
    }

    std::string jogo_, pasta_, arquivo_, aviso_, erro_;
    uint64_t limite_;
    leitor::InfoJogo info_;
    MapaNes mapa_;
    cpu6502::Tradutor trad_{false};
    std::unique_ptr<jit::Descoberta> desc_;
    std::unique_ptr<jit::CacheDisco> cache_;
    double trabalho_ms_ = 0;
    EstadoTrabalho est_;
};

// Otimizar: termina no próprio cache os blocos no nível rápido e gera o código que falta.
class OtimizarNes final : public TrabalhoJogo {
public:
    OtimizarNes(std::string jogo, std::string pasta, uint64_t limite)
        : jogo_(std::move(jogo)), pasta_(std::move(pasta)), limite_(limite) {}

    TipoTrabalho tipo() const override { return TipoTrabalho::Otimizar; }

    bool passo(double max_ms) override {
        const auto t0 = Relogio::now();
        if (est_.terminou()) return true;
        if (arquivo_.empty()) {
            std::vector<uint8_t> rom;
            std::string erro;
            if (!ler_arquivo(jogo_, rom, erro)) return falhar(erro);
            arquivo_ = nes::Console::arquivo_cache(pasta_, rom);
            if (!existe(arquivo_)) {
                est_.fase = EstadoTrabalho::NadaAFazer;
                est_.texto = "sem cache ainda (jogue ou pré-converta antes)";
                return true;
            }
        }
        if (!cache_) {
            cache_ = std::make_unique<jit::CacheDisco>(arquivo_, nes::Console::assinatura_cache(), limite_);
            std::string aviso;
            cache_->abrir(aviso, false);
            if (!aviso.empty()) aviso_ = aviso;
            // Os que faltam, do mais usado para o menos usado.
            falta_.clear();
            const jit::ConfigGerador* cfg = config_gerador();
            for (const jit::EntradaCache* e : cache_->por_uso())
                if (e->nivel == 0 || (cfg && e->codigo.empty())) falta_.push_back({e->pc, e->hash});
            cursor_ = 0;
            if (est_.total == 0) est_.total = falta_.size();
            est_.feitos = est_.total - falta_.size();
            if (falta_.empty()) {
                cache_.reset();
                est_.fase = feitos_ ? EstadoTrabalho::Pronto : EstadoTrabalho::NadaAFazer;
                est_.texto = feitos_ ? "otimizado: " + std::to_string(feitos_) + " blocos" : "nada a otimizar";
                return true;
            }
        }
        est_.fase = EstadoTrabalho::Traduzindo;
        const jit::ConfigGerador* cfg = config_gerador();
        const auto t1 = Relogio::now();
        while (cursor_ < falta_.size() && ms_desde(t0) < max_ms) {
            const auto [pc, hash] = falta_[cursor_++];
            const jit::EntradaCache* e = cache_->procurar(pc, hash);
            if (!e) continue;
            jit::EntradaCache n = *e;
            if (n.nivel == 0) jit::otimizar(n.ir);
            std::string erro;
            if (!jit::validar(n.ir, &erro)) {
                erros_++;
                continue;
            }
            n.nivel = 1;
            if (cfg) {
                jit::CodigoGerado cg;
                if (jit::gerar_arm64(n.ir, *cfg, cg, &erro)) {
                    n.codigo = std::move(cg.codigo);
                    n.sites = std::move(cg.sites);
                }
            }
            cache_->guardar(std::move(n));
            feitos_++;
        }
        trabalho_ms_ += ms_desde(t1);
        est_.feitos = est_.total - (falta_.size() - cursor_);
        est_.texto = "otimizando: " + std::to_string(est_.feitos) + " de " + std::to_string(est_.total) + " blocos";
        if (cursor_ < falta_.size()) {
            if (trabalho_ms_ >= kSalvarCadaMs) {
                std::string erro;
                cache_->salvar(erro);
                trabalho_ms_ = 0;
            }
            return false;
        }
        std::string erro;
        const bool ok = !cache_->mudou() || cache_->salvar(erro);
        cache_.reset();
        est_.fase = ok ? EstadoTrabalho::Pronto : EstadoTrabalho::Erro;
        est_.texto = ok ? "otimizado: " + std::to_string(feitos_) + " blocos" : "ERRO ao gravar o cache: " + erro;
        return true;
    }

    void suspender() override {
        if (cache_) {
            std::string erro;
            if (cache_->mudou()) cache_->salvar(erro);
            cache_.reset();  // a volta relê do disco e refaz a lista do que falta
        }
        trabalho_ms_ = 0;
    }

    EstadoTrabalho estado() const override { return est_; }
    std::string relatorio() const override {
        std::string r = "Otimizar " + jogo_ + ": " + est_.texto;
        if (erros_) r += ", " + std::to_string(erros_) + " erros";
        if (!aviso_.empty()) r += ". Aviso do cache: " + aviso_;
        return r + ".";
    }

private:
    bool falhar(const std::string& e) {
        est_.fase = EstadoTrabalho::Erro;
        est_.texto = "ERRO: " + e;
        return true;
    }
    std::string jogo_, pasta_, arquivo_, aviso_;
    uint64_t limite_;
    std::unique_ptr<jit::CacheDisco> cache_;
    std::vector<std::pair<uint32_t, uint64_t>> falta_;
    size_t cursor_ = 0, feitos_ = 0, erros_ = 0;
    double trabalho_ms_ = 0;
    EstadoTrabalho est_;
};

// Pré-converter e Otimizar só existem para o NES. Console pronto: diz que a tradução é feita jogando.
std::string sem_preconversao(const std::string& sis) {
    const Sistema* x = sistema_por_id(sis);
    if (x && x->nucleo) return "traduz enquanto joga e guarda no cache; ainda sem pré-conversão";
    return leitor::fase_do_tradutor(sis);
}

// Sistemas sem pré-conversão: o leitor roda (o ponto de entrada já aparece) e o trabalho termina dizendo
// em que fase o tradutor entra.
class SemTradutor final : public TrabalhoJogo {
public:
    SemTradutor(TipoTrabalho t, std::string jogo) : tipo_(t), jogo_(std::move(jogo)) {}
    TipoTrabalho tipo() const override { return tipo_; }
    bool passo(double) override {
        if (est_.terminou()) return true;
        std::string erro;
        if (!leitor::ler_jogo(jogo_, info_, erro)) {
            est_.fase = EstadoTrabalho::Erro;
            est_.texto = "ERRO: " + erro;
            return true;
        }
        est_.fase = EstadoTrabalho::SemTradutor;
        est_.texto = info_.sistema + ": " + sem_preconversao(info_.sistema);
        return true;
    }
    void suspender() override {}
    EstadoTrabalho estado() const override { return est_; }
    std::string relatorio() const override {
        return std::string(tipo_ == TipoTrabalho::PreConverter ? "Pré-converter " : "Otimizar ") + jogo_ + ": " +
               est_.texto + (info_.sistema.empty() ? "" : "\n  Jogo: " + leitor::descrever(info_));
    }

private:
    TipoTrabalho tipo_;
    std::string jogo_;
    leitor::InfoJogo info_;
    EstadoTrabalho est_;
};

}  // namespace

std::unique_ptr<TrabalhoJogo> criar_trabalho(TipoTrabalho tipo, const std::string& jogo, const std::string& pasta_cache,
                                             uint64_t limite) {
    if (leitor::sistema_pela_extensao(jogo) == "nes" && limite > 0) {
        if (tipo == TipoTrabalho::PreConverter) return std::make_unique<PreConverterNes>(jogo, pasta_cache, limite);
        return std::make_unique<OtimizarNes>(jogo, pasta_cache, limite);
    }
    return std::make_unique<SemTradutor>(tipo, jogo);
}

std::string preparar_thread_de_fundo() { return jit::configurar_thread_baixa(2, "rhemu-fundo"); }

SituacaoCache situacao_cache(const std::string& jogo, const std::string& pasta_cache) {
    SituacaoCache s;
    const std::string sis = leitor::sistema_pela_extensao(jogo);
    if (sis != "nes") {
        leitor::InfoJogo info;
        std::string erro;
        if (leitor::ler_jogo(jogo, info, erro)) {
            s.sistema = info.sistema;
            s.texto = sem_preconversao(info.sistema);
        } else {
            s.texto = "não lido: " + erro;
        }
        return s;
    }
    s.sistema = "nes";
    s.tem_tradutor = true;
    std::vector<uint8_t> rom;
    std::string erro;
    if (!ler_arquivo(jogo, rom, erro)) {
        s.texto = "não lido: " + erro;
        return s;
    }
    s.arquivo = nes::Console::arquivo_cache(pasta_cache, rom);
    std::error_code ec;
    s.bytes = fs::file_size(fs::path(std::u8string(s.arquivo.begin(), s.arquivo.end())), ec);
    s.existe = !ec;
    if (ec) s.bytes = 0;
    std::vector<uint8_t> m;
    if (s.existe && ler_arquivo(marcador(s.arquivo), m, erro)) {
        const std::string t(m.begin(), m.end());
        const std::string v = "tradutor=" + std::to_string(nes::Console::assinatura_cache().tradutor) + "\n";
        if (t.rfind(v, 0) == 0) {
            s.preconvertido = true;
            if (auto p = t.find("blocos="); p != std::string::npos) s.blocos_pre = std::strtoul(t.c_str() + p + 7, nullptr, 10);
        }
    }
    if (s.preconvertido) s.texto = "pré-convertido, " + std::to_string(s.blocos_pre) + " blocos, " + mb(s.bytes);
    else if (s.existe) s.texto = "cache de " + mb(s.bytes);
    else s.texto = "sem cache";
    return s;
}

}  // namespace rhemu
