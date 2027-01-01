// RH-Emu — núcleo do Game Boy Advance (S4b, D-83): o ARM7TDMI pelo tradutor (D-72), com vídeo, som, DMA e timers
// derivados do SkyEmu (gba/ppu, gba/apu e aqui).
//
// A CPU anda até o próximo evento (HBlank, fim da linha, estouro de timer, fim da serial); os chips ficam para trás e
// alcançam ela em cada acesso e no fim da fatia. Se o evento pode pedir interrupção, o fim da fatia é andado
// instrução por instrução. DMA, HALT e troca das esperas da memória acontecem entre fatias: o registrador que pede
// isso faz o bloco sair logo depois da instrução.
//
// BIOS: a do dono (bios/gba_bios.bin, 16 KB) se existir; se não, a livre do Cult-of-GBA. O jogo começa direto no
// cartucho; intro=1 passa pela abertura da BIOS.
//
// Opções (além das comuns de cpu_traduzida.hpp): bios = auto | livre; intro = 0 | 1;
// save = auto | nenhum | sram | flash64 | flash128 | eeprom.
#include <algorithm>
#include <cstring>
#include <ctime>

#include "../../third_party/cult-of-gba/bios_livre.hpp"
#include "arm/interpretador.hpp"
#include "arm/tradutor.hpp"
#include "cpu_traduzida.hpp"
#include "gba/apu.hpp"
#include "gba/ppu.hpp"
#include "rhemu/remendos.hpp"
#include "rhemu/util.hpp"

namespace rhemu {

namespace {

constexpr uint64_t kNunca = ~0ull;
constexpr uint32_t kLinha = 1232, kHBlank = 1006, kDesenho = 46;  // ciclos: linha, começo do HBlank e do 1º ponto

enum Irq : uint16_t { IrqVBlank = 1, IrqHBlank = 2, IrqVCount = 4, IrqTimer0 = 8, IrqSerial = 0x80, IrqDma0 = 0x100, IrqTeclas = 0x1000 };
enum TipoSave : uint8_t { SemSave, Sram, Flash64, Flash128, Eeprom };

class NucleoGba final : public NucleoTraduzido {
public:
    explicit NucleoGba(std::string pasta_bios) : pasta_bios_(std::move(pasta_bios)) {
        jit::Mapa& m = c_.mapa;
        m.preparar(28, 10);
        m.chip = this;
        m.chip_ler = [](void* p, uint32_t e) -> uint32_t { return eu(p)->ler8(e); };
        m.chip_esc = [](void* p, uint32_t e, uint32_t v) { eu(p)->esc(e, v & 0xFF, 8); };
        m.chip_ler_larg = [](void* p, uint32_t e, uint32_t l) -> uint32_t { return l == 32 ? eu(p)->ler32(e) : eu(p)->ler16(e); };
        m.chip_esc_larg = [](void* p, uint32_t e, uint32_t v, uint32_t l) { eu(p)->esc(e, v, l); };
        // Leituras sem efeito, paradas até o próximo evento (D-246). Fora: o som e os contadores, que andam com o tempo.
        m.espera = true;
        m.fixas = {{0x04000000, 0x04000060}, {0x040000B0, 0x040000E0}, {0x04000120, 0x04000400}};
        ref_.mapa = &m;
    }
    ~NucleoGba() override { descarregar_jogo(); }

    InfoNucleo info() const override { return {"gba", "RH-Emu S4b (ARM7 traduzido) + vídeo e som derivados do SkyEmu", "gba"}; }

    bool carregar_jogo(const std::string& caminho, std::string& erro) override {
        std::vector<uint8_t> rom;
        if (!remendos::ler_rom(caminho, rom, erro)) return false;
        if (rom.size() < 0xC0 || rom.size() > 0x2000000) {
            erro = "o arquivo não parece um jogo de Game Boy Advance (" + std::to_string(rom.size()) + " bytes)";
            return false;
        }
        descarregar_jogo();
        c_.abrir_cache(op_, jit::pasta_do_jogo("gba", "", rom.data(), rom.size()), trad_);
        rom_ = std::move(rom);
        tam_rom_ = (uint32_t)rom_.size();
        achar_save();
        rom_.resize((rom_.size() + 0x3FF) & ~size_t(0x3FF), 0xFF);
        abrir_bios();
        montar_mapa();
        std::fill(std::begin(save_), std::end(save_), 0xFF);
        eeprom_bits_ = 0;
        gpio_original_ = false;
        aberto_ = true;
        ligar_console();
        configurar();
        c_.exec->precarregar();
        return true;
    }
    void descarregar_jogo() override {
        c_.fechar();
        aberto_ = false;
    }

    InfoAV av() const override {
        InfoAV a;
        a.fps = 16777216.0 / (kLinha * 228.0);
        a.taxa_audio = 16777216.0 / gba::Apu::kCiclosAmostra;
        a.largura = a.largura_max = gba::Ppu::kLargura;
        a.altura = a.altura_max = gba::Ppu::kAltura;
        a.proporcao = 1.5f;
        return a;
    }

    void definir_entrada(const Entrada& en) override {
        const uint32_t b = sem_opostas(en.jogador[0].botoes);
        auto t = [&](Botao x) { return b >> x & 1u; };
        m_.teclas = (uint16_t)(~(t(BotaoA) | t(BotaoX) | (t(BotaoB) | t(BotaoY)) << 1 | t(BotaoSelect) << 2 | t(BotaoStart) << 3 |
                                 t(BotaoDireita) << 4 | t(BotaoEsquerda) << 5 | t(BotaoCima) << 6 | t(BotaoBaixo) << 7 |
                                 t(BotaoR) << 8 | t(BotaoL) << 9) & 0x3FF);
        ver_teclas();
    }

    void rodar_quadro(Saida& sd) override {
        if (!aberto_) return;
        {
            Medidor::Trecho t(medidor_, parte_cpu_);
            m_.quadro_pronto = 0;
            ppu_.sem_imagem = op_.ot.pulo.proximo();
            m_.t = agora(), base_ = c_.ctx.ciclos;
            while (!m_.quadro_pronto && !c_.exec->diferenca()) fatia();
            apu_.andar(agora(), som_);
            c_.contar_quadro();
        }
        // D-180: invalidações do tradutor por segundo (a cada 60 quadros): código que o jogo reescreve (na IWRAM, por
        // exemplo) volta a ser traduzido, e muitas por segundo explicam quadros lentos.
        if (++quadros_inval_ >= 60) {
            const uint32_t inv = c_.exec->estatistica().invalidados;
            inval_seg_ = inv - inval_antes_, inval_antes_ = inv, quadros_inval_ = 0;
            if (inval_seg_ > inval_pico_) inval_pico_ = inval_seg_;
        }
        entregar(sd, ppu_.sem_imagem ? nullptr : ppu_.tela(), gba::Ppu::kLargura, gba::Ppu::kAltura, gba::Ppu::kLargura * 4);
        entregar_som(sd);
    }

    void reiniciar() override {
        if (!aberto_) return;
        ligar_console();
        c_.exec->esquecer_tudo();
    }

    bool salvar_estado(std::vector<uint8_t>& d) override {
        if (!aberto_) return false;
        m_.t = agora(), base_ = c_.ctx.ciclos;
        const Cabeca c{{'R', 'H', 'G', 'A'}, 1, (uint32_t)tipo_save_, eeprom_bits_};
        d.clear();
        por(d, &c, sizeof c);
        por(d, c_.ctx.regs, 4 * jit::kRegsEstado);
        por(d, &c_.ctx.pc, 4);
        por(d, &c_.ctx.ciclos, 4);
        por(d, &m_, sizeof m_);
        por(d, &ppu_.e, sizeof ppu_.e);
        por(d, &apu_.e, sizeof apu_.e);
        por(d, ewram_, sizeof ewram_);
        por(d, iwram_, sizeof iwram_);
        por(d, save_, tam_save());
        return true;
    }
    bool carregar_estado(std::span<const uint8_t> d) override {
        if (!aberto_) return false;
        Cabeca c;
        size_t o = 0;
        if (!tirar(d, o, &c, sizeof c) || std::memcmp(c.marca, "RHGA", 4) || c.versao != 1 || c.save != tipo_save_ ||
            d.size() != sizeof c + 4 * jit::kRegsEstado + 8 + sizeof m_ + sizeof ppu_.e + sizeof apu_.e + sizeof ewram_ +
                            sizeof iwram_ + tam_save())
            return false;
        eeprom_bits_ = c.eeprom_bits;
        tirar(d, o, c_.ctx.regs, 4 * jit::kRegsEstado);
        tirar(d, o, &c_.ctx.pc, 4);
        tirar(d, o, &c_.ctx.ciclos, 4);
        tirar(d, o, &m_, sizeof m_);
        tirar(d, o, &ppu_.e, sizeof ppu_.e);
        tirar(d, o, &apu_.e, sizeof apu_.e);
        tirar(d, o, ewram_, sizeof ewram_);
        tirar(d, o, iwram_, sizeof iwram_);
        tirar(d, o, save_, tam_save());
        base_ = c_.ctx.ciclos;
        som_.clear();
        esperas();
        gpio_na_rom();
        c_.exec->esquecer_tudo();
        return true;
    }

    void vibracao(unsigned j, float& forte, float& fraco) override {   // Prompt 4 (D-504): o pino 3 do GPIO, quando é saída
        forte = fraco = aberto_ && motor_ && !j && (m_.gpio_dado & m_.gpio_dir & 8) ? 1.0f : 0.0f;
    }
    std::vector<TrechoMemoria> memoria_conquistas() override {
        if (!aberto_) return {};
        std::vector<TrechoMemoria> v{{0, sizeof iwram_, iwram_}, {0x8000, sizeof ewram_, ewram_}};
        if (const size_t n = tam_save()) v.push_back({0x48000, (uint32_t)std::min<size_t>(n, 0x10000), save_});
        return v;
    }
    std::span<uint8_t> memoria_save() override { return {save_, aberto_ ? tam_save() : 0}; }

    void definir_opcao(const std::string& k, const std::string& v) override {
        bool refazer = false;
        if (op_.definir(k, v, refazer)) {
            if (refazer && aberto_) configurar();
        } else if (k == "bios") {
            opcao_bios_ = v;
        } else if (k == "intro") {
            intro_ = v == "1" || v == "sim";
        } else if (k == "save") {
            opcao_save_ = v;
        }
    }

    // S7 (D-114): a ROM inteira está no mapa; o que o jogo copia para a RAM fica para a hora do jogo.
    void partes_de_codigo(std::vector<jit::ParteCodigo>& v) override {
        if (!aberto_ || c_.arquivo.empty()) return;
        jit::ParteCodigo p = c_.parte("ARM7TDMI", trad_);
        p.opcoes.faixas = {{0, sizeof bios_}, {0x08000000, 0x08000000 + tam_rom_}};
        p.entradas = {0x08000000, c_.ctx.pc, 0x18};
        jit::achar_funcoes(jit::Cara::Arm, rom_.data(), tam_rom_, 0x08000000, p.entradas);
        v.push_back(std::move(p));
    }

    std::string status() const override {
        if (!aberto_) return {};
        static const char* kNomes[] = {"nenhum", "SRAM", "flash 64 KB", "flash 128 KB", "EEPROM"};
        return "BIOS: " + texto_bios_ + "; save: " + kNomes[tipo_save_] + "\nARM7: " + c_.status() +
               (c_.exec ? "\nInvalidações do tradutor: " + std::to_string(inval_seg_) + " por segundo (pico " +
                              std::to_string(inval_pico_) + ")"
                        : std::string());
    }
    std::string parada() const override {
        return aberto_ && c_.exec && c_.exec->diferenca() ? c_.exec->relatorio() : std::string();
    }

private:
    static NucleoGba* eu(void* p) { return static_cast<NucleoGba*>(p); }
    struct Cabeca { char marca[4]; uint32_t versao, save, eeprom_bits; };
    struct Dma { uint32_t org, dst, resta, trava; };
    struct Timer { uint64_t t0; uint16_t valor, recarga, ctl; };
    struct Maquina {
        uint64_t t;                 // ciclo da CPU em base_
        uint64_t t_linha, t_serial; // começo da linha atual; fim da transferência da serial
        uint64_t t_irq;             // quando a CPU enxerga a interrupção pedida
        uint16_t io[0x200];         // registradores como foram escritos (os que não são do vídeo nem do som)
        uint16_t ie, iflag, ime, teclas;
        uint16_t linha;
        uint8_t hblank, parado, quadro_pronto, irq_teclas;
        uint8_t dma_pede, dma_som, dma_video, esperas_mudaram;  // um bit por canal
        Dma dma[4];
        Timer timer[4];
        // cartucho
        uint8_t flash, flash_id, flash_banco;
        uint16_t gpio_dado, gpio_dir, gpio_le;  // o que o jogo escreveu
        uint8_t gpio_fora;                      // o pino de dados quando é o relógio que fala
        struct { uint64_t entra, sai; uint32_t bits, comando; uint8_t estado, relogio; } rtc;
        struct { uint64_t entra, sai; uint32_t bits, resta, end; } eeprom;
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

    // ---- cartucho, BIOS e mapa
    size_t tam_save() const {
        static const size_t k[] = {0, 0x8000, 0x10000, 0x20000, 0x2000};
        return k[tipo_save_];
    }
    // As bibliotecas da Nintendo deixam o nome do tipo de save no cartucho.
    void achar_save() {
        static const struct { const char* nome; TipoSave t; } k[] = {
            {"EEPROM_V", Eeprom}, {"SRAM_V", Sram}, {"SRAM_F_V", Sram}, {"FLASH_V", Flash64}, {"FLASH512_V", Flash64}, {"FLASH1M_V", Flash128}};
        static const struct { const char* nome; TipoSave t; } kOp[] = {
            {"nenhum", SemSave}, {"sram", Sram}, {"flash64", Flash64}, {"flash128", Flash128}, {"eeprom", Eeprom}};
        tipo_save_ = SemSave;
        rtc_ = false;
        for (uint32_t o = 0; o + 12 <= tam_rom_; o += 4) {
            const char* p = reinterpret_cast<const char*>(rom_.data() + o);
            if (*p != 'E' && *p != 'S' && *p != 'F') continue;
            if (!std::memcmp(p, "SIIRTC_V", 8)) rtc_ = true;
            for (const auto& x : k)
                if (tipo_save_ == SemSave && !std::memcmp(p, x.nome, std::strlen(x.nome))) tipo_save_ = x.t;
        }
        for (const auto& x : kOp)
            if (opcao_save_ == x.nome) tipo_save_ = x.t;
        // Prompt 4 (D-504): os cartuchos com motor (Drill Dozer e WarioWare: Twisted!) ligam o motor no pino 3 do GPIO.
        motor_ = false;
        if (tam_rom_ >= 0xB0)
            for (const char* c : {"V49E", "V49J", "V49P", "RZWE", "RZWJ", "RZWP"})
                if (!std::memcmp(rom_.data() + 0xAC, c, 4)) motor_ = true;
    }

    void abrir_bios() {
        std::memset(bios_, 0, sizeof bios_);
        std::memcpy(bios_, gba::kBiosLivre, gba::kTamBiosLivre);
        texto_bios_ = "livre (Cult-of-GBA)";
        if (opcao_bios_ == "livre") return;
        for (const char* nome : {"gba_bios.bin", "GBA_BIOS.BIN", "gba.bin"}) {
            std::vector<uint8_t> b;
            std::string erro;
            if (!ler_arquivo(pasta_bios_ + "/" + nome, b, erro)) continue;
            if (b.size() != sizeof bios_) {
                texto_bios_ += "; " + std::string(nome) + " não tem 16 KB e não foi usada";
                continue;
            }
            std::memcpy(bios_, b.data(), b.size());
            texto_bios_ = std::string("do dono (") + nome + ")";
            return;
        }
    }

    void montar_mapa() {
        jit::Mapa& m = c_.mapa;
        std::fill(m.ler.begin(), m.ler.end(), nullptr);
        std::fill(m.esc.begin(), m.esc.end(), nullptr);
        m.ligar(0, sizeof bios_, bios_, true, false);
        for (uint32_t a = 0x02000000; a < 0x03000000; a += sizeof ewram_) m.ligar(a, sizeof ewram_, ewram_, true, true);
        for (uint32_t a = 0x03000000; a < 0x04000000; a += sizeof iwram_) m.ligar(a, sizeof iwram_, iwram_, true, true);
        // Paleta, VRAM e OAM: leitura direta, escrita pelo chip (a de 8 bits é diferente).
        for (uint32_t a = 0; a < 0x01000000; a += 0x400) {
            m.ligar(0x05000000 + a, 0x400, ppu_.e.pal, true, false);
            m.ligar(0x07000000 + a, 0x400, ppu_.e.oam, true, false);
            m.ligar(0x06000000 + a, 0x400, ppu_.e.vram + end_vram(a), true, false);
        }
        for (uint32_t a = 0x08000000; a < 0x0E000000; a += 0x02000000) {
            uint32_t n = (uint32_t)rom_.size();
            if (tipo_save_ == Eeprom && a == 0x0C000000) n = std::min(n, tam_rom_ > 0x1000000 ? 0x1FFFC00u : 0x1000000u);
            m.ligar(a, n, rom_.data(), true, false);
        }
        m.codigo = m.ler;
        for (uint32_t p = 0; p < sizeof bios_ >> m.bits_pagina; p++) m.ler[p] = nullptr;  // só a BIOS lê a BIOS
    }
    static uint32_t end_vram(uint32_t e) {
        e &= 0x1FFFF;
        return e < 0x18000 ? e : e - 0x8000;
    }

    void configurar() { c_.criar(op_, trad_, ref_, 32u << 20); }

    void ligar_console() {
        const uint16_t teclas = m_.teclas;
        m_ = Maquina{};
        m_.teclas = teclas ? teclas : 0x3FF;
        m_.t_serial = kNunca;
        std::memset(ewram_, 0, sizeof ewram_);
        std::memset(iwram_, 0, sizeof iwram_);
        ppu_.reiniciar();
        apu_.reiniciar(0);
        som_.clear();
        gpio_na_rom();
        const bool intro = intro_ && texto_bios_.starts_with("do dono");
        arm::reiniciar(c_.ctx, intro ? 0 : 0x08000000, !intro);
        base_ = c_.ctx.ciclos;
        if (!intro) {
            m_.io[0x300 >> 1] = 1;
            m_.io[0x134 >> 1] = 0x8000;
            ppu_.escrever(0, 0x80);
            apu_.escrever(0x24, 0x80);
            apu_.escrever(0x20, 0x77), apu_.escrever(0x21, 0xFF);
            apu_.escrever(0x22, 0x0E), apu_.escrever(0x23, 0x88);
        }
        ppu_.comecar_linha(0);
        esperas();
    }

    // WAITCNT: ciclos além de 1 em cada acesso (as linhas estão em arm7.hpp).
    void esperas() {
        m_.esperas_mudaram = 0;
        auto& e = c_.ctx.espera;
        std::memset(e, 0, sizeof e);
        const uint32_t w = m_.io[0x204 >> 1];
        static const int kN[4] = {4, 3, 2, 8}, kS[3][2] = {{2, 1}, {4, 1}, {8, 1}};
        const bool prefetch = w >> 14 & 1;
        auto regiao = [&](int r, int n16, int s16, int n32, int s32) {  // custos inteiros
            e[arm::EspDado16][r] = (int8_t)(n16 - 1);
            e[arm::EspDado32][r] = (int8_t)(n32 - 1);
            e[arm::EspSeq32][r] = (int8_t)(s32 - 1);
            e[arm::EspBusca16][r] = (int8_t)(s16 - 1);
            e[arm::EspBusca32][r] = (int8_t)(s32 - 1);
            e[arm::EspSalto16][r] = (int8_t)(n16 + s16 - 2);
            e[arm::EspSalto32][r] = (int8_t)(n32 + s32 - 2);
        };
        for (int r = 0; r < 16; r++) regiao(r, 1, 1, 1, 1);
        regiao(2, 3, 3, 6, 6);
        regiao(5, 1, 1, 2, 2);
        regiao(6, 1, 1, 2, 2);
        for (int k = 0; k < 3; k++) {
            const int n = 1 + kN[w >> (2 + 3 * k) & 3], s = 1 + kS[k][w >> (4 + 3 * k) & 1];
            for (int r = 8 + 2 * k; r < 10 + 2 * k; r++) regiao(r, n, s, n + s, 2 * s);
        }
        const int sram = 1 + kN[w & 3];
        regiao(14, sram, sram, sram, sram);
        regiao(15, sram, sram, sram, sram);
        // Código no cartucho: a busca depois de um acesso é fora de sequência. Com o prefetch ela já estava pronta, a
        // não ser que o acesso também fosse ao cartucho.
        const int n0 = e[arm::EspDado16][8], s0 = e[arm::EspBusca16][8];
        for (int r = 0; r < 16; r++) {
            const int depois = prefetch && !(r >= 8 && r < 14) ? -s0 : n0 - s0;
            e[arm::EspRom16][r] = (int8_t)(e[arm::EspDado16][r] + depois);
            e[arm::EspRom32][r] = (int8_t)(e[arm::EspDado32][r] + depois);
        }
    }

    // ---- tempo
    uint64_t agora() const { return m_.t + (uint32_t)(c_.ctx.ciclos - base_); }
    void parar() {  // o bloco sai logo depois desta instrução e a fatia acaba
        c_.exec->sair();
        c_.ctx.regs[jit::kRegCodigoEscrito] = 1;
    }
    bool irq_pedida() const { return (m_.ime & 1) && (m_.ie & m_.iflag); }
    void pedir(uint16_t i, uint64_t t) {
        const bool antes = irq_pedida();
        m_.iflag |= i;
        if (!antes) m_.t_irq = t + kAtrasoIrq;
    }

    void fatia() {
        jit::Contexto& c = c_.ctx;
        if (m_.esperas_mudaram) esperas();
        if (m_.dma_pede) rodar_dma(4);
        if (m_.parado && (m_.ie & m_.iflag)) {  // a CPU só volta do HALT já enxergando a interrupção
            m_.parado = 0;
            c.ciclos += kAtrasoIrq;
            m_.t_irq = 0;
        }
        const bool pedida = irq_pedida(), irq = pedida && agora() >= m_.t_irq;
        if (irq && arm::interromper(c)) c.ciclos += 5;
        bool com_irq = false;
        const uint64_t ev = proximo_evento(com_irq), t = agora();
        if (t < ev) {
            const uint32_t falta = (uint32_t)(ev - t), fim = c.ciclos + falta;
            if (m_.parado) {
                c.ciclos += falta;
            } else if (pedida && !irq) {
                ref_.passo(c, c_.exec->barramento());
            } else if (irq) {
                c_.exec->rodar(c.ciclos + 1);  // pedida e ainda mascarada no CPSR
            } else if (com_irq) {
                if (falta > kPreciso) c_.exec->rodar(fim - kPreciso);
                while (!jit::passou(c.ciclos, fim) && !m_.parado && !m_.dma_pede && !m_.esperas_mudaram && !irq_pedida())
                    ref_.passo(c, c_.exec->barramento());
            } else {
                c_.exec->rodar(fim);
            }
        }
        andar(agora());
    }

    uint64_t proximo_evento(bool& com_irq) const {
        const uint16_t ds = m_.io[2];
        uint64_t ev;
        if (!m_.hblank) {
            ev = m_.t_linha + kHBlank;
            com_irq = ds & 0x10;
        } else {
            const int y = (m_.linha + 1) % 228;
            ev = m_.t_linha + kLinha;
            com_irq = (y == 160 && (ds & 8)) || ((ds & 0x20) && y == ds >> 8);
        }
        for (int k = 0; k < 4; k++) {
            const uint64_t e = estouro(k);
            if (e < ev) ev = e, com_irq = m_.timer[k].ctl & 0x40;
        }
        if (m_.t_serial < ev) ev = m_.t_serial, com_irq = true;
        return ev;
    }

    void andar(uint64_t t) {
        for (;;) {
            bool x;
            const uint64_t ev = proximo_evento(x);
            if (ev > t) return;
            if (m_.t_serial <= ev) {
                m_.t_serial = kNunca;
                m_.io[0x128 >> 1] &= (uint16_t)~0x80;
                if (m_.io[0x128 >> 1] & 0x4000) pedir(IrqSerial, ev);
            }
            for (int k = 0; k < 4; k++)
                if (estouro(k) <= ev) andar_timer(k, ev);
            if (!m_.hblank && m_.t_linha + kHBlank <= ev) {
                m_.hblank = 1;
                ppu_.fim_linha();
                if (m_.io[2] & 0x10) pedir(IrqHBlank, ev);
                if (m_.linha < 160) disparar_dma(2);
                if (m_.linha >= 2 && m_.linha < 162) disparar_dma(3);
            } else if (m_.hblank && m_.t_linha + kLinha <= ev) {
                m_.hblank = 0;
                m_.t_linha += kLinha;
                m_.linha = (uint16_t)((m_.linha + 1) % 228);
                ppu_.comecar_linha(m_.linha);
                if (m_.linha == 160) {
                    m_.quadro_pronto = 1;
                    if (m_.io[2] & 8) pedir(IrqVBlank, ev);
                    disparar_dma(1);
                }
                if ((m_.io[2] & 0x20) && m_.linha == m_.io[2] >> 8) pedir(IrqVCount, ev);
            }
        }
    }
    void desenhar_agora() {
        const int64_t d = (int64_t)(agora() - m_.t_linha) - kDesenho;
        if (d > 0) ppu_.desenhar_ate((int)(d / 4));
    }

    // ---- timers
    static int divisor(uint16_t ctl) {
        static const int k[4] = {0, 6, 8, 10};
        return k[ctl & 3];
    }
    bool cascata(int k) const { return k && (m_.timer[k].ctl & 4); }
    bool alimenta(int k) const {  // o som direto usa este timer
        return k < 2 && ((apu_.cnt_h() >> 10 & 1) == k || (apu_.cnt_h() >> 14 & 1) == k) && apu_.ligado();
    }
    // Ciclo do próximo estouro que faz alguma coisa; sem efeito nenhum, o valor é calculado quando alguém lê.
    uint64_t estouro(int k) const {
        const Timer& t = m_.timer[k];
        if (!(t.ctl & 0x80) || cascata(k)) return kNunca;
        if (!(t.ctl & 0x40) && !alimenta(k) && !(k < 3 && (m_.timer[k + 1].ctl & 0x84) == 0x84)) return kNunca;
        const int p = divisor(t.ctl);
        return ((t.t0 >> p) + (0x10000u - t.valor)) << p;
    }
    void andar_timer(int k, uint64_t t) {
        Timer& x = m_.timer[k];
        if (!(x.ctl & 0x80) || cascata(k) || t <= x.t0) return;
        const int p = divisor(x.ctl);
        const uint64_t n = (t >> p) - (x.t0 >> p);
        x.t0 = t;
        somar_timer(k, n);
    }
    void somar_timer(int k, uint64_t n) {
        Timer& x = m_.timer[k];
        const uint32_t ate = 0x10000u - x.valor;
        if (n < ate) {
            x.valor = (uint16_t)(x.valor + n);
            return;
        }
        n -= ate;
        const uint32_t per = 0x10000u - x.recarga;
        const uint64_t vezes = 1 + n / per;
        x.valor = (uint16_t)(x.recarga + n % per);
        if (x.ctl & 0x40) pedir((uint16_t)(IrqTimer0 << k), x.t0);
        if (alimenta(k)) {
            apu_.andar(std::max(apu_.e.t, x.t0), som_);
            for (int f = 0; f < 2; f++)
                if ((apu_.cnt_h() >> (10 + 4 * f) & 1) == k)
                    for (uint64_t v = 0; v < std::min<uint64_t>(vezes, 32); v++)
                        if (apu_.tirar(f)) m_.dma_som |= (uint8_t)(2 << f);
            for (int d = 1; d <= 2; d++)
                if ((m_.dma_som >> d & 1) && (ctl_dma(d) & 0xB000) == 0xB000) m_.dma_pede |= (uint8_t)(1 << d);
            m_.dma_som = 0;
        }
        if (k < 3 && (m_.timer[k + 1].ctl & 0x84) == 0x84) somar_timer(k + 1, vezes);
    }

    // ---- DMA
    uint16_t& ctl_dma(int k) { return m_.io[(0xBA + 12 * k) >> 1]; }
    void disparar_dma(int quando) {  // 1 = VBlank, 2 = HBlank, 3 = vídeo (canal 3)
        for (int k = quando == 3 ? 3 : 0; k < 4; k++) {
            const uint16_t c = ctl_dma(k);
            if (!(c & 0x8000) || (c >> 12 & 3) != quando) continue;
            if (quando == 3) {
                if (m_.linha == 2) m_.dma_video = 1;
                if (!m_.dma_video) continue;
                if (m_.linha == 161) ctl_dma(3) &= (uint16_t)~0x200, m_.dma_video = 0;
            }
            m_.dma_pede |= (uint8_t)(1 << k);
        }
    }
    void escrever_ctl_dma(int k, uint16_t v) {
        const uint16_t antes = ctl_dma(k);
        ctl_dma(k) = v & (k == 3 ? 0xFFE0 : 0xF7E0);
        if (!(v & 0x8000)) {
            m_.dma_pede &= (uint8_t)~(1 << k);
            return;
        }
        if (antes & 0x8000) return;
        const uint16_t* r = m_.io + (0xB0 + 12 * k) / 2;
        const uint32_t alinha = (v & 0x400) ? ~3u : ~1u;
        Dma& d = m_.dma[k];
        d.org = (r[0] | (uint32_t)r[1] << 16) & (k ? 0x0FFFFFFF : 0x07FFFFFF) & alinha;
        d.dst = (r[2] | (uint32_t)r[3] << 16) & (k == 3 ? 0x0FFFFFFF : 0x07FFFFFF) & alinha;
        d.resta = 0;
        if (!(v & 0x3000)) {
            m_.dma_pede |= (uint8_t)(1 << k);
            parar();
        }
    }
    uint32_t custo(uint32_t e, bool larg32, bool seq) const {
        const auto& t = c_.ctx.espera;
        const uint32_t r = e >> 24 & 15;
        if (larg32) return 1 + (uint32_t)t[seq ? arm::EspSeq32 : arm::EspDado32][r];
        return 1 + (uint32_t)t[seq ? arm::EspBusca16 : arm::EspDado16][r];
    }
    // Roda os canais pedidos com prioridade maior que `abaixo_de`; um pode interromper o outro.
    void rodar_dma(int abaixo_de) {
        for (int k = 0; k < abaixo_de; k++) {
            if (!(m_.dma_pede >> k & 1)) continue;
            m_.dma_pede &= (uint8_t)~(1 << k);
            canal_dma(k);
            k = -1;
        }
    }
    void canal_dma(int k) {
        static const int kPasso[4] = {1, -1, 0, 1};
        jit::Contexto& c = c_.ctx;
        Dma& d = m_.dma[k];
        const uint16_t ctl = ctl_dma(k);
        const uint16_t* r = m_.io + (0xB0 + 12 * k) / 2;
        const bool som = (ctl & 0x3000) == 0x3000 && (k == 1 || k == 2), l32 = som || (ctl & 0x400);
        const uint32_t n = l32 ? 4 : 2, maximo = k == 3 ? 0x10000 : 0x4000;
        d.resta = som ? 4 : r[4] & (maximo - 1);
        if (!d.resta) d.resta = maximo;
        if (k == 3 && tipo_save_ == Eeprom && na_eeprom(d.dst)) {  // o tamanho do pedido diz o da EEPROM
            if (d.resta == 9 || d.resta == 73) eeprom_bits_ = 6;
            else if (d.resta == 17 || d.resta == 81) eeprom_bits_ = 14;
        }
        int po = kPasso[ctl >> 7 & 3], pd = som ? 0 : kPasso[ctl >> 5 & 3];
        if (d.org >= 0x08000000 && d.org < 0x0E000000) po = 1;  // o cartucho só anda para a frente
        c.ciclos += 2;
        bool seq = false;
        while (d.resta) {
            const uint32_t org = d.org & ~(n - 1), dst = d.dst & ~(n - 1);
            if (org >= 0x02000000) {
                d.trava = l32 ? ler32(org) : ler16(org) * 0x10001u;
                c.ciclos += custo(org, l32, seq);
            }
            const bool rom_rom = org >= 0x08000000 && org < 0x0E000000 && dst >= 0x08000000 && dst < 0x0E000000;
            c.ciclos += custo(dst, l32, seq || rom_rom);
            esc(dst, l32 ? d.trava : d.trava >> ((dst & 2) * 8) & 0xFFFF, l32 ? 32 : 16);
            d.org += (uint32_t)(po * (int)n);
            d.dst += (uint32_t)(pd * (int)n);
            d.resta--;
            seq = true;
            const uint64_t t = agora();
            if (t >= evento_dma_) {
                andar(t);
                bool x;
                evento_dma_ = proximo_evento(x);
                if (m_.dma_pede & ((1 << k) - 1)) {
                    rodar_dma(k);
                    seq = false;
                }
            }
        }
        evento_dma_ = 0;
        m_.dma_pede &= (uint8_t)~(1 << k);  // o que pediu enquanto rodava se perde
        if (ctl & 0x4000) pedir((uint16_t)(IrqDma0 << k), agora());
        if (!(ctl & 0x200) || !(ctl & 0x3000)) {
            ctl_dma(k) &= 0x7FFF;
        } else if ((ctl >> 5 & 3) == 3 && !som) {
            d.dst = (r[2] | (uint32_t)r[3] << 16) & (k == 3 ? 0x0FFFFFFF : 0x07FFFFFF) & ~(n - 1);
        }
    }

    // ---- memória fora das páginas diretas (e a DMA)
    const uint8_t* direta(uint32_t e) const {
        const uint8_t* p = c_.mapa.ler[e >> 10];
        return p ? p + (e & 0x3FF) : nullptr;
    }
    uint32_t ler8(uint32_t e) {
        if (const uint8_t* p = direta(e)) return *p;
        if ((e >> 24) >= 14) return ler_save(e);
        return ler16(e & ~1u) >> ((e & 1) * 8) & 0xFF;
    }
    uint32_t ler16(uint32_t e) {
        if (const uint8_t* p = direta(e)) return p[0] | p[1] << 8;
        switch (e >> 24) {
            case 0: case 1: return ler_bios(e) >> ((e & 2) * 8) & 0xFFFF;
            case 4: return (e & 0xFFFFFF) < 0x400 ? ler_io(e & 0x3FF) : 0;
            case 14: case 15: return ler_save(e) * 0x101u;
            default:
                if (na_eeprom(e)) return ler_eeprom();
                return e >> 1 & 0xFFFF;  // cartucho vazio: sobra o endereço no barramento
        }
    }
    uint32_t ler32(uint32_t e) {
        if (const uint8_t* p = direta(e)) return jit::ler_direto(p, 4, 0);
        if ((e >> 24) >= 14) return ler_save(e) * 0x01010101u;
        const uint32_t b = ler16(e);
        return b | ler16(e + 2) << 16;
    }
    uint32_t ler_bios(uint32_t e) const {
        const uint32_t* r = c_.ctx.regs;
        if (e >= sizeof bios_) return 0;
        if (r[arm::EM_BIOS]) return jit::ler_direto(bios_ + (e & ~3u), 4, 0);
        // Fora da BIOS sobra a última busca dela. Na livre, a volta de uma chamada deixa outro valor que na original.
        return r[arm::BIOS_ABERTA] == 0xEAFFFFFE ? 0xE3A02004 : r[arm::BIOS_ABERTA];
    }

    void esc(uint32_t e, uint32_t v, uint32_t larg) {
        switch (e >> 24) {
            case 2: esc_ram(ewram_, e & 0x3FFFF, v, larg); break;
            case 3: esc_ram(iwram_, e & 0x7FFF, v, larg); break;
            case 4:
                if ((e & 0xFFFFFF) >= 0x400) break;
                if (larg == 32) esc_io(e & 0x3FC, v & 0xFFFF, 0xFFFF), esc_io((e & 0x3FC) + 2, v >> 16, 0xFFFF);
                else if (larg == 16) esc_io(e & 0x3FE, v, 0xFFFF);
                else esc_io(e & 0x3FE, v << ((e & 1) * 8), (e & 1) ? 0xFF00 : 0x00FF);
                break;
            case 5:
                if (!m_.hblank && m_.linha < 160) desenhar_agora();
                if (larg == 8) v *= 0x101, larg = 16, e &= ~1u;
                jit::esc_direto(ppu_.e.pal + (e & 0x3FF), larg / 8, v, 0);
                break;
            case 6: {
                const uint32_t a = end_vram(e);
                if (larg == 8) {  // só os fundos aceitam, e gravam o byte dobrado
                    if (a >= ((ppu_.e.reg[0] & 7) >= 3 ? 0x14000u : 0x10000u)) break;
                    jit::esc_direto(ppu_.e.vram + (a & ~1u), 2, v * 0x101, 0);
                } else {
                    jit::esc_direto(ppu_.e.vram + a, larg / 8, v, 0);
                }
                break;
            }
            case 7:
                if (larg != 8) jit::esc_direto(ppu_.e.oam + (e & 0x3FF), larg / 8, v, 0);
                break;
            case 14: case 15: esc_save(e & 0xFFFF, (uint8_t)(v >> ((e & (larg / 8 - 1)) * 8))); break;
            default:
                if (e < 0x08000000) break;
                if (na_eeprom(e)) esc_eeprom(v & 1);
                else if ((rtc_ || motor_) && larg != 8 && (e & 0x1FFFFFF) >= 0xC4 && (e & 0x1FFFFFF) < 0xCA) {
                    esc_gpio(e & 0xFE, (uint16_t)v);
                    if (larg == 32) esc_gpio((e & 0xFE) + 2, (uint16_t)(v >> 16));
                }
        }
    }
    void esc_ram(uint8_t* m, uint32_t o, uint32_t v, uint32_t larg) {  // só a DMA passa por aqui
        jit::esc_direto(m + o, larg / 8, v, 0);
        c_.exec->escrita_externa(m, o);
    }

    // ---- registradores
    uint32_t ler_io(uint32_t o) {
        if (o < 0x60) {
            const uint16_t* r = ppu_.e.reg;
            switch (o) {
                case 0x04:
                    return (m_.io[2] & 0xFF38u) | (m_.linha >= 160 && m_.linha < 227) | m_.hblank << 1 |
                           (m_.linha == m_.io[2] >> 8) << 2;
                case 0x06: return m_.linha;
                case 0x08: case 0x0A: return r[o >> 1] & 0xDFFF;
                case 0x48: case 0x4A: return r[o >> 1] & 0x3F3F;
                case 0x50: return r[o >> 1] & 0x3FFF;
                case 0x52: return r[o >> 1] & 0x1F1F;
                case 0x00: case 0x02: case 0x0C: case 0x0E: return r[o >> 1];
            }
            return 0;
        }
        if (o < 0xB0) {
            apu_.andar(std::max(apu_.e.t, agora()), som_);
            return apu_.ler(o - 0x60) | (uint32_t)apu_.ler(o - 0x5F) << 8;
        }
        if (o < 0xE0) return (o - 0xB0) % 12 == 10 ? m_.io[o >> 1] : 0;
        if (o >= 0x100 && o < 0x110) {
            const int k = (int)(o - 0x100) / 4;
            if (o & 2) return m_.timer[k].ctl;
            atualizar_timers();
            return m_.timer[k].valor;
        }
        switch (o) {
            case 0x130: return m_.teclas;
            case 0x200: return m_.ie;
            case 0x202: return m_.iflag;
            case 0x208: return m_.ime;
            case 0x120: case 0x122: case 0x124: case 0x126: return 0xFFFF;  // ninguém no cabo
            case 0x128: case 0x12A: case 0x132: case 0x134: case 0x204: case 0x300: return m_.io[o >> 1];
        }
        return 0;
    }
    void atualizar_timers() {
        const uint64_t t = agora();
        for (int k = 0; k < 4; k++) andar_timer(k, t);
    }

    void esc_io(uint32_t o, uint32_t v, uint32_t masc) {
        const uint32_t i = o >> 1;
        if (o < 0x60) {
            if (o == 6) return;
            if (o != 4) {
                if (!m_.hblank && m_.linha < 160) desenhar_agora();
                ppu_.escrever(o, (uint16_t)((ppu_.e.reg[i] & ~masc) | (v & masc)));
                return;
            }
        } else if (o < 0xB0) {
            apu_.andar(std::max(apu_.e.t, agora()), som_);
            atualizar_se_som(o);
            if (masc & 0xFF) apu_.escrever(o - 0x60, (uint8_t)v);
            if (masc & 0xFF00) apu_.escrever(o - 0x5F, (uint8_t)(v >> 8));
            if (o >= 0x80 && o < 0x86) nova_agenda();
            return;
        }
        const uint16_t novo = (uint16_t)((m_.io[i] & ~masc) | (v & masc));
        if (o >= 0xB0 && o < 0xE0 && (o - 0xB0) % 12 == 10) {
            escrever_ctl_dma((int)(o - 0xB0) / 12, novo);
            return;
        }
        if (o >= 0x100 && o < 0x110) {
            escrever_timer((int)(o - 0x100) / 4, o & 2, v, masc);
            return;
        }
        switch (o) {
            case 0x04: m_.io[i] = novo & 0xFF38; nova_agenda(); return;
            case 0x130: return;
            case 0x132: m_.io[i] = novo; ver_teclas(); return;
            case 0x128:
                m_.io[i] = novo;
                if ((novo & 0x81) == 0x81) m_.t_serial = agora() + tempo_serial(novo), nova_agenda();
                return;
            case 0x200: { const bool a = irq_pedida(); m_.ie = (uint16_t)(((m_.ie & ~masc) | (v & masc)) & 0x3FFF); ver_irq(a); return; }
            case 0x202: m_.iflag &= (uint16_t)~(v & masc); return;
            case 0x204: m_.io[i] = novo & 0x5FFF; m_.esperas_mudaram = 1; parar(); return;
            case 0x208: { const bool a = irq_pedida(); m_.ime = (uint16_t)(((m_.ime & ~masc) | (v & masc)) & 1); ver_irq(a); return; }
            case 0x300:
                if (!c_.ctx.regs[arm::EM_BIOS]) return;
                if (masc & 0xFF) m_.io[i] |= v & 1;
                if (masc & 0xFF00) m_.parado = 1, parar();
                return;
        }
        m_.io[i] = novo;
    }
    static uint32_t tempo_serial(uint16_t c) {
        if (c & 0x2000) {  // vários aparelhos: 20 bits na velocidade escolhida
            static const uint32_t k[4] = {34953, 8738, 5825, 2913};
            return k[c & 3];
        }
        return ((c & 0x1000) ? 2060u : 524u) >> ((c & 2) ? 3 : 0);
    }
    void ver_irq(bool antes) {
        if (!irq_pedida()) return;
        if (!antes) m_.t_irq = agora() + kAtrasoIrq;
        parar();
    }
    void nova_agenda() { parar(); }  // o próximo evento pode ter ficado mais perto
    void atualizar_se_som(uint32_t o) {
        if (o == 0x82 || o == 0x84) atualizar_timers();
    }
    void escrever_timer(int k, bool controle, uint32_t v, uint32_t masc) {
        atualizar_timers();
        Timer& t = m_.timer[k];
        if (!controle) {
            t.recarga = (uint16_t)((t.recarga & ~masc) | (v & masc));
            return;
        }
        const uint16_t antes = t.ctl;
        t.ctl = (uint16_t)(((t.ctl & ~masc) | (v & masc)) & 0xC7);
        if ((t.ctl & 0x80) && !(antes & 0x80)) t.valor = t.recarga, t.t0 = agora() + 3;
        else if ((antes ^ t.ctl) & 7) t.t0 = std::max(t.t0, agora());
        nova_agenda();
    }
    void ver_teclas() {
        const uint16_t k = m_.io[0x132 >> 1], ap = (uint16_t)(~m_.teclas & 0x3FF), alvo = k & 0x3FF;
        const bool sim = (k & 0x4000) && ((k & 0x8000) ? (ap & alvo) == alvo : (ap & alvo) != 0);
        if (sim && !m_.irq_teclas) pedir(IrqTeclas, agora());
        m_.irq_teclas = sim;
    }

    // ---- saves
    uint32_t ler_save(uint32_t e) {
        e &= 0xFFFF;
        switch (tipo_save_) {
            case Sram: return save_[e & 0x7FFF];
            case Flash64: case Flash128:
                if (m_.flash_id && e < 2) return tipo_save_ == Flash64 ? (e ? 0xD4 : 0xBF) : (e ? 0x13 : 0x62);
                return save_[e + m_.flash_banco * 0x10000u];
            default: return 0xFF;
        }
    }
    void esc_save(uint32_t e, uint8_t v) {
        if (tipo_save_ == Sram) {
            save_[e & 0x7FFF] = v;
            return;
        }
        if (tipo_save_ != Flash64 && tipo_save_ != Flash128) return;
        enum { Livre, AA, Comando, Apagar, ApagarAA, Apagar55, Gravar, Banco };
        const uint8_t s = m_.flash;
        m_.flash = Livre;
        const uint32_t b = m_.flash_banco * 0x10000u;
        switch (s) {
            case Gravar: save_[b + e] &= v; return;
            case Banco: if (tipo_save_ == Flash128) m_.flash_banco = v & 1; return;
            case AA: if (e == 0x2AAA && v == 0x55) m_.flash = Comando; return;
            case ApagarAA: if (e == 0x2AAA && v == 0x55) m_.flash = Apagar55; return;
            case Apagar: if (e == 0x5555 && v == 0xAA) m_.flash = ApagarAA; return;
            case Apagar55:
                if (v == 0x10) std::memset(save_, 0xFF, tam_save());
                else if (v == 0x30) std::memset(save_ + b + (e & 0xF000), 0xFF, 0x1000);
                return;
            case Comando:
                if (e != 0x5555) return;
                if (v == 0x90) m_.flash_id = 1;
                else if (v == 0xF0) m_.flash_id = 0;
                else if (v == 0x80) m_.flash = Apagar;
                else if (v == 0xA0) m_.flash = Gravar;
                else if (v == 0xB0) m_.flash = Banco;
                return;
            default:
                if (e == 0x5555 && v == 0xAA) m_.flash = AA;
                else if (v == 0xF0) m_.flash_id = 0;
        }
    }
    bool na_eeprom(uint32_t e) const {
        return tipo_save_ == Eeprom && (e >> 24) == 13 && (tam_rom_ <= 0x1000000 || (e & 0x1FFFFFF) >= 0x1FFFF00);
    }
    // EEPROM serial: "11" + endereço + "0" pede 8 bytes; "10" + endereço + 64 bits + "0" grava.
    void esc_eeprom(uint32_t bit) {
        auto& p = m_.eeprom;
        const uint32_t n = eeprom_bits_ ? eeprom_bits_ : 14;
        p.resta = 0;
        if (p.bits == 0 && !bit) return;
        p.bits++;
        if (p.bits <= 2 + n) {
            p.entra = p.entra << 1 | bit;
            if (p.bits == 2 + n) {
                p.end = (uint32_t)(p.entra & ((1u << n) - 1)) & 0x3FF;
                p.sai = p.entra >> n;  // o pedido: 3 = ler, 2 = gravar
                p.entra = 0;
            }
            return;
        }
        if (p.sai == 3) {
            p.sai = 0;
            for (uint32_t k = 0; k < 8; k++) p.sai = p.sai << 8 | save_[p.end * 8 + k];
            p.resta = 68;
            p.bits = 0;
            p.entra = 0;
            return;
        }
        if (p.bits <= 2 + n + 64) {
            p.entra = p.entra << 1 | bit;
            return;
        }
        if (p.sai == 2)
            for (uint32_t k = 0; k < 8; k++) save_[p.end * 8 + k] = (uint8_t)(p.entra >> (56 - 8 * k));
        p.bits = 0;
        p.entra = 0;
    }
    uint32_t ler_eeprom() {
        auto& p = m_.eeprom;
        if (!p.resta) return 1;  // pronta
        p.resta--;
        return p.resta < 64 ? (uint32_t)(p.sai >> p.resta) & 1 : 0;
    }

    // ---- relógio do cartucho (S-3511 nos pinos de $080000C4)
    void gpio_na_rom() {  // a leitura vem da própria ROM em memória
        if (!(rtc_ || motor_) || rom_.size() < 0xCA) return;
        if (!gpio_original_) std::memcpy(gpio_rom_, rom_.data() + 0xC4, 6), gpio_original_ = true;
        const uint16_t v[3] = {(uint16_t)((m_.gpio_dado & m_.gpio_dir) | (m_.gpio_fora & ~m_.gpio_dir & 15)), m_.gpio_dir, m_.gpio_le};
        for (uint32_t k = 0; k < 6; k++) rom_[0xC4 + k] = m_.gpio_le ? (uint8_t)(v[k / 2] >> (8 * (k & 1))) : gpio_rom_[k];
    }
    void esc_gpio(uint32_t o, uint16_t v) {
        if (o == 0xC4) {
            m_.gpio_dado = v & 15;
            if (rtc_) relogio();
        } else if (o == 0xC6) {
            m_.gpio_dir = v & 15;
            if (rtc_) relogio();
        } else if (o == 0xC8) {
            m_.gpio_le = v & 1;
        }
        gpio_na_rom();
        parar();
    }
    static uint64_t bcd(int v) { return (uint64_t)(v / 10 % 10 << 4 | v % 10); }
    void relogio() {
        auto& r = m_.rtc;
        const uint32_t pinos = m_.gpio_dado & m_.gpio_dir;
        const bool sck = pinos & 1, sio = pinos & 2, cs = pinos & 4;
        const bool subiu = sck && !r.relogio;
        r.relogio = sck;
        if (!cs) {
            r.bits = 0, r.comando = 0, r.entra = 0, r.relogio = 1;
            return;
        }
        if (!subiu) return;
        if (r.bits < 8) {
            r.comando = r.comando << 1 | sio;
            if (++r.bits < 8) return;
            if ((r.comando >> 4) != 6) {  // mandado do bit de baixo para o de cima
                uint32_t x = 0;
                for (int k = 0; k < 8; k++) x |= (r.comando >> k & 1) << (7 - k);
                r.comando = x;
            }
            const std::time_t agora_s = std::time(nullptr);
            const std::tm* t = std::localtime(&agora_s);
            const uint64_t hora = bcd(t->tm_hour) | bcd(t->tm_min) << 8 | bcd(t->tm_sec) << 16;
            switch (r.comando >> 1 & 7) {
                case 0: r.estado = 0; break;
                case 1: r.sai = r.estado | 0x40u; break;  // 24 horas
                case 2: r.sai = bcd(t->tm_year % 100) | bcd(t->tm_mon + 1) << 8 | bcd(t->tm_mday) << 16 | bcd(t->tm_wday) << 24 | hora << 32; break;
                case 3: r.sai = hora; break;
                default: r.sai = ~0ull;
            }
            return;
        }
        if (r.comando & 1) {
            m_.gpio_fora = (uint8_t)((r.sai & 1) << 1);
            r.sai >>= 1;
        } else if ((r.comando >> 1 & 7) == 1 && r.bits < 16) {
            r.entra |= (uint64_t)sio << (r.bits - 8);
            if (r.bits == 15) r.estado = (uint8_t)(r.entra & 0x2A);
        }
        r.bits++;
    }

    static constexpr uint32_t kAtrasoIrq = 2;  // do pedido até a CPU enxergar
    static constexpr uint32_t kPreciso = 64;  // ciclos andados um a um antes de uma interrupção

    CpuTraduzida c_;
    arm::Tradutor trad_;
    arm::Interpretador ref_;
    gba::Ppu ppu_;
    gba::Apu apu_;
    Maquina m_{};
    alignas(8) uint8_t bios_[0x4000] = {}, ewram_[0x40000] = {}, iwram_[0x8000] = {}, save_[0x20000] = {};
    std::vector<uint8_t> rom_;
    uint8_t gpio_rom_[6] = {};
    uint32_t base_ = 0, tam_rom_ = 0, eeprom_bits_ = 0;
    uint64_t evento_dma_ = 0;
    TipoSave tipo_save_ = SemSave;
    bool aberto_ = false, rtc_ = false, intro_ = false, gpio_original_ = false, motor_ = false;
    uint32_t inval_antes_ = 0, inval_seg_ = 0, inval_pico_ = 0;  // D-180
    int quadros_inval_ = 0;
    std::string pasta_bios_, texto_bios_, opcao_bios_ = "auto", opcao_save_ = "auto";
};

}  // namespace

std::unique_ptr<Core> criar_nucleo_gba(const std::string& pasta_bios) { return std::make_unique<NucleoGba>(pasta_bios); }

}  // namespace rhemu
