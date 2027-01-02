// RH-Emu — estado salvo do PS2 (D-119): o console inteiro, com o kernel do EE e o sistema do IOP, que são em HLE. Só entre
// dois quadros: ali nenhum tratador está no meio, a fila da thread da VU1 e do GS está vazia e tudo o que resta são dados.
// O que é ponteiro ou função fica de fora e é refeito ao carregar: a thread de agora vai pelo número, os arquivos abertos
// pelo nome, as bibliotecas do IOP pelo nome e na ordem em que os módulos as ligaram.
#include "ps2.hpp"

namespace rhemu::ps2 {
namespace {
void da_cpu(Arq& a, CpuTraduzida& c) { a.vs(c.ctx.regs, c.ctx.pc, c.ctx.ciclos, c.ctx.fp_modo); }
}  // namespace

void Arquivos::estado(Arq& a) {
    uint32_t n = (uint32_t)abertos_.size();
    a.vs(prox_, n);
    if (!a.lendo) {
        for (auto& [fd, f] : abertos_) {
            int k = fd;
            bool grava = !f.caminho.empty();
            a.vs(k, f.nome, f.pos, f.sujo, grava);
            if (grava) a.v(f.d);
        }
        return;
    }
    abertos_.clear();
    for (uint32_t k = 0; k < n && a.ok; k++) {
        int fd = 0;
        std::string nome;
        uint32_t pos = 0;
        bool sujo = false, grava = false;
        Aberto f;
        a.vs(fd, nome, pos, sujo, grava);
        if (!a.ok) return;
        const bool ha = !montar(nome, grava ? 0x203 : 1, f);
        if (grava) a.v(f.d), f.tam = (uint32_t)f.d.size();
        f.pos = std::min(pos, f.tam), f.sujo = sujo;
        if (ha) abertos_[fd] = std::move(f);   // um arquivo que sumiu do cartão responde como fechado
    }
}

void Spu2::estado(Arq& a) {
    uint32_t forma = sizeof(Voz);
    a.v(forma);
    if (forma != sizeof(Voz)) { a.ok = false; return; }
    a.memoria(reinterpret_cast<uint8_t*>(ram_), sizeof ram_);
    for (Nucleo& n : n_) {
        a.vs(n.v, n.geral, n.reg, n.ruido, n.conta_ruido, n.tsa, n.irq, n.rev_pos, n.rev_n, n.desce, n.sobe, n.fila);
        uint64_t p = n.pos;
        a.v(p), n.pos = (size_t)p;
        if (a.lendo && n.pos > n.fila.size()) a.ok = false;
    }
    a.vs(t_, relogio_, usado_);
    if (a.lendo) som_.clear();
}

void Iop::Th::arq(Arq& a) {
    a.vs(id, attr, option, entrada, pilha, tam_pilha, gp, prio_ini, prio, estado, esp, esp_id, acordadas, acorda, ordem, bits, modo, ptr);
    a.vs(regs, pc, molduras, pedido, modulo, com_pedido, apagar, irq);
}
void Iop::estado(Arq& a) {
    a.memoria(ram_, kIopRam), a.v(rapida_);
    da_cpu(a, c_);
    a.vs(t_, base_, pc_chamada_, chamada_, ids_, ordem_, frente_, sem_troca_, irq_on_, ret_visto_, sem_ret_);
    // As threads moram em ponteiros; a de agora vai pelo número (0 = nenhuma).
    uint32_t n = (uint32_t)ths_.size();
    int agora_id = atual_ ? atual_->id : 0;
    a.vs(n, agora_id);
    if (!a.lendo) for (auto& [k, t] : ths_) t->arq(a);
    else {
        ths_.clear(), atual_ = nullptr;
        for (uint32_t k = 0; k < n && a.ok; k++) {
            auto t = std::make_unique<Th>();
            t->arq(a);
            const int id = t->id;
            ths_[id] = std::move(t);
        }
        if (agora_id && !(atual_ = th((uint32_t)agora_id))) a.ok = false;
        em_irq_ = 0;
    }
    a.vs(semas_, evs_, caixas_, vpls_, fpls_, mem_, alarmes_, rel_, trat_, vbl_, irq_pend_, irq_masc_);
    a.vs(reg_istat_, reg_imask_, reg_dma_, reg_dpcr_, reg_dicr_, reg_outro_, dma_volta_, exportadas_, mods_, filas_rpc_, cmds_, strtok_, diario_);
    a.vs(ee_comandos, sreg), sio2.estado(a);
    // Cada importação de um módulo guarda na RAM a posição da biblioteca nesta lista.
    std::vector<std::string> nomes;
    for (const Lib& l : libs_) nomes.push_back(l.nome);
    a.v(nomes);
    if (a.lendo && a.ok) {
        std::vector<Lib> novas;
        for (const std::string& s : nomes) {
            novas.push_back({s, {}});
            for (const Lib& l : libs_) if (l.nome == s) novas.back().f = l.f;
        }
        for (const Lib& l : libs_) if (std::find(nomes.begin(), nomes.end(), l.nome) == nomes.end()) novas.push_back(l);
        libs_ = std::move(novas);
    }
    if (a.lendo && c_.exec) c_.exec->esquecer_tudo();
}

void Ps2::Vif::arq(Arq& a) {
    a.vs(n, stat, err, mark, cycle, mode, num, mask, code, itops, base, ofst, tops, itop, top, row, col, cmd, faltam, pos, dados, fifo, parado, parar_depois);
}
void Ps2::estado(Arq& a) {
    juntar();
    // Um RH-Emu com outra forma por dentro não lê este estado.
    uint32_t forma = 2;
    for (const size_t t : {sizeof(Th), sizeof(Canal), sizeof(Relogio), sizeof(Trat), sizeof(Alarme), sizeof(Sema), sizeof ee.ctx.regs, sizeof(VerticeGs)}) forma = forma * 31 + (uint32_t)t;
    const uint32_t esta = forma;
    a.v(forma);
    if (forma != esta) a.ok = false;
    if (!a.ok) return;
    a.memoria(ram_, kRam), a.v(spr_), a.v(micro_), a.v(dados_);
    da_cpu(a, ee), da_cpu(a, vu0), da_cpu(a, vu1);
    a.vs(vu_fim_, gasto_vu_, est_dma_, est_vu_, t_, base_, proximo_vbl_, fim_vbl_, campo_, acabou_, sys_, sys_ret_, sys_cod_, vu_pedidos_, fifo_ee_);
    a.vs(iop_volta_, iop_desde_, args_iop_, args_ee_, nome_elf_, saida_, sif_espera_, vif_volta_);
    int agora_id = atual_ ? atual_->id : 0;
    a.vs(ths_, agora_id, ids_, sids_, hids_, aids_, ordem_, frente_, sem_troca_, se_suspendeu_, semas_);
    for (auto& t : trat_intc_) a.v(t);
    for (auto& t : trat_dma_) a.v(t);
    a.vs(alarmes_, sys_jogo_, i_stat_, i_mask_, d_ctrl_, d_stat_, d_pcr_, d_sqwc_, d_rbsr_, d_rbor_, d_stadr_, d_enable_, can_, rel_, vif_[0], vif_[1]);
    a.vs(sif_reg_, sif_soft_, comandos_, ipu_le_, gif_ctrl_, gif_mode_, m3p_, fifo_, fim_heap_, osd_, vsync_flag_, outros_, diario_);
    a.vs(area_pad_, quadro_pad_, estado_pad_, pad_, controle2, mc_pasta_, mc_lista_, mc_visto_, iop_versao_, fio_volta_, sif_quando_, sif_num_);
    a.vs(adiados_, cd_livre_, st_livre_, cd_pos_, cd_erro_, cd_volta_, st_pos_, st_tam_, st_anda_);
    ipu_.estado(a), gs.estado(a), iop.estado(a), spu.estado(a), arq.estado(a);
    if (a.lendo) voltas_.clear();
    if (a.lendo ? a.p != a.fim : !voltas_.empty()) a.v(voltas_);   // D-678: no fim e só se houver; os estados de antes não têm
    if (!a.lendo) return;
    atual_ = agora_id ? th((uint32_t)agora_id) : nullptr;
    if (agora_id && !atual_) a.ok = false;
    if (!acabou_) fim_ = Fim::Anda, motivo_.clear();
    em_irq_ = 0, quadro_novo_ = false, ocioso_ = false, esp_vezes_ = 0, olho_certo_ = false;
    ref_vu_[0].esquecer(), ref_vu_[1].esquecer();
    micro_mudou_[0] = micro_mudou_[1] = true;
    if (!r32(0x2F0)) memoria_do_kernel();   // um estado de antes da D-626
    armadilha_da_volta();                   // um de antes da D-678
    proteger_isca(r32(0x78000) == 0x14C);   // a página reservada da saída de segurança (D-632)
    if (ee.exec) ee.exec->esquecer_tudo(), vu0.exec->esquecer_tudo(), vu1.exec->esquecer_tudo();
}
}  // namespace rhemu::ps2
