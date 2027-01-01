// RH-Emu — núcleo do Nintendo 64 (Prompt 5 da v0.3, D-123): o VR4300 pelo tradutor (D-93), o RSP, o cartucho e o PIF
// derivados do ares (n64/), o RDP na camada de vídeo (n64/rdp.*), e aqui o barramento, os DMA, o som, a tela e o tempo.
//
// O tempo é em ciclos da CPU (93,75 MHz); cada instrução vale 2, como nos outros emuladores, e o Count anda 1. A CPU
// anda até o próximo evento; com o RSP ligado as fatias são curtas e ele anda logo depois, 2/3 dos ciclos dela.
// Não usa nenhuma ROM do console: o PIF e o CIC são em HLE e o IPL3 é o do próprio cartucho.
//
// Opções (além das comuns de cpu_traduzida.hpp): video3d = auto | placa | processador; video_thread = 1 | 0 (D-423);
// video_desenho = 0 (só para medir: nada é pintado); texto = 0 | 1 (saída do IS-Viewer no
// status, para testes).
#include <algorithm>
#include <cmath>
#include <cstring>

#include "cpu_traduzida.hpp"
#include "mips/vr4300_cpu.hpp"
#include "n64/cartucho.hpp"
#include "n64/rdp.hpp"
#include "n64/rdp_fila.hpp"
#include "n64/rsp.hpp"
#include "rhemu/remendos.hpp"
#include "rhemu/util.hpp"

namespace rhemu {
namespace {
using namespace n64;
namespace vr = vr4300;

constexpr uint64_t kNunca = ~0ull;
constexpr uint32_t kFator = 2;               // ciclos por instrução (a velocidade normal; D-477) e por passo do Count
constexpr double kHz = 93750000.0;
enum Irq : uint32_t { IrqSp = 1, IrqSi = 2, IrqAi = 4, IrqVi = 8, IrqPi = 16, IrqDp = 32 };
enum Evento : int { EvViLinha, EvQuadro, EvCampo, EvAi, EvPi, EvSiLer, EvSiEsc, EvDp, EvComparar, EvEeprom, kEventos };
constexpr unsigned kLargMax = 640, kAltMax = 576;

uint32_t p32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
void g32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v; }

class NucleoN64 final : public NucleoTraduzido {
public:
    NucleoN64() : rsp_(ram_, kRam) {
        jit::Mapa& m = c_.mapa;
        m.preparar(32, 12);
        m.grande_endian = true;
        m.chip = this;
        m.chip_ler = [](void* p, uint32_t e) -> uint32_t { return eu(p)->ler(e & ~3u) >> (24 - 8 * (e & 3)) & 255; };
        m.chip_esc = [](void* p, uint32_t e, uint32_t v) { eu(p)->esc(e, v & 255, 8); };
        m.chip_ler_larg = [](void* p, uint32_t e, uint32_t l) -> uint32_t { return l == 32 ? eu(p)->ler(e) : eu(p)->ler(e & ~3u) >> (e & 2 ? 0 : 16) & 0xFFFF; };
        m.chip_esc_larg = [](void* p, uint32_t e, uint32_t v, uint32_t l) { eu(p)->esc(e, v, l); };
        for (uint32_t s : {0x80000000u, 0xA0000000u}) {
            m.ligar(s, kRam, ram_, true, true);
            for (uint32_t o = 0; o < 0x40000; o += 0x2000) {
                m.ligar(s + 0x04000000 + o, 0x1000, rsp_.e.dmem, true, true);
                m.ligar(s + 0x04001000 + o, 0x1000, rsp_.e.imem, true, false);
            }
        }
        // Leituras sem efeito, paradas até o próximo evento (D-246), pelos dois espelhos sem TLB. SP, DP e MI_INTR só com o RSP
        // parado (ele anda junto com a CPU), e VI_CURRENT até a próxima linha. Fora: AI_LEN e o semáforo do SP.
        m.espera = true;
        const uint32_t kEsp = 0xDFFFFFFF;
        m.fixas = {{0x84040000, 0x8404001C, kEsp, true}, {0x84080000, 0x84080004, kEsp, true}, {0x84100000, 0x84100020, kEsp, true},
                   {0x84300000, 0x84300008, kEsp}, {0x84300008, 0x8430000C, kEsp, true}, {0x8430000C, 0x84300010, kEsp},
                   {0x84400000, 0x84400010, kEsp}, {0x84400010, 0x84400014, kEsp, true}, {0x84400014, 0x84400040, kEsp},
                   {0x8450000C, 0x84500010, kEsp}, {0x84600000, 0x84600034, kEsp}, {0x84800000, 0x84800020, kEsp}};
        m.vale = [](void* p, uint32_t e) -> uint32_t { return (e & 0x1FF00000) == 0x04400000 ? eu(p)->linha_vale() : eu(p)->rsp_.ocupado() ? 0 : jit::kValeAteOFim; };
        ganchos_.dono = this;
        ganchos_.conta_meios = fator_;
        ganchos_.tlb = [](void* p, jit::Contexto& c, uint32_t f) { eu(p)->tlb(c, f); };
        ganchos_.falta = [](void* p, jit::Contexto& c, uint32_t e, uint32_t pc, bool w, bool slot, uint32_t& v) { return eu(p)->faltou(c, e, pc, w, slot, v); };
        ganchos_.mudou = [](void* p, uint32_t r) { eu(p)->cop0_mudou(r); };
        c_.ctx.usuario = &ganchos_;
        pif_.saves = &saves_;
        flash_.mem = saves_.flash;
        rsp_.lig.dono = this;
        rsp_.lig.rdp_ler = [](void* p, uint32_t r) -> uint32_t { return eu(p)->rdp_.ler(r); };
        rsp_.lig.rdp_esc = [](void* p, uint32_t r, uint32_t v) { eu(p)->rdp_.escrever(r, v); };
        rsp_.lig.irq = [](void* p, bool l) { eu(p)->irq(IrqSp, l); };
        rsp_.lig.escreveu = [](void* p, uint32_t i, uint32_t n) { eu(p)->vai_mudar(i, n); };
        rsp_.lig.vai_ler = [](void* p, uint32_t i, uint32_t n) { eu(p)->video(i, n, false); };
        rsp_.lig.gravar = [](void* p, uint8_t* b, uint32_t o, const void* d, uint32_t n) {
            jit::Executor& x = *eu(p)->c_.exec;
            if (!x.comparando()) return false;
            x.escrever_fora(b, o, d, n);
            return true;
        };
        rdp_.lig.dono = this;
        rdp_.lig.dmem = rsp_.e.dmem;
        rdp_.lig.pronto = [](void* p, uint32_t n) { eu(p)->marcar(EvDp, eu(p)->agora() + n * 3 / 2); };
        rdp_.lig.pintar = [](void* p, const AlvoRdp& a) { return eu(p)->pintar(a); };
        rdp_.memoria({ram_, oculto_});
        desenho_.lig.dono = this;
        desenho_.lig.trancar = [](void* p) { eu(p)->trancar_video(); };
        std::memset(&saves_, 0xFF, sizeof saves_);
        for (auto& k : saves_.pak) Pif::formatar_pak(k);
    }
    ~NucleoN64() override { descarregar_jogo(); }

    InfoNucleo info() const override { return {"n64", "RH-Emu (VR4300 traduzido) + RSP derivado do ares", "z64|n64|v64"}; }

    bool carregar_jogo(const std::string& caminho, std::string& erro) override {
        descarregar_jogo();
        std::vector<uint8_t> r;
        if (!remendos::ler_rom(caminho, r, erro)) return false;
        if (r.size() > (64u << 20) || !preparar_rom(r, pif_.info)) {
            erro = "o arquivo não é uma ROM de Nintendo 64 (.z64, .n64 ou .v64)";
            return false;
        }
        // Páginas inteiras, alinhadas: a ROM entra direto no mapa.
        tam_rom_ = (uint32_t)r.size();
        guarda_.assign(((r.size() + 4095) & ~size_t(4095)) + 4096, 0);
        rom_ = guarda_.data() + (4096 - ((uintptr_t)guarda_.data() & 4095));
        std::memcpy(rom_, r.data(), r.size());
        for (uint32_t s : {0x90000000u, 0xB0000000u}) c_.mapa.ligar(s, (tam_rom_ + 4095) & ~4095u, rom_, true, false);
        pasta_ = jit::pasta_do_jogo("n64", pif_.info.id, rom_, std::min<size_t>(tam_rom_, 1u << 20));
        c_.abrir_cache(op_, pasta_, trad_);
        aberto_ = true;
        escolher_video();
        ligar_console();
        configurar();
        c_.exec->precarregar();
        return true;
    }
    void descarregar_jogo() override {
        c_.fechar(), rsp_.fechar();
        if (rom_) for (uint32_t s : {0x90000000u, 0xB0000000u}) for (uint32_t o = 0; o < tam_rom_; o += 4096) c_.mapa.ler[(s + o) >> 12] = nullptr;
        rom_ = nullptr, guarda_.clear();
        desenho_.pintor(nullptr), desenho_.ligar(false, false), desenho_.sem_travas(), rdp_.desenhista(nullptr);
        aberto_ = false;
    }

    InfoAV av() const override {
        InfoAV a;
        a.fps = pif_.info.pal ? 50.0 : 59.94;
        a.largura = 320, a.altura = 240, a.largura_max = kLargMax, a.altura_max = kAltMax;
        a.proporcao = 4.0f / 3.0f;
        return a;
    }

    unsigned portas() const override { return 2; }   // Prompt 4 (D-500)
    void vibracao(unsigned j, float& forte, float& fraco) override {   // Prompt 4 (D-504): o Rumble Pak só tem um motor
        forte = fraco = aberto_ && j < kMaxPortas && pif_.rumble && pif_.motor[j] ? 1.0f : 0.0f;
    }
    // A e B como no controle; Z nos dois gatilhos; os botões C no analógico da direita, em X (C↑) e em Y (C←).
    void definir_entrada(const Entrada& en) override {
        for (int j = 0; j < (int)kMaxPortas; j++) {
            const EntradaJogador& p = en.jogador[j];
            const uint32_t b = sem_opostas(p.botoes);
            const auto t = [&](Botao q) { return b >> q & 1; };
            const int cx = p.analogico[1][0], cy = p.analogico[1][1];
            ControleN64& c = pif_.controle[j];
            if (b || std::abs(p.analogico[0][0]) > 8000 || std::abs(p.analogico[0][1]) > 8000) usado_[j] = true;
            c.ligado = !j || usado_[j];
            c.botoes = (uint16_t)(t(BotaoA) << 15 | t(BotaoB) << 14 | (t(BotaoL2) | t(BotaoR2)) << 13 | t(BotaoStart) << 12 | t(BotaoCima) << 11 | t(BotaoBaixo) << 10 |
                                  t(BotaoEsquerda) << 9 | t(BotaoDireita) << 8 | t(BotaoL) << 5 | t(BotaoR) << 4 | (t(BotaoX) | (cy < -16000)) << 3 | (uint32_t)(cy > 16000) << 2 |
                                  (t(BotaoY) | (cx < -16000)) << 1 | (uint32_t)(cx > 16000));
            // Zona morta no centro, alcance de 80 como o controle novo, preso num círculo.
            double x = p.analogico[0][0] / 32767.0, y = -p.analogico[0][1] / 32767.0;
            const double r = std::hypot(x, y);
            const double k = r < 0.08 ? 0 : std::min((r - 0.08) / 0.87, 1.0) * 82 / r;
            c.x = (int8_t)std::lrint(x * k), c.y = (int8_t)std::lrint(y * k);
        }
    }

    void rodar_quadro(Saida& sd) override {
        if (!aberto_) return;
        {
            Medidor::Trecho t(medidor_, parte_cpu_);
            acertar_base();
            if (op_.ot.cpu.valer()) mudar_velocidade();
            quadro_pronto_ = false;
            const uint64_t limite = agora() + (uint64_t)(kHz / 25);   // com a VI desligada também sai um quadro
            while (!quadro_pronto_ && agora() < limite && !c_.exec->diferenca() && !rsp_.diferenca()) fatia();
            andar_som(agora());
            c_.contar_quadro();
        }
        {
            Medidor::Trecho t(medidor_, parte_video_);
            if (desenho_.falhou()) quer_placa_ = false, escolher_video();
            pulou_ = !montar_tela();
        }
        entregar(sd, pulou_ ? nullptr : tela_.data(), larg_, alt_, kLargMax * 4);
        entregar_som(sd);
    }

    void reiniciar() override {
        if (!aberto_) return;
        ligar_console();
        c_.exec->esquecer_tudo();
    }

    bool salvar_estado(std::vector<uint8_t>& d) override {
        if (!aberto_) return false;
        desenho_.terminar();
        acertar_base();
        rsp_.guardar_estado();
        const Cabeca c{{'R', 'H', 'N', '6'}, 1, (uint32_t)tamanho_estado()};
        d.clear();
        d.reserve(tamanho_estado());
        por(d, &c, sizeof c);
        partes([&](void* p, size_t n) { por(d, p, n); });
        return true;
    }
    bool carregar_estado(std::span<const uint8_t> d) override {
        if (!aberto_) return false;
        Cabeca c;
        if (d.size() != tamanho_estado()) return false;
        std::memcpy(&c, d.data(), sizeof c);
        if (std::memcmp(c.marca, "RHN6", 4) || c.versao != 1 || c.tamanho != d.size()) return false;
        desenho_.terminar();
        for (int k = 0; k < 32; k++) mapear_tlb(k, false);
        size_t o = sizeof c;
        partes([&](void* p, size_t n) { std::memcpy(p, d.data() + o, n), o += n; });
        asid_ = c_.ctx.regs[vr::C0 + vr::C0EntryHi] & 255;
        for (int k = 0; k < 32; k++) mapear_tlb(k, true);
        base_ = c_.ctx.ciclos;
        c_.ctx.fp_modo = vr::modo_fp(c_.ctx.regs[vr::FCR31]);
        rsp_.estado_mudou();
        rdp_.estado_mudou();
        som_.clear();
        op_.ot.pulo.esquecer();
        c_.exec->esquecer_tudo();
        if (!desenho_.travas().empty()) trancar_video();
        return true;
    }
    std::span<uint8_t> memoria_save() override { return {reinterpret_cast<uint8_t*>(&saves_), aberto_ ? sizeof saves_ : 0}; }
    // O site conta os bytes na ordem dos emuladores de PC: cada palavra de 32 bits ao contrário.
    std::vector<TrechoMemoria> memoria_conquistas() override {
        if (!aberto_) return {};
        return {{0, kRam, ram_, 3}};
    }

    void definir_opcao(const std::string& k, const std::string& v) override {
        const bool sim = v == "1" || v == "sim";
        bool refazer = false;
        if (op_.definir(k, v, refazer)) {
            if (refazer && aberto_) configurar();
            desenho_.sem_espera = op_.ot.leituras;
        } else if (k == "acessorio") {   // Prompt 4 (D-504): controller_pak ou rumble_pak (de fábrica: controller_pak)
            pif_.rumble = v == "rumble_pak";
            if (!pif_.rumble) std::memset(pif_.motor, 0, sizeof pif_.motor);
        } else if (k == "video3d") {
            const bool p = v != "processador";
            if (p != quer_placa_) quer_placa_ = p, aberto_ ? escolher_video() : void();
        } else if (k == "video_thread") {   // D-423: 0 = o RDP pinta na mesma thread da CPU
            video_thread_ = v != "0";
            if (aberto_) ligar_fila();
        } else if (k == "video_desenho") {  // só para medir: 0 = nada é pintado
            desenho_.soltar(v == "0");
        } else if (k == "rsp") {   // auto, tradutor ou interpretador
            const int m = v == "tradutor" ? 2 : v == "interpretador" ? 1 : 0;
            if (m != rsp_modo_) rsp_modo_ = m, aberto_ ? configurar() : void();
        } else if (k == "texto") {
            texto_liga_ = sim;
        }
    }

    // O começo do programa: o IPL3 copia o primeiro megabyte da ROM para o endereço do cabeçalho.
    void partes_de_codigo(std::vector<jit::ParteCodigo>& v) override {
        if (!aberto_ || c_.arquivo.empty()) return;
        const uint32_t e = entrada(), dst = e & (kRam - 1), n = std::min({1u << 20, tam_rom_ - 0x1000, kRam - dst});
        std::memcpy(ram_ + dst, rom_ + 0x1000, n);
        jit::ParteCodigo p = c_.parte("VR4300", trad_);
        p.opcoes.so_rom = false;
        p.opcoes.faixas = {{e, e + n}};
        p.entradas.push_back(e);
        std::vector<uint8_t> le(ram_ + dst, ram_ + dst + n);
        for (size_t k = 0; k + 3 < le.size(); k += 4) std::swap(le[k], le[k + 3]), std::swap(le[k + 1], le[k + 2]);
        jit::achar_funcoes(jit::Cara::Mips, le.data(), n, e, p.entradas);
        // O PC leva o modo da FPU no bit 1: o programa começa com 32 registradores (bit ligado), e as threads da biblioteca da
        // Nintendo rodam com 16 pares. Vão os dois.
        for (size_t k = 0, t = p.entradas.size(); k < t; k++) p.entradas.push_back(p.entradas[k] | 2);
        v.push_back(std::move(p));
    }

    std::string status() const override {
        if (!aberto_) return {};
        if (texto_liga_) return texto_;
        const_cast<RdpNaFila&>(desenho_).terminar();   // a placa pode falhar com um quadro no caminho
        return "Vídeo: " + std::string(desenho_.nome()) + "; " + desenho_.texto() + "\nVR4300: " + c_.status() + "RSP: " + rsp_.status();
    }
    std::string parada() const override { return !aberto_ || !c_.exec ? std::string() : c_.exec->diferenca() ? c_.exec->relatorio() : rsp_.diferenca() ? "RSP\n" + rsp_.cpu()->exec->relatorio() : std::string(); }

    uint8_t* ram() { return desenho_.terminar(), ram_; }
    uint32_t vi(int k) const { return m_.vi[k]; }

private:
    static NucleoN64* eu(void* p) { return static_cast<NucleoN64*>(p); }
    struct Cabeca { char marca[4]; uint32_t versao, tamanho; };
    struct EntradaTlb { uint32_t masc, alto, baixo[2]; };
    struct Maquina {
        uint64_t t;                 // ciclo da CPU em base_
        uint64_t quando[kEventos];
        uint32_t mi_modo, mi_irq, mi_masc;
        uint32_t vi[16], ai_taxa, ai_ctl;
        uint64_t campo;             // começo do campo atual, em 1/256 de ciclo
        uint32_t campos, vi_ultima[2];
        struct { uint32_t end, tam; } ai[2];
        uint32_t ai_n, ai_resto;    // resto: fração do tempo da amostra
        uint64_t ai_prox;           // hora da próxima amostra do console, em 1/256 de ciclo
        uint64_t som_prox;          // hora da próxima amostra de 48 kHz, idem
        int32_t ai_ant[2], ai_atu[2];
        uint32_t pi_ram, pi_cart, pi_ler, pi_esc, pi_estado, pi_dom[8], pi_trinco;
        uint32_t si_ram, si_estado;
        uint32_t ri[8], rdram[16];
        EntradaTlb tlb[32];
        uint32_t rsp_resto;
    };
    static void por(std::vector<uint8_t>& d, const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        d.insert(d.end(), b, b + n);
    }
    template <class F> void partes(F f) {
        f(c_.ctx.regs, 4 * vr::kRegsUsados);
        f(&c_.ctx.pc, 4);
        f(&c_.ctx.ciclos, 4);
        f(&m_, sizeof m_);
        f(&rsp_.e, sizeof rsp_.e);
        f(&rdp_.e, sizeof rdp_.e);
        f(&pif_.e, sizeof pif_.e);
        f(&flash_.e, sizeof flash_.e);
        f(&saves_, sizeof saves_);
        f(isv_, sizeof isv_);
        f(ram_, sizeof ram_);
        f(oculto_, sizeof oculto_);
    }
    size_t tamanho_estado() {
        size_t n = sizeof(Cabeca);
        partes([&](void*, size_t k) { n += k; });
        return n;
    }

    void configurar() {
        c_.criar(op_, trad_, ref_, 48u << 20);
        // RSP: o tradutor gera código no Switch; no PC a IR interpretada perde do interpretador direto (D-416).
        const bool traduz = op_.motor != jit::Motor::Referencia && (rsp_modo_ == 2 || (!rsp_modo_ && (op_.motor == jit::Motor::Gerador || op_.comparar)));
        rsp_.configurar(op_, traduz, pasta_);
        ligar_fila();
    }
    // No modo de comparação os dois processadores repetem as leituras: o RDP pinta na hora.
    void ligar_fila() {
        desenho_.ligar(video_thread_, !op_.comparar && !op_.so_mapa);
        desenho_.sem_travas();
        trancar_video();
    }
    // As páginas que o RDP está pintando saem do caminho direto da CPU (D-403), nos dois espelhos sem TLB e onde a TLB as puser.
    // A lista vazia também conta: a tabela com trancas tem de existir antes de o código traduzido começar.
    void trancar_video() {
        if (!c_.exec || (!desenho_.adia() && desenho_.travas().empty())) return;
        paginas_.clear();
        for (const RdpNaFila::Faixa& t : desenho_.travas()) {
            for (uint32_t s : {0x80000000u, 0xA0000000u}) paginas_.push_back({(s + t.ini) >> 12, (t.fim - t.ini) >> 12});
            for (const EntradaTlb& e : m_.tlb) {
                const uint32_t tam = ((e.masc | 0x1FFF) + 1) >> 1, base = e.alto & ~(e.masc | 0x1FFF);
                for (uint32_t j = 0; j < 2; j++) {
                    const uint32_t f = (e.baixo[j] >> 6 & 0xFFFFF) << 12 & ~(tam - 1), a = std::max(f, t.ini), b = std::min(f + tam, t.fim);
                    if ((e.baixo[j] & 2) && a < b) paginas_.push_back({(base + j * tam + (a - f)) >> 12, (b - a) >> 12});
                }
            }
        }
        c_.exec->trancar(paginas_, [](void* p) { eu(p)->desenho_.tocou(eu(p)->fisico(eu(p)->c_.exec->tranca_tocada())); }, this);
    }
    void escolher_video() {
        desenho_.pintor(nullptr);
        std::unique_ptr<DesenhistaRdp> d;
        if (quer_placa_) d = rdp_gpu({ram_, oculto_});
        desenho_.pintor(d ? std::move(d) : rdp_software({ram_, oculto_}));
        rdp_.desenhista(&desenho_);
        rdp_.estado_mudou();
        trancar_video();
    }
    uint32_t entrada() const { return p32(rom_ + 8) - (pif_.info.cic == 6103 ? 0x100000 : pif_.info.cic == 6106 ? 0x200000 : 0); }

    // O estado em que o IPL1 e o IPL2 deixam o console: o IPL3 (o do cartucho) roda de verdade, na DMEM.
    void ligar_console() {
        desenho_.terminar();
        for (int k = 0; k < 32; k++) mapear_tlb(k, false);
        std::memset(static_cast<void*>(&m_), 0, sizeof m_), asid_ = 0;   // com o enchimento, que vai no estado salvo
        for (EntradaTlb& e : m_.tlb) e.alto = 0x80000000u;   // não casam com nada
        std::fill(m_.quando, m_.quando + kEventos, kNunca);
        std::memset(ram_, 0, sizeof ram_), std::memset(oculto_, 0, sizeof oculto_);
        std::memset(isv_, 0, sizeof isv_);
        texto_.clear(), som_.clear();
        rsp_.reiniciar(), rdp_.reiniciar(), pif_.reiniciar(), flash_.reiniciar();
        std::memcpy(rsp_.e.dmem, rom_, 0x1000);
        m_.ri[0] = 0x0E, m_.ri[1] = 0x40, m_.ri[3] = 0x14, m_.ri[4] = 0x63634;   // memória já acertada: o IPL3 pula essa parte
        g32(ram_ + (pif_.info.cic == 6105 ? 0x3F0 : 0x318), kRam);
        const uint32_t dom = p32(rom_);
        m_.pi_dom[0] = dom & 255, m_.pi_dom[1] = dom >> 8 & 255, m_.pi_dom[2] = dom >> 16 & 15, m_.pi_dom[3] = dom >> 20 & 3;
        m_.vi[6] = pif_.info.pal ? 625 : 525, m_.vi[7] = pif_.info.pal ? 3177 : 3093;
        vr::reiniciar(c_.ctx, 0xA4000040);
        uint32_t* r = c_.ctx.regs;
        r[vr::C0 + 4] = 0x007FFFF0, r[vr::C0 + vr::C0BadVAddr] = r[vr::C0 + vr::C0EPC] = r[vr::C0 + 30] = ~0u, r[vr::C0 + vr::C0Cause] = 0xB000007C;
        r[vr::C0 + vr::C0Status] = 0x241000E0;   // como o console chega ao jogo
        c_.ctx.pc = 0xA4000040 | vr::modo_pc(0x241000E0);
        const auto reg = [&](int k, uint32_t v) { r[k] = v, r[k + vr::ALTO] = (uint32_t)((int32_t)v >> 31); };
        reg(11, 0xA4000040), reg(20, pif_.info.pal ? 0 : 1), reg(22, pif_.info.semente), reg(29, 0xA4001FF0), reg(31, 0xA4001550);
        static const uint32_t ipl2[8] = {0x3C0DBFC0, 0x8DA807FC, 0x25AD07C0, 0x31080080, 0x5500FFFC, 0x3C0DBFC0, 0x8DA80024, 0x3C0BB000};
        for (int k = 0; k < 8; k++) g32(rsp_.e.imem + 4 * k, ipl2[k]);   // o IPL3 do 6105 confere estas palavras
        rsp_.estado_mudou();
        base_ = c_.ctx.ciclos;
        m_.som_prox = m_.ai_prox = 0;
        novo_campo(0);
        comparar_mudou();
    }

    // ---- tempo
    uint64_t agora() const { return m_.t + (uint64_t)(uint32_t)(c_.ctx.ciclos - base_) * fator_; }
    // D-477: quantos ciclos do aparelho cada instrução leva. O Count continua no tempo de verdade.
    void mudar_velocidade() {
        vr::contador(c_.ctx);
        const uint32_t o = op_.ot.cpu.oitavos;
        ganchos_.conta_meios = fator_ = o < 8 ? 1 : o > 12 ? 4 : o > 8 ? 3 : kFator;
        comparar_mudou();
    }
    // D-476 e D-478: esta forma sai? Fora: o que vai para o buffer de um quadro pulado e, com "pular efeitos", o que vai para um
    // alvo bem mais estreito que a tela (telões, reflexos, retratos).
    bool pintar(const AlvoRdp& a) {
        Otimiza& o = op_.ot;
        if (!o.efeitos && !o.pulo.ligado()) return true;
        const uint32_t folga = a.bytes(8 * a.larg), t = o.pulo.achar([&](uint32_t e) { return e - a.cor < folga; });
        if (t != PuloTrocas::kFora) return o.pulo.pinta(t);
        return !(o.efeitos && a.larg * 4 < std::min(m_.vi[2] & 0xFFF, (uint32_t)larg_) * 3);
    }
    void acertar_base() { m_.t = agora(), base_ = c_.ctx.ciclos; }
    void parar() { if (c_.exec) c_.exec->sair(); }
    void marcar(Evento e, uint64_t t) { m_.quando[e] = t, parar(); }
    void fatia() {
        jit::Contexto& c = c_.ctx;
        acertar_base();
        falta_ = 0;
        if (c_.exec->comparando()) std::copy(m_.tlb, m_.tlb + 32, tlb_antes_), asid_antes_ = asid_;
        vr::interromper_se_preciso(c);
        const uint64_t t = m_.t;
        uint64_t prox = *std::min_element(m_.quando, m_.quando + kEventos);
        const bool rsp = rsp_.ocupado();
        if (prox > t) {
            uint64_t max = std::min<uint64_t>(prox - t, rsp ? 1600 : 60000);
            if (!rsp && laco_vazio()) c.ciclos += (uint32_t)((max + fator_ - 1) / fator_);
            else c_.exec->rodar(c.ciclos + (uint32_t)std::max<uint64_t>(max / fator_, 1) - 1);
            if (falta_) faltou_pagina();
        }
        const uint64_t a = agora();
        if (rsp || rsp_.ocupado()) andar_rsp((uint32_t)(a - t));
        for (int k = 0; k < kEventos; k++)
            if (m_.quando[k] <= a) {
                const uint64_t q = m_.quando[k];
                m_.quando[k] = kNunca;
                evento(k, q);
            }
    }
    // `b` ou `j` para si mesmo com um nop: só uma interrupção tira a CPU dali.
    bool laco_vazio() const {
        const jit::Contexto& c = c_.ctx;
        const uint8_t* p = c_.mapa.ler[c.pc >> 12];
        if (!p || (c.pc & 0xFFC) == 0xFFC || c.regs[vr::ATRASO] || (c.regs[vr::C0 + vr::C0Status] & 7) != 1) return false;
        const uint32_t pc = c.pc & ~3u, i = p32(p + (pc & 0xFFC));
        return !p32(p + (pc & 0xFFC) + 4) && (i == 0x1000FFFF || i == (0x08000000 | (pc >> 2 & 0x3FFFFFF)));
    }
    void andar_rsp(uint32_t ciclos) {
        // O tradutor termina o bloco: o que passou da conta fica devendo (resto negativo) e sai da próxima fatia (D-416).
        const int32_t n = (int32_t)(ciclos * 2 + m_.rsp_resto);
        const uint32_t foi = n >= 3 ? rsp_.rodar((uint32_t)n / 3) : 0;
        m_.rsp_resto = (uint32_t)(n - 3 * (int32_t)foi);
    }
    void evento(int k, uint64_t q) {
        switch (k) {
            case EvViLinha: irq(IrqVi, true); break;
            case EvQuadro: quadro_pronto_ = true; break;
            case EvCampo: novo_campo(q); break;
            case EvAi: ai_acabou(q); break;
            case EvPi: m_.pi_estado = (m_.pi_estado & ~3u) | 8, irq(IrqPi, true); break;
            case EvSiLer:
                pif_.vai_ler();
                vai_mudar(m_.si_ram, 64);
                for (uint32_t o = 0; o < 64; o++) ram_[(m_.si_ram + o) & (kRam - 1)] = pif_.e.ram[o];
                if (pif_.e.eeprom_ocupada == 1) pif_.e.eeprom_ocupada = 2, marcar(EvEeprom, agora() + 562500);
                m_.si_estado = 0x1000, irq(IrqSi, true);
                break;
            case EvSiEsc:
                video(m_.si_ram, 64, true);
                for (uint32_t o = 0; o < 64; o++) pif_.e.ram[o] = ram_[(m_.si_ram + o) & (kRam - 1)];
                pif_.escreveu(true);
                m_.si_estado = 0x1000, irq(IrqSi, true);
                break;
            case EvDp:
                desenho_.acabar();
                irq(IrqDp, true);
                break;
            case EvComparar: c_.ctx.regs[vr::C0 + vr::C0Cause] |= 0x8000; m_.quando[EvComparar] = q + (1ull << 32) * kFator; break;
            case EvEeprom: pif_.e.eeprom_ocupada = 0; break;
            default: break;
        }
    }
    void irq(uint32_t qual, bool liga) {
        if (liga) m_.mi_irq |= qual;
        else m_.mi_irq &= ~qual;
        linha_irq();
    }
    void linha_irq() {
        uint32_t& causa = c_.ctx.regs[vr::C0 + vr::C0Cause];
        const uint32_t v = (causa & ~0x400u) | (m_.mi_irq & m_.mi_masc ? 0x400 : 0);
        if (v != causa) causa = v, parar();
    }
    void comparar_mudou() {
        // Sem acertar o Count: no modo de comparação isto roda também na volta do interpretador.
        const auto& r = c_.ctx.regs;
        uint32_t n;
        const uint32_t falta = r[vr::C0 + vr::C0Compare] - (r[vr::C0 + vr::C0Count] + vr::falta_contar(c_.ctx, n));
        marcar(EvComparar, agora() + (falta ? (uint64_t)falta : 1ull << 32) * kFator);
    }
    void cop0_mudou(uint32_t r) {
        if (r == vr::C0Count || r == vr::C0Compare) comparar_mudou();
        else if (r == vr::C0Status || r == vr::C0Cause) parar();
        else if (r == vr::C0EntryHi && !c_.exec->repetindo()) ver_asid();
    }

    // Antes de mexer num pedaço da RDRAM por fora da CPU.
    void video(uint32_t ini, uint32_t n, bool escreve) { desenho_.antes(ini & (kRam - 1), std::min(n, kRam), escreve); }
    void vai_mudar(uint32_t ini, uint32_t n) {
        ini &= kRam - 1;
        video(ini, n, true);
        if (c_.exec) for (uint32_t o = ini & ~4095u; o < std::min(ini + n, kRam); o += 4096) c_.exec->escrita_externa(ram_, o);
    }

    // ---- TLB: as páginas entram no mapa do tradutor. As que não são globais só valem com o ASID do EntryHi (D-385).
    bool vale(const EntradaTlb& e) const { return (e.baixo[0] & 1) || (e.alto & 255) == asid_; }
    // O jogo trocou o ASID (MTC0 ou TLBR): saem as páginas do outro programa e entram as deste.
    void ver_asid() {
        const uint32_t novo = c_.ctx.regs[vr::C0 + vr::C0EntryHi] & 255;
        if (novo == asid_) return;
        bool muda = false;
        for (int k = 0; k < 32; k++) if (!(m_.tlb[k].baixo[0] & 1) && (m_.tlb[k].alto & 255) == asid_) mapear_tlb(k, false), muda = true;
        asid_ = novo;
        for (const EntradaTlb& e : m_.tlb) muda |= !(e.baixo[0] & 1) && (e.alto & 255) == asid_;
        if (muda) for (int k = 0; k < 32; k++) mapear_tlb(k, true);
        if (muda && !desenho_.travas().empty()) trancar_video();
        parar();
    }
    void mapear_tlb(int k, bool liga) {
        const EntradaTlb& e = m_.tlb[k];
        if (liga && !vale(e)) return;
        const uint32_t tam = ((e.masc | 0x1FFF) + 1) >> 1, base = e.alto & ~(e.masc | 0x1FFF);
        for (uint32_t j = 0; j < 2; j++) {
            const uint32_t lo = e.baixo[j], v = base + j * tam, f = (lo >> 6 & 0xFFFFF) << 12;
            if (!(lo & 2) || (v >= 0x80000000u && v < 0xC0000000u)) continue;
            for (uint32_t o = 0; o < tam; o += 4096) {
                uint8_t* p = nullptr;
                const uint32_t a = (f & ~(tam - 1)) + o;
                if (a < kRam) p = ram_ + a;
                else if (a >= 0x10000000 && a - 0x10000000 < tam_rom_ && rom_) p = rom_ + (a - 0x10000000);
                c_.ligar(v + o, 4096, liga ? p : nullptr, liga && (lo & 4) && a < kRam ? p : nullptr);
            }
        }
    }
    uint32_t fisico(uint32_t v, bool* tem = nullptr) const {
        if (tem) *tem = true;
        if (v >= 0x80000000u && v < 0xC0000000u) return v & 0x1FFFFFFF;
        for (const EntradaTlb& e : m_.tlb) {
            const uint32_t tam = ((e.masc | 0x1FFF) + 1) >> 1;
            if ((v & ~(2 * tam - 1)) != (e.alto & ~(e.masc | 0x1FFF)) || !vale(e)) continue;
            const uint32_t lo = e.baixo[v & tam ? 1 : 0];
            if (lo & 2) return (((lo >> 6 & 0xFFFFF) << 12) & ~(tam - 1)) | (v & (tam - 1));
        }
        if (tem) *tem = false;
        return 0x1FFFFFFC;
    }
    // Comparando os dois processadores, a fatia é refeita: aí valem a TLB e o ASID do começo dela (quem muda a TLB acaba a fatia).
    const EntradaTlb* tabela() const { return c_.exec && c_.exec->repetindo() ? tlb_antes_ : m_.tlb; }
    void tlb(jit::Contexto& c, uint32_t f) {
        uint32_t* z = c.regs + vr::C0;
        const bool repete = c_.exec && c_.exec->repetindo();
        if (f == 1) {
            const EntradaTlb& e = tabela()[z[0] & 31];
            z[5] = e.masc, z[10] = e.alto, z[2] = e.baixo[0], z[3] = e.baixo[1];
            if (!repete) ver_asid();
        } else if (f == 2 || f == 6) {
            if (repete) return;
            const uint32_t w = z[6] & 31, k = f == 2 ? z[0] & 31 : 31 - c_.ctx.ciclos % (32 - w);
            mapear_tlb((int)k, false);
            const uint32_t g = z[2] & z[3] & 1, masc = z[5] & 0x01FFE000;
            m_.tlb[k] = {masc, (z[10] & ~(masc | 0x1F00)), {(z[2] & 0x3FFFFFE) | g, (z[3] & 0x3FFFFFE) | g}};
            for (int n = 0; n < 32; n++) mapear_tlb(n, true);   // a que saiu podia cobrir outra
            if (!desenho_.travas().empty()) trancar_video();
            parar();
        } else if (f == 8) {
            z[0] = 0x80000000u;
            for (uint32_t k = 0; k < 32; k++) {
                const EntradaTlb& e = tabela()[k];
                const uint32_t masc = ~(e.masc | 0x1FFF);
                if ((e.alto & masc) == (z[10] & masc) && ((e.baixo[0] & 1) || (e.alto & 255) == (z[10] & 255))) { z[0] = k; break; }
            }
        }
    }
    // Falta (sem a página: vetor próprio), página inválida ou só de leitura.
    bool faltou(jit::Contexto& c, uint32_t v, uint32_t pc, bool escreve, bool no_slot, uint32_t& vetor) {
        if (v >> 30 == 2) return false;
        const EntradaTlb* achou = nullptr;
        uint32_t lo = 0;
        const uint32_t asid = c_.exec->repetindo() ? asid_antes_ : asid_;
        for (int k = 0; k < 32; k++) {
            const EntradaTlb& e = tabela()[k];
            const uint32_t masc = e.masc | 0x1FFF;
            if (((v ^ e.alto) & ~masc) == 0 && ((e.baixo[0] & 1) || (e.alto & 255) == asid)) { achou = &e, lo = e.baixo[v & ((masc + 1) >> 1) ? 1 : 0]; break; }
        }
        if (achou && (lo & 2) && (!escreve || (lo & 4))) return false;
        uint32_t* z = c.regs + vr::C0;
        const bool dentro = z[vr::C0Status] & vr::kStEXL;
        z[vr::C0BadVAddr] = v, z[4] = (z[4] & 0xFF800000) | (v >> 13 << 4), z[vr::C0EntryHi] = (v & ~0x1FFFu) | (z[vr::C0EntryHi] & 255);
        vetor = vr::entrar_excecao(c, achou && (lo & 2) ? 1 : escreve ? 3 : 2, pc, no_slot);
        if (!achou && !dentro) vetor -= z[vr::C0Status] >> (v >> 31 ? 7 : 5) & 1 ? 0x100 : 0x180;   // endereços de 64 bits: outro vetor
        return true;
    }
    void faltou_pagina() {
        jit::Contexto& c = c_.ctx;
        c.regs[vr::ATRASO] = c.regs[vr::ATRASO_ALVO] = 0;
        faltou(c, falta_, falta_, false, falta_no_slot_, c.pc);
    }

    // ---- barramento (registradores e cartucho; a RDRAM e a ROM passam direto)
    uint32_t ler(uint32_t v) {
        bool tem;
        const uint32_t a = fisico(v, &tem);
        if (!tem) {
            if ((c_.ctx.pc & ~3u) == v && !falta_) falta_ = v, falta_no_slot_ = c_.ctx.regs[vr::ATRASO], parar();
            return 0;
        }
        if (a < kRam) return video(a, 4, false), p32(ram_ + a);
        const uint32_t k = a >> 2;
        switch (a >> 20) {
            case 0x03F: return m_.rdram[k & 15];
            case 0x040:
                if (a < 0x04040000) return p32((a & 0x1000 ? rsp_.e.imem : rsp_.e.dmem) + (a & 0xFFC));
                sincronizar();
                if (a >= 0x04080000) return rsp_.pc();
                return rsp_.ler_reg(k & 7);
            case 0x041: sincronizar(); return rdp_.ler(k & 7);
            case 0x043:
                switch (k & 3) {
                    case 0: return m_.mi_modo;
                    case 1: return 0x02020102;
                    case 2: sincronizar(); return m_.mi_irq;
                    default: return m_.mi_masc;
                }
            case 0x044: return (k & 15) == 4 ? linha_vi() : m_.vi[k & 15];
            case 0x045:
                if ((k & 7) == 3) return (m_.ai_n > 1) | 1u << 20 | 1u << 24 | (m_.ai_ctl & 1) << 25 | (uint32_t)(m_.ai_n > 0) << 30 | (uint32_t)(m_.ai_n > 1) << 31;
                return m_.ai_n ? ai_falta() : 0;
            case 0x046:
                switch (k & 15) {
                    case 0: return m_.pi_ram;
                    case 1: return m_.pi_cart;
                    case 2: return m_.pi_ler;
                    case 3: return m_.pi_esc;
                    case 4: return m_.pi_estado;
                    default: return (k & 15) < 13 ? m_.pi_dom[(k & 15) - 5] : m_.pi_trinco;
                }
            case 0x047: return m_.ri[k & 7];
            case 0x048:
                if ((k & 7) == 0) return m_.si_ram;
                return (k & 7) == 6 ? m_.si_estado : 0;
            default: break;
        }
        if (a >= 0x1FC007C0 && a < 0x1FC00800) return p32(pif_.e.ram + (a & 0x3C));
        if (a >= 0x05000000 && a < 0x1FC00000) return (uint32_t)ler_pi(a) << 16 | ler_pi(a + 2);
        return 0;
    }
    void esc(uint32_t v, uint32_t dado, uint32_t larg) {
        bool tem;
        const uint32_t a = fisico(v, &tem);
        if (!tem) return;
        if (a < kRam) {
            video(a, 4, true);
            for (uint32_t k = 0; k < larg / 8; k++) ram_[(a + k) & (kRam - 1)] = (uint8_t)(dado >> (larg - 8 - 8 * k));
            return;
        }
        // Os registradores são de 32 bits: uma escrita menor chega na posição dela, com o resto do registrador da CPU.
        if (larg < 32) dado <<= 32 - larg - 8 * (a & 3);
        const uint32_t k = a >> 2;
        switch (a >> 20) {
            case 0x03F: m_.rdram[k & 15] = dado; return;
            case 0x040:
                if (a < 0x04040000) {
                    sincronizar();
                    g32((a & 0x1000 ? rsp_.e.imem : rsp_.e.dmem) + (a & 0xFFC), dado);
                    if (a & 0x1000) rsp_.escreveu_imem(a & 0xFFC);
                    return;
                }
                sincronizar();
                if (a >= 0x04080000) rsp_.por_pc(dado);
                else rsp_.esc_reg(k & 7, dado), parar();
                return;
            case 0x041: sincronizar(), rdp_.escrever(k & 7, dado); return;
            case 0x043:
                if ((k & 3) == 0) {
                    m_.mi_modo = (m_.mi_modo & ~127u) | (dado & 127);
                    if (dado & 0x80) m_.mi_modo &= ~0x80u;
                    if (dado & 0x100) m_.mi_modo |= 0x80;
                    if (dado & 0x200) m_.mi_modo &= ~0x100u;
                    if (dado & 0x400) m_.mi_modo |= 0x100;
                    if (dado & 0x800) irq(IrqDp, false);
                    if (dado & 0x1000) m_.mi_modo &= ~0x200u;
                    if (dado & 0x2000) m_.mi_modo |= 0x200;
                } else if ((k & 3) == 3) {
                    for (int b = 0; b < 6; b++) {
                        if (dado >> (2 * b) & 1) m_.mi_masc &= ~(1u << b);
                        if (dado >> (2 * b + 1) & 1) m_.mi_masc |= 1u << b;
                    }
                    linha_irq();
                }
                return;
            case 0x044: escrever_vi(k & 15, dado); return;
            case 0x045: escrever_ai(k & 7, dado); return;
            case 0x046: escrever_pi(k & 15, dado); return;
            case 0x047: m_.ri[k & 7] = dado; return;
            case 0x048:
                switch (k & 7) {
                    case 0: m_.si_ram = dado & 0xFFFFF8; break;
                    case 1: m_.si_estado = 0x141, marcar(EvSiLer, agora() + pif_.demora() * 3 / 2); break;
                    case 4: m_.si_estado = 0x411, marcar(EvSiEsc, agora() + 4065 * 3 / 2); break;
                    case 6: m_.si_estado &= ~0x1000u, irq(IrqSi, false); break;
                    default: break;
                }
                return;
            default: break;
        }
        if (a >= 0x1FC007C0 && a < 0x1FC00800) {
            g32(pif_.e.ram + (a & 0x3C), dado);
            pif_.escreveu(false);
            m_.si_estado |= 0x1000, irq(IrqSi, true);
            return;
        }
        if (a >= 0x05000000 && a < 0x1FC00000) {
            m_.pi_trinco = dado;
            escrever_cart(a & ~3u, (uint16_t)(dado >> 16)), escrever_cart((a & ~3u) + 2, (uint16_t)dado);
        }
    }
    // O RSP anda atrás da CPU: antes de uma conversa com ele, ele alcança.
    void sincronizar() {
        if (!rsp_.ocupado()) return;
        const uint64_t a = agora();
        if (a <= m_.t) return;
        const uint32_t n = (uint32_t)(a - m_.t);
        acertar_base();
        andar_rsp(n);
    }

    // ---- PI e cartucho
    uint16_t ler_pi(uint32_t a) const {
        if (a >= 0x08000000 && a < 0x10000000) {
            const uint32_t o = a - 0x08000000;
            if (pif_.info.save == TipoSave::Sram) return (uint16_t)(saves_.sram[o & 0x7FFE] << 8 | saves_.sram[(o & 0x7FFE) + 1]);
            if (pif_.info.save == TipoSave::Flash) return flash_.ler(o);
        }
        if (a >= 0x13FF0000 && a < 0x14000000) return (uint16_t)(isv_[a & 0xFFFE] << 8 | isv_[(a & 0xFFFE) + 1]);
        if (a >= 0x10000000 && a - 0x10000000 + 1 < tam_rom_) return (uint16_t)(rom_[a - 0x10000000] << 8 | rom_[a - 0x10000000 + 1]);
        return (uint16_t)a;
    }
    void escrever_cart(uint32_t a, uint16_t v) {
        if (a >= 0x08000000 && a < 0x10000000) {
            const uint32_t o = a - 0x08000000;
            if (pif_.info.save == TipoSave::Sram) saves_.sram[o & 0x7FFE] = (uint8_t)(v >> 8), saves_.sram[(o & 0x7FFE) + 1] = (uint8_t)v;
            else if (pif_.info.save == TipoSave::Flash) {
                if (o == 0x10000) flash_alto_ = v;
                else if (o == 0x10002) flash_.comando((uint32_t)flash_alto_ << 16 | v);
                else flash_.escrever(o, v);
            }
        } else if (a >= 0x13FF0000 && a < 0x14000000) {   // IS-Viewer: o texto dos programas de teste
            const uint32_t o = a & 0xFFFE;
            if (o == 0x16) {
                for (uint32_t k = p32(isv_ + 4) & 0xFFFF; k < v && texto_.size() < 1u << 20; k++) texto_ += (char)isv_[(0x20 + k) & 0xFFFF];
                g32(isv_ + 4, 0);
            } else isv_[o] = (uint8_t)(v >> 8), isv_[o + 1] = (uint8_t)v;
        }
    }
    uint32_t demora_pi(uint32_t n) const {
        const uint32_t* d = m_.pi_dom + ((m_.pi_cart >= 0x05000000 && m_.pi_cart < 0x06000000) || (m_.pi_cart >= 0x08000000 && m_.pi_cart < 0x10000000) ? 4 : 0);
        const uint32_t pag = 4u << (d[2] & 15), pags = (m_.pi_cart + n - 1) / pag - m_.pi_cart / pag + 1;
        return ((15 + d[0]) * pags + (d[1] + d[3] + 2) * n / 2 + n / 128 * 28) * 3 / 2;
    }
    void escrever_pi(uint32_t k, uint32_t v) {
        if (k != 4 && (m_.pi_estado & 3)) { m_.pi_estado |= 4; return; }
        switch (k) {
            case 0: m_.pi_ram = v & 0xFFFFFE; return;
            case 1: m_.pi_cart = v & ~1u; return;
            case 2: {   // RDRAM → cartucho
                const uint32_t n = ((v & 0xFFFFFF) | 1) + 1;
                video(m_.pi_ram, n, true);
                for (uint32_t o = 0; o < n; o += 2) {
                    const uint8_t* p = ram_ + ((m_.pi_ram + o) & (kRam - 1));
                    escrever_cart(m_.pi_cart + o, (uint16_t)(p[0] << 8 | p[1]));
                }
                const uint32_t q = demora_pi(n);
                m_.pi_ram = (m_.pi_ram + n + 7) & 0xFFFFF8, m_.pi_cart += n, m_.pi_ler = 127, m_.pi_estado |= 1;
                marcar(EvPi, agora() + q);
                return;
            }
            case 3: {   // cartucho → RDRAM; o primeiro bloco desalinhado perde o fim, como no console
                int32_t n = (int32_t)(v & 0xFFFFFF) + 1;
                const uint32_t q = demora_pi(((uint32_t)n + 1) & ~1u);
                vai_mudar(m_.pi_ram, (uint32_t)n);
                bool primeiro = true;
                while (n > 0) {
                    const int32_t torto = (int32_t)(m_.pi_ram & 7), linha = 0x800 - (int32_t)(m_.pi_ram & 0x7FF), leva = std::min(n, std::min(128 - torto, linha));
                    const int32_t vale = primeiro && leva < 127 - torto ? leva - torto : ((leva - torto + 1) & ~1);
                    const uint32_t o = m_.pi_cart - 0x10000000;
                    if (m_.pi_cart >= 0x10000000 && o + 128 < tam_rom_ && (m_.pi_ram & (kRam - 1)) + 128 < kRam) {
                        if (vale > 0) std::memcpy(ram_ + (m_.pi_ram & (kRam - 1)), rom_ + o, (size_t)vale);
                    } else for (int32_t i = 0; i < vale; i++) {
                        const uint16_t x = ler_pi((m_.pi_cart + (uint32_t)i) & ~1u);
                        ram_[(m_.pi_ram + (uint32_t)i) & (kRam - 1)] = (uint8_t)(i & 1 ? x : x >> 8);
                    }
                    m_.pi_ram = (m_.pi_ram + (uint32_t)std::max(vale, 0) + 7) & 0xFFFFF8;
                    m_.pi_cart += (uint32_t)(leva + 1) & ~1u;
                    n -= (leva + 1) & ~1;
                    primeiro = false;
                }
                m_.pi_esc = 127, m_.pi_estado |= 1;
                marcar(EvPi, agora() + q);
                return;
            }
            case 4:
                if (v & 1) m_.pi_estado &= ~5u, m_.quando[EvPi] = kNunca;
                if (v & 2) m_.pi_estado &= ~8u, irq(IrqPi, false);
                return;
            default: if (k < 13) m_.pi_dom[k - 5] = v & ((k - 5) % 4 == 2 ? 15 : (k - 5) % 4 == 3 ? 3 : 255);
        }
    }

    // ---- som: cada amostra do console sai na hora dela, e daí a 48 kHz por reta entre as duas vizinhas.
    double relogio_video() const { return pif_.info.pal ? 49656530.0 : 48681812.0; }
    uint64_t passo_ai() const { return (uint64_t)((m_.ai_taxa + 1) * kHz * 256 / relogio_video()); }
    uint32_t ai_falta() {
        andar_som(agora());
        return m_.ai[0].tam & 0x3FFF8;
    }
    void andar_som(uint64_t t) {
        if (m_.ai_n && (m_.ai_ctl & 1)) video(m_.ai[0].end, m_.ai[0].tam, false);
        const uint64_t fim = t << 8, passo = std::max<uint64_t>(passo_ai(), 0x8000);
        constexpr uint64_t p48 = (uint64_t)(kHz * 256 / 48000);
        while (m_.ai_prox < fim) {
            // Até a hora desta amostra, a saída fica entre as duas anteriores.
            for (; m_.som_prox < m_.ai_prox; m_.som_prox += p48) {
                const int64_t f = (int64_t)passo - (int64_t)(m_.ai_prox - m_.som_prox);
                for (int c = 0; c < 2; c++) som_.push_back((int16_t)(m_.ai_ant[c] + (int64_t)(m_.ai_atu[c] - m_.ai_ant[c]) * std::max<int64_t>(f, 0) / (int64_t)passo));
            }
            std::memcpy(m_.ai_ant, m_.ai_atu, sizeof m_.ai_ant);
            if (m_.ai_n && m_.ai[0].tam && (m_.ai_ctl & 1)) {
                const uint8_t* p = ram_ + (m_.ai[0].end & (kRam - 4));
                m_.ai_atu[0] = (int16_t)(p[0] << 8 | p[1]), m_.ai_atu[1] = (int16_t)(p[2] << 8 | p[3]);
                m_.ai[0].end += 4, m_.ai[0].tam -= 4;
            } else {
                m_.ai_atu[0] = m_.ai_atu[0] * 127 / 128, m_.ai_atu[1] = m_.ai_atu[1] * 127 / 128;
            }
            m_.ai_prox += passo;
        }
    }
    void agendar_ai(uint64_t t) {
        m_.quando[EvAi] = m_.ai_n && (m_.ai_ctl & 1) ? std::max<uint64_t>(t, (m_.ai_prox + m_.ai[0].tam / 4 * passo_ai()) >> 8) : kNunca;
        parar();
    }
    void ai_acabou(uint64_t q) {
        andar_som(q + 1);
        if (m_.ai[0].tam) return agendar_ai(q);
        if (m_.ai_n && --m_.ai_n) m_.ai[0] = m_.ai[1], irq(IrqAi, true);
        agendar_ai(q);
    }
    void escrever_ai(uint32_t k, uint32_t v) {
        const uint64_t t = agora();
        switch (k) {
            case 0: if (m_.ai_n < 2) m_.ai[m_.ai_n].end = v & 0xFFFFF8; return;
            case 1:
                if (m_.ai_n < 2) {
                    andar_som(t);
                    if (!m_.ai_n) irq(IrqAi, true);
                    m_.ai[m_.ai_n++].tam = v & 0x3FFF8;
                    video(m_.ai[m_.ai_n - 1].end, v & 0x3FFF8, false);
                    agendar_ai(t);
                }
                return;
            case 2: andar_som(t), m_.ai_ctl = v & 1, agendar_ai(t); return;
            case 3: irq(IrqAi, false); return;
            case 4: andar_som(t), m_.ai_taxa = v & 0x3FFF, agendar_ai(t); return;
            default: return;
        }
    }

    // ---- VI
    uint32_t meias_linhas() const { return m_.vi[6] & 0x3FF ? m_.vi[6] & 0x3FF : pif_.info.pal ? 625 : 525; }
    uint64_t linha256() const { return (uint64_t)(((m_.vi[7] & 0xFFF ? m_.vi[7] & 0xFFF : 3093) + 1) * kHz * 256 / relogio_video()); }
    uint32_t linha_vi() const {
        const uint64_t a = agora() << 8, l = linha256(), n = a > m_.campo ? (a - m_.campo) / l : 0;
        const uint32_t campo = meias_linhas() & 1 ? 0 : m_.campos & 1;
        return std::min((uint32_t)n, meias_linhas() / 2) << 1 | campo;
    }
    uint32_t linha_vale() const {   // ciclos da CPU até VI_CURRENT andar
        const uint64_t t = agora(), a = t << 8, l = linha256(), n = a > m_.campo ? (a - m_.campo) / l : 0;
        const uint64_t troca = (m_.campo + (n + 1) * l + 255) >> 8;
        return (uint32_t)std::min<uint64_t>((troca - t + fator_ - 1) / fator_, 1u << 30);
    }
    void agendar_vi() {
        const uint32_t alvo = (m_.vi[3] & 0x3FF) >> 1;
        const uint64_t q = (m_.campo + alvo * linha256()) >> 8;
        m_.quando[EvViLinha] = alvo <= meias_linhas() / 2 && q >= agora() ? q : kNunca;
        parar();
    }
    void novo_campo(uint64_t) {
        const uint64_t l = linha256();
        if (m_.campo || m_.campos) m_.campo += (meias_linhas() + 1) * l / 2;
        else m_.campo = agora() << 8, m_.campos = 1;
        m_.campos++;
        if ((m_.campo >> 8) + 100000 < agora()) m_.campo = agora() << 8;
        const uint32_t ini = std::clamp((m_.vi[10] >> 16 & 0x3FF) >> 1, 8u, 60u);
        m_.quando[EvCampo] = (m_.campo + (meias_linhas() + 1) * l / 2) >> 8;
        m_.quando[EvQuadro] = (m_.campo + ini * l) >> 8;
        agendar_vi();
    }
    void escrever_vi(uint32_t k, uint32_t v) {
        if (k == 4) return irq(IrqVi, false);
        m_.vi[k] = v;
        if (k == 1) m_.vi_ultima[m_.campos & 1] = v & 0xFFFFFF;
        if (k == 3) agendar_vi();
    }
    // A imagem como a TV a mostra, sem os filtros da VI. A janela é a de 640 × 240 (288 no PAL) meias colunas; sai em 320
    // colunas quando o jogo desenha em até 320 e em 640 quando desenha mais, e o mesmo com as linhas. Falso = o buffer que a VI
    // mostra é de um quadro pulado (D-476): a imagem é a de antes.
    bool montar_tela() {
        const uint32_t* r = m_.vi;
        const uint32_t tipo = r[0] & 3, larg = r[2] & 0xFFF, ex = r[12] & 0xFFF, ey = r[13] & 0xFFF;
        const bool dupla = (r[0] >> 6 & 1) || ey > 0x400;
        const unsigned alt_base = pif_.info.pal ? 288 : 240;
        const unsigned larg_nova = ex > 0x200 ? 640 : 320, alt_nova = dupla ? alt_base * 2 : alt_base;
        if (tipo < 2 || !larg) {
            larg_ = larg_nova, alt_ = alt_nova;
            tela_.assign((size_t)kLargMax * kAltMax, 0);
            return true;
        }
        const int hx = pif_.info.pal ? 128 : 108, hy = pif_.info.pal ? 44 : 34, dv = 640 / (int)larg_nova;
        const int x0 = (int)(r[9] >> 16 & 0x3FF) - hx, x1 = (int)(r[9] & 0x3FF) - hx, y0 = (int)(r[10] >> 16 & 0x3FF) - hy, y1 = (int)(r[10] & 0x3FF) - hy;
        // No entrelaçado cada campo começa numa linha; a imagem inteira começa na de cima.
        uint32_t orig = r[1] & 0xFFFFFF;
        if (r[0] >> 6 & 1) {
            const uint32_t outra = m_.vi_ultima[~m_.campos & 1], passo = larg * (tipo == 3 ? 4 : 2);
            if (outra < orig && orig - outra <= passo) orig = outra;
        }
        const uint32_t bytes = tipo == 3 ? 4 : 2;
        if (op_.ot.pulo.ligado() || op_.ot.efeitos) {
            const uint32_t folga = 8 * larg * bytes, t = op_.ot.pulo.achar([&](uint32_t e) { return orig - e + folga < 2 * folga; });
            if (t == PuloTrocas::kFora) op_.ot.pulo.mostra(orig);
            if (!op_.ot.pulo.vale(t == PuloTrocas::kFora ? orig : t)) return false;
        }
        larg_ = larg_nova, alt_ = alt_nova;
        tela_.assign((size_t)kLargMax * kAltMax, 0);
        video(orig, larg * bytes * (alt_ + 2), true);
        const int dl = dupla ? 1 : 2;
        for (int y = std::max(0, y0 / dl); y < std::min((int)alt_, y1 / dl); y++) {
            const uint32_t sy = ((uint32_t)(y - y0 / dl) * ey / (dupla ? 2 : 1) + (r[13] >> 16 & 0xFFF)) >> 10;
            uint32_t* d = tela_.data() + (size_t)y * kLargMax;
            for (int x = std::max(0, x0 / dv); x < std::min((int)larg_, x1 / dv); x++) {
                const uint32_t sx = ((uint32_t)(x * dv - x0) * ex + (r[12] >> 16 & 0xFFF)) >> 10, o = (orig + (sy * larg + sx) * bytes) & (kRam - 1) & ~(bytes - 1);
                const uint8_t* p = ram_ + o;
                if (tipo == 3) d[x] = (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
                else {
                    const uint32_t v = (uint32_t)p[0] << 8 | p[1], R = v >> 11, G = v >> 6 & 31, B = v >> 1 & 31;
                    d[x] = (R << 3 | R >> 2) << 16 | (G << 3 | G >> 2) << 8 | (B << 3 | B >> 2);
                }
            }
        }
        return true;
    }

    bool aberto_ = false, quer_placa_ = true, quadro_pronto_ = false, texto_liga_ = false, usado_[4] = {};
    uint32_t tam_rom_ = 0, base_ = 0, falta_ = 0, asid_ = 0;
    bool falta_no_slot_ = false;
    EntradaTlb tlb_antes_[32]{};
    uint32_t asid_antes_ = 0;
    uint16_t flash_alto_ = 0;
    std::vector<uint8_t> guarda_;
    uint8_t* rom_ = nullptr;
    std::string texto_;
    std::vector<uint32_t> tela_ = std::vector<uint32_t>((size_t)kLargMax * kAltMax);
    unsigned larg_ = 320, alt_ = 240;
    bool pulou_ = false;
    uint32_t fator_ = kFator;
    std::string pasta_;   // do jogo, no cache
    int rsp_modo_ = 0;    // 0 auto, 1 interpretador, 2 tradutor
    CpuTraduzida c_;
    vr::Tradutor trad_;
    vr::Interpretador ref_;
    vr::Ganchos ganchos_;
    Maquina m_{};
    Pif pif_;
    FlashN64 flash_;
    Saves saves_;
    Rdp rdp_;
    std::vector<jit::Executor::Paginas> paginas_;
    bool video_thread_ = g3d::FilaVideo::de_fabrica;

    alignas(4096) uint8_t ram_[kRam] = {};
    uint8_t oculto_[kRam / 2] = {};
    uint8_t isv_[0x10000] = {};
    alignas(4096) Rsp rsp_;
    RdpNaFila desenho_;   // por último: é destruído primeiro, com a thread que pinta em ram_
};
}  // namespace

std::unique_ptr<Core> criar_nucleo_n64() { return std::make_unique<NucleoN64>(); }
// Testes: a RDRAM de um núcleo criado aqui.
uint8_t* ram_n64(Core& c) { return static_cast<NucleoN64&>(c).ram(); }

}  // namespace rhemu
