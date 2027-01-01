// RH-Emu — núcleo do Dreamcast (Prompt 5, D-129 a D-132): o SH-4 e o ARM7 do som pelo tradutor, na mesma máquina. Os
// registradores seguem o MAME (sega/powervr2.cpp, sound/aica.cpp, sega/gdrom.cpp e sega/maple-dc.cpp, BSD-3) e a documentação
// pública; o vídeo, a BIOS e o disco são nossos (src/core/dc).
//
// O tempo é contado em ciclos do SH-4 (200 MHz). O SH-4 anda até o próximo evento, no máximo uma amostra de som por vez; o
// ARM7 anda no fim de cada amostra. DMA e interrupções acontecem entre fatias. O jogo começa direto do disco, sem o menu.
//
// BIOS: sempre a nossa (dc/bios). Do dono, em bios/, só entram a fonte de dc_boot.bin e os ajustes de dc_flash.bin.
// Opções (além das de cpu_traduzida.hpp): bios = auto | livre; cabo = auto | vga | tv; video3d = auto | placa | processador;
// video_thread = 1 | 0 (D-405); video_desenho = 0 (só para medir: nada é desenhado);
// idioma = 0 a 5; regiao = auto | j | u | e; serial = 1 (guarda o que o programa escreve na porta serial; testes).
#include <algorithm>
#include <array>
#include <cstring>
#include <ctime>
#include <map>
#include <memory>

#include "arm/interpretador.hpp"
#include "arm/tradutor.hpp"
#include "cpu_traduzida.hpp"
#include "g3d/fila_video.hpp"
#include "dc/aica.hpp"
#include "dc/bios_livre.hpp"
#include "dc/disco.hpp"
#include "dc/leitor_gd.hpp"
#include "dc/maple.hpp"
#include "dc/pvr.hpp"
#include "rhemu/util.hpp"
#include "sh/interpretador.hpp"
#include "sh/tradutor.hpp"

namespace rhemu {

namespace {
using namespace dc;

constexpr uint64_t kNunca = ~0ull, kHz = 200'000'000;
constexpr uint32_t kRam = 0x1000000, kSomRam = Aica::kRam, kPorta = 0x005F0000;

constexpr uint32_t kArmPorAmostra = 160;    // a memória do som deixa o ARM7 perto de 7 milhões de ciclos por segundo

// SB_ISTNRM
enum Irq : uint32_t {
    IrqVideo = 1, IrqIsp = 2, IrqTsp = 4, IrqVIn = 8, IrqVOut = 0x10, IrqH = 0x20, IrqYuv = 0x40, IrqPvr = 0x800, IrqMaple = 0x1000, IrqMapleV = 0x2000,
    IrqGd = 0x4000, IrqAica = 0x8000, IrqCh2 = 0x80000, IrqSort = 0x100000,
};
constexpr uint32_t kFimLista[5] = {0x80, 0x100, 0x200, 0x400, 0x200000};

class NucleoDc final : public NucleoTraduzido {
public:
    explicit NucleoDc(std::string pasta_bios) : pasta_bios_(std::move(pasta_bios)) {
        jit::Mapa& m = sh_.mapa;
        m.preparar(32, 12);
        m.chip = this;
        m.chip_ler = [](void* p, uint32_t e) -> uint32_t { return static_cast<NucleoDc*>(p)->ler(e, 8); };
        m.chip_esc = [](void* p, uint32_t e, uint32_t v) { static_cast<NucleoDc*>(p)->esc(e, v & 0xFF, 8); };
        m.chip_ler_larg = [](void* p, uint32_t e, uint32_t l) -> uint32_t { return static_cast<NucleoDc*>(p)->ler(e, l); };
        m.chip_esc_larg = [](void* p, uint32_t e, uint32_t v, uint32_t l) { static_cast<NucleoDc*>(p)->esc(e, v, l); };
        // Leituras sem efeito, paradas até o próximo evento (D-246): Holly, PowerVR (o SPG_STATUS diz até quando), DMA, pedidos de
        // interrupção e os estouros dos contadores. Fora: a contagem deles, o relógio, o AICA, os pinos e as portas da BIOS.
        m.espera = true;
        const uint32_t kFis = 0x1FFFFFFF;
        m.fixas = {{0x005F6800, 0x005F6A00, kFis}, {0x005F6C00, 0x005F6D00, kFis}, {0x005F7000, 0x005F7100, kFis}, {0x005F7400, 0x005F7500, kFis},
                   {0x005F7800, 0x005F7900, kFis}, {0x005F7C00, 0x005F7D00, kFis}, {0x005F8000, 0x005F8000 + RSpgEstado, kFis},
                   {0x005F8000 + RSpgEstado, 0x005F8004 + RSpgEstado, kFis, true}, {0x005F8004 + RSpgEstado, 0x005FA000, kFis},
                   {0xFF000000, 0xFF000048}, {0xFFA00000, 0xFFA00044}, {0xFFD00000, 0xFFD00010}, {0xFFD80000, 0xFFD80008},
                   {0xFFD80010, 0xFFD80014}, {0xFFD8001C, 0xFFD80020}, {0xFFD80028, 0xFFD8002C}};
        m.vale = [](void* p, uint32_t) -> uint32_t { return static_cast<NucleoDc*>(p)->spg_vale(); };
        ram_.resize(kRam), som_ram_.resize(kSomRam), rom_.resize(0x200000), flash_.resize(0x20000);
        reg_.resize(0x2000 / 4);
        montar_mapa();
        jit::Mapa& a = arm_.mapa;
        a.preparar(24, 12);
        a.bits_pc = 32;
        a.chip = this;
        a.chip_ler = [](void* p, uint32_t e) -> uint32_t { return static_cast<NucleoDc*>(p)->arm_ler(e) >> (e & 3) * 8 & 0xFF; };
        a.chip_esc = [](void* p, uint32_t e, uint32_t v) { static_cast<NucleoDc*>(p)->arm_esc(e, (v & 0xFF) * 0x01010101u, 0xFFu << (e & 3) * 8); };
        a.chip_ler_larg = [](void* p, uint32_t e, uint32_t l) -> uint32_t { const uint32_t v = static_cast<NucleoDc*>(p)->arm_ler(e); return l == 32 ? v : v >> (e & 2) * 8 & 0xFFFF; };
        a.chip_esc_larg = [](void* p, uint32_t e, uint32_t v, uint32_t l) { static_cast<NucleoDc*>(p)->arm_esc(e, l == 32 ? v : v << (e & 2) * 8, l == 32 ? ~0u : 0xFFFFu << (e & 2) * 8); };
        for (uint32_t k = 0; k < 0x800000; k += kSomRam) a.ligar(k, kSomRam, som_ram_.data(), true, true);
        a.espera = true;   // só lendo a RAM: o AICA conta o tempo
        ref7_.mapa = &a;
        aica_.ligar(som_ram_.data());
        ganchos_.dono = this;
        ganchos_.trapa = [](void* p, uint32_t cod) { auto& n = *static_cast<NucleoDc*>(p); n.m_.tra = cod << 2, n.m_.expevt = 0x160; };
        ganchos_.mudou_sr = [](void* p) { auto& n = *static_cast<NucleoDc*>(p); if (n.tem_irq() || (n.mmu_ && n.privilegiado() != n.priv_mapa_)) n.parar(); };
        ganchos_.pc_errado = [](void* p, uint32_t pc) { static_cast<NucleoDc*>(p)->faltou(0xE0, 0x100, pc); };
        ganchos_.dormiu = [](void* p) { static_cast<NucleoDc*>(p)->sh_.exec->sair(); };
        ganchos_.parada = [](void* p, uint32_t i, uint32_t pc) { auto& n = *static_cast<NucleoDc*>(p); 
            if (n.erro_.empty()) n.erro_ = "instrução " + hexa(i) + " em " + hexa(pc); };
    }
    ~NucleoDc() override { descarregar_jogo(); }

    InfoNucleo info() const override { return {"dc", "RH-Emu v0.4 (SH-4 e ARM7 traduzidos, PowerVR2 e BIOS próprios, AICA do MAME)", "gdi|cue|chd|iso"}; }

    bool carregar_jogo(const std::string& caminho, std::string& erro) override {
        std::vector<uint8_t> ini, prog;
        Disco d;
        const bool elf = caminho.size() > 4 && caminho.compare(caminho.size() - 4, 4, ".elf") == 0;
        std::string pasta;
        if (elf) {   // programa livre solto (testes)
            if (!ler_arquivo(caminho, prog, erro)) return false;
            if (prog.size() < 64 || std::memcmp(prog.data(), "\177ELF", 4)) return erro = "o arquivo .elf não é um programa", false;
            pasta = jit::pasta_do_jogo("dc", "", prog.data(), prog.size());
        } else {
            if (!d.abrir(caminho, erro) || !ler_programa(d, ini, prog, erro)) return false;
            pasta = jit::pasta_do_jogo("dc", "", ini.data(), 0x100);
        }
        descarregar_jogo();
        serial_.clear();
        pasta_ = pasta;
        disco_ = std::move(d), ini_ = std::move(ini), prog_ = std::move(prog), elf_ = elf;
        escolher_regiao();
        abrir_bios();
        sh_.abrir_cache(op_, pasta, trad4_), arm_.abrir_cache(op_, pasta, trad7_);
        if (!maple_.formatada()) maple_.formatar();
        if (!op_.so_mapa) placa_nova();
        aberto_ = true;
        ligar_console();
        configurar();
        sh_.exec->precarregar(), arm_.exec->precarregar();
        return true;
    }
    // O começo do disco e o programa dele, pronto para a memória.
    static bool ler_programa(Disco& d, std::vector<uint8_t>& ini, std::vector<uint8_t>& prog, std::string& erro) {
        ini.resize(16 * 2048);
        for (uint32_t k = 0; k < 16; k++) if (!d.dados(d.base() + k, &ini[k * 2048])) return erro = "o disco não abriu (setor " + std::to_string(k) + ")", false;
        if (std::memcmp(ini.data(), "SEGA SEGAKATANA ", 16)) return erro = "o disco não parece um jogo de Dreamcast", false;
        std::string nome(reinterpret_cast<const char*>(&ini[0x60]), 16);
        while (!nome.empty() && (nome.back() == ' ' || !nome.back())) nome.pop_back();
        if (!d.arquivo(nome, prog)) return erro = "o disco não tem o programa " + nome, false;
        if (nome == "0WINCEOS.BIN") prog.erase(prog.begin(), prog.begin() + (std::ptrdiff_t)std::min<size_t>(2048, prog.size()));
        if (prog.empty() || prog.size() > kRam - 0x10000) return erro = "o programa do disco não cabe na memória", false;
        if (!d.gd()) desembaralhar(prog);
        return true;
    }
    void descarregar_jogo() override {
        novo_ = Disco(), tampa_ = 0;
        if (desenhando_) largar_desenho();
        fila_.ligar(false);
        sh_.fechar(), arm_.fechar();
        mmu_vista_ = false;
        if (mmu_) mmu_ = trad4_.mmu = ref4_.mmu = false, montar_mapa();
        maple_.vmu.assign(Maple::kVmu, 0);
        aberto_ = false;
    }

    InfoAV av() const override {
        InfoAV a;
        a.fps = fps();
        a.taxa_audio = 44100;
        a.largura = 640, a.altura = 480, a.largura_max = 1024, a.altura_max = 1024;
        a.proporcao = 4.0f / 3;
        return a;
    }

    unsigned portas() const override { return 2; }   // Prompt 4 (D-500)
    void vibracao(unsigned j, float& forte, float& fraco) override {   // Prompt 4 (D-504): o Puru Puru tem um motor
        forte = fraco = aberto_ && j < (unsigned)Maple::kPortas && maple_.com_puru ? maple_.puru[j].forca : 0.0f;
    }
    // Os botões do controle nos mesmos lugares. Os gatilhos são ZL e ZR (ou L e R): no Switch eles não têm meio curso, então valem o fim dele.
    void definir_entrada(const Entrada& en) override {
        for (int p = 0; p < Maple::kPortas; p++) {
            const EntradaJogador& j = en.jogador[p];
            const uint32_t b = sem_opostas(j.botoes);
            const auto t = [&](Botao x) { return b >> x & 1u; };
            Maple::Controle& c = maple_.c[p];
            c.botoes = (uint16_t)~(t(BotaoA) << 1 | t(BotaoB) << 2 | t(BotaoStart) << 3 | t(BotaoCima) << 4 | t(BotaoBaixo) << 5 | t(BotaoEsquerda) << 6 | t(BotaoDireita) << 7 | t(BotaoX) << 9 | t(BotaoY) << 10);
            c.lt = t(BotaoL) || t(BotaoL2) ? 255 : 0, c.rt = t(BotaoR) || t(BotaoR2) ? 255 : 0;
            const auto e = [](int16_t v) { return (uint8_t)std::clamp((v + 32768) >> 8, 0, 255); };
            c.x = e(j.analogico[0][0]), c.y = e(j.analogico[0][1]);
        }
    }

    // D-387: a troca de disco. Enquanto a conta corre, a tampa está aberta.
    bool por_disco(const std::string& caminho, std::string& erro, bool ja) override {
        Disco d;
        if (!aberto_ || elf_) return erro = "não há disco para trocar", false;
        if (!d.abrir(caminho, erro)) return false;
        novo_ = std::move(d);
        if (ja) return fechar_tampa(), true;
        disco_ = Disco(), cd_tem_ = ~0u;
        leitor_.abrir_tampa();
        if (Comando& g = m_.gd; g.estado == kAndando || g.estado == kSegue) g.erro = 2, g.resta = 0, g.estado = kCompleta, m_.t_gd = kNunca;
        ver_irq();
        tampa_ = kQuadrosTampa;
        return true;
    }
    void fechar_tampa() {
        tampa_ = 0;
        disco_ = std::move(novo_), novo_ = Disco(), cd_tem_ = ~0u;
        leitor_.fechar_tampa();
    }

    void rodar_quadro(Saida& sd) override {
        if (!aberto_) return;
        if (tampa_ && !--tampa_) fechar_tampa();
        maple_.andar_puru(17);   // Prompt 4 (D-504): o Puru Puru para sozinho no tempo que o jogo pediu
        {
            Medidor::Trecho t(medidor_, parte_cpu_);
            m_.quadro_pronto = 0;
            op_.ot.cpu.valer();
            while (!m_.quadro_pronto && !parou()) fatia();
            sh_.contar_quadro(), arm_.contar_quadro();
        }
        mostrar(sd);
        entregar_som(sd);
    }

    void reiniciar() override {
        if (!aberto_) return;
        largar_desenho();
        programa_do_leitor();
        ligar_console();
        sh_.exec->esquecer_tudo(), arm_.exec->esquecer_tudo();
    }

    bool salvar_estado(std::vector<uint8_t>& d) override {
        if (!aberto_) return false;
        largar_desenho();
        d.clear();
        const uint32_t cab[4] = {0x4344'4852, 2, sizeof m_, (uint32_t)sizeof aica_.e};
        por(d, cab, sizeof cab);
        por(d, sh_.ctx.regs + jit::kRegsEstado, 4 * kRegsSh2), por(d, &tlb_, sizeof tlb_), por(d, &leitor_.e, sizeof leitor_.e);   // v2: o resto dos registradores (XF), a MMU e o leitor
        for (CpuTraduzida* c : {&sh_, &arm_}) por(d, c->ctx.regs, 4 * jit::kRegsEstado), por(d, &c->ctx.pc, 4), por(d, &c->ctx.ciclos, 4);
        por(d, &m_, sizeof m_), por(d, &aica_.e, sizeof aica_.e), por(d, &maple_.e, sizeof maple_.e), por(d, maple_.vmu.data(), Maple::kVmu);
        for (const std::vector<uint8_t>* v : {&ram_, &som_ram_, &vram_.m, &flash_}) por(d, v->data(), v->size());
        por(d, reg_.data(), reg_.size() * 4);
        const uint32_t n = (uint32_t)listas_.size();
        por(d, &n, 4);
        for (const ListaTa& l : listas_) {
            const uint32_t t[3] = {l.base, (uint32_t)l.d.size(), (uint32_t)l.passadas.size()};
            por(d, t, sizeof t), por(d, l.d.data(), l.d.size() * 4), por(d, l.passadas.data(), l.passadas.size() * 4);
        }
        return true;
    }
    bool carregar_estado(std::span<const uint8_t> d) override {
        if (!aberto_) return false;
        const uint8_t *p = d.data(), *f = p + d.size();
        const auto tira = [&](void* q, size_t n) { if ((size_t)(f - p) < n) return false; if (n) std::memcpy(q, p, n); p += n; return true; };
        uint32_t cab[4];
        if (!tira(cab, sizeof cab) || cab[0] != 0x4344'4852 || cab[1] < 1 || cab[1] > 2 || cab[2] != sizeof m_ || cab[3] != sizeof aica_.e) return false;
        uint32_t resto[kRegsSh2] = {};   // os estados da v0.3 não têm
        Tlb tlb{};
        const auto leitor = std::make_unique<LeitorGd::Estado>();
        if (cab[1] == 2 && (!tira(resto, sizeof resto) || !tira(&tlb, sizeof tlb) || !tira(leitor.get(), sizeof *leitor) || leitor->pos + 1 >= sizeof leitor->buf || leitor->n > sizeof leitor->buf || leitor->np > (leitor->fase == LeitorGd::Pacote ? 10 : 12) || leitor->modo_de > 10 || (leitor->tam != 2048 && leitor->tam != 2340 && leitor->tam != 2352) || leitor->no_setor >= leitor->tam)) return false;
        const size_t fixo = 2 * (4 * jit::kRegsEstado + 8) + sizeof m_ + sizeof aica_.e + sizeof maple_.e + Maple::kVmu + ram_.size() + som_ram_.size() + vram_.m.size() + flash_.size() + reg_.size() * 4 + 4;
        if ((size_t)(f - p) < fixo) return false;
        // As listas primeiro: se algo não bater, nada muda.
        const uint8_t* ini = p;
        p += fixo - 4;
        uint32_t n = 0;
        std::vector<ListaTa> ls;
        if (!tira(&n, 4) || n > kMaxListas) return false;
        for (uint32_t k = 0; k < n; k++) {
            uint32_t t[3];
            if (!tira(t, sizeof t) || t[1] > (size_t)(f - p) / 4 || t[2] > 64) return false;
            ListaTa l;
            l.base = t[0], l.d.resize(t[1]), l.passadas.resize(t[2]);
            if (!tira(l.d.data(), (size_t)t[1] * 4) || !tira(l.passadas.data(), (size_t)t[2] * 4)) return false;
            for (uint32_t x : l.passadas) if (x > t[1]) return false;
            ls.push_back(std::move(l));
        }
        largar_desenho();
        if (tampa_) fechar_tampa();
        p = ini;
        listas_ = std::move(ls);
        for (CpuTraduzida* c : {&sh_, &arm_}) tira(c->ctx.regs, 4 * jit::kRegsEstado), tira(&c->ctx.pc, 4), tira(&c->ctx.ciclos, 4);
        std::memcpy(sh_.ctx.regs + jit::kRegsEstado, resto, sizeof resto), tlb_ = tlb;
        if (cab[1] == 2) leitor_.e = *leitor; else leitor_.ligar();
        const bool tampa = leitor_.e.aberta;   // salvo no meio de uma troca: ela acaba aqui
        sh_.ctx.fp_modo = sh::modo_fp(sh_.ctx.regs[sh::FPSCR]);
        tira(&m_, sizeof m_), tira(&aica_.e, sizeof aica_.e), tira(&maple_.e, sizeof maple_.e), tira(maple_.vmu.data(), Maple::kVmu);
        for (std::vector<uint8_t>* v : {&ram_, &som_ram_, &vram_.m, &flash_}) tira(v->data(), v->size());
        tira(reg_.data(), reg_.size() * 4);
        if (tampa) leitor_.fechar_tampa();
        cd_tem_ = ~0u;
        aica_.refazer(), vram_.sujar_tudo();
        op_.ot.pulo.esquecer();
        som_.clear();
        if ((m_.mmucr & 1) != mmu_) trocar_mmu();
        else if (mmu_) remapear();
        sh_.exec->esquecer_tudo(), arm_.exec->esquecer_tudo();
        return true;
    }

    std::vector<TrechoMemoria> memoria_conquistas() override { return aberto_ ? std::vector<TrechoMemoria>{{0, kRam, ram_.data()}} : std::vector<TrechoMemoria>{}; }
    std::span<uint8_t> memoria_save() override { return aberto_ ? std::span<uint8_t>(maple_.vmu) : std::span<uint8_t>(); }

    void definir_opcao(const std::string& k, const std::string& v) override {
        bool refazer = false;
        if (op_.definir(k, v, refazer)) {
            if (refazer && aberto_) largar_desenho(), configurar();
            LeitorGd::rapido = op_.ot.disco;
        } else if (k == "bios") opcao_bios_ = v;
        else if (k == "cabo") cabo_ = v;
        else if (k == "puru") maple_.com_puru = v == "1", maple_.puru[0] = maple_.puru[1] = {};   // Prompt 4 (D-504)
        else if (k == "regiao") opcao_regiao_ = v;
        else if (k == "serial") guardar_serial_ = v == "1";
        else if (k == "idioma") idioma_ = (uint32_t)std::strtoul(v.c_str(), nullptr, 10) % 6;
        else if (k == "video3d") {
            const bool q = v != "processador";
            if (q != quer_placa_) { quer_placa_ = q; if (aberto_) largar_desenho(), placa_nova(); }
        } else if (k == "video_thread") {   // D-405: 0 = o PowerVR2 desenha na mesma thread da CPU
            video_thread_ = v != "0";
            if (aberto_ && !op_.so_mapa) largar_desenho(), vram_.sujar_tudo(), fila_.ligar(video_thread_);
        } else if (k == "video_desenho") {  // só para medir: 0 = nada é desenhado
            largar_desenho(), fila_.soltar(v == "0");
        }
    }

    void partes_de_codigo(std::vector<jit::ParteCodigo>& v) override {
        if (!aberto_ || sh_.arquivo.empty()) return;
        jit::ParteCodigo p = sh_.parte("SH-4", trad4_);
        p.opcoes.so_rom = false;   // o programa principal já está na RAM
        const uint32_t ini = elf_ ? sh_.ctx.pc & 0x8FFFFFFF : 0x8C010000u, fim = std::min<uint32_t>(0x8D000000u, elf_ ? fim_elf_ : ini + (uint32_t)prog_.size());
        p.opcoes.faixas = {{ini, fim}};
        p.entradas = {ini};
        // Funções: endereços guardados no programa que apontam para dentro dele, e o começo "mov.l r14,@-r15".
        for (uint32_t a = ini; a + 4 <= fim; a += 4) {
            uint32_t x;
            std::memcpy(&x, &ram_[a & (kRam - 1)], 4);
            if (x >= ini && x + 2 <= fim && !(x & 1)) {
                uint16_t i;
                std::memcpy(&i, &ram_[x & (kRam - 1)], 2);
                if (i == 0x2FE6 || i == 0x4F22 || i == 0x2FD6 || i == 0x2F86) p.entradas.push_back(x);
            }
        }
        v.push_back(std::move(p));
    }

    std::string status() const override {
        if (!aberto_) return {};
        fila_.esperar();   // o nome de quem desenha pode mudar na outra thread
        std::string s = "BIOS: " + texto_bios_ + "; vídeo: " + (des_ ? des_->nome() : "desligado") + ", cabo " + (m_.vga ? "VGA" : "de TV") + "; " + fila_.texto() + "\n";
        if (!erro_.empty()) s += "Aviso: " + erro_ + "\n";
        if (guardar_serial_) s += "Serial: " + serial_ + "\n";
        return s + "SH-4: " + sh_.status() + "ARM7: " + arm_.status();
    }
    std::string parada() const override {
        for (const CpuTraduzida* c : {&sh_, &arm_}) if (aberto_ && c->exec && c->exec->diferenca()) return c->exec->relatorio();
        return {};
    }

private:
    static constexpr uint32_t kMaxListas = 8;
    struct Timer { uint64_t t0; uint32_t cor, cnt; uint16_t cr; };
    struct Dma4 { uint32_t sar, dar, tcr, chcr; };
    struct Comando { uint32_t id, cmd, p[4], estado, feito, resta, para, erro; };
    struct Maquina {
        uint64_t t, t_linha, t_amostra, t_desenho, t_gd, t_dma[6];
        uint32_t ciclos_linha, amostra_resto, dma_irq[6];
        uint32_t linha, campo, hblank, quadro_pronto, vga;
        uint32_t istnrm, isterr, iml[9], pdt[2], g2dt[2];
        uint32_t sq[2][8], qacr[2], ccr, tra, expevt, intevt, mmucr, pteh, ptel, ttb, tea;
        uint8_t ocram[0x2000];
        Dma4 dma[4];
        uint32_t dmaor, tocr_tstr;
        Timer tmu[3];
        uint16_t ipr[4], bsc[32], scif[16];
        uint32_t bsc32[16], pdtra, pctra;
        uint32_t sb[0x800 / 4], g1[0x100 / 4], g2[0x100 / 4], pd[0x100 / 4], mp[0x100 / 4], c2d[0x100 / 4];
        // TA: o comando que está no meio
        uint32_t ta_lista, ta_tipo, ta_meio, ta_atual;
        uint32_t yuv_x, yuv_y, yuv_n;
        uint8_t yuv[512];
        // disco e BIOS
        Comando gd;
        uint32_t gd_id, gd_modo[4], gd_setor[4], volta_dma, volta_dma_arg, volta_pio, volta_pio_arg, chamar, chamar_arg, resposta, porta[16];
        uint32_t cd_toca, cd_fad, cd_ini, cd_fim, cd_voltas, cd_pos;
        uint32_t rtc;
        uint8_t reiniciar, escrito;
    };
    static constexpr uint32_t kRegsSh2 = sh::PCX + 1 - jit::kRegsEstado;
    struct Tlb { struct Entrada { uint32_t alto, baixo; } e[64]; uint32_t ptea; };   // alto: VPN e ASID; baixo: como o PTEL
    struct Falta { bool tem; uint32_t cod, desl, end; };
    static void por(std::vector<uint8_t>& d, const void* p, size_t n) { const auto* b = static_cast<const uint8_t*>(p); d.insert(d.end(), b, b + n); }
    static std::string hexa(uint32_t v) { char b[16]; std::snprintf(b, sizeof b, "%08X", v); return b; }
    uint32_t& reg(uint32_t o) { return reg_[o >> 2]; }
    uint32_t reg(uint32_t o) const { return reg_[o >> 2]; }
    uint32_t r32(uint32_t e) const { uint32_t v; std::memcpy(&v, &ram_[e & (kRam - 4)], 4); return v; }
    void na_ram(uint32_t e, const void* d, uint32_t n) {   // até 2 KB
        const auto* b = static_cast<const uint8_t*>(d);
        for (uint32_t k; n; n -= k, e += k, b += k) {
            e &= kRam - 1, k = std::min(n, 4096 - (e & 4095));
            if (sh_.exec) sh_.exec->escrever_fora(ram_.data(), e, b, k);
            else std::memcpy(&ram_[e], b, k);
        }
    }
    void e32(uint32_t e, uint32_t v) { na_ram(e & ~3u, &v, 4); }

    // ------------------------------------------------------------ começo
    // O programa de um CD comum vem embaralhado em fatias de 32 bytes.
    static void desembaralhar(std::vector<uint8_t>& p) {
        std::vector<uint8_t> d(p.size());
        uint32_t semente = (uint32_t)p.size() & 0xFFFF;
        const auto sorte = [&] { semente = (semente * 2109 + 9273) & 0x7FFF; return (semente + 0xC000) & 0xFFFF; };
        size_t de = 0, o = 0;
        std::vector<uint32_t> idx;
        for (size_t bloco = 2048 * 1024; bloco >= 32; bloco >>= 1) while (p.size() - o >= bloco) {
            const uint32_t n = (uint32_t)(bloco / 32);
            idx.resize(n);
            for (uint32_t k = 0; k < n; k++) idx[k] = k;
            for (uint32_t k = n; k-- > 0;) {
                const uint32_t x = (uint32_t)(((uint64_t)sorte() * k) >> 16);
                std::swap(idx[k], idx[x]);
                std::memcpy(&d[o + 32 * idx[k]], &p[de], 32), de += 32;
            }
            o += bloco;
        }
        std::memcpy(d.data() + o, p.data() + de, p.size() - o);
        p.swap(d);
    }
    void escolher_regiao() {
        regiao_ = 1;
        if (!elf_) {
            const std::string a(reinterpret_cast<const char*>(&ini_[0x30]), 8);
            regiao_ = a.find('U') != a.npos ? 1 : a.find('J') != a.npos ? 0 : a.find('E') != a.npos ? 2 : 1;
        }
        if (opcao_regiao_ == "j") regiao_ = 0;
        else if (opcao_regiao_ == "u") regiao_ = 1;
        else if (opcao_regiao_ == "e") regiao_ = 2;
    }
    void abrir_bios() {
        texto_bios_ = "livre (RH-Emu)";
        std::fill(rom_.begin(), rom_.end(), 0), std::fill(flash_.begin(), flash_.end(), 0xFF);
        std::vector<uint8_t> b;
        std::string er;
        bool fonte = false;
        const auto le = [&](std::initializer_list<const char*> nomes, size_t tam) {
            if (opcao_bios_ == "livre") return false;
            for (const char* n : nomes) if (ler_arquivo(pasta_bios_ + "/" + n, b, er) && b.size() == tam) return true;
            return false;
        };
        if (le({"dc_boot.bin", "dc/dc_boot.bin"}, 0x200000)) std::copy(b.begin() + 0x100000, b.begin() + 0x1A0000, rom_.begin() + 0x100000), fonte = true, texto_bios_ += ", fonte do dono";
        if (!fonte) desenhar_fonte();
        std::memcpy(rom_.data(), kBiosSh4, sizeof kBiosSh4);
        bool ajustes = false;
        if (le({"dc_flash.bin", "dc/dc_flash.bin"}, 0x20000)) flash_ = b, ajustes = true, texto_bios_ += ", ajustes do dono";
        // Fábrica: país, idioma e padrão de TV.
        static const char kFabrica[] = "00000Dreamcast  ";
        const uint32_t idioma = regiao_ == 0 ? 0 : idioma_;
        if (!ajustes) std::memcpy(&flash_[0x1A000], kFabrica, 16), std::memcpy(&flash_[0x1A0A0], kFabrica, 16);
        for (uint32_t o : {0x1A000u, 0x1A0A0u}) flash_[o + 2] = (uint8_t)('0' + regiao_), flash_[o + 3] = (uint8_t)('0' + idioma), flash_[o + 4] = (uint8_t)(regiao_ == 2 ? '1' : '0');
        if (ajustes) return;
        for (uint32_t o : {0x1C000u, 0x10000u, 0u}) std::memcpy(&flash_[o], "KATANA_FLASH____", 16);
        for (uint32_t k = 0; k < 8; k++) flash_[0x1A056 + k] = (uint8_t)(0x31 + k);   // o "número" deste console: sempre o mesmo
        uint8_t* s = &flash_[0x1C040];   // bloco 5: data, idioma, som estéreo e começo automático
        std::memset(s, 0, 64);
        s[0] = 5, s[6] = 0, s[7] = (uint8_t)idioma, s[8] = 0, s[9] = 0;
        uint32_t c = 0xFFFF;
        for (int k = 0; k < 62; k++) { c ^= (uint32_t)s[k] << 8; for (int j = 0; j < 8; j++) c = c & 0x8000 ? c << 1 ^ 0x1021 : c << 1; }
        c = ~c, s[62] = (uint8_t)c, s[63] = (uint8_t)(c >> 8);
        flash_[0x1C000 + 0x4000 - 64] = 0x7F;   // o mapa dos blocos usados
    }
    // A fonte da ROM: letras de 12 × 24, um bit por ponto; os ideogramas ficam em branco.
    void desenhar_fonte() {
        for (uint32_t n = 0; n < 192; n++) {
            uint8_t* d = &rom_[0x100020 + n * 36];
            for (uint32_t y = 0; y < 24; y++) for (uint32_t x = 0; x < 12; x++)
                if (kFonteDc[n][y / 3] >> (x * 2 / 3) & 1) { const uint32_t b = y * 12 + x; d[b >> 3] |= (uint8_t)(0x80 >> (b & 7)); }
        }
    }
    void placa_nova() {
        des_ = quer_placa_ ? pvr_placa() : nullptr;
        if (!des_) des_ = pvr_software();
        vram_.sujar_tudo();
        fila_.ligar(video_thread_);
    }
    void configurar() {
        sh_.criar(op_, trad4_, ref4_, 48u << 20), arm_.criar(op_, trad7_, ref7_, 8u << 20);
    }
    double fps() const {
        const double linhas = (reg(RSpgCarga) >> 16 & 0x3FF) + 1;
        return aberto_ ? (double)kHz / (linhas * m_.ciclos_linha) : 59.94;
    }

    void programa_do_leitor() {   // ao reiniciar, vale o disco que está no leitor (D-387)
        if (tampa_) fechar_tampa();
        if (discos() < 2 || elf_) return;
        std::vector<uint8_t> ini, prog;
        std::string e;
        if (ler_programa(disco_, ini, prog, e)) ini_ = std::move(ini), prog_ = std::move(prog);
        else anotar("Reiniciar: %s; volta o programa do disco de antes", e.c_str());
    }
    void ligar_console() {
        m_ = Maquina{}, tlb_ = Tlb{}, falta_ = Falta{};
        erro_.clear(), som_.clear(), listas_.clear();
        std::fill(ram_.begin(), ram_.end(), 0), std::fill(som_ram_.begin(), som_ram_.end(), 0), std::fill(vram_.m.begin(), vram_.m.end(), 0), std::fill(reg_.begin(), reg_.end(), 0u);
        vram_.sujar_tudo();
        aica_.reiniciar(), leitor_.ligar();
        maple_.e = {};
        m_.t_desenho = m_.t_gd = kNunca;
        for (uint64_t& t : m_.t_dma) t = kNunca;
        m_.vga = cabo_ == "vga" || (cabo_ != "tv" && !elf_ && ini_[0x3D] == '1');
        for (Timer& x : m_.tmu) x.cor = x.cnt = 0xFFFFFFFF;
        m_.rtc = 0x5BFC8900u + 86400u * 365 * 25;
        if (const std::time_t a = std::time(nullptr); a > 0) m_.rtc = (uint32_t)a + 631152000u;   // desde 1950

        // O vídeo e os chips como a BIOS deixa.
        reg(RId) = 0x17FD11DB, reg(RRevisao) = 0x11;
        const bool pal = regiao_ == 2 && !m_.vga;
        reg(RFbLer) = m_.vga ? 0x0080000D : 0x0000000D;
        reg(RFbEsc) = 6, reg(RFbPasso) = 0x140;
        reg(RFbSof1) = 0x200000, reg(RFbSof2) = 0x200000 + (m_.vga ? 0 : 1280);
        reg(RFbTam) = m_.vga ? 1u << 20 | 479u << 10 | 319 : 321u << 20 | 239u << 10 | 319;
        reg(RFbLer) = (reg(RFbLer) & ~0xCu) | 4;
        reg(RSpgCarga) = pal ? 624u << 16 | 863 : 524u << 16 | 857;
        reg(RSpgCtrl) = m_.vga ? 0x100 : pal ? 0x190 : 0x150;
        reg(RSpgH) = m_.vga ? 0x007E0345 : pal ? 0x008D034B : 0x007E0345, reg(RSpgV) = m_.vga ? 0x00280208 : pal ? 0x002C026C : 0x00240204;
        reg(RIntV) = m_.vga ? 0x00150208 : pal ? 0x00150136 : 0x00150104, reg(RIntH) = 0x03450000;
        reg(RSpgLarg) = 0x03F1933F, reg(RVoCtrl) = 0x00160000, reg(RVoX) = 0xA8, reg(RVoY) = m_.vga ? 0x00280028 : 0x00120012;
        reg(REscala) = 0x400, reg(RCorteX) = 639u << 16, reg(RCorteY) = 479u << 16, reg(RSombra) = 1, reg(RFpuCfg) = 0x0027DF77, reg(RMeio) = 7;
        reg(RPerp) = 0x3F800000, reg(RCull) = 0x3F800000, reg(RSpanSort) = 0x101, reg(RLimMax) = 0xFFFFFFFF, reg(RFeed) = 0x00402000, reg(0x0A0) = 0x20, reg(0x0A8) = 0x15D1C951, reg(0x110) = 0x0000001F;
        mudar_video();
        m_.sb[0x9C / 4] = 0;
        m_.ta_lista = ~0u;
        m_.pctra = 0x000A03F0;
        m_.bsc[0] = 0;
        m_.gd_modo[0] = 0, m_.gd_modo[1] = 0xB4, m_.gd_modo[2] = 0x19, m_.gd_modo[3] = 8;
        m_.gd_setor[1] = 8192, m_.gd_setor[2] = 2048;
        m_.scif[2] = 0x60;

        // A área do sistema.
        std::memcpy(&ram_[0x1000], kBiosSh4, sizeof kBiosSh4);
        static constexpr struct { uint32_t v; uint32_t n; } kVet[] = {{0xB0, 0}, {0xB4, 1}, {0xB8, 2}, {0xBC, 3}, {0xC0, 3}, {0xE0, 4}};
        for (const auto& x : kVet) e32(x.v, 0x8C001020 + 16 * x.n);
        for (uint32_t o : {0x100u, 0x400u, 0x600u}) e32(o, 0x0009002B);
        std::memcpy(&ram_[0x68], &flash_[0x1A056], 8), std::memcpy(&ram_[0x70], &flash_[0x1A000], 5), std::memcpy(&ram_[0x78], &flash_[0x1C046], 8);
        e32(0x10F0, 0);
        e32(0x2C, elf_ ? 0x16 : disco_.tipo() == 0x80 ? 0x16 : 0x0);

        uint32_t pc = 0xAC008300;
        if (elf_) pc = carregar_elf();
        else std::memcpy(&ram_[0x8000], ini_.data(), ini_.size()), std::memcpy(&ram_[0x10000], prog_.data(), prog_.size());
        jit::Contexto& c = sh_.ctx;
        sh::reiniciar(c, pc, sh::Modelo::Sh4);
        c.regs[15] = 0x8D000000;
        sh::por_sr(c, 0x400000F1, sh::Modelo::Sh4);
        c.regs[sh::GBR] = c.regs[sh::VBR] = 0x8C000000, c.regs[sh::DBR] = 0x8C000010, c.regs[sh::SSR] = 0x40000001, c.regs[sh::SPC] = 0x8C000776, c.regs[sh::PR] = 0xAC00043C;
        c.usuario = &ganchos_;
        c.ciclos = 0;
        m_.dmaor = 0x8201;
        // A BIOS deixa o AICA com os avisos do ARM ligados e com os níveis dos timers; há programas que contam com isso.
        aica_.esc(0x289C, 0x48), aica_.esc(0x28A8, 0x18), aica_.esc(0x28AC, 0x50), aica_.esc(0x28B0, 0x08);
        reiniciar_arm();
    }
    void reiniciar_arm() {
        jit::Contexto& a = arm_.ctx;
        arm::reiniciar(a, 0, false);
        a.regs[arm::EM_BIOS] = 0;
        a.ciclos = 0;
        std::memset(a.espera, 0, sizeof a.espera);
    }
    uint32_t carregar_elf() {
        const auto u32 = [&](size_t o) { uint32_t v = 0; if (o + 4 <= prog_.size()) std::memcpy(&v, &prog_[o], 4); return v; };
        const auto u16 = [&](size_t o) { return u32(o) & 0xFFFF; };
        const uint32_t ph = u32(28), n = u16(44), tam = u16(42);
        fim_elf_ = 0;
        for (uint32_t k = 0; k < n; k++) {
            const size_t o = ph + (size_t)k * tam;
            if (u32(o) != 1) continue;
            const uint32_t de = u32(o + 4), para = u32(o + 8), nb = u32(o + 16);
            if ((size_t)de + nb > prog_.size() || (para >> 24 & 0x1F) != 0x0C || (para & (kRam - 1)) + nb > kRam) continue;
            std::memcpy(&ram_[para & (kRam - 1)], &prog_[de], nb);
            fim_elf_ = std::max(fim_elf_, para + nb);
        }
        return u32(24);
    }

    // ------------------------------------------------------------ tempo e interrupções
    uint64_t agora() const { return m_.t + op_.ot.cpu.tempo(sh_.ctx.ciclos); }   // D-477
    void parar() { if (sh_.exec) sh_.exec->sair(), sh_.ctx.regs[jit::kRegCodigoEscrito] = 1; }
    bool parou() const { return sh_.exec->diferenca() || arm_.exec->diferenca(); }
    void pedir(uint32_t i) { m_.istnrm |= i; gatilhos(i); }
    // As interrupções também podem começar uma DMA do PowerVR ou da G2.
    void gatilhos(uint32_t i) {
        if ((m_.pdt[0] & i) && (m_.pd[0x14 / 4] & 1) && m_.pd[0x10 / 4] == 1) dma_pvr();
        if (m_.g2dt[0] & i) for (uint32_t c = 0; c < 4; c++) if ((m_.g2[(c * 0x20 + 0x14) / 4] & 1) && (m_.g2[(c * 0x20 + 0x10) / 4] & 3) == 2) dma_g2(c);
    }
    uint32_t istext() const { return (aica_.irq_sh4() ? 2 : 0) | (leitor_.irq() ? 1 : 0); }
    // O pedido mais alto que passa da máscara do SR; devolve o código (INTEVT) ou 0.
    uint32_t irq_pendente(uint32_t& nivel) const {
        uint32_t cod = 0;
        nivel = 0;
        const auto ve = [&](uint32_t n, uint32_t c) { if (n > nivel) nivel = n, cod = c; };
        const uint32_t ext = istext();
        for (uint32_t k = 0; k < 3; k++) if ((m_.istnrm & m_.iml[k * 3]) | (ext & m_.iml[k * 3 + 1]) | (m_.isterr & m_.iml[k * 3 + 2])) ve(2 + 2 * k, 0x3A0 - 0x40 * k);
        for (uint32_t k = 0; k < 3; k++) if ((m_.tmu[k].cr & 0x120) == 0x120) ve(m_.ipr[0] >> (12 - 4 * k) & 15, 0x400 + 0x20 * k);
        for (uint32_t k = 0; k < 4; k++) if ((m_.dma[k].chcr & 6) == 6) ve(m_.ipr[2] >> 8 & 15, 0x640 + 0x20 * k);
        if ((m_.scif[1] & 0x80) && (m_.scif[2] & 0x20)) ve(m_.ipr[2] >> 4 & 15, 0x760);
        return cod;
    }
    bool tem_irq() const {
        uint32_t n;
        const uint32_t sr = sh_.ctx.regs[sh::SR];
        return !(sr & sh::kSrBL) && irq_pendente(n) && n > (sr >> 4 & 15);
    }
    // No meio de uma fatia: se o pedido já vale, a fatia acaba.
    void ver_irq() { if (tem_irq()) parar(); }

    void fatia() {
        if ((m_.mmucr & 1) != mmu_) trocar_mmu();
        else if (mmu_ && privilegiado() != priv_mapa_) remapear();
        uint64_t ev = m_.t_amostra;
        ev = std::min({ev, m_.t_linha, m_.t_desenho, m_.t_gd, leitor_.proximo()});
        for (uint64_t t : m_.t_dma) ev = std::min(ev, t);
        for (int k = 0; k < 3; k++) ev = std::min(ev, estouro(k));
        if (falta_tempo_ && t_comeco_ + kDesenhoMin < ev) acertar_tempo(), ev = std::min(ev, m_.t_desenho);
        const uint32_t alvo = (uint32_t)op_.ot.cpu.ciclos((uint64_t)std::clamp<int64_t>((int64_t)(ev - m_.t), 1, 100000));
        jit::Contexto& c = sh_.ctx;
        uint32_t n = 0;
        if (const uint32_t cod = c.regs[sh::ATRASO] ? 0 : irq_pendente(n)) {   // nunca entre um desvio e a instrução de atraso dele
            const uint32_t sr = c.regs[sh::SR];
            if (!(sr & sh::kSrBL) && n > (sr >> 4 & 15)) m_.intevt = cod, sh::excecao_sh4(c, 0x600), c.ciclos += 12;
            else if (c.regs[sh::DORME] && n > (sr >> 4 & 15)) c.regs[sh::DORME] = 0;
        }
        if (c.regs[sh::DORME]) c.ciclos = std::max(c.ciclos, alvo);
        else sh_.exec->rodar(alvo);
        if (parou()) return;
        if (falta_.tem) levantar();
        if (m_.reiniciar) return de_novo();
        m_.t = agora(), c.ciclos = 0;   // pode ter saído antes do alvo: um registrador marcou um evento mais cedo
        eventos();
    }
    void de_novo() {
        largar_desenho();
        programa_do_leitor();
        ligar_console();
        sh_.exec->esquecer_tudo(), arm_.exec->esquecer_tudo();
    }
    void eventos() {
        const uint64_t t = m_.t;
        for (int k = 0; k < 3; k++) if (estouro(k) <= t) andar_timer(k, t);
        if (m_.t_linha <= t) nova_linha();
        if (falta_tempo_ && t_comeco_ + kDesenhoMin <= t) acertar_tempo();
        if (m_.t_desenho <= t) m_.t_desenho = kNunca, fim_do_desenho();
        for (uint32_t k = 0; k < 6; k++) if (m_.t_dma[k] <= t) m_.t_dma[k] = kNunca, fim_da_dma(k);
        if (m_.t_gd <= t) m_.t_gd = kNunca, andar_gd();
        if (leitor_.e.t <= t) leitor_.andar(t, LeitorGd::custo(m_.g1[2]));
        if (leitor_.e.dma_t <= t) dma_g1();
        while (m_.t_amostra <= t) amostra();
    }
    void amostra() {
        // 200 MHz ÷ 44100 = 4535 e 32500/44100.
        m_.t_amostra += 4535, m_.amostra_resto += 6500;
        if (m_.amostra_resto >= 8820) m_.amostra_resto -= 8820, m_.t_amostra++;
        int16_t cd[2] = {0, 0}, s[2];
        if (m_.cd_toca == 1) som_do_cd(cd);
        aica_.amostra(cd[0], cd[1], s);
        som_.push_back(s[0]), som_.push_back(s[1]);
        if (aica_.e.armreset) return;
        jit::Contexto& a = arm_.ctx;
        while (!jit::passou(a.ciclos, kArmPorAmostra)) {
            if (aica_.fiq() && !(a.regs[arm::CTRL] & arm::F_BIT)) a.pc = arm::excecao(a, arm::ExcFiq, (a.pc & ~1u) + 4), a.ciclos += 4;
            arm_.exec->rodar(kArmPorAmostra);
            if (parou()) return;
        }
        a.ciclos -= kArmPorAmostra;
    }

    // ------------------------------------------------------------ vídeo: linhas e quadros
    void mudar_video() {
        const uint32_t h = (reg(RSpgCarga) & 0x3FF) + 1;
        m_.ciclos_linha = std::max<uint32_t>((uint32_t)(kHz * h / (reg(RFbLer) >> 23 & 1 ? 27000000 : 13500000)), 1000);
        if (reg(RSpgCtrl) & 0x10) m_.ciclos_linha /= 2;
        if (m_.t_linha <= m_.t) m_.t_linha = m_.t + m_.ciclos_linha;
    }
    void nova_linha() {
        m_.t_linha += m_.ciclos_linha;
        const uint32_t total = (reg(RSpgCarga) >> 16 & 0x3FF) + 1, vi = reg(RIntV), hi = reg(RIntH);
        if (++m_.linha >= total) {
            m_.linha = 0;
            m_.campo = reg(RSpgCtrl) & 0x10 ? m_.campo ^ 1 : 0;
        }
        const uint32_t y = m_.linha;
        const bool sai = y == (vi & 0x3FF);
        if (sai) {
            m_.quadro_pronto = 1;
            pedir(IrqVIn);
            if ((m_.mp[0x10 / 4] & 1) && (m_.mp[0x14 / 4] & 1)) dma_maple();   // os controles lidos a cada quadro
        }
        if (y == (vi >> 16 & 0x3FF)) pedir(IrqVOut);
        const uint32_t comp = hi & 0x3FF, modo = hi >> 12 & 3;
        if (modo == 0 ? y == comp : modo == 1 ? comp && y % comp == 0 : modo == 2) pedir(IrqH);
        // Sem interrupção dentro da tela (registrador fora da faixa), o quadro acaba na última linha.
        if ((vi & 0x3FF) >= total && y == 0) m_.quadro_pronto = 1;
    }
    // Por quantos ciclos o SPG_STATUS ainda é o mesmo: dentro da linha, só o bit do fim dela muda.
    uint32_t spg_vale() const {
        const uint64_t a = agora(), troca = m_.t_linha - m_.ciclos_linha / 8 + 1;
        return a >= troca ? jit::kValeAteOFim : std::max((uint32_t)op_.ot.cpu.ciclos_ate(troca - a), 1u);
    }
    uint32_t spg_estado() const {
        const uint32_t y = m_.linha, v = reg(RSpgV), ini = v & 0x3FF, fim = v >> 16 & 0x3FF;
        const bool vazio = ini > fim ? y >= ini || y < fim : y >= ini && y < fim;
        const uint64_t resta = m_.t_linha > agora() ? m_.t_linha - agora() : 0;
        return y | m_.campo << 10 | (uint32_t)vazio << 11 | (uint32_t)(resta < m_.ciclos_linha / 8) << 12 | (uint32_t)(y < 3) << 13;
    }
    void mostrar(Saida& sd) {
        const uint32_t ctl = reg(RFbLer), tam = reg(RFbTam), modo = ctl >> 2 & 3;
        static constexpr uint32_t kBytes[4] = {2, 2, 3, 4};
        const uint32_t bytes_linha = ((tam & 0x3FF) + 1) * 4, larg = std::min(bytes_linha / kBytes[modo], 1024u);
        uint32_t alt = (tam >> 10 & 0x3FF) + 1, passo = bytes_linha + ((tam >> 20 & 0x3FF) - 1) * 4;
        uint32_t base = reg(RFbSof1);
        const bool entre = reg(RSpgCtrl) & 0x10;
        if (entre) {   // os dois campos: se um é a linha seguinte do outro, a imagem está inteira na memória
            const uint32_t s2 = reg(RFbSof2);
            if (s2 == base + bytes_linha && passo == 2 * bytes_linha) alt *= 2, passo = bytes_linha;
            else if (base == s2 + bytes_linha && passo == 2 * bytes_linha) alt *= 2, passo = bytes_linha, base = s2;
            else if (m_.campo) base = s2;
        }
        alt = std::min(alt, 1024u);
        if (pendente_) {   // o quadro que falta gravar é o que está na tela, ou já é do quadro passado?
            const auto [ini, fim] = na_ordem(base & ~3u, alt * passo + 8, false);
            if (pisa(ini, fim - ini) || ++idade_ >= 2) largar_desenho();
        }
        if (op_.ot.pulo.ligado() || op_.ot.efeitos) {   // D-476
            const uint32_t b = da_tela(base);
            if (b == PuloTrocas::kFora) op_.ot.pulo.mostra(base & 0xFFFFFF);
            if (!op_.ot.pulo.vale(b == PuloTrocas::kFora ? base & 0xFFFFFF : b)) return entregar(sd, nullptr, larg_dada_, alt_dada_, (size_t)larg_dada_ * 4);
        }
        if (const Alta* a = (ctl & 1) && !(reg(RVoCtrl) & 8) ? alta_de(base, larg, alt, passo) : nullptr) {
            larg_dada_ = larg * 2, alt_dada_ = alt * 2;
            return entregar(sd, a->p.data(), larg * 2, alt * 2, (size_t)larg * 8);
        }
        larg_dada_ = larg, alt_dada_ = alt;
        tela_.assign((size_t)larg * alt, 0xFF000000u);
        if ((ctl & 1) && !(reg(RVoCtrl) & 8)) {
            const uint32_t soma = ctl >> 4 & 7;
            std::vector<uint8_t> l(larg * 4 + 8);
            for (uint32_t y = 0; y < alt; y++) {
                const uint32_t a = base + y * passo;
                for (uint32_t k = 0; k < larg * kBytes[modo] + 4; k += 4) { const uint32_t v = vram_.ler32((a & ~3u) + k); std::memcpy(&l[k], &v, 4); }
                const uint8_t* p = l.data() + (a & 3);
                uint32_t* d = &tela_[(size_t)y * larg];
                for (uint32_t x = 0; x < larg; x++, p += kBytes[modo]) {
                    const uint32_t c = p[0] | p[1] << 8;
                    if (modo == 0) d[x] = 0xFF000000u | (c & 0x7C00) << 9 | (c & 0x3E0) << 6 | (c & 31) << 3 | soma * 0x010101u;
                    else if (modo == 1) d[x] = 0xFF000000u | (c & 0xF800) << 8 | (c & 0x7E0) << 5 | (c & 31) << 3 | soma * 0x010001u | (soma & 3) << 8;
                    else d[x] = 0xFF000000u | c | (uint32_t)p[2] << 16;
                }
            }
        }
        entregar(sd, tela_.data(), larg, alt, (size_t)larg * 4);
    }

    // ------------------------------------------------------------ o desenho
    uint32_t da_tela(uint32_t b) const {   // com folga de uma linha: os dois campos do entrelaçado são a mesma tela
        b &= 0xFFFFFF;
        return op_.ot.pulo.achar([&](uint32_t t) { return b - t + 2561 < 2 * 2561; });
    }
    // D-476 e D-478: este desenho fica de fora? O de um quadro pulado e, com "pular efeitos", o que vai para uma textura bem mais
    // estreita que a tela. O console é avisado do fim na hora de sempre, com o número de triângulos do desenho anterior.
    bool fica_de_fora() {
        Otimiza& o = op_.ot;
        if (!o.pulo.ligado() && !o.efeitos) return false;
        if (saida_[2] >> 24 & 1) {
            static constexpr uint32_t kBytes[4] = {2, 2, 3, 4};
            const uint32_t tela = ((reg(RFbTam) & 0x3FF) + 1) * 4 / kBytes[reg(RFbLer) >> 2 & 3];
            return o.efeitos && ((saida_[4] >> 16 & 0x7FF) + 1) * 4 < tela * 3;
        }
        const uint32_t b = da_tela(onde_grava());
        return b != PuloTrocas::kFora && !o.pulo.pinta(b);
    }
    // A imagem em 2x de um quadro (D-482): a memória de vídeo fica com a média dela, e a tela mostra esta enquanto o que está na
    // memória for o que foi gravado.
    struct Alta {
        std::vector<uint32_t> p;
        std::vector<uint8_t> gravado;
        uint32_t base = ~0u, larg = 0, alt = 0, passo = 0, linha = 0;
    };
    const Alta* alta_de(uint32_t base, uint32_t larg, uint32_t alt, uint32_t passo) const {
        if (op_.ot.resolucao != 4) return nullptr;
        for (const Alta& a : alta_) {
            if (a.base != (base & 0xFFFFFF) || a.larg != larg || a.alt != alt || a.passo != passo || a.p.empty()) continue;
            for (uint32_t y = 0; y < alt; y += 7)
                for (uint32_t k = (y & 15) * 4; k + 4 <= a.linha; k += 64) {
                    const uint32_t v = vram_.ler32(((base & 0xFFFFFF) + y * passo + k) & (kVram - 1));
                    if (std::memcmp(&v, &a.gravado[(size_t)y * a.linha + k], 4)) return nullptr;
                }
            return &a;
        }
        return nullptr;
    }
    void guardar_alta(const uint32_t* p, uint32_t bpp) {
        alta_[alta_vez_].base = ~0u;
        for (size_t k = 0; k < 3; k++) if (alta_[k].base == onde_grava()) alta_[k].base = ~0u;
        if (quadro_.meios != 4 || (saida_[2] >> 24 & 1) || (saida_[6] >> 16 & 3) || (saida_[4] & 0x7FF) || (saida_[5] & 0x3FF) || (quadro_.larg & 1)) return;
        Alta& a = alta_[alta_vez_];
        alta_vez_ = (alta_vez_ + 1) % 3;
        a.larg = (uint32_t)quadro_.larg / 2, a.alt = pix_n_, a.passo = passo_grava(), a.linha = a.larg * bpp & ~3u;
        if ((int)a.alt * 2 > quadro_.alt) return;
        a.p.resize((size_t)a.larg * 2 * a.alt * 2);
        for (size_t k = 0; k < a.p.size(); k++) a.p[k] = p[k] | 0xFF000000u;
        a.gravado.resize((size_t)a.linha * a.alt);
        for (uint32_t y = 0; y < a.alt; y++) std::memcpy(&a.gravado[(size_t)y * a.linha], &pix_[(size_t)y * pix_linha_], a.linha);
        a.base = onde_grava();
    }
    void comecar_desenho() {
        largar_desenho();
        const uint32_t base = reg(RParam) & 0xF00000;
        const ListaTa* l = nullptr;
        for (const ListaTa& x : listas_) if ((x.base & 0xFFFFFF) == (reg(RParam) & 0xFFFFFF)) l = &x;
        if (!l) for (const ListaTa& x : listas_) if ((x.base & 0xF00000) == base) l = &x;
        static const ListaTa vazia{};
        if (!l) l = &vazia;
        saida_ = {reg(RFbEsc), reg(RFbPasso), reg(REscSof1), reg(REscSof2), reg(RCorteX), reg(RCorteY), reg(REscala)};
        if (fica_de_fora()) {
            m_.t_desenho = agora() + std::min<uint64_t>(kDesenhoMin + triangulos_ * 2, 1500000);
            return;
        }
        quadro_.meios = op_.ot.resolucao;
        if (!des_) des_ = pvr_software();   // no Pré-converter não há desenhista
        desenhando_ = true;
        if (fila_.ligada()) {
            // D-405: a outra thread monta e pinta de uma cópia (a lista, os registradores e as páginas da VRAM que mudaram): o jogo pode
            // escrever nas texturas do quadro seguinte sem esperar.
            lista_v_.d = l->d, lista_v_.passadas = l->passadas, lista_v_.base = l->base;
            reg_v_ = reg_;
            if (!vram_v_) vram_v_ = std::make_unique<Vram>(), vram_.sujar_tudo();
            for (uint32_t k = 0; k < sizeof vram_.suja; k++)
                if (vram_.suja[k]) std::memcpy(&vram_v_->m[k << 12], &vram_.m[k << 12], 4096), vram_v_->suja[k] = 1, vram_.suja[k] = 0;
            if (!fila_.solta()) {
                senha_montar_ = fila_.pedir([this] { quadro_.montar(lista_v_, reg_v_.data(), *vram_v_); });
                fila_.pedir([this] { des_->desenhar(quadro_, *vram_v_); });
                fila_.pedir([this] { trazer(); });
                t_comeco_ = agora(), falta_tempo_ = true;   // o tempo do desenho depende de quantos triângulos ele tem
                return;
            }
        }
        quadro_.montar(*l, reg_.data(), vram_);
        if (!fila_.solta()) {
            Medidor::Trecho t(medidor_, parte_video_);
            des_->desenhar(quadro_, vram_);
        }
        t_comeco_ = agora(), acertar_tempo();
    }
    // Quando o desenho acaba no console. Com a outra thread, só é contado quando o relógio chega perto do menor tempo possível.
    static constexpr uint64_t kDesenhoMin = 400000;
    void acertar_tempo() {
        if (falta_tempo_) fila_.esperar(senha_montar_), falta_tempo_ = false;
        triangulos_ = quadro_.tri.size();
        m_.t_desenho = t_comeco_ + std::min<uint64_t>(kDesenhoMin + triangulos_ * 2, 1500000);
    }
    // Traz o desenho para a memória de vídeo, onde o jogo (ou a tela) vai buscar.
    void largar_desenho() {
        if (falta_tempo_) acertar_tempo();
        if (!desenhando_) return;
        desenhando_ = false;
        Medidor::Trecho t(medidor_, parte_video_);
        if (fila_.solta()) medir_pix();   // só para medir: grava o que houver, que é trabalho da CPU
        else if (fila_.ligada()) fila_.esperar();
        else trazer();
        gravar_quadro();
        if (quadro_.meios == 4 && pontos_ && !fila_.solta()) guardar_alta(pontos_, kBytesFb[saida_[0] & 7]);
        pontos_ = nullptr;
        if (!pendente_) return;
        pendente_ = false;
        if (sh_.exec) sh_.exec->destrancar();
    }
    // O console avisa que acabou na hora certa. Se o quadro ainda não chegou (da outra thread ou da placa), o lugar dele na VRAM fica
    // trancado (D-403) e ele é gravado quando alguém for ler ou escrever ali, na tela que o mostra ou no desenho seguinte (D-405).
    void fim_do_desenho() {
        if (desenhando_ && !mmu_ && !fila_.solta() && (fila_.ligada() || des_->pela_placa()) && sh_.exec) {
            const uint32_t bpp = kBytesFb[saida_[0] & 7], x1 = saida_[4] >> 16 & 0x7FF, y0 = saida_[5] & 0x3FF, y1 = saida_[5] >> 16 & 0x3FF;
            const auto [ini, fim] = na_ordem(onde_grava() & ~3u, (y1 >= y0 ? (y1 - y0) * passo_grava() : 0) + (x1 + 1) * bpp + 8, saida_[2] >> 24 & 1);
            pend_ini_ = ini, pend_fim_ = fim, pendente_ = true, idade_ = 0;
            std::array<jit::Executor::Paginas, 16> p;
            uint32_t n = 0;
            for (uint32_t s : {0u, 0x80000000u, 0xA0000000u, 0xC0000000u})
                for (uint32_t k : {0x04000000u, 0x04800000u, 0x06000000u, 0x06800000u}) p[n++] = {(s + k + ini) >> 12, ((fim + 4095) >> 12) - (ini >> 12)};
            sh_.exec->trancar(p, [](void* c) {
                auto& n = *static_cast<NucleoDc*>(c);
                if (n.op_.ot.leituras && !n.sh_.exec->tranca_escrita()) n.sh_.exec->soltar_leitura();   // D-480: o jogo lê o que houver, sem esperar o desenho
                else n.largar_desenho();
            }, this);
        } else {
            largar_desenho();
        }
        pedir(IrqVideo | IrqIsp | IrqTsp);
    }
    // Um pedaço do quadro de vídeo, em endereços da ordem da memória (na área de 32 bits os dois bancos se alternam).
    static std::pair<uint32_t, uint32_t> na_ordem(uint32_t a, uint32_t n, bool textura) {
        a &= kVram - 1;
        if (textura) return a + n <= kVram ? std::pair{a, a + n} : std::pair{0u, kVram};
        if ((a & 0x3FFFFF) + n > 0x400000) return {0, kVram};
        return {(a & 0x3FFFFC) << 1, std::min((((a & 0x3FFFFF) + n + 3) & ~3u) << 1, kVram)};
    }
    bool pisa(uint32_t o, uint32_t n) const { return o < pend_fim_ && pend_ini_ < o + n; }
    void esc_vram(uint32_t o, const void* p, uint32_t n) {
        if (pendente_ && pisa(o, n)) largar_desenho();
        vram_.esc(o, p, n);
    }
    static constexpr uint8_t kBytesFb[8] = {2, 2, 2, 2, 3, 4, 4, 2};
    uint32_t passo_grava() const { return (saida_[1] & 0x1FF) * 8; }
    uint32_t onde_grava() const { return ((saida_[6] >> 17 & 1) && (saida_[6] >> 18 & 1) ? saida_[3] : saida_[2]) & 0xFFFFFF; }
    void medir_pix() {
        const int x1 = (int)(saida_[4] >> 16 & 0x7FF), y0 = (int)(saida_[5] & 0x3FF), y1 = (int)(saida_[5] >> 16 & 0x3FF);
        pix_linha_ = ((uint32_t)(x1 + 1) * kBytesFb[saida_[0] & 7] + 8 + 3) & ~3u, pix_n_ = (uint32_t)std::max(y1 - y0 + 1, 0);
        pix_.resize((size_t)pix_n_ * pix_linha_ + 8);
    }
    // Espera os pontos e os deixa no formato do quadro de vídeo, linha por linha, em pix_.
    void trazer() {
        const uint32_t* p = des_->pronto();
        std::unique_ptr<DesenhistaPvr> velho;   // a placa falhou: este quadro ela já refez pelo processador, que fica com os próximos (D-400)
        if (des_->falhou()) velho = std::move(des_), des_ = pvr_software();
        const uint32_t ctl = saida_[0], modo = ctl & 7, esc = saida_[6], ev = esc & 0xFFFF;
        const bool meia = esc >> 16 & 1, entre = esc >> 17 & 1;
        const int x1 = (int)(saida_[4] >> 16 & 0x7FF), y0 = (int)(saida_[5] & 0x3FF), y1 = (int)(saida_[5] >> 16 & 0x3FF);
        const uint32_t kval = ctl >> 8 & 255, corte = ctl >> 16 & 255;
        const bool pontilha = ctl & 8;
        static constexpr uint8_t kPonto[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
        const uint32_t bpp = kBytesFb[modo];
        const bool encolhe = ev && ev != 0x400 && ev != 0x401 && !entre;
        medir_pix(), pix_n_ = 0;
        const int meios = quadro_.meios, qalt = quadro_.alt * 2 / meios, qlarg = quadro_.larg * 2 / meios;   // no tamanho do console
        const auto pega = [&](int ox, int oy) -> uint32_t {
            if (meios == 2) return p[oy * quadro_.larg + ox];
            if (meios == 1) return p[std::min(oy / 2, quadro_.alt - 1) * quadro_.larg + std::min(ox / 2, quadro_.larg - 1)];
            const uint32_t* q = p + 2 * oy * quadro_.larg + 2 * ox;
            const uint32_t a = q[0], b = q[1], c = q[quadro_.larg], d = q[quadro_.larg + 1], m = 0xFF00FF;
            return (((a & m) + (b & m) + (c & m) + (d & m) + 0x20002) >> 2 & m) | ((((a >> 8) & m) + ((b >> 8) & m) + ((c >> 8) & m) + ((d >> 8) & m) + 0x20002) >> 2 & m) << 8;
        };
        for (int y = y0; y <= y1; y++) {
            const int oy = encolhe ? (int)((int64_t)y * ev >> 10) : y;
            if (oy >= qalt) break;
            const int oy2 = encolhe ? std::clamp((int)(((int64_t)(y + 1) * ev >> 10) - 1), oy, qalt - 1) : oy;
            uint8_t* d = pix_.data() + (size_t)pix_n_++ * pix_linha_;
            for (int x = 0; x <= x1; x++) {
                uint32_t c = 0;
                const int ox = meia ? x * 2 : x;
                if (ox < qlarg) c = pega(ox, oy);
                const auto media = [&](uint32_t b) { c = (c & b) + (((c ^ b) & 0xFEFEFEFEu) >> 1); };
                if (meia && ox + 1 < qlarg) media(pega(ox + 1, oy));
                if (oy2 != oy && ox < qlarg) media(pega(ox, oy2));
                uint32_t a = c >> 24, r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
                if (pontilha && bpp == 2) {
                    const uint32_t n = kPonto[y & 3][x & 3];
                    const auto soma = [&](uint32_t v, uint32_t bits) { return std::min(v + (n >> (bits - 4)), 255u); };
                    if (modo == 2) r = std::min(r + n, 255u), g = std::min(g + n, 255u), b = std::min(b + n, 255u);
                    else r = soma(r, 5), g = soma(g, modo == 1 ? 6 : 5), b = soma(b, 5);
                }
                uint32_t v = 0;
                switch (modo) {
                    case 0: v = (kval & 0x80) << 8 | (r >> 3) << 10 | (g >> 3) << 5 | b >> 3; break;
                    case 1: v = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3; break;
                    case 2: v = (a >> 4) << 12 | (r >> 4) << 8 | (g >> 4) << 4 | b >> 4; break;
                    case 3: v = (a >= std::max(corte, 1u) ? 0x8000u : 0) | (r >> 3) << 10 | (g >> 3) << 5 | b >> 3; break;
                    case 4: v = r << 16 | g << 8 | b; break;
                    case 5: v = kval << 24 | r << 16 | g << 8 | b; break;
                    default: v = a << 24 | r << 16 | g << 8 | b; break;
                }
                std::memcpy(d, &v, 4);
                d += bpp;
            }
        }
        pontos_ = velho ? nullptr : p;
    }
    // Na área das texturas (64 bits) ou na do vídeo (32 bits, os dois bancos alternados).
    void gravar_quadro() {
        const bool textura = saida_[2] >> 24 & 1;
        const uint32_t bpp = kBytesFb[saida_[0] & 7], x0 = saida_[4] & 0x7FF, x1 = saida_[4] >> 16 & 0x7FF, passo = passo_grava(), base = onde_grava(), nb = x1 >= x0 ? (x1 - x0 + 1) * bpp : 0;
        for (uint32_t y = 0; y < pix_n_; y++) {
            const uint32_t ini = base + y * passo + x0 * bpp;
            const uint8_t* s = pix_.data() + (size_t)y * pix_linha_ + x0 * bpp;
            for (uint32_t k = 0; k < nb;) {
                const uint32_t a = (ini + k) & (kVram - 1);
                if ((a & 3) || nb - k < 4) {
                    const uint32_t n = std::min(nb - k, 4 - (a & 3));
                    vram_.esc(textura ? a : Vram::de32(a), s + k, n);
                    k += n;
                    continue;
                }
                // As palavras inteiras, até o fim da página de 4 KB.
                const uint32_t o = textura ? a : Vram::de32(a), n = std::min((nb - k) / 4, textura ? (4096 - (a & 4095)) / 4 : (2048 - (a & 2047)) / 4);
                uint8_t* d = &vram_.m[o];
                vram_.suja[o >> 12] = 1;
                if (textura) std::memcpy(d, s + k, n * 4);
                else for (uint32_t j = 0; j < n; j++) std::memcpy(d + 8 * j, s + k + 4 * j, 4);
                k += n * 4;
            }
        }
    }

    // ------------------------------------------------------------ TA
    ListaTa* lista_de(uint32_t base, bool nova) {
        for (size_t k = 0; k < listas_.size(); k++) if (listas_[k].base == base) {
            if (nova) std::rotate(listas_.begin() + (std::ptrdiff_t)k, listas_.begin() + (std::ptrdiff_t)k + 1, listas_.end()), k = listas_.size() - 1;
            return &listas_[k];
        }
        if (listas_.size() >= kMaxListas) listas_.erase(listas_.begin());
        listas_.emplace_back(), listas_.back().base = base;
        return &listas_.back();
    }
    void ta_lista_nova(bool continua) {
        const uint32_t base = reg(RTaIsp) & 0xFFFFFF;
        ListaTa* l = lista_de(base, !continua);
        if (continua) { if (l->passadas.size() < 15) l->passadas.push_back((uint32_t)l->d.size()); }
        else l->d.clear(), l->passadas.clear(), reg(RTaItp) = base, reg(RTaProxOpb) = reg(RTaOpbIni);
        m_.ta_lista = ~0u, m_.ta_meio = 0, m_.ta_tipo = 0, m_.ta_atual = base;
    }
    void ta_bloco(const uint32_t* p) {   // 32 bytes
        ListaTa* l = listas_.empty() ? nullptr : &listas_.back();
        if (!l || l->base != m_.ta_atual) l = lista_de(m_.ta_atual, false);
        if (l->d.size() < 4u << 20) l->d.insert(l->d.end(), p, p + 8);
        if (m_.ta_meio) { m_.ta_meio = 0; return; }
        uint32_t custo = 0;   // quanto o chip guardaria: os jogos olham onde a lista acabou
        switch (p[0] >> 29) {
            case 0:
                if (m_.ta_lista < 5) pedir(kFimLista[m_.ta_lista]), ver_irq();
                m_.ta_lista = ~0u;
                break;
            case 4: case 5: {
                if (m_.ta_lista == ~0u) m_.ta_lista = p[0] >> 24 & 7;
                const uint32_t w = (p[0] & ~0x7000000u) | m_.ta_lista << 24;
                m_.ta_tipo = (uint32_t)tipo_do_vertice(w);
                m_.ta_meio = palavras_do_parametro(w) == 16;
                custo = w & 0x40 ? 20 : 12;
                break;
            }
            case 7: {
                static constexpr uint8_t kPal[18] = {4, 4, 4, 7, 6, 7, 6, 7, 6, 5, 5, 11, 9, 11, 9, 16, 24, 9};
                m_.ta_meio = palavras_do_vertice((int)m_.ta_tipo) == 16;
                custo = kPal[m_.ta_tipo] * 4u;
                break;
            }
        }
        if (custo && reg(RTaItp) + custo < (reg(RTaIspLim) & 0xFFFFFF)) reg(RTaItp) += custo;
    }
    // O conversor de YUV: blocos de 16 × 16 viram textura.
    void yuv_dados(const uint8_t* p, uint32_t n) {
        const uint32_t ctl = reg(RYuvCtl), larg = (ctl & 63) + 1, alt = (ctl >> 8 & 63) + 1, tam = ctl >> 24 & 1 ? 512 : 384;
        for (; n; n--) {
            m_.yuv[m_.yuv_n++] = *p++;
            if (m_.yuv_n < tam) continue;
            m_.yuv_n = 0;
            const uint32_t base = reg(RYuvBase) & 0x7FFFF8;
            for (uint32_t y = 0; y < 16; y++) for (uint32_t x = 0; x < 16; x += 2) {
                const uint8_t* yy = tam == 384 ? m_.yuv + 128 : m_.yuv + 256;
                const uint32_t q = (y >> 3) * 2 + (x >> 3), o = q * 64 + (y & 7) * 8 + (x & 7);
                const uint32_t cy = tam == 384 ? (y >> 1) * 8 + (x >> 1) : y * 8 + (x >> 1);
                const uint8_t u = m_.yuv[cy], v = m_.yuv[(tam == 384 ? 64 : 128) + cy];
                const uint32_t w = u | yy[o] << 8 | v << 16 | (uint32_t)yy[o + 1] << 24;
                // Uma textura só, ou uma de 16 × 16 por bloco.
                const uint32_t a = ctl >> 16 & 1 ? base + (m_.yuv_y * larg + m_.yuv_x) * 512 + (y * 16 + x) * 2 : base + ((m_.yuv_y * 16 + y) * larg * 16 + m_.yuv_x * 16 + x) * 2;
                esc_vram(a & (kVram - 4), &w, 4);
            }
            reg(RYuvCont)++;
            if (++m_.yuv_x >= larg) {
                m_.yuv_x = 0;
                if (++m_.yuv_y >= alt) m_.yuv_y = 0, pedir(IrqYuv), ver_irq();
            }
        }
    }
    // Área 4 (0x10000000): o TA, o conversor e a VRAM pela fila do TA.
    void area4(uint32_t e, const uint32_t* p, uint32_t blocos) {
        e &= 0x03FFFFFF;
        for (uint32_t k = 0; k < blocos; k++, p += 8, e += 32) {
            if (!(e & 0x01000000)) {
                if (e & 0x800000) yuv_dados(reinterpret_cast<const uint8_t*>(p), 32);
                else ta_bloco(p);
            } else {
                const bool em32 = m_.c2d[(e & 0x02000000 ? 0x88 : 0x84) / 4] & 1;
                for (uint32_t j = 0; j < 8; j++) { const uint32_t a = (e + j * 4) & (kVram - 1); esc_vram(em32 ? Vram::de32(a) : a, p + j, 4); }
            }
        }
    }

    // ------------------------------------------------------------ DMA
    void acabar_dma(uint32_t qual, uint32_t irq, uint64_t ciclos) { m_.dma_irq[qual] = irq, m_.t_dma[qual] = agora() + ciclos; if (m_.t_dma[qual] < m_.t + sh_.ctx.limite) parar(); }
    void fim_da_dma(uint32_t k) {
        switch (k) {
            case 0: m_.c2d[8 / 4] = 0, m_.dma[2].chcr |= 2, m_.dma[2].tcr = 0; break;
            case 1: m_.pd[0x18 / 4] = 0; break;
            case 2: m_.mp[0x18 / 4] = 0; break;
            case 3: m_.g2[0x18 / 4] = 0; break;
            case 4: m_.c2d[0x20 / 4] = 0; break;
            case 5: for (uint32_t c = 1; c < 4; c++) m_.g2[(c * 0x20 + 0x18) / 4] = 0; break;
        }
        if (m_.dma_irq[k]) pedir(m_.dma_irq[k]);
    }
    uint32_t bloco_ram(uint32_t e, uint32_t* d) const { std::memcpy(d, &ram_[e & (kRam - 32)], 32); return 32; }
    void dma_ch2() {
        uint32_t n = m_.c2d[4 / 4] & 0xFFFFE0, para = m_.c2d[0] & 0x03FFFFE0, de = m_.dma[2].sar;
        if (!n) n = 0x1000000;
        const uint32_t total = n;
        uint32_t b[8];
        for (; n; n -= 32, de += 32) {
            bloco_ram(de, b);
            area4(para, b, 1);
            if (para & 0x01000000) para += 32;
        }
        m_.dma[2].sar = de;
        if (para & 0x01000000) m_.c2d[0] = 0x10000000 | para;
        acabar_dma(0, IrqCh2, total / 4 + 20);   // 64 bits a 100 MHz
    }
    void dma_sort() {
        const uint32_t tab = m_.c2d[0x10 / 4], base = m_.c2d[0x14 / 4] & 0x0FFFFFE0;
        const bool em32 = m_.c2d[0x18 / 4] & 1, mult = m_.c2d[0x1C / 4] & 1;
        uint32_t k = 0, lig = 0, n = 0;
        const auto proximo = [&]() -> uint32_t {
            uint32_t v;
            if (em32) v = r32(tab + 4 * k);
            else { uint16_t h; std::memcpy(&h, &ram_[(tab + 2 * k) & (kRam - 2)], 2); v = h; }
            k++;
            return v;
        };
        lig = proximo();
        while (lig != 2 && n < 100000) {
            if (lig == 1) { lig = proximo(); n++; continue; }
            uint32_t e = base + (mult ? lig * 32 : lig), b[8];
            bloco_ram(e, b);
            uint32_t q = b[6];
            lig = b[7];
            if (!q) q = 0x100;
            for (; q && n < 100000; q--, e += 32, n++) bloco_ram(e, b), area4(0, b, 1);
        }
        acabar_dma(4, IrqSort, n * 16 + 200);
    }
    // Fora da CPU os endereços são físicos: por P2, para a MMU não entrar no meio. Entre a RAM e um endereço dos barramentos G2 ou da VRAM.
    void copiar(uint32_t externo, uint32_t interno, uint32_t n, bool para_ram) {
        for (uint32_t k = 0; k < n; k += 4) {
            if (para_ram) e32(interno + k, ler(((externo + k) & 0x1FFFFFFF) | 0xA0000000, 32));
            else esc(((externo + k) & 0x1FFFFFFF) | 0xA0000000, r32(interno + k), 32);
        }
    }
    void dma_pvr() {
        const uint32_t n = m_.pd[8 / 4] & 0xFFFFE0;
        m_.pd[0x18 / 4] = 1;
        copiar(m_.pd[0] & 0x1FFFFFE0, m_.pd[4 / 4], n, m_.pd[0xC / 4] & 1);
        acabar_dma(1, IrqPvr, n / 4 + 200);
    }
    void dma_g1() {   // o leitor de disco para a memória
        const uint32_t para = m_.g1[1] & 0x1FFFFFE0, n = m_.g1[2] & 0x01FFFFE0;
        leitor_.e.dma = 0, leitor_.e.dma_t = kNunca;
        const uint32_t foi = leitor_.dma(n ? n : 0x02000000, [&](uint32_t o, const uint8_t* d, uint32_t k) {
            if (((para + o) >> 26 & 7) == 3) na_ram(para + o, d, k);
            else for (uint32_t j = 0; j + 4 <= k; j += 4) { uint32_t v; std::memcpy(&v, d + j, 4), esc(para + o + j, v, 32); }
        });
        m_.g1[6] = 0, m_.g1[0xF4 / 4] = para + foi, m_.g1[0xF8 / 4] = foi;
        pedir(IrqGd);
    }
    void dma_g2(uint32_t c) {
        uint32_t* r = &m_.g2[c * 0x20 / 4];
        const uint32_t n = r[2] & 0x01FFFFE0;
        r[6] = 1;
        copiar(r[0] & 0x1FFFFFE0, r[1], n, r[3] & 1);
        if (r[2] >> 31) r[5] = 0;
        r[0] += n, r[1] += n, r[2] = 0;
        acabar_dma(c ? 5 : 3, IrqAica << c, (uint64_t)n * 8 + 500);   // uns 25 MB/s
    }
    void dma_maple() {
        uint32_t a = m_.mp[4 / 4] & 0x1FFFFFE0, total = 0;
        m_.mp[0x18 / 4] = 1;
        uint32_t ped[256], resp[256];
        for (int k = 0; k < 256; k++) {
            const uint32_t w = r32(a), n = (w & 255) + 1, forma = w >> 8 & 7;
            if (forma == 0) {
                const uint32_t para = r32(a + 4);
                for (uint32_t j = 0; j < n; j++) ped[j] = r32(a + 8 + 4 * j);
                // Só responde quem está na porta que o comando escolheu.
                uint32_t r = (ped[0] >> 14 & 3) == (w >> 16 & 3) ? maple_.atender(ped, n, resp) : 0;
                if (!r) resp[0] = 0xFFFFFFFF, r = 1;
                for (uint32_t j = 0; j < r; j++) e32(para + 4 * j, resp[j]);
                total += n + r;
                a += 8 + 4 * n;
            } else a += 4;
            if (w >> 31) break;
        }
        acabar_dma(2, IrqMaple, (uint64_t)total * 3200 + 5000);   // 2 Mbit/s
    }

    // ------------------------------------------------------------ TMU
    static uint32_t desloc_tmu(uint16_t cr) { static constexpr uint8_t k[8] = {4, 6, 8, 10, 12, 4, 4, 4}; return k[cr & 7]; }
    uint64_t estouro(int k) const {
        const Timer& x = m_.tmu[k];
        return m_.tocr_tstr >> k & 1 ? x.t0 + (((uint64_t)x.cnt + 1) << desloc_tmu(x.cr)) : kNunca;
    }
    uint32_t contagem(int k) const {
        const Timer& x = m_.tmu[k];
        if (!(m_.tocr_tstr >> k & 1)) return x.cnt;
        const uint64_t n = (agora() - x.t0) >> desloc_tmu(x.cr);
        return n <= x.cnt ? (uint32_t)(x.cnt - n) : 0;
    }
    void andar_timer(int k, uint64_t t) {
        Timer& x = m_.tmu[k];
        const uint64_t v = ((uint64_t)x.cor + 1) << desloc_tmu(x.cr);
        x.t0 = estouro(k), x.cnt = x.cor;
        if (x.t0 + v <= t) x.t0 += (t - x.t0) / v * v;
        x.cr |= 0x100;
    }
    void fixar_timer(int k) {   // antes de mexer nos registradores
        Timer& x = m_.tmu[k];
        if (!(m_.tocr_tstr >> k & 1)) return;
        const uint32_t s = desloc_tmu(x.cr);
        const uint64_t a = agora();
        if (a < x.t0) return;
        const uint32_t c = contagem(k);
        x.cnt = c, x.t0 += (a - x.t0) >> s << s;
    }

    // ------------------------------------------------------------ registradores do SH-4
    uint32_t ler_p4(uint32_t e, uint32_t l) {
        if (e < 0xE4000000) return m_.sq[e >> 5 & 1][e >> 2 & 7] >> (e & 3) * 8;
        if (e < 0xFC000000) return ler_tlb(e);
        const uint32_t mod = e >> 16 & 255, o = e & 0xFF;
        switch (mod) {
            case 0x00:
                switch (o) {
                    case 0x00: return m_.pteh;
                    case 0x04: return m_.ptel;
                    case 0x08: return m_.ttb;
                    case 0x0C: return m_.tea;
                    case 0x10: return m_.mmucr;
                    case 0x1C: return m_.ccr;
                    case 0x20: return m_.tra;
                    case 0x24: return m_.expevt;
                    case 0x28: return m_.intevt;
                    case 0x34: return tlb_.ptea;
                    case 0x30: return 0x040205C1;   // a versão do processador
                    case 0x38: return m_.qacr[0];
                    case 0x3C: return m_.qacr[1];
                    case 0x44: return 0x00110000;
                }
                return 0;
            case 0x80:
                if (o == 0x2C) return m_.pctra;
                if (o == 0x30) return pinos();
                if (o == 0x28) return 0xA400 | ((uint32_t)(agora() >> 10) & 0xFF);   // o contador do refresco
                return l == 16 ? m_.bsc[o >> 2 & 31] : m_.bsc32[o >> 2 & 15];
            case 0xA0:
                if (o == 0x40) return m_.dmaor;
                if (o < 0x40) { const Dma4& d = m_.dma[o >> 4]; const uint32_t v[4] = {d.sar, d.dar, d.tcr, d.chcr}; return v[o >> 2 & 3]; }
                return 0;
            case 0xC0: return m_.bsc[16 + (o >> 2 & 15)];
            case 0xC8: return 0;
            case 0xD0: return o <= 0x0C ? m_.ipr[o >> 2] : 0;
            case 0xD8:
                if (o == 0) return 0;
                if (o == 4) return m_.tocr_tstr & 7;
                if (o >= 8 && o < 0x2C) {
                    const int k = (int)(o - 8) / 12;
                    const uint32_t q = (o - 8) % 12;
                    return q == 0 ? m_.tmu[k].cor : q == 4 ? contagem(k) : m_.tmu[k].cr;
                }
                return 0;
            case 0xE8:
                if (o == 0x10) return m_.scif[2] | 0x60;
                if (o == 0x1C || o == 0x24) return 0;
                return m_.scif[o >> 2 & 15];
        }
        return 0;
    }
    // Os pinos 0 e 1 estão ligados um no outro; os 8 e 9 dizem qual é o cabo.
    uint32_t pinos() const {
        const uint32_t c = m_.pctra, d = m_.pdtra, v = c & 1 ? d & 1 : c & 4 ? d >> 1 & 1 : 1;
        return (d & 0xFCFC) | (v ? 3 : 0) | (m_.vga ? 0u : 3u) << 8;
    }
    void esc_p4(uint32_t e, uint32_t v, uint32_t l) {
        if (e < 0xE4000000) {
            uint32_t& w = m_.sq[e >> 5 & 1][e >> 2 & 7];
            const uint32_t s = (e & 3) * 8, masc = l == 32 ? ~0u : ((1u << l) - 1) << s;
            w = (w & ~masc) | (v << s & masc);
            return;
        }
        if (e < 0xE8000000) return despachar_fila(e & 0x03FFFFFF);
        if (e == sh::kLdtlb) return ldtlb();
        if (e < 0xFC000000) return esc_tlb(e, v);
        const uint32_t mod = e >> 16 & 255, o = e & 0xFF;
        switch (mod) {
            case 0x00:
                switch (o) {
                    case 0x00: { const bool outro = (m_.pteh ^ v) & 255; m_.pteh = v & 0xFFFFFCFF; if (outro && mmu_) remapear(); break; }
                    case 0x04: m_.ptel = v; break;
                    case 0x08: m_.ttb = v; break;
                    case 0x0C: m_.tea = v; break;
                    case 0x10: {   // AT muda o mapa entre fatias; TI esvazia a TLB
                        const uint32_t antes = m_.mmucr;
                        m_.mmucr = v & 0xFCFCFF01;
                        if (v & 4) for (auto& x : tlb_.e) x.baixo &= ~kTlbV;
                        if ((antes ^ v) & 1) parar();
                        if (mmu_ && ((v & 4) || ((antes ^ v) & 0x100))) remapear();
                        break;
                    }
                    case 0x34: tlb_.ptea = v & 15; break;
                    case 0x1C: m_.ccr = v & 0x89AF & ~0x808u; break;
                    case 0x20: m_.tra = v; break;
                    case 0x24: m_.expevt = v; break;
                    case 0x28: m_.intevt = v; break;
                    case 0x38: m_.qacr[0] = v; break;
                    case 0x3C: m_.qacr[1] = v; break;
                }
                return;
            case 0x80:
                if (o == 0x2C) m_.pctra = v;
                else if (o == 0x30) m_.pdtra = v;
                else if (l == 16) m_.bsc[o >> 2 & 31] = (uint16_t)v;
                else m_.bsc32[o >> 2 & 15] = v;
                return;
            case 0xA0:
                if (o == 0x40) m_.dmaor = v;
                else if (o < 0x40) {
                    Dma4& d = m_.dma[o >> 4];
                    switch (o >> 2 & 3) {
                        case 0: d.sar = v; break;
                        case 1: d.dar = v; break;
                        case 2: d.tcr = v & 0xFFFFFF; break;
                        default: d.chcr = (v & ~2u) | (d.chcr & v & 2); if ((o >> 4) != 2) dma_sh4(d);
                    }
                    ver_irq();
                }
                return;
            case 0xC0: m_.bsc[16 + (o >> 2 & 15)] = (uint16_t)v; return;
            case 0xD0: if (o >= 4 && o <= 0x0C) m_.ipr[(o >> 2) - 1] = (uint16_t)v; else if (o == 0) m_.ipr[3] = (uint16_t)v; ver_irq(); return;
            case 0xD8:
                if (o == 4) { for (int k = 0; k < 3; k++) { fixar_timer(k); if (!(m_.tocr_tstr >> k & 1)) m_.tmu[k].t0 = agora(); } m_.tocr_tstr = v & 7; }
                else if (o >= 8 && o < 0x2C) {
                    const int k = (int)(o - 8) / 12;
                    Timer& x = m_.tmu[k];
                    fixar_timer(k);
                    switch ((o - 8) % 12) {
                        case 0: x.cor = v; break;
                        case 4: x.cnt = v, x.t0 = agora(); break;
                        default: x.cr = (uint16_t)((v & 0xFF) | (x.cr & v & 0x100));
                    }
                } else return;
                parar();   // o próximo evento pode ter mudado
                return;
            case 0xE8:
                if (o == 0x0C) { if (guardar_serial_ && serial_.size() < 1u << 20) serial_ += (char)v; return; }
                if (o == 0x10) { m_.scif[2] = (uint16_t)(v | 0x60); return; }
                m_.scif[o >> 2 & 15] = (uint16_t)v;
                return;
        }
    }
    void dma_sh4(Dma4& d) {   // canais 0, 1 e 3, de memória para memória
        if ((d.chcr & 3) != 1 || (m_.dmaor & 7) != 1) return;
        if ((d.chcr >> 8 & 15) < 4) return;   // esperaria um pedido de fora
        static constexpr uint32_t kT[8] = {8, 1, 2, 4, 32, 4, 4, 4};
        const uint32_t t = kT[d.chcr >> 4 & 7];
        const int ps = (int)(d.chcr >> 12 & 3), pd = (int)(d.chcr >> 14 & 3);
        const auto anda = [&](uint32_t& a, int m) { a += m == 1 ? t : m == 2 ? 0u - t : 0; };
        for (uint32_t n = d.tcr ? d.tcr : 0x1000000; n; n--) {
            for (uint32_t k = 0; k < t; k += std::min(t, 4u)) { const uint32_t l = std::min(t, 4u) * 8; dma_grava(d.dar + k, dma_le(d.sar + k, l), l); }
            anda(d.sar, ps), anda(d.dar, pd);
        }
        d.tcr = 0, d.chcr |= 2;
    }
    uint32_t dma_le(uint32_t e, uint32_t l) {
        if ((e >> 26 & 7) == 3) { uint32_t v = 0; std::memcpy(&v, &ram_[e & (kRam - 1)], l / 8); return v; }
        return ler(e & 0x1FFFFFFF, l);
    }
    void dma_grava(uint32_t e, uint32_t v, uint32_t l) {
        if ((e >> 26 & 7) == 3) na_ram(e, &v, l / 8);
        else esc(e & 0x1FFFFFFF, v, l);
    }
    void despachar_fila(uint32_t e) {
        const uint32_t q = e >> 5 & 1;
        uint32_t para = (m_.qacr[q] >> 2 & 7) << 26 | (e & 0x03FFFFE0);
        if (mmu_ && !virtual_para(0xE0000000 | (e & 0x03FFFFE0), true, para)) return;   // com a MMU, o destino vem da TLB
        const uint32_t* p = m_.sq[q];
        switch (para >> 26) {
            case 4: area4(para, p, 1); break;
            case 3: na_ram(para & ~31u, p, 32); break;
            default: for (uint32_t k = 0; k < 8; k++) esc((para + 4 * k) | 0xA0000000, p[k], 32);
        }
    }

    // ------------------------------------------------------------ MMU (D-383)
    // As páginas da TLB entram no mapa do tradutor (as de 4 KB ou mais); o que não está lá cai em ler() e esc(), que traduzem
    // o endereço ou marcam a falta. A TLB de instruções do chip é uma cópia da de dados: aqui é a mesma.
    static constexpr uint32_t kTlbV = 0x100, kTlbD = 4, kTlbSH = 2;
    static uint32_t pagina_de(uint32_t baixo) { static constexpr uint32_t k[4] = {1024, 4096, 65536, 1u << 20}; return k[(baixo >> 6 & 2) | (baixo >> 4 & 1)]; }
    bool privilegiado() const { return sh_.ctx.regs[sh::SR] & sh::kSrMD; }
    static bool mapeado(uint32_t v) { return (v < 0x80000000u && v >> 26 != 0x1F) || (v >= 0xC0000000u && v < 0xE0000000u); }
    void montar_mapa() {
        jit::Mapa& m = sh_.mapa;
        std::fill(m.ler.begin(), m.ler.end(), nullptr), std::fill(m.esc.begin(), m.esc.end(), nullptr);
        m.codigo.assign(m.ler.size(), nullptr);
        // A RAM aparece em P0, P1, P2 e P3, quatro vezes em cada; a VRAM se lê direto e se grava pelo chip.
        for (uint32_t s : {0u, 0x80000000u, 0xA0000000u, 0xC0000000u}) {
            if (mmu_ && mapeado(s)) continue;
            for (uint32_t k = 0; k < 4; k++) m.ligar(s + 0x0C000000 + k * kRam, kRam, ram_.data(), true, true);
            for (uint32_t k : {0x04000000u, 0x04800000u, 0x06000000u, 0x06800000u}) m.ligar(s + k, kVram, vram_.m.data(), true, false);
            m.ligar(s, 0x200000, rom_.data(), true, false);
        }
        // O PC leva os modos da FPU nos bits 30 e 28: o código aparece em todos eles.
        for (uint32_t s : {0u, 0x80000000u, 0xA0000000u}) for (uint32_t modo = 0; modo < 4; modo++) {
            if (mmu_ && mapeado(s)) continue;
            const uint32_t b = s | (modo & 1) << 28 | (modo >> 1) << 30;
            for (uint32_t k = 0; k < 4 * kRam; k += 4096) m.codigo[(b + 0x0C000000 + k) >> 12] = ram_.data() + (k & (kRam - 1));
            for (uint32_t k = 0; k < 0x200000; k += 4096) m.codigo[(b + k) >> 12] = rom_.data() + k;
        }
        na_tlb_.clear();
    }
    // Entre fatias: o código traduzido com e sem MMU é diferente, e cada um tem o seu cache.
    void trocar_mmu() {
        mmu_ = trad4_.mmu = ref4_.mmu = m_.mmucr & 1;
        if (mmu_ && !mmu_vista_) mmu_vista_ = true, anotar("Dreamcast: o jogo ligou a MMU do SH-4 (é um jogo de Windows CE).");
        largar_desenho();
        const std::string aviso = sh_.aviso;
        sh_.fechar();
        montar_mapa();
        if (mmu_) remapear();
        sh_.abrir_cache(op_, pasta_, trad4_);
        sh_.criar(op_, trad4_, ref4_, 48u << 20);
        if (sh_.aviso.empty()) sh_.aviso = aviso;
    }
    // Qual entrada vale para o endereço, no modo e no processo de agora.
    bool casa(const Tlb::Entrada& e, uint32_t v) const {
        if (!(e.baixo & kTlbV) || ((v ^ e.alto) & ~(pagina_de(e.baixo) - 1) & 0xFFFFFC00)) return false;
        return vale(e);
    }
    bool vale(const Tlb::Entrada& e) const { return (e.baixo & kTlbSH) || !((e.alto ^ m_.pteh) & 255) || ((m_.mmucr & 0x100) && privilegiado()); }
    // O mapa inteiro pela TLB; o executor só fica sabendo das páginas que mudaram.
    void remapear() {
        priv_mapa_ = privilegiado();
        jit::Mapa& m = sh_.mapa;
        struct Pag { uint32_t p; uint8_t *l, *e; };
        std::vector<Pag> antes;
        antes.reserve(na_tlb_.size());
        for (uint32_t p : na_tlb_) antes.push_back({p, m.ler[p], m.esc[p]}), m.ler[p] = m.esc[p] = nullptr;
        std::vector<uint32_t> novas;
        for (const Tlb::Entrada& e : tlb_.e) {
            const uint32_t tam = pagina_de(e.baixo), v = e.alto & ~(tam - 1) & 0xFFFFFC00, f = e.baixo & 0x1FFFFC00 & ~(tam - 1);
            if (!(e.baixo & kTlbV) || tam < 4096 || !mapeado(v) || !vale(e) || (!priv_mapa_ && !(e.baixo & 0x40))) continue;
            const uint32_t onde = f >> 26;
            if (onde != 3 && !(onde == 1 && !(f & 0x01000000))) continue;
            const bool grava = onde == 3 && (e.baixo & kTlbD) && (e.baixo & 0x20);
            for (uint32_t o = 0; o < tam; o += 4096) {
                const uint32_t p = (v + o) >> 12;
                if (m.ler[p]) continue;
                m.ler[p] = onde == 3 ? &ram_[(f + o) & (kRam - 1)] : &vram_.m[(f + o) & (kVram - 1)];
                m.esc[p] = grava ? m.ler[p] : nullptr;
                novas.push_back(p);
            }
        }
        const auto avisar = [&](uint32_t p) {
            // O PC só cabe sem os bits 30 e 28, que são os do modo: a página aparece nos quatro.
            const bool cod = !(p & 0xD0000);
            if (cod) for (uint32_t q : {0u, 0x10000u, 0x40000u, 0x50000u}) {
                uint8_t* c = m.ler[p] >= ram_.data() && m.ler[p] < ram_.data() + kRam ? m.ler[p] : nullptr;
                if (m.codigo[p | q] == c) continue;
                m.codigo[p | q] = c;
                if (sh_.exec) sh_.exec->codigo_mudou(p | q);
            }
            if (sh_.exec) sh_.exec->mapa_mudou(p, 1);
        };
        for (const Pag& x : antes) if (m.ler[x.p] != x.l || m.esc[x.p] != x.e) avisar(x.p);
        for (uint32_t p : novas) avisar(p);   // a que já estava igual não muda nada
        na_tlb_ = std::move(novas);
    }
    void ldtlb() {
        const uint32_t urc = m_.mmucr >> 10 & 63, urb = m_.mmucr >> 18 & 63;
        tlb_.e[urc] = {m_.pteh & 0xFFFFFCFF, m_.ptel & 0x1FFFFDFF};
        const uint32_t n = (urc + 1) & 63;   // no chip anda a cada acesso; aqui, a cada troca
        m_.mmucr = (m_.mmucr & ~0xFC00u) | (urb && n >= urb ? 0 : n) << 10;
        if (mmu_) remapear();
    }
    // As duas TLB como memória: 0xF6 (endereço) e 0xF7 (dados). A de instruções, 0xF2 e 0xF3, acompanha a outra.
    uint32_t ler_tlb(uint32_t e) const {
        const Tlb::Entrada& t = tlb_.e[e >> 8 & 63];
        if (e >> 24 == 0xF6) return t.alto | (t.baixo & kTlbV) | (t.baixo & kTlbD) << 7;
        if (e >> 24 == 0xF7) return e & 0x800000 ? tlb_.ptea : t.baixo;
        return 0;
    }
    void esc_tlb(uint32_t e, uint32_t v) {
        Tlb::Entrada& t = tlb_.e[e >> 8 & 63];
        const auto vd = [&](uint32_t b) { return (b & ~(kTlbV | kTlbD)) | (v & 0x100) | (v >> 7 & kTlbD); };
        if (e >> 24 == 0xF6 && (e & 0x80)) {   // associativa: acha a página e muda só V e D
            for (Tlb::Entrada& x : tlb_.e)
                if ((x.baixo & kTlbV) && !((v ^ x.alto) & ~(pagina_de(x.baixo) - 1) & 0xFFFFFC00) && ((x.baixo & kTlbSH) || !((x.alto ^ v) & 255) || ((m_.mmucr & 0x100) && privilegiado()))) x.baixo = vd(x.baixo);
        } else if (e >> 24 == 0xF6) t.alto = v & 0xFFFFFCFF, t.baixo = vd(t.baixo);
        else if (e >> 24 == 0xF7 && !(e & 0x800000)) t.baixo = v & 0x1FFFFDFF;
        else return;
        if (mmu_) remapear();
    }
    void faltou(uint32_t cod, uint32_t desl, uint32_t end) {
        if (!falta_.tem) falta_ = {true, cod, desl, end};
        sh_.ctx.regs[jit::kRegCodigoEscrito] |= sh::kFaltou;
        sh_.exec->sair();
    }
    bool virtual_para(uint32_t v, bool escreve, uint32_t& f) {
        const uint32_t w = escreve ? 0x20 : 0;
        for (const Tlb::Entrada& e : tlb_.e) {
            if (!casa(e, v)) continue;
            const uint32_t pr = e.baixo >> 5 & 3;
            if (privilegiado() ? escreve && !(pr & 1) : pr < 2 || (escreve && pr != 3)) return faltou(0xA0 + w, 0x100, v), false;
            if (escreve && !(e.baixo & kTlbD)) return faltou(0x80, 0x100, v), false;   // a primeira gravação na página
            const uint32_t tam = pagina_de(e.baixo);
            f = (e.baixo & 0x1FFFFC00 & ~(tam - 1)) | (v & (tam - 1));
            return true;
        }
        return faltou(0x40 + w, 0x400, v), false;
    }
    void levantar() {   // entre fatias: o PC já é o da instrução que faltou
        falta_.tem = false;
        m_.expevt = falta_.cod, m_.tea = falta_.end;
        m_.pteh = (m_.pteh & 255) | (falta_.end & 0xFFFFFC00);
        sh::excecao_sh4(sh_.ctx, falta_.desl);
    }

    // ------------------------------------------------------------ memória e registradores do console
    uint32_t ler(uint32_t e, uint32_t l) {
        const uint32_t masc = l == 32 ? ~0u : (1u << l) - 1;
        if (mmu_ && mapeado(e)) {
            uint32_t f;
            if (!virtual_para(e, false, f)) return 0;
            e = f | 0xA0000000;
        }
        if (e >= 0xE0000000) return ler_p4(e, l) & masc;
        if ((e >> 26) == 0x1F) { uint32_t v = 0; std::memcpy(&v, &m_.ocram[ocram(e)], l / 8); return v; }
        const uint32_t a = e & 0x1FFFFFFF;
        uint32_t v = 0;
        switch (a >> 26) {
            case 0:
                if (a < 0x200000) { std::memcpy(&v, &rom_[a], l / 8); return v; }
                if (a < 0x240000) { std::memcpy(&v, &flash_[a & 0x1FFFF], l / 8); return v; }
                if (a >= 0x800000 && a < 0x1000000) { std::memcpy(&v, &som_ram_[a & (kSomRam - 1)], l / 8); return v; }
                return ler_reg(a & ~3u) >> (a & 3) * 8 & masc;
            case 1: {
                const uint32_t o = a & 0x01000000 ? Vram::de32(a & (kVram - 1)) : a & (kVram - 1);
                if (pendente_ && pisa(o, 8)) largar_desenho();
                std::memcpy(&v, &vram_.m[o], l / 8);
                return v;
            }
            case 3: std::memcpy(&v, &ram_[a & (kRam - 1)], l / 8); return v;
            case 7: return ler_p4(a | 0xE0000000, l) & masc;
        }
        return 0;
    }
    void esc(uint32_t e, uint32_t v, uint32_t l) {
        if (mmu_ && mapeado(e)) {
            uint32_t f;
            if (!virtual_para(e, true, f)) return;
            e = f | 0xA0000000;
        }
        if (e >= 0xE0000000) return esc_p4(e, v, l);
        if ((e >> 26) == 0x1F) { std::memcpy(&m_.ocram[ocram(e)], &v, l / 8); return; }
        const uint32_t a = e & 0x1FFFFFFF;
        switch (a >> 26) {
            case 0:
                if (a < 0x200000) return;
                if (a < 0x240000) return;   // a memória de ajustes só muda pela BIOS
                if (a >= 0x800000 && a < 0x1000000) {
                    std::memcpy(&som_ram_[a & (kSomRam - 1)], &v, l / 8);
                    if (arm_.exec) arm_.exec->escrita_externa(som_ram_.data(), a & (kSomRam - 1));
                    return;
                }
                return esc_reg(a & ~3u, l == 32 ? v : v << (a & 3) * 8, l == 32 ? ~0u : ((1u << l) - 1) << (a & 3) * 8);
            case 1: {
                const uint32_t o = a & 0x01000000 ? Vram::de32(a & (kVram - 1)) : a & (kVram - 1);
                esc_vram(o, &v, l / 8);
                return;
            }
            case 3: na_ram(a, &v, l / 8); return;
            case 4: {   // escrita solta no TA: junta o bloco
                m_.sq[0][a >> 2 & 7] = v;
                if ((a & 0x1C) == 0x1C) area4(a & ~31u, m_.sq[0], 1);
                return;
            }
            case 7: return esc_p4(a | 0xE0000000, v, l);
        }
    }
    uint32_t ocram(uint32_t e) const { return (m_.ccr & 0x80 ? e >> 13 & 0x1000 : e >> 1 & 0x1000) | (e & 0xFFF); }

    uint32_t ler_reg(uint32_t a) {
        if (a >= 0x5F8000 && a < 0x5FA000) {
            const uint32_t o = a & 0x1FFC;
            if (o == RSpgEstado) return spg_estado();
            return reg(o);
        }
        if (a >= 0x700000 && a < 0x708000) return aica_.ler(a & 0x7FFF);
        switch (a & ~0xFFu) {
            case 0x710000: { const uint32_t s = m_.rtc + (uint32_t)(agora() / kHz); return (a & 0xFF) == 0 ? s >> 16 : (a & 0xFF) == 4 ? s & 0xFFFF : 0; }
            case 0x5F6800: {
                const uint32_t o = a & 0xFF;
                if (o == 0x80 || o == 0x8C) return 0;       // filas sempre vazias
                if (o == 0x9C) return 0x0B;
                return m_.c2d[o >> 2];
            }
            case 0x5F6900: {
                const uint32_t o = a & 0xFF, ext = istext();
                if (o == 0) return m_.istnrm | (ext ? 1u << 30 : 0) | (m_.isterr ? 1u << 31 : 0);
                if (o == 4) return ext;
                if (o == 8) return m_.isterr;
                if (o >= 0x10 && o < 0x3C && (o & 15) < 12) return m_.iml[((o >> 4) - 1) * 3 + (o >> 2 & 3)];
                if (o == 0x40 || o == 0x44) return m_.pdt[o >> 2 & 1];
                if (o == 0x50 || o == 0x54) return m_.g2dt[o >> 2 & 1];
                return 0;
            }
            case 0x5F6C00: return (a & 0xFF) == 0xF4 ? m_.mp[4 / 4] : m_.mp[(a & 0xFF) >> 2];
            case 0x5F7000: { const uint32_t v = leitor_.ler(a & 0xFF); ver_irq(); return v; }   // o leitor direto pelos registradores
            case 0x5F7400: return m_.g1[(a & 0xFF) >> 2];
            case 0x5F7800: return (a & 0xFF) == 0x80 ? 0x12 : m_.g2[(a & 0xFF) >> 2];
            case 0x5F7C00: return (a & 0xFF) == 0x80 ? 1 : m_.pd[(a & 0xFF) >> 2];
            case 0x5F0000: {
                const uint32_t o = (a & 0x3F) >> 2;
                if (o == 5) { const uint32_t f = m_.chamar; m_.chamar = 0; return f; }
                if (o == 6) return m_.chamar_arg;
                if (o == 7) return m_.resposta;
                return m_.porta[o];
            }
        }
        return 0;
    }
    void esc_reg(uint32_t a, uint32_t v, uint32_t masc) {
        if (a >= 0x5F8000 && a < 0x5FA000) return esc_pvr(a & 0x1FFC, v);
        if (a >= 0x700000 && a < 0x708000) {
            if (!(masc & 0xFFFF)) return;
            const uint8_t antes = aica_.e.armreset;
            aica_.esc(a & 0x7FFF, v, masc & 0xFFFF);
            if (antes && !aica_.e.armreset) reiniciar_arm();
            return ver_irq();
        }
        const uint32_t o = a & 0xFF, k = o >> 2;
        switch (a & ~0xFFu) {
            case 0x710000:
                if (o == 0) m_.rtc = (m_.rtc & 0xFFFF) | v << 16;
                else if (o == 4) m_.rtc = ((m_.rtc & 0xFFFF0000) | (v & 0xFFFF)) - (uint32_t)(agora() / kHz);
                return;
            case 0x5F6800:
                m_.c2d[k] = v;
                if (o == 8 && (v & 1)) dma_ch2();
                else if (o == 0x20 && (v & 1)) dma_sort();
                else if (o == 0x90 && (v & 0xFFFF) == 0x7611) m_.reiniciar = 1, parar();
                return;
            case 0x5F6900:
                if (o == 0) m_.istnrm &= ~v;
                else if (o == 8) m_.isterr &= ~v;
                else if (o >= 0x10 && o < 0x3C && (o & 15) < 12) m_.iml[((o >> 4) - 1) * 3 + (o >> 2 & 3)] = v;
                else if (o == 0x40 || o == 0x44) m_.pdt[o >> 2 & 1] = v;
                else if (o == 0x50 || o == 0x54) m_.g2dt[o >> 2 & 1] = v;
                return ver_irq();
            case 0x5F6C00:
                m_.mp[k] = v;
                if (o == 0x18) { m_.mp[k] = 0; if ((v & 1) && (m_.mp[0x14 / 4] & 1)) dma_maple(); }
                return;
            case 0x5F7000: {
                const uint64_t antes = leitor_.proximo();
                leitor_.esc(o, v, agora());
                if (leitor_.proximo() < antes) parar();
                return ver_irq();
            }
            case 0x5F7400:
                m_.g1[k] = v;
                if (o == 0x18 && !(v & m_.g1[5] & 1)) m_.g1[k] = 0;
                else if (o == 0x18) leitor_.pedir_dma(true, agora(), LeitorGd::custo(m_.g1[2])), parar();
                else if (o == 0x14 && !(v & 1)) leitor_.pedir_dma(false, 0, 0), m_.g1[6] = 0;
                return;
            case 0x5F7800:
                m_.g2[k] = v;
                if (o < 0x80 && (o & 0x1F) == 0x18) { m_.g2[k] = 0; if ((v & 1) && (m_.g2[k - 1] & 1)) dma_g2(o >> 5); }
                return;
            case 0x5F7C00:
                m_.pd[k] = v;
                if (o == 0x18) { m_.pd[k] = 0; if ((v & 1) && (m_.pd[0x14 / 4] & 1)) dma_pvr(); }
                return;
            case 0x5F0000:
                m_.porta[(a & 0x3F) >> 2] = v;
                if ((a & 0x3F) == 0x10) chamada_da_bios(v);
                return;
        }
    }
    void esc_pvr(uint32_t o, uint32_t v) {
        switch (o) {
            case RId: case RRevisao: case RSpgEstado: case RTaItp: case RTaProxOpb: case RYuvCont: return;
            case RDesenhar: comecar_desenho(); parar(); return;
            case RTaInicio: if (v >> 31) ta_lista_nova(false); return;
            case RTaCont: if (v >> 31) ta_lista_nova(true); return;
            case RReset: if (v & 1) m_.ta_lista = ~0u, m_.ta_meio = 0; reg(o) = v; return;
        }
        reg(o) = v;
        if (o == RYuvBase) m_.yuv_x = m_.yuv_y = m_.yuv_n = 0, reg(RYuvCont) = 0;
        else if (o == RSpgCarga || o == RSpgCtrl || o == RFbLer) mudar_video();
    }

    uint32_t arm_ler(uint32_t e) {
        e &= 0xFFFFFC;
        if (e >= 0x800000 && e < 0x808000) return aica_.ler(e & 0x7FFF);
        return 0;
    }
    void arm_esc(uint32_t e, uint32_t v, uint32_t masc) {
        e &= 0xFFFFFC;
        if (e < 0x800000 || e >= 0x808000 || !(masc & 0xFFFF)) return;
        const bool antes = aica_.fiq();
        aica_.esc(e & 0x7FFF, v, masc & 0xFFFF);
        if (aica_.fiq() && !antes) arm_.exec->sair(), arm_.ctx.regs[jit::kRegCodigoEscrito] = 1;
    }

    // ------------------------------------------------------------ BIOS livre
    void chamada_da_bios(uint32_t qual) {
        const uint32_t r4 = m_.porta[0], r5 = m_.porta[1], r6 = m_.porta[2], r7 = m_.porta[3];
        uint32_t& r = m_.resposta;
        r = 0;
        switch (qual) {
            case 0:   // informações: o número do console
                if (r7 == 3) r = 0x8C000068;
                else if (r7 == 2) r = 0;
                return;
            case 1: r = m_.porta[8] ? 0 : 0xA0100020; return;   // r1: 0 = o endereço; 1 e 2 = pegar e soltar
            case 2: r = ajustes(r7, r4, r5, r6); return;
            case 3: r = r6 == 0 ? disco(r7, r4, r5) : 0; return;
            case 4: if (r4 == 1 || r4 == 0) m_.reiniciar = r4 == 1, parar(); r = r4 == 0 ? 0xC0BEBC : 0; return;
            case 127: m_.reiniciar = 1, parar(); return;
        }
    }
    uint32_t ajustes(uint32_t f, uint32_t r4, uint32_t r5, uint32_t r6) {
        static constexpr uint32_t kIni[5] = {0x1A000, 0x18000, 0x1C000, 0x10000, 0}, kTam[5] = {0x2000, 0x2000, 0x4000, 0x8000, 0x10000};
        const auto ok = [&](uint32_t o, uint32_t n) { return o < 0x20000 && n <= 0x20000 - o; };
        switch (f) {
            case 0: if (r4 > 4) return ~0u; e32(r5, kIni[r4]), e32(r5 + 4, kTam[r4]); return 0;
            case 1:
                if (!ok(r4, r6)) return ~0u;
                for (uint32_t k = 0; k < r6; k++) dma_grava(r5 + k, flash_[r4 + k], 8);
                return r6;
            case 2:
                if (!ok(r4, r6)) return ~0u;
                for (uint32_t k = 0; k < r6; k++) flash_[r4 + k] &= (uint8_t)dma_le(r5 + k, 8);
                return r6;
            case 3: for (uint32_t k = 0; k < 5; k++) if (kIni[k] == r4) { std::fill_n(&flash_[r4], kTam[k], 0xFF); return 0; } return ~0u;
        }
        return ~0u;
    }

    enum Gd : uint32_t { GdPio = 16, GdDma, GdToc, GdToc2, GdTocar, GdTocar2, GdPausa, GdSoltar, GdInicio, GdAbrir = 26, GdBuscar, GdDmaAos, GdModo = 30, GdPorModo, GdVarrer, GdParar, GdSubcodigo, GdSessao, GdEstado, GdPioAos, GdDmaFluxo, GdPioFluxo, GdVersao };
    static constexpr uint32_t kOciosa = 0, kAndando = 1, kCompleta = 2, kSegue = 3;
    uint32_t disco(uint32_t f, uint32_t r4, uint32_t r5) {
        Comando& g = m_.gd;
        switch (f) {
            case 0: {   // manda um comando; devolve o número dele
                if (g.estado == kAndando || g.estado == kSegue) return 0;
                g = Comando{};
                g.id = ++m_.gd_id ? m_.gd_id : ++m_.gd_id, g.cmd = r4, g.estado = kAndando;
                if (r5) for (uint32_t k = 0; k < 4; k++) g.p[k] = r32(r5 + 4 * k);
                m_.t_gd = agora() + tempo_gd(g);
                parar();
                return g.id;
            }
            case 1: {   // como está o comando
                for (uint32_t k = 0; k < 4 && r5; k++) e32(r5 + 4 * k, 0);
                if (r4 != g.id || !g.id) { if (r5) e32(r5, 5); return ~0u; }
                if (r5) e32(r5 + 8, g.feito);
                if (g.erro) { if (r5) e32(r5, g.erro), e32(r5 + 4, 0); g.erro = 0, g.estado = kOciosa; return ~0u; }
                if (g.estado == kCompleta) { g.estado = kOciosa; return kCompleta; }
                return g.estado;
            }
            case 2: return 0;
            case 3: g = Comando{}, m_.t_gd = kNunca; return 0;
            case 4: {   // estado e tipo do disco
                const uint32_t est = leitor_.e.aberta ? 6 : !disco_.aberto() ? 7 : g.estado == kAndando ? 0 : m_.cd_toca == 1 ? 3 : m_.cd_toca == 2 ? 1 : m_.escrito ? 1 : 2;
                e32(r4, est), e32(r4 + 4, disco_.aberto() ? disco_.tipo() : 0);
                return 0;
            }
            case 5: m_.volta_dma = r4, m_.volta_dma_arg = r5; if (r4) m_.chamar = r4, m_.chamar_arg = r5; return 0;
            case 6: case 12: {   // pede mais um pedaço de uma leitura aos poucos
                if (r4 != g.id || g.estado != kSegue) return ~0u;
                const uint32_t para = r32(r5), n = r32(r5 + 4);
                if (n > g.resta) return ~0u;
                fluxo(para, n);
                if (f == 6) { m_.istnrm |= IrqGd, ver_irq(); if (m_.volta_dma) m_.chamar = m_.volta_dma, m_.chamar_arg = m_.volta_dma_arg; }
                else if (m_.volta_pio) m_.chamar = m_.volta_pio, m_.chamar_arg = m_.volta_pio_arg;
                return 0;
            }
            case 7: case 13: if (r5) e32(r5, 0); return r4 == g.id ? 0 : ~0u;   // a transferência já acabou
            case 8: if (r4 != g.id) return ~0u; g.estado = kOciosa, m_.t_gd = kNunca; if (g.cmd == GdTocar || g.cmd == GdTocar2) m_.cd_toca = 0; return 0;
            case 9: g = Comando{}, m_.t_gd = kNunca, m_.cd_toca = 0; return 0;
            case 10:
                if (r32(r4) == 0) { for (uint32_t k = 1; k < 4; k++) m_.gd_setor[k] = r32(r4 + 4 * k); return m_.gd_setor[3] == 2048 || m_.gd_setor[3] == 2352 || m_.gd_setor[3] == 0 ? 0 : ~0u; }
                e32(r4 + 4, 0x2000), e32(r4 + 8, m_.gd_setor[2]), e32(r4 + 12, 2048);
                return 0;
            case 11: m_.volta_pio = r4, m_.volta_pio_arg = r5; return 0;
        }
        return 0;
    }
    uint64_t tempo_gd(const Comando& g) const {
        switch (g.cmd) {
            case GdPio: case GdDma: return (op_.ot.disco ? 15000 : 60000) + (uint64_t)std::min(g.p[1], 8192u) * LeitorGd::setor();
            case GdDmaAos: case GdPioAos: case GdDmaFluxo: case GdPioFluxo: return 100000;
            case GdInicio: return 200000;
            default: return 20000;
        }
    }
    bool ler_setores(uint32_t fad, uint32_t n, uint32_t para) {
        uint8_t s[2048];
        for (uint32_t k = 0; k < n; k++, para += 2048) {
            if (!disco_.dados(fad + k, s)) return false;
            na_ram(para, s, 2048);
        }
        return true;
    }
    void fluxo(uint32_t para, uint32_t n) {   // bytes de uma leitura aos poucos
        Comando& g = m_.gd;
        uint8_t s[2048];
        for (uint32_t k = 0, q; k < n; k += q) {
            const uint32_t o = g.feito + k;
            q = std::min(n - k, 2048 - (o & 2047));
            if (!disco_.dados(g.p[0] + o / 2048, s)) std::memset(s, 0, sizeof s);
            na_ram(para + k, s + (o & 2047), q);
        }
        g.feito += n, g.resta -= n;
        if (!g.resta) g.estado = kCompleta;
    }
    void andar_gd() {
        Comando& g = m_.gd;
        if (g.estado != kAndando) return;
        g.estado = kCompleta;
        const auto gravar = [&](uint32_t para, const uint8_t* d, uint32_t n) { for (uint32_t k = 0; k < n; k++) dma_grava(para + k, d[k], 8); };
        if (!disco_.aberto() && g.cmd != GdVersao && g.cmd != GdModo) { g.erro = 2; return; }   // sem disco
        if (leitor_.avisar_troca() && g.cmd != GdVersao) { g.erro = 6; return; }                 // o disco mudou
        switch (g.cmd) {
            case GdPio: case GdDma:
                m_.cd_toca = 0, m_.escrito = 1;
                if (!ler_setores(g.p[0] & 0xFFFFFF, g.p[1], g.p[2])) { g.erro = 5; break; }
                g.feito = g.p[1] * 2048;
                if (g.cmd == GdDma) pedir(IrqGd);
                break;
            case GdDmaAos: case GdPioAos: case GdDmaFluxo: case GdPioFluxo:
                m_.cd_toca = 0, m_.escrito = 1;
                g.p[0] &= 0xFFFFFF, g.resta = g.p[1] * 2048, g.feito = 0;
                if (g.resta) g.estado = kSegue;
                break;
            case GdToc: case GdToc2: {
                uint8_t t[408];
                const bool alta = g.p[0] & 1;
                if (alta && !disco_.gd()) { g.erro = 5; break; }
                disco_.indice(alta, t);
                for (int k = 0; k < 408; k += 4) std::swap(t[k], t[k + 3]), std::swap(t[k + 1], t[k + 2]);   // a BIOS entrega em palavras: controle e FAD
                gravar(g.p[1], t, 408), g.feito = 408;
                break;
            }
            case GdTocar: case GdTocar2: {
                if (g.cmd == GdTocar) {
                    const Disco::Faixa *a = disco_.numero((int)g.p[0]), *b = disco_.numero((int)g.p[1]);
                    if (!a || !b) { g.erro = 5; break; }
                    m_.cd_ini = a->inicio, m_.cd_fim = b->fim;
                } else m_.cd_ini = g.p[0], m_.cd_fim = g.p[1];
                m_.cd_voltas = g.p[2] & 15, m_.cd_fad = m_.cd_ini, m_.cd_pos = 0, m_.cd_toca = 1, m_.escrito = 1;
                break;
            }
            case GdPausa: if (m_.cd_toca == 1) m_.cd_toca = 2; break;
            case GdSoltar: if (m_.cd_toca == 2) m_.cd_toca = 1; break;
            case GdInicio: m_.cd_toca = 0, m_.escrito = 1; break;
            case GdBuscar: m_.cd_toca = 2, m_.cd_fad = g.p[0], m_.cd_pos = 0; break;
            case GdParar: m_.cd_toca = 0, m_.escrito = 0; break;
            case GdModo: for (uint32_t k = 0; k < 4; k++) e32(g.p[0] + 4 * k, m_.gd_modo[k]); g.feito = 10; break;
            case GdPorModo: for (uint32_t k = 0; k < 4; k++) m_.gd_modo[k] = g.p[k]; break;
            case GdSubcodigo: {
                uint8_t s[100];
                const uint32_t n = leitor_.subcodigo(g.p[0] & 15, disco_.base(), s);
                gravar(g.p[2], s, std::min(n, g.p[1] ? g.p[1] : n)), g.feito = n;
                break;
            }
            case GdSessao: {
                const uint32_t fad = g.p[0] ? disco_.base() : disco_.fim(disco_.gd());
                const uint8_t s[6] = {1, 0, (uint8_t)(g.p[0] ? 1 : disco_.gd() ? 2 : 1), (uint8_t)(fad >> 16), (uint8_t)(fad >> 8), (uint8_t)fad};
                gravar(g.p[2] ? g.p[2] : g.p[1], s, 6), g.feito = 6;
                break;
            }
            case GdEstado: {
                const Disco::Faixa* f = disco_.faixa(m_.cd_fad);
                e32(g.p[0], m_.cd_toca == 1 ? 3 : 1), e32(g.p[1], m_.cd_voltas), e32(g.p[2], f ? (uint32_t)f->numero | (f->audio ? 0u : 4u) << 8 : 1), e32(g.p[3], m_.cd_fad);
                g.feito = 10;
                break;
            }
            case GdVersao: { static constexpr uint8_t kV[29] = "GDC Version 1.10 1999-03-31\2"; gravar(g.p[0], kV, 28), g.feito = 28; break; }
            default: break;
        }
    }
    void som_do_cd(int16_t* s) {
        if (!m_.cd_pos || cd_tem_ != m_.cd_fad) disco_.audio(m_.cd_fad, cd_), cd_tem_ = m_.cd_fad;
        s[0] = cd_[m_.cd_pos * 2], s[1] = cd_[m_.cd_pos * 2 + 1];
        if (++m_.cd_pos < 588) return;
        m_.cd_pos = 0;
        if (++m_.cd_fad < m_.cd_fim) return;
        if (m_.cd_voltas) m_.cd_fad = m_.cd_ini, m_.cd_voltas -= m_.cd_voltas != 15;
        else m_.cd_toca = 3;
    }

    CpuTraduzida sh_, arm_;
    sh::TradutorSh4 trad4_;
    sh::InterpretadorSh4 ref4_;
    arm::Tradutor trad7_{arm::Variante::V4T};
    arm::Interpretador ref7_{arm::Variante::V4T};
    sh::Ganchos ganchos_;
    Aica aica_;
    Maple maple_;
    Vram vram_;
    Disco disco_, novo_;
    int tampa_ = 0;                // quadros até a tampa fechar (D-387)
    Tlb tlb_{};
    Falta falta_{};
    bool mmu_ = false, mmu_vista_ = false, priv_mapa_ = true;
    std::vector<uint32_t> na_tlb_;   // páginas do mapa que vieram da TLB
    std::vector<ListaTa> listas_;
    dc::Quadro quadro_;
    std::unique_ptr<DesenhistaPvr> des_;
    std::array<uint32_t, 7> saida_{};
    // D-405: o desenho na segunda thread de vídeo
    ListaTa lista_v_;
    std::vector<uint32_t> reg_v_;
    std::unique_ptr<Vram> vram_v_;
    std::vector<uint8_t> pix_;               // o quadro pronto, no formato da memória de vídeo
    uint32_t pix_linha_ = 0, pix_n_ = 0, senha_montar_ = 0, pend_ini_ = 0, pend_fim_ = 0, idade_ = 0;
    uint64_t t_comeco_ = 0;
    bool falta_tempo_ = false, pendente_ = false, video_thread_ = g3d::FilaVideo::de_fabrica;
    Maquina m_{};
    LeitorGd leitor_{disco_, {m_.cd_toca, m_.cd_fad, m_.cd_ini, m_.cd_fim, m_.cd_voltas, m_.cd_pos, m_.escrito}};
    std::vector<uint8_t> ram_, som_ram_, rom_, flash_, ini_, prog_;
    std::vector<uint32_t> reg_, tela_;
    int16_t cd_[588 * 2] = {};
    uint32_t cd_tem_ = ~0u, regiao_ = 1, idioma_ = 1, fim_elf_ = 0;
    Alta alta_[3];
    size_t alta_vez_ = 0, triangulos_ = 0;
    const uint32_t* pontos_ = nullptr;   // a imagem do desenho que acabou de chegar
    uint32_t larg_dada_ = 640, alt_dada_ = 480;
    bool aberto_ = false, elf_ = false, desenhando_ = false, quer_placa_ = true, guardar_serial_ = false;
    std::string pasta_bios_, pasta_, texto_bios_, opcao_bios_ = "auto", cabo_ = "auto", opcao_regiao_ = "auto", erro_, serial_;
    mutable g3d::FilaVideo fila_;   // por último: a thread para antes de o resto sumir
};

}  // namespace

std::unique_ptr<Core> criar_nucleo_dc(const std::string& pasta_bios) { return std::make_unique<NucleoDc>(pasta_bios); }

}  // namespace rhemu
