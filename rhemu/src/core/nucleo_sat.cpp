// RH-Emu — núcleo do Saturn (Prompt 5, D-133 a D-137): dois SH-2 e o 68000 do som pelo tradutor, na mesma máquina. O SMPC, o DSP do
// SCU, o bloco do CD e o SCSP seguem o MAME (BSD-3); o resto do SCU, o VDP1, o VDP2, a BIOS livre e este arquivo são nossos.
//
// O tempo é contado em ciclos do SH-2. Cada fatia vai até o próximo evento, no máximo kFatia ciclos: o mestre anda primeiro, o
// escravo anda o mesmo tanto e o DSP do SCU, a metade. O 68000 anda no fim de cada amostra de som. As DMAs copiam tudo na hora e
// avisam que acabaram depois do tempo que levariam.
//
// BIOS: a do dono em bios/ (mpr-17933.bin, sega_101.bin ou saturn_bios.bin), se houver; senão, a nossa (sat/bios).
// Opções (além das de cpu_traduzida.hpp): bios = auto | livre; controle = auto | padrao | 3d; cartucho = auto | nenhum | 1m | 4m;
// video3d = auto | placa | processador; idioma = 0 a 5; regiao = auto | j | u | e | t; video_thread = 1 | 0 (D-402); video_desenho = 0
// (só para medir: nada é desenhado).
#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <ctime>
#include <filesystem>

#include "cpu_traduzida.hpp"
#include "m68k/interpretador.hpp"
#include "m68k/m68k.hpp"
#include "m68k/tradutor.hpp"
#include "rhemu/util.hpp"
#include "sat/bios_livre.hpp"
#include "sat/cd.hpp"
#include "sat/scsp.hpp"
#include "sat/scu_dsp.hpp"
#include "sat/sh2_chip.hpp"
#include "sat/smpc.hpp"
#include "sat/vdp1.hpp"
#include "sat/vdp2.hpp"
#include "sh/interpretador.hpp"
#include "sh/tradutor.hpp"

namespace rhemu {

namespace {
using namespace sat;

constexpr uint32_t kFatia = 256, kRamAlta = 0x100000, kRamBaixa = 0x100000, kSomRam = 0x80000, kSave = 0x8000, kBios = 0x80000;

// Interrupções do SCU
enum IrqScu : uint32_t { ScuVbi, ScuVbo, ScuHbi, ScuT0, ScuT1, ScuDspFim, ScuSom, ScuSmpc, ScuPad, ScuDma2, ScuDma1, ScuDma0, ScuIlegal, ScuVdp1, ScuCd = 16 };
constexpr uint8_t kNivel[32] = {15, 14, 13, 12, 11, 10, 9, 8, 8, 6, 6, 5, 3, 2, 0, 0, 7, 7, 7, 7, 4, 4, 4, 4, 1, 1, 1, 1, 1, 1, 1, 1};
constexpr uint8_t kFator[7] = {ScuVbi, ScuVbo, ScuHbi, ScuT0, ScuT1, ScuSom, ScuVdp1};

inline uint32_t be16(const uint8_t* p) { return (uint32_t)p[0] << 8 | p[1]; }
inline uint32_t be32(const uint8_t* p) { return be16(p) << 16 | be16(p + 2); }
inline uint32_t le_be(const uint8_t* p, uint32_t larg) { return larg == 8 ? *p : larg == 16 ? be16(p) : be32(p); }
inline void por_be(uint8_t* p, uint32_t v, uint32_t larg) { for (uint32_t k = larg / 8; k-- > 0; v >>= 8) p[k] = (uint8_t)v; }

class NucleoSat final : public NucleoTraduzido {
public:
    explicit NucleoSat(std::string pasta_bios) : pasta_bios_(std::move(pasta_bios)) {
        rom_.resize(kBios), alta_.resize(kRamAlta), baixa_.resize(kRamBaixa), som_ram_.resize(kSomRam), vram2_.resize(kVram2), save_.resize(kSave, 0);
        for (int k = 0; k < 2; k++) {
            lado_[k] = {this, k};
            jit::Mapa& m = cpu_[k].mapa;
            m.preparar(32, 12);
            m.grande_endian = true;
            m.chip = &lado_[k];
            m.chip_ler = [](void* p, uint32_t e) -> uint32_t { auto& l = *static_cast<Lado*>(p); return l.n->ler(l.k, e, 8); };
            m.chip_esc = [](void* p, uint32_t e, uint32_t v) { auto& l = *static_cast<Lado*>(p); l.n->esc(l.k, e, v & 0xFF, 8); };
            m.chip_ler_larg = [](void* p, uint32_t e, uint32_t t) -> uint32_t { auto& l = *static_cast<Lado*>(p); return l.n->ler(l.k, e, t); };
            m.chip_esc_larg = [](void* p, uint32_t e, uint32_t v, uint32_t t) { auto& l = *static_cast<Lado*>(p); l.n->esc(l.k, e, v, t); };
            // Leituras sem efeito, paradas até o próximo evento (D-246): SMPC, estado do CD, VDP1, VDP2 (TVSTAT), pedidos da SCU e o
            // FTCSR do próprio SH-2, que diz até quando. Fora: a trava do HV, os dados do CD, o DSP e as contagens.
            m.espera = true;
            m.fixas = {{0x00100000, 0x00100080, 0x07FFFFFF}, {0x05800008, 0x05800010, 0x07F0003F}, {0x05800018, 0x05800024, 0x07F0003F},
                       {0x05D00000, 0x05D00020, 0x07F0001F}, {0x05F80000, 0x05F80002, 0x07F801FF}, {0x05F80004, 0x05F8000C, 0x07F801FF},
                       {0x05FE007C, 0x05FE0080, 0x07FF00FF}, {0x05FE00A0, 0x05FE00A8, 0x07FF00FF}, {0xFFFFFE10, 0xFFFFFE12, 0xFFFFFFFF, true}};
            m.vale = [](void* p, uint32_t) -> uint32_t { auto& l = *static_cast<Lado*>(p); return l.n->quanto_vale(l.n->chip_[l.k].ftcsr_vale(l.n->agora())); };
            for (uint32_t s : {0u, 0x20000000u}) {
                for (uint32_t o = 0; o < 0x100000; o += kBios) m.ligar(s + o, kBios, rom_.data(), true, false);
                for (uint32_t o = 0; o < 0x200000; o += kRamBaixa) m.ligar(s + 0x00200000 + o, kRamBaixa, baixa_.data(), true, true);
                for (uint32_t o = 0; o < 0x2000000; o += kRamAlta) m.ligar(s + 0x06000000 + o, kRamAlta, alta_.data(), true, true);
                m.ligar(s + 0x05A00000, kSomRam, som_ram_.data(), true, false);
                m.ligar(s + 0x05C00000, kVram1, vdp1_.vram.data(), true, true);
                for (uint32_t o = 0; o < 0x100000; o += kVram2) m.ligar(s + 0x05E00000 + o, kVram2, vram2_.data(), true, true);
            }
            for (uint32_t o = 0; o < 0x20000000; o += 4096) m.ligar(0xC0000000 + o, 4096, chip_[k].cache, true, true);
            ganchos_[k].dono = &lado_[k];
            ganchos_[k].mudou_sr = [](void* p) { auto& l = *static_cast<Lado*>(p); if (l.n->tem_irq(l.k)) l.n->parar(l.k); };
            ganchos_[k].dormiu = [](void* p) { auto& l = *static_cast<Lado*>(p); l.n->cpu_[l.k].exec->sair(); };
            ganchos_[k].parada = [](void* p, uint32_t i, uint32_t pc) { auto& l = *static_cast<Lado*>(p);
                if (l.n->erro_.empty()) l.n->erro_ = "instrução " + hexa(i) + " em " + hexa(pc) + (l.k ? " (escravo)" : ""); };
        }
        jit::Mapa& m = som68_.mapa;
        m.preparar(24, 12);
        m.grande_endian = true;
        m.chip = this;
        m.chip_ler = [](void* p, uint32_t e) -> uint32_t { return static_cast<NucleoSat*>(p)->ler68(e, 8); };
        m.chip_esc = [](void* p, uint32_t e, uint32_t v) { static_cast<NucleoSat*>(p)->esc68(e, v & 0xFF, 8); };
        m.chip_ler_larg = [](void* p, uint32_t e, uint32_t l) -> uint32_t {
            const uint32_t a = static_cast<NucleoSat*>(p)->ler68(e, 16);
            return l == 16 ? a : a << 16 | static_cast<NucleoSat*>(p)->ler68(e + 2, 16);
        };
        m.chip_esc_larg = [](void* p, uint32_t e, uint32_t v, uint32_t l) {
            if (l == 32) static_cast<NucleoSat*>(p)->esc68(e, v >> 16, 16), e += 2;
            static_cast<NucleoSat*>(p)->esc68(e, v & 0xFFFF, 16);
        };
        m.espera = true;   // só lendo a RAM: o SCSP conta o tempo
        m.ligar(0, kSomRam, som_ram_.data(), true, true);
        scsp_.ligar(som_ram_.data());
        scsp_.dono = this;
        scsp_.sujou = [](void* p, uint32_t o, uint32_t n) { auto& s = *static_cast<NucleoSat*>(p);
            if (s.som68_.exec) for (uint32_t k = o & ~0xFFFu; k < std::min(o + n, kSomRam); k += 4096) s.som68_.exec->escrita_externa(s.som_ram_.data(), k); };
        dsp_.dono = smpc_.dono = cd_.dono = this;
        dsp_.ler = [](void* p, uint32_t e, uint32_t l) { return static_cast<NucleoSat*>(p)->ler_fis(e, l); };
        dsp_.esc = [](void* p, uint32_t e, uint32_t v, uint32_t l) { static_cast<NucleoSat*>(p)->esc_fis(e, v, l); };
        dsp_.irq = [](void* p) { static_cast<NucleoSat*>(p)->pedir(ScuDspFim); };
        smpc_.irq = [](void* p) { static_cast<NucleoSat*>(p)->pedir(ScuSmpc); };
        smpc_.comando = [](void* p, uint8_t c) { static_cast<NucleoSat*>(p)->comando_smpc(c); };
        cd_.mudou = [](void* p) { static_cast<NucleoSat*>(p)->linha_cd(); };
    }
    ~NucleoSat() override { descarregar_jogo(); }

    InfoNucleo info() const override { return {"saturn", "RH-Emu v0.4 (SH-2 e 68000 traduzidos, VDP1, VDP2 e BIOS próprios, SCSP e CD do MAME)", "cue|chd|iso"}; }

    bool carregar_jogo(const std::string& caminho, std::string& erro) override {
        ps1::Disco d;
        if (!d.abrir(caminho, erro)) return false;
        descarregar_jogo();
        cd_.disco = std::move(d);
        std::memset(ini_, 0, sizeof ini_);
        if (!cd_.dados(150, ini_) || std::memcmp(ini_, "SEGA SEGASATURN ", 16)) return cd_.disco = {}, erro = "o disco não parece um jogo de Saturn", false;
        if (!escolher_regiao(erro)) return false;
        abrir_bios();
        escolher_cartucho(caminho);
        const std::string pasta = jit::pasta_do_jogo("saturn", "", ini_, 0x100);
        // Os dois SH-2 rodam o mesmo programa, mas cada um tem o seu cache (e o seu arquivo).
        cpu_[0].abrir_cache(op_, pasta, trad_[0]);
        cpu_[1].abrir_cache(op_, pasta + "/escravo", trad_[1]);
        som68_.abrir_cache(op_, pasta, trad68_);
        if (!op_.so_mapa) placa_nova();
        aberto_ = true;
        ligar_console();
        configurar();
        cpu_[0].exec->precarregar(), cpu_[1].exec->precarregar(), som68_.exec->precarregar();
        return true;
    }
    void descarregar_jogo() override {
        vdp1_.esperar();
        fila_.ligar(false);
        cpu_[0].fechar(), cpu_[1].fechar(), som68_.fechar();
        std::fill(save_.begin(), save_.end(), 0);
        novo_.fechar(), tampa_ = 0;
        aberto_ = false;
    }

    InfoAV av() const override {
        InfoAV a;
        a.fps = aberto_ ? (double)m_.hz / ((double)m_.ciclos_linha * (pal_ ? 313 : 263)) : 59.83;
        a.taxa_audio = 44100;
        a.largura = 320, a.altura = 224, a.largura_max = 704, a.altura_max = 512;
        a.proporcao = 4.0f / 3;
        return a;
    }

    unsigned portas() const override { return 2; }   // Prompt 4 (D-500)
    // A, B e C do Saturn em Y, B e A... do Switch: a fileira de baixo do controle (A B C) é B, A e R; a de cima (X Y Z), Y, X e L.
    // Os gatilhos L e R são ZL e ZR.
    void definir_entrada(const Entrada& en) override {
        for (int p = 0; p < 2; p++) {
            const EntradaJogador& j = en.jogador[p];
            uint32_t b = j.botoes;
            const bool tres = controle_ == "3d" || (controle_ != "padrao" && disco_3d());
            if (!tres) {   // no controle comum, o analógico esquerdo vale como direcional
                const int x = j.analogico[0][0], y = j.analogico[0][1];
                b |= (x < -16000 ? 1u << BotaoEsquerda : x > 16000 ? 1u << BotaoDireita : 0) | (y < -16000 ? 1u << BotaoCima : y > 16000 ? 1u << BotaoBaixo : 0);
            }
            b = sem_opostas(b);
            const auto t = [&](Botao x) { return b >> x & 1u; };
            Smpc::Controle& c = smpc_.c[p];
            c.ligado = p == 0 || c.ligado || b;
            c.modo3d = tres;
            c.botoes = (uint16_t)~(t(BotaoDireita) << 15 | t(BotaoEsquerda) << 14 | t(BotaoBaixo) << 13 | t(BotaoCima) << 12 | t(BotaoStart) << 11 | t(BotaoB) << 10 |
                                   t(BotaoR) << 9 | t(BotaoA) << 8 | t(BotaoR2) << 7 | t(BotaoY) << 6 | t(BotaoX) << 5 | t(BotaoL) << 4 | t(BotaoL2) << 3);
            const auto e = [](int16_t v) { return (uint8_t)std::clamp((v + 32768) >> 8, 0, 255); };
            c.x = e(j.analogico[0][0]), c.y = e(j.analogico[0][1]);
            c.l = t(BotaoL2) ? 255 : 0, c.r = t(BotaoR2) ? 255 : 0;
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
        cd_.fechar_tampa(agora());
    }

    void rodar_quadro(Saida& sd) override {
        if (!aberto_) return;
        if (tampa_ && !--tampa_) fechar_tampa();
        {
            Medidor::Trecho t(medidor_, parte_cpu_);
            m_.quadro_pronto = 0;
            op_.ot.cpu.valer();
            while (!m_.quadro_pronto && !parou()) fatia();
            for (CpuTraduzida* c : {&cpu_[0], &cpu_[1], &som68_}) c->contar_quadro();
        }
        mostrar(sd);
        entregar_som(sd);
    }

    void reiniciar() override {
        if (!aberto_) return;
        if (tampa_) fechar_tampa();
        if (uint8_t s[2048]; cd_.disco.tem() && cd_.dados(150, s) && !std::memcmp(s, "SEGA SEGASATURN ", 16)) std::memcpy(ini_, s, sizeof ini_);   // o disco que está no leitor
        ligar_console();
        esquecer();
    }

    bool salvar_estado(std::vector<uint8_t>& d) override {
        if (!aberto_) return false;
        vdp1_.esperar();
        d.clear();
        const uint32_t cab[4] = {0x5441'5352, 1, sizeof m_, (uint32_t)cart_.size()};
        por(d, cab, sizeof cab);
        for (CpuTraduzida* c : {&cpu_[0], &cpu_[1], &som68_}) por(d, c->ctx.regs, 4 * jit::kRegsEstado), por(d, &c->ctx.pc, 4), por(d, &c->ctx.ciclos, 4);
        tudo([&](void* p, size_t n) { por(d, p, n); });
        const uint32_t t[2] = {cd_.dir_fad_, cd_.dir_tam_};
        por(d, t, sizeof t);
        return true;
    }
    bool carregar_estado(std::span<const uint8_t> d) override {
        if (!aberto_) return false;
        size_t tam = 16 + 3 * (4 * jit::kRegsEstado + 8) + 8;
        tudo([&](void*, size_t n) { tam += n; });
        uint32_t cab[4];
        if (d.size() != tam) return false;
        const uint8_t* p = d.data();
        const auto tira = [&](void* q, size_t n) { if (n) std::memcpy(q, p, n); p += n; };
        tira(cab, sizeof cab);
        if (cab[0] != 0x5441'5352 || cab[1] != 1 || cab[2] != sizeof m_ || cab[3] != cart_.size()) return false;
        vdp1_.esperar();
        if (tampa_) fechar_tampa();
        for (CpuTraduzida* c : {&cpu_[0], &cpu_[1], &som68_}) tira(c->ctx.regs, 4 * jit::kRegsEstado), tira(&c->ctx.pc, 4), tira(&c->ctx.ciclos, 4);
        tudo(tira);
        uint32_t t[2];
        tira(t, sizeof t);
        cd_.dir_fad_ = t[0], cd_.dir_tam_ = t[1], cd_.refazer_dir();
        if (cd_.e.situacao == sat::BlocoCd::Aberto) cd_.fechar_tampa(agora());   // salvo no meio de uma troca
        vdp2_.e.cram_mudou = 1;
        scsp_.refazer();
        q_ = {}, adianta_ = false;
        som_.clear();
        esquecer();
        return true;
    }

    std::vector<TrechoMemoria> memoria_conquistas() override {
        // O RetroAchievements conta a RAM baixa e depois a alta, com os bytes de cada palavra trocados.
        return aberto_ ? std::vector<TrechoMemoria>{{0, kRamBaixa, baixa_.data(), 1}, {kRamBaixa, kRamAlta, alta_.data(), 1}} : std::vector<TrechoMemoria>{};
    }
    std::span<uint8_t> memoria_save() override { return aberto_ ? std::span<uint8_t>(save_) : std::span<uint8_t>(); }

    void definir_opcao(const std::string& k, const std::string& v) override {
        bool refazer = false;
        if (op_.definir(k, v, refazer)) {
            if (refazer && aberto_) configurar();
            cd_.rapido = op_.ot.disco, vdp1_.sem_espera = op_.ot.leituras;
        } else if (k == "bios") opcao_bios_ = v;
        else if (k == "controle") controle_ = v;
        else if (k == "cartucho") opcao_cartucho_ = v;
        else if (k == "regiao") opcao_regiao_ = v;
        else if (k == "idioma") idioma_ = (uint32_t)std::strtoul(v.c_str(), nullptr, 10) % 6;
        else if (k == "video3d") {
            const bool q = v != "processador";
            if (q != quer_placa_) { quer_placa_ = q; if (aberto_) placa_nova(); }
        } else if (k == "video_thread") {
            video_thread_ = v != "0";
            if (aberto_ && !op_.so_mapa) vdp1_.esperar(), adianta_ = false, fila_.ligar(video_thread_);
        } else if (k == "video_desenho") {
            vdp1_.esperar(), adianta_ = false, fila_.soltar(v == "0");
        }
    }

    void partes_de_codigo(std::vector<jit::ParteCodigo>& v) override {
        // O programa principal ainda está no disco: a BIOS o põe na RAM alta. Aqui ele é lido pela mesma conta dela.
        if (!aberto_ || cpu_[0].arquivo.empty()) return;
        const uint32_t ini = be32(ini_ + 0xF0);
        const std::vector<uint8_t> p1 = primeiro_arquivo();
        if (p1.empty() || (ini & 0x07F00000) != 0x06000000 || (ini & 0xFFFFF) + p1.size() > kRamAlta) return;
        std::memcpy(&alta_[ini & 0xFFFFF], p1.data(), p1.size());
        jit::ParteCodigo p = cpu_[0].parte("SH-2", trad_[0]);
        p.opcoes.so_rom = false;
        const uint32_t fim = ini + (uint32_t)p1.size();
        p.opcoes.faixas = {{ini, fim}};
        p.entradas = {ini};
        for (uint32_t a = (ini + 3) & ~3u; a + 4 <= fim; a += 4) {   // endereços guardados no programa que apontam para o começo de uma função
            const uint32_t x = be32(&alta_[a & 0xFFFFF]);
            if (x < ini || x + 2 > fim || (x & 1)) continue;
            const uint32_t i = be16(&alta_[x & 0xFFFFF]);
            if (i == 0x2FE6 || i == 0x4F22 || i == 0x2FD6 || i == 0x2F86) p.entradas.push_back(x);
        }
        v.push_back(std::move(p));
    }

    std::string status() const override {
        if (!aberto_) return {};
        std::string s = "BIOS: " + texto_bios_ + "; vídeo: " + (vdp2_d_ ? vdp2_d_->nome() : "desligado") + " e " + (vdp1_.d ? vdp1_.d->nome() : "desligado") + (pal_ ? ", PAL" : ", NTSC") +
                        (!rom_cart_.empty() ? ", cartucho do jogo" : cart_.empty() ? "" : cart_.size() > 0x100000 ? ", cartucho de 4 MB" : ", cartucho de 1 MB") + "\n";
        if (!erro_.empty()) s += "Aviso: " + erro_ + "\n";
        s += "VDP1 e VDP2: " + fila_.texto() + "\n";
        return s + "Mestre: " + cpu_[0].status() + "Escravo: " + cpu_[1].status() + "Som: " + som68_.status();
    }
    std::string parada() const override {
        for (const CpuTraduzida* c : {&cpu_[0], &cpu_[1], &som68_}) if (aberto_ && c->exec && c->exec->diferenca()) return c->exec->relatorio();
        return {};
    }

private:
    struct Lado { NucleoSat* n; int k; };
    struct DmaScu { uint32_t de, para, n, soma, liga, modo, pedida; uint64_t fim; };
    struct Maquina {
        uint64_t t, t_linha, t_hb, t_t1, t_amostra;
        uint32_t hz, ciclos_linha, resto;
        uint32_t linha, campo, vb, hb, apagado, quadro_pronto;
        // SCU
        DmaScu dma[3];
        uint32_t t0c, t1s, t1md, ims, pend, nivel, vetor, asr0, asr1, aref, rsel, cd_visto, t0, t0_bateu, dsp_resto;
        uint32_t hcnt, vcnt;
        uint32_t som_resto, som_visto;
        uint8_t reiniciar;
    };
    static void por(std::vector<uint8_t>& d, const void* p, size_t n) { const auto* b = static_cast<const uint8_t*>(p); d.insert(d.end(), b, b + n); }
    static std::string hexa(uint32_t v) { char b[16]; std::snprintf(b, sizeof b, "%08X", v); return b; }
    // Tudo o que entra no estado salvo, na mesma ordem.
    template <class F> void tudo(F&& f) {
        f(&m_, sizeof m_), f(&smpc_.e, sizeof smpc_.e), f(&dsp_.e, sizeof dsp_.e), f(&vdp1_.e, sizeof vdp1_.e), f(&vdp2_.e, sizeof vdp2_.e);
        for (Sh2Chip& c : chip_) f(&c.e, sizeof c.e), f(c.cache, sizeof c.cache);
        f(&scsp_.e, sizeof scsp_.e), f(&cd_.e, sizeof cd_.e), f(cd_.bloco.data(), sizeof cd_.bloco);
        for (std::vector<uint8_t>* v : {&alta_, &baixa_, &som_ram_, &vram2_, &vdp1_.vram, &vdp1_.quadro[0], &vdp1_.quadro[1], &save_, &cart_}) f(v->data(), v->size());
    }
    void esquecer() { vdp1_vale_[0] = vdp1_vale_[1] = true, decidido_ = pula_tela_ = false; cpu_[0].exec->esquecer_tudo(), cpu_[1].exec->esquecer_tudo(), som68_.exec->esquecer_tudo(); }

    // ------------------------------------------------------------ começo
    bool disco_3d() const { for (int k = 0x50; k < 0x60; k++) if (ini_[k] == 'A') return true; return false; }
    bool escolher_regiao(std::string&) {
        const std::string a(reinterpret_cast<const char*>(ini_ + 0x40), 10);
        const auto tem = [&](char c) { return a.find(c) != a.npos; };
        regiao_ = tem('U') || tem('B') ? 4 : tem('J') ? 1 : tem('E') ? 12 : tem('T') ? 2 : 4;
        if (opcao_regiao_ == "j") regiao_ = 1;
        else if (opcao_regiao_ == "t") regiao_ = 2;
        else if (opcao_regiao_ == "u") regiao_ = 4;
        else if (opcao_regiao_ == "e") regiao_ = 12;
        pal_ = regiao_ == 12;
        return true;
    }
    void abrir_bios() {
        std::vector<uint8_t> b;
        std::string er;
        dono_ = false;
        if (opcao_bios_ != "livre") {
            static constexpr const char* kUsa[] = {"mpr-17933.bin", "saturn_bios.bin", "saturn/mpr-17933.bin", "sega_101.bin", "saturn/sega_101.bin"};
            static constexpr const char* kJap[] = {"sega_101.bin", "saturn_bios.bin", "saturn/sega_101.bin", "mpr-17933.bin", "saturn/mpr-17933.bin"};
            for (const char* n : regiao_ == 1 || regiao_ == 2 ? kJap : kUsa) if (ler_arquivo(pasta_bios_ + "/" + n, b, er) && b.size() == kBios) { dono_ = true; break; }
        }
        texto_bios_ = dono_ ? "a do dono" : "livre (RH-Emu)";
        if (dono_) return void(rom_ = b);
        std::fill(rom_.begin(), rom_.end(), 0);
        for (size_t k = 0; k < std::size(kBiosSat); k++) por_be(&rom_[k * 4], kBiosSat[k], 32);
    }
    // O cartucho de ROM de 2 MB que vinha com o The King of Fighters '95 e com o Ultraman (D-388): o arquivo do dono, ao lado do
    // jogo ou em bios/. nome = o do arquivo original deste jogo (vazio: só vale o que tem o nome do jogo).
    bool abrir_rom_do_cartucho(const std::string& caminho, const std::string& nome) {
        namespace fs = std::filesystem;
        rom_cart_.clear();
        const fs::path jogo = fs::path(caminho.substr(0, caminho.find('|')));   // dentro de um .zip: ao lado do .zip
        std::vector<fs::path> onde;
        for (const char* x : {".ic1", ".cart", ".cart.bin"}) onde.push_back(fs::path(jogo).replace_extension(x));
        if (!nome.empty()) for (const fs::path& p : {jogo.parent_path(), fs::path(pasta_bios_)}) for (const char* x : {".ic1", ".bin"}) onde.push_back(p / (nome + x));
        std::string er, usado;
        for (const fs::path& p : onde) {
            std::error_code ec;
            if (!fs::is_regular_file(p, ec) || !ler_arquivo(p.string(), rom_cart_, er)) continue;
            if (rom_cart_.size() >= 0x1000) { usado = p.filename().string(); break; }
            anotar("Saturn: %s é pequeno demais para ser o cartucho.", p.filename().string().c_str()), rom_cart_.clear();
        }
        if (rom_cart_.empty()) return false;
        rom_cart_.resize(rom_cart_.size() > 0x200000 ? 0x400000 : 0x200000, 0xFF);
        // Uns arquivos trazem os bytes de cada palavra trocados: o fim de função do SH-2 (000B 0009) e o nome SEGA dizem a ordem.
        size_t certo = 0, trocado = 0;
        for (size_t o = 0; o + 4 <= rom_cart_.size(); o += 2) {
            const uint32_t v = be32(&rom_cart_[o]);
            certo += v == 0x000B0009 || v == 0x53454741, trocado += v == 0x0B000900 || v == 0x45534147;
        }
        if (trocado > certo) for (size_t o = 0; o < rom_cart_.size(); o += 2) std::swap(rom_cart_[o], rom_cart_[o + 1]);
        anotar("Saturn: cartucho do jogo: %s%s.", usado.c_str(), trocado > certo ? " (bytes trocados; desfeito)" : "");
        return true;
    }
    void escolher_cartucho(const std::string& caminho) {
        // Quase tudo o que pede cartucho pede o de 4 MB ou aceita o de 1 MB; estes só conhecem o de 1 MB. (A lista e a dos que
        // caem com um cartucho de RAM foram conferidas com a do Mednafen, D-388.)
        static constexpr const char* kSo1m[] = {"T-3111G", "T-3105G", "T-3104G", "T-3108G", "T-3116G", "T-3119G", "T-3121G", "T-99901G", "T-1515G", "T-14411G", "GS-9107"};
        static constexpr const char* kSem[] = {"GS-9123", "T-16103H"};   // Die Hard Trilogy
        static constexpr const char* kRom[][2] = {{"MK-81088", "mpr-18811-mx"}, {"T-3101G", "mpr-18811-mx"}, {"T-13308G", "mpr-19367-mx"}};
        std::string id(reinterpret_cast<const char*>(ini_ + 0x20), 10);
        id = id.substr(0, id.find(' '));
        uint32_t mb = 4;
        for (const char* s : kSo1m) if (id == s) mb = 1;
        for (const char* s : kSem) if (id == s) mb = 0;
        std::string rom;
        for (const auto& s : kRom) if (id == s[0]) rom = s[1], mb = 0;
        if (opcao_cartucho_ == "nenhum") mb = 0;
        else if (opcao_cartucho_ == "1m") mb = 1;
        else if (opcao_cartucho_ == "4m") mb = 4;
        if (opcao_cartucho_ != "auto") rom_cart_.clear();
        else if (abrir_rom_do_cartucho(caminho, rom)) mb = 0;
        else if (!rom.empty()) {
            const std::string f = std::filesystem::path(caminho.substr(0, caminho.find('|'))).stem().string() + ".ic1";
            anotar("Saturn: este jogo vinha com um cartucho de ROM: ponha o arquivo dele (%s.ic1, ou %s) ao lado do jogo.", rom.c_str(), f.c_str());
            avisar_dono("Este jogo vinha com um cartucho e pode parar sem ele: ponha o " + rom + ".ic1 ao lado do jogo");
        }
        cart_.assign(mb << 20, 0);
        for (CpuTraduzida& c : cpu_) for (uint32_t z : {0u, 0x20000000u}) {   // 0x02000000, 2 MB que se repetem; só leitura
            c.ligar(z + 0x02000000, 0x02000000, nullptr, nullptr);
            for (uint32_t o = 0; o < 0x02000000 && !rom_cart_.empty(); o += (uint32_t)rom_cart_.size()) c.ligar(z + 0x02000000 + o, (uint32_t)rom_cart_.size(), rom_cart_.data(), nullptr);
        }
        for (CpuTraduzida& c : cpu_) for (uint32_t s : {0x02400000u, 0x22400000u}) {
            if (mb == 4) c.ligar(s, 0x400000, cart_.data(), cart_.data());
            else if (mb) for (uint32_t o = 0; o < 0x400000; o += 0x80000) c.ligar(s + o, 0x80000, cart_.data() + (o & 0x200000 ? 0x80000 : 0), cart_.data() + (o & 0x200000 ? 0x80000 : 0));
        }
    }
    // O programa que a BIOS carrega: o primeiro arquivo do disco.
    std::vector<uint8_t> primeiro_arquivo() {
        std::vector<uint8_t> r;
        uint8_t s[2048];
        if (!cd_.dados(166, s)) return r;
        const uint32_t raiz = be32(s + 162);
        if (!cd_.dados(150 + raiz, s)) return r;
        for (uint32_t o = 0; o + 33 < 2048 && s[o];) {
            const uint8_t* e = s + o;
            if (!(e[25] & 2)) {
                const uint32_t lba = be32(e + 6), n = be32(e + 14);
                if (n > kRamAlta) return r;
                r.resize((n + 2047) & ~2047u);
                for (uint32_t k = 0; k * 2048 < n; k++) if (!cd_.dados(150 + lba + k, &r[k * 2048])) return {};
                r.resize(n);
                return r;
            }
            o += e[0];
        }
        return r;
    }
    void placa_nova() {
        vdp1_.esperar();
        adianta_ = false;   // no meio de uma tela, ela sai inteira no fim
        vdp1_.d = quer_placa_ ? vdp1_placa() : nullptr;
        if (!vdp1_.d) vdp1_.d = vdp1_software();
        vdp2_d_ = quer_placa_ ? vdp2_placa() : nullptr;
        if (!vdp2_d_) vdp2_d_ = vdp2_software();
        vdp1_.fila = &fila_;
        fila_.ligar(video_thread_);
    }
    void configurar() {
        for (int k = 0; k < 2; k++) cpu_[k].exec.reset();
        for (int k = 0; k < 2; k++) cpu_[k].criar(op_, trad_[k], ref_[k], k ? 16u << 20 : 32u << 20);
        cpu_[0].exec->juntar(*cpu_[1].exec);
        som68_.criar(op_, trad68_, ref68_, 8u << 20);
    }
    void ligar_console() {
        vdp1_.esperar();
        m_ = Maquina{};
        erro_.clear(), som_.clear();
        for (std::vector<uint8_t>* v : {&alta_, &baixa_, &som_ram_, &vram2_, &vdp1_.vram, &cart_}) std::fill(v->begin(), v->end(), 0);
        for (int k = 0; k < 2; k++) {
            chip_[k].reiniciar(k == 0, 0);
            std::memset(chip_[k].cache, 0, 4096);
            cpu_[k].ctx.usuario = &ganchos_[k];
            cpu_[k].ctx.ciclos = 0;
            ligar_sh2(k);
        }
        m_.t_t1 = kNunca;
        for (DmaScu& d : m_.dma) d.fim = kNunca, d.soma = 0x101, d.modo = 7;
        m_.ims = 0xBFFF;
        smpc_.reiniciar(0, regiao_);
        if (!smpc_.e.ajustado) {   // o relógio do aparelho; a BIOS livre não tem tela para acertar a hora
            if (const std::time_t a = std::time(nullptr); a > 0) smpc_.por_hora((uint32_t)a);
            smpc_.e.ajustado = 1;
            smpc_.e.smem[3] = (uint8_t)idioma_;
        }
        vdp1_.reiniciar(), vdp2_.reiniciar();
        dsp_.reiniciar();
        relogio();
        m_.t_linha = m_.ciclos_linha, m_.t_hb = parte_visivel();
        m_.apagado = 1;
        cd_.reiniciar(0);
        scsp_.reiniciar();
        som68_.ctx.ciclos = 0;
        m_.t_amostra = 0;
        q_ = {}, adianta_ = false;
        tela_.clear();
    }
    // Quanto a CPU espera cada memória, além do ciclo da instrução (D-392). Só o que é certo, para nenhum jogo ficar mais lento do
    // que no console: a leitura fora do cache paga a memória inteira; a que passa pelo cache, nada (acerto); a escrita, que o
    // SH-2 guarda e solta, paga o que sobra depois das instruções entre duas escritas seguidas.
    static void esperas(jit::Contexto& c) {
        std::memset(c.espera, 0, sizeof c.espera);
        const auto por = [&](uint32_t regiao, int le16, int le32, int esc16, int esc32) {
            const uint32_t com = sh::onde_espera(regiao << 24), sem = sh::onde_espera(regiao << 24 | 0x20000000);
            c.espera[sh::EspLe16][sem] = (int8_t)le16, c.espera[sh::EspLe32][sem] = (int8_t)le32;
            for (uint32_t o : {com, sem}) c.espera[sh::EspEsc16][o] = (int8_t)esc16, c.espera[sh::EspEsc32][o] = (int8_t)esc32;
        };
        por(0, 7, 14, 3, 10);                                        // BIOS, saves e a RAM baixa: 16 bits de largura
        for (uint32_t r : {2u, 3u, 4u}) por(r, 5, 10, 2, 4);         // cartucho
        por(5, 14, 28, 2, 4);                                        // CD, som, VDP1 e VDP2 (o VDP2 e o som esperam ainda mais)
        for (uint32_t r : {6u, 7u}) por(r, 6, 6, 0, 0);              // RAM alta: SDRAM de 32 bits
    }
    void ligar_sh2(int k) {
        jit::Contexto& c = cpu_[k].ctx;
        const uint32_t cic = c.ciclos;
        sh::reiniciar(c, be32(&rom_[0]), sh::Modelo::Sh2);
        c.regs[15] = be32(&rom_[4]);
        c.usuario = &ganchos_[k];
        c.ciclos = cic;
        esperas(c);
    }
    void relogio() {
        const bool alto = smpc_.e.clock352;
        m_.hz = pal_ ? (alto ? 28437500 : 26687500) : alto ? 28636360 : 26874100;
        cd_.hz = m_.hz;
        medir_linha();
    }
    void medir_linha() { m_.ciclos_linha = vdp2_.e.r[0] & 1 ? 1820 : 1708; }
    uint32_t parte_visivel() const { return m_.ciclos_linha == 1820 ? 1408 : 1280; }

    // ------------------------------------------------------------ tempo
    uint64_t agora() const { return m_.t + op_.ot.cpu.tempo(cpu_[atual_].ctx.ciclos); }   // D-477: o tempo é o do console; os ciclos, os da CPU
    uint32_t quanto_vale(uint32_t t) const { return t == 0xFFFFFFFFu ? t : (uint32_t)op_.ot.cpu.ciclos_ate(t); }
    void parar(int k) { if (cpu_[k].exec) cpu_[k].exec->sair(), cpu_[k].ctx.regs[jit::kRegCodigoEscrito] = 1; }
    bool parou() const { return cpu_[0].exec->diferenca() || cpu_[1].exec->diferenca() || som68_.exec->diferenca(); }
    bool tem_irq(int k) const {
        uint32_t n = 0;
        chip_[k].pedido(n);
        return n > (cpu_[k].ctx.regs[sh::SR] >> 4 & 15);
    }
    void atender(int k) {
        jit::Contexto& c = cpu_[k].ctx;
        if (c.regs[sh::ATRASO]) return;   // nunca entre um desvio e a instrução de atraso dele
        uint32_t n = 0;
        const uint32_t v = chip_[k].pedido(n), sr = c.regs[sh::SR];
        if (n <= (sr >> 4 & 15)) return;
        Sh2Chip::Estado& e = chip_[k].e;
        if (n == 16) e.nmi = 0;
        else if (k == 0 && e.irl && n == e.irl) m_.ims = 0xBFFF, m_.nivel = 0, e.irl = 0;   // o SCU se fecha até o programa abrir de novo
        jit::Barramento& b = cpu_[k].exec->barramento();
        const uint32_t sp = c.regs[15] - 8;
        b.esc(sp + 4, sh::sr_de(c.regs), 32), b.esc(sp, c.pc, 32);
        c.regs[15] = sp;
        sh::por_sr(c, (sh::sr_de(c.regs) & ~0xF0u) | std::min(n, 15u) << 4, sh::Modelo::Sh2);
        c.pc = b.ler(c.regs[sh::VBR] + v * 4, 32);
        c.regs[sh::DORME] = 0;
        c.ciclos += 13;
        if (k == 0) verificar();
    }
    void fatia() {
        uint64_t ev = std::min({m_.t + kFatia, m_.t_linha, m_.t_hb, m_.t_t1, smpc_.evento(), cd_.evento(), vdp1_.e.desenhando ? vdp1_.e.fim : kNunca});
        for (const DmaScu& d : m_.dma) ev = std::min(ev, d.fim);
        for (const Sh2Chip& c : chip_) ev = std::min(ev, c.evento(m_.t));
        uint32_t alvo = (uint32_t)op_.ot.cpu.ciclos((uint64_t)std::clamp<int64_t>((int64_t)(ev - m_.t), 1, kFatia));
        for (int k = 0; k < (smpc_.e.escravo ? 2 : 1); k++) {
            atual_ = k;
            jit::Contexto& c = cpu_[k].ctx;
            atender(k);
            if (c.regs[sh::DORME]) { if (!jit::passou(c.ciclos, alvo)) c.ciclos = alvo; }
            else if (!jit::passou(c.ciclos, alvo)) cpu_[k].exec->rodar(alvo);
            if (parou()) return;
            if (k == 0 && c.ciclos < alvo) alvo = std::max(c.ciclos, 1u);   // o mestre saiu antes: o escravo acompanha
        }
        atual_ = 0;
        cpu_[0].ctx.ciclos -= alvo;
        if (smpc_.e.escravo) cpu_[1].ctx.ciclos -= alvo;
        alvo = std::max((uint32_t)op_.ot.cpu.tempo(alvo), 1u);
        m_.t += alvo;
        if (dsp_.e.ligado || dsp_.e.t0) { const uint32_t n = alvo + m_.dsp_resto; m_.dsp_resto = n & 1; dsp_.andar(n / 2); }
        eventos();
        if (m_.reiniciar) ligar_console(), esquecer();
    }
    void eventos() {
        const uint64_t t = m_.t;
        if (smpc_.evento() <= t) smpc_.andar(t, m_.hz);
        for (int k = 0; k < 2; k++) {
            Sh2Chip& c = chip_[k];
            if (c.evento(t) <= t) c.andar(t);
            for (Sh2Chip::Dma& d : c.e.dma) if (d.fim <= t) d.fim = kNunca, d.chcr |= 2;
        }
        for (uint32_t k = 0; k < 3; k++) if (m_.dma[k].fim <= t) fim_da_dma(k);
        if (vdp1_.e.desenhando && vdp1_.e.fim <= t) vdp1_.e.desenhando = 0, vdp1_.e.edsr |= 2, pedir(ScuVdp1);
        if (m_.t_t1 <= t) { m_.t_t1 = kNunca; if ((m_.t1md & 1) && (!(m_.t1md & 0x100) || m_.t0_bateu)) pedir(ScuT1); }
        if (m_.t_hb <= t) hblank();
        if (m_.t_linha <= t) nova_linha();
        if (cd_.evento() <= t) cd_.andar(t);
        while (m_.t_amostra <= t) som();
    }

    // ------------------------------------------------------------ som
    void som() {
        const uint32_t n = m_.hz + m_.som_resto;
        m_.t_amostra += n / 44100, m_.som_resto = n % 44100;
        int16_t c[2] = {0, 0}, s[2];
        cd_.som(c);
        scsp_.amostra(c[0], c[1], s);
        som_.push_back(s[0]), som_.push_back(s[1]);
        if (smpc_.e.som) andar68(256);
        avisar_som();
    }
    void avisar_som() {
        const bool v = scsp_.irq_sh2();
        if (v && !m_.som_visto) pedir(ScuSom);
        m_.som_visto = v;
    }
    void andar68(uint32_t n) {
        jit::Contexto& c = som68_.ctx;
        while (!jit::passou(c.ciclos, n) && !som68_.exec->diferenca()) {
            const uint32_t i = scsp_.nivel();
            if (i && m68k::aceita(c, i)) { m68k::interromper(c, som68_.exec->barramento(), i); continue; }
            if (c.regs[m68k::PARADO]) { c.ciclos = n; break; }
            som68_.exec->rodar(i ? std::min(c.ciclos + 40, n) : n);   // com um pedido à espera, em passos curtos até a máscara baixar
        }
        c.ciclos -= n;
    }
    uint32_t ler68(uint32_t e, uint32_t larg) {
        if (e < 0x100000 || e >= 0x101000) return 0;
        const uint32_t v = scsp_.ler(e);
        return larg == 16 ? v : e & 1 ? v & 0xFF : v >> 8;
    }
    void esc_scsp(uint32_t e, uint32_t v, uint32_t larg) { scsp_.esc(e, (uint16_t)(larg == 16 ? v : v * 0x101), larg == 16 ? 0xFFFF : e & 1 ? 0x00FF : 0xFF00); }
    void esc68(uint32_t e, uint32_t v, uint32_t larg) {
        if (e < 0x100000 || e >= 0x101000) return;
        esc_scsp(e, v, larg);
        const uint32_t i = scsp_.nivel();
        if (i && m68k::aceita(som68_.ctx, i)) som68_.exec->sair(), som68_.ctx.regs[jit::kRegCodigoEscrito] = 1;
    }
    void ligar68() {
        if (som68_.exec) som68_.exec->esquecer_tudo();   // depois da partida, a RAM do som é outra
        const uint32_t cic = som68_.ctx.ciclos;
        m68k::reiniciar(som68_.ctx, som68_.exec->barramento());
        som68_.ctx.ciclos = cic;
    }

    // ------------------------------------------------------------ linhas e quadros
    void escravo_irl() { chip_[1].e.irl = m_.vb ? 6 : m_.hb ? 2 : 0, chip_[1].e.irl_vetor = m_.vb ? 0x43 : 0x41; }
    void hblank() {
        m_.t_hb = kNunca, m_.hb = 1;
        if (m_.t1md & 1) {
            m_.t0 = (m_.t0 + 1) & 0x1FF;
            bater_t0();
            if (m_.t_t1 == kNunca) m_.t_t1 = m_.t + (m_.t1s ? m_.t1s : 512) * 4;
        }
        pedir(ScuHbi);
        const uint32_t total = pal_ ? 313 : 263, alt = (uint32_t)vdp2_.alt(pal_);
        if (m_.linha == total - 1) {
            const uint8_t q = vdp1_.e.qual;
            const bool ja = vdp1_.sair_do_vblank();
            if (vdp1_.e.qual != q) decidido_ = false;
            if (ja) desenhar_vdp1();
        }
        else if (m_.linha == alt) vdp1_.entrar_no_vblank((int)alt);
        escravo_irl();
    }
    void bater_t0() {
        const bool b = m_.t0 == m_.t0c;
        if (b && !m_.t0_bateu) m_.t0_bateu = 1, pedir(ScuT0);
        m_.t0_bateu = b;
    }
    void nova_linha() {
        m_.t_linha += m_.ciclos_linha, m_.t_hb = m_.t_linha - m_.ciclos_linha + parte_visivel(), m_.hb = 0;
        medir_linha();
        const uint32_t total = pal_ ? 313 : 263, alt = (uint32_t)vdp2_.alt(pal_), modo = (uint32_t)vdp2_.entrelaco();
        const uint32_t vs = pal_ ? (alt == 224 ? 0x103 : alt == 240 ? 0x10B : 0x113) : alt == 224 ? 0xED : 0xF5;
        m_.linha++;
        if (m_.linha == vs - (modo ? 1 : 0)) {
            if (modo) m_.campo ^= 1, m_.linha += m_.campo ^ 1;
            else m_.campo = 0;
        }
        if (m_.linha == total - 1) {
            m_.vb = 0, vdp2_.e.jfim[0] = vdp2_.e.jfim[1] = 0;
            if (m_.t1md & 1) m_.t0 = 0, bater_t0();
            pedir(ScuVbo);
        }
        if (m_.linha >= total) m_.linha = 0;
        vdp2_.contador((int)contagem());
        if (m_.linha == 0) m_.apagado = !vdp2_.ligado(), vdp2_.comecar(q_), decidir_tela(), comecar_tela();
        if (m_.linha < alt && (int)m_.linha == q_.alt && !pula_tela_) {
            if (adianta_ && q_.x.capacity() - q_.x.size() < 4096) desistir();   // a tabela mudaria de lugar com a outra thread lendo
            vdp2_.linha(q_, (int)m_.linha, (int)m_.campo, vram2_.data(), vdp1_.e.tvmr & 3), apagadas_[m_.linha] = (uint8_t)m_.apagado;
            if (adianta_ && (m_.linha & 7) == 7) adiantar();
        }
        if (m_.linha == alt) {
            m_.vb = 1, m_.apagado = 1;
            juntar_quadro();
            m_.quadro_pronto = 1;
            pedir(ScuVbi);
        }
        escravo_irl();
    }
    uint32_t contagem() const {
        const uint32_t total = pal_ ? 313 : 263, alt = (uint32_t)vdp2_.alt(pal_), vs = pal_ ? (alt == 224 ? 0x103 : alt == 240 ? 0x10B : 0x113) : alt == 224 ? 0xED : 0xF5;
        const uint32_t v = m_.linha >= vs ? m_.linha + 0x200 - total : m_.linha;
        return vdp2_.entrelaco() == 3 ? v << 1 | m_.campo : v;
    }
    void travar_hv() {
        const uint64_t ini = m_.t_linha - m_.ciclos_linha, a = agora();
        const uint32_t fim = m_.ciclos_linha / 4;
        uint32_t h = a > ini ? std::min((uint32_t)(a - ini) / 4, fim - 1) : 0;
        if (h >= (fim == 455 ? 390u : 347u)) h += 0x200 - fim;
        m_.hcnt = h << 1 & 0x3FF, m_.vcnt = contagem() & 0x3FF;
    }
    // D-476: a unidade do pulo é o que o VDP1 pinta entre duas trocas de quadro dele; a tela que mostraria um quadro não pintado
    // repete a de antes (nem o VDP2 a monta). Sem listas do VDP1, a unidade é a tela. Com o entrelaçado, cada tela é metade das
    // linhas: nada é pulado.
    void decidir_tela() {
        pula_tela_ = false;
        if (!op_.ot.pulo.ligado() || vdp2_.entrelaco() == 3) { vdp1_vale_[0] = vdp1_vale_[1] = true; return; }
        if (++sem_vdp1_ > 4) vdp1_vale_[0] = vdp1_vale_[1] = true, pula_tela_ = op_.ot.pulo.proximo();
        else pula_tela_ = !vdp1_vale_[vdp1_.e.qual ^ 1];
    }
    bool pinta_vdp1() {
        sem_vdp1_ = 0;
        if (!op_.ot.pulo.ligado() || vdp2_.entrelaco() == 3) return vdp1_vale_[vdp1_.e.qual] = true;
        if (!decidido_) decidido_ = true, vdp1_vale_[vdp1_.e.qual] = !op_.ot.pulo.proximo();
        return vdp1_vale_[vdp1_.e.qual];
    }
    void desenhar_vdp1() {
        const uint32_t c = vdp1_.desenhar(pinta_vdp1());
        vdp1_.e.fim = agora() + c;
        if (atual_ == 0) parar(0);
    }
    void juntar_quadro() {
        if (!vdp2_d_) vdp2_d_ = vdp2_software();
        if (!q_.alt) return;
        // D-402: o VDP2 lê a memória como ela está no fim da tela. As linhas adiantadas valem se ela ainda é a mesma.
        if (adianta_) {
            adianta_ = false;
            if (!std::memcmp(vram2_v_.data(), vram2_.data(), kVram2)) {
                adianta_ = true, adiantar(), adianta_ = false;
                desenhou_ = true, dobro_ = vdp2_.entrelaco() == 3, campo_ = (int)m_.campo;
                return;
            }
            desistir();
            castigo_ = 15;   // este jogo escreve durante a tela: a próxima tentativa fica para depois
        }
        // A DMA do vblank já pode escrever na memória com o desenho no caminho: ele lê a cópia.
        const bool copia = fila_.ligada() || !vdp2_d_->aos_poucos();
        if (copia) retrato();
        q_.vram = copia ? vram2_v_.data() : vram2_.data(), q_.quadro = vdp1_.mostrado();
        Medidor::Trecho t(medidor_, parte_video_);
        fila_.pedir([d1 = vdp1_.d.get(), d2 = vdp2_d_.get(), q = &q_] { if (d1) d1->esperar(); d2->desenhar(*q); });
        desenhou_ = true, dobro_ = vdp2_.entrelaco() == 3, campo_ = (int)m_.campo;
    }
    // A tela começa a ser desenhada na outra thread já na linha 0, com uma cópia da memória, oito linhas por vez.
    void comecar_tela() {
        adianta_ = false;
        if (pula_tela_) return;
        if (castigo_) { castigo_--; return; }
        if (!fila_.ligada() || fila_.solta() || !vdp2_d_ || !vdp2_d_->aos_poucos()) return;
        q_.linhas.reserve(184 * 512), q_.x.reserve(1u << 18), q_.cor.reserve(2048 * 65);   // não mudam de lugar enquanto ela lê
        retrato();
        adianta_ = true, adiantadas_ = 0, larga_.store(false, std::memory_order_relaxed);
    }
    void retrato() {   // a cópia da memória do VDP2 que a outra thread (ou a placa) lê: só o que mudou
        const bool nova = vram2_v_.empty();
        vram2_v_.resize(kVram2);
        for (uint32_t k = 0; k < kVram2; k += 4096) if (nova || std::memcmp(&vram2_v_[k], &vram2_[k], 4096)) std::memcpy(&vram2_v_[k], &vram2_[k], 4096);
    }
    void adiantar() {
        if (adiantadas_ == q_.alt) return;
        const DesenhistaVdp2::Fichas f{q_.linhas.data(), q_.x.data(), q_.cor.data(), vram2_v_.data(), vdp1_.mostrado(), q_.larg};
        fila_.pedir([n = this, f, y0 = (int16_t)adiantadas_, y1 = (int16_t)q_.alt] {
            if (n->larga_.load(std::memory_order_relaxed)) return;
            if (n->vdp1_.d) n->vdp1_.d->esperar();
            n->vdp2_d_->faixa(f, y0, y1);
        });
        adiantadas_ = q_.alt;
    }
    void desistir() {   // a tela inteira sai no fim
        larga_.store(true, std::memory_order_relaxed);
        fila_.esperar();
        adianta_ = false;
    }
    void mostrar(Saida& sd) {
        if (pula_tela_ && !desenhou_ && !tela_.empty()) return entregar(sd, nullptr, (unsigned)tl_, (unsigned)ta_, (size_t)tl_ * 4);
        if (desenhou_ && fila_.solta()) desenhou_ = false;
        if (desenhou_) {
            desenhou_ = false;
            fila_.esperar();
            const uint32_t* p = vdp2_d_->pronto();
            const int l = q_.larg, a = q_.alt, e = dobro_ ? 2 : 1;
            if (tl_ != l || ta_ != a * e || (int)tela_.size() != l * a * e) tl_ = l, ta_ = a * e, tela_.assign((size_t)(l * a * e), 0xFF000000u);
            for (int y = 0; y < a; y++) {
                uint32_t* d = &tela_[(size_t)((y * e + (dobro_ ? campo_ : 0)) * l)];
                const uint32_t* s = p + (size_t)y * (size_t)l;
                if (apagadas_[y]) std::fill(d, d + l, 0xFF000000u);
                else for (int x = 0; x < l; x++) d[x] = 0xFF000000u | (s[x] & 0xFF) << 16 | (s[x] & 0xFF00) | (s[x] >> 16 & 0xFF);
            }
        }
        if (tela_.empty()) tl_ = 320, ta_ = 224, tela_.assign(320 * 224, 0xFF000000u);
        entregar(sd, tela_.data(), (unsigned)tl_, (unsigned)ta_, (size_t)tl_ * 4);
    }

    // ------------------------------------------------------------ SCU
    void pedir(uint32_t i) {
        m_.pend |= 1u << i;
        for (uint32_t k = 0; k < 3; k++) {
            const DmaScu& d = m_.dma[k];
            if ((d.liga & 0x100) && (d.modo & 7) < 7 && kFator[d.modo & 7] == i) dma_scu(k);
        }
        verificar();
    }
    void linha_cd() {   // a do barramento A só vale de novo depois que o programa responde (AIACK)
        if (!cd_.linha()) m_.cd_visto &= 2;
        else if (!(m_.cd_visto & 2)) m_.cd_visto |= 2, m_.pend |= 1u << ScuCd, verificar();
    }
    void verificar() {
        if (m_.nivel) return;
        const uint32_t p = m_.pend & ~(uint32_t)(int32_t)(int16_t)m_.ims;
        if (!p) return;
        uint32_t melhor = 32, n = 0;
        for (uint32_t k = 0; k < 32; k++) if ((p >> k & 1) && kNivel[k] > n) n = kNivel[k], melhor = k;
        if (melhor == 32) return;
        m_.pend &= ~(1u << melhor);
        m_.nivel = n, m_.vetor = 0x40 + melhor;
        chip_[0].e.irl = (uint8_t)n, chip_[0].e.irl_vetor = (uint8_t)m_.vetor;
        if (tem_irq(0)) parar(0);
    }
    uint32_t ler_scu(uint32_t o) {
        o &= 0xFC;
        if (o < 0x60) {
            const DmaScu& d = m_.dma[o >> 5];
            switch (o & 0x1C) { case 0: return d.de; case 4: return d.para; default: return 0; }
        }
        switch (o) {
            case 0x7C: {
                uint32_t v = 0;
                for (uint32_t k = 0; k < 3; k++) if (m_.dma[k].fim != kNunca) v |= 0x10u << k * 4;
                return v | (uint32_t)((v & 0x10) && (v & 0x1100)) << 16 | (uint32_t)((v & 0x1100) == 0x1100) << 17;
            }
            case 0x80: return dsp_.ler_ctrl();
            case 0x8C: return dsp_.ler_dado();
            case 0xA4: return m_.pend;
            case 0xC4: return m_.rsel;
            case 0xC8: return 4;
            default: return 0;
        }
    }
    void esc_scu(uint32_t o, uint32_t v, uint32_t larg) {
        const uint32_t d8 = larg == 32 ? 0 : larg == 16 ? (2 - (o & 2)) * 8 : (3 - (o & 3)) * 8, m = (larg == 32 ? ~0u : (1u << larg) - 1) << d8;
        v = v << d8 & m;
        o &= 0xFC;
        const auto por = [&](uint32_t& r, uint32_t quais) { r = (r & ~m) | (v & quais); };
        if (o < 0x60) {
            const uint32_t k = o >> 5;
            DmaScu& d = m_.dma[k];
            switch (o & 0x1C) {
                case 0x00: por(d.de, 0x07FFFFFF); break;
                case 0x04: por(d.para, 0x07FFFFFF); break;
                case 0x08: por(d.n, k ? 0xFFF : 0xFFFFF); break;
                case 0x0C: por(d.soma, 0x107); break;
                case 0x10: por(d.liga, 0x100); if ((v & 1) && (d.liga & 0x100) && (d.modo & 7) == 7) dma_scu(k); break;
                case 0x14: por(d.modo, 0x01010107); break;
                default: break;
            }
            return;
        }
        switch (o) {
            case 0x60: if (v & 1) for (DmaScu& d : m_.dma) d.fim = kNunca, d.pedida = 0; break;
            case 0x80: dsp_.esc_ctrl(v); if (dsp_.e.ligado && atual_ == 0) parar(0); break;
            case 0x84: dsp_.esc_prog(v); break;
            case 0x88: dsp_.esc_end(v); break;
            case 0x8C: dsp_.esc_dado(v); break;
            case 0x90: por(m_.t0c, 0x3FF); break;
            case 0x94: por(m_.t1s, 0x1FF); break;
            case 0x98: por(m_.t1md, 0x101); if (!(m_.t1md & 1)) m_.t0 = 0, m_.t_t1 = kNunca, m_.t0_bateu = 0; break;
            case 0xA0: por(m_.ims, 0xBFFF); verificar(); break;
            case 0xA4: m_.pend &= v | ~m; break;
            case 0xA8: if (v & 1) m_.cd_visto = 0, linha_cd(); break;
            case 0xB0: por(m_.asr0, ~0u); break;
            case 0xB4: por(m_.asr1, ~0u); break;
            case 0xB8: por(m_.aref, 0x1F); break;
            case 0xC4: por(m_.rsel, 1); break;
            default: break;
        }
    }
    static int barra(uint32_t e) { return e >= 0x06000000 ? 2 : e >= 0x05A00000 && e < 0x05FC0000 ? 1 : e >= 0x02000000 && e < 0x05900000 ? 0 : -1; }
    // Uma cópia; devolve falso se a origem e o destino não podem ser esses.
    bool copiar(uint32_t& de, uint32_t& para, uint32_t n, uint32_t soma) {
        const int o = barra(de), d = barra(para);
        if (o < 0 || d < 0 || o == d) return false;
        const uint32_t passo_de = soma & 0x100 ? 4 : 0, passo = (1u << (soma & 7)) & ~1u;
        uint32_t base = de & ~3u, sub = de & 3, w = ler_fis(base, 32);
        const auto byte = [&]() -> uint32_t {
            if (sub == 4) base = (base + passo_de) & 0x07FFFFFF, w = ler_fis(base, 32), sub = 0;
            return w >> (3 - sub++) * 8 & 0xFF;
        };
        const auto junta = [&](uint32_t k) { uint32_t v = 0; while (k--) v = v << 8 | byte(); return v; };
        const uint32_t unid = d == 1 ? 2 : 4;
        while (n && (para & (unid - 1))) {   // até ficar alinhado
            const uint32_t k = !(para & 1) && n >= 2 ? 2 : 1;
            esc_fis(para, junta(k), k * 8), para = (para + k) & 0x07FFFFFF, n -= k;
        }
        for (; n >= unid; n -= unid, para = (para + passo) & 0x07FFFFFF) esc_fis(para, unid == 4 && sub == 0 ? (sub = 4, w) : unid == 4 && sub == 4 ? (base = (base + passo_de) & 0x07FFFFFF, w = ler_fis(base, 32)) : junta(unid), unid * 8);
        while (n) { const uint32_t k = n >= 2 ? 2 : 1; esc_fis(para, junta(k), k * 8), para = (para + k) & 0x07FFFFFF, n -= k; }
        de = (base + (sub == 4 ? passo_de : sub)) & 0x07FFFFFF;
        return true;
    }
    void dma_scu(uint32_t k) {
        DmaScu& d = m_.dma[k];
        if (d.fim != kNunca) { d.pedida = 1; return; }
        d.pedida = 0;
        uint64_t n = 0;
        if (d.modo & 0x01000000) {
            uint32_t tab = d.para & 0x07FFFFFC;
            if (barra(tab) < 0) return;
            for (int j = 0; j < 4096; j++) {
                uint32_t t[3];
                for (uint32_t& x : t) x = ler_fis(tab, 32), tab += d.soma & 0x100 ? 4 : 0;
                uint32_t q = t[0] & 0xFFFFF, para = t[1] & 0x07FFFFFF, de = t[2] & 0x07FFFFFF;
                if (!q) q = 0x100000;
                n += q + 24;
                copiar(de, para, q, d.soma);
                if (t[2] >> 31) break;
            }
            if (d.modo & 0x100) d.para = tab & 0x07FFFFFF;
        } else {
            uint32_t de = d.de, para = d.para;
            const uint32_t q = d.n ? d.n : k ? 0x1000 : 0x100000;
            if (!copiar(de, para, q, d.soma)) return pedir(ScuIlegal);
            n = q;
            if (d.modo & 0x10000) d.de = de;
            if (d.modo & 0x100) d.para = para;
        }
        d.fim = agora() + 32 + n / 2;
        if (atual_ == 0) parar(0);
    }
    void fim_da_dma(uint32_t k) {
        m_.dma[k].fim = kNunca;
        const bool outra = m_.dma[k].pedida;
        pedir(ScuDma0 - k);
        if (outra) dma_scu(k);
    }

    // ------------------------------------------------------------ SMPC
    void comando_smpc(uint8_t c) {
        switch (c) {
            case Smpc::SshOn:
                chip_[1].reiniciar(false, m_.t), cpu_[1].ctx.ciclos = 0, ligar_sh2(1), smpc_.e.escravo = 1, escravo_irl();
                break;
            case Smpc::SshOff: smpc_.e.escravo = 0; break;
            case Smpc::SndOn: if (!smpc_.e.som) smpc_.e.som = 1, ligar68(); break;
            case Smpc::SndOff: smpc_.e.som = 0; break;
            case Smpc::CdOn: smpc_.e.cd = 1; break;
            case Smpc::CdOff: smpc_.e.cd = 0; break;
            case Smpc::SysRes: m_.reiniciar = 1; break;
            case Smpc::Ck352: case Smpc::Ck320:
                smpc_.e.clock352 = c == Smpc::Ck352, smpc_.e.escravo = 0, smpc_.e.som = 0;
                vdp1_.reiniciar(), vdp2_.reiniciar();
                for (DmaScu& d : m_.dma) d = {0, 0, 0, 0x101, 0, 7, 0, kNunca};
                m_.t1md = 0, m_.t_t1 = kNunca, m_.pend = 0, m_.ims = 0xBFFF, m_.nivel = 0, chip_[0].e.irl = 0, m_.cd_visto = 0;
                dsp_.reiniciar(), scsp_.reiniciar(), m_.som_visto = 0;
                relogio();
                chip_[0].e.nmi = 1;
                break;
            case Smpc::Nmi: chip_[0].e.nmi = 1; break;
            default: break;
        }
    }

    // ------------------------------------------------------------ memória
    // Escreve em RAM ligada ao mapa por fora do processador que está andando.
    void na_ram(uint8_t* base, uint32_t off, uint32_t v, uint32_t larg) {
        uint8_t b[4];
        por_be(b, v, larg);
        if (!cpu_[atual_].exec) return void(std::memcpy(base + off, b, larg / 8));
        cpu_[atual_].exec->escrever_fora(base, off, b, larg / 8);
        cpu_[atual_ ^ 1].exec->escrita_externa(base, off);
    }
    uint32_t ler(int k, uint32_t e, uint32_t larg) {
        switch (e >> 29) {
            case 0: case 1:
                cpu_[k].ctx.ciclos += (e & 0x07FFFFFF) >= 0x02000000 ? 12 : 6;
                return ler_fis(e & 0x1FFFFFFF, larg);
            case 7: return e >= 0xFFFFFE00 ? chip_[k].ler(e & 0x1FF, larg, agora()) : 0;
            default: return 0;
        }
    }
    void esc(int k, uint32_t e, uint32_t v, uint32_t larg) {
        switch (e >> 29) {
            case 0: case 1:
                if ((e & 0x1F000000) == 0x01000000) {   // MINIT e SINIT: um chama o outro pelo relógio FRT dele
                    if (larg == 16) chip_[e >> 23 & 1 ? 0 : 1].captura(agora());
                    return;
                }
                cpu_[k].ctx.ciclos += 2;
                return esc_fis(e & 0x1FFFFFFF, v, larg);
            case 7:
                if (e < 0xFFFFFE00) return;
                chip_[k].esc(e & 0x1FF, v, larg, agora());
                for (int c; (c = chip_[k].dma_pronta()) >= 0;) dma_sh2(k, c);
                if (tem_irq(k)) parar(k);
                return;
            default: return;
        }
    }
    void dma_sh2(int k, int canal) {
        Sh2Chip::Dma& d = chip_[k].e.dma[canal];
        const uint32_t c = d.chcr, ts = c >> 10 & 3, tam = ts == 3 ? 4 : 1u << ts;
        uint32_t n = d.tcr ? d.tcr & 0xFFFFFF : 0x1000000, de = d.sar, para = d.dar;
        const auto passo = [&](uint32_t m) { return m == 1 ? tam : m == 2 ? 0u - (ts == 3 ? 16 : tam) : 0u; };
        const uint32_t pd = ts == 3 && (c >> 12 & 3) != 2 ? 4 : passo(c >> 12 & 3), pp = passo(c >> 14 & 3);
        const uint64_t total = n;
        const auto le = [&](uint32_t e) {
            const uint32_t l = tam * 8, z = e >> 29;
            if (z < 2) return ler_fis(e & 0x1FFFFFFF, l);
            return z == 6 ? le_be(chip_[k].cache + (e & 0xFFF), l) : z == 7 ? ler(k, e, l) : 0u;
        };
        const auto escreve = [&](uint32_t e, uint32_t v) {
            const uint32_t l = tam * 8, z = e >> 29;
            if (z < 2) esc_fis(e & 0x1FFFFFFF, v, l);
            else if (z == 6) por_be(chip_[k].cache + (e & 0xFFF), v, l), cpu_[k].exec->escrita_externa(chip_[k].cache, e & 0xFFF);
            else if (z == 7 && (e < 0xFFFFFF80 || e >= 0xFFFFFFA0) && e >= 0xFFFFFE00) chip_[k].esc(e & 0x1FF, v, l, agora());
        };
        for (; n; n--, de += pd, para += pp) escreve(para, le(de));
        d.sar = de, d.dar = para, d.tcr = 0;
        d.fim = agora() + 8 + total * (tam == 4 ? 4 : 3);
        parar(k);
    }

    uint32_t ler16(uint32_t p) {
        switch (p >> 20) {
            case 0x001: return p < 0x00180000 ? 0xFF00u | smpc_.ler(p | 1) : 0xFF00u | save_[p >> 1 & (kSave - 1)];
            case 0x058: {
                const uint32_t o = p & 0x3F;
                return o < 4 ? cd_.ler_dado() : cd_.ler(o, agora());
            }
            case 0x05B: return p < 0x05B01000 ? scsp_.ler(p) : 0;
            case 0x05C: if (p >= 0x05C80000) return be16(vdp1_.desenho() + vdp1_.onde(p & 0x3FFFE)); break;
            case 0x05D: return vdp1_.ler(p & 0x1E);
            case 0x05F:
                if (p < 0x05F80000) return vdp2_.ler_cram(p);
                switch (p & 0x1FE) {
                    case 0x02: if (!(vdp2_.e.r[1] & 0x200)) travar_hv(); return vdp2_.e.r[1];
                    case 0x04: {
                        const uint64_t ini = m_.t_linha - m_.ciclos_linha, a = agora();
                        const bool hb = m_.hb || (a > ini && a - ini >= parte_visivel());
                        return (uint32_t)(m_.apagado || !vdp2_.ligado()) << 3 | (uint32_t)hb << 2 | (m_.campo ^ 1) << 1 | (uint32_t)pal_;
                    }
                    case 0x08: return m_.hcnt;
                    case 0x0A: return m_.vcnt;
                    case 0x00: case 0x06: case 0x0E: return vdp2_.ler(p & 0x1FE);
                    default: return 0;
                }
            default: break;
        }
        if (p >= 0x05FE0000 && p < 0x05FF0000) return ler_scu(p) >> (2 - (p & 2)) * 8 & 0xFFFF;
        if (p >= 0x04000000 && p < 0x05000000) return cart_.empty() ? 0xFFFF : cart_.size() > 0x100000 ? 0xFF5C : 0xFF5A;
        return p >= 0x02000000 && p < 0x05800000 ? 0xFFFF : 0;
    }
    uint32_t ler_fis(uint32_t p, uint32_t larg) {
        p &= 0x07FFFFFF;
        if (const uint8_t* m = cpu_[0].mapa.ler[p >> 12]) return le_be(m + (p & 0xFFF), larg);
        if ((p & ~0xFFFFu) == 0x05FE0000 && larg == 32) return ler_scu(p);
        if (larg == 32) { const uint32_t a = ler16(p); return a << 16 | ler16(p + 2); }
        const uint32_t v = ler16(p & ~1u);
        return larg == 16 ? v : p & 1 ? v & 0xFF : v >> 8;
    }
    void esc_fis(uint32_t p, uint32_t v, uint32_t larg) {
        p &= 0x07FFFFFF;
        if (uint8_t* m = cpu_[0].mapa.esc[p >> 12]) return na_ram(m, p & 0xFFF, v, larg);
        if ((p & ~0xFFFFu) == 0x05FE0000) return esc_scu(p & 0xFF, v, larg);
        if (larg == 32) return esc_fis(p, v >> 16, 16), esc_fis(p + 2, v & 0xFFFF, 16);
        switch (p >> 20) {
            case 0x001:
                if (larg == 8 && !(p & 1)) return;
                if (p < 0x00180000) {
                    smpc_.esc(p | 1, (uint8_t)v, agora());
                    if ((p & 0x7F) == 0x1F || (p & 0x7F) == 1) parar(atual_);
                } else save_[p >> 1 & (kSave - 1)] = (uint8_t)v;
                return;
            case 0x058: {
                const uint32_t o = p & 0x3F;
                if (larg == 8) return;
                if (o < 4) cd_.esc_dado((uint16_t)v);
                else cd_.esc(o, (uint16_t)v, agora());
                return;
            }
            case 0x05A:
                if (p < 0x05A80000) {
                    na_ram(som_ram_.data(), p & (kSomRam - 1), v, larg);
                    if (som68_.exec) som68_.exec->escrita_externa(som_ram_.data(), p & (kSomRam - 1));
                }
                return;
            case 0x05B: if (p < 0x05B01000) esc_scsp(p, v, larg), avisar_som(); return;
            case 0x05C:
                if (p >= 0x05C80000) vdp1_vale_[vdp1_.e.qual] = true;   // o jogo pinta ele mesmo
                if (p >= 0x05C80000) por_be(vdp1_.desenho() + vdp1_.onde(p & 0x3FFFF), v, larg);
                return;
            case 0x05D:
                if (larg == 8) v = v * 0x101;
                if (vdp1_.esc(p & 0x1E, (uint16_t)v)) desenhar_vdp1();
                return;
            case 0x05F:
                if (p < 0x05F80000) {
                    if (larg == 8) { const uint32_t w = vdp2_.ler_cram(p); v = p & 1 ? (w & 0xFF00) | v : (w & 0xFF) | v << 8; }
                    return vdp2_.esc_cram(p, (uint16_t)v);
                }
                if ((p & 0x1FE) < 0x120) {
                    const uint32_t o = p & 0x1FE, velho = vdp2_.e.r[o >> 1];
                    if (larg == 8) v = p & 1 ? (velho & 0xFF00) | v : (velho & 0xFF) | v << 8;
                    vdp2_.esc(o, (uint16_t)v);
                    if (o == 0 && !vdp2_.ligado()) m_.apagado = 1;
                }
                return;
            default: return;
        }
    }

    // ------------------------------------------------------------
    std::string pasta_bios_, texto_bios_, erro_;
    std::string opcao_bios_ = "auto", controle_ = "auto", opcao_cartucho_ = "auto", opcao_regiao_ = "auto";
    uint32_t idioma_ = 0;
    uint8_t regiao_ = 4;
    bool pal_ = false, dono_ = false, aberto_ = false, quer_placa_ = true;
    uint8_t ini_[2048] = {};

    Lado lado_[2];
    sh::Ganchos ganchos_[2]{};
    sh::TradutorSh2 trad_[2];
    sh::InterpretadorSh2 ref_[2];
    Sh2Chip chip_[2];
    CpuTraduzida cpu_[2];
    int atual_ = 0;

    std::vector<uint8_t> rom_, alta_, baixa_, som_ram_, vram2_, save_, cart_, rom_cart_;
    m68k::Tradutor trad68_;
    m68k::Interpretador ref68_;
    CpuTraduzida som68_;
    Scsp scsp_;
    Maquina m_{};
    Smpc smpc_;
    ScuDsp dsp_;
    BlocoCd cd_;
    ps1::Disco novo_;              // o disco que entra quando a tampa fechar (D-387)
    int tampa_ = 0;                // quadros até lá
    Vdp1 vdp1_;
    Vdp2 vdp2_;
    std::unique_ptr<DesenhistaVdp2> vdp2_d_;
    Quadro2 q_;
    // D-402: a tela adiantada na segunda thread de vídeo
    std::vector<uint8_t> vram2_v_;
    int adiantadas_ = 0, castigo_ = 0;
    bool adianta_ = false, video_thread_ = g3d::FilaVideo::de_fabrica;
    std::atomic<bool> larga_{false};
    uint8_t apagadas_[512] = {};
    std::vector<uint32_t> tela_;
    int tl_ = 0, ta_ = 0, campo_ = 0;
    bool desenhou_ = false, dobro_ = false;
    bool vdp1_vale_[2] = {true, true}, decidido_ = false, pula_tela_ = false;   // D-476
    int sem_vdp1_ = 0;
    g3d::FilaVideo fila_;          // por último: a thread para antes de o resto sumir
};
}  // namespace

std::unique_ptr<Core> criar_nucleo_sat(const std::string& pasta_bios) { return std::make_unique<NucleoSat>(pasta_bios); }

}  // namespace rhemu
