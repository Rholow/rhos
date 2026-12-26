#include "nes.hpp"

#include <cstdio>
#include <cstring>

#include "serial.hpp"

namespace rhemu::nes {

using cpu6502::Interpretador;

const char* nome_modo(ModoCpu m) {
    switch (m) {
        case ModoCpu::Tradutor: return "tradutor";
        case ModoCpu::IR: return "ir";
        default: return "interpretador";
    }
}

bool modo_de_texto(const std::string& s, ModoCpu& m) {
    if (s == "tradutor" || s == "jit") m = ModoCpu::Tradutor;
    else if (s == "ir") m = ModoCpu::IR;
    else if (s == "interpretador" || s == "interp") m = ModoCpu::Interpretador;
    else return false;
    return true;
}

Console::Console() {
    mapa_.preparar(16, 8);
    mapa_.chip = this;
    mapa_.chip_ler = chip_ler_c;
    mapa_.chip_esc = chip_esc_c;
    ctx_.usuario = this;
    apu_.ler_memoria = ler_dmc_c;
    apu_.usuario = this;
    ppu_.cart = &cart_;
}

Console::~Console() {
    std::string erro;
    salvar_cache(erro);
    exec_.reset();
}

void Console::definir_cache(const std::string& pasta, uint64_t limite_bytes) {
    pasta_cache_ = pasta;
    limite_cache_ = limite_bytes;
}

bool Console::salvar_cache(std::string& erro) {
    if (!cache_) return true;
    if (exec_) {
        exec_->receber();
        exec_->exportar_para_cache();
    }
    if (!cache_->mudou()) return true;
    return cache_->salvar(erro);
}

jit::Assinatura Console::assinatura_cache() {
    jit::Assinatura a;
    a.tradutor = cpu6502::Tradutor(false).versao();
    a.bits_pagina = 8;
    a.mascara_end = 0xFFFF;
    a.despacho_rapido = jit::OpcoesExecutor{}.despacho_rapido;
    return a;
}

std::string Console::arquivo_cache(const std::string& pasta, const std::vector<uint8_t>& rom) {
    // A pasta do jogo: o NES não tem serial, então vai o xxh3 da ROM sem o cabeçalho iNES.
    const size_t n = rom.size() > 16 ? rom.size() - 16 : 0;
    const std::string nome = jit::pasta_do_jogo("nes", "", rom.data() + (rom.size() > 16 ? 16 : 0), n);
    return pasta + "/" + nome + "/" + cpu6502::Tradutor(false).nome() + ".rhc";
}

bool Console::carregar(const std::vector<uint8_t>& rom, std::string& erro) {
    {
        std::string e2;
        salvar_cache(e2);  // o jogo anterior
    }
    exec_.reset();
    cache_.reset();
    aviso_cache_.clear();
    if (!cart_.carregar(rom, erro)) {
        carregado_ = false;
        return false;
    }
    // RAM de 2 KB espelhada em $0000–$1FFF; PRG-RAM direta em $6000–$7FFF; o resto do mapa vem dos bancos.
    std::fill(mapa_.ler.begin(), mapa_.ler.end(), nullptr);
    std::fill(mapa_.esc.begin(), mapa_.esc.end(), nullptr);
    for (uint32_t e = 0; e < 0x2000; e += 0x800) mapa_.ligar(e, 0x800, ram_, true, true);
    apu_.extra = cart_.som.chip() == SomExtra::Chip::Nenhum ? nullptr : &cart_.som;
    carregado_ = true;
    if (!pasta_cache_.empty() && limite_cache_ > 0 && rom.size() > 16) {
        cache_ = std::make_unique<jit::CacheDisco>(arquivo_cache(pasta_cache_, rom), assinatura_cache(), limite_cache_);
        cache_->abrir(aviso_cache_);
    }
    aplicar_bancos();
    carregando_ = true;
    configurar(modo_, comparar_);
    carregando_ = false;
    ligar_de_novo();  // instala os blocos do cache (precarregar) antes da primeira tela
    return true;
}

void Console::configurar(ModoCpu modo, bool comparar) {
    modo_ = modo;
    comparar_ = comparar;
    if (!carregado_) return;
    jit::OpcoesExecutor o;
    o.motor = modo == ModoCpu::Tradutor ? jit::motor_padrao()
              : modo == ModoCpu::IR     ? jit::Motor::InterpretadorIR
                                        : jit::Motor::Referencia;
    o.cache = cache_.get();
    o.segundo_plano = thread_;
    exec_.reset();
    exec_ = std::make_unique<jit::Executor>(trad_, ref_, ctx_, mapa_, o);
    exec_->comparar(comparar && modo != ModoCpu::Interpretador);
    if (!carregando_) exec_->precarregar();
}

void Console::reiniciar() {
    if (!carregado_) return;
    cart_.botao_reset();
    ligar_de_novo();
}

void Console::ligar_de_novo() {
    std::memset(ram_, 0, sizeof ram_);
    cart_.reiniciar();
    aplicar_bancos();
    ppu_.reiniciar();
    apu_.reiniciar();
    for (uint32_t& r : ctx_.regs) r = 0;
    ctx_.regs[cpu6502::RZ] = 1;  // Z = 0
    ctx_.ciclos = 0;
    base_ = 0;
    resto_ = 0;
    deslocador_[0] = deslocador_[1] = 0;
    strobe_ = false;
    if (exec_) {
        exec_->esquecer_tudo();
        exec_->precarregar();
    }
    Interpretador::reset(ctx_, exec_->barramento());
    apu_.sincronizar(ctx_.ciclos);
    cart_.sincronizar(ctx_.ciclos);
    base_ = ctx_.ciclos;
}

void Console::janela(uint32_t end, uint32_t tam, uint8_t* p, bool escreve) {
    const uint32_t pag = end >> 8, n = tam >> 8;
    uint8_t* const e = escreve ? p : nullptr;
    if (mapa_.ler[pag] == p && mapa_.esc[pag] == e) return;
    for (uint32_t i = 0; i < n; i++) {
        mapa_.ler[pag + i] = p ? p + i * 0x100 : nullptr;
        mapa_.esc[pag + i] = e ? e + i * 0x100 : nullptr;
    }
    if (exec_) exec_->mapa_mudou(pag, n);
}

void Console::aplicar_bancos() {
    uint8_t* const r = cart_.prg_jan[0];
    if (cart_.protegida) for (uint32_t i = 0; i < 4; i++) janela(0x6000 + i * 0x800, 0x800, r + i * 0x800, !(cart_.protegida >> i & 1));
    else for (uint32_t i = 0; i < 4; i++) janela(0x6000 + i * 0x800, 0x800, r ? r + i * 0x800 : nullptr, cart_.prg_esc[0]);
    for (uint32_t i = 0; i < 4; i++) {
        const uint32_t fim = cart_.pagina_ff && i == 3 ? 0x1F00 : 0x2000;
        janela(0x8000 + i * 0x2000, fim, cart_.prg_janela((int)i), cart_.prg_esc[i + 1]);
    }
}

uint32_t Console::chip_ler_c(void* c, uint32_t end) { return static_cast<Console*>(c)->chip_ler(end); }
void Console::chip_esc_c(void* c, uint32_t end, uint32_t v) { static_cast<Console*>(c)->chip_esc(end, (uint8_t)v); }
uint8_t Console::ler_dmc_c(void* c, uint32_t end) { return static_cast<Console*>(c)->espiar(end); }

uint8_t Console::espiar(uint32_t end) {
    end &= 0xFFFF;
    const uint8_t* p = mapa_.ler[end >> 8];
    return p ? p[end & 0xFF] : 0;
}

uint32_t Console::chip_ler(uint32_t end) {
    uint8_t r;
    if (end < 0x4000) {
        const bool irq = cart_.irq;
        r = ppu_.ler_reg(end & 7);
        if (exec_ && !irq && cart_.irq) exec_->sair();
    } else if (end == 0x4015) {
        apu_.avancar_ate(ctx_.ciclos);
        r = (uint8_t)((apu_.ler_status() & ~0x20) | (aberto_ & 0x20));
    } else if (end == 0x4016 || end == 0x4017) {
        const int j = end & 1;
        if (strobe_) deslocador_[j] = controle[j];
        r = (uint8_t)((deslocador_[j] & 1) | (aberto_ & 0xE0));
        if (!strobe_) deslocador_[j] = (uint8_t)((deslocador_[j] >> 1) | 0x80);
    } else {
        r = (uint8_t)(end >> 8);  // barramento aberto: o último byte lido era o alto do endereço
        if (end >= 0x4020) {
            cart_.avancar_ate(ctx_.ciclos);
            if (apu_.extra) apu_.avancar_ate(ctx_.ciclos);
            cart_.ler(end, r, r);
            aplicar_bancos();
        }
    }
    aberto_ = r;
    return r;
}

void Console::chip_esc(uint32_t end, uint8_t v) {
    if (end < 0x4000) {
        const bool antes = ppu_.nmi, irq = cart_.irq;
        ppu_.esc_reg(end & 7, v);
        // NMI ligado no meio do vblank, ou a IRQ do MMC3 que sobe pelo endereço do $2006 e do $2007.
        if (exec_ && ((!antes && ppu_.nmi) || (!irq && cart_.irq))) exec_->sair();
    } else if (end == 0x4014) {
        uint8_t pag[256];
        const uint8_t* p = mapa_.ler[v];
        if (p) std::memcpy(pag, p, 256);
        else for (int i = 0; i < 256; i++) pag[i] = (uint8_t)chip_ler((uint32_t)v << 8 | i);
        ppu_.esc_oam_dma(pag);
        ctx_.ciclos += 513 + (ctx_.ciclos & 1);
    } else if (end == 0x4016) {
        strobe_ = v & 1;
        if (strobe_) {
            deslocador_[0] = controle[0];
            deslocador_[1] = controle[1];
        }
    } else if (end <= 0x4017) {
        apu_.avancar_ate(ctx_.ciclos);
        apu_.esc_reg(end, v);
    } else if (end >= 0x4020) {
        cart_.avancar_ate(ctx_.ciclos);
        if (apu_.extra) apu_.avancar_ate(ctx_.ciclos);
        const bool antes = cart_.irq;
        cart_.escrever(end, v);
        aplicar_bancos();
        // O contador do cartucho pode ter mudado: a fatia é refeita com o ciclo da próxima IRQ.
        if (exec_ && (cart_.conta_ciclos() || (cart_.irq && !antes))) exec_->sair();
    }
}

uint32_t Console::fim_linha(int y, int ponto) const { return base_ + (resto_ + (uint32_t)y * 341 + ponto) / 3; }

void Console::cpu_ate(uint32_t fim) {
    while (!parado() && !jit::passou(ctx_.ciclos, fim)) {
        cart_.avancar_ate(ctx_.ciclos);
        if (ppu_.nmi) {
            ppu_.nmi = false;
            Interpretador::interromper(ctx_, exec_->barramento(), true);
            continue;
        }
        if ((cart_.irq || apu_.irq()) && !ctx_.regs[cpu6502::I]) {
            Interpretador::interromper(ctx_, exec_->barramento(), false);
            continue;
        }
        if (cart_.irq) {
            // A IRQ do cartucho espera o CLI: instrução por instrução, para ela não passar de um "cli, nop, sei".
            ref_.passo(ctx_, exec_->barramento());
            continue;
        }
        exec_->rodar(ctx_.ciclos + cart_.ate_irq(fim - ctx_.ciclos));
    }
}

void Console::quadro() {
    if (!carregado_ || parado()) return;
    apu_.amostras.clear();
    for (int y = 0; y < 262; y++) {
        if (y == 241) ppu_.comecar_vblank();
        if (y == 261) ppu_.terminar_vblank();
        cart_.comeco_linha(y, ppu_.render_ligado());
        if (y < 240 || y == 261) {
            // A linha é desenhada no ponto 256: escritas antes valem para ela, as do hblank para a próxima.
            cpu_ate(fim_linha(y, 256));
            if (y < 240) ppu_.linha_visivel(y);
            else ppu_.linha_pre_render();
            if (ppu_.render_ligado()) cart_.linha();  // MMC3: A12 sobe no ponto 260
        }
        cpu_ate(fim_linha(y, 341));
        apu_.avancar_ate(ctx_.ciclos);
        if (parado()) break;
    }
    const uint32_t total = resto_ + 262 * 341;
    base_ += total / 3;
    resto_ = total % 3;
    quadros_++;
}

std::string Console::status() const {
    char t[256];
    std::snprintf(t, sizeof t, "NES: quadro %llu, CPU %s%s, PC=%04X, ciclos %u. ", (unsigned long long)quadros_,
                  nome_modo(modo_), comparar_ ? " com comparação" : "", ctx_.pc, ctx_.ciclos);
    std::string s = t;
    if (exec_) s += exec_->descrever();
    if (!aviso_cache_.empty()) s += "Aviso do cache: " + aviso_cache_ + "\n";
    return s;
}

namespace {
constexpr uint32_t kMagica = 0x31534E52;  // "RNS1"
}

bool Console::salvar_estado(std::vector<uint8_t>& d) {
    if (!carregado_) return false;
    cart_.avancar_ate(ctx_.ciclos);
    d.clear();
    Serial s(d);
    uint32_t m = kMagica;
    s.campo(m);
    s.bytes(ctx_.regs, 32 * sizeof(uint32_t));  // o 2A03 usa menos de 32 (formato de antes da S4)
    s.campo(ctx_.pc);
    s.campo(ctx_.ciclos);
    s.campo(base_);
    s.campo(resto_);
    s.bytes(ram_, sizeof ram_);
    s.bytes(deslocador_, 2);
    s.campo(strobe_);
    s.campo(aberto_);
    s.campo(quadros_);
    cart_.estado(s);
    ppu_.estado(s);
    apu_.estado(s);
    return true;
}

bool Console::carregar_estado(const uint8_t* d, size_t n) {
    if (!carregado_) return false;
    std::vector<uint8_t> copia;
    salvar_estado(copia);  // para voltar se o estado for de outro jogo
    Serial s(d, n);
    uint32_t m = 0;
    s.campo(m);
    if (!s.ok() || m != kMagica) return false;
    s.bytes(ctx_.regs, 32 * sizeof(uint32_t));  // o 2A03 usa menos de 32 (formato de antes da S4)
    s.campo(ctx_.pc);
    s.campo(ctx_.ciclos);
    s.campo(base_);
    s.campo(resto_);
    s.bytes(ram_, sizeof ram_);
    s.bytes(deslocador_, 2);
    s.campo(strobe_);
    s.campo(aberto_);
    s.campo(quadros_);
    cart_.estado(s);
    ppu_.estado(s);
    apu_.estado(s);
    if (!s.ok()) {
        carregar_estado(copia.data(), copia.size());
        return false;
    }
    apu_.sincronizar(ctx_.ciclos);
    cart_.sincronizar(ctx_.ciclos);
    aplicar_bancos();
    if (exec_) {
        exec_->esquecer_tudo();  // RAM e bancos mudaram de uma vez
        exec_->precarregar();
    }
    return true;
}

}  // namespace rhemu::nes
