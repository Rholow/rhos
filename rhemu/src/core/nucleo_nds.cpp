// RH-Emu — núcleo do Nintendo DS (Prompt 5, D-125 a D-128): ARM9 e ARM7 pelo tradutor, na mesma memória. Os registradores
// seguem o MAME (nintendo/nds.cpp, BSD-3) e a documentação pública (GBATEK); vídeo, 3D, som e BIOS são nossos (src/core/nds).
//
// O tempo é contado em ciclos do ARM7 (33,5 MHz); o ARM9 anda o dobro. As duas CPUs andam em fatias curtas até o próximo
// evento, primeiro o ARM9. Mandar algo para a outra CPU acaba a fatia. DMA, HALT, troca de bancos e interrupções acontecem
// entre fatias. O jogo começa direto do cartucho, sem o menu do console.
//
// BIOS: a nossa (nds/bios). Com bios9.bin e bios7.bin do dono em bios/, usa as dele; firmware.bin do dono é opcional.
// Opções (além das de cpu_traduzida.hpp): bios = auto | livre; save = auto | nenhum | eeprom512 | eeprom8k | fram32k |
// eeprom64k | eeprom128k | flash256k | flash512k | flash1m; telas = altas | lado; video3d = auto | placa | processador; idioma = 0 a 5; nome;
// video_thread = 1 | 0 (D-404); video_desenho = 0 (só para medir: nada é desenhado).
#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>

#include "arm/interpretador.hpp"
#include "arm/tradutor.hpp"
#include "cpu_traduzida.hpp"
#include "g3d/fila_video.hpp"
#include "nds/bios_livre.hpp"
#include "nds/geometria.hpp"
#include "nds/raster.hpp"
#include "nds/serie.hpp"
#include "nds/som.hpp"
#include "nds/video.hpp"
#include "rhemu/remendos.hpp"
#include "rhemu/util.hpp"

namespace rhemu {

namespace {
using namespace nds;

constexpr uint64_t kNunca = ~0ull;
constexpr uint32_t kLinha = 2130, kHBlank = 1608, kFatia = 256, kLinhas = 263;
constexpr uint32_t kRam = 0x400000, kDtcm = 0x4000, kItcm = 0x8000;
constexpr double kRelogio = 33513982.0;

enum Irq : uint32_t {
    IrqVBlank = 1, IrqHBlank = 2, IrqVCount = 4, IrqTimer0 = 8, IrqDma0 = 0x100, IrqTeclas = 0x1000, IrqSync = 0x10000, IrqEnviou = 0x20000,
    IrqChegou = 0x40000, IrqCartao = 0x80000, IrqGeometria = 0x200000, IrqSpi = 0x800000,
};

class NucleoNds final : public NucleoTraduzido {
public:
    explicit NucleoNds(std::string pasta_bios) : pasta_bios_(std::move(pasta_bios)) {
        for (Cpu& c : cpu_) {
            jit::Mapa& m = c.t.mapa;
            m.preparar(28, 12);
            m.bits_pc = 32;
            m.chip = &c;
            m.chip_ler = [](void* p, uint32_t e) -> uint32_t { return cpu(p).dono->ler(cpu(p), e, 8); };
            m.chip_esc = [](void* p, uint32_t e, uint32_t v) { cpu(p).dono->esc(cpu(p), e, v & 0xFF, 8); };
            m.chip_ler_larg = [](void* p, uint32_t e, uint32_t l) -> uint32_t { return cpu(p).dono->ler(cpu(p), e, l); };
            m.chip_esc_larg = [](void* p, uint32_t e, uint32_t v, uint32_t l) { cpu(p).dono->esc(cpu(p), e, v, l); };
            c.dono = this;
            // Leituras sem efeito, paradas até o próximo evento (D-246): vídeo, DMA, teclas, a conversa entre as duas CPUs,
            // cartão, SPI, interrupções e os bancos da VRAM. Fora: os contadores, a fila entre as CPUs, o relógio e o som.
            m.espera = true;
            m.fixas = {{0x04000004, 0x04000008}, {0x040000B0, 0x040000E0}, {0x04000130, 0x04000138}, {0x04000180, 0x04000188}, {0x040001A0, 0x040001A8},
                       {0x040001C0, 0x040001C4}, {0x04000204, 0x0400020C}, {0x04000210, 0x04000218}, {0x04000240, 0x0400024C}, {0x04000300, 0x04000308}};
        }
        // No ARM9, também a divisão, a raiz e a fila do 3D.
        for (const jit::LeituraFixa& f : {jit::LeituraFixa{0x04000280, 0x040002C0}, jit::LeituraFixa{0x04000600, 0x04000604}}) cpu_[0].t.mapa.fixas.push_back(f);
        cpu_[0].nove = true;
        ref_[0].mapa = &cpu_[0].t.mapa, ref_[1].mapa = &cpu_[1].t.mapa;
        ganchos_.dono = this;
        ganchos_.ler = [](void* p, uint32_t i) { return static_cast<NucleoNds*>(p)->ler_cp15(i); };
        ganchos_.esc = [](void* p, uint32_t i, uint32_t v) { static_cast<NucleoNds*>(p)->esc_cp15(i, v); };
        motor_[0].ligar(paleta_, oam_), motor_[1].ligar(paleta_ + 0x400, oam_ + 0x400);
        motor_v_[0].ligar(cores_v_, cores_v_ + 0x800), motor_v_[1].ligar(cores_v_ + 0x400, cores_v_ + 0xC00);
        som7_.ligar(&cpu_[1].t.mapa, this, [](void* p, uint32_t e, uint32_t v, uint32_t l) { auto& n = *static_cast<NucleoNds*>(p); n.gravar(n.cpu_[1], e, v, l); });
    }
    ~NucleoNds() override { descarregar_jogo(); }

    InfoNucleo info() const override { return {"nds", "RH-Emu v0.4 (ARM9 e ARM7 traduzidos, 2D, 3D e som próprios)", "nds"}; }

    bool carregar_jogo(const std::string& caminho, std::string& erro) override {
        std::vector<uint8_t> rom;
        if (!remendos::ler_rom(caminho, rom, erro)) return false;
        const auto p32 = [&](uint32_t o) { uint32_t v; std::memcpy(&v, &rom[o], 4); return v; };
        if (rom.size() < 0x200 || rom.size() > 0x20000000 || p32(0x20) > rom.size() || p32(0x30) > rom.size() || p32(0x2C) > kRam || p32(0x3C) > kRam) {
            erro = "o arquivo não parece um jogo de Nintendo DS (" + std::to_string(rom.size()) + " bytes)";
            return false;
        }
        if ((rom[0x12] & 3) == 3) {
            erro = "este jogo é só do Nintendo DSi, que o RH-Emu não emula";
            return false;
        }
        descarregar_jogo();
        abrir_bios();
        // A área segura dos jogos (os primeiros 2 KB do programa) pode vir cifrada; a chave é uma tabela da BIOS do ARM7.
        const uint32_t area = p32(0x20);
        if (area >= 0x4000 && area < 0x8000 && rom.size() >= 0x8000 && p32(0x4000) != 0xE7FFDEFF && p32(0x4000) != 0) {
            // D-382: a tabela é da Nintendo e não vem no RH-Emu. Sem ela o jogo abre assim mesmo, com o aviso.
            if (parece_cifrada(rom.data() + 0x4000)) {
                if (abrir_area_segura(rom.data() + 0x4000, 0x4000, p32(0x0C), bios7_)) anotar("DS: o começo do jogo estava cifrado e foi aberto com a bios7.bin de bios/.");
                else {
                    anotar("DS: o começo deste jogo está cifrado, e %s. Ponha a bios7.bin do seu DS na pasta bios (só ela já serve) ou use uma cópia decifrada do cartucho.",
                           bios7_.empty() ? "não há uma bios7.bin para abrir" : "a bios7.bin de bios/ não abre");
                    avisar_dono("O começo deste jogo está cifrado e ele pode não rodar: ponha a bios7.bin do seu DS em bios");
                }
            }
        }
        std::string pasta = jit::pasta_do_jogo("nds", "", rom.data(), rom.size());
        rom_ = std::move(rom);
        tam_rom_ = (uint32_t)rom_.size();
        uint32_t pot = 0x20000;
        while (pot < tam_rom_) pot <<= 1;
        masc_rom_ = pot - 1;
        cpu_[0].t.abrir_cache(op_, pasta, trad9_), cpu_[1].t.abrir_cache(op_, pasta, trad7_);
        save_.abrir(tipo_do_save());
        if (!op_.so_mapa) placa_nova();
        aberto_ = true;
        ligar_console();
        configurar();
        for (Cpu& c : cpu_) c.t.exec->precarregar();
        return true;
    }
    void descarregar_jogo() override {
        fila_.ligar(false);
        for (Cpu& c : cpu_) c.t.fechar();
        aberto_ = false;
    }

    InfoAV av() const override {
        InfoAV a;
        a.fps = kRelogio / (kLinha * (double)kLinhas);
        a.taxa_audio = kRelogio / Som::kCiclosAmostra;
        a.largura = lado_ ? 512 : 256, a.altura = lado_ ? 192 : 384;
        a.largura_max = 512, a.altura_max = 384;
        a.proporcao = lado_ ? 8.0f / 3 : 2.0f / 3;
        return a;
    }

    // Botões do DS nos mesmos lugares. A caneta é o analógico direito (um cursor na tela de baixo) e R3 ou ZR encosta.
    void definir_entrada(const Entrada& en) override {
        const EntradaJogador& j = en.jogador[0];
        const uint32_t b = sem_opostas(j.botoes);
        const auto t = [&](Botao x) { return b >> x & 1u; };
        m_.teclas = (uint16_t)(~(t(BotaoA) | t(BotaoB) << 1 | t(BotaoSelect) << 2 | t(BotaoStart) << 3 | t(BotaoDireita) << 4 | t(BotaoEsquerda) << 5 |
                                 t(BotaoCima) << 6 | t(BotaoBaixo) << 7 | t(BotaoR) << 8 | t(BotaoL) << 9 | t(BotaoX) << 10 | t(BotaoY) << 11) & 0xFFF);
        const int dx = j.analogico[1][0], dy = j.analogico[1][1];
        const auto passo = [](int v) { const int a = std::abs(v); return a < 6000 ? 0 : (v < 0 ? -1 : 1) * (a - 6000) / 24; };
        if (passo(dx) || passo(dy)) m_.mostra_cursor = 120;
        m_.cur_x = std::clamp(m_.cur_x + passo(dx), 0, (256 << 8) - 1);
        m_.cur_y = std::clamp(m_.cur_y + passo(dy), 0, (192 << 8) - 1);
        bool dedo = false, toca = t(BotaoR3) || t(BotaoR2) || t(BotaoL2);
        if (j.toque[0] >= 0 && j.toque[1] >= 0) {   // o dedo: só vale na tela de baixo, e leva o cursor junto
            const int x = j.toque[0] * (lado_ ? 512 : 256) / 32768 - (lado_ ? 256 : 0), y = j.toque[1] * (lado_ ? 192 : 384) / 32768 - (lado_ ? 0 : 192);
            if (x >= 0 && y >= 0) m_.cur_x = x << 8, m_.cur_y = y << 8, dedo = toca = true;
        }
        if (dedo) m_.mostra_cursor = 0;
        else if (toca) m_.mostra_cursor = 120;
        spi_.tocar(toca, m_.cur_x >> 8, m_.cur_y >> 8);
    }

    void rodar_quadro(Saida& sd) override {
        if (!aberto_) return;
        {
            Medidor::Trecho t(medidor_, parte_cpu_);
            m_.quadro_pronto = 0;
            pula_ = op_.ot.pulo.proximo();
            if (op_.ot.cpu.valer()) resto_cpu_ = 0;
            for (Cpu& c : cpu_) ver_teclas(c);
            while (!m_.quadro_pronto && !parou()) fatia();
            som7_.andar(m_.t, som_);
            for (Cpu& c : cpu_) c.t.contar_quadro();
        }
        mostrar(sd);
        entregar_som(sd);
    }

    void reiniciar() override {
        if (!aberto_) return;
        save_.reiniciar();
        ligar_console();
        for (Cpu& c : cpu_) c.t.exec->esquecer_tudo();
    }

    bool salvar_estado(std::vector<uint8_t>& d) override {
        if (!aberto_) return false;
        fila_.esperar();
        d.clear();
        const uint32_t cab[4] = {0x5344'4852, 1, save_.tipo, (uint32_t)spi_.firmware.size()};
        por(d, cab);
        for (Cpu& c : cpu_) por(d, c.t.ctx.regs, 4 * jit::kRegsEstado), por(d, c.t.ctx.pc), por(d, c.e);
        por(d, m_), por(d, vram_.e), por(d, motor_[0].e), por(d, motor_[1].e), por(d, som7_.e), por(d, spi_.e), por(d, relogio_.e), por(d, save_.e);
        por(d, ram_, sizeof ram_), por(d, wram_, sizeof wram_), por(d, wram7_, sizeof wram7_), por(d, itcm_, sizeof itcm_), por(d, dtcm_, sizeof dtcm_);
        por(d, paleta_, sizeof paleta_), por(d, oam_, sizeof oam_), por(d, wifi_, sizeof wifi_);
        por(d, save_.mem.data(), Save::kTam[save_.tipo]);
        por(d, linha3d_ ? linha3d_ : tela_vazia(), 4 * 256 * 192);
        geo_.guardar(d);
        por(d, novo3d_), Geometria::guardar(d, quadro3d_);   // D-404: a lista que ainda vai ser desenhada (fora dos estados até a v0.4.1)
        return true;
    }
    bool carregar_estado(std::span<const uint8_t> d) override {
        if (!aberto_) return false;
        uint32_t cab[4];
        const uint8_t *p = d.data(), *f = p + d.size();
        const auto tira = [&](void* q, size_t n) { if ((size_t)(f - p) < n) return false; std::memcpy(q, p, n), p += n; return true; };
        if (!tira(cab, sizeof cab) || cab[0] != 0x5344'4852 || cab[1] != 1 || cab[2] >= Save::kTipos) return false;
        size_t fixo = 0;
        fixo += 2 * (4 * jit::kRegsEstado + 4 + sizeof(EstadoCpu)) + sizeof m_ + sizeof vram_.e + 2 * sizeof motor_[0].e + sizeof som7_.e + sizeof spi_.e + sizeof relogio_.e + sizeof save_.e;
        fixo += sizeof ram_ + sizeof wram_ + sizeof wram7_ + sizeof itcm_ + sizeof dtcm_ + sizeof paleta_ + sizeof oam_ + sizeof wifi_ + Save::kTam[cab[2]] + 4 * 256 * 192;
        if ((size_t)(f - p) < fixo) return false;
        const uint8_t* g = p + fixo;
        fila_.esperar();
        if (!geo_.repor(g, f)) return false;
        if (f > g) {   // os estados até a v0.4.1 acabam aqui
            const bool novo = *g++ != 0;
            if (!Geometria::repor(g, f, quadro3d_) || g != f) return false;
            novo3d_ = novo;
        }
        for (Cpu& c : cpu_) tira(c.t.ctx.regs, 4 * jit::kRegsEstado), tira(&c.t.ctx.pc, 4), tira(&c.e, sizeof c.e), c.t.ctx.ciclos = 0;
        tira(&m_, sizeof m_), tira(&vram_.e, sizeof vram_.e), tira(&motor_[0].e, sizeof motor_[0].e), tira(&motor_[1].e, sizeof motor_[1].e);
        tira(&som7_.e, sizeof som7_.e), tira(&spi_.e, sizeof spi_.e), tira(&relogio_.e, sizeof relogio_.e), tira(&save_.e, sizeof save_.e);
        tira(ram_, sizeof ram_), tira(wram_, sizeof wram_), tira(wram7_, sizeof wram7_), tira(itcm_, sizeof itcm_), tira(dtcm_, sizeof dtcm_);
        tira(paleta_, sizeof paleta_), tira(oam_, sizeof oam_), tira(wifi_, sizeof wifi_);
        save_.tipo = (Save::Tipo)cab[2];
        tira(save_.mem.data(), Save::kTam[cab[2]]);
        imagem3d_.resize(256 * 192), tira(imagem3d_.data(), 4 * 256 * 192), linha3d_ = imagem3d_.data();
        falta3d_ = false;
        som_.clear();
        vram_.texturas_mudaram(), copia_boa_ = false;
        m_.bancos_mudaram = 1;
        montar_mapa();
        for (Cpu& c : cpu_) c.t.exec->esquecer_tudo();
        return true;
    }

    std::vector<TrechoMemoria> memoria_conquistas() override {
        if (!aberto_) return {};
        return {{0, sizeof ram_, ram_}, {0x01000000, sizeof dtcm_, dtcm_}};
    }
    std::span<uint8_t> memoria_save() override { return aberto_ ? save_.memoria() : std::span<uint8_t>(); }

    void definir_opcao(const std::string& k, const std::string& v) override {
        bool refazer = false;
        if (op_.definir(k, v, refazer)) {
            if (refazer && aberto_) configurar();
        } else if (k == "bios") {
            opcao_bios_ = v;
        } else if (k == "save") {
            opcao_save_ = v;
        } else if (k == "telas") {
            lado_ = v == "lado";
        } else if (k == "video3d") {
            const bool q = v != "processador";
            if (q != quer_placa_) { quer_placa_ = q; if (aberto_) placa_nova(); }
        } else if (k == "video_thread") {
            video_thread_ = v != "0";
            if (aberto_ && !op_.so_mapa) fila_.ligar(video_thread_), copia_boa_ = false;
        } else if (k == "video_desenho") {
            fila_.soltar(v == "0"), copia_boa_ = false;
        } else if (k == "idioma") {
            idioma_ = (uint32_t)std::strtoul(v.c_str(), nullptr, 10) % 6;
        }
    }

    void partes_de_codigo(std::vector<jit::ParteCodigo>& v) override {
        if (!aberto_ || cpu_[0].t.arquivo.empty()) return;
        for (int k = 0; k < 2; k++) {
            const uint32_t *h = cab() + (k ? 0x30 / 4 : 0x20 / 4);   // no cartucho, entrada, endereço, tamanho
            jit::ParteCodigo p = cpu_[k].t.parte(k ? "ARM7TDMI" : "ARM946E-S", k ? static_cast<jit::Tradutor&>(trad7_) : trad9_);
            p.opcoes.so_rom = false;   // o jogo já está na RAM, como o cartucho manda
            p.opcoes.faixas = {{h[2], h[2] + h[3]}, k ? std::pair<uint32_t, uint32_t>{0, sizeof bios7_m_} : std::pair<uint32_t, uint32_t>{0xFFFF0000, 0xFFFF1000}};
            p.entradas = {h[1], k ? 0x18u : 0xFFFF0018u, k ? 8u : 0xFFFF0008u};
            jit::achar_funcoes(jit::Cara::Arm, &rom_[h[0]], (uint32_t)std::min<size_t>(h[3], rom_.size() - h[0]), h[2], p.entradas);
            // O começo do programa salta para o main por um endereço guardado logo depois dele.
            for (uint32_t o = h[1] - h[2], f = o + 0x400; o < f && o + 4 <= h[3] && h[0] + o + 4 <= rom_.size(); o += 4)
                if (const uint32_t x = jit::ler_direto(&rom_[h[0] + o], 4, 0); x >= h[2] && x < h[2] + h[3] && (x & 3) != 2) p.entradas.push_back(x);
            v.push_back(std::move(p));
        }
    }

    std::string status() const override {
        if (!aberto_) return {};
        fila_.esperar();   // o nome de quem desenha pode mudar na outra thread
        return "BIOS: " + texto_bios_ + "; save: " + save_.nome() + "; 3D: " + (des_ ? des_->nome() : "desligado") + "; " + fila_.texto() + "\nARM9: " + cpu_[0].t.status() + "ARM7: " + cpu_[1].t.status();
    }
    std::string parada() const override {
        for (const Cpu& c : cpu_) if (aberto_ && c.t.exec && c.t.exec->diferenca()) return c.t.exec->relatorio();
        return {};
    }

private:
    struct Dma { uint32_t org, dst, cnt, a, b, resta; };
    struct Timer { uint64_t t0; uint16_t valor, recarga, ctl, sobra; };
    struct EstadoCpu {
        uint64_t t_irq;
        uint32_t ie, iflag, ime, dispstat, keycnt;
        uint32_t fila[16], fila_n, fila_i, ultimo;   // o que a OUTRA CPU mandou para esta
        uint32_t fifocnt, sync;
        Dma dma[4];
        Timer timer[4];
        uint32_t enche[4];
        uint8_t parado, dma_pede, postflg, irq_teclas;
    };
    struct Cpu {
        NucleoNds* dono = nullptr;
        CpuTraduzida t;
        EstadoCpu e{};
        bool nove = false;
    };
    static Cpu& cpu(void* p) { return *static_cast<Cpu*>(p); }
    struct Maquina {
        uint64_t t, t_linha, t_cartao;
        uint16_t linha, teclas;
        uint8_t hblank, quadro_pronto, bancos_mudaram, wramcnt;
        uint16_t exmem, exmem7, powcnt1, powcnt2;
        uint32_t dispcap, cap_ativa;
        // CP15
        uint32_t controle, dtcm, itcm, regioes[8], cp15_outros[8], rastro;
        // matemática
        uint32_t divcnt, sqrtcnt;
        uint64_t div_num, div_den, div_res, div_resto, sqrt_param;
        uint32_t sqrt_res;
        // cartucho
        uint16_t auxspicnt, auxspi, spicnt, spidata;
        uint32_t romctrl, cart_resta, cart_end;
        uint8_t cart_cmd[8], cart_id, rcnt_sobra[7];
        uint16_t rcnt, wifi_aleatorio;
        uint32_t biosprot;
        int32_t cur_x = 128 << 8, cur_y = 96 << 8, mostra_cursor;
        uint32_t mmem[4], mmem_n;
    };
    template <class T> static void por(std::vector<uint8_t>& d, const T& v) { por(d, &v, sizeof v); }
    static void por(std::vector<uint8_t>& d, const void* p, size_t n) { const auto* b = static_cast<const uint8_t*>(p); d.insert(d.end(), b, b + n); }

    // ------------------------------------------------------------ cartucho, BIOS e começo
    const uint32_t* cab() const { return reinterpret_cast<const uint32_t*>(rom_.data()); }
    // Código ARM de verdade tem quase tudo com a condição "sempre"; o cifrado, não.
    static bool parece_cifrada(const uint8_t* p) {
        int sempre = 0, thumb = 0, zeros = 0;
        for (uint32_t k = 3; k < 0x800; k += 4) sempre += (p[k] >> 4) == 14, zeros += !p[k];
        for (uint32_t k = 1; k < 0x800; k += 2) thumb += p[k] == 0x46 || p[k] == 0x47 || (p[k] & 0xF8) == 0xF0 || p[k] == 0xB5 || p[k] == 0xBD || p[k] == 0x68 || p[k] == 0x60;
        return sempre < 100 && zeros < 100 && thumb < 100;
    }
    Save::Tipo tipo_do_save() const {
        static const struct { const char* n; Save::Tipo t; } k[] = {
            {"nenhum", Save::Nenhum}, {"eeprom512", Save::Eep512}, {"eeprom8k", Save::Eep8k}, {"fram32k", Save::Fram32k}, {"eeprom64k", Save::Eep64k},
            {"eeprom128k", Save::Eep128k}, {"flash256k", Save::Flash256k}, {"flash512k", Save::Flash512k}, {"flash1m", Save::Flash1m}};
        for (const auto& x : k) if (opcao_save_ == x.n) return x.t;
        return Save::Descobrir;
    }
    void abrir_bios() {
        const auto le = [&](std::initializer_list<const char*> nomes, std::vector<uint8_t>& b) {
            std::string e;
            for (const char* n : nomes) if (ler_arquivo(pasta_bios_ + "/" + n, b, e)) return true;
            b.clear();
            return false;
        };
        std::vector<uint8_t> b9, fw;
        bios7_.clear();
        bios_do_dono_ = false;
        texto_bios_ = "livre (RH-Emu)";
        std::memset(bios9_m_, 0, sizeof bios9_m_), std::memset(bios7_m_, 0, sizeof bios7_m_);
        le({"bios7.bin", "biosnds7.bin"}, bios7_);
        if (opcao_bios_ != "livre" && le({"bios9.bin", "biosnds9.bin"}, b9) && !bios7_.empty()) {
            if (b9.size() >= 0x1000 && b9.size() <= 0x8000 && bios7_.size() == 0x4000) bios_do_dono_ = true, texto_bios_ = "do dono (bios9.bin e bios7.bin)";
            else texto_bios_ += "; bios9.bin e bios7.bin não têm 4 KB e 16 KB e não foram usadas";
        }
        if (bios_do_dono_) {
            for (uint32_t o = 0; o < sizeof bios9_m_; o += 0x1000) std::memcpy(bios9_m_ + o, b9.data(), 0x1000);
            std::memcpy(bios7_m_, bios7_.data(), 0x4000);
        } else {
            std::memcpy(bios9_m_, kBiosArm9, sizeof kBiosArm9), std::memcpy(bios7_m_, kBiosArm7, sizeof kBiosArm7);
        }
        if (opcao_bios_ == "livre" || !le({"firmware.bin", "nds_firmware.bin"}, fw) || (fw.size() != 0x40000 && fw.size() != 0x80000)) fw.clear();
        else texto_bios_ += ", firmware do dono";
        spi_.montar_firmware(std::move(fw), idioma_, u"RH-Emu");
    }
    void placa_nova() {
        fila_.esperar();
        des_ = quer_placa_ ? raster_placa() : nullptr;
        pela_placa_ = des_ != nullptr;
        if (!des_) des_ = raster_software();
        linha3d_ = nullptr, falta3d_ = false;
        fila_.ligar(video_thread_), copia_boa_ = false;
    }
    const uint32_t* tela_vazia() { imagem3d_.assign(256 * 192, 0); return imagem3d_.data(); }

    void ligar_console() {
        fila_.esperar();
        const uint16_t teclas = m_.teclas;
        const int32_t cx = m_.cur_x, cy = m_.cur_y;
        m_ = Maquina{};
        m_.teclas = teclas ? teclas : 0xFFF, m_.cur_x = cx, m_.cur_y = cy;
        m_.t_cartao = kNunca;
        for (Cpu& c : cpu_) c.e = EstadoCpu{}, c.e.t_irq = 0, c.e.postflg = 1;
        std::memset(ram_, 0, sizeof ram_), std::memset(wram_, 0, sizeof wram_), std::memset(wram7_, 0, sizeof wram7_), std::memset(itcm_, 0, sizeof itcm_), std::memset(dtcm_, 0, sizeof dtcm_);
        std::memset(paleta_, 0, sizeof paleta_), std::memset(oam_, 0, sizeof oam_), std::memset(wifi_, 0, sizeof wifi_);
        copia_boa_ = false;
        vram_.reiniciar(), motor_[0].reiniciar(), motor_[1].reiniciar(), geo_.reiniciar(), som7_.reiniciar(0), spi_.reiniciar(), relogio_.reiniciar();
        linha3d_ = nullptr, falta3d_ = false;
        som_.clear();
        std::fill(std::begin(tela_), std::end(tela_), 0u);
        m_.wramcnt = 3, m_.powcnt1 = 0x820F, m_.powcnt2 = 1, m_.exmem = 0xE880;
        m_.controle = 0x00012078, m_.dtcm = 0x0080000A, m_.itcm = 0x00000020;
        m_.romctrl = 0x20000000;
        m_.cart_id = 0xC2;

        // O que o menu do console faz antes de entregar o jogo.
        const uint32_t* h = cab();
        const auto carrega = [&](uint32_t de, uint32_t para, uint32_t n) {
            for (uint32_t k = 0; k < n && de + k < tam_rom_; k++) {
                const uint32_t a = para + k, r = a >> 24;
                if (r == 2) ram_[a & (kRam - 1)] = rom_[de + k];
                else if (r == 3) (a & 0x800000 ? wram7_[a & 0xFFFF] : wram_[a & 0x7FFF]) = rom_[de + k];
            }
        };
        carrega(h[8], h[10], h[11]), carrega(h[12], h[14], h[15]);
        std::memcpy(&ram_[0x3FFE00], rom_.data(), 0x170);
        const uint32_t id = 0xC2 | ((tam_rom_ >> 20 ? (tam_rom_ >> 20) - 1 : 0) & 0xFF) << 8;
        const auto p32 = [&](uint32_t o, uint32_t v) { std::memcpy(&ram_[o & (kRam - 1)], &v, 4); };
        const auto p16 = [&](uint32_t o, uint32_t v) { std::memcpy(&ram_[o & (kRam - 1)], &v, 2); };
        for (uint32_t b : {0x3FF800u, 0x3FFC00u}) p32(b, id), p32(b + 4, id), p16(b + 8, h[0x15C / 4] >> 16), p16(b + 10, h[0x6C / 4]);
        p16(0x3FF850, 0x5835), p16(0x3FFC10, 0x5835);
        p32(0x3FF880, 7), p32(0x3FF884, 6);
        p16(0x3FFC40, 1);
        std::memcpy(&ram_[0x3FFC80], spi_.ajustes(), 0x70);
        chip_id_ = id;

        montar_mapa();
        jit::Contexto &a = cpu_[0].t.ctx, &b = cpu_[1].t.ctx;
        arm::reiniciar(a, h[9], arm::Variante::V5TE), arm::reiniciar(b, h[13], false);
        const auto pilhas = [](jit::Contexto& c, uint32_t sys, uint32_t irq, uint32_t svc, uint32_t pc) {
            c.regs[arm::B_SVC] = svc, c.regs[arm::B_IRQ] = irq;
            c.regs[arm::CTRL] = arm::M_SYS | (pc & 1 ? arm::T_BIT : 0);
            c.regs[13] = c.regs[arm::B_USR + 5] = sys;
            c.regs[12] = c.regs[14] = pc;
        };
        pilhas(a, 0x00803EC0, 0x00803FA0, 0x00803FC0, h[9]), pilhas(b, 0x0380FF00, 0x0380FFB0, 0x0380FFDC, h[13]);
        a.usuario = &ganchos_;
        a.ciclos = b.ciclos = 0;
        esperas7();
        motor_[0].comecar_quadro(), motor_[1].comecar_quadro();
    }
    // Esperas do ARM7: a RAM principal é um chip de 16 bits.
    void esperas7() {
        auto& e = cpu_[1].t.ctx.espera;
        std::memset(e, 0, sizeof e);
        const auto regiao = [&](int r, int n16, int s16, int n32, int s32) {
            e[arm::EspDado16][r] = (int8_t)(n16 - 1), e[arm::EspDado32][r] = (int8_t)(n32 - 1), e[arm::EspSeq32][r] = (int8_t)(s32 - 1);
            e[arm::EspBusca16][r] = (int8_t)(s16 - 1), e[arm::EspBusca32][r] = (int8_t)(s32 - 1);
            e[arm::EspSalto16][r] = (int8_t)(n16 + s16 - 2), e[arm::EspSalto32][r] = (int8_t)(n32 + s32 - 2);
        };
        for (int r = 0; r < 16; r++) regiao(r, 1, 1, 1, 1);
        regiao(2, 8, 1, 9, 2), regiao(6, 1, 1, 2, 2);
        for (int r = 8; r < 11; r++) regiao(r, 10, 6, 16, 12);
        for (int r = 0; r < 16; r++) e[arm::EspRom16][r] = e[arm::EspDado16][r], e[arm::EspRom32][r] = e[arm::EspDado32][r];
    }
    void configurar() {
        cpu_[0].t.criar(op_, trad9_, ref_[0], 32u << 20), cpu_[1].t.criar(op_, trad7_, ref_[1], 16u << 20);
        cpu_[0].t.exec->juntar(*cpu_[1].t.exec);
    }

    // ------------------------------------------------------------ mapa
    void montar_mapa() {
        for (Cpu& c : cpu_) {
            CpuTraduzida& t = c.t;
            for (uint32_t a = 0x02000000; a < 0x03000000; a += kRam) t.ligar(a, kRam, ram_, ram_);
        }
        cpu_[1].t.ligar(0, 0x4000, bios7_m_, nullptr);
        for (uint32_t a = 0x03800000; a < 0x04000000; a += 0x10000) cpu_[1].t.ligar(a, 0x10000, wram7_, wram7_);
        cpu_[0].t.ligar(0x0FFF0000, 0x8000, bios9_m_, nullptr);
        for (uint32_t a = 0x05000000; a < 0x05001000; a += 0x1000) (void)a;
        mapa_wram(), refazer_bancos(), mapa_tcm();
    }
    void mapa_wram() {
        const uint32_t w = m_.wramcnt;
        CpuTraduzida &n = cpu_[0].t, &s = cpu_[1].t;
        for (uint32_t a = 0x03000000; a < 0x04000000; a += 0x4000) {
            uint8_t* p = w == 0 ? wram_ + (a & 0x4000) : w == 1 ? wram_ + 0x4000 : w == 2 ? wram_ : nullptr;
            if (!no_tcm(a)) n.ligar(a, 0x4000, p ? p : zeros_, p);
        }
        for (uint32_t a = 0x03000000; a < 0x03800000; a += 0x4000) {
            uint8_t* p = w == 3 ? wram_ + (a & 0x4000) : w == 1 ? wram_ : w == 2 ? wram_ + 0x4000 : wram7_ + (a & 0xC000);
            s.ligar(a, 0x4000, p, p);
        }
    }
    // A VRAM se lê direto; a escrita passa pelo chip (o ARM9 não grava bytes nela).
    void refazer_bancos() {
        m_.bancos_mudaram = 0;
        vram_.refazer();
        if (fila_.ligada() && copia_boa_) {
            if (vram_.juntas()) copia_boa_ = false;   // dois bancos no mesmo lugar: raro, e copia-se tudo
            else fila_.pedir([this, c = std::to_array(vram_.e.cnt)] { std::copy(c.begin(), c.end(), vram_v_.e.cnt), vram_v_.refazer(); });
        }
        CpuTraduzida &n = cpu_[0].t, &s = cpu_[1].t;
        const auto faixa = [&](CpuTraduzida& c, uint32_t ini, uint32_t fim, Visao v) {
            const uint32_t masc = v == VisLcdc ? 63u : kPaginasVisao[v] - 1u;
            for (uint32_t a = ini, p = 0; a < fim; a += 0x4000, p++) {
                const uint32_t q = p & masc;
                uint8_t* l = q < kPaginasVisao[v] ? const_cast<uint8_t*>(vram_.pag(v, q)) : zeros_;
                if (!no_tcm(a) || &c != &n) c.ligar(a, 0x4000, l, nullptr);
            }
        };
        faixa(n, 0x06000000, 0x06200000, VisABg), faixa(n, 0x06200000, 0x06400000, VisBBg), faixa(n, 0x06400000, 0x06600000, VisAObj);
        faixa(n, 0x06600000, 0x06800000, VisBObj), faixa(n, 0x06800000, 0x07000000, VisLcdc), faixa(s, 0x06000000, 0x07000000, VisArm7);
    }
    uint32_t ini_dtcm() const { return m_.dtcm & 0x0FFFF000; }
    uint32_t tam_dtcm() const { return std::clamp<uint32_t>(0x200u << (m_.dtcm >> 1 & 31), 0x1000, 0x10000000); }
    uint32_t tam_itcm() const { return std::clamp<uint32_t>(0x200u << (m_.itcm >> 1 & 31), 0x1000, 0x02000000); }
    bool no_tcm(uint32_t a) const {
        a &= 0x0FFFFFFF;
        return ((m_.controle & 0x40000) && a < tam_itcm()) || ((m_.controle & 0x10000) && a - ini_dtcm() < tam_dtcm());
    }
    // Com o "modo de carga" ligado (bits 17 e 19), a escrita vai para a TCM e a leitura vê o que está embaixo dela.
    void mapa_tcm() {
        CpuTraduzida& n = cpu_[0].t;
        for (uint32_t a = tcm_ini_; a < tcm_fim_; a += 0x1000) embaixo(a);
        tcm_ini_ = tcm_fim_ = 0;
        const auto por = [&](uint32_t a, uint8_t* t, bool carga) {
            if (carga) embaixo(a), n.ligar(a, 0x1000, n.mapa.ler[a >> 12], t);
            else n.ligar(a, 0x1000, t, t);
        };
        const uint32_t ti = m_.controle & 0x40000 ? tam_itcm() : 0;
        for (uint32_t a = 0; a < 0x02000000; a += 0x1000) if (a < ti) por(a, itcm_ + (a & 0x7000), m_.controle & 0x80000); else n.ligar(a, 0x1000, nullptr, nullptr);
        if (m_.controle & 0x10000) {
            const uint32_t i = ini_dtcm(), f = std::min(i + tam_dtcm(), 0x10000000u);
            for (uint32_t a = std::max(i, ti); a < f; a += 0x1000) por(a, dtcm_ + (a & 0x3000), m_.controle & 0x20000);
            tcm_ini_ = i, tcm_fim_ = f;
        }
    }
    void embaixo(uint32_t a) {
        CpuTraduzida& n = cpu_[0].t;
        const uint32_t r = a >> 24;
        uint8_t *l = nullptr, *e = nullptr;
        if (r == 2) l = e = ram_ + (a & 0x3FF000);
        else if (r == 3) {
            const uint32_t w = m_.wramcnt;
            e = w == 0 ? wram_ + (a & 0x7000) : w == 1 ? wram_ + 0x4000 + (a & 0x3000) : w == 2 ? wram_ + (a & 0x3000) : nullptr;
            l = e ? e : zeros_;
        } else if (r == 6) m_.bancos_mudaram = 1;
        else if (a >= 0x0FFF0000 && a < 0x0FFF8000) l = bios9_m_ + (a & 0x7000);
        n.ligar(a, 0x1000, l, e);
    }

    // ------------------------------------------------------------ CP15
    uint32_t ler_cp15(uint32_t i) const {
        const uint32_t n = i >> 16 & 15, m = i & 15, o = i >> 5 & 7;
        switch (n << 8 | m << 4 | o) {
            case 0x000: return 0x41059461;
            case 0x001: return 0x0F0D2112;
            case 0x002: return 0x00140180;
            case 0x100: return m_.controle;
            case 0x910: return m_.dtcm;
            case 0x911: return m_.itcm;
            case 0xD01: case 0xD11: return m_.rastro;
        }
        if (n == 6 && !o) return m_.regioes[m & 7];
        if (n == 2 || n == 3 || n == 5) return m_.cp15_outros[(n * 2 + o) & 7];
        return 0;
    }
    void esc_cp15(uint32_t i, uint32_t v) {
        const uint32_t n = i >> 16 & 15, m = i & 15, o = i >> 5 & 7;
        Cpu& c = cpu_[0];
        switch (n << 8 | m << 4 | o) {
            case 0x100:
                m_.controle = (v & 0x000FF085) | 0x78;
                c.t.ctx.regs[arm::VETOR] = v & 0x2000 ? 0xFFFF0000 : 0;
                mapa_tcm();
                return;
            case 0x704: case 0x782: c.e.parado = 1, parar(c); return;
            case 0x910: if (m_.dtcm != v) m_.dtcm = v, mapa_tcm(); return;
            case 0x911: if (m_.itcm != v) m_.itcm = v, mapa_tcm(); return;
            case 0xD01: case 0xD11: m_.rastro = v; return;
        }
        if (n == 6 && !o) m_.regioes[m & 7] = v;
        else if (n == 2 || n == 3 || n == 5) m_.cp15_outros[(n * 2 + o) & 7] = v;
    }

    // ------------------------------------------------------------ tempo
    // Ciclos já andados por esta CPU na fatia, em tempo do ARM7.
    uint64_t agora(const Cpu& c) const { return m_.t + (c.nove ? op_.ot.cpu.tempo(c.t.ctx.ciclos) >> 1 : c.t.ctx.ciclos); }
    static void parar(Cpu& c) { c.t.exec->sair(), c.t.ctx.regs[jit::kRegCodigoEscrito] = 1; }
    bool parou() const { return cpu_[0].t.exec->diferenca() || cpu_[1].t.exec->diferenca(); }
    static void pedir(Cpu& c, uint32_t i) { c.e.iflag |= i; }
    static bool irq_pedida(const Cpu& c) { return (c.e.ime & 1) && (c.e.ie & c.e.iflag); }

    void andar_cpu(int qual, uint32_t alvo) {
        Cpu& c = cpu_[qual];
        jit::Contexto& x = c.t.ctx;
        while (!jit::passou(x.ciclos, alvo)) {
            if (qual == 0 && geo_.cheia()) { x.ciclos = alvo; return; }   // a fila do 3D encheu: o ARM9 espera o VBlank
            if (c.e.dma_pede) rodar_dma(c);
            if (m_.bancos_mudaram) refazer_bancos();
            if (c.e.parado) {
                if (!(c.e.ie & c.e.iflag)) { x.ciclos = alvo; return; }
                c.e.parado = 0;
            }
            if (jit::passou(x.ciclos, alvo)) return;
            if (irq_pedida(c)) {
                if (arm::interromper(x)) x.ciclos += 4;
                else { c.t.exec->rodar(std::min(x.ciclos + 32, alvo)); continue; }   // mascarada no CPSR
            }
            c.t.exec->rodar(alvo);
            if (parou()) return;
        }
    }
    void fatia() {
        const uint64_t ev = proximo_evento();
        const uint32_t n = (uint32_t)std::clamp<uint64_t>(ev > m_.t ? ev - m_.t : 1, 1, kFatia);
        uint32_t n9 = 2 * n;
        if (!op_.ot.cpu.normal()) {   // D-477: só o ARM9; o ARM7 cuida do som
            const uint32_t k = n9 * 8 + resto_cpu_, o = op_.ot.cpu.oitavos;
            n9 = k / o, resto_cpu_ = k % o;
        }
        andar_cpu(0, n9);
        andar_cpu(1, n);
        m_.t += n;
        cpu_[0].t.ctx.ciclos -= n9, cpu_[1].t.ctx.ciclos -= n;   // o que passou do alvo fica para a próxima
        eventos();
    }
    uint64_t proximo_evento() const {
        uint64_t ev = m_.t_linha + (m_.hblank ? kLinha : kHBlank);
        ev = std::min(ev, m_.t_cartao);
        for (const Cpu& c : cpu_) for (int k = 0; k < 4; k++) ev = std::min(ev, estouro(c, k));
        return ev;
    }
    void eventos() {
        const uint64_t t = m_.t;
        if (m_.t_cartao <= t) m_.t_cartao = kNunca, cartao_pronto();
        for (Cpu& c : cpu_) for (int k = 0; k < 4; k++) if (estouro(c, k) <= t) andar_timer(c, k, t);
        if (!m_.hblank && m_.t_linha + kHBlank <= t) comecar_hblank();
        if (m_.hblank && m_.t_linha + kLinha <= t) comecar_linha();
        if (geo_.irq()) pedir(cpu_[0], IrqGeometria);
    }
    void comecar_hblank() {
        m_.hblank = 1;
        if (m_.linha < 192) desenhar_linha(m_.linha);
        for (Cpu& c : cpu_) if (c.e.dispstat & 0x10) pedir(c, IrqHBlank);
        if (m_.linha < 192) disparar(cpu_[0], 2);
        som7_.andar(m_.t, som_);
    }
    void comecar_linha() {
        m_.hblank = 0;
        m_.t_linha += kLinha;
        m_.linha = (uint16_t)((m_.linha + 1) % kLinhas);
        const uint32_t y = m_.linha;
        if (y == 0) {
            motor_[0].comecar_quadro(), motor_[1].comecar_quadro();
            m_.cap_ativa = m_.dispcap >> 31;
            if (pula_ && m_.cap_ativa) {   // D-476: a captura grava a imagem na VRAM, e o jogo pode usá-la depois: este quadro sai
                pula_ = false;
                if (quer3d()) pedir3d();
            }
            if (falta3d_ && !atrasa3d()) trazer3d();
        }
        if (y == 192) {
            m_.quadro_pronto = 1;
            if (m_.cap_ativa) m_.dispcap &= 0x7FFFFFFF, m_.cap_ativa = 0;
            for (Cpu& c : cpu_) {
                if (c.e.dispstat & 8) pedir(c, IrqVBlank);
                disparar(c, 1);
            }
            fila_.esperar(senha_quadro3d_);
            if (geo_.vblank(quadro3d_)) {
                novo3d_ = true;
                disparar(cpu_[0], 7);
            }
        }
        // O console desenha o 3D a partir da linha 214, com as texturas que estiverem na memória ali.
        if (y == 214) {
            if (falta3d_) trazer3d(true);   // D-480: o que ficou do quadro anterior; a placa teve o quadro inteiro para acabar
            if (!pula_ && quer3d()) pedir3d();
        }
        for (Cpu& c : cpu_) {
            const uint32_t alvo = c.e.dispstat >> 8 | (c.e.dispstat & 0x80) << 1;
            if ((c.e.dispstat & 0x20) && y == alvo) pedir(c, IrqVCount);
        }
        if (y < 192) disparar(cpu_[0], 4);
        if (y >= 2 && y < 194) disparar(cpu_[0], 3);
    }
    bool quer3d() { return (novo3d_ || versao3d_ != vram_.versao_textura()) && (m_.powcnt1 & 4); }
    // D-480: com "pular leituras da placa", a tela sai com o 3D do quadro anterior, e ninguém espera a placa.
    bool atrasa3d() const { return op_.ot.leituras && pela_placa_; }
    void pedir3d() {
        novo3d_ = false, versao3d_ = vram_.versao_textura();
        falta3d_ = true;
        copiar_mudancas();
        senha_quadro3d_ = fila_.pedir([this, v = de_onde()] {
            trechos_.montar(quadro3d_);
            des_->desenhar(trechos_, *v);
        });
    }
    void trazer3d(bool guarda = false) {
        falta3d_ = false;
        senha_quadro3d_ = fila_.pedir([this, guarda] {
            linha3d_ = des_->pronto();
            if (!des_->falhou()) {   // D-400: este quadro ela já refez pelo processador, que fica com os próximos
                if (guarda) imagem3d_.assign(linha3d_, linha3d_ + 256 * 192), linha3d_ = imagem3d_.data();
                return;
            }
            imagem3d_.assign(linha3d_, linha3d_ + 256 * 192), linha3d_ = imagem3d_.data();
            des_ = raster_software(), pela_placa_ = false;
        });
    }

    // ------------------------------------------------------------ vídeo
    // D-404: a linha sai na segunda thread de vídeo, com os registradores como estavam no HBlank e de uma cópia da VRAM, da paleta e
    // dos objetos: antes de cada linha vão pela fila só as páginas de 4 KB que mudaram, e a CPU nunca espera para escrever. Na linha
    // com captura, que grava na VRAM, o motor A fica na thread da CPU.
    static constexpr uint32_t kPagCores = kTamVram >> 12, kCargas = 256;
    struct Carga { uint32_t pag; uint8_t d[4096]; };
    const Vram* de_onde() const { return fila_.ligada() ? &vram_v_ : &vram_; }
    uint8_t* pagina_v(uint32_t p) { return p == kPagCores ? cores_v_ : vram_v_.e.mem + (p << 12); }
    void copiar_mudancas() {
        if (!fila_.ligada() || (copia_boa_ && !vram_.mudou && !cores_mudaram_)) return;
        if (!copia_boa_ || vram_.juntas()) {
            fila_.esperar();
            vram_v_.e = vram_.e, vram_v_.refazer(), vram_v_.copiar_juntas(vram_), vram_v_.texturas_mudaram();
            std::memcpy(cores_v_, paleta_, 0x800), std::memcpy(cores_v_ + 0x800, oam_, 0x800);
            std::memset(vram_.suja, 0, sizeof vram_.suja);
            vram_.mudou = cores_mudaram_ = false, copia_boa_ = true;
            return;
        }
        if (cargas_.empty()) cargas_.resize(kCargas);
        if (fila_.pronta(senha_carga_)) carga_n_ = 0;
        const auto manda = [&](uint32_t p, const uint8_t* a, const uint8_t* b) {   // duas metades de 2 KB
            if (carga_n_ == kCargas) fila_.esperar(senha_carga_), carga_n_ = 0;
            Carga* c = &cargas_[carga_n_++];
            c->pag = p, std::memcpy(c->d, a, 2048), std::memcpy(c->d + 2048, b, 2048);
            senha_carga_ = fila_.pedir([this, c] { std::memcpy(pagina_v(c->pag), c->d, 4096); });
        };
        if (vram_.mudou)
            for (uint32_t p = 0; p < kPagCores; p++)
                if (vram_.suja[p]) vram_.suja[p] = 0, manda(p, vram_.e.mem + (p << 12), vram_.e.mem + (p << 12) + 2048);
        if (cores_mudaram_) manda(kPagCores, paleta_, oam_);
        vram_.mudou = cores_mudaram_ = false;
    }
    struct Linha {
        Motor2d::Estado e[2];
        uint16_t mmem[256];
        int16_t y;
        uint8_t modo, liga_a, liga_b, tem3d, troca, so_b;
    };
    static void poe_cor(uint32_t* d, const uint32_t* l) {
        for (int x = 0; x < 256; x++) { const uint32_t c = l[x]; d[x] = (c & 0x3F) << 18 | (c & 0x30) << 12 | (c & 0x3F00) << 2 | (c & 0x3000) >> 4 | (c >> 14 & 0xFC) | (c >> 20 & 3); }
    }
    uint32_t* onde(int y, int tela) { return lado_ ? tela_ + 512 * y + 256 * tela : tela_ + 256 * (y + 192 * tela); }
    void linha_a(Motor2d& m, const Vram& v, const Linha& l, uint32_t n_cap) {
        static const uint32_t nada[256] = {};
        const uint32_t* tres = l.tem3d && linha3d_ ? linha3d_ + 256 * l.y : nada;
        uint32_t a[256], grafico[256];
        if (l.liga_a && (l.modo == 1 || n_cap)) m.linha(l.y, grafico, tres);
        if (!l.liga_a || l.modo == 0) std::fill(a, a + 256, 0x3F3F3Fu);
        else if (l.modo == 1) std::memcpy(a, grafico, sizeof a);
        else if (l.modo == 2) for (uint32_t x = 0; x < 256; x++) a[x] = cor18(v.ler16(VisLcdc, (l.e[0].dispcnt >> 18 & 3) * 0x20000 + ((uint32_t)l.y * 256 + x) * 2) & 0x7FFF);
        else for (uint32_t x = 0; x < 256; x++) a[x] = cor18(l.mmem[x] & 0x7FFFu);
        if (n_cap) capturar(l.y, n_cap, grafico, tres);
        if (l.liga_a) m.brilho(a);
        poe_cor(onde(l.y, l.troca ? 0 : 1), a);
    }
    void linha_b(Motor2d& m, const Linha& l) {
        uint32_t b[256];
        if (l.liga_b && (l.e[1].dispcnt >> 16 & 1)) m.linha(l.y, b, nullptr);
        else std::fill(b, b + 256, 0x3F3F3Fu);
        if (l.liga_b) m.brilho(b);
        poe_cor(onde(l.y, l.troca ? 1 : 0), b);
    }
    void desenhar_linha(int y) {
        if (m_.bancos_mudaram) refazer_bancos();
        if (pula_) {
            if ((m_.powcnt1 >> 1 & 1) && (motor_[0].e.dispcnt >> 16 & 3) == 1) motor_[0].andar_janelas(y);
            if ((m_.powcnt1 >> 9 & 1) && (motor_[1].e.dispcnt >> 16 & 1)) motor_[1].andar_janelas(y);
            motor_[0].fim_linha(), motor_[1].fim_linha();
            return;
        }
        Linha& l = linhas_[y];   // o quadro inteiro cabe, e mostrar() espera por ele: esta vaga está livre
        l.y = (int16_t)y, l.modo = motor_[0].e.dispcnt >> 16 & 3;
        l.liga_a = m_.powcnt1 >> 1 & 1, l.liga_b = m_.powcnt1 >> 9 & 1, l.tem3d = (m_.powcnt1 & 0x0C) != 0;
        l.troca = m_.powcnt1 >> 15;   // o motor A na tela de cima
        const uint32_t n_cap = y < kAltCap[m_.dispcap >> 20 & 3] && m_.cap_ativa ? kLargCap[m_.dispcap >> 20 & 3] : 0;
        l.so_b = n_cap != 0;
        if (l.liga_a && (l.modo == 1 || n_cap)) motor_[0].andar_janelas(y);
        if (l.liga_b && (motor_[1].e.dispcnt >> 16 & 1)) motor_[1].andar_janelas(y);
        l.e[0] = motor_[0].e, l.e[1] = motor_[1].e;
        if (l.modo == 3) std::memcpy(l.mmem, mmem_linha_, sizeof l.mmem);
        copiar_mudancas();
        if (n_cap) fila_.esperar(senha_quadro3d_), linha_a(motor_[0], vram_, l, n_cap);
        senha_linhas_ = fila_.pedir([this, p = &l, m = fila_.ligada() ? motor_v_ : motor_, v = de_onde()] {
            m[0].e = p->e[0], m[1].e = p->e[1];
            if (!p->so_b) linha_a(m[0], *v, *p, 0);
            linha_b(m[1], *p);
        });
        motor_[0].fim_linha(), motor_[1].fim_linha();
    }
    static constexpr int kAltCap[4] = {128, 64, 128, 192};
    static constexpr uint32_t kLargCap[4] = {128, 256, 256, 256};
    uint16_t lcdc(uint32_t a) const { return vram_.ler16(VisLcdc, a); }
    void capturar(int y, uint32_t larg, const uint32_t* grafico, const uint32_t* tres) {
        const uint32_t c = m_.dispcap, banco = c >> 16 & 3, modo = c >> 29 & 3, eva = std::min(c & 31, 16u), evb = std::min(c >> 8 & 31, 16u);
        if (vram_.cnt((int)banco) & 7 || !(vram_.cnt((int)banco) & 0x80)) return;
        const uint32_t dst = banco * 0x20000, od = (c >> 18 & 3) * 0x8000 + (uint32_t)y * larg * 2;
        const uint32_t bl = motor_[0].e.dispcnt >> 18 & 3, ob = ((motor_[0].e.dispcnt >> 16 & 3) == 2 ? 0 : (c >> 26 & 3) * 0x8000) + (uint32_t)y * 256 * 2;
        for (uint32_t x = 0; x < larg; x++) {
            uint32_t a = 0, b = 0;
            if (modo != 1) {
                const uint32_t s = c >> 24 & 1 ? tres[x] : grafico[x] | 0x1F000000;
                a = (s >> 1 & 31) | (s >> 9 & 31) << 5 | (s >> 17 & 31) << 10 | (s >> 24 ? 0x8000u : 0);
            }
            if (modo) b = c >> 25 & 1 ? mmem_linha_[x] | 0x8000u : lcdc(bl * 0x20000 + ((ob + x * 2) & 0x1FFFF));
            uint32_t r = modo == 0 ? a : b;
            if (modo >= 2) {
                r = ((a & 0x8000) && eva) || ((b & 0x8000) && evb) ? 0x8000 : 0;
                const uint32_t pa = a & 0x8000 ? eva : 0, pb = b & 0x8000 ? evb : 0;
                for (int k = 0; k < 15; k += 5) r |= std::min(((a >> k & 31) * pa + (b >> k & 31) * pb + 8) >> 4, 31u) << k;
            }
            const uint32_t e = dst + ((od + x * 2) & 0x1FFFF);
            vram_.esc(VisLcdc, e, r, 16);
        }
        for (uint32_t o : {0u, larg * 2 - 2}) sujar(vram_.pag(VisLcdc, (dst + ((od + o) & 0x1FFFF)) >> 14), (od + o) & 0x3FFF);
    }
    void mostrar(Saida& sd) {
        const unsigned l = lado_ ? 512 : 256, a = lado_ ? 192 : 384;
        if (pula_) {
            if (m_.mostra_cursor > 0) m_.mostra_cursor--;
            return entregar(sd, nullptr, l, a, l * 4);
        }
        fila_.esperar(senha_linhas_);
        if (m_.mostra_cursor > 0) {
            m_.mostra_cursor--;
            const int ox = (lado_ ? 256 : 0) + (m_.cur_x >> 8), oy = (lado_ ? 0 : 192) + (m_.cur_y >> 8);
            for (int d = -5; d <= 5; d++) {
                if (std::abs(d) < 2) continue;
                const int px[2] = {ox + d, ox}, py[2] = {oy, oy + d};
                for (int k = 0; k < 2; k++)
                    if (px[k] >= (lado_ ? 256 : 0) && px[k] < (int)l && py[k] >= (lado_ ? 0 : 192) && py[k] < (int)a) { uint32_t& p = tela_[(size_t)py[k] * l + (size_t)px[k]]; p = p ^ 0xFFFFFF; }
            }
        }
        entregar(sd, tela_, l, a, l * 4);
    }

    // ------------------------------------------------------------ timers
    static int divisor(uint16_t c) { static const int k[4] = {0, 6, 8, 10}; return k[c & 3]; }
    static bool cascata(const Cpu& c, int k) { return k && (c.e.timer[k].ctl & 4); }
    static uint64_t estouro(const Cpu& c, int k) {
        const Timer& t = c.e.timer[k];
        if (!(t.ctl & 0x80) || cascata(c, k)) return kNunca;
        if (!(t.ctl & 0x40) && !(k < 3 && (c.e.timer[k + 1].ctl & 0x84) == 0x84)) return kNunca;
        const int p = divisor(t.ctl);
        return ((t.t0 >> p) + (0x10000u - t.valor)) << p;
    }
    static void andar_timer(Cpu& c, int k, uint64_t t) {
        Timer& x = c.e.timer[k];
        if (!(x.ctl & 0x80) || cascata(c, k) || t <= x.t0) return;
        const int p = divisor(x.ctl);
        const uint64_t n = (t >> p) - (x.t0 >> p);
        x.t0 = t;
        somar_timer(c, k, n);
    }
    static void somar_timer(Cpu& c, int k, uint64_t n) {
        Timer& x = c.e.timer[k];
        const uint32_t ate = 0x10000u - x.valor;
        if (n < ate) { x.valor = (uint16_t)(x.valor + n); return; }
        n -= ate;
        const uint32_t per = 0x10000u - x.recarga;
        x.valor = (uint16_t)(x.recarga + n % per);
        if (x.ctl & 0x40) pedir(c, IrqTimer0 << k);
        if (k < 3 && (c.e.timer[k + 1].ctl & 0x84) == 0x84) somar_timer(c, k + 1, 1 + n / per);
    }
    void esc_timer(Cpu& c, int k, bool ctl, uint32_t v, uint32_t m) {
        const uint64_t t = agora(c);
        for (int j = 0; j <= k; j++) andar_timer(c, j, t);
        Timer& x = c.e.timer[k];
        if (!ctl) { x.recarga = (uint16_t)((x.recarga & ~m) | (v & m)); return; }
        const uint16_t antes = x.ctl;
        x.ctl = (uint16_t)(((x.ctl & ~m) | (v & m)) & 0xC7);
        if ((x.ctl & 0x80) && !(antes & 0x80)) x.valor = x.recarga, x.t0 = t;
        else if ((antes ^ x.ctl) & 7) x.t0 = t;
        parar(c);
    }

    // ------------------------------------------------------------ DMA
    static uint32_t modo_dma(const Cpu& c, int k) {
        const uint32_t v = c.e.dma[k].cnt;
        if (c.nove) return v >> 27 & 7;
        const uint32_t m = v >> 28 & 3;
        return m == 2 ? 5 : m == 3 ? 6 : m;
    }
    void disparar(Cpu& c, uint32_t modo) {
        for (int k = 0; k < 4; k++) if (c.e.dma[k].cnt >> 31 && modo_dma(c, k) == modo) c.e.dma_pede |= (uint8_t)(1 << k);
    }
    void esc_dma(Cpu& c, uint32_t o, uint32_t v, uint32_t m) {
        const int k = (int)(o / 12);
        Dma& d = c.e.dma[k];
        const auto poe = [&](uint32_t& r, uint32_t vale) { r = (r & ~(m & vale)) | (v & m & vale); };
        if (o % 12 == 0) return poe(d.org, c.nove || k ? 0x0FFFFFFE : 0x07FFFFFE);
        if (o % 12 == 4) return poe(d.dst, c.nove || k == 3 ? 0x0FFFFFFE : 0x07FFFFFE);
        const uint32_t antes = d.cnt;
        poe(d.cnt, c.nove ? 0xFFFFFFFF : k == 3 ? 0xF7E0FFFF : 0xF7E03FFF);
        if (!(d.cnt >> 31)) { c.e.dma_pede &= (uint8_t)~(1 << k); return; }
        if (antes >> 31) return;
        d.a = d.org, d.b = d.dst, d.resta = 0;
        const uint32_t md = modo_dma(c, k);
        if (md == 0 || (md == 7 && geo_.cabe_dma()) || (md == 5 && m_.cart_resta && m_.t_cartao == kNunca)) c.e.dma_pede |= (uint8_t)(1 << k), parar(c);
    }
    void rodar_dma(Cpu& c) {
        while (c.e.dma_pede) {
            const int k = __builtin_ctz(c.e.dma_pede);
            c.e.dma_pede &= (uint8_t)~(1 << k);
            canal_dma(c, k);
        }
    }
    void canal_dma(Cpu& c, int k) {
        static const int kPasso[4] = {1, -1, 0, 1};
        Dma& d = c.e.dma[k];
        const uint32_t md = modo_dma(c, k), n = d.cnt >> 26 & 1 ? 4 : 2, larg = n * 8;
        const uint32_t masc = c.nove ? 0x1FFFFF : k == 3 ? 0xFFFF : 0x3FFF;
        if (!d.resta) d.resta = (d.cnt & masc) ? d.cnt & masc : masc + 1;
        const int pa = kPasso[d.cnt >> 23 & 3] * (int)n, pb = kPasso[d.cnt >> 21 & 3] * (int)n;
        uint32_t quer = d.resta;
        if (md == 4) quer = std::min(d.resta, 128u);
        if (md == 5) {   // o cartucho entrega o bloco todo; com o canal de uma palavra repetindo, ele roda até acabar
            quer = m_.cart_resta / 4;
            if (!quer) return;
        }
        uint32_t feitos = 0;
        for (; feitos < quer; feitos++) {
            if (md == 7 && !geo_.cabe_dma()) { d.resta -= feitos; c.t.ctx.ciclos += feitos * 4; return; }   // continua no VBlank
            const uint32_t v = ler_dma(c, d.a & ~(n - 1), larg);
            esc(c, d.b & ~(n - 1), v, larg);
            d.a += (uint32_t)pa, d.b += (uint32_t)pb;
        }
        c.t.ctx.ciclos += c.nove ? feitos * 2 : feitos * 2 + 2;
        if (md == 5) d.resta = d.resta > feitos ? d.resta - feitos : 0;
        else d.resta -= feitos;
        const bool repete = (d.cnt >> 25 & 1) && md;
        if (md == 4 && d.resta) return;
        if (md == 5 && d.resta && !repete) return;
        d.resta = 0;
        if (!repete) d.cnt &= 0x7FFFFFFF;
        else if ((d.cnt >> 21 & 3) == 3) d.b = d.dst;
        if (d.cnt >> 30 & 1) pedir(c, IrqDma0 << k);
    }
    // A DMA não enxerga as memórias coladas no ARM9.
    uint32_t ler_dma(Cpu& c, uint32_t e, uint32_t larg) {
        if (c.nove && e >> 24 == 2) { uint32_t v = 0; std::memcpy(&v, ram_ + (e & (kRam - 1)), larg / 8); return v; }
        return ler(c, e, larg);
    }

    // ------------------------------------------------------------ memória que não é página direta
    void sujar(const uint8_t* pagina, uint32_t o) { for (Cpu& c : cpu_) c.t.exec->escrita_externa(pagina, o); }
    // Escrita de fora da CPU (DMA e captura de som) em memória comum.
    void gravar(Cpu& c, uint32_t e, uint32_t v, uint32_t larg) {
        e &= 0x0FFFFFFF;
        uint8_t* p = nullptr;
        uint32_t o = 0;
        if (e >> 24 == 2) p = ram_, o = e & (kRam - 1);
        else if (uint8_t* q = c.t.mapa.esc[e >> 12]) p = q, o = e & 0xFFF;
        if (!p) return;
        std::memcpy(p + o, &v, larg / 8);
        sujar(p + (o & ~0xFFFu), o & 0xFFF);
    }

    uint32_t ler(Cpu& c, uint32_t e, uint32_t larg) {
        e &= 0x0FFFFFFF;
        if (const uint8_t* p = c.t.mapa.ler[e >> 12]) { uint32_t v = 0; std::memcpy(&v, p + (e & 0xFFF), larg / 8); return v; }
        const uint32_t d = (e & 3) * 8, corte = larg == 32 ? 0xFFFFFFFF : (1u << larg) - 1;
        switch (e >> 24) {
            case 4: return (c.nove ? ler_io9(e & ~3u, corte << d) : ler_io7(e & ~3u, corte << d)) >> d & corte;
            case 5: if (c.nove) { uint32_t v = 0; std::memcpy(&v, paleta_ + (e & 0x7FF), larg / 8); return v; } break;
            case 7: if (c.nove) { uint32_t v = 0; std::memcpy(&v, oam_ + (e & 0x7FF), larg / 8); return v; } break;
            case 8: case 9: case 10: return corte;   // sem nada na entrada do Game Boy Advance
        }
        return 0;
    }
    void esc(Cpu& c, uint32_t e, uint32_t v, uint32_t larg) {
        e &= 0x0FFFFFFF;
        const uint32_t d = (e & 3) * 8, corte = larg == 32 ? 0xFFFFFFFF : (1u << larg) - 1;
        switch (e >> 24) {
            case 2: case 3: gravar(c, e, v, larg); return;
            case 4: (c.nove ? esc_io9(e & ~3u, (v & corte) << d, corte << d) : esc_io7(e & ~3u, (v & corte) << d, corte << d)); return;
            case 5: if (c.nove && larg != 8) cores_mudaram_ = true, std::memcpy(paleta_ + (e & 0x7FF), &v, larg / 8); return;
            case 7: if (c.nove && larg != 8) cores_mudaram_ = true, std::memcpy(oam_ + (e & 0x7FF), &v, larg / 8); return;
            case 6: {
                if (c.nove && larg == 8) return;
                if (m_.bancos_mudaram) refazer_bancos();
                const uint32_t r = e >> 21 & 7;
                const Visao vis = !c.nove ? VisArm7 : r == 0 ? VisABg : r == 1 ? VisBBg : r == 2 ? VisAObj : r == 3 ? VisBObj : VisLcdc;
                uint32_t a = e & (vis == VisLcdc ? 0xFFFFF : (uint32_t)kPaginasVisao[vis] * 0x4000 - 1);
                if (vis == VisLcdc && a >= kTamVram) return;
                vram_.esc(vis, a, v, larg);
                sujar(vram_.pag(vis, a >> 14) + (a & 0x3000), a & 0xFFF);
                return;
            }
            default: if (c.t.mapa.esc[e >> 12]) gravar(c, e, v, larg);
        }
    }

    // ------------------------------------------------------------ registradores comuns às duas CPUs
    uint32_t ler_timer(Cpu& c, int k) {
        const uint64_t t = agora(c);
        for (int j = 0; j <= k; j++) andar_timer(c, j, t);
        return c.e.timer[k].valor | (uint32_t)c.e.timer[k].ctl << 16;
    }
    uint32_t fifocnt(const Cpu& c) const {
        const Cpu& o = &c == &cpu_[0] ? cpu_[1] : cpu_[0];
        return (c.e.fifocnt & 0xC404) | (o.e.fila_n == 0) | (uint32_t)(o.e.fila_n == 16) << 1 | (uint32_t)(c.e.fila_n == 0) << 8 | (uint32_t)(c.e.fila_n == 16) << 9;
    }
    Cpu& outra(Cpu& c) { return &c == &cpu_[0] ? cpu_[1] : cpu_[0]; }
    bool comum_ler(Cpu& c, uint32_t o, uint32_t m, uint32_t& v) {
        if (o >= 0xB0 && o < 0xE0) {
            const Dma& d = c.e.dma[(o - 0xB0) / 12];
            v = (o - 0xB0) % 12 == 0 ? d.org : (o - 0xB0) % 12 == 4 ? d.dst : d.cnt;
            return true;
        }
        if (o >= 0x100 && o < 0x110) return v = ler_timer(c, (int)(o - 0x100) / 4), true;
        switch (o) {
            case 0x004:
                v = (c.e.dispstat & 0xFFB8) | (m_.linha >= 192 && m_.linha < 262) | m_.hblank << 1 | (uint32_t)(m_.linha == (c.e.dispstat >> 8 | (c.e.dispstat & 0x80) << 1)) << 2 | (uint32_t)m_.linha << 16;
                return true;
            case 0x130: v = (m_.teclas & 0x3FF) | c.e.keycnt << 16; return true;
            case 0x180: v = outra(c).e.sync >> 8 | (c.e.sync & 0x4F00); return true;
            case 0x184: v = fifocnt(c); return true;
            case 0x1A0: v = tem_cartao(c) ? m_.auxspicnt | (uint32_t)m_.auxspi << 16 : 0; return true;
            case 0x1A4: v = tem_cartao(c) ? m_.romctrl | (uint32_t)(m_.cart_resta && m_.t_cartao == kNunca) << 23 : 0; return true;
            case 0x204: v = c.nove ? m_.exmem : (m_.exmem & 0xFF80u) | m_.exmem7; return true;
            case 0x208: v = c.e.ime; return true;
            case 0x210: v = c.e.ie; return true;
            case 0x214: if (c.nove && geo_.irq()) pedir(c, IrqGeometria); v = c.e.iflag; return true;
            case 0x100000: {
                Cpu& s = outra(c);
                if (!c.e.fila_n) { if (c.e.fifocnt & 0x8000) c.e.fifocnt |= 0x4000; v = c.e.ultimo; return true; }
                v = c.e.fila[c.e.fila_i];
                if (!(c.e.fifocnt & 0x8000)) return true;
                c.e.ultimo = v, c.e.fila_i = (c.e.fila_i + 1) & 15;
                if (!--c.e.fila_n && (s.e.fifocnt & 4)) pedir(s, IrqEnviou);
                return true;
            }
            case 0x100010: v = tem_cartao(c) ? ler_cartao() : 0; return true;
        }
        (void)m;
        return false;
    }
    void ver_irq(Cpu& c) { if (irq_pedida(c)) parar(c); }
    bool comum_esc(Cpu& c, uint32_t o, uint32_t v, uint32_t m) {
        if (o >= 0xB0 && o < 0xE0) return esc_dma(c, o - 0xB0, v, m), true;
        if (o >= 0x100 && o < 0x110) {
            const int k = (int)(o - 0x100) / 4;
            if (m & 0xFFFF) esc_timer(c, k, false, v & 0xFFFF, m & 0xFFFF);
            if (m >> 16) esc_timer(c, k, true, v >> 16, m >> 16);
            return true;
        }
        const auto poe = [&](uint32_t& r, uint32_t vale) { r = (r & ~(m & vale)) | (v & m & vale); };
        Cpu& s = outra(c);
        switch (o) {
            case 0x004: poe(c.e.dispstat, 0xFFB8); return true;
            case 0x130: if (m >> 16) c.e.keycnt = (c.e.keycnt & ~(m >> 16)) | (v >> 16 & m >> 16), ver_teclas(c); return true;
            case 0x180:
                poe(c.e.sync, 0x4F00);
                if ((v & m & 0x2000) && (s.e.sync & 0x4000)) pedir(s, IrqSync);
                parar(c);
                return true;
            case 0x184: {
                const uint32_t antes = c.e.fifocnt;
                if (v & m & 8) { s.e.fila_n = s.e.fila_i = 0, s.e.ultimo = 0; if (c.e.fifocnt & 4) pedir(c, IrqEnviou); }
                if (v & m & 0x4000) c.e.fifocnt &= ~0x4000u;
                poe(c.e.fifocnt, 0x8404);
                if (!(antes & 4) && (c.e.fifocnt & 4) && !s.e.fila_n) pedir(c, IrqEnviou);
                if (!(antes & 0x400) && (c.e.fifocnt & 0x400) && c.e.fila_n) pedir(c, IrqChegou);
                ver_irq(c);
                return true;
            }
            case 0x188:
                if (!(c.e.fifocnt & 0x8000)) return true;
                if (s.e.fila_n == 16) { c.e.fifocnt |= 0x4000; return true; }
                s.e.fila[(s.e.fila_i + s.e.fila_n) & 15] = v;
                if (!s.e.fila_n++ && (s.e.fifocnt & 0x400)) pedir(s, IrqChegou);
                parar(c);
                return true;
            case 0x1A0:
                if (!tem_cartao(c)) return true;
                if (m & 0xFFFF) {
                    const uint16_t antes = m_.auxspicnt;
                    m_.auxspicnt = (uint16_t)((antes & ~m) | (v & m & 0xE043));
                    if ((antes & 0x40) && !(m_.auxspicnt & 0x8000)) save_.soltar();
                }
                if (m >> 16 && (m_.auxspicnt & 0xA000) == 0xA000) m_.auxspi = save_.trocar((uint8_t)(v >> 16), m_.auxspicnt & 0x40);
                return true;
            case 0x1A4: if (tem_cartao(c)) esc_romctrl(c, v, m); return true;
            case 0x1A8: case 0x1AC:
                if (tem_cartao(c)) for (uint32_t k = 0; k < 4; k++) if (m >> (8 * k) & 0xFF) m_.cart_cmd[o - 0x1A8 + k] = (uint8_t)(v >> (8 * k));
                return true;
            case 0x1B0: case 0x1B4: case 0x1B8: return true;
            case 0x208: poe(c.e.ime, 1), ver_irq(c); return true;
            case 0x210: poe(c.e.ie, c.nove ? 0x003F3F7F : 0x01DF3FFF), ver_irq(c); return true;
            case 0x214: c.e.iflag &= ~(v & m); if (c.nove && geo_.irq()) pedir(c, IrqGeometria); return true;
        }
        return false;
    }
    void ver_teclas(Cpu& c) {
        const uint32_t k = c.e.keycnt, ap = ~m_.teclas & 0x3FFu, alvo = k & 0x3FF;
        const bool sim = (k & 0x4000) && ((k & 0x8000) ? (ap & alvo) == alvo : (ap & alvo) != 0);
        if (sim && !c.e.irq_teclas) pedir(c, IrqTeclas);
        c.e.irq_teclas = sim;
    }

    // ------------------------------------------------------------ cartucho
    bool tem_cartao(const Cpu& c) const { return !(m_.exmem & 0x800) == c.nove; }
    void esc_romctrl(Cpu& c, uint32_t v, uint32_t m) {
        const uint32_t antes = m_.romctrl;
        m_.romctrl = (antes & ~(m & 0xDF7F7FFF)) | (v & m & 0xDF7F7FFF) | (v & m & 0x20000000);
        if (!(v & m & 0x80000000) || (antes & 0x80000000)) { m_.romctrl = (m_.romctrl & 0x7FFFFFFF) | (antes & 0x80000000); return; }
        const uint32_t t = v >> 24 & 7, n = t == 0 ? 0 : t == 7 ? 4 : 0x100u << t, clk = v >> 27 & 1 ? 8 : 5;
        m_.cart_resta = n;
        const uint8_t* q = m_.cart_cmd;
        m_.cart_end = (uint32_t)q[1] << 24 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 8 | q[4];
        m_.t_cartao = agora(c) + (8 + (v & 0x1FFF) + (n > 0x200 ? (v >> 16 & 0x3F) * (n / 0x200) : v >> 16 & 0x3F) + n) * clk;
        if (op_.ot.disco) m_.t_cartao = std::min(m_.t_cartao, agora(c) + 64);   // D-479: o cartão sem espera
        m_.romctrl |= 0x80000000;
        parar(c);
    }
    Cpu& dono_cartao() { return m_.exmem & 0x800 ? cpu_[1] : cpu_[0]; }
    void cartao_pronto() {
        Cpu& c = dono_cartao();
        if (!m_.cart_resta) acabou_cartao();
        else disparar(c, 5);
    }
    void acabou_cartao() {
        m_.romctrl &= 0x7FFFFFFF;
        if (m_.auxspicnt & 0x4000) pedir(dono_cartao(), IrqCartao);
    }
    uint32_t ler_cartao() {
        if (!m_.cart_resta || m_.t_cartao != kNunca) return 0;
        uint32_t v = 0xFFFFFFFF;
        switch (m_.cart_cmd[0]) {
            case 0xB7: case 0x00: {
                uint32_t a = m_.cart_end & masc_rom_;
                if (m_.cart_cmd[0] == 0xB7 && a < 0x8000) a = 0x8000 + (a & 0x1FF);
                if (a + 4 <= tam_rom_) std::memcpy(&v, &rom_[a], 4);
                m_.cart_end = (m_.cart_end & ~0xFFFu) | ((m_.cart_end + 4) & 0xFFF);
                break;
            }
            case 0xB8: case 0x90: v = chip_id_; break;
        }
        if (!(m_.cart_resta -= 4)) acabou_cartao();
        return v;
    }

    // ------------------------------------------------------------ registradores do ARM9
    void dividir() {
        const uint32_t modo = m_.divcnt & 3;
        int64_t n = modo == 0 ? (int32_t)m_.div_num : (int64_t)m_.div_num, d = modo == 2 ? (int64_t)m_.div_den : (int32_t)m_.div_den, q, r;
        if (!d) {
            q = n < 0 ? 1 : -1, r = n;
            if (modo == 0) q = (int64_t)((uint64_t)q ^ 0xFFFFFFFF00000000ull);
        } else if (d == -1 && n == (modo == 0 ? (int64_t)INT32_MIN : INT64_MIN)) {
            q = modo == 0 ? (int64_t)0x80000000 : n, r = 0;
        } else {
            q = n / d, r = n % d;
        }
        m_.div_res = (uint64_t)q, m_.div_resto = (uint64_t)r;
        m_.divcnt = (m_.divcnt & ~0x4000u) | (uint32_t)(m_.div_den == 0) << 14;
    }
    void raiz() {
        uint64_t x = m_.sqrtcnt & 1 ? m_.sqrt_param : (uint32_t)m_.sqrt_param, r = 0;
        for (uint64_t b = 1ull << 62; b; b >>= 2) { const uint64_t t = r + b; r >>= 1; if (x >= t) x -= t, r += b; }
        m_.sqrt_res = (uint32_t)r;
    }
    uint32_t ler_io9(uint32_t e, uint32_t m) {
        const uint32_t o = e & 0xFFFFFF;
        uint32_t v = 0;
        Cpu& c = cpu_[0];
        if (comum_ler(c, o, m, v)) return v;
        if (o < 0x70 || (o >= 0x1000 && o < 0x1070)) {
            if (o == 0x60) return geo_.ler(0x60);
            if (o == 0x64) return m_.dispcap;
            const Motor2d& t = motor_[o >> 12];
            const uint32_t k = o & 0xFFF;
            return t.ler(k) | t.ler(k + 2) << 16;
        }
        if (o >= 0x320 && o < 0x6A4) {
            if (o == 0x600) return geo_.ler(o);
            return geo_.ler(o);
        }
        switch (o) {
            case 0xE0: case 0xE4: case 0xE8: case 0xEC: return c.e.enche[(o - 0xE0) / 4];
            case 0x240: return vram_.cnt(0) | vram_.cnt(1) << 8 | vram_.cnt(2) << 16 | (uint32_t)vram_.cnt(3) << 24;
            case 0x244: return vram_.cnt(4) | vram_.cnt(5) << 8 | vram_.cnt(6) << 16 | (uint32_t)m_.wramcnt << 24;
            case 0x248: return vram_.cnt(7) | vram_.cnt(8) << 8;
            case 0x280: return m_.divcnt;
            case 0x290: return (uint32_t)m_.div_num;
            case 0x294: return (uint32_t)(m_.div_num >> 32);
            case 0x298: return (uint32_t)m_.div_den;
            case 0x29C: return (uint32_t)(m_.div_den >> 32);
            case 0x2A0: return (uint32_t)m_.div_res;
            case 0x2A4: return (uint32_t)(m_.div_res >> 32);
            case 0x2A8: return (uint32_t)m_.div_resto;
            case 0x2AC: return (uint32_t)(m_.div_resto >> 32);
            case 0x2B0: return m_.sqrtcnt;
            case 0x2B4: return m_.sqrt_res;
            case 0x2B8: return (uint32_t)m_.sqrt_param;
            case 0x2BC: return (uint32_t)(m_.sqrt_param >> 32);
            case 0x300: return c.e.postflg;
            case 0x304: return m_.powcnt1;
        }
        return 0;
    }
    void esc_io9(uint32_t e, uint32_t v, uint32_t m) {
        const uint32_t o = e & 0xFFFFFF;
        Cpu& c = cpu_[0];
        if (comum_esc(c, o, v, m)) return;
        const auto poe = [&](uint32_t& r, uint32_t vale) { r = (r & ~(m & vale)) | (v & m & vale); };
        const auto poe64 = [&](uint64_t& r, bool alto) { const int s = alto ? 32 : 0; r = (r & ~((uint64_t)m << s)) | (uint64_t)(v & m) << s; };
        if (o < 0x70 || (o >= 0x1000 && o < 0x1070)) {
            if (o == 0x60) return geo_.registrador(0x60, v, m);
            if (o == 0x64) return poe(m_.dispcap, 0xEF3F1F1F);
            if (o == 0x68) { mmem_linha_[m_.mmem_n * 2 & 255] = (uint16_t)v, mmem_linha_[(m_.mmem_n * 2 + 1) & 255] = (uint16_t)(v >> 16); m_.mmem_n = (m_.mmem_n + 1) & 127; return; }
            Motor2d& t = motor_[o >> 12];
            const uint32_t k = o & 0xFFF;
            if (m & 0xFFFF) t.esc(k, (uint16_t)v, (uint16_t)m);
            if (m >> 16) t.esc(k + 2, (uint16_t)(v >> 16), (uint16_t)(m >> 16));
            return;
        }
        if (o >= 0x400 && o < 0x440) { geo_.fila(v); return depois_da_fila(); }
        if (o >= 0x440 && o < 0x600) { geo_.porta(o, v); return depois_da_fila(); }
        if (o == 0x600) return geo_.esc_situacao(v, m);
        if ((o >= 0x330 && o < 0x3C0) || o == 0x610) return geo_.registrador(o, v, m);
        switch (o) {
            case 0xE0: case 0xE4: case 0xE8: case 0xEC: return poe(c.e.enche[(o - 0xE0) / 4], 0xFFFFFFFF);
            case 0x204: { uint32_t x = m_.exmem; poe(x, 0x8FFF); m_.exmem = (uint16_t)(x | 0x6000); return; }
            case 0x240: case 0x244: case 0x248:
                for (uint32_t k = 0; k < 4; k++) {
                    if (!(m >> (8 * k) & 0xFF)) continue;
                    const uint32_t n = o - 0x240 + k;
                    const uint8_t b = (uint8_t)(v >> (8 * k));
                    if (n == 7) { m_.wramcnt = b & 3, mapa_wram(); continue; }
                    if (n > 9) continue;
                    if (vram_.controle((int)(n > 7 ? n - 1 : n), b)) m_.bancos_mudaram = 1;
                }
                if (m_.bancos_mudaram) parar(c);
                return;
            case 0x280: poe(m_.divcnt, 3); return dividir();
            case 0x290: poe64(m_.div_num, false); return dividir();
            case 0x294: poe64(m_.div_num, true); return dividir();
            case 0x298: poe64(m_.div_den, false); return dividir();
            case 0x29C: poe64(m_.div_den, true); return dividir();
            case 0x2B0: poe(m_.sqrtcnt, 1); return raiz();
            case 0x2B8: poe64(m_.sqrt_param, false); return raiz();
            case 0x2BC: poe64(m_.sqrt_param, true); return raiz();
            case 0x300: if (m & 0xFF) c.e.postflg = (uint8_t)((c.e.postflg & 1) | (v & 3)); return;
            case 0x304: { uint32_t x = m_.powcnt1; poe(x, 0x820F); m_.powcnt1 = (uint16_t)x; return; }
        }
    }
    void depois_da_fila() { if (geo_.cheia()) parar(cpu_[0]); }

    // ------------------------------------------------------------ registradores do ARM7
    uint32_t ler_wifi(uint32_t o) {
        o &= 0x7FFE;
        if (o >= 0x4000 && o < 0x6000) { uint16_t v; std::memcpy(&v, wifi_ + (o & 0x1FFE), 2); return v; }
        o &= 0xFFF;
        const uint16_t v = wifi_reg_[o / 2];
        switch (o) {   // o suficiente para o jogo achar o chip e desistir da rede
            case 0x000: return 0x1440;
            case 0x03C: return wifi_reg_[0x36 / 2] & 1 ? 0x200 : 0;
            case 0x044: return m_.wifi_aleatorio = (uint16_t)((m_.wifi_aleatorio * 5 + 1) & 0x7FF);
            case 0x15C: return wifi_bb_[wifi_reg_[0x158 / 2] & 0xFF];
            case 0x15E: case 0x180: return 0;
        }
        return v;
    }
    void esc_wifi(uint32_t o, uint16_t v) {
        o &= 0x7FFE;
        if (o >= 0x4000 && o < 0x6000) { std::memcpy(wifi_ + (o & 0x1FFE), &v, 2); return; }
        o &= 0xFFF;
        wifi_reg_[o / 2] = v;
        if (o == 0x158 && (v & 0xF000) == 0x5000) wifi_bb_[v & 0xFF] = (uint8_t)wifi_reg_[0x15A / 2];
        if (o == 0x010) wifi_reg_[o / 2] = 0;
    }
    uint32_t ler_io7(uint32_t e, uint32_t m) {
        const uint32_t o = e & 0xFFFFFF;
        uint32_t v = 0;
        Cpu& c = cpu_[1];
        if (o >= 0x800000 && o < 0x900000) return m_.powcnt2 & 2 ? ler_wifi(o) | ler_wifi(o + 2) << 16 : 0;
        if (comum_ler(c, o, m, v)) return v;
        if (o >= 0x400 && o < 0x520) { som7_.andar(std::max(som7_.e.t, agora(c)), som_); return som7_.ler(o - 0x400); }
        switch (o) {
            case 0x134: return m_.rcnt | (uint32_t)((m_.teclas >> 10 & 3) | (spi_.e.toca ? 0 : 0x40) | 0x3C) << 16;
            case 0x138: return relogio_.ler();
            case 0x1C0: return m_.spicnt | (uint32_t)m_.spidata << 16;
            case 0x240: return vram_.estado7() | (uint32_t)m_.wramcnt << 8;
            case 0x300: return c.e.postflg;
            case 0x304: return m_.powcnt2;
            case 0x308: return m_.biosprot;
        }
        return 0;
    }
    void esc_io7(uint32_t e, uint32_t v, uint32_t m) {
        const uint32_t o = e & 0xFFFFFF;
        Cpu& c = cpu_[1];
        if (o >= 0x800000 && o < 0x900000) {
            if (!(m_.powcnt2 & 2)) return;
            if (m & 0xFFFF) esc_wifi(o, (uint16_t)v);
            if (m >> 16) esc_wifi(o + 2, (uint16_t)(v >> 16));
            return;
        }
        if (comum_esc(c, o, v, m)) return;
        if (o >= 0x400 && o < 0x520) { som7_.andar(std::max(som7_.e.t, agora(c)), som_); return som7_.esc(o - 0x400, v, m); }
        switch (o) {
            case 0x134: if (m & 0xFFFF) m_.rcnt = (uint16_t)((m_.rcnt & ~m) | (v & m)); return;
            case 0x138: if (m & 0xFFFF) relogio_.esc((uint16_t)v, (uint16_t)m); return;
            case 0x1C0:
                if (m & 0xFFFF) m_.spicnt = (uint16_t)((m_.spicnt & ~m) | (v & m & 0xCF03));
                if ((m >> 16 & 0xFF) && (m_.spicnt & 0x8000)) {
                    m_.spidata = spi_.trocar(m_.spicnt >> 8 & 3, (uint8_t)(v >> 16), m_.spicnt & 0x800);
                    if (m_.spicnt & 0x4000) pedir(c, IrqSpi), ver_irq(c);
                }
                return;
            case 0x204: if (m & 0xFFFF) m_.exmem7 = (uint16_t)(v & 0x7F); return;
            case 0x300:
                if (m & 0xFF) c.e.postflg |= v & 1;
                if (m & 0xFF00) { const uint32_t h = v >> 14 & 3; if (h == 2 || h == 3) c.e.parado = 1, parar(c); }
                return;
            case 0x304: if (m & 0xFFFF) m_.powcnt2 = (uint16_t)(v & 3); return;
            case 0x308: if (!m_.biosprot) m_.biosprot = v & m & 0xFFFE; return;
        }
    }

    Cpu cpu_[2];
    arm::Tradutor trad9_{arm::Variante::V5TE}, trad7_{arm::Variante::V4T};
    arm::Interpretador ref_[2] = {arm::Interpretador{arm::Variante::V5TE}, arm::Interpretador{arm::Variante::V4T}};
    arm::Ganchos ganchos_;
    Vram vram_;
    Motor2d motor_[2] = {Motor2d{true, vram_}, Motor2d{false, vram_}};
    // D-404: o que é da segunda thread de vídeo
    Vram vram_v_;
    alignas(8) uint8_t cores_v_[4096] = {};   // a paleta e os objetos
    Motor2d motor_v_[2] = {Motor2d{true, vram_v_}, Motor2d{false, vram_v_}};
    std::vector<Carga> cargas_;
    uint32_t carga_n_ = 0, senha_carga_ = 0;
    bool copia_boa_ = false, cores_mudaram_ = false;
    Linha linhas_[192];
    uint32_t senha_linhas_ = 0, senha_quadro3d_ = 0;
    bool video_thread_ = g3d::FilaVideo::de_fabrica;
    Geometria geo_;
    Quadro3d quadro3d_;
    Trechos trechos_;
    std::unique_ptr<Desenhista3d> des_;
    Som som7_;
    Spi spi_;
    Relogio relogio_;
    Save save_;
    Maquina m_{};
    alignas(4096) uint8_t ram_[kRam] = {}, wram_[0x8000] = {}, wram7_[0x10000] = {}, itcm_[kItcm] = {}, dtcm_[kDtcm] = {}, zeros_[0x4000] = {}, bios9_m_[0x8000] = {}, bios7_m_[0x4000] = {};
    alignas(8) uint8_t paleta_[0x800] = {}, oam_[0x800] = {}, wifi_[0x2000] = {};
    uint16_t wifi_reg_[0x800] = {}, mmem_linha_[256] = {};
    uint8_t wifi_bb_[256] = {};
    uint32_t tela_[512 * 192] = {};
    std::vector<uint32_t> imagem3d_;
    const uint32_t* linha3d_ = nullptr;
    std::vector<uint8_t> rom_, bios7_;
    uint32_t tam_rom_ = 0, masc_rom_ = 0, chip_id_ = 0, tcm_ini_ = 0, tcm_fim_ = 0, versao3d_ = 0, idioma_ = 1;
    std::atomic<bool> pela_placa_{false};
    bool pula_ = false;
    uint32_t resto_cpu_ = 0;
    bool aberto_ = false, bios_do_dono_ = false, lado_ = false, quer_placa_ = true, falta3d_ = false, novo3d_ = false;
    std::string pasta_bios_, texto_bios_, opcao_bios_ = "auto", opcao_save_ = "auto";
    mutable g3d::FilaVideo fila_;   // por último: a thread para antes de o resto sumir
};

}  // namespace

std::unique_ptr<Core> criar_nucleo_nds(const std::string& pasta_bios) { return std::make_unique<NucleoNds>(pasta_bios); }

}  // namespace rhemu
