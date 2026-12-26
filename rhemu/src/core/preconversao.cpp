#include "rhemu/preconversao.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>

#include "arm/tradutor.hpp"
#include "cpu6502/tradutor.hpp"
#include "m68k/tradutor.hpp"
#include "mips/allegrex_tradutor.hpp"
#include "mips/ee.hpp"
#include "mips/tradutor.hpp"
#include "mips/vr4300_cpu.hpp"
#include "sh/tradutor.hpp"
#include "sm83/tradutor.hpp"
#include "w65816/tradutor.hpp"
#include "z80/tradutor.hpp"
#include "sistemas.hpp"
#include "jit/cache_disco.hpp"
#include "jit/descoberta.hpp"
#include "jit/fila_traducao.hpp"
#include "leitor/disco.hpp"
#include "leitor/leitor.hpp"
#include "leitor/pacote.hpp"
#include "nes/cartucho.hpp"
#include "nes/nes.hpp"
#include "rhemu/core.hpp"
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

// ------------------------------------------------------------------ o que é de todos os consoles
std::string chave_versao(const jit::Assinatura& a) {
    return std::to_string(a.formato) + "." + std::to_string(a.ir) + "." + std::to_string(a.tradutor) + "." + std::to_string(a.gerador);
}

// Um texto pequeno por jogo em cache/preconversao/, achado pelo caminho e pelo tamanho do arquivo: a biblioteca não precisa ler
// a ROM (ou o disco) inteira para dizer a situação de cada um.
std::string ficha(const std::string& jogo, const std::string& pasta_cache) {
    std::error_code ec;
    const uint64_t n = fs::file_size(fs::path(std::u8string(jogo.begin(), jogo.end())), ec);
    const std::string t = jogo + "|" + std::to_string(ec ? 0 : n);
    return pasta_cache + "/preconversao/" + jit::pasta_do_jogo("jogo", "", t.data(), t.size()) + ".txt";
}
std::string valor(const std::string& t, const std::string& chave) {
    const size_t p = t.rfind(chave + "=", 0) == 0 ? 0 : t.find("\n" + chave + "=");
    if (p == std::string::npos) return {};
    const size_t i = t.find('=', p) + 1;
    return t.substr(i, t.find('\n', i) - i);
}

// O console montado como ao ligar, sem rodar nada: o mesmo mapa, o mesmo tradutor e o mesmo arquivo de cache do jogo.
struct ConsoleMontado {
    std::unique_ptr<Core> nucleo;
    std::vector<jit::ParteCodigo> partes;

    bool montar(const std::string& sistema, const std::string& jogo, const std::string& pasta_cache, uint64_t limite, std::string& erro) {
        const std::string raiz = pasta_de(pasta_cache);
        Pastas p;
        p.bios = raiz + "/bios", p.saves = raiz + "/saves", p.dados = raiz + "/dados";
        nucleo = abrir_nucleo(sistema, p, erro);
        if (!nucleo) return false;
        for (const auto& [k, v] : {std::pair<const char*, std::string>{"preconverter", "1"}, {"cpu", "interpretador"}, {"video3d", "processador"},
                                   {"thread", "0"}, {"vu_thread", "0"}, {"cache", pasta_cache}, {"cache_mb", std::to_string(limite >> 20)}})
            nucleo->definir_opcao(k, v);
        const std::string dentro = leitor::pacote::jogo(jogo, &erro);
        if (dentro.empty() || !nucleo->carregar_jogo(dentro, erro)) return false;
        nucleo->partes_de_codigo(partes);
        if (partes.empty()) erro = "não achei o programa do jogo";
        return !partes.empty();
    }
};

const jit::ConfigGerador* gerador_de(const jit::ParteCodigo& p, jit::ConfigGerador& cfg) {
    if (jit::motor_padrao() != jit::Motor::Gerador) return nullptr;
    cfg = jit::config_do_gerador(*p.trad, *p.mapa, p.assinatura.despacho_rapido);
    return &cfg;
}

// Pré-converter de todos os consoles, menos o NES (que veio antes, na S3b, e tem o mapa dele aqui mesmo).
class PreConverter final : public TrabalhoJogo {
public:
    PreConverter(std::string sistema, std::string jogo, std::string pasta, uint64_t limite)
        : sis_(std::move(sistema)), jogo_(std::move(jogo)), pasta_(std::move(pasta)), limite_(limite) {}
    TipoTrabalho tipo() const override { return TipoTrabalho::PreConverter; }

    bool passo(double max_ms) override {
        const auto t0 = Relogio::now();
        if (est_.terminou()) return true;
        if (!desc_) {
            std::string erro;
            con_ = std::make_unique<ConsoleMontado>();
            if (!con_->montar(sis_, jogo_, pasta_, limite_, erro)) return falhar(erro);
            desc_ = std::make_unique<jit::Descoberta>(*parte().trad, *parte().mapa, opcoes());
            for (uint32_t e : parte().entradas) desc_->semear(e);
            est_.fase = EstadoTrabalho::Percorrendo, est_.texto = "percorrendo";
            return false;   // montar um disco já gastou a fatia
        }
        if (!desc_->percorrido()) {
            est_.fase = EstadoTrabalho::Percorrendo;
            desc_->percorrer(max_ms);
            est_.texto = "percorrendo: " + std::to_string(desc_->total()) + " blocos achados";
            return false;
        }
        est_.fase = EstadoTrabalho::Traduzindo;
        est_.total = desc_->total();
        if (!cache_) {
            cache_ = std::make_unique<jit::CacheDisco>(parte().arquivo, parte().assinatura, limite_);
            std::string aviso;
            cache_->abrir(aviso, false);
            if (!aviso.empty()) aviso_ = aviso;
            bytes_ = cache_->bytes();
        }
        jit::ConfigGerador cfg;
        const auto t1 = Relogio::now();
        bool fim = desc_->traduzir(*cache_, gerador_de(parte(), cfg), std::max(0.5, max_ms - ms_desde(t0)));
        trabalho_ms_ += ms_desde(t1), desde_conta_ += ms_desde(t1);
        est_.feitos = desc_->feitos();
        est_.texto = "traduzindo: " + std::to_string(est_.feitos) + " de " + std::to_string(est_.total) + " blocos";
        // Um cache enorme demoraria para abrir junto com o jogo: para antes. O resto é traduzido jogando.
        if (desde_conta_ > 250 || fim) desde_conta_ = 0, bytes_ = cache_->bytes();
        if (!fim && bytes_ >= teto()) fim = cheio_ = true;
        if (!fim) {
            if (trabalho_ms_ >= std::max(kSalvarCadaMs, 10 * salvar_ms_)) gravar();
            return false;
        }
        const bool ok = gravar();
        if (!ok) return falhar("ao gravar o cache: " + erro_);
        const std::string m = "versao=" + chave_versao(parte().assinatura) + "\nblocos=" + std::to_string(est_.feitos) + "\narquivo=" + parte().arquivo + "\n";
        std::string erro;
        criar_pastas(pasta_ + "/preconversao");
        gravar_atomico(ficha(jogo_, pasta_), std::vector<uint8_t>(m.begin(), m.end()), erro);
        numeros_ = desc_->descrever();
        cache_.reset(), desc_.reset(), con_.reset();
        est_.fase = EstadoTrabalho::Pronto;
        est_.texto = "pré-convertido: " + std::to_string(est_.feitos) + " blocos, " + mb(bytes_) + (cheio_ ? " (parou no limite)" : "");
        return true;
    }
    // Solta também o console montado (dezenas de MB no PS2): a volta percorre de novo e pula o que já está no cache.
    void suspender() override {
        if (cache_) gravar();
        cache_.reset(), desc_.reset(), con_.reset();
        trabalho_ms_ = 0;
    }
    EstadoTrabalho estado() const override { return est_; }
    std::string relatorio() const override {
        std::string r = "Pré-converter " + jogo_ + " (" + sis_ + "): " + est_.texto;
        if (!numeros_.empty()) r += "\n  " + numeros_ + ".";
        if (!aviso_.empty()) r += "\n  Aviso do cache: " + aviso_ + ".";
        return r;
    }

private:
    const jit::ParteCodigo& parte() const { return con_->partes[0]; }
    uint64_t teto() const { return std::min<uint64_t>(limite_ / 4 * 3, 256u << 20); }
    jit::OpcoesDescoberta opcoes() const {
        jit::OpcoesDescoberta o = parte().opcoes;
        o.max_blocos = 150000;
        return o;
    }
    bool falhar(const std::string& e) {
        cache_.reset(), desc_.reset(), con_.reset();
        est_.fase = EstadoTrabalho::Erro, est_.texto = "ERRO: " + e;
        return true;
    }
    bool gravar() {
        trabalho_ms_ = 0;
        if (!cache_ || !cache_->mudou()) return true;
        const auto t = Relogio::now();
        const bool ok = cache_->salvar(erro_);
        salvar_ms_ = ms_desde(t);
        return ok;
    }
    std::string sis_, jogo_, pasta_, aviso_, erro_, numeros_;
    uint64_t limite_, bytes_ = 0;
    std::unique_ptr<ConsoleMontado> con_;   // antes da descoberta, que usa o tradutor e o mapa dele
    std::unique_ptr<jit::Descoberta> desc_;
    std::unique_ptr<jit::CacheDisco> cache_;
    double trabalho_ms_ = 0, desde_conta_ = 0, salvar_ms_ = 0;
    bool cheio_ = false;
    EstadoTrabalho est_;
};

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
        if (cart.prg_jan[0]) mapa.ligar(0x6000, 0x2000, cart.prg_jan[0], true, cart.prg_esc[0]);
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
            // Os da D-386 mais comuns; os outros são traduzidos ao jogar.
            case 9: grupos = {{0, 1}}; break;                              // MMC2
            case 10: case 67: case 68: case 70: case 71: case 72: case 73: case 78: case 89: case 93: case 94: case 152: case 232:
                grupos = {{0, 2}};
                break;
            case 97: case 180: grupos = {{2, 2}}; break;
            case 11: case 34: case 38: case 39: case 66: case 79: case 86: case 113: case 140: case 240: case 241:
                grupos = {{0, 4}};
                break;
            case 24: case 26: grupos = {{0, 2}, {2, 1}}; break;            // VRC6
            case 18: case 19: case 21: case 22: case 23: case 25: case 33: case 48: case 64: case 65: case 69: case 75: case 76: case 80:
            case 82: case 85: case 88: case 95: case 118: case 119: case 154: case 206: case 210:
                grupos = {{0, 1}, {1, 1}, {2, 1}};
                break;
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
// Com mais de uma CPU no cache (PS2: EE, VU0, VU1 e IOP; Mega Drive: 68000 e Z80), só a principal.
class Otimizar final : public TrabalhoJogo {
public:
    Otimizar(std::string sistema, std::string jogo, std::string pasta, uint64_t limite)
        : sis_(std::move(sistema)), jogo_(std::move(jogo)), pasta_(std::move(pasta)), limite_(limite) {}

    TipoTrabalho tipo() const override { return TipoTrabalho::Otimizar; }

    bool passo(double max_ms) override {
        const auto t0 = Relogio::now();
        if (est_.terminou()) return true;
        if (arquivo_.empty()) {
            std::string erro;
            if (sis_ == "nes") {
                std::vector<uint8_t> rom;
                if (!ler_arquivo(jogo_, rom, erro)) return falhar(erro);
                arquivo_ = nes::Console::arquivo_cache(pasta_, rom), assinatura_ = nes::Console::assinatura_cache();
                if (const jit::ConfigGerador* c = config_gerador()) cfg_ = *c, com_codigo_ = true;
            } else {
                ConsoleMontado con;
                if (!con.montar(sis_, jogo_, pasta_, limite_, erro)) return falhar(erro);
                arquivo_ = con.partes[0].arquivo, assinatura_ = con.partes[0].assinatura;
                com_codigo_ = gerador_de(con.partes[0], cfg_);
            }
            if (!existe(arquivo_)) {
                est_.fase = EstadoTrabalho::NadaAFazer;
                est_.texto = "sem cache ainda (jogue ou pré-converta antes)";
                return true;
            }
        }
        if (!cache_) {
            cache_ = std::make_unique<jit::CacheDisco>(arquivo_, assinatura_, limite_);
            std::string aviso;
            cache_->abrir(aviso, false);
            if (!aviso.empty()) aviso_ = aviso;
            // Os que faltam, do mais usado para o menos usado.
            falta_.clear();
            const jit::ConfigGerador* cfg = com_codigo_ ? &cfg_ : nullptr;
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
        const jit::ConfigGerador* cfg = com_codigo_ ? &cfg_ : nullptr;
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
    std::string sis_, jogo_, pasta_, arquivo_, aviso_;
    uint64_t limite_;
    jit::Assinatura assinatura_;
    jit::ConfigGerador cfg_;
    bool com_codigo_ = false;   // este aparelho guarda o código pronto
    std::unique_ptr<jit::CacheDisco> cache_;
    std::vector<std::pair<uint32_t, uint64_t>> falta_;
    size_t cursor_ = 0, feitos_ = 0, erros_ = 0;
    double trabalho_ms_ = 0;
    EstadoTrabalho est_;
};

// Consoles sem núcleo: o código traduzido depende do mapa de memória do console, que ainda não existe.
std::string sem_preconversao(const std::string& sis) {
    const Sistema* x = sistema_por_id(sis);
    return x && x->tradutor ? "sem pré-conversão: a CPU já tem tradutor, mas o console ainda não roda no RH-Emu" : leitor::fase_do_tradutor(sis);
}
jit::Assinatura assinatura_de_hoje(const std::string& sis) {
    jit::Assinatura a;
    if (sis == "snes") a.tradutor = w65816::Tradutor().versao();
    else if (sis == "gb" || sis == "gbc") a.tradutor = sm83::Tradutor().versao();
    else if (sis == "gba") a.tradutor = arm::Tradutor().versao();
    else if (sis == "sms" || sis == "gg") a.tradutor = z80::Tradutor().versao();
    else if (sis == "md") a.tradutor = m68k::Tradutor().versao();
    else if (sis == "ps1") a.tradutor = mips::Tradutor().versao();
    else if (sis == "psp") a.tradutor = allegrex::Tradutor().versao();
    else if (sis == "ps2") a.tradutor = ee::Tradutor().versao();
    else if (sis == "n64") a.tradutor = vr4300::Tradutor().versao();
    else if (sis == "nds") a.tradutor = arm::Tradutor(arm::Variante::V5TE).versao();
    else if (sis == "dc") a.tradutor = sh::TradutorSh<sh::Modelo::Sh4>().versao();
    else if (sis == "saturn") a.tradutor = sh::TradutorSh<sh::Modelo::Sh2>().versao();
    return a;
}
bool pode_preconverter(const std::string& sis) {
    const Sistema* x = sistema_por_id(sis);
    return x && x->nucleo && x->tradutor;
}

// Sistemas sem pré-conversão, ou com o cache desligado: o trabalho termina dizendo por quê.
class SemTradutor final : public TrabalhoJogo {
public:
    SemTradutor(TipoTrabalho t, std::string jogo, bool sem_cache) : tipo_(t), jogo_(std::move(jogo)), sem_cache_(sem_cache) {}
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
        est_.texto = info_.sistema + ": " + (sem_cache_ && pode_preconverter(info_.sistema) ? "o cache está desligado (cache=0)" : sem_preconversao(info_.sistema));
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
    bool sem_cache_;
    leitor::InfoJogo info_;
    EstadoTrabalho est_;
};

}  // namespace

static std::string sistema_do_jogo(const std::string& jogo) {
    std::string s = sistema_do_caminho(jogo);
    return s == "disco" ? leitor::sistema_do_disco(jogo) : s;
}

std::unique_ptr<TrabalhoJogo> criar_trabalho(TipoTrabalho tipo, const std::string& jogo, const std::string& pasta_cache,
                                             uint64_t limite) {
    const std::string sis = sistema_do_jogo(jogo);
    if (pode_preconverter(sis) && limite > 0) {
        if (tipo == TipoTrabalho::Otimizar) return std::make_unique<Otimizar>(sis, jogo, pasta_cache, limite);
        if (sis == "nes") return std::make_unique<PreConverterNes>(jogo, pasta_cache, limite);
        return std::make_unique<PreConverter>(sis, jogo, pasta_cache, limite);
    }
    return std::make_unique<SemTradutor>(tipo, jogo, limite == 0);
}

std::string preparar_thread_de_fundo() { return jit::configurar_thread_baixa(2, "rhemu-fundo"); }

SituacaoCache situacao_cache(const std::string& jogo, const std::string& pasta_cache) {
    SituacaoCache s;
    const std::string sis = sistema_do_jogo(jogo);
    if (sis != "nes") {
        s.sistema = sis;
        if (sis.empty()) {
            s.texto = "não lido: não reconheci o jogo";
            return s;
        }
        s.tem_tradutor = pode_preconverter(sis);
        if (!s.tem_tradutor) {
            s.texto = sem_preconversao(sis);
            return s;
        }
        s.nota = sis == "ps2" ? "O código das VUs e do processador de som traduz jogando."
                 : sis == "ps1" ? "O que o jogo carrega do disco depois do começo traduz jogando."
                 : sis == "psp" ? "Os módulos que o jogo carrega depois do começo traduzem jogando."
                 : sis == "n64" ? "O que o jogo carrega do cartucho depois do primeiro megabyte traduz jogando."
                 : sis == "nds" ? "As partes que o jogo troca na memória (overlays) traduzem jogando."
                 : sis == "dc"  ? "O que o jogo carrega do disco depois do começo traduz jogando."
                 : sis == "saturn" ? "O que o jogo carrega do disco depois do começo e o programa do som (68000) traduzem jogando."
                 : sis == "md"  ? "O programa do som (Z80) traduz jogando."
                                : "O código que o jogo copia para a RAM traduz jogando.";
        std::vector<uint8_t> d;
        std::string erro;
        s.texto = "traduz jogando; ainda não pré-convertido";
        if (!ler_arquivo(ficha(jogo, pasta_cache), d, erro)) return s;
        const std::string t(d.begin(), d.end());
        s.arquivo = valor(t, "arquivo");
        std::error_code ec;
        s.bytes = fs::file_size(fs::path(std::u8string(s.arquivo.begin(), s.arquivo.end())), ec);
        s.existe = !ec;
        if (ec) s.bytes = 0;
        s.preconvertido = s.existe && valor(t, "versao") == chave_versao(assinatura_de_hoje(sis));
        s.blocos_pre = std::strtoul(valor(t, "blocos").c_str(), nullptr, 10);
        if (s.preconvertido) s.texto = "pré-convertido, " + std::to_string(s.blocos_pre) + " blocos, " + mb(s.bytes);
        else if (s.existe) s.texto = "pré-convertido por outra versão do RH-Emu: faça de novo";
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
