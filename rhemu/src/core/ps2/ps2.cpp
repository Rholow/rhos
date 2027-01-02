// RH-Emu — PS2 (S6): o console. Memória do EE, registradores, relógio geral, programa e arquivos.
#include "ps2.hpp"

#include <algorithm>
#include <filesystem>

#include "rhemu/util.hpp"

namespace rhemu::ps2 {
namespace {
constexpr uint64_t kQuadro60 = 4920120, kQuadro50 = kEeHz / 50;   // ciclos do EE por campo
constexpr uint32_t kFatia = 8192;
constexpr uint32_t kIopCmd = 0x9000;                              // onde o IOP recebe os comandos do EE
}  // namespace

Ps2::Ps2() {
    jit::Mapa& m = ee.mapa;
    m.preparar(31, 12);
    m.chip = this;
    m.chip_ler = [](void* o, uint32_t e) -> uint32_t { return eu(o)->ler_reg(e, 8); };
    m.chip_esc = [](void* o, uint32_t e, uint32_t v) { eu(o)->esc_reg(e, v & 0xFF, 8); };
    m.chip_ler_larg = [](void* o, uint32_t e, uint32_t l) -> uint32_t { return eu(o)->ler_reg(e, l); };
    m.chip_esc_larg = [](void* o, uint32_t e, uint32_t v, uint32_t l) { eu(o)->esc_reg(e, v, l); };
    // A RAM aparece três vezes: com cache, sem cache e "sem cache acelerada". 0x1E000000 são os bits fora dela.
    m.ligar(0, kRam, ram_, true, true);
    m.ligar(0x20000000, kRam, ram_, true, true);
    m.ligar(0x30000000, kRam, ram_, true, true);
    m.ligar(0x40000000, kRam, ram_, true, true);   // não existe, mas o teste rápido de bits (contíguos, por causa do ARM64) não a distingue
    m.ram = ram_, m.fora_da_ram = 0x1E000000, m.mascara_ram = kRam - 1;
    m.espera = true;   // laços que só leem a RAM (D-444); os que leem chip continuam com o ocioso_, que já existia
    for (uint32_t a = 0x70000000; a < 0x70010000; a += 0x4000) m.ligar(a, 0x4000, spr_, true, true);
    // Memórias das VUs: os dados direto; o microcódigo se lê direto e se escreve pelo chip (o tradutor precisa saber).
    for (uint32_t a = 0; a < 0x4000; a += 0x1000) m.ligar(0x11000000 + a, 0x1000, micro_[0], true, false), m.ligar(0x11004000 + a, 0x1000, dados_[0], true, true);
    m.ligar(0x11008000, 0x4000, micro_[1], true, false), m.ligar(0x1100C000, 0x4000, dados_[1], true, true);
    ganchos_.dono = this;
    ganchos_.syscall = [](void* o, uint32_t c) { eu(o)->sys_ = true, eu(o)->sys_cod_ = c, eu(o)->parar(); };
    ganchos_.parada = [](void* o, uint32_t i, uint32_t pc) {
        char t[80];
        std::snprintf(t, sizeof t, "EE: parou em %08x (instrução %08x)", pc, i);
        eu(o)->falta(t), eu(o)->acabar(Fim::Parou, t);
    };
    ganchos_.status = [](void* o) { eu(o)->parar(); };
    ganchos_.vu0 = [](void* o, uint32_t i, uint32_t v) {
        Ps2& p = *eu(o);
        if (p.vu_pedidos_.empty()) p.vu_pedidos_.push_back({i, v});   // no modo de comparação o gancho vem duas vezes
        p.parar();
    };
    ee.ctx.usuario = &ganchos_;

    vu::preparar_mapa(vu0.mapa, micro_[0], dados_[0], 0x1000, this, [](void*, uint32_t, uint32_t, uint32_t) {});
    vu::preparar_mapa(vu1.mapa, micro_[1], dados_[1], 0x4000, this, [](void* o, uint32_t e, uint32_t v, uint32_t) { if (e == vu::kChip) eu(o)->kick(v); });
    ganchos_vu_[0].dono = ganchos_vu_[1].dono = this;
    ganchos_vu_[0].fim = [](void* o) { eu(o)->vu_fim_[0] = true, eu(o)->vu0.exec->sair(); };
    ganchos_vu_[1].fim = [](void* o) { eu(o)->vu_fim_[1] = true, eu(o)->vu1.exec->sair(); };
    vu0.ctx.usuario = &ganchos_vu_[0], vu1.ctx.usuario = &ganchos_vu_[1];
    vif_[1].n = 1;

    gs.interrupcao = [this] {
        if (std::this_thread::get_id() == id_fio_) gs_irq_ = true;   // entregue em juntar()
        else intc(0), parar();
    };
    gs.linha = [this] { return (uint32_t)(agora() / 18743); };
    ipu_.interrupcao = [this] { intc(8), parar(); };
    ipu_.mais = [this] {   // a entrada secou no meio de um comando: o canal 4 manda mais na hora
        if (can_[4].pendente && (d_ctrl_ & 1) && !(d_enable_ & 0x10000)) rodar_canal(4);
    };
    Iop::Elos& e = iop.elo;
    e.ee_ram = ram_;
    e.ee_escrita = [this](uint32_t a, uint32_t n) { mudou(a, n); };
    e.comando = [this](const uint32_t* k) { Pacote c; std::memcpy(c.k.data(), k, 112), comandos_.push_back(std::move(c)); };
    e.reinicio = [this](const std::string& a) { iop_volta_ = agora() + 2000000, args_iop_ = a; };
    e.texto = [this](const std::string& s) { if (texto) texto(s); };
    e.abrir = [this](const std::string& n, int m2) { return arq.abrir(n, m2); };
    e.fechar = [this](int f) { return arq.fechar(f); };
    e.ler = [this](int f, uint8_t* b, uint32_t n) { return arq.ler(f, b, n); };
    e.escrever = [this](int f, const uint8_t* b, uint32_t n) { return arq.escrever(f, b, n); };
    e.andar = [this](int f, int d, int de) { return arq.andar(f, d, de); };
    iop.sio2.controle = [this](int k) {
        Sio2::Lido l;
        l.ligado = k == 0 || controle2, l.d[0] = (uint8_t)botoes[k], l.d[1] = (uint8_t)(botoes[k] >> 8);
        std::memcpy(l.d + 2, eixos[k], 4);
        static const uint8_t ordem[12] = {5, 7, 4, 6, 12, 13, 14, 15, 10, 11, 8, 9};
        for (int q = 0; q < 12; q++) l.d[6 + q] = botoes[k] >> ordem[q] & 1 ? 0 : 0xFF;
        return l;
    };
    arq.texto = e.texto;
    spu.ligar(iop);
    servidores();
}
Ps2::~Ps2() { parar_fio(); }

void Ps2::configurar(const OpcoesCpu& op) {
    parar_fio();
    trad_vu_[0].prender = trad_vu_[1].prender = ajuste.prender_vu;
    ee.criar(op, trad_, interpretador ? *interpretador : ref_, 48u << 20);
    vu0.criar(op, trad_vu_[0], ref_vu_[0], 4u << 20);
    vu1.criar(op, trad_vu_[1], ref_vu_[1], 16u << 20);
    iop.configurar(op);
    if (ajuste.vu_thread && !op.comparar) ligar_fio();
}
void Ps2::abrir_caches(const OpcoesCpu& op, const std::string& pasta) {
    trad_vu_[0].prender = trad_vu_[1].prender = ajuste.prender_vu;
    ee.abrir_cache(op, pasta, trad_), vu0.abrir_cache(op, pasta, trad_vu_[0]), vu1.abrir_cache(op, pasta, trad_vu_[1]);
}
void Ps2::fechar() {
    parar_fio();
    ee.fechar(), vu0.fechar(), vu1.fechar();
}
void Ps2::reiniciar() {
    juntar();
    std::memset(ram_, 0, sizeof ram_), std::memset(spr_, 0, sizeof spr_), std::memset(micro_, 0, sizeof micro_), std::memset(dados_, 0, sizeof dados_);
    ee::reiniciar(ee.ctx, 0x100000);
    vu::reiniciar(vu0.ctx), vu::reiniciar(vu1.ctx);
    ref_vu_[0].esquecer(), ref_vu_[1].esquecer();
    micro_mudou_[0] = micro_mudou_[1] = true, vu_pedidos_.clear(), fifo_ee_.clear();
    for (Canal& c : can_) c = {};
    for (int k = 0; k < 2; k++) vif_[k] = {}, vif_[k].n = k;
    for (Relogio& r : rel_) r = {};
    rel_[3].modo = 0x100;   // o kernel usa este para os alarmes; as bibliotecas perguntam por este bit antes de remendá-lo
    ths_.clear(), semas_.clear(), alarmes_.clear(), sys_jogo_.clear(), comandos_.clear(), outros_.clear(), adiados_.clear(), mc_lista_.clear(), mc_pasta_.clear(), voltas_.clear();
    for (auto& t : trat_intc_) t.clear();
    for (auto& t : trat_dma_) t.clear();
    atual_ = nullptr, ids_ = sids_ = hids_ = aids_ = 1, ordem_ = frente_ = 1ull << 62, sem_troca_ = false, em_irq_ = 0;
    d_ctrl_ = 1, i_stat_ = i_mask_ = d_stat_ = d_pcr_ = d_sqwc_ = d_rbsr_ = d_rbor_ = d_stadr_ = 0, d_enable_ = 0x1201;
    std::memset(sif_reg_, 0, sizeof sif_reg_), std::memset(sif_soft_, 0, sizeof sif_soft_);
    gif_ctrl_ = gif_mode_ = m3p_ = 0, fim_heap_ = kRam, vsync_flag_[0] = vsync_flag_[1] = 0;
    osd_[0] = 0x4001 | 1u << 16, osd_[1] = 0;   // inglês, 4:3, sem cronômetro
    t_ = 0, base_ = ee.ctx.ciclos, proximo_vbl_ = kQuadro60, fim_vbl_ = ~0ull, campo_ = 0, iop_volta_ = 0;
    iop_desde_ = 0, vif_volta_ = 0, gasto_vu_ = 0, est_dma_ = est_vu_ = 0;
    quadro_novo_ = acabou_ = sys_ = false;
    area_pad_[0] = area_pad_[1] = 0, quadro_pad_ = estado_pad_ = 0, mc_visto_ = false;
    std::memset(motor, 0, sizeof motor), std::memset(iop.sio2.motor, 0, sizeof iop.sio2.motor);   // Prompt 4 (D-504)
    for (auto& l : alinhar_) l[0] = 0, l[1] = 1, std::memset(l + 2, 0xFF, 4);
    iop_versao_ = 1000, fio_volta_[0] = fio_volta_[1] = 0, sif_quando_ = 0, sif_num_ = 0;
    cd_livre_ = st_livre_ = 0, cd_pos_ = cd_erro_ = cd_volta_ = st_pos_ = st_tam_ = 0, st_anda_ = false, tampa_ = false, tampa_mudou_ = 0;
    diario_.clear();
    arq.fechar_todos();
    gs.reiniciar(), ipu_.reiniciar(), iop.reiniciar(), spu.reiniciar();
    sif_reg_[1] = kIopCmd, sif_reg_[3] = 0x70000;   // SUBADDR e SMFLAG: o IOP já está de pé
    // Armadilhas do kernel: fim de thread e fim de tratador. A da volta de uma função do jogo vem com a tabela.
    for (uint32_t k = 1; k < 4; k++) w32(0x1000 + 8 * k, 0x0C | k << 6);
    memoria_do_kernel(), trocas_ = entradas_ = copias_ = resets_ = 0, levadas_.clear();
    fim_ = Fim::Anda, motivo_.clear();
    contas_.clear(), alarmes_mudos_.clear(), lidas_.clear(), interrompidos_.clear(), maior_trat_ = 0;
    solto_ = cortou_ = avisou_solto_ = preso_novo_ = false;
    proteger_isca(false), isca_nova_ = false, isca_escritas_.clear(), isca_chamadas_.clear(), fila_sys_n_ = quadros_ = saidas_ = 0;
    if (ee.exec) ee.exec->esquecer_tudo(), vu0.exec->esquecer_tudo(), vu1.exec->esquecer_tudo();
}
void Ps2::reiniciar_iop(const std::string& args) {
    const uint64_t t = iop.agora();
    iop.reiniciar(), spu.reiniciar();
    iop_desde_ += t;
    adiados_.clear(), cd_volta_ = 0, area_pad_[0] = area_pad_[1] = estado_pad_ = 0;
    comandos_.clear();
    sif_reg_[3] |= 0x70000, sif_reg_[1] = kIopCmd;
    // "rom0:UDNL ...": o jogo trouxe módulos do sistema mais novos. Os de sistema são do HLE; nada a carregar.
    iop_versao_ = versao_da_imagem(args), fio_volta_[0] = fio_volta_[1] = 0;
    if (!args.empty()) falta("IOP reiniciado: " + args + " (versão " + std::to_string(iop_versao_) + ")");
}
// "rom0:UDNL cdrom0:\\MODULES\\IOPRP300.IMG;1": a versão do sistema que o jogo traz. Primeiro pelo que está escrito na imagem, depois pelo
// nome dela (como o Play!, BSD). Dela depende como a biblioteca do EE fala com o módulo de arquivos (rpc.cpp).
int Ps2::versao_da_imagem(const std::string& args) const {
    const size_t e = args.find(' ');
    if (e == std::string::npos) return 1000;
    std::string nome = args.substr(args.find_first_not_of(' ', e) == std::string::npos ? args.size() : args.find_first_not_of(' ', e));
    nome = nome.substr(0, nome.find(' '));
    if (nome.empty()) return 1000;
    std::vector<uint8_t> d;
    Arquivos& q = const_cast<Arquivos&>(arq);
    if (const int f = q.abrir(nome, 1); f >= 0) d.resize((size_t)std::max(0, q.tamanho(f))), q.ler(f, d.data(), (uint32_t)d.size()), q.fechar(f);
    d.resize(d.size() + 32);
    for (size_t k = 0; k + 32 <= d.size(); k++) {
        if (d[k] != 'P' && d[k] != 'i') continue;
        for (const char* m : {"PsIIfileio  ", "PsIIsysmem  ", "PsIIloadcore", "ioprp"})
            if (!std::memcmp(&d[k], m, std::strlen(m))) {
                int v = 0;
                for (size_t c = k + std::strlen(m); d[c] >= '0' && d[c] <= '9' && v < 10000; c++) v = 10 * v + d[c] - '0';
                if (v >= 1000 && v < 10000) return v;
            }
    }
    const std::string n = leitor::maiusculas(nome);
    for (const char* m : {"IOPRP", "DNAS"}) {
        const size_t k = n.rfind(m);
        if (k == std::string::npos) continue;
        int v = 0;
        for (size_t c = k + std::strlen(m); c < n.size() && std::isdigit((unsigned char)n[c]) && v < 10000; c++) v = 10 * v + n[c] - '0';
        if (v) return v < 100 ? v * 100 : v < 1000 ? v * 10 : v;
    }
    return 1000;
}
bool Ps2::diferenca() const {
    for (const CpuTraduzida* c : {&ee, &vu0, &vu1}) if (c->exec && c->exec->diferenca()) return true;
    return const_cast<Iop&>(iop).cpu().exec && const_cast<Iop&>(iop).cpu().exec->diferenca();
}
std::string Ps2::relatorio() const {
    std::string s;
    for (const CpuTraduzida* c : {&ee, &vu0, &vu1, static_cast<const CpuTraduzida*>(&const_cast<Iop&>(iop).cpu())}) if (c->exec) s += c->exec->relatorio();
    return s;
}
void Ps2::mudou(uint32_t a, uint32_t n) {
    if (!ee.exec) return;
    const bool spr = (a & 0x70000000) == 0x70000000;
    const uint8_t* b = spr ? spr_ : ram_;
    a &= spr ? 0x3FFF : kRam - 1;
    for (uint32_t o = a & ~0xFFFu; o < a + n; o += 0x1000) ee.exec->escrita_externa(b, std::max(o, a));
}

// ---------------------------------------------------------------- registradores
uint32_t Ps2::ler_reg(uint32_t e, uint32_t l) {
    const uint32_t v = valor_reg(e, l);
    if (em_irq_ && lidas_.size() < 64) {   // as primeiras diferentes: uma espera é uma linha só
        if (!lidas_.empty() && lidas_.back().pc == ee.ctx.pc && lidas_.back().e == e && lidas_.back().v == v) lidas_.back().vezes++;
        else lidas_.push_back({ee.ctx.pc, e, v});
    }
    const uint64_t t = agora();
    if (e == esp_end_ && v == esp_valor_ && t - esp_t_ < 64) {
        // O resto da fatia seria só isto: pula até o próximo acontecimento (rodar()).
        if (++esp_vezes_ >= 24) esp_vezes_ = 0, ocioso_ = true, parar();
    } else {
        esp_end_ = e, esp_valor_ = v, esp_vezes_ = 0;
    }
    esp_t_ = t;
    return v;
}
uint32_t Ps2::valor_reg(uint32_t e, uint32_t l) {
    const uint32_t s = 8 * (e & 3), bits = l == 8 ? 0xFF : l == 16 ? 0xFFFF : ~0u, a = e & ~3u;
    uint32_t v = 0;
    e &= 0x1FFFFFFF;
    if ((e >= 0x12000000 && e < 0x12002000) || (e >= 0x10003000 && e < 0x10004000) || (e >= 0x11008000 && e < 0x11010000)) juntar();
    if (e >= 0x12000000 && e < 0x12002000) v = gs.ler_priv(a & 0x1FFF);
    else if (e >= 0x11008000 && e < 0x11010000) std::memcpy(&v, (e & 0x4000 ? dados_[1] : micro_[1]) + (a & 0x3FFC), 4);   // só com a thread
    else if (e >= 0x10000000 && e < 0x10002000) {
        const int k = (int)(e >> 11 & 3);
        switch (e >> 4 & 0x7F) {
            case 0: v = contagem(k); break;
            case 1: v = rel_[k].modo | (do_kernel(k) ? 0x80 : 0); break;
            case 2: v = rel_[k].comp; break;
            case 3: v = rel_[k].hold; break;
            default: break;
        }
        if (a & 12) v = 0;
    } else if (e >= 0x10003000 && e < 0x100030B0) {
        switch (a & 0xFF) {
            case 0x20: v = (gif_mode_ & 1) | m3p_ << 1 | (gif_mode_ & 4) | (can_[2].ativo ? 0x0C00 | (gs.no_meio(3) ? 0x40 : 0) : 0); break;
            default: v = 0;
        }
    } else if (e >= 0x10003800 && e < 0x10004000) {
        const Vif& f = vif_[e >> 10 & 1];
        const uint32_t r = a >> 4 & 0x3F;
        if (a & 12) v = 0;
        else switch (r) {
            case 0x0: v = f.stat | (f.parado ? 2 : f.faltam ? 1 : 0) | (f.fifo.size() / 4 > 2 ? std::min<uint32_t>(16, (uint32_t)f.fifo.size() / 4 - 2) : 0) << 24; break;
            case 0x2: v = f.err; break;
            case 0x3: v = f.mark; break;
            case 0x4: v = f.cycle; break;
            case 0x5: v = f.mode; break;
            case 0x6: v = f.num; break;
            case 0x7: v = f.mask; break;
            case 0x8: v = f.code; break;
            case 0x9: v = f.itops; break;
            case 0xA: v = f.base; break;
            case 0xB: v = f.ofst; break;
            case 0xC: v = f.tops; break;
            case 0xD: v = f.itop; break;
            case 0xE: v = f.top; break;
            default: if (r >= 0x10 && r < 0x14) v = f.row[r - 0x10]; else if (r >= 0x14 && r < 0x18) v = f.col[r - 0x14];
        }
    } else if (e >= 0x10008000 && e < 0x1000E000) {
        static const uint32_t base[10] = {0x8000, 0x9000, 0xA000, 0xB000, 0xB400, 0xC000, 0xC400, 0xC800, 0xD000, 0xD400};
        for (int k = 9; k >= 0; k--) if ((a & 0xFFFF) >= base[k]) { v = a & 12 ? 0 : ler_canal(k, (a & 0xFFFF) - base[k]); break; }
    } else if (e >= 0x1FC00000) {   // a ROM: a BIOS do dono, se houver; sem ela, zero (D-634)
        if (arq.bios.size() == 4u << 20) std::memcpy(&v, arq.bios.data() + (a & 0x3FFFFC), 4);
    } else if (e >= 0x10010000) {
        if (const auto i = outros_.find(a & 0x1FFFFFFF); i != outros_.end()) v = i->second;
    } else {
        switch (a & 0xFFFF) {
            case 0xE000: v = d_ctrl_; break;
            case 0xE010: v = d_stat_; break;
            case 0xE020: v = d_pcr_; break;
            case 0xE030: v = d_sqwc_; break;
            case 0xE040: v = d_rbsr_; break;
            case 0xE050: v = d_rbor_; break;
            case 0xE060: v = d_stadr_; break;
            case 0xE0F0: v = ((d_stat_ | ~d_pcr_) & 0x3FF) == 0x3FF; break;   // CPCOND0, para o BC0T do interpretador
            case 0xF000: v = i_stat_; break;
            case 0xF010: v = i_mask_; break;
            case 0xF200: v = sif_reg_[0]; break;
            case 0xF210: v = sif_reg_[1]; break;
            case 0xF220: v = sif_reg_[2]; break;
            case 0xF230: v = sif_reg_[3]; break;
            case 0xF240: v = 0xF0000102; break;
            case 0xF430: v = 0; break;
            case 0xF440: v = 0; break;
            case 0xF520: v = d_enable_; break;
            case 0x2000: case 0x2004: case 0x2010: case 0x2020: case 0x2030: case 0x2034: v = ipu_.ler(a & 0x3F); break;
            case 0x7000: case 0x7004: case 0x7008: case 0x700C:
                if (!(a & 12) && !ipu_.entregar(reinterpret_cast<uint8_t*>(ipu_le_), 1)) std::memset(ipu_le_, 0, 16);
                v = ipu_le_[a >> 2 & 3];
                break;
            default: { const auto i = outros_.find(a & 0x1FFFFFFF); v = i == outros_.end() ? 0 : i->second; }
        }
    }
    return v >> s & bits;
}
void Ps2::esc_reg(uint32_t e, uint32_t v, uint32_t l) {
    esp_vezes_ = 0;
    if (isca_ && (e & 0x0FFFF000) == 0x78000 && e >> 28 != 1) return isca_escrita(e, v, l);
    const uint32_t s = 8 * (e & 3), m = (l == 8 ? 0xFFu : l == 16 ? 0xFFFFu : ~0u) << s, a = e & 0x1FFFFFFC;
    if ((a >= 0x12000000 && a < 0x12002000) || (a >= 0x10003000 && a < 0x10004000) || (a >= 0x11008000 && a < 0x11010000)) juntar();
    if (a >= 0x1100C000 && a < 0x11010000) { std::memcpy(dados_[1] + (a & 0x3FFC) + (e & 3), &v, l / 8); return; }   // só com a thread
    if (a >= 0x11000000 && a < 0x11010000) {
        const int n = a >= 0x11008000;
        escrever_micro(n, a + (e & 3), &v, l / 8);
        return;
    }
    v = v << s & m;
    if (a >= 0x12000000 && a < 0x12002000) {
        const bool troca = gs.troca_a_tela(a & 0x1FFF, v);
        if (troca) juntar();   // o que falta pintar ainda é da tela de antes
        gs.esc_priv(a & 0x1FFF, v);
        if (troca) gs.trocou_a_tela();
        return;
    }
    const auto por = [&](uint32_t& r) { r = (r & ~m) | v; };
    if (a >= 0x10004000 && a < 0x10007000) {   // FIFOs: 128 bits de cada vez
        fifo_[a >> 2 & 3] = v;
        if ((a & 12) == 12) {
            fifo_ee_.push_back({(int)(a >> 12 & 0xF) - 4, {fifo_[0], fifo_[1], fifo_[2], fifo_[3]}});
            parar();
        }
        return;
    }
    if (a >= 0x10000000 && a < 0x10002000) {
        const int k = (int)(a >> 11 & 3);
        Relogio& r = rel_[k];
        if (a & 12) return;
        const uint32_t c = contagem(k);
        switch (a >> 4 & 0x7F) {
            case 0: r.base = v & 0xFFFF, r.desde = agora(), r.passou = r.base >= r.comp; break;
            case 1:
                r.modo = (r.modo & 0xC00 & ~v) | (v & 0x3FF);
                r.base = c, r.desde = agora(), r.passou = r.base >= r.comp;
                break;
            case 2: r.base = c, r.desde = agora(), r.comp = v & 0xFFFF, r.passou = r.base >= r.comp; break;
            case 3: r.hold = v & 0xFFFF; break;
            default: break;
        }
        parar();
        return;
    }
    if (a >= 0x10003000 && a < 0x100030B0) {
        if ((a & 0xFF) == 0) { gif_ctrl_ = v; if (v & 1) for (int k = 1; k < 4; k++) gs.soltar(k); }
        else if ((a & 0xFF) == 0x10) gif_mode_ = v & 5, parar();
        return;
    }
    if (a >= 0x10003800 && a < 0x10004000) {
        Vif& f = vif_[a >> 10 & 1];
        const uint32_t r = a >> 4 & 0x3F;
        if (a & 12) return;
        if (r == 0) { if (f.n) f.stat = (f.stat & ~0x800000u) | (v & 0x800000); }
        else if (r == 1) {
            if (v & 1) {   // RST
                const int n = f.n;
                const uint32_t row[4] = {f.row[0], f.row[1], f.row[2], f.row[3]}, col[4] = {f.col[0], f.col[1], f.col[2], f.col[3]}, mask = f.mask, cyc = f.cycle, mo = f.mode;
                f = {};
                f.n = n, f.mask = mask, f.cycle = cyc, f.mode = mo;
                std::memcpy(f.row, row, 16), std::memcpy(f.col, col, 16);
            }
            if (v & 6) f.parado = true, f.stat |= (v & 4) ? 0x100 : 0x200;
            if (v & 8) f.parado = false, f.stat &= ~0x3F00u, vif_volta_ |= 1u << f.n, parar();
        } else if (r == 2) f.err = v & 7;
        else if (r == 3) f.mark = v & 0xFFFF, f.stat &= ~0x40u;
        return;
    }
    if (a >= 0x10008000 && a < 0x1000E000) {
        static const uint32_t base[10] = {0x8000, 0x9000, 0xA000, 0xB000, 0xB400, 0xC000, 0xC400, 0xC800, 0xD000, 0xD400};
        if (a & 12) return;
        for (int k = 9; k >= 0; k--) if ((a & 0xFFFF) >= base[k]) {
            const uint32_t r = (a & 0xFFFF) - base[k];
            if (m != ~0u) v |= ler_canal(k, r) & ~m;
            esc_canal(k, r, v);
            break;
        }
        return;
    }
    if (a >= 0x10010000) {   // não é registrador do EE (D-634)
        if (a < 0x1FC00000) por(outros_[a]);
        return;
    }
    switch (a & 0xFFFF) {
        case 0xE000: por(d_ctrl_), parar(); return;
        case 0xE010: d_stat_ = (d_stat_ & ~(v & 0xE3FF)) ^ (v & 0x63FF0000), parar(); return;   // CIS: 1 apaga; CIM: 1 inverte
        case 0xE020: por(d_pcr_); return;
        case 0xE030: por(d_sqwc_); return;
        case 0xE040: por(d_rbsr_); return;
        case 0xE050: por(d_rbor_); return;
        case 0xE060: por(d_stadr_), parar(); return;
        case 0xF000: i_stat_ &= ~v; return;
        case 0xF010: i_mask_ ^= v & 0x7FFF, parar(); return;
        case 0xF200: por(sif_reg_[0]); return;
        case 0xF220: sif_reg_[2] |= v; return;
        case 0xF230: sif_reg_[3] &= ~v; return;
        case 0xF590: por(d_enable_), parar(); return;
        case 0xF180: if (texto) texto(std::string(1, (char)v)); return;
        case 0x2000:
            ipu_.comando(v);
            // Ler bits não mexe na memória: acaba aqui mesmo. O resto espera o fim do bloco, como todo DMA.
            if (ipu_.ocupada() && ipu_.so_registrador()) ipu_.rodar();
            if (ipu_.ocupada()) parar();
            return;
        case 0x2010: ipu_.controle(v), parar(); return;
        case 0x7010: case 0x7014: case 0x7018: case 0x701C:
            fifo_[a >> 2 & 3] = v;
            if ((a & 12) == 12) ipu_.receber(reinterpret_cast<const uint8_t*>(fifo_), 1), parar();
            return;
        default: por(outros_[a]);
    }
}

// ---------------------------------------------------------------- relógio geral
void Ps2::correr(uint64_t n) {
    if (ee.exec->diferenca()) { ee.ctx.ciclos += (uint32_t)n; return; }
    ee.exec->rodar(ee.ctx.ciclos + (uint32_t)std::max<uint64_t>(1, n * ajuste.ciclos_ee / 100));
    if (sys_) syscall();
    while (!vu_pedidos_.empty()) {
        const ChamadaVu c = vu_pedidos_.front();
        vu_pedidos_.clear();
        vu0_macro(c.inst, c.valor);
    }
}
void Ps2::vblank(bool inicio) {
    if (inicio) {
        juntar();
        campo_ ^= 1;
        gs.vsync(campo_);
        intc(2);
        for (int k = 0; k < 2; k++) if (vsync_flag_[k]) w32(vsync_flag_[k], k ? gs.ler_priv(0x1000) : 1), vsync_flag_[k] = 0;
        quadro_novo_ = true, quadros_++;
        atualizar_controles();
    } else {
        intc(3);
    }
    iop.vblank(inicio);
}
uint64_t Ps2::proximo(uint64_t ate) const {
    uint64_t t = std::min({ate, proximo_vbl_, fim_vbl_});
    if (iop_volta_) t = std::min(t, iop_volta_);
    for (int k = 0; k < 4; k++) t = std::min(t, proximo_relogio(k));
    if (!em_irq_) for (const Alarme& a : alarmes_) t = std::min(t, a.t);   // dentro de um tratador eles esperam
    for (const Adiado& a : adiados_) t = std::min(t, a.t);
    for (const Canal& c : can_) if (c.ativo && !c.pendente && c.fim) t = std::min(t, c.fim);
    return t;
}
void Ps2::vencer() {
    const uint64_t t = agora();
    if (proximo_vbl_ <= t) {
        const uint64_t q = gs.modo() == 3 ? kQuadro50 : kQuadro60;
        fim_vbl_ = proximo_vbl_ + q / 12, proximo_vbl_ += q;
        vblank(true);
    }
    if (fim_vbl_ <= t) fim_vbl_ = ~0ull, vblank(false);
    if (iop_volta_ && iop_volta_ <= t) iop_volta_ = 0, reiniciar_iop(args_iop_);
    vencer_disco();
    for (int k = 0; k < 4; k++) for (int n = 0; n < 64 && proximo_relogio(k) <= t; n++) vencer_relogio(k);
    for (int k = 0; k < 10; k++) {
        Canal& c = can_[k];
        if (!c.ativo || c.pendente || !c.fim || c.fim > t) continue;
        if (k == 1 || k == 2) juntar();
        if (k == 1 && c.pela_fila) {
            // Agora se sabe quanto a VU1 levou: se foi mais do que a conta, o canal ainda está ocupado.
            c.pela_fila = false;
            est_dma_ = c.gasto, est_vu_ = (uint32_t)std::min<uint64_t>(gasto_vu_, 4000000), gasto_vu_ = 0;
            c.fim = std::max(c.fim, c.desde + est_dma_ + est_vu_);
            if (c.fim > t) continue;
        }
        fim_canal(k);
    }
    for (size_t k = 0; k < alarmes_.size() && !em_irq_;) {
        if (alarmes_[k].t > t) { k++; continue; }
        const Alarme a = alarmes_[k];
        alarmes_.erase(alarmes_.begin() + (long)k);
        if (alarmes_mudos_.count(a.f)) continue;
        chamar(2, (uint32_t)a.id, a.f, (uint32_t)a.id, a.tempo, a.arg, a.gp);
        if (cortou_) break;   // o programa anda antes do próximo
        k = 0;
    }
}
void Ps2::acontecer() {
    if (vif_volta_) juntar();
    for (int k = 0; k < 2; k++) if (vif_volta_ >> k & 1) vif_volta_ &= ~(1u << k), continuar_vif(k);
    ligar_dma();
    vencer();
    entregar_comandos();
}
void Ps2::fatia(uint64_t ate) {
    const uint64_t t = agora(), prox = std::min(proximo(ate), t + kFatia);
    if (atual_ || em_irq_) {
        const int quem = atual_ ? atual_->id : 0;
        ocioso_ = false;
        correr(prox > t ? prox - t : 1);
        if (const uint64_t d = agora(); ocioso_ && d < prox) ee.ctx.ciclos += (uint32_t)((prox - d) * ajuste.ciclos_ee / 100);
        if (!voltas_.empty()) vigiar_volta(quem, agora() - t);
    }
    else ee.ctx.ciclos += (uint32_t)std::max<uint64_t>(1, (prox > t ? prox - t : 1) * ajuste.ciclos_ee / 100);
    t_ = agora(), base_ = ee.ctx.ciclos;
    const uint64_t alvo = t_ / 8;
    if (alvo > iop_desde_ + iop.agora()) iop.rodar(alvo - iop_desde_);
}
void Ps2::rodar(uint64_t ate) {
    if (acabou_) return;
    do {
        acontecer();
        atender_irq();
        escolher();
        fatia(ate);
    } while (agora() < ate && !acabou_);
}
void Ps2::quadro() {
    quadro_novo_ = false;
    while (!quadro_novo_ && !acabou_ && !diferenca()) rodar(std::min(proximo_vbl_ + 1, agora() + 200000));
    spu.ate(iop.agora());
}

// ---------------------------------------------------------------- programa
bool Ps2::carregar_elf(const std::vector<uint8_t>& d, const std::string& nome, const std::vector<std::string>& args, std::string& erro) {
    const auto w = [&](size_t o) { uint32_t v = 0; if (o + 4 <= d.size()) std::memcpy(&v, &d[o], 4); return v; };
    if (d.size() < 52 || w(0) != 0x464C457F || (w(16) >> 16) != 8) { erro = "não é um programa de PS2"; return false; }
    const uint32_t ph = w(28), n = w(44) & 0xFFFF, tam = w(40) >> 16;
    uint32_t gp = 0;
    for (uint32_t k = 0; k < n; k++) {
        const uint32_t o = ph + k * tam, tipo = w(o), de = w(o + 4), para = w(o + 8), arqv = w(o + 16), mem = w(o + 20);
        if (tipo == 0x70000000) gp = w(de + 20);
        if (tipo != 1 || !mem) continue;
        if ((para & 0x1FFFFFFF) + (uint64_t)mem > kRam || de + (uint64_t)arqv > d.size()) { erro = "programa não cabe na memória"; return false; }
        uint8_t* m = p(para & (kRam - 1));
        std::memset(m, 0, mem), std::memcpy(m, d.data() + de, arqv);
        mudou(para, mem);
    }
    nome_elf_ = nome;
    std::vector<std::string> a{nome};
    a.insert(a.end(), args.begin(), args.end());
    comecar_programa(w(24), gp, a);
    return true;
}
bool Ps2::executar(const std::string& nome, const std::vector<std::string>& args) {
    const int f = arq.abrir(nome, 1);
    std::string erro = "não achei";
    if (f >= 0) {
        std::vector<uint8_t> d((size_t)std::max(0, arq.tamanho(f)));
        arq.ler(f, d.data(), (uint32_t)d.size());
        arq.fechar(f);
        if (carregar_elf(d, nome, args, erro)) return true;
    }
    falta("EE: programa " + nome + ": " + erro);
    return false;
}

// ---------------------------------------------------------------- arquivos
bool Arquivos::do_rom0(const std::string& nome, std::vector<uint8_t>& d) const {
    // ROMDIR: começa na entrada "RESET"; cada uma tem nome de 10, tamanho da informação extra e tamanho.
    static const char r[] = "RESET";
    const auto i = std::search(bios.begin(), bios.end(), r, r + 6);
    if (i == bios.end()) return false;
    uint32_t pos = 0;
    for (size_t o = (size_t)(i - bios.begin()); o + 16 <= bios.size() && bios[o]; o += 16) {
        uint32_t t;
        std::memcpy(&t, &bios[o + 12], 4);
        if (leitor::maiusculas(std::string(reinterpret_cast<const char*>(&bios[o]), strnlen(reinterpret_cast<const char*>(&bios[o]), 10))) == nome) {
            if (pos + (uint64_t)t > bios.size()) return false;
            d.assign(bios.begin() + pos, bios.begin() + pos + t);
            return true;
        }
        pos += (t + 15) & ~15u;
    }
    return false;
}
int Arquivos::abrir(const std::string& nome, int modo) {
    Aberto a;
    if (const int r = montar(nome, modo, a)) return r;
    abertos_[prox_] = std::move(a);
    return prox_++;
}
int Arquivos::montar(const std::string& nome, int modo, Aberto& a) const {   // 0 = pronto; 1 = o terminal; negativo = erro
    const size_t dois = nome.find(':');
    std::string disp = dois == std::string::npos ? "host" : nome.substr(0, dois), resto = dois == std::string::npos ? nome : nome.substr(dois + 1);
    while (!disp.empty() && std::isdigit((unsigned char)disp.back())) disp.pop_back();
    a.nome = nome;
    if (disp == "tty") return 1;
    if (disp == "cdrom" || disp == "cdfs") {
        leitor::Disco::Arquivo f;
        if (!disco || !disco->achar(resto, f) || f.pasta) return -2;
        a.do_disco = true, a.lba = f.lba, a.tam = f.tamanho;
    } else if (disp == "rom") {
        if (!do_rom0(leitor::maiusculas(resto), a.d)) return -2;
        a.tam = (uint32_t)a.d.size();
    } else {
        const std::string& raiz = disp == "mc" ? pasta_mc : pasta_host;
        while (!resto.empty() && (resto[0] == '/' || resto[0] == '\\')) resto.erase(0, 1);
        std::replace(resto.begin(), resto.end(), '\\', '/');
        if (raiz.empty() || resto.find("..") != std::string::npos) return -2;
        a.caminho = raiz + "/" + resto;
        std::string erro;
        const bool ha = std::filesystem::is_regular_file(a.caminho);
        if (!ha && !(modo & 0x200)) return -2;
        if (ha && !(modo & 0x400) && !ler_arquivo(a.caminho, a.d, erro)) return -5;
        if (!ha || (modo & 0x400)) a.sujo = true;
        a.tam = (uint32_t)a.d.size();
        if (modo & 0x100) a.pos = a.tam;
    }
    return 0;
}
int Arquivos::fechar(int fd) {
    const auto i = abertos_.find(fd);
    if (i == abertos_.end()) return fd >= 0 && fd < 3 ? 0 : -9;
    int r = 0;
    if (i->second.sujo) {
        std::error_code e;
        std::filesystem::create_directories(std::filesystem::path(i->second.caminho).parent_path(), e);
        std::string erro;
        if (!gravar_atomico(i->second.caminho, i->second.d, erro)) r = -5;
    }
    abertos_.erase(i);
    return r;
}
int Arquivos::ler(int fd, uint8_t* q, uint32_t n) {
    const auto i = abertos_.find(fd);
    if (i == abertos_.end()) return -9;
    Aberto& a = i->second;
    n = std::min(n, a.tam - std::min(a.pos, a.tam));
    if (!a.do_disco) {
        if (n) std::memcpy(q, a.d.data() + a.pos, n);
    } else {
        uint8_t s[2048];
        for (uint32_t f = 0; f < n;) {
            const uint32_t o = (a.pos + f) & 2047, m = std::min(2048 - o, n - f);
            if (!disco->ler_setor(a.lba + ((a.pos + f) >> 11), s)) return -5;
            std::memcpy(q + f, s + o, m), f += m;
        }
    }
    a.pos += n;
    return (int)n;
}
int Arquivos::escrever(int fd, const uint8_t* q, uint32_t n) {
    if (fd == 1 || fd == 2) {
        if (texto) texto(std::string(reinterpret_cast<const char*>(q), n));
        return (int)n;
    }
    const auto i = abertos_.find(fd);
    if (i == abertos_.end() || i->second.do_disco || i->second.caminho.empty()) return -9;
    Aberto& a = i->second;
    if (a.pos + (uint64_t)n > (64u << 20)) return -28;
    if (a.d.size() < a.pos + n) a.d.resize(a.pos + n);
    if (n) std::memcpy(a.d.data() + a.pos, q, n);
    a.pos += n, a.tam = (uint32_t)a.d.size(), a.sujo = true;
    return (int)n;
}
int Arquivos::andar(int fd, int d, int de) {
    const auto i = abertos_.find(fd);
    if (i == abertos_.end()) return -9;
    Aberto& a = i->second;
    const int64_t p = (de == 0 ? 0 : de == 1 ? a.pos : a.tam) + (int64_t)d;
    if (p < 0) return -22;
    a.pos = (uint32_t)p;
    return (int)a.pos;
}
int Arquivos::tamanho(int fd) { const auto i = abertos_.find(fd); return i == abertos_.end() ? -9 : (int)i->second.tam; }
}  // namespace rhemu::ps2
