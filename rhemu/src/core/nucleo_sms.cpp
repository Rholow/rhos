// RH-Emu — núcleo de Master System e Game Gear (S4b, D-82): o Z80 pelo tradutor (D-75), com o VDP e o SN76489
// derivados do ares (sega/vdp_ms, sega/psg) e o YM2413 do ymfm (sega/fm).
//
// O Z80 anda até o começo da próxima linha; o VDP e o som ficam para trás e alcançam a CPU no ciclo de cada acesso a
// eles e no fim da fatia. Se a próxima linha pode pedir interrupção, o fim da fatia é andado instrução por instrução.
// As portas ficam em 0x10000 + porta no mapa do tradutor.
//
// Opções (além das comuns de cpu_traduzida.hpp): regiao = auto | jp | us | eu (auto = us); fm = 0 | 1 (som FM do
// Mark III; ligado sozinho com regiao=jp no Master System); mapeador = auto | sega | codemasters | korea.
#include <algorithm>
#include <cstring>

#include "cpu_traduzida.hpp"
#include "rhemu/remendos.hpp"
#include "rhemu/util.hpp"
#include "sega/fm.hpp"
#include "sega/psg.hpp"
#include "sega/vdp_ms.hpp"
#include "z80/interpretador.hpp"
#include "z80/tradutor.hpp"

namespace rhemu {

namespace {

constexpr uint32_t kAmostra = sega::Ym2413::kCiclosAmostra;  // 72 ciclos: 49,7 kHz
constexpr uint32_t kTiquePsg = 16;

class NucleoSms final : public NucleoTraduzido {
public:
    explicit NucleoSms(const std::string& id) : gg_(id == "gg") {
        z_.mapa.preparar(17, 10);
        z_.mapa.bits_pc = 16;
        z_.mapa.chip = this;
        z_.mapa.chip_ler = [](void* p, uint32_t e) -> uint32_t { return static_cast<NucleoSms*>(p)->ler(e); };
        z_.mapa.chip_esc = [](void* p, uint32_t e, uint32_t v) { static_cast<NucleoSms*>(p)->escrever(e, (uint8_t)v); };
    }
    ~NucleoSms() override { descarregar_jogo(); }

    InfoNucleo info() const override {
        return gg_ ? InfoNucleo{"gg", "RH-Emu S4b (Z80 traduzido) + VDP derivado do ares", "gg"}
                   : InfoNucleo{"sms", "RH-Emu S4b (Z80 traduzido) + VDP derivado do ares + ymfm", "sms"};
    }

    bool carregar_jogo(const std::string& caminho, std::string& erro) override {
        std::vector<uint8_t> rom;
        if (!remendos::ler_rom(caminho, rom, erro)) return false;
        if (rom.size() % 0x4000 == 512) rom.erase(rom.begin(), rom.begin() + 512);  // cabeçalho de copiador
        if (rom.size() < 0x400 || rom.size() > 0x400000) {
            erro = "o arquivo não parece um jogo de " + std::string(gg_ ? "Game Gear" : "Master System") + " (" +
                   std::to_string(rom.size()) + " bytes)";
            return false;
        }
        descarregar_jogo();
        z_.abrir_cache(op_, jit::pasta_do_jogo(gg_ ? "gg" : "sms", "", rom.data(), rom.size()), trad_);
        rom_ = std::move(rom);
        // ROM menor que 48 KB: repete até encher os três bancos.
        const size_t n = rom_.size();
        for (size_t k = 0; rom_.size() < 0xC000 || (rom_.size() & 0x3FFF); k++) rom_.push_back(n < 0xC000 ? rom_[k % n] : 0xFF);
        pal_ = regiao_ == "eu";
        japao_ = regiao_ == "jp";
        fm_ligado_ = !gg_ && (fm_ == "1" || (fm_ != "0" && japao_));
        achar_mapeador();
        aberto_ = true;
        ligar_console();
        configurar();
        z_.exec->precarregar();
        return true;
    }
    void descarregar_jogo() override {
        z_.fechar();
        aberto_ = false;
    }

    InfoAV av() const override {
        InfoAV a;
        a.fps = relogio() / (sega::VdpMs::kCiclosLinha * (pal_ ? 313.0 : 262.0));
        a.taxa_audio = relogio() / kAmostra;
        a.largura = gg_ ? 160 : 256;
        a.altura = gg_ ? 144 : 192;
        a.largura_max = 256;
        a.altura_max = 240;
        a.proporcao = 4.0f / 3.0f;
        return a;
    }

    unsigned portas() const override { return gg_ ? 1u : 2u; }   // Prompt 4 (D-500)
    void definir_entrada(const Entrada& e) override {
        for (int k = 0; k < 2; k++) botoes_[k] = sem_opostas(e.jogador[k].botoes);
        const uint8_t s = (botoes_[0] | botoes_[1]) >> BotaoStart & 1;
        if (s && !m_.pausa_antes && !gg_) m_.nmi = 1;
        m_.pausa_antes = s;
    }

    void rodar_quadro(Saida& sd) override {
        if (!aberto_) return;
        {
            Medidor::Trecho t(medidor_, parte_cpu_);
            vdp_.quadro_pronto = false;
            vdp_.sem_imagem = op_.ot.pulo.proximo();
            m_.t = agora(), base_ = z_.ctx.ciclos;
            while (!vdp_.quadro_pronto && !z_.exec->diferenca()) fatia();
            sincronizar_som(agora());
        }
        const int alt = vdp_.linhas();
        if (vdp_.sem_imagem) entregar(sd, nullptr, gg_ ? 160 : 256, gg_ ? 144 : (unsigned)alt, sega::VdpMs::kLargura * 4);
        else if (gg_) entregar(sd, vdp_.tela() + (alt - 144) / 2 * sega::VdpMs::kLargura + 48, 160, 144, sega::VdpMs::kLargura * 4);
        else entregar(sd, vdp_.tela(), 256, (unsigned)alt, sega::VdpMs::kLargura * 4);
        entregar_som(sd);
    }

    void reiniciar() override {
        if (!aberto_) return;
        ligar_console();
        z_.exec->esquecer_tudo();
    }

    bool salvar_estado(std::vector<uint8_t>& d) override {
        if (!aberto_) return false;
        m_.t = agora(), base_ = z_.ctx.ciclos;
        std::vector<uint8_t> ym;
        if (fm_ligado_) ym_.salvar(ym);
        Cabeca c{};
        std::memcpy(c.marca, "RHMS", 4);
        c.versao = 1;
        c.gg = gg_;
        c.ym = (uint32_t)ym.size();
        d.clear();
        por(d, &c, sizeof c);
        por(d, z_.ctx.regs, 4 * jit::kRegsEstado);
        por(d, &z_.ctx.pc, 4);
        por(d, &z_.ctx.ciclos, 4);
        por(d, &m_, sizeof m_);
        por(d, ram_, sizeof ram_);
        por(d, sram_, sizeof sram_);
        const size_t o = d.size();
        d.resize(o + vdp_.tamanho_estado());
        vdp_.salvar(d.data() + o);
        por(d, ym.data(), ym.size());
        return true;
    }
    bool carregar_estado(std::span<const uint8_t> d) override {
        if (!aberto_) return false;
        Cabeca c;
        size_t o = 0;
        if (!tirar(d, o, &c, sizeof c) || std::memcmp(c.marca, "RHMS", 4) || c.versao != 1 || c.gg != gg_ ||
            (c.ym != 0) != fm_ligado_ ||
            d.size() != sizeof c + 4 * jit::kRegsEstado + 8 + sizeof m_ + sizeof ram_ + sizeof sram_ + vdp_.tamanho_estado() + c.ym)
            return false;
        tirar(d, o, z_.ctx.regs, 4 * jit::kRegsEstado);
        tirar(d, o, &z_.ctx.pc, 4);
        tirar(d, o, &z_.ctx.ciclos, 4);
        tirar(d, o, &m_, sizeof m_);
        tirar(d, o, ram_, sizeof ram_);
        tirar(d, o, sram_, sizeof sram_);
        vdp_.carregar(d.data() + o);
        o += vdp_.tamanho_estado();
        if (c.ym) ym_.carregar(std::vector<uint8_t>(d.begin() + (long)o, d.end()));
        base_ = z_.ctx.ciclos;
        for (sega::Filtro& f : filtro_) f.xa = f.ya = f.yb = 0;
        som_.clear();
        mapear();
        z_.exec->esquecer_tudo();
        return true;
    }

    // A RAM do cartucho só vira save quando o jogo já ligou ela (o console não diz quais cartuchos têm bateria).
    // Prompt 4 (D-506): Game Genie na ROM. Primeiro o banco ligado agora naquela janela; depois o mesmo lugar nos outros.
    std::span<uint8_t> memoria_rom() override { return aberto_ ? std::span<uint8_t>(rom_) : std::span<uint8_t>(); }
    std::vector<uint32_t> rom_do_endereco(uint32_t a) override {
        a &= 0xFFFF;
        if (!aberto_ || a >= 0xC000 || rom_.empty()) return {};
        if (mapeador_ == Sega && a < 0x400) return {a};
        const uint32_t k = a >> 14, o = a & 0x3FFF;
        const uint32_t agora = (uint32_t)(banco(mapeador_ == Codemasters ? m_.banco[k] & 0x7F : m_.banco[k]) - rom_.data()) + o;
        std::vector<uint32_t> v{agora};
        for (uint32_t p = o; p < rom_.size(); p += 0x4000)
            if (p != agora) v.push_back(p);
        return v;
    }
    void rom_mudou() override { z_.exec->esquecer_tudo(); }

    std::vector<TrechoMemoria> memoria_conquistas() override {
        if (!aberto_) return {};
        return {{0, sizeof ram_, ram_}, {0x2000, sizeof sram_, sram_}};
    }
    std::span<uint8_t> memoria_save() override { return {sram_, aberto_ ? sizeof sram_ : 0}; }

    void definir_opcao(const std::string& k, const std::string& v) override {
        bool refazer = false;
        if (op_.definir(k, v, refazer)) {
            if (refazer && aberto_) configurar();
        } else if (k == "regiao") {
            regiao_ = v;
        } else if (k == "fm") {
            fm_ = v;
        } else if (k == "mapeador") {
            opcao_mapa_ = v;
        }
    }

    // S7 (D-114): cada banco de 16 KB da ROM nas janelas trocáveis do mapeador do cartucho.
    void partes_de_codigo(std::vector<jit::ParteCodigo>& v) override {
        if (!aberto_ || z_.arquivo.empty()) return;
        jit::ParteCodigo p = z_.parte("Z80", trad_);
        if (mapeador_ == Sega) p.opcoes.banco_ini = 0xFFFC, p.opcoes.banco_fim = 0x10000;
        else if (mapeador_ == Codemasters) p.opcoes.banco_ini = 0, p.opcoes.banco_fim = 0xC000;
        else p.opcoes.banco_ini = 0xA000, p.opcoes.banco_fim = 0xC000;
        const uint32_t n = (uint32_t)(rom_.size() >> 14);
        for (uint32_t j = mapeador_ == Korea ? 2 : 1; j < 3; j++)
            for (uint32_t b = 0; b < n; b++) {
                uint8_t* q = banco(b);
                if (z_.mapa.ler[(j << 14) >> 10] == q) continue;
                std::vector<jit::TrocaPagina> t;
                for (uint32_t o = 0; o < 0x4000; o += 0x400) t.push_back({((j << 14) + o) >> 10, q + o});
                p.opcoes.variantes.push_back(std::move(t));
            }
        p.entradas = {z_.ctx.pc, 0x38, 0x66};   // início, IRQ e o botão de pausa (NMI)
        v.push_back(std::move(p));
    }

    std::string status() const override { return aberto_ ? "Z80: " + z_.status() : std::string(); }
    std::string parada() const override {
        return aberto_ && z_.exec && z_.exec->diferenca() ? z_.exec->relatorio() : std::string();
    }

private:
    enum Mapeador : uint8_t { Sega, Codemasters, Korea };
    struct Cabeca { char marca[4]; uint32_t versao, gg, ym; };
    struct Maquina {
        uint64_t t, tsom;       // ciclo em que a CPU (base_) e o som estão
        sega::Psg psg;
        uint32_t tpsg;          // ciclos que faltam para o próximo passo do PSG
        uint8_t controle, banco[3], ram_ligada;  // mapeador
        uint8_t porta_3e, porta_3f, estereo, mudo_psg, mudo_fm;
        uint8_t gg_serie[8];
        uint8_t nmi, pausa_antes;
    };
    static void por(std::vector<uint8_t>& d, const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        d.insert(d.end(), b, b + n);
    }
    static bool tirar(std::span<const uint8_t> d, size_t& o, void* p, size_t n) {
        if (o + n > d.size()) return false;
        if (n) std::memcpy(p, d.data() + o, n);
        o += n;
        return true;
    }

    double relogio() const { return pal_ ? 3546893.0 : 3579545.0; }

    // Codemasters: soma de verificação e o complemento dela em $7FE6 e $7FE8.
    void achar_mapeador() {
        mapeador_ = Sega;
        const uint32_t soma = rom_[0x7FE6] | (uint32_t)rom_[0x7FE7] << 8, comp = rom_[0x7FE8] | (uint32_t)rom_[0x7FE9] << 8;
        if (opcao_mapa_ == "codemasters" || (opcao_mapa_ == "auto" && soma && comp && soma + comp == 0x10000)) mapeador_ = Codemasters;
        else if (opcao_mapa_ == "korea") mapeador_ = Korea;
    }

    void configurar() { z_.criar(op_, trad_, ref_); }
    void ligar_console() {
        std::memset(ram_, 0, sizeof ram_);
        const uint8_t pausa = m_.pausa_antes;
        m_ = Maquina{};
        m_.pausa_antes = pausa;
        m_.banco[1] = 1;
        m_.banco[2] = mapeador_ == Sega ? 2 : 0;
        m_.porta_3f = 0xFF;
        m_.estereo = 0xFF;
        m_.mudo_fm = 1;
        m_.gg_serie[1] = 0x7F, m_.gg_serie[2] = 0xFF, m_.gg_serie[4] = 0xFF;
        m_.tpsg = kTiquePsg;
        ram_[0] = 0xA8;  // o que a BIOS deixa: o último valor da porta $3E
        vdp_.reiniciar(gg_, pal_, japao_ && !gg_);
        ym_.reiniciar();
        for (sega::Filtro& f : filtro_) f.preparar(relogio() / kAmostra, 20, 0);
        som_.clear();
        mapear();
        z80::reiniciar(z_.ctx);
        z_.ctx.regs[z80::SP] = 0xDFF0;
        base_ = z_.ctx.ciclos;
    }

    uint8_t* banco(uint32_t n) { return rom_.data() + (size_t)(n % (uint32_t)(rom_.size() >> 14)) * 0x4000; }
    void mapear() {
        if (mapeador_ == Codemasters) {
            for (uint32_t k = 0; k < 3; k++) z_.ligar(k << 14, 0x4000, banco(m_.banco[k] & 0x7F), nullptr);
            if (m_.ram_ligada) z_.ligar(0xA000, 0x2000, sram_, sram_);
        } else {
            z_.ligar(0, 0x4000, banco(m_.banco[0]), nullptr);
            if (mapeador_ == Sega) z_.ligar(0, 0x400, rom_.data(), nullptr);  // o primeiro 1 KB é fixo
            z_.ligar(0x4000, 0x4000, banco(m_.banco[1]), nullptr);
            uint8_t* s = (m_.controle & 8) ? sram_ + ((m_.controle & 4) ? 0x4000 : 0) : nullptr;
            z_.ligar(0x8000, 0x4000, s ? s : banco(m_.banco[2]), s);
        }
        z_.ligar(0xC000, 0x2000, ram_, ram_);
        z_.ligar(0xE000, 0x1C00, ram_, ram_);
        z_.ligar(0xFC00, 0x400, ram_ + 0x1C00, nullptr);  // a escrita passa pelo chip: registradores do mapeador
    }

    // ---- tempo
    uint64_t agora() const { return m_.t + (uint32_t)(z_.ctx.ciclos - base_); }

    void fatia() {
        jit::Contexto& c = z_.ctx;
        if (m_.nmi) {
            m_.nmi = 0;
            z80::interromper(c, z_.exec->barramento(), true);
        } else if (vdp_.irq() && z80::aceita_int(c)) {
            z80::interromper(c, z_.exec->barramento(), false);
        }
        const uint64_t ev = vdp_.proximo_evento(), t = agora();
        if (t < ev) {
            const uint32_t falta = (uint32_t)(ev - t), fim = c.ciclos + falta;
            if (c.regs[z80::HALT]) {
                c.ciclos += (falta + 3) & ~3u;
            } else if (vdp_.irq()) {
                z_.exec->rodar(c.ciclos + 1);  // interrupção pedida e ainda não aceita
            } else if (vdp_.evento_com_irq()) {
                if (falta > kPreciso) z_.exec->rodar(fim - kPreciso);
                while (!jit::passou(c.ciclos, fim) && !vdp_.irq() && !c.regs[z80::HALT]) ref_.passo(c, z_.exec->barramento());
            } else {
                z_.exec->rodar(fim);
            }
        }
        vdp_.andar(agora());
    }

    void sincronizar_som(uint64_t t) {
        while (m_.tsom + kAmostra <= t) {
            m_.tsom += kAmostra;
            float e = 0, d = 0;
            int n = 0;
            for (uint32_t falta = kAmostra; falta;) {
                const uint32_t p = std::min(falta, m_.tpsg);
                falta -= p;
                if (m_.tpsg -= p) continue;
                m_.tpsg = kTiquePsg;
                m_.psg.tique();
                for (int k = 0; k < 4; k++) {
                    const float v = m_.psg.canal_agora(k);
                    if (m_.estereo >> (4 + k) & 1) e += v;
                    if (m_.estereo >> k & 1) d += v;
                }
                n++;
            }
            const float g = n && !m_.mudo_psg ? 0.25f / (float)n : 0;
            e *= g, d *= g;
            if (fm_ligado_) {
                const float f = (float)ym_.amostra() / 32768.0f;
                if (!m_.mudo_fm) e += f, d += f;
            }
            som_.push_back(sega::em_16(filtro_[0].passar(e)));
            som_.push_back(sega::em_16(filtro_[1].passar(d)));
        }
    }

    void ver_irq() {
        if (!vdp_.irq() || !z80::aceita_int(z_.ctx)) return;
        z_.exec->sair();
        z_.ctx.regs[jit::kRegCodigoEscrito] = 1;
    }

    // ---- memória e portas
    uint32_t ler(uint32_t e) { return e >= 0x10000 ? entrada(e & 0xFF) : 0xFF; }

    void escrever(uint32_t e, uint8_t v) {
        if (e >= 0x10000) {
            saida(e & 0xFF, v);
        } else if (e >= 0xFC00) {
            ram_[e & 0x1FFF] = v;
            z_.exec->escrita_externa(ram_, e & 0x1FFF);
            if (mapeador_ == Sega && e >= 0xFFFC) {
                if (e == 0xFFFC) m_.controle = v;
                else m_.banco[e - 0xFFFD] = v;
                mapear();
            }
        } else if (mapeador_ == Codemasters && e < 0xC000) {
            const uint32_t k = e >> 14;
            m_.banco[k] = v;
            if (k == 1) m_.ram_ligada = v >> 7;
            mapear();
        } else if (mapeador_ == Korea && e >= 0xA000 && e < 0xC000) {
            m_.banco[2] = v;
            mapear();
        }
    }

    uint32_t porta_dc(uint32_t b) const {
        return ~((b >> BotaoCima & 1) | (b >> BotaoBaixo & 1) << 1 | (b >> BotaoEsquerda & 1) << 2 | (b >> BotaoDireita & 1) << 3 |
                 ((b >> BotaoB | b >> BotaoY) & 1) << 4 | ((b >> BotaoA | b >> BotaoX) & 1) << 5) & 0x3F;
    }
    // Nível de TR (0) ou TH (1) do controle k quando a porta $3F os põe como saída; 1 se são entrada.
    uint32_t pino(int k, int th) const {
        const uint32_t r = m_.porta_3f, b = (uint32_t)(k * 2 + th);
        if (r >> b & 1) return 1;
        return japao_ ? 0 : r >> (4 + b) & 1;
    }

    uint32_t entrada(uint32_t p) {
        const uint64_t t = agora();
        if (gg_ && p <= 6) {
            switch (p) {
                case 0: return ((botoes_[0] >> BotaoStart & 1) ? 0u : 0x80u) | (japao_ ? 0u : 0x40u) | (pal_ ? 0x20u : 0u);
                case 1: return m_.gg_serie[1] | (m_.gg_serie[2] & 0x7F);
                case 6: return 0xFF;
                default: return m_.gg_serie[p];
            }
        }
        switch (p & 0xC1) {
            case 0x40: return vdp_.contador_v(t);
            case 0x41: return vdp_.contador_h();
            case 0x80: return vdp_.ler_dado(t);
            case 0x81: return vdp_.ler_estado(t);
            case 0xC0: {
                if (p == 0xF2 && fm_ligado_) return m_.mudo_psg ? (m_.mudo_fm ? 2u : 1u) : (m_.mudo_fm ? 0u : 3u);
                if (gg_ && p != 0xC0 && p != 0xDC) return 0xFF;
                const uint32_t a = porta_dc(botoes_[0]) & (pino(0, 0) ? 0x3Fu : 0x1Fu);
                return a | (gg_ ? 0xC0u : (porta_dc(botoes_[1]) & 3) << 6);
            }
            case 0xC1: {
                if (gg_) return 0xFF;
                const uint32_t b = porta_dc(botoes_[1]) & (pino(1, 0) ? 0x3Fu : 0x1Fu);
                return b >> 2 | 0x30 | pino(0, 1) << 6 | pino(1, 1) << 7;
            }
        }
        return 0xFF;
    }

    void saida(uint32_t p, uint8_t v) {
        const uint64_t t = agora();
        if (gg_ && p <= 6) {
            if (p == 6) sincronizar_som(t), m_.estereo = v;
            else if (p == 1 || p == 2 || p == 3) m_.gg_serie[p] = v;
            else if (p == 5) m_.gg_serie[5] = v & 0xF8;
            return;
        }
        if (fm_ligado_ && p >= 0xF0 && p <= 0xF2) {
            sincronizar_som(t);
            if (p < 0xF2) {
                ym_.escrever(p & 1, v);
            } else {
                m_.mudo_psg = (v & 3) == 1 || (v & 3) == 2;
                m_.mudo_fm = (v & 3) == 0 || (v & 3) == 2;
            }
            return;
        }
        switch (p & 0xC1) {
            case 0x00: m_.porta_3e = v; return;
            case 0x01: {
                if (gg_) return;
                const uint32_t a = pino(0, 1), b = pino(1, 1);
                m_.porta_3f = v;
                if ((!a && pino(0, 1)) || (!b && pino(1, 1))) vdp_.travar_h(t);
                return;
            }
            case 0x40: case 0x41:
                sincronizar_som(t);
                m_.psg.escrever(v);
                return;
            case 0x80: vdp_.escrever_dado(v, t); return;
            case 0x81:
                vdp_.escrever_controle(v, t);
                ver_irq();
                return;
        }
    }

    static constexpr uint32_t kPreciso = 96;  // ciclos andados um a um antes de uma interrupção

    const bool gg_;
    CpuTraduzida z_;
    z80::Tradutor trad_;
    z80::Interpretador ref_;
    sega::VdpMs vdp_;
    sega::Ym2413 ym_;
    sega::Filtro filtro_[2];
    Maquina m_{};
    uint8_t ram_[0x2000] = {}, sram_[0x8000] = {};
    std::vector<uint8_t> rom_;
    uint32_t base_ = 0, botoes_[2] = {};
    Mapeador mapeador_ = Sega;
    bool aberto_ = false, pal_ = false, japao_ = false, fm_ligado_ = false;
    std::string regiao_ = "auto", fm_ = "auto", opcao_mapa_ = "auto";
};

}  // namespace

std::unique_ptr<Core> criar_nucleo_sms(const std::string& id) { return std::make_unique<NucleoSms>(id); }

}  // namespace rhemu
