// RH-Emu — núcleo do PlayStation (S4b, D-84): o R3000A com GTE pelo tradutor (D-71), com GPU, SPU, CD-ROM, MDEC,
// contadores e portas de controle derivados do ares (ps1/), e aqui o barramento, o DMA e o tempo.
//
// A CPU anda até o próximo evento; os chips ficam para trás e alcançam ela em cada acesso e no fim da fatia. DMA,
// interrupções e a troca do "cache isolado" acontecem entre fatias: o acesso que pede isso faz a fatia acabar no fim
// do bloco.
//
// BIOS: a do dono (pasta bios/, qualquer arquivo de 512 KB de um PS1; escolhe a da região do disco) ou, sem ela, a OpenBIOS,
// livre, que vai dentro do app (D-380).
//
// Opções (além das comuns de cpu_traduzida.hpp): bios = nome do arquivo, ou livre; intro = 1 | 0 (0 pula a abertura);
// controle = dualshock | digital; analogico = 0 | 1 (1 = já liga com os analógicos); tty = 0 | 1 (texto da BIOS no
// status, para testes).
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

#include "cpu_traduzida.hpp"
#include "leitor/disco.hpp"
#include "leitor/leitor.hpp"
#include "mips/gte.hpp"
#include "mips/interpretador.hpp"
#include "mips/tradutor.hpp"
#include "ps1/cdrom.hpp"
#include "ps1/gpu.hpp"
#include "ps1/mdec.hpp"
#include "ps1/sio.hpp"
#include "ps1/spu.hpp"
#include "ps1/tempos.hpp"
#include "rhemu/util.hpp"

extern const unsigned char kOpenBios[];   // a BIOS livre, montada no build (D-380)
extern const unsigned kOpenBiosTam;

namespace rhemu {

namespace {

constexpr uint64_t kNunca = ~0ull;
constexpr uint32_t kCasca = 0x80030000;  // onde a BIOS entrega o controle à tela dela
enum Canal : int { DmaMdecEnt, DmaMdecSai, DmaGpu, DmaCd, DmaSpu, DmaPio, DmaOtc };

class NucleoPs1 final : public NucleoTraduzido {
public:
    explicit NucleoPs1(std::string pasta_bios) : pasta_bios_(std::move(pasta_bios)) {
        jit::Mapa& m = c_.mapa;
        m.preparar(29, 12);
        m.bits_pc = 32;
        m.chip = this;
        m.chip_ler = [](void* p, uint32_t e) -> uint32_t { return eu(p)->ler(e, 8); };
        m.chip_esc = [](void* p, uint32_t e, uint32_t v) { eu(p)->esc(e, v & 0xFF, 8); };
        m.chip_ler_larg = [](void* p, uint32_t e, uint32_t l) -> uint32_t { return eu(p)->ler(e, l); };
        m.chip_esc_larg = [](void* p, uint32_t e, uint32_t v, uint32_t l) { eu(p)->esc(e, v, l); };
        for (uint32_t a = 0; a < 0x800000; a += sizeof ram_) m.ligar(a, sizeof ram_, ram_, true, true);
        m.ligar(0x1F800000, sizeof rapida_, rapida_, true, true);
        m.codigo = m.ler;
        for (uint32_t o = 0; o < sizeof bios_; o += 0x1000) m.codigo[(0x1FC00000 + o) >> 12] = bios_ + o;
        // Leituras sem efeito, paradas até o próximo evento (D-246): memória, interrupções e DMA. Fora: GPUSTAT, contadores, CD,
        // controles, MDEC e som, que andam com o tempo ou mudam ao serem lidos.
        m.espera = true;
        m.fixas = {{0x1F801000, 0x1F801024}, {0x1F801060, 0x1F801064}, {0x1F801070, 0x1F801078}, {0x1F801080, 0x1F801100}};
        ref_.mapa = &m;
        ganchos_.dono = this;
        ganchos_.isolar_cache = [](void* p, bool i) { eu(p)->isolar_ = i, eu(p)->parar(); };
        ganchos_.interrupcao = [](void* p) { eu(p)->parar(); };
        c_.ctx.usuario = &ganchos_;
        c_.ctx.extra = reinterpret_cast<uint8_t*>(&gte_);
        c_.ctx.extra_bytes = sizeof gte_;
        gpu_.pulo = &op_.ot.pulo;
        c_.ctx.espera[mips::EspCarga][0] = 4;  // ler a RAM leva 5 ciclos
    }
    ~NucleoPs1() override { descarregar_jogo(); }

    InfoNucleo info() const override { return {"ps1", "RH-Emu S4b (R3000A traduzido) + chips derivados do ares", "cue|chd|cso|iso|img|bin|exe"}; }

    bool carregar_jogo(const std::string& caminho, std::string& erro) override {
        descarregar_jogo();
        caminho_ = caminho;
        const auto ext = leitor::maiusculas(extensao(caminho));
        std::vector<uint8_t> chave;
        exe_.clear();
        char regiao = 0;
        if (ext == ".EXE") {
            if (!ler_arquivo(caminho, exe_, erro)) return false;
            if (exe_.size() < 0x800 || std::memcmp(exe_.data(), "PS-X EXE", 8)) {
                erro = "o arquivo não é um programa de PlayStation (PS-X EXE)";
                exe_.clear();
                return false;
            }
            chave.assign(exe_.begin(), exe_.begin() + 0x800);
        } else {
            if (!cd_.disco.abrir(caminho, erro)) return false;
            if (cd_.disco.tem_dados()) regiao = cd_.disco.regiao();
            chave.resize(2352 * 8);
            for (int k = 0; k < 8; k++) cd_.disco.ler(16 + k, chave.data() + 2352 * k);
        }
        abrir_bios(regiao);
        c_.abrir_cache(op_, jit::pasta_do_jogo("ps1", "", chave.data(), chave.size()), trad_);
        sio_.formatar();
        aberto_ = true;
        ligar_console();
        configurar();
        c_.exec->precarregar();
        return true;
    }
    void descarregar_jogo() override {
        c_.fechar();
        cd_.disco.fechar(), novo_.fechar(), tampa_ = 0;
        aberto_ = false;
    }

    InfoAV av() const override {
        InfoAV a;
        a.fps = regiao_ == 'E' ? 49.76 : 59.826;
        a.taxa_audio = 44100;
        a.largura = 320, a.altura = 240;
        a.largura_max = ps1::Gpu::kLargMax, a.altura_max = ps1::Gpu::kAltMax;
        a.proporcao = 4.0f / 3.0f;
        return a;
    }

    unsigned portas() const override { return 2; }   // Prompt 4 (D-500)
    void definir_entrada(const Entrada& en) override {
        static const Botao k[16] = {BotaoSelect, BotaoL3, BotaoR3, BotaoStart, BotaoCima, BotaoDireita, BotaoBaixo, BotaoEsquerda,
                                    BotaoL2, BotaoR2, BotaoL, BotaoR, BotaoX, BotaoA, BotaoB, BotaoY};
        for (int j = 0; j < 2; j++) {
            const uint32_t b = sem_opostas(en.jogador[j].botoes);
            ps1::Controle& c = sio_.controle[j];
            c.botoes = 0;
            for (int i = 0; i < 16; i++) c.botoes |= (uint16_t)((b >> k[i] & 1) << i);
            for (int i = 0; i < 4; i++) c.eixo[i] = eixo(en.jogador[j].analogico[i < 2][i & 1]);
        }
    }

    // D-387: a troca de disco. Enquanto a conta corre, a tampa está aberta.
    bool por_disco(const std::string& caminho, std::string& erro, bool ja) override {
        ps1::Disco d;
        if (!aberto_) return erro = "não há jogo aberto", false;
        if (!d.abrir(caminho, erro)) return false;
        novo_ = std::move(d);
        if (ja) return fechar_tampa(), true;
        cd_.abrir_tampa();
        tampa_ = kQuadrosTampa;
        return true;
    }
    void fechar_tampa() {
        tampa_ = 0;
        cd_.disco = std::move(novo_), novo_.fechar();
        cd_.fechar_tampa();
    }

    void rodar_quadro(Saida& sd) override {
        if (!aberto_) return;
        if (tampa_ && !--tampa_) fechar_tampa();
        {
            Medidor::Trecho t(medidor_, parte_cpu_);
            m_.t = agora(), base_ = c_.ctx.ciclos;
            op_.ot.cpu.valer();
            const uint32_t q = gpu_.e.quadros;
            while (gpu_.e.quadros == q && !c_.exec->diferenca()) fatia();
            andar_som(agora());
            c_.contar_quadro();
        }
        entregar(sd, gpu_.pulou_tela() ? nullptr : gpu_.tela(), gpu_.e.larg, gpu_.e.alt, ps1::Gpu::kLargMax * 4);
        som_.swap(spu_.som());
        entregar_som(sd);
    }

    void reiniciar() override {
        if (!aberto_) return;
        if (tampa_) fechar_tampa();
        ligar_console();
        c_.exec->esquecer_tudo();
    }

    bool salvar_estado(std::vector<uint8_t>& d) override {
        if (!aberto_) return false;
        m_.t = agora(), base_ = c_.ctx.ciclos;
        const Cabeca c{{'R', 'H', 'P', '1'}, 1, (uint32_t)tamanho_estado()};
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
        if (std::memcmp(c.marca, "RHP1", 4) || c.versao != 1 || c.tamanho != d.size()) return false;
        if (tampa_) fechar_tampa();
        size_t o = sizeof c;
        partes([&](void* p, size_t n) { std::memcpy(p, d.data() + o, n), o += n; });
        base_ = c_.ctx.ciclos;
        gpu_.estado_mudou();
        op_.ot.pulo.esquecer();
        mdec_.estado_mudou();
        spu_.som().clear();
        isolar_ = c_.ctx.regs[mips::SR] >> 16 & 1;
        isolar();
        c_.exec->esquecer_tudo();
        return true;
    }

    // O cartão de memória da primeira entrada (128 KB, o mesmo formato .mcr/.mcd dos outros programas).
    std::vector<TrechoMemoria> memoria_conquistas() override {
        if (!aberto_) return {};
        return {{0, sizeof ram_, ram_}, {0x200000, 0x400, rapida_}};
    }
    std::span<uint8_t> memoria_save() override { return {sio_.mem, aberto_ ? sizeof sio_.mem : 0}; }
    // Prompt 4 (D-504): os motores do DualShock.
    void vibracao(unsigned j, float& forte, float& fraco) override {
        forte = fraco = 0;
        if (!aberto_ || j > 1) return;
        forte = sio_.motor[j][1] / 255.0f, fraco = sio_.motor[j][0] ? 1.0f : 0.0f;
    }

    void definir_opcao(const std::string& k, const std::string& v) override {
        const bool sim = v == "1" || v == "sim";
        bool refazer = false;
        if (op_.definir(k, v, refazer)) {
            if (refazer && aberto_) configurar();
            cd_.rapido = op_.ot.disco;
        } else if (k == "bios") {
            opcao_bios_ = v;
        } else if (k == "intro") {
            intro_ = sim;
        } else if (k == "controle") {
            sio_.digital = v == "digital";
        } else if (k == "analogico") {
            sio_.com_analogico = sim;
        } else if (k == "tty") {
            tty_ = sim;
        }
    }

    // S7 (D-114): o programa principal do disco (SYSTEM.CNF) vai para a RAM no lugar em que a BIOS o deixa. O que o jogo carrega
    // depois (outras partes do programa) fica para a hora do jogo.
    void partes_de_codigo(std::vector<jit::ParteCodigo>& v) override {
        if (!aberto_ || c_.arquivo.empty()) return;
        std::vector<uint8_t> x = exe_;
        if (x.empty()) {
            leitor::InfoJogo info;
            leitor::Disco d;
            leitor::Disco::Arquivo a;
            std::string e;
            if (!leitor::ler_jogo(caminho_, info, e) || !d.abrir(caminho_, e) || !d.iso(e)) return;
            for (const auto& q : info.executaveis)
                if (q.principal && d.achar(q.caminho, a)) d.ler_arquivo(a, x);
        }
        if (x.size() < 0x800 || std::memcmp(x.data(), "PS-X EXE", 8)) return;
        const auto w = [&](uint32_t o) { return palavra(x.data() + o); };
        const uint32_t carga = w(0x18), dst = carga & (sizeof ram_ - 1);
        const uint32_t n = (uint32_t)std::min<size_t>({w(0x1C), x.size() - 0x800, sizeof ram_ - dst});
        std::memcpy(ram_ + dst, x.data() + 0x800, n);
        jit::ParteCodigo p = c_.parte("R3000A", trad_);
        p.opcoes.so_rom = false;
        p.opcoes.faixas = {{carga, carga + n}};
        p.entradas.push_back(w(0x10));
        jit::achar_funcoes(jit::Cara::Mips, ram_ + dst, n, carga, p.entradas);
        v.push_back(std::move(p));
    }

    std::string status() const override {
        if (!aberto_) return {};
        if (tty_) return texto_;
        return "BIOS: " + nome_bios_ + "\nR3000A: " + c_.status();
    }
    std::string parada() const override {
        return aberto_ && c_.exec && c_.exec->diferenca() ? c_.exec->relatorio() : std::string();
    }

    const uint16_t* vram() const { return gpu_.desenho.e.vram; }

private:
    static NucleoPs1* eu(void* p) { return static_cast<NucleoPs1*>(p); }
    struct Cabeca { char marca[4]; uint32_t versao, tamanho; };
    struct CanalDma {
        uint32_t end, ctl;
        uint16_t tam, blocos;
        uint64_t livre;     // janela da CPU no DMA picado
    };
    struct Maquina {
        uint64_t t;         // ciclo da CPU em base_
        uint32_t mem[9];    // 1F801000–1F801020
        uint32_t tam_ram, cache;
        CanalDma dma[7];
        uint32_t dpcr, dicr;
        uint8_t arranque;   // 1 = ainda não chegou à tela da BIOS
        uint8_t ver_dma;
    };
    static void por(std::vector<uint8_t>& d, const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        d.insert(d.end(), b, b + n);
    }
    template <class F> void partes(F f) {
        f(c_.ctx.regs, 4 * jit::kRegsEstado);
        f(&c_.ctx.pc, 4);
        f(&c_.ctx.ciclos, 4);
        f(&gte_, sizeof gte_);
        f(&m_, sizeof m_);
        f(&irq_, sizeof irq_);
        f(&gpu_.e, sizeof gpu_.e);
        f(&gpu_.desenho.e, sizeof gpu_.desenho.e);
        f(&tempos_.e, sizeof tempos_.e);
        f(&mdec_.e, sizeof mdec_.e);
        f(&spu_.e, sizeof spu_.e);
        f(&cd_.e, sizeof cd_.e);
        f(&sio_.e, sizeof sio_.e);
        f(sio_.mem, sizeof sio_.mem);
        f(ram_, sizeof ram_);
        f(rapida_, sizeof rapida_);
    }
    size_t tamanho_estado() {
        size_t n = sizeof(Cabeca);
        partes([&](void*, size_t k) { n += k; });
        return n;
    }
    static std::string extensao(const std::string& c) {
        const size_t p = c.find_last_of("./\\");
        return p == std::string::npos || c[p] != '.' ? std::string() : c.substr(p);
    }
    static uint8_t eixo(int16_t v) {
        const int x = std::abs((int)v) < 3000 ? 0 : v;
        return (uint8_t)std::clamp(128 + x / 256, 0, 255);
    }

    // ---- BIOS
    static char regiao_da_bios(const std::vector<uint8_t>& b) {  // "System ROM Version 4.1 12/16/97 A"
        static const char k[] = "System ROM Version";
        const auto p = std::search(b.begin(), b.end(), k, k + sizeof k - 1);
        if (p == b.end()) return 0;
        char u = 0;
        for (auto q = p; q != b.end() && *q >= ' ' && *q < 127; ++q)
            if (*q != ' ') u = (char)*q;
        return u == 'A' || u == 'E' ? u : 'I';  // as japonesas acabam em J ou sem letra
    }
    void abrir_bios(char regiao) {
        namespace fs = std::filesystem;
        std::vector<std::string> nomes;
        std::error_code ec;
        if (opcao_bios_ == "livre") {
        } else if (!opcao_bios_.empty() && opcao_bios_ != "auto") {
            nomes.push_back(opcao_bios_);
        } else {
            const std::u8string pasta(pasta_bios_.begin(), pasta_bios_.end());
            for (fs::directory_iterator i(fs::path(pasta), ec), fim; !ec && i != fim; i.increment(ec)) {
                if (i->file_size(ec) != sizeof bios_ || ec) {
                    ec.clear();
                    continue;
                }
                const auto u = i->path().filename().u8string();
                nomes.emplace_back(u.begin(), u.end());
            }
            std::sort(nomes.begin(), nomes.end());
        }
        int melhor = -1;
        for (const std::string& n : nomes) {
            std::vector<uint8_t> b;
            std::string e;
            if (!ler_arquivo(juntar(pasta_bios_, n), b, e) || b.size() != sizeof bios_) continue;
            const char r = regiao_da_bios(b);
            const std::string m = leitor::maiusculas(n);
            const bool ps1 = r || m.starts_with("SCPH") || m.starts_with("PS") || opcao_bios_ == n || m.starts_with("OPENBIOS");
            if (!ps1) continue;
            const int nota = regiao ? r == regiao : r == 'A';
            if (nota <= melhor) continue;
            melhor = nota;
            std::memcpy(bios_, b.data(), sizeof bios_);
            nome_bios_ = n;
            regiao_ = r ? r : regiao ? regiao : 'A';
        }
        if (melhor < 0 && opcao_bios_ != "auto" && opcao_bios_ != "livre" && !opcao_bios_.empty())
            anotar("PS1: a BIOS pedida (%s) não está em %s: usando a livre", opcao_bios_.c_str(), pasta_bios_.c_str());
        if (melhor < 0) {
            std::memset(bios_, 0, sizeof bios_);
            std::memcpy(bios_, kOpenBios, std::min<size_t>(kOpenBiosTam, sizeof bios_));
            nome_bios_ = "OpenBIOS (livre, dentro do app)";
            regiao_ = regiao ? regiao : 'A';
            anotar("PS1: sem a BIOS do console em %s: usando a OpenBIOS, livre. Se um jogo não abrir ou falhar com ela, ponha a do seu "
                   "console lá (512 KB, por exemplo scph5501.bin).", pasta_bios_.c_str());
        }
        cd_.regiao_bios = regiao_;
    }

    void configurar() { c_.criar(op_, trad_, ref_, 32u << 20); }

    void ligar_console() {
        m_ = Maquina{};
        m_.tam_ram = 0xB88;
        m_.dpcr = 0x07654321;
        m_.arranque = 1;
        static const uint32_t k[9] = {0x1F000000, 0x1F802000, 0x0013243F, 0x00003022, 0x0013243F, 0x200931E1, 0x00020843, 0x00070777, 0x00031125};
        std::memcpy(m_.mem, k, sizeof k);
        std::memset(ram_, 0, sizeof ram_);
        std::memset(rapida_, 0, sizeof rapida_);
        std::memset(static_cast<void*>(&gte_), 0, sizeof gte_);
        irq_ = ps1::Irq{};
        gpu_.reiniciar();
        tempos_.reiniciar();
        mdec_.reiniciar();
        spu_.reiniciar();
        cd_.reiniciar();
        sio_.reiniciar();
        spu_.som().clear();
        som_.clear();
        texto_.clear();
        isolar_ = false;
        isolar();
        mips::reiniciar(c_.ctx);
        base_ = c_.ctx.ciclos;
    }

    // Com o cache isolado (SR.IsC) as escritas não chegam à RAM: é assim que a BIOS limpa o cache de instruções, que
    // só cobre os primeiros 4 KB de endereços.
    void isolar() {
        if (isolar_ == isolada_) return;
        isolada_ = isolar_;
        for (uint32_t a = 0; a < 0x800000; a += sizeof ram_) c_.ligar(a, 0x10000, ram_, isolada_ ? nullptr : ram_);
    }

    // ---- tempo
    uint64_t agora() const { return m_.t + op_.ot.cpu.tempo((uint32_t)(c_.ctx.ciclos - base_)); }   // D-477
    void parar() {
        if (c_.exec) c_.exec->sair();
    }

    void andar_som(uint64_t t) {
        cd_.andar(t);
        spu_.andar(t);
    }
    void andar(uint64_t t) {
        gpu_.andar(t);
        tempos_.andar(t);
        andar_som(t);
        sio_.andar(t);
        mdec_.andar(t);
    }

    uint64_t proximo_evento(uint64_t t) const {
        uint64_t p = std::min({gpu_.proximo_vblank(), tempos_.proximo(), cd_.proximo(), sio_.proximo(), spu_.proximo()});
        for (int k = 0; k < 7; k++)
            if (ligado(k)) p = std::min(p, quando_dma(k, t));
        return std::max(p, t + 1);
    }

    void fatia() {
        jit::Contexto& c = c_.ctx;
        if (isolar_ != isolada_) isolar();
        if (m_.arranque) ver_arranque();
        if (tty_) ver_tty();
        if (m_.ver_dma && rodar_dma()) andar(agora());
        const bool pede = irq_.pendente();
        c.regs[mips::CAUSE] = (c.regs[mips::CAUSE] & ~0x400u) | (uint32_t)pede << 10;
        if (pede && (c.regs[mips::SR] & 0x401) == 0x401) {
            // Um comando do GTE no ponto da interrupção já entrou no coprocessador: ele roda antes dela.
            while (!ref_.ocupado(c) && (instrucao(c.pc) & 0xFE000000) == 0x4A000000) ref_.passo(c, c_.exec->barramento());
            mips::interromper_se_preciso(c);
        }
        const uint64_t t = agora();
        {
            // Esperando a tela da BIOS: fatias curtas até ela ser copiada para a RAM, e bloco a bloco dali em diante.
            uint32_t max = 1u << 20;
            if (tty_ || (m_.arranque && palavra(ram_ + (kCasca & 0x1FFFFF)))) max = 1;
            else if (m_.arranque) max = 2000;
            c_.exec->rodar(c.ciclos + (uint32_t)op_.ot.cpu.ciclos(std::min<uint64_t>(proximo_evento(t) - t, max)));
        }
        andar(agora());
        m_.ver_dma = 1;
    }
    uint32_t instrucao(uint32_t pc) const {
        const uint8_t* p = c_.mapa.codigo[(pc & 0x1FFFFFFF) >> 12];
        return p && !(pc & 3) ? palavra(p + (pc & 0xFFF)) : 0;
    }
    static uint32_t palavra(const uint8_t* p) {
        uint32_t v;
        std::memcpy(&v, p, 4);
        return v;
    }

    // A BIOS terminou de se arrumar e vai abrir a tela dela: aqui entram o .exe e o atalho que pula a abertura.
    void ver_arranque() {
        jit::Contexto& c = c_.ctx;
        if (c.pc != kCasca) return;
        m_.arranque = 0;
        if (!exe_.empty()) {
            auto w = [&](uint32_t o) { return palavra(exe_.data() + o); };
            const uint32_t dst = w(0x18) & 0x1FFFFF;
            const uint32_t n = (uint32_t)std::min<size_t>({w(0x1C), exe_.size() - 0x800, sizeof ram_ - dst});
            std::memcpy(ram_ + dst, exe_.data() + 0x800, n);
            c.pc = w(0x10);
            c.regs[28] = w(0x14);
            if (w(0x30)) c.regs[29] = c.regs[30] = w(0x30) + w(0x34);
            c_.exec->esquecer_tudo();
        } else if (!intro_) {
            c.pc = c.regs[31];
        }
    }
    void ver_tty() {
        const jit::Contexto& c = c_.ctx;
        const uint32_t p = c.pc & 0x1FFFFFFF;
        if ((p == 0xA0 && c.regs[9] == 0x3C) || (p == 0xB0 && c.regs[9] == 0x3D)) texto_ += (char)c.regs[4];
    }

    // ---- DMA
    bool ligado(int k) const { return (m_.dma[k].ctl >> 24 & 1) && (m_.dpcr >> (3 + 4 * k) & 1); }
    bool pedido(int k, uint64_t t) const {
        const CanalDma& d = m_.dma[k];
        if (t < d.livre) return false;
        const uint32_t sinc = d.ctl >> 9 & 3;
        if ((d.ctl >> 28 & 1) && sinc == 0) return true;
        switch (k) {
            case DmaMdecEnt: return (d.ctl & 1) && mdec_.pode_escrever();
            case DmaMdecSai: return !(d.ctl & 1) && mdec_.pode_ler();
            case DmaGpu: return sinc == 2 ? gpu_.aceita_lista(t) && gpu_.e.dma_dir == 2 : gpu_.pede_dma(t);
            case DmaCd: return cd_.pode_dma();
            case DmaSpu: return d.ctl & 1 ? spu_.pode_escrever() : spu_.pode_ler();
            default: return false;
        }
    }
    uint64_t quando_dma(int k, uint64_t t) const {
        if (pedido(k, t)) return t;
        if (t < m_.dma[k].livre) return m_.dma[k].livre;
        if (k == DmaGpu) return gpu_.quando_livre() > t ? gpu_.quando_livre() : kNunca;
        if (k == DmaMdecEnt || k == DmaMdecSai) return mdec_.proximo();
        return kNunca;  // CD e SPU: os eventos deles já contam
    }
    // Ciclos de uma palavra pelas portas de 8 e 16 bits, pelo registrador de atraso delas (psx-spx, "Memory Control").
    uint32_t porta(uint32_t atraso, uint32_t bytes, bool escreve) const {
        const uint32_t com = m_.mem[8], dado = (escreve ? atraso : atraso >> 4) & 15;
        int32_t pri = 0, seq = 0, minimo = 0;
        if (atraso >> 8 & 1) pri += (int32_t)(com & 15) - 1, seq += (int32_t)(com & 15) - 1;
        if (atraso >> 10 & 1) pri += com >> 8 & 15, seq += com >> 8 & 15;
        if (atraso >> 11 & 1) minimo = com >> 12 & 15;
        if (pri < 6) pri++;
        pri = std::max(pri + (int32_t)dado + 2, minimo + 6);
        seq = std::max(seq + (int32_t)dado + 2, minimo + 2);
        const uint32_t vezes = std::max(1u, bytes >> (atraso >> 12 & 1));
        return (uint32_t)(pri + seq * (int32_t)(vezes - 1));
    }
    void fim_do_canal(int k) {
        m_.dma[k].ctl &= ~0x11000000u;
        if (m_.dicr >> (16 + k) & 1) m_.dicr |= 1u << (24 + k);
        linha_dma();
    }
    void linha_dma() {
        const bool l = (m_.dicr >> 15 & 1) || ((m_.dicr >> 23 & 1) && (m_.dicr >> 24 & 0x7F));
        m_.dicr = (m_.dicr & 0x7FFFFFFF) | (uint32_t)l << 31;
        irq_.linha(ps1::IrqDma, l);
    }
    uint32_t dma_ram(uint32_t a) const { return palavra(ram_ + (a & 0x1FFFFC)); }
    void dma_por(uint32_t a, uint32_t v) {
        a &= 0x1FFFFC;
        std::memcpy(ram_ + a, &v, 4);
        if (pagina_dma_ != a >> 12) c_.exec->escrita_externa(ram_, a), pagina_dma_ = a >> 12;
    }

    // Roda os canais que podem andar agora, em ordem de prioridade. A CPU fica parada enquanto o DMA usa o barramento e
    // anda nos intervalos entre um bloco (ou um nó da lista) e outro: esses intervalos se juntam, para a CPU não ter de
    // rodar de poucos em poucos ciclos. Devolve se fez alguma coisa.
    bool rodar_dma() {
        m_.ver_dma = 0;
        bool fez = false;
        uint32_t folga[7] = {};
        for (;;) {
            const uint64_t t = agora();
            int k = -1;
            uint32_t melhor = 8;
            for (int x = 0; x < 7; x++) {
                const uint32_t p = m_.dpcr >> (4 * x) & 7;
                if (ligado(x) && pedido(x, t) && (p < melhor || (p == melhor && k >= 0))) melhor = p, k = x;
            }
            if (k < 0) return fez;
            fez = true;
            pagina_dma_ = ~0u;
            CanalDma& d = m_.dma[k];
            const uint32_t sinc = d.ctl >> 9 & 3;
            if (sinc) d.ctl &= ~(1u << 28);
            c_.ctx.ciclos += (uint32_t)op_.ot.cpu.ciclos(sinc == 2 ? no_da_lista(k, t) : bloco_dma(k, t, sinc));
            if (sinc) folga[k] += 7;
            if (folga[k] >= 512) d.livre = agora() + folga[k], folga[k] = 0;
        }
    }
    uint32_t bloco_dma(int k, uint64_t t, uint32_t sinc) {
        CanalDma& d = m_.dma[k];
        const bool sobe = d.ctl & 1, picado = sinc == 0 && (d.ctl >> 8 & 1);
        const uint32_t passo = d.ctl & 2 ? ~3u : 4u;
        uint32_t n = d.tam ? d.tam : 0x10000u, a = d.end & ~3u;
        if (picado) n = std::min(n, 1u << (d.ctl >> 16 & 7));
        for (uint32_t i = 0; i < n; i++, a += passo) {
            switch (k) {
                case DmaMdecEnt: if (sobe) mdec_.escrever(0, dma_ram(a), t); break;
                case DmaMdecSai: if (!sobe) { const uint32_t e = mdec_.endereco_dma(a); dma_por(e, mdec_.ler(0, t)); } break;
                case DmaGpu:
                    if (!sobe) dma_por(a, gpu_.ler_gp0(t));
                    else if (sinc != 1 || gpu_.e.dma_dir || !(i & 1)) gpu_.gp0(dma_ram(a), t);
                    break;
                case DmaCd: if (!sobe) dma_por(a, cd_.dma_ler()); break;
                case DmaSpu:
                    if (sobe) spu_.dma_escrever(dma_ram(a));
                    else dma_por(a, spu_.dma_ler());
                    break;
                case DmaOtc: dma_por(a, d.tam == (uint16_t)(i + 1) && (!picado || i + 1 == n) ? 0xFFFFFF : (a - 4) & 0xFFFFFC); break;
                default: break;
            }
        }
        uint32_t c = n + (n + 15) / 16;
        if (k == DmaMdecEnt || k == DmaMdecSai) c += n;
        if (k == DmaCd) c += n * porta(m_.mem[6], 4, false);
        if (k == DmaSpu) c += n * porta(m_.mem[5], 4, sobe);
        if (k == DmaGpu) c = sobe ? n + n / 10 + 3 : n + n * 14 / 25 + 3;
        if (sinc == 0) {
            if (picado) d.end = a, d.livre = t + c + 3 + (1u << (d.ctl >> 20 & 7));
            const uint32_t resta = (d.tam ? d.tam : 0x10000u) - n;
            if (picado) d.tam = (uint16_t)resta;
            if (!resta) fim_do_canal(k);
        } else {
            d.end = a;
            if (--d.blocos == 0) fim_do_canal(k);
        }
        return c;
    }
    uint32_t no_da_lista(int k, uint64_t t) {
        CanalDma& d = m_.dma[k];
        const uint32_t a = d.end & 0xFFFFFC;
        if (a >= 0x800000) {  // endereço fora da RAM: erro de barramento
            m_.dicr |= 0x8000;
            fim_do_canal(k);
            return 8;
        }
        const uint32_t cab = dma_ram(a), n = cab >> 24;
        for (uint32_t i = 1; i <= n; i++) {
            const uint32_t v = dma_ram(a + 4 * i);
            if (k == DmaGpu) gpu_.gp0(v, t);
            else if (k == DmaMdecEnt) mdec_.escrever(0, v, t);
            else if (k == DmaSpu) spu_.dma_escrever(v);
        }
        d.end = cab & 0xFFFFFF;
        if (cab & 0x800000) {
            if (d.end != 0xFFFFFF) m_.dicr |= 0x8000;
            fim_do_canal(k);
        }
        return 2 * (n + 1);
    }
    uint32_t ler_dma(uint32_t o) const {
        if (o >= 0x70) return o == 0x70 ? m_.dpcr : o == 0x74 ? m_.dicr : o == 0x78 ? 0x7FE358D1 : 0x00FFFFF7;
        const CanalDma& d = m_.dma[o >> 4];
        switch (o >> 2 & 3) {
            case 0: return d.end;
            case 1: return d.tam | (uint32_t)d.blocos << 16;
            default: return d.ctl;
        }
    }
    void esc_dma(uint32_t o, uint32_t v) {
        if (o >= 0x70) {
            if (o == 0x70) m_.dpcr = v;
            if (o == 0x74) {
                m_.dicr = (v & 0x00FF803F) | (m_.dicr & ~v & 0x7F000000);
                linha_dma();
            }
        } else {
            const int k = (int)(o >> 4);
            CanalDma& d = m_.dma[k];
            switch (o >> 2 & 3) {
                case 0: d.end = v & 0xFFFFFF; break;
                case 1: d.tam = (uint16_t)v, d.blocos = (uint16_t)(v >> 16); break;
                default:
                    d.ctl = k == DmaOtc ? (v & 0x51000000) | 2 : v & 0x71770703;
                    d.livre = 0;
            }
        }
        m_.ver_dma = 1;
        parar();
    }

    // ---- barramento (tudo que não é RAM nem a memória rápida)
    uint32_t ler(uint32_t e, uint32_t larg) {
        const uint32_t masc = larg == 32 ? ~0u : (1u << larg) - 1, nb = larg / 8;
        if (e >= 0x1FC00000 && e < 0x1FC80000) {
            c_.ctx.ciclos += 6 * nb;
            uint32_t v = 0;
            std::memcpy(&v, bios_ + (e & 0x7FFFF), nb);
            return v;
        }
        if ((e & ~0xFFFu) != 0x1F801000) {
            if (e >= 0x1F000000 && e < 0x1F801000) c_.ctx.ciclos += 6 * nb;
            if (e == 0x1FFE0130) return m_.cache;
            return ~0u & masc;
        }
        const uint32_t o = e & 0xFFC, s = (e & 3) * 8;
        const uint64_t t = agora();
        uint32_t v = 0;
        c_.ctx.ciclos += 2;
        if (o < 0x24) v = m_.mem[o >> 2] >> s;
        else if (o >= 0x40 && o < 0x60) {
            v = sio_.ler(e & 0x1E, t);
            if (larg == 32) v |= (e & 0x1F) == 0 ? 0 : sio_.ler((e & 0x1E) + 2, t) << 16;
            v >>= (e & 1) * 8;
        } else if (o == 0x60) v = m_.tam_ram >> s;
        else if (o == 0x70) andar(t), v = (uint32_t)irq_.estado >> s;
        else if (o == 0x74) v = (uint32_t)irq_.mascara >> s;
        else if (o >= 0x80 && o < 0x100) v = ler_dma(o - 0x80) >> s;
        else if (o >= 0x100 && o < 0x130) {
            gpu_.andar(t);
            tempos_.andar(t);
            v = tempos_.ler(o & 0x3F) >> s;
        } else if (o == 0x800) {
            c_.ctx.ciclos += 6 * nb - 2;
            for (uint32_t k = 0; k < nb; k++) v |= (uint32_t)cd_.ler((e & 3) == 2 ? 2 : (e & 3) + k, t) << (8 * k);
        } else if (o == 0x810) {
            gpu_.andar(t);
            v = gpu_.ler_gp0(t) >> s;
        } else if (o == 0x814) {
            gpu_.andar(t);
            v = gpu_.estado(t) >> s;
        } else if (o == 0x820 || o == 0x824) {
            v = mdec_.ler(o, t) >> s;
        } else if (o >= 0xC00 && o < 0xE80) {
            c_.ctx.ciclos += larg == 32 ? 34 : 15;
            andar_som(t);
            const uint32_t r = e & 0xFFE;
            v = r < 0xE00 ? spu_.ler(r - 0xC00) >> (e & 1) * 8 : 0;
            if (larg == 32) v |= r < 0xE00 ? (uint32_t)spu_.ler(r - 0xC00 + 2) << 16 : 0;
        }
        conferir();
        return v & masc;
    }

    void esc(uint32_t e, uint32_t v, uint32_t larg) {
        if ((e & ~0xFFFu) != 0x1F801000) {
            if (e == 0x1FFE0130) m_.cache = v;
            return;  // BIOS, expansão e, com o cache isolado, a RAM
        }
        const uint32_t o = e & 0xFFC, s = (e & 3) * 8;
        const uint64_t t = agora();
        const uint32_t w = v << s;  // nos registradores de 32 bits, o pedaço chega na posição dele
        if (o < 0x24) {
            m_.mem[o >> 2] = w;
        } else if (o >= 0x40 && o < 0x60) {
            sio_.escrever(e & 0x1E, (uint16_t)v, t);
            if (larg == 32 && (e & 0x1C)) sio_.escrever((e & 0x1E) + 2, (uint16_t)(v >> 16), t);
            parar();
        } else if (o == 0x60) {
            m_.tam_ram = w;
        } else if (o == 0x70) {
            andar(t);
            irq_.estado &= (uint16_t)w;
            parar();
        } else if (o == 0x74) {
            irq_.mascara = (uint16_t)(w & 0x7FF);
            parar();
        } else if (o >= 0x80 && o < 0x100) {
            esc_dma(o - 0x80, w);
        } else if (o >= 0x100 && o < 0x130) {
            gpu_.andar(t);
            tempos_.andar(t);
            tempos_.escrever(o & 0x3F, w);
            parar();
        } else if (o == 0x800) {
            for (uint32_t k = 0; k < larg / 8; k++) cd_.escrever((e & 3) + k, (uint8_t)(v >> (8 * k)), t);
            m_.ver_dma = 1;
            parar();
        } else if (o == 0x810) {
            gpu_.andar(t);
            gpu_.gp0(w, t);
        } else if (o == 0x814) {
            gpu_.andar(t);
            tempos_.andar(t);
            gpu_.gp1(w, t);
            m_.ver_dma = 1;
            parar();
        } else if (o == 0x820 || o == 0x824) {
            mdec_.escrever(o, w, t);
            m_.ver_dma = 1;
            parar();
        } else if (o >= 0xC00 && o < 0xE00) {
            if (larg == 8 && (e & 1)) return;
            andar_som(t);
            const uint32_t r = (e & 0xFFE) - 0xC00;
            spu_.escrever(r, (uint16_t)v);
            if (larg == 32) spu_.escrever(r + 2, (uint16_t)(v >> 16));
            if (r >= 0x1A0 && r < 0x1B0) m_.ver_dma = 1, parar();
        }
        conferir();
    }
    // A interrupção pedida mudou: a CPU só pode saber disso entre fatias.
    void conferir() {
        if (irq_.pendente() != (c_.ctx.regs[mips::CAUSE] >> 10 & 1)) parar();
    }

    std::string pasta_bios_, opcao_bios_ = "auto", nome_bios_, texto_;
    char regiao_ = 'A';
    bool intro_ = true, tty_ = false, aberto_ = false;
    bool isolar_ = false, isolada_ = false;  // pedida e aplicada
    std::vector<uint8_t> exe_;
    std::string caminho_;
    uint32_t pagina_dma_ = ~0u;

    CpuTraduzida c_;
    mips::Tradutor trad_;
    mips::Interpretador ref_;
    mips::Ganchos ganchos_;
    mips::Gte gte_{};
    uint32_t base_ = 0;
    Maquina m_{};

    ps1::Irq irq_;
    ps1::Gpu gpu_{irq_, tempos_};
    ps1::Tempos tempos_{irq_, gpu_};
    ps1::Mdec mdec_;
    ps1::Cdrom cd_{irq_};
    ps1::Disco novo_;              // o disco que entra quando a tampa fechar (D-387)
    int tampa_ = 0;                // quadros até lá
    ps1::Spu spu_{irq_, cd_};
    ps1::Sio sio_{irq_};

    alignas(4096) uint8_t ram_[2 * 1024 * 1024] = {};
    alignas(4096) uint8_t rapida_[4096] = {};  // memória rápida: 1 KB; o resto da página não existe no console
    alignas(4096) uint8_t bios_[512 * 1024] = {};
};

}  // namespace

std::unique_ptr<Core> criar_nucleo_ps1(const std::string& pasta_bios) { return std::make_unique<NucleoPs1>(pasta_bios); }
// Testes: os 1024 × 512 pontos da VRAM de um núcleo criado aqui.
const uint16_t* vram_ps1(const Core& c) { return static_cast<const NucleoPs1&>(c).vram(); }

}  // namespace rhemu
