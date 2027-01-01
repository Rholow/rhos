// RH-Emu — núcleo de Mega Drive (S4b, D-82): o 68000 (D-77) e o Z80 de som (D-75) pelo tradutor, com o VDP e o
// SN76489 derivados do ares (sega/vdp_md, sega/psg) e o YM2612 do ymfm (sega/fm).
//
// Como as partes andam juntas (tempo em ciclos mestres; 68000 = 7, Z80 = 15):
//  * o 68000 anda até o próximo evento do VDP (hblank, contador V, fim da linha); o VDP, o Z80 e o som ficam para
//    trás e alcançam o 68000 no ciclo de cada acesso dele e no fim de cada fatia;
//  * se o próximo evento pode pedir interrupção, o fim da fatia é andado instrução por instrução, e a interrupção
//    entra na instrução certa (efeitos de tela por linha);
//  * a DMA e a FIFO cheia param o 68000: o acesso devolve em que ciclo terminou;
//  * ROM e RAM vão direto no mapa do 68000 (páginas de 1 KB), e a RAM de som no do Z80; o resto é chip.
//
// Opções (além das comuns de cpu_traduzida.hpp): regiao = auto | us | jp | eu; controle = 6 | 3 (botões).
#include <algorithm>
#include <cstring>

#include "cpu_traduzida.hpp"
#include "m68k/interpretador.hpp"
#include "m68k/tradutor.hpp"
#include "rhemu/remendos.hpp"
#include "rhemu/util.hpp"
#include "sega/fm.hpp"
#include "sega/psg.hpp"
#include "sega/vdp_md.hpp"
#include "z80/interpretador.hpp"
#include "z80/tradutor.hpp"

namespace rhemu {

namespace {

constexpr uint32_t kM68 = 7, kMz = 15;
constexpr uint32_t kAmostra = sega::Ym2612::kCiclosAmostra * kM68;  // ciclos mestres por amostra de som
constexpr uint32_t kTiquePsg = 16 * kMz;

// Controle de 3 ou 6 botões (o de 6 conta as subidas do TH e volta ao começo depois de ~1,6 ms), como no ares.
struct Controle {
    uint32_t botoes = 0;   // máscara rhemu
    uint8_t dado = 0x7F, direcao = 0, conta = 0, th = 1;
    uint64_t prazo = 0;

    void escrever(uint64_t t, bool seis) {
        const uint8_t novo = (direcao & 0x40) ? dado >> 6 & 1 : 1;
        if (t > prazo) conta = 0;
        if (!th && novo && seis) {
            if (conta < 4) conta++;
            prazo = t + 85900;
        }
        th = novo;
    }
    uint8_t ler(uint64_t t) {
        if (t > prazo) conta = 0;
        auto b = [&](Botao x) { return (uint8_t)(botoes >> x & 1); };
        uint8_t v = 0;
        if (!th) {
            if (conta == 3) v = 0;
            else if (conta == 2) v = 0x0F;
            else v = uint8_t(b(BotaoCima) | b(BotaoBaixo) << 1 | 0x0C);
            v |= uint8_t(b(BotaoY) << 4 | b(BotaoStart) << 5);  // A e Start
        } else {
            if (conta == 3) v = uint8_t(b(BotaoR) | b(BotaoX) << 1 | b(BotaoL) << 2 | b(BotaoSelect) << 3);  // Z Y X Mode
            else v = uint8_t(b(BotaoCima) | b(BotaoBaixo) << 1 | b(BotaoEsquerda) << 2 | b(BotaoDireita) << 3);
            v |= uint8_t(b(BotaoB) << 4 | b(BotaoA) << 5);  // B e C
        }
        v = uint8_t(~v & 0x3F) | uint8_t(th << 6);
        const uint8_t saida = direcao | 0x80;
        return uint8_t((v & ~saida) | (dado & saida));
    }
};

class NucleoMd final : public NucleoTraduzido {
public:
    NucleoMd() {
        a_.mapa.preparar(24, 10);
        a_.mapa.grande_endian = true;
        a_.mapa.chip = this;
        a_.mapa.chip_ler = [](void* p, uint32_t e) -> uint32_t { return eu(p)->ler68(e, 8); };
        a_.mapa.chip_esc = [](void* p, uint32_t e, uint32_t v) { eu(p)->esc68(e, v, 8); };
        a_.mapa.chip_ler_larg = [](void* p, uint32_t e, uint32_t l) -> uint32_t {
            if (l == 16) return eu(p)->ler68(e, 16);
            const uint32_t alto = eu(p)->ler68(e, 16);
            return alto << 16 | eu(p)->ler68(e + 2, 16);
        };
        a_.mapa.chip_esc_larg = [](void* p, uint32_t e, uint32_t v, uint32_t l) {
            if (l == 32) eu(p)->esc68(e, v >> 16, 16), e += 2;
            eu(p)->esc68(e, v & 0xFFFF, 16);
        };
        z_.mapa.preparar(17, 8);
        z_.mapa.bits_pc = 16;
        z_.mapa.chip = this;
        z_.mapa.chip_ler = [](void* p, uint32_t e) -> uint32_t { return eu(p)->ler_z(e); };
        z_.mapa.chip_esc = [](void* p, uint32_t e, uint32_t v) { eu(p)->esc_z(e, (uint8_t)v); };
        vdp_ = std::make_unique<sega::VdpMd>();
        vdp_->usuario = this;
        vdp_->ler_barramento = [](void* p, uint32_t e) -> uint16_t { return eu(p)->ler_dma(e); };
    }
    ~NucleoMd() override { descarregar_jogo(); }

    InfoNucleo info() const override {
        return {"md", "RH-Emu S4b (68000 e Z80 traduzidos) + VDP derivado do ares + ymfm", "md|gen|smd|bin"};
    }

    bool carregar_jogo(const std::string& caminho, std::string& erro) override {
        std::vector<uint8_t> rom;
        if (!remendos::ler_rom(caminho, rom, erro)) return false;
        const bool smd = caminho.size() > 4 && caminho.compare(caminho.size() - 4, 4, ".smd") == 0;
        if (rom.size() > 0x208 && (rom.size() - 512) % 16384 == 0 && (smd || (rom[8] == 0xAA && rom[9] == 0xBB))) desintercalar(rom);
        if (rom.size() < 0x200 || rom.size() > 0x1000000) {
            erro = "o arquivo não parece um jogo de Mega Drive (" + std::to_string(rom.size()) + " bytes)";
            return false;
        }
        descarregar_jogo();
        a_.abrir_cache(op_, jit::pasta_do_jogo("md", "", rom.data(), rom.size()), trad68_);
        z_.abrir_cache(op_, jit::pasta_do_jogo("md", "", rom.data(), rom.size()), tradz_);
        const size_t tam = rom.size();
        rom.resize((tam + 0x3FFF) & ~size_t(0x3FFF), 0xFF);
        rom_ = std::move(rom);
        ler_cabecalho();
        aberto_ = true;
        ligar_console();
        configurar();
        a_.exec->precarregar();
        return true;
    }
    void descarregar_jogo() override {
        a_.fechar();
        z_.fechar();
        aberto_ = false;
    }

    InfoAV av() const override {
        InfoAV a;
        a.fps = relogio() / (sega::kCiclosLinhaMd * (pal_ ? 313.0 : 262.0));
        a.taxa_audio = relogio() / kAmostra;
        a.largura = 320;
        a.altura = 224;
        a.largura_max = 320;
        a.altura_max = 480;
        a.proporcao = 4.0f / 3.0f;
        return a;
    }

    unsigned portas() const override { return 2; }   // Prompt 4 (D-500)
    void definir_entrada(const Entrada& e) override {
        for (int k = 0; k < 2; k++) m_.pad[k].botoes = sem_opostas(e.jogador[k].botoes);
    }

    void rodar_quadro(Saida& sd) override {
        if (!aberto_) return;
        {
            Medidor::Trecho t(medidor_, parte_cpu_);
            vdp_->quadro_pronto = false;
            vdp_->sem_imagem = !vdp_->entrelacado() && op_.ot.pulo.proximo();   // com entrelaçado, cada quadro é metade das linhas
            acertar_bases();
            while (!vdp_->quadro_pronto && !a_.exec->diferenca() && !z_.exec->diferenca()) fatia();
            sincronizar_som(vdp_->agora());
        }
        const int l = vdp_->largura(), h = vdp_->altura();
        entregar(sd, vdp_->sem_imagem ? nullptr : vdp_->tela(), (unsigned)l, (unsigned)h, sega::VdpMd::kLargura * 4);
        entregar_som(sd);
    }

    void reiniciar() override {
        if (!aberto_) return;
        ligar_console();
        a_.exec->esquecer_tudo();
        z_.exec->esquecer_tudo();
    }

    bool salvar_estado(std::vector<uint8_t>& d) override {
        if (!aberto_) return false;
        acertar_bases();
        std::vector<uint8_t> ym;
        ym_.salvar(ym);
        d.clear();
        Cabeca c{};
        std::memcpy(c.marca, "RHMD", 4);
        c.versao = 1;
        c.vdp = vdp_->tamanho_estado();
        c.ym = (uint32_t)ym.size();
        c.sram = (uint32_t)sram_.size();
        por(d, &c, sizeof c);
        por_cpu(d, a_);
        por_cpu(d, z_);
        por(d, &m_, sizeof m_);
        por(d, ram_, sizeof ram_);
        por(d, zram_, sizeof zram_);
        const size_t o = d.size();
        d.resize(o + c.vdp);
        vdp_->salvar(d.data() + o);
        por(d, ym.data(), ym.size());
        por(d, sram_.data(), sram_.size());
        return true;
    }
    bool carregar_estado(std::span<const uint8_t> d) override {
        if (!aberto_) return false;
        size_t o = 0;
        Cabeca c;
        if (!tirar(d, o, &c, sizeof c) || std::memcmp(c.marca, "RHMD", 4) || c.versao != 1 ||
            c.vdp != vdp_->tamanho_estado() || c.sram != sram_.size() ||
            d.size() != sizeof c + 2 * kTamCpu + sizeof m_ + sizeof ram_ + sizeof zram_ + c.vdp + c.ym + c.sram)
            return false;
        tirar_cpu(d, o, a_);
        tirar_cpu(d, o, z_);
        tirar(d, o, &m_, sizeof m_);
        tirar(d, o, ram_, sizeof ram_);
        tirar(d, o, zram_, sizeof zram_);
        vdp_->carregar(d.data() + o);
        o += c.vdp;
        ym_.carregar(std::vector<uint8_t>(d.begin() + (long)o, d.begin() + (long)(o + c.ym)));
        o += c.ym;
        tirar(d, o, sram_.data(), sram_.size());
        base68_ = a_.ctx.ciclos, basez_ = z_.ctx.ciclos;
        for (sega::Filtro& f : filtro_) f.xa = f.ya = f.yb = 0;
        som_.clear();
        mapear();
        a_.exec->esquecer_tudo();
        z_.exec->esquecer_tudo();
        return true;
    }

    // Prompt 4 (D-506): Game Genie e Pro Action Replay na ROM (o 68000 lê a ROM direto, na ordem do console).
    std::span<uint8_t> memoria_rom() override { return aberto_ ? std::span<uint8_t>(rom_) : std::span<uint8_t>(); }
    std::vector<uint32_t> rom_do_endereco(uint32_t a) override {
        a &= 0xFFFFFF;
        if (!aberto_ || a >= rom_.size() || a >= 0x400000) return {};
        return {a};
    }
    void rom_mudou() override { a_.exec->esquecer_tudo(), z_.exec->esquecer_tudo(); }

    std::vector<TrechoMemoria> memoria_conquistas() override {
        if (!aberto_) return {};
        std::vector<TrechoMemoria> v{{0, sizeof ram_, ram_, 1}};
        if (!sram_.empty()) v.push_back({0x10000 + (sram_ini_ & 0xFFFE), (uint32_t)std::min<size_t>(sram_.size(), 0x10000 - (sram_ini_ & 0xFFFE)), sram_.data()});
        return v;
    }
    std::span<uint8_t> memoria_save() override { return {sram_.data(), aberto_ ? sram_.size() : 0}; }

    void definir_opcao(const std::string& k, const std::string& v) override {
        bool refazer = false;
        if (op_.definir(k, v, refazer)) {
            if (refazer && aberto_) configurar();
        } else if (k == "regiao") {
            regiao_ = v;
        } else if (k == "controle") {
            seis_ = v != "3";
        }
    }

    // S7 (D-114): só o 68000. O programa do Z80 é copiado para a RAM dele durante o jogo, então não há o que ler antes.
    void partes_de_codigo(std::vector<jit::ParteCodigo>& v) override {
        if (!aberto_ || a_.arquivo.empty()) return;
        jit::ParteCodigo p = a_.parte("68000", trad68_);
        p.entradas.push_back(a_.ctx.pc);
        for (uint32_t e = 8; e < 0x100; e += 4)   // exceções, interrupções e TRAPs
            if (const uint32_t d = be32(e) & 0xFFFFFF; !(d & 1) && d >= 0x100 && d < rom_.size()) p.entradas.push_back(d);
        jit::achar_funcoes(jit::Cara::M68k, rom_.data(), std::min<size_t>(rom_.size(), 0x400000), 0, p.entradas);
        v.push_back(std::move(p));
    }

    std::string status() const override {
        return aberto_ ? "68000: " + a_.status() + "Z80: " + z_.status() : std::string();
    }
    std::string parada() const override {
        if (!aberto_) return {};
        for (const CpuTraduzida* c : {&a_, &z_})
            if (c->exec && c->exec->diferenca()) return c->exec->relatorio();
        return {};
    }

private:
    static NucleoMd* eu(void* p) { return static_cast<NucleoMd*>(p); }

    // ---- estado salvo
    struct Cabeca { char marca[4]; uint32_t versao, vdp, ym, sram, reserva; };
    struct Maquina {
        uint64_t t68, tz, tsom, tpsg;  // ciclo mestre em que o 68000 (base68_), o Z80 (basez_) e o som estão
        Controle pad[2];
        sega::Psg psg;
        uint32_t banco_z;
        uint32_t roubo;                // ciclos que o Z80 tirou do 68000
        uint8_t z_barramento, z_reset; // 1 = o 68000 pediu o barramento; 1 = Z80 em reset
        uint8_t ym_porta;
        uint8_t sram_ligada, banco[8];
        uint8_t serie[8];
    };
    static constexpr size_t kTamCpu = 4 * (jit::kRegsEstado + 2);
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
    static void por_cpu(std::vector<uint8_t>& d, const CpuTraduzida& c) {
        por(d, c.ctx.regs, 4 * jit::kRegsEstado);
        por(d, &c.ctx.pc, 4);
        por(d, &c.ctx.ciclos, 4);
    }
    static void tirar_cpu(std::span<const uint8_t> d, size_t& o, CpuTraduzida& c) {
        tirar(d, o, c.ctx.regs, 4 * jit::kRegsEstado);
        tirar(d, o, &c.ctx.pc, 4);
        tirar(d, o, &c.ctx.ciclos, 4);
    }

    // ---- cartucho
    static void desintercalar(std::vector<uint8_t>& r) {
        std::vector<uint8_t> o(r.size() - 512);
        for (size_t b = 0; b < o.size(); b += 16384)
            for (size_t i = 0; i < 8192; i++) {
                o[b + i * 2 + 1] = r[512 + b + i];
                o[b + i * 2] = r[512 + b + 8192 + i];
            }
        r.swap(o);
    }
    uint32_t be32(uint32_t o) const {
        return (uint32_t)rom_[o] << 24 | (uint32_t)rom_[o + 1] << 16 | (uint32_t)rom_[o + 2] << 8 | rom_[o + 3];
    }
    void ler_cabecalho() {
        bool j = false, u = false, e = false;
        for (int k = 0; k < 3; k++) {
            const uint8_t c = rom_[0x1F0 + (size_t)k];
            if (c == 'J') j = true;
            else if (c == 'U') u = true;
            else if (c == 'E') e = true;
            else if (k == 0 && ((c >= '1' && c <= '9') || (c >= 'A' && c <= 'F'))) {
                const int n = c <= '9' ? c - '0' : c - 'A' + 10;
                j |= n & 1, u |= (n & 4) != 0, e |= (n & 8) != 0;
            }
        }
        pal_ = regiao_ == "eu" || (regiao_ == "auto" && e && !u && !j);
        japao_ = regiao_ == "jp" || (regiao_ == "auto" && j && !u && !e);
        // Save com bateria: "RA", tipo, começo e fim.
        sram_.clear();
        sram_ini_ = sram_fim_ = 0;
        if (rom_[0x1B0] == 'R' && rom_[0x1B1] == 'A') {
            const uint32_t ini = be32(0x1B4) & 0xFFFFFE, fim = be32(0x1B8) & 0xFFFFFF;
            if (ini >= 0x200000 && fim > ini && fim - ini < 0x20000) {
                sram_ini_ = ini, sram_fim_ = fim | 1;
                sram_.assign(sram_fim_ - ini + 1, 0);
            }
        }
        ssf2_ = rom_.size() > 0x400000 || std::memcmp(rom_.data() + 0x100, "SEGA SSF", 8) == 0;
    }

    // ---- ligar
    double relogio() const { return pal_ ? 53203424.0 : 53693175.0; }
    void configurar() {
        a_.criar(op_, trad68_, ref68_);
        z_.criar(op_, tradz_, refz_, 2u << 20);
    }
    void ligar_console() {
        std::memset(ram_, 0, sizeof ram_);
        std::memset(zram_, 0, sizeof zram_);
        const uint32_t b0 = m_.pad[0].botoes, b1 = m_.pad[1].botoes;
        m_ = Maquina{};
        m_.pad[0].botoes = b0, m_.pad[1].botoes = b1;
        for (int k = 0; k < 8; k++) m_.banco[k] = (uint8_t)k;
        m_.sram_ligada = sram_ini_ >= rom_.size();
        m_.z_reset = 1;
        vdp_->reiniciar(pal_);
        ym_.reiniciar();
        for (sega::Filtro& f : filtro_) f.preparar(relogio() / kAmostra, 20, 2840);
        som_.clear();
        mapear();
        // Reset do 68000: a pilha e o começo vêm dos vetores da ROM.
        for (int r = 0; r < m68k::kRegsVisiveis; r++) a_.ctx.regs[r] = 0;
        a_.ctx.regs[m68k::SR] = 0x2700;
        a_.ctx.regs[m68k::A7] = be32(0);
        a_.ctx.pc = be32(4) & 0xFFFFFF;
        z80::reiniciar(z_.ctx);
        base68_ = a_.ctx.ciclos, basez_ = z_.ctx.ciclos;
    }
    void mapear() {
        for (uint32_t k = 0; k < 8; k++) {
            const uint32_t ini = k << 19;
            const uint32_t fonte = ssf2_ ? (uint32_t)m_.banco[k] << 19 : ini;
            const uint32_t n = fonte < rom_.size() ? (uint32_t)std::min<size_t>(rom_.size() - fonte, 0x80000) : 0;
            if (n) a_.ligar(ini, n, rom_.data() + fonte, nullptr);
            if (n < 0x80000) a_.ligar(ini + n, 0x80000 - n, nullptr, nullptr);
        }
        // ROM maior que 4 MB sem trocar bancos: linear até o começo da área do Z80.
        const uint32_t fim_rom = (uint32_t)std::min<size_t>(rom_.size(), 0xA00000);
        if (fim_rom > 0x400000) a_.ligar(0x400000, fim_rom - 0x400000, rom_.data() + 0x400000, nullptr);
        if (!sram_.empty() && m_.sram_ligada) {
            const uint32_t i = sram_ini_ & ~0x3FFu, f = (sram_fim_ | 0x3FF) + 1;
            a_.ligar(i, f - i, nullptr, nullptr);  // passa pelo chip
        }
        for (uint32_t e = 0xE00000; e < 0x1000000; e += 0x10000) a_.ligar(e, 0x10000, ram_, ram_);
        z_.ligar(0x0000, 0x2000, zram_, zram_);
        z_.ligar(0x2000, 0x2000, zram_, zram_);
    }

    // ---- tempo
    uint64_t t68() const { return m_.t68 + (uint64_t)(uint32_t)(a_.ctx.ciclos - base68_) * kM68; }
    uint64_t tz() const { return m_.tz + (uint64_t)(uint32_t)(z_.ctx.ciclos - basez_) * kMz; }
    void acertar_bases() {
        m_.t68 = t68(), base68_ = a_.ctx.ciclos;
        m_.tz = tz(), basez_ = z_.ctx.ciclos;
    }

    void fatia() {
        jit::Contexto& c = a_.ctx;
        if (m_.roubo) c.ciclos += m_.roubo, m_.roubo = 0;
        const int n = vdp_->nivel_irq();
        if (n && m68k::aceita(c, (uint32_t)n)) {
            m68k::interromper(c, a_.exec->barramento(), (uint32_t)n);
            vdp_->aceitar_irq(n);
        }
        const uint64_t ev = vdp_->proximo_evento(), t = t68();
        if (t < ev) {
            const uint32_t falta = (uint32_t)((ev - t + kM68 - 1) / kM68);
            const uint32_t fim = c.ciclos + falta;
            if (c.regs[m68k::PARADO]) {
                c.ciclos = fim;
            } else if (n) {
                a_.exec->rodar(c.ciclos + std::min(falta, 40u));  // interrupção esperando a máscara baixar
            } else if (vdp_->evento_com_irq()) {
                if (falta > kPreciso) a_.exec->rodar(fim - kPreciso);
                while (!jit::passou(c.ciclos, fim) && !vdp_->nivel_irq() && !c.regs[m68k::PARADO]) {
                    ref68_.passo(c, a_.exec->barramento());
                    if (vdp_->agora() >= ev) break;  // uma DMA passou do evento
                }
            } else {
                a_.exec->rodar(fim);
            }
        }
        const uint64_t agora = t68();
        // O Z80 vê a interrupção do VDP na linha certa: anda até cada evento.
        while (vdp_->proximo_evento() <= agora && !vdp_->quadro_pronto) {
            sincronizar_z(vdp_->proximo_evento());
            vdp_->andar(vdp_->proximo_evento());
        }
        sincronizar_z(std::min(agora, vdp_->proximo_evento()));
    }

    void sincronizar_z(uint64_t t) {
        jit::Contexto& c = z_.ctx;
        if (m_.z_barramento || m_.z_reset) {
            if (tz() < t) m_.tz = t, basez_ = c.ciclos;
            return;
        }
        while (tz() < t && !z_.exec->diferenca()) {
            if (vdp_->int_z80() && z80::aceita_int(c)) {
                z80::interromper(c, z_.exec->barramento(), false);
                continue;  // a entrada da interrupção também gasta ciclos
            }
            const uint32_t falta = (uint32_t)((t - tz() + kMz - 1) / kMz);
            if (c.regs[z80::HALT]) {
                c.ciclos += falta;
                break;
            }
            const bool espera = vdp_->int_z80() && c.regs[z80::EI];
            z_.exec->rodar(c.ciclos + (espera ? 1 : falta));
        }
    }

    void sincronizar_som(uint64_t t) {
        while (m_.tsom + kAmostra <= t) {
            m_.tsom += kAmostra;
            float p = 0;
            int n = 0;
            while (m_.tpsg + kTiquePsg <= m_.tsom) {
                m_.tpsg += kTiquePsg;
                m_.psg.tique();
                for (int k = 0; k < 4; k++) p += m_.psg.canal_agora(k);
                n++;
            }
            int32_t e, d;
            ym_.amostra(m_.tsom / kM68, e, d);
            const float g = n ? p / (float)n * (0.625f / 4) : 0;
            som_.push_back(sega::em_16(filtro_[0].passar((float)e / 32768.0f + g)));
            som_.push_back(sega::em_16(filtro_[1].passar((float)d / 32768.0f + g)));
        }
    }

    // ---- 68000
    void gastar(uint64_t antes, uint64_t depois) {
        if (depois > antes) a_.ctx.ciclos += (uint32_t)((depois - antes + kM68 - 1) / kM68);
    }
    void ver_irq() {
        const int n = vdp_->nivel_irq();
        if (!n || !m68k::aceita(a_.ctx, (uint32_t)n)) return;
        a_.exec->sair();
        a_.ctx.regs[jit::kRegCodigoEscrito] = 1;
    }

    uint32_t ler68(uint32_t e, uint32_t larg) {
        const uint32_t v = palavra68(e & 0xFFFFFE, e, larg);
        return larg == 16 ? v : (e & 1) ? v & 0xFF : v >> 8 & 0xFF;
    }
    // Lê a palavra do endereço par `e`; `exato` e `larg` só importam onde um byte é diferente (RAM do Z80).
    uint32_t palavra68(uint32_t e, uint32_t exato, uint32_t larg) {
        if (e < 0xA00000) {
            if (e >= sram_ini_ && e <= sram_fim_ && m_.sram_ligada && !sram_.empty())
                return (uint32_t)sram_[e - sram_ini_] << 8 | sram_[e - sram_ini_ + 1];
            return 0xFFFF;
        }
        uint64_t t = t68();
        if (e < 0xA10000) {
            if (!m_.z_barramento || m_.z_reset) return 0xFFFF;
            sincronizar_z(t);
            const uint32_t b = ler_espaco_z(larg == 8 ? exato & 0xFFFF : e & 0xFFFF);
            return b << 8 | b;
        }
        if (e < 0xA10020) return ler_es(e & 0x1E, t) * 0x0101u;
        if (e >= 0xA11100 && e < 0xA11200) {
            const uint32_t ocupado = !(m_.z_barramento && !m_.z_reset);
            return ocupado << 8 | 0x3E00;  // o byte baixo é barramento aberto; há jogo que testa o bit 0 dele
        }
        if (e >= 0xC00000 && e < 0xE00000) {
            const uint64_t t0 = t;
            if (vdp_->proximo_evento() <= t) sincronizar_z_por_eventos(t);
            const uint32_t v = vdp_->ler(e & 0x1E, t);
            gastar(t0, t);
            return v;
        }
        return 0xFFFF;
    }

    void esc68(uint32_t e, uint32_t v, uint32_t larg) {
        uint64_t t = t68();
        if (e < 0xA00000) {
            if (!sram_.empty() && m_.sram_ligada && e >= sram_ini_ && e <= sram_fim_) {
                if (larg == 16) sram_[e - sram_ini_] = (uint8_t)(v >> 8), sram_[e - sram_ini_ + 1] = (uint8_t)v;
                else sram_[e - sram_ini_] = (uint8_t)v;
            }
            return;
        }
        if (e < 0xA10000) {
            if (!m_.z_barramento || m_.z_reset) return;
            sincronizar_z(t);
            esc_espaco_z(e & 0xFFFF, (uint8_t)(larg == 16 ? v >> 8 : v), t);
            return;
        }
        if (e < 0xA10020) {
            if (larg == 16 || (e & 1)) esc_es(e & 0x1E, (uint8_t)v, t);
            return;
        }
        if ((e & 0xFFFF00) == 0xA11100) {
            if (larg == 8 && (e & 1)) return;
            sincronizar_z_por_eventos(t);
            m_.z_barramento = (larg == 16 ? v >> 8 : v) & 1;
            return;
        }
        if ((e & 0xFFFF00) == 0xA11200) {
            if (larg == 8 && (e & 1)) return;
            sincronizar_z_por_eventos(t);
            const uint8_t reset = !((larg == 16 ? v >> 8 : v) & 1);
            if (reset && !m_.z_reset) {
                sincronizar_som(t);
                ym_.reiniciar();
            }
            if (!reset && m_.z_reset) z80::reiniciar(z_.ctx);
            m_.z_reset = reset;
            return;
        }
        if ((e & 0xFFFF00) == 0xA13000) {
            if (larg == 8 && !(e & 1)) return;
            const uint32_t r = (e & 0xFE) >> 1;  // $F1 = SRAM, $F3..$FF = bancos de 512 KB
            if (r == 0x78) m_.sram_ligada = !sram_.empty() && ((v & 1) || sram_ini_ >= rom_.size());
            else if (r > 0x78 && ssf2_) m_.banco[r - 0x78] = (uint8_t)(v & 0x3F);
            else return;
            mapear();
            return;
        }
        if (e >= 0xC00000 && e < 0xE00000) {
            const uint32_t p = e & 0x1E;
            if (larg == 8) v = (v & 0xFF) * 0x0101;
            if (p >= 0x10 && p < 0x18) {
                if (larg == 16 || (e & 1)) psg(t, (uint8_t)v);
                return;
            }
            const uint64_t t0 = t;
            if (vdp_->proximo_evento() <= t) sincronizar_z_por_eventos(t);
            vdp_->escrever(p, (uint16_t)v, t);
            gastar(t0, t);
            ver_irq();
        }
    }
    void sincronizar_z_por_eventos(uint64_t t) {
        while (vdp_->proximo_evento() <= t) {
            sincronizar_z(vdp_->proximo_evento());
            vdp_->andar(vdp_->proximo_evento());
        }
        sincronizar_z(t);
    }

    uint16_t ler_dma(uint32_t e) {
        if (e >= 0xE00000) return (uint16_t)(ram_[e & 0xFFFE] << 8 | ram_[(e & 0xFFFE) | 1]);
        const uint8_t* p = a_.mapa.ler[e >> 10];
        if (p) return (uint16_t)(p[e & 0x3FE] << 8 | p[(e & 0x3FE) | 1]);
        if (e < 0xA00000) return (uint16_t)palavra68(e & 0xFFFFFE, e, 16);
        return 0xFFFF;
    }

    // ---- controles e versão
    uint32_t ler_es(uint32_t r, uint64_t t) {
        switch (r) {
            case 0x00: return (japao_ ? 0u : 0x80u) | (pal_ ? 0x40u : 0u) | 0x20u;
            case 0x02: return m_.pad[0].ler(t);
            case 0x04: return m_.pad[1].ler(t);
            case 0x06: return 0x7F;
            case 0x08: return m_.pad[0].direcao;
            case 0x0A: return m_.pad[1].direcao;
            case 0x0E: case 0x14: case 0x1A: return 0xFF;
            default: return 0;
        }
    }
    void esc_es(uint32_t r, uint8_t v, uint64_t t) {
        Controle& p = m_.pad[(r == 4 || r == 0xA) ? 1 : 0];
        if (r == 2 || r == 4) p.dado = v;
        else if (r == 8 || r == 0xA) p.direcao = v;
        else return;
        p.escrever(t, seis_);
    }

    // ---- som
    void psg(uint64_t t, uint8_t v) {
        sincronizar_som(t);
        m_.psg.escrever(v);
    }

    // ---- Z80
    uint32_t ler_espaco_z(uint32_t e) {
        if (e < 0x4000) return zram_[e & 0x1FFF];
        if (e < 0x6000) {
            const uint64_t t = std::max(t68(), tz());
            sincronizar_som(t);
            return ym_.status(t / kM68);
        }
        return 0xFF;
    }
    void esc_espaco_z(uint32_t e, uint8_t v, uint64_t t) {
        if (e < 0x4000) {
            e &= 0x1FFF;
            zram_[e] = v;
            z_.exec->escrita_externa(zram_, e);
        } else if (e < 0x6000) {
            sincronizar_som(t);
            ym_.escrever(e & 3, v, t / kM68);
        } else if (e < 0x6100) {
            m_.banco_z = (m_.banco_z >> 1 | (uint32_t)(v & 1) << 8) & 0x1FF;
        }
    }
    uint32_t ler_z(uint32_t e) {
        if (e >= 0x10000) return 0xFF;
        if (e < 0x6000) {
            if (e < 0x4000) return zram_[e & 0x1FFF];
            const uint64_t t = tz();
            sincronizar_som(t);
            return ym_.status(t / kM68);
        }
        if (e < 0x8000) {
            if (e >= 0x7F00 && e < 0x7F10) {
                const uint32_t v = vdp_agora(e & 0x1E);
                return (e & 1) ? v & 0xFF : v >> 8;
            }
            return 0xFF;
        }
        z_.ctx.ciclos += 3, m_.roubo += 10;
        const uint32_t a = m_.banco_z << 15 | (e & 0x7FFF);
        if (const uint8_t* p = a_.mapa.ler[a >> 10]) return a < 0xA00000 ? p[a & 0x3FF] : 0xFF;
        if (a < 0xA00000) return ler_byte_cartucho(a);
        if (a >= 0xC00000 && a < 0xC00010) {
            const uint32_t v = vdp_agora(a & 0x1E);
            return (a & 1) ? v & 0xFF : v >> 8;
        }
        return 0xFF;
    }
    uint32_t ler_byte_cartucho(uint32_t a) const {
        return !sram_.empty() && m_.sram_ligada && a >= sram_ini_ && a <= sram_fim_ ? sram_[a - sram_ini_] : 0xFF;
    }
    // O Z80 anda atrás do 68000 e do VDP: a leitura dele vê o VDP de agora.
    uint32_t vdp_agora(uint32_t p) {
        uint64_t t = std::max(tz(), vdp_->agora());
        if (t >= vdp_->proximo_evento()) t = vdp_->agora();
        return vdp_->ler(p, t);
    }
    void esc_z(uint32_t e, uint8_t v) {
        if (e >= 0x10000) return;
        const uint64_t t = tz();
        if (e < 0x7F00) {
            esc_espaco_z(e, v, t);
            return;
        }
        if (e < 0x8000) {
            if (e >= 0x7F10 && e < 0x7F18 && (e & 1)) psg(t, v);
            return;
        }
        z_.ctx.ciclos += 3, m_.roubo += 10;
        const uint32_t a = m_.banco_z << 15 | (e & 0x7FFF);
        if (a >= 0xE00000) {
            ram_[a & 0xFFFF] = v;
            a_.exec->escrita_externa(ram_, a & 0xFFFF);
        } else if (a < 0xA00000 && !sram_.empty() && m_.sram_ligada && a >= sram_ini_ && a <= sram_fim_) {
            sram_[a - sram_ini_] = v;
        } else if (a >= 0xC00010 && a < 0xC00018 && (a & 1)) {
            psg(t, v);
        }
    }

    static constexpr uint32_t kPreciso = 320;  // ciclos do 68000 andados um a um antes de uma interrupção

    CpuTraduzida a_, z_;  // 68000 e Z80
    m68k::Tradutor trad68_;
    m68k::Interpretador ref68_;
    z80::Tradutor tradz_;
    z80::Interpretador refz_;
    std::unique_ptr<sega::VdpMd> vdp_;
    sega::Ym2612 ym_;
    sega::Filtro filtro_[2];
    Maquina m_{};
    uint8_t ram_[0x10000] = {}, zram_[0x2000] = {};
    std::vector<uint8_t> rom_, sram_;
    uint32_t sram_ini_ = 0, sram_fim_ = 0;
    uint32_t base68_ = 0, basez_ = 0;
    bool aberto_ = false, pal_ = false, japao_ = false, ssf2_ = false, seis_ = true;
    std::string regiao_ = "auto";
};

}  // namespace

std::unique_ptr<Core> criar_nucleo_md() { return std::make_unique<NucleoMd>(); }

}  // namespace rhemu
