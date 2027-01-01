// RH-Emu — núcleo de Game Boy e Game Boy Color (S4b, D-81): a CPU SM83 pelo tradutor (D-76) e os chips do SameBoy
// (PPU, APU, timer, DMA/HDMA, mapper, relógio, controle; third_party/sameboy, Expat) pela ponte gb/sameboy_ponte.
//
// Como as duas partes andam juntas:
//  * memória: a ROM (com o banco do mapper) e a WRAM (com o banco do Color) vão direto no mapa do executor, em
//    páginas de 256 bytes; VRAM, OAM, SRAM e E/S passam pelo SameBoy; a HRAM é lida e escrita na hora;
//  * tempo: Contexto::ciclos conta T-states da CPU; os chips (chips_) ficam para trás e alcançam a CPU no ciclo
//    exato de cada acesso e no fim de cada fatia. As escritas em registradores usam os conflitos do SameBoy
//    (cycle_write), então os efeitos de tela no meio da linha saem no mesmo ponto;
//  * HALT, STOP (troca de velocidade), HDMA, o bug do HALT e a entrada das interrupções são passos da CPU do
//    próprio SameBoy, com os registradores indo e voltando.
//
// Opções (além das comuns de cpu_traduzida.hpp): modelo = auto | gb | gbc; cores = corrigidas | puras (Color);
// paleta = cinza | dmg | pocket | light (Game Boy). cpu = chips roda tudo pela CPU do SameBoy (testes).
#include <cstring>

#include "cpu_traduzida.hpp"
#include "gb/sameboy_ponte.h"
#include "rhemu/remendos.hpp"
#include "rhemu/util.hpp"
#include "sm83/interpretador.hpp"
#include "sm83/tradutor.hpp"

#if defined(_MSC_VER)
#define RH_SEM_INLINE __declspec(noinline)
#else
#define RH_SEM_INLINE __attribute__((noinline))
#endif

namespace rhemu {

namespace {

namespace s = rhemu::sm83;

class NucleoGb final : public NucleoTraduzido {
public:
    explicit NucleoGb(std::string id) : id_(std::move(id)), tela_(Largura * Altura) {
        trad_.max_instrucoes = 16;  // as interrupções entram entre blocos: blocos curtos, atraso curto
        c_.mapa.preparar(16, 8);
        c_.mapa.chip = this;
        c_.mapa.chip_ler = [](void* p, uint32_t e) -> uint32_t { return static_cast<NucleoGb*>(p)->chip_ler(e); };
        c_.mapa.chip_esc = [](void* p, uint32_t e, uint32_t v) { static_cast<NucleoGb*>(p)->chip_esc(e, (uint8_t)v); };
    }
    ~NucleoGb() override { descarregar_jogo(); }

    InfoNucleo info() const override { return {id_, "RH-Emu S4b (SM83 traduzido) + SameBoy ea667ad", "gb|gbc|cgb"}; }

    bool carregar_jogo(const std::string& caminho, std::string& erro) override {
        std::vector<uint8_t> rom;
        if (!remendos::ler_rom(caminho, rom, erro)) return false;
        if (rom.size() < 0x8000 || rom.size() > 0x2000000) {
            erro = "o arquivo não parece um jogo de Game Boy (" + std::to_string(rom.size()) + " bytes)";
            return false;
        }
        descarregar_jogo();
        cor_ = modelo_ == "gbc" || (modelo_ != "gb" && (rom[0x143] & 0x80));
        RhGbAvisos av{};
        av.usuario = this;
        av.amostra = [](void* u, int16_t e, int16_t d) {
            auto& v = static_cast<NucleoGb*>(u)->som_;
            v.push_back(e);
            v.push_back(d);
        };
        av.quadro = [](void* u) { static_cast<NucleoGb*>(u)->quadro_ = true; };
        av.escrita_ram = [](void* u, uint32_t off) {
            auto* n = static_cast<NucleoGb*>(u);
            if (n->c_.exec && n->passo_) n->c_.exec->escrita_externa(n->wram_, off);
        };
        g_ = rh_gb_criar(cor_, &av);
        if (g_) rh_gb_bancos(g_, &banco_rom0_, &banco_rom1_, &banco_wram_);
        rh_gb_tela(g_, tela_.data());
        cores();
        rh_gb_carregar_rom(g_, rom.data(), rom.size());
        bancos_ = rom.size() / 0x4000;
        c_.abrir_cache(op_, jit::pasta_do_jogo("gb", "", rom.data(), rom.size()), trad_);
        ligar_console();
        configurar();
        if (c_.exec) c_.exec->precarregar();
        save_.assign(rh_gb_save_tamanho(g_), 0);
        if (!save_.empty()) rh_gb_save_ler(g_, save_.data(), save_.size());
        importar_ = false;
        return true;
    }
    void descarregar_jogo() override {
        c_.fechar();
        rh_gb_destruir(g_);
        g_ = nullptr;
    }

    InfoAV av() const override {
        InfoAV a;
        a.fps = 4194304.0 / 70224.0;
        a.taxa_audio = 48000.0;
        a.largura = a.largura_max = Largura;
        a.altura = a.altura_max = Altura;
        a.proporcao = 10.0f / 9.0f;
        return a;
    }

    void definir_entrada(const Entrada& e) override {
        if (!g_) return;
        const uint32_t b = sem_opostas(e.jogador[0].botoes);
        auto t = [&](Botao x) { return b >> x & 1u; };
        rh_gb_teclas(g_, t(BotaoDireita) | t(BotaoEsquerda) << 1 | t(BotaoCima) << 2 | t(BotaoBaixo) << 3 |
                             (t(BotaoA) | t(BotaoX)) << 4 | (t(BotaoB) | t(BotaoY)) << 5 | t(BotaoSelect) << 6 |
                             t(BotaoStart) << 7);
    }

    void rodar_quadro(Saida& sd) override {
        if (!g_) return;
        importar_save();
        {
            Medidor::Trecho t(medidor_, parte_cpu_);
            quadro_ = false;
            rh_gb_sem_imagem(g_, op_.ot.pulo.proximo());
            const uint32_t ini = c_.ctx.ciclos;
            while (!quadro_ && !c_.exec->diferenca() && c_.ctx.ciclos - ini < 4 * 70224 * 2) fatia();
        }
        entregar(sd, op_.ot.pulo.pula() ? nullptr : tela_.data(), Largura, Altura, Largura * 4);
        entregar_som(sd);
    }

    void reiniciar() override {
        if (!g_) return;
        ligar_console();
        c_.exec->esquecer_tudo();
    }

    bool salvar_estado(std::vector<uint8_t>& d) override {
        if (!g_) return false;
        const RhGbRegs r = regs();
        d.resize(rh_gb_estado_tamanho(g_));
        rh_gb_estado_salvar(g_, &r, d.data());
        return true;
    }
    bool carregar_estado(std::span<const uint8_t> d) override {
        if (!g_) return false;
        importar_ = false;
        RhGbRegs r{};
        if (!rh_gb_estado_carregar(g_, &r, d.data(), d.size())) return false;
        por_regs(r);
        chips_ = c_.ctx.ciclos;
        mapear(true);
        c_.exec->esquecer_tudo();
        return true;
    }

    // A SRAM e o relógio do cartucho, no formato .srm/.sav comum. O app lê o arquivo para dentro deste buffer logo
    // depois de abrir o jogo; o SameBoy recebe no primeiro quadro.
    // Prompt 4 (D-506): Game Genie. Primeiro o banco ligado agora; depois o mesmo lugar nos outros bancos de 16 KB.
    std::span<uint8_t> memoria_rom() override {
        uint32_t n = 0;
        uint8_t* p = g_ ? rh_gb_rom(g_, &n) : nullptr;
        return p ? std::span<uint8_t>(p, n) : std::span<uint8_t>();
    }
    std::vector<uint32_t> rom_do_endereco(uint32_t a) override {
        uint32_t n = 0;
        if (!g_ || a >= 0x8000 || !rh_gb_rom(g_, &n) || !n) return {};
        const uint32_t agora = rh_gb_rom_onde(g_, a >= 0x4000) + (a & 0x3FFF);
        std::vector<uint32_t> v{agora};
        if (a >= 0x4000)
            for (uint32_t p = 0x4000 + (a & 0x3FFF); p < n; p += 0x4000)
                if (p != agora) v.push_back(p);
        return v;
    }

    std::vector<TrechoMemoria> memoria_conquistas() override {
        if (!g_) return {};
        std::vector<TrechoMemoria> v;
        v.push_back({0, 0x8000, nullptr, 0, [this](uint32_t o) { return rh_gb_rom_banco(g_, o >> 14)[o & 0x3FFF]; }});
        const auto por = [&](uint32_t e, RhGbMemoria m, uint32_t de, uint32_t max) {
            uint32_t n = 0;
            const uint8_t* p = rh_gb_memoria(g_, m, &n);
            if (p && n > de) v.push_back({e, std::min(n - de, max), p + de});
        };
        por(0x8000, RH_GB_VRAM, 0, 0x2000);
        por(0xA000, RH_GB_CARTUCHO, 0, 0x2000);
        por(0xC000, RH_GB_WRAM, 0, 0x2000);      // o site quer o banco 1 em $D000, mesmo com outro ligado
        por(0xE000, RH_GB_WRAM, 0, 0x1E00);
        por(0xFE00, RH_GB_OAM, 0, 0xA0);
        por(0xFF00, RH_GB_IO, 0, 0x80);
        por(0xFF80, RH_GB_HRAM, 0, 0x7F);
        por(0xFFFF, RH_GB_IE, 0, 1);
        por(0x10000, RH_GB_WRAM, 0x2000, 0x6000);
        por(0x16000, RH_GB_CARTUCHO, 0x2000, 0x1E000);
        return v;
    }
    std::span<uint8_t> memoria_save() override {
        if (!g_ || save_.empty()) return {};
        if (!importar_ && rodou_) rh_gb_save_ler(g_, save_.data(), save_.size());
        if (!rodou_) importar_ = true;
        return {save_.data(), save_.size()};
    }

    void definir_opcao(const std::string& k, const std::string& v) override {
        bool refazer = false;
        if (op_.definir(k, v, refazer)) {
            if (refazer && g_) configurar();
        } else if (k == "modelo") {
            modelo_ = v;
        } else if (k == "cores") {
            corrigir_ = v != "puras";
            cores();
        } else if (k == "paleta") {
            paleta_ = v == "dmg" ? 1 : v == "pocket" ? 2 : v == "light" ? 3 : 0;
            cores();
        }
    }

    // S7 (D-114): o banco 0 fica no mapa; cada outro banco da ROM é uma variante da janela $4000-$7FFF. A troca é uma escrita
    // em $2000-$3FFF (todos os mapeadores comuns).
    void partes_de_codigo(std::vector<jit::ParteCodigo>& v) override {
        if (!g_ || c_.arquivo.empty()) return;
        jit::ParteCodigo p = c_.parte("SM83", trad_);
        const uint8_t* base = rh_gb_rom_banco(g_, 0);
        const uint8_t* agora = rh_gb_rom_banco(g_, 1);
        p.opcoes.banco_ini = 0x2000, p.opcoes.banco_fim = 0x4000;
        p.opcoes.longe = agora == base + 0x4000;
        for (size_t b = 1; b < bancos_; b++) {
            uint8_t* q = const_cast<uint8_t*>(base) + b * 0x4000;
            if (q == agora) continue;
            std::vector<jit::TrocaPagina> t;
            for (uint32_t o = 0; o < 0x4000; o += 0x100) t.push_back({(0x4000 + o) >> 8, q + o});
            p.opcoes.variantes.push_back(std::move(t));
        }
        p.entradas = {c_.ctx.pc, 0x100, 0x40, 0x48, 0x50, 0x58, 0x60};
        v.push_back(std::move(p));
    }

    std::string status() const override { return g_ ? c_.status() : std::string(); }
    std::string parada() const override {
        return g_ && c_.exec && c_.exec->diferenca() ? c_.exec->relatorio() : std::string();
    }

private:
    static constexpr unsigned Largura = 160, Altura = 144;
    static constexpr uint32_t kFatia = 48;  // T-states por fatia do executor (~1/10 de linha)

    void cores() {
        if (g_) rh_gb_cores(g_, corrigir_, paleta_);
    }
    void configurar() { c_.criar(op_, trad_, ref_); }

    void ligar_console() {
        RhGbRegs r{};
        rh_gb_ligar(g_, &r);
        for (int k = 0; k < s::kRegsVisiveis; k++) c_.ctx.regs[k] = 0;
        por_regs(r);
        chips_ = c_.ctx.ciclos;
        wram_ = rh_gb_wram(g_, &wram_n_);
        som_.clear();
        rodou_ = false;
        mapear(true);
    }

    void importar_save() {
        if (importar_) {
            rh_gb_save_gravar(g_, save_.data(), save_.size());
            importar_ = false;
        }
        rodou_ = true;
    }

    // ---- registradores entre a CPU traduzida e o SameBoy
    RhGbRegs regs() const {
        const uint32_t* r = c_.ctx.regs;
        RhGbRegs x{};
        x.af = r[s::A] << 8 | r[s::F];
        x.bc = r[s::B] << 8 | r[s::C];
        x.de = r[s::D] << 8 | r[s::E];
        x.hl = r[s::H] << 8 | r[s::L];
        x.sp = r[s::SP];
        x.pc = c_.ctx.pc & 0xFFFF;
        x.ime = r[s::IME] != 0;
        x.ei = r[s::EI] != 0;
        return x;
    }
    void por_regs(const RhGbRegs& x) {
        uint32_t* r = c_.ctx.regs;
        r[s::A] = x.af >> 8 & 0xFF, r[s::F] = x.af & 0xF0;
        r[s::B] = x.bc >> 8 & 0xFF, r[s::C] = x.bc & 0xFF;
        r[s::D] = x.de >> 8 & 0xFF, r[s::E] = x.de & 0xFF;
        r[s::H] = x.hl >> 8 & 0xFF, r[s::L] = x.hl & 0xFF;
        r[s::SP] = x.sp & 0xFFFF;
        r[s::IME] = x.ime, r[s::EI] = x.ei;
        r[s::HALT] = r[s::PARADO] = 0;
        c_.ctx.pc = x.pc & 0xFFFF;
    }

    // ---- memória
    // Prompt 9B (D-176): só refaz o mapa quando o banco da ROM ou da WRAM mudou de verdade; o passo a passo do
    // SameBoy (halt, HDMA...) chama isto a cada instrução e cada escrita em 0x0000-0x7FFF também.
    inline void mapear(bool forcar = false) {
        const uint64_t chave = (uint64_t)*banco_rom0_ | (uint64_t)*banco_rom1_ << 16 | (uint64_t)*banco_wram_ << 32;
        if (!forcar && chave == chave_mapa_) return;
        chave_mapa_ = chave;
        religar(forcar);
    }
    RH_SEM_INLINE void religar(bool forcar) {
        auto* r0 = const_cast<uint8_t*>(rh_gb_rom_banco(g_, 0));
        auto* r1 = const_cast<uint8_t*>(rh_gb_rom_banco(g_, 1));
        uint8_t* alta = wram_ + 0x1000 * (cor_ ? rh_gb_wram_banco(g_) : 1);
        // Só a faixa que mudou (o µCity troca o banco da ROM umas 100 vezes por quadro).
        if (forcar || r0 != mapa_r0_) c_.ligar(0x0000, 0x4000, r0, nullptr);
        if (forcar || r1 != mapa_r1_) c_.ligar(0x4000, 0x4000, r1, nullptr);
        if (forcar) {
            c_.ligar(0xC000, 0x1000, wram_, wram_);
            c_.ligar(0xE000, 0x1000, wram_, wram_);
        }
        if (forcar || alta != mapa_alta_) {
            c_.ligar(0xD000, 0x1000, alta, alta);
            c_.ligar(0xF000, 0x0E00, alta, alta);
        }
        mapa_r0_ = r0, mapa_r1_ = r1, mapa_alta_ = alta;
    }

    void sincronizar(uint32_t t) {
        const int32_t falta = (int32_t)(t - chips_);
        if (falta > 0) {
            rh_gb_andar(g_, (uint32_t)falta);
            chips_ = t;
        }
    }
    void ver_eventos() {
        const uint32_t* r = c_.ctx.regs;
        if (!c_.exec || !(quadro_ || rh_gb_especial(g_) || ((r[s::IME] || r[s::EI]) && rh_gb_irq(g_)))) return;
        c_.exec->sair();
        c_.ctx.regs[jit::kRegCodigoEscrito] = 1;  // depois de uma escrita, sai já no fim da instrução (D-75)
    }

    uint32_t chip_ler(uint32_t e) {
        if (e >= 0xFF80 && e < 0xFFFF) return rh_gb_hram(g_)[e - 0xFF80];
        sincronizar(c_.ctx.ciclos);
        const uint8_t v = rh_gb_ler(g_, (uint16_t)e);
        ver_eventos();
        return v;
    }
    void chip_esc(uint32_t e, uint8_t v) {
        if (e >= 0xFF80 && e < 0xFFFF) {
            rh_gb_hram(g_)[e - 0xFF80] = v;
            return;
        }
        const uint32_t t = c_.ctx.ciclos;
        if ((int32_t)(t - chips_) > 8) sincronizar(t - 4);
        int32_t pend = (int32_t)(t - chips_);
        if (pend < 2) pend = 2;
        chips_ = t + 4 - rh_gb_escrever(g_, (uint16_t)e, v, (uint32_t)pend);
        if (e < 0x8000 || e == 0xFF70) mapear();
        ver_eventos();
    }

    // ---- CPU
    void passo_sameboy() {
        sincronizar(c_.ctx.ciclos);
        RhGbRegs r = regs();
        passo_ = true;
        c_.ctx.ciclos += rh_gb_passo(g_, &r);
        passo_ = false;
        por_regs(r);
        chips_ = c_.ctx.ciclos;
        mapear();
    }

    void fatia() {
        jit::Contexto& c = c_.ctx;
        if (op_.dos_chips || rh_gb_especial(g_) || ((c.regs[s::IME] || c.regs[s::EI]) && rh_gb_irq(g_))) {
            passo_sameboy();
            return;
        }
        c_.exec->rodar(c.ciclos + kFatia);
        sincronizar(c.ciclos);
        if (c.regs[s::HALT] || c.regs[s::PARADO]) {
            const uint32_t halt = c.regs[s::HALT], parado = c.regs[s::PARADO];
            c.regs[s::HALT] = c.regs[s::PARADO] = 0;
            if (parado == 2) {
                rh_gb_travar(g_);
                return;
            }
            RhGbRegs r = regs();
            c.ciclos += halt ? rh_gb_halt(g_, &r) : rh_gb_stop(g_, &r);
            por_regs(r);
            chips_ = c.ciclos;
        }
    }

    std::string id_;
    RhGb* g_ = nullptr;
    CpuTraduzida c_;
    size_t bancos_ = 0;  // de 16 KB, na ROM
    s::Tradutor trad_;
    s::Interpretador ref_;
    std::vector<uint32_t> tela_;
    std::vector<uint8_t> save_;
    uint8_t* wram_ = nullptr;
    uint32_t wram_n_ = 0;
    uint64_t chave_mapa_ = ~0ull;  // bancos do último mapa ligado
    const uint16_t *banco_rom0_ = nullptr, *banco_rom1_ = nullptr;  // dentro do SameBoy (rh_gb_bancos)
    const uint8_t* banco_wram_ = nullptr;
    const uint8_t *mapa_r0_ = nullptr, *mapa_r1_ = nullptr, *mapa_alta_ = nullptr;
    uint32_t chips_ = 0;  // até que ciclo da CPU os chips já andaram
    bool cor_ = false, quadro_ = false, passo_ = false, importar_ = false, rodou_ = false;
    std::string modelo_ = "auto";
    bool corrigir_ = true;
    int paleta_ = 0;
};

}  // namespace

std::unique_ptr<Core> criar_nucleo_gb(const std::string& id) { return std::make_unique<NucleoGb>(id); }

}  // namespace rhemu
