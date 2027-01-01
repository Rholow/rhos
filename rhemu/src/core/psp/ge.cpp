// RH-Emu — PSP: GE, listas de comandos e sceGe_user (S5). As regras de estado vêm dos resultados do PSP real no pspautotests.
#include "ge.hpp"

#include <algorithm>

namespace rhemu::psp {

namespace {
constexpr uint32_t kMascId = 0x35000000, kSdkVelho = 0x02000010;
bool sdk_novo(const Psp& p) { return p.versao_sdk > kSdkVelho; }
}  // namespace

Ge::Ge(Psp& q) : p(q) { reiniciar(); }

// ------------------------------------------------------------------ o desenho pendente (D-403)
void Ge::prender_vram() {
    if (!d.adia()) return;
    if (!p.vram_presa) {
        p.vram_presa = true, idade = 0, faixa_nova = true, pintando.clear();
        static constexpr jit::Executor::Paginas kPaginas[1] = {{0x04000000 >> 12, 0x800000 >> 12}};
        if (p.c.exec) p.c.exec->trancar(kPaginas, [](void* q) {
            Ge& g = *static_cast<Ge*>(q);
            if (g.ot && g.ot->leituras && !g.p.c.exec->tranca_escrita()) g.p.c.exec->soltar_leitura();   // D-480
            else g.vram_pronta();
        }, this);
    }
    if (!faixa_nova) return;
    faixa_nova = false;
    const auto por = [&](uint32_t ini, uint32_t passo, uint32_t linhas) {   // `passo` em bytes
        const uint32_t n = std::min(linhas, (uint32_t)std::max(e.tes_y1 + 1, 0)) * passo, fim = std::min(ini + n, kVram);
        for (Faixa& f : pintando)
            if (f.ini == ini) { f.fim = std::max(f.fim, fim); return; }
        if (pintando.size() >= 16) pintando.assign(1, {0, kVram});
        else pintando.push_back({ini, fim});
    };
    por((uint32_t)(alvo.cor - p.vram.data()), alvo.passo * (alvo.formato == g3d::F8888 ? 4 : 2), alvo.linhas);
    if (alvo.z) por((uint32_t)(reinterpret_cast<uint8_t*>(alvo.z) - p.vram.data()), alvo.passo_z * 2, alvo.linhas_z);
}
void Ge::vram_pronta() {
    if (!p.vram_presa) return;
    p.vram_presa = false;
    d.terminar();
    if (p.c.exec) p.c.exec->destrancar();
    pintando.clear(), faixa_nova = true;
}
bool Ge::pinta_em(uint32_t o, uint32_t n) const {
    if (!p.vram_presa) return false;
    for (const Faixa& f : pintando) if (o < f.fim && f.ini < o + n) return true;
    return false;
}
const uint8_t* Ge::ler_mem(uint32_t en, uint32_t n) {
    const uint8_t* q = p.ptr_cru(en, n);
    if (p.vram_presa && q >= p.vram.data() && q < p.vram.data() + kVram && pinta_em((uint32_t)(q - p.vram.data()), n)) vram_pronta();
    return q;
}
// O desenho de um quadro não passa do fim do quadro seguinte.
void Ge::fim_do_quadro() {
    quadros++;
    if (p.vram_presa && ++idade >= 2) vram_pronta();
}

// ------------------------------------------------------------------ o tempo do GE
void Ge::fechar_trecho(uint64_t fixo) {
    if (!d.fila.ligada()) {
        t_ge = std::max(t_ge, p.t) + fixo + (d.tercos() - tercos_antes);
        tercos_antes = d.tercos();
        return;
    }
    if (n_trechos == kTrechos) acertar_tempo();
    trechos[n_trechos] = {p.t, fixo, 0};
    d.marcar_tercos(&trechos[n_trechos++].tercos);
}
void Ge::acertar_tempo() {
    d.fila.esperar();
    for (uint32_t k = 0; k < n_trechos; k++) {
        const Trecho& x = trechos[k];
        t_ge = std::max(t_ge, x.t) + x.fixo + (x.tercos - tercos_antes);
        tercos_antes = x.tercos;
    }
    n_trechos = 0;
}

void Ge::reiniciar() {
    vram_pronta(), acertar_tempo();
    tercos_antes = d.tercos();
    for (auto& x : l) x = {};
    for (auto& x : cbs) x = {};
    fila.clear();
    prox_id = 0, traducao = 0x400, t_ge = 0, espera_evento = 0;
    for (uint32_t i = 0; i < 256; i++) cmd[i] = i << 24;
    for (auto [r, n] : {std::pair{osso, 96}, {mundo, 12}, {camera, 12}, {proj, 16}, {mtex, 12}}) std::fill(r, r + n, 0.f);
    for (int k = 0; k < 8; k++) osso[12 * k] = osso[12 * k + 4] = osso[12 * k + 8] = 1;
    mundo[0] = mundo[4] = mundo[8] = camera[0] = camera[4] = camera[8] = mtex[0] = mtex[4] = mtex[8] = 1;
    proj[0] = proj[5] = proj[10] = proj[15] = 1;
    cmd[0xD5] |= 479 | 271 << 10, cmd[0x16] |= 1023 | 1023 << 10, cmd[0xD7] |= 0xFFFF;
    n_osso = n_mundo = n_camera = n_proj = n_mtex = 0;
    vaddr = iaddr = 0, fora_da_tela = 0, prim_ant = 0;
    std::memset(clut, 0, sizeof clut);
    clut_resumo = 0;
    cache.clear();
    epoca++, sujo = true, custo = 0;
}
void Ge::arq(Arq& a) {
    vram_pronta(), acertar_tempo();
    a.vs(l, cbs, fila, prox_id, traducao, t_ge, espera_evento, cmd, osso, mundo, camera, proj, mtex, n_osso, n_mundo, n_camera, n_proj, n_mtex);
    a.vs(vaddr, iaddr, fora_da_tela, prim_ant, clut, clut_resumo);
    if (a.lendo && ot) ot->pulo.esquecer();
    if (a.lendo) epoca++, sujo = true, d.memoria_mudou(), d.fila.esperar(), cache.clear();
}

// ------------------------------------------------------------------ contexto na memória do jogo (512 palavras)
void Ge::contexto(uint32_t e0, bool salvar) {
    uint32_t w[512] = {};
    uint8_t* m = p.ptr(e0, sizeof w);
    if (!m) return;
    if (!salvar) std::memcpy(w, m, sizeof w);
    uint32_t k = 5;
    const auto v = [&](auto& x) {
        static_assert(sizeof x == 4);
        if (salvar) std::memcpy(&w[k], &x, 4);
        else std::memcpy(&x, &w[k], 4);
        k++;
    };
    // Os comandos ficam onde a biblioteca da Sony os deixa (a partir da palavra 17).
    v(vaddr), v(iaddr);
    k = 17;
    for (uint32_t i = 0x10; i < 0x100; i++) v(cmd[i]);
    for (auto& x : osso) v(x);
    for (auto& x : mundo) v(x);
    for (auto& x : camera) v(x);
    for (auto& x : proj) v(x);
    for (auto& x : mtex) v(x);
    if (salvar) std::memcpy(m, w, sizeof w);
    else sujo = true;
}

// ------------------------------------------------------------------ execução
void Ge::comecar(Lista& q) {
    q.estado = LstRodando;
    q.quebrada = q.presa = 0;
    if (q.comecou) return;
    q.comecou = 1;
    q.base = 0;
    if (q.contexto) contexto(q.contexto, true);
    epoca++;
    sujo = true;
}

void Ge::rodar() {
    while (!fila.empty() && !espera_evento) {
        Lista& q = l[fila[0]];
        if (q.estado == LstFila) comecar(q);
        if (q.estado != LstRodando || q.no_tratador || q.presa) return;
        custo = 0;
        uint32_t n = 0;
        bool segue = true;
        while (segue) {
            if (parou_em(q)) break;
            const uint8_t* b = ler_mem(q.pc, 4);
            if (!b || ++n > 20000000) {
                q.pc = q.stall;  // lista estragada: fica parada
                break;
            }
            uint32_t op;
            std::memcpy(&op, b, 4);
            q.pc += 4;
            segue = executar(q, op);
        }
        // No fim da lista, a placa começa o que juntou; parada no meio, junta mais (D-400).
        if (!segue && p.vram_presa) d.fechar();
        fechar_trecho(n * 2 + custo);
        if (segue) return;
    }
}

bool Ge::executar(Lista& q, uint32_t op) {
    const uint32_t c = op >> 24, v = op & 0xFFFFFF, antes = cmd[c];
    cmd[c] = op;
    const auto f = [&] {
        const uint32_t x = v << 8;
        float r;
        std::memcpy(&r, &x, 4);
        return r;
    };
    switch (c) {
        case 0x00: case 0xFF: return true;
        case 0x01: vaddr = end_rel(q, v); return true;
        case 0x02: iaddr = end_rel(q, v); return true;
        case 0x04: primitiva(v >> 16 & 7, v & 0xFFFF); return true;
        case 0x05: curva(false); return true;
        case 0x06: curva(true); return true;
        case 0x07: caixa(v & 0xFFFF); return true;
        case 0x08: q.pc = end_rel(q, v & 0xFFFFFC); return true;
        case 0x09:
            if (fora_da_tela) q.pc = end_rel(q, v & 0xFFFFFC);
            return true;
        case 0x0A:
            if (q.np < 32) {
                q.pilha[q.np++] = {q.pc, q.base};
                q.pc = end_rel(q, v & 0xFFFFFC);
            }
            return true;
        case 0x0B:
            if (q.np) q.np--, q.pc = q.pilha[q.np].pc, q.base = q.pilha[q.np].base;
            return true;
        case 0x0E:
            // O sinal vale quando o END seguinte chega.
            q.sinal = 1;
            return true;
        case 0x0F: return true;
        case 0x0C: {
            uint32_t ant = 0;
            if (const uint8_t* b = q.pc >= 8 ? ler_mem(q.pc - 8, 4) : nullptr) std::memcpy(&ant, b, 4);
            const uint32_t tipo = ant >> 24;
            if (tipo == 0x0F && q.sinal == kSincroniza) return q.sinal = 0, true;   // D-563: depois do sinal 8 a lista continua
            if (tipo == 0x0F && q.pausa_pedida) {        // a pausa pedida pelo sinal 3 vale aqui, e o tratador é o dele
                espera_evento = 1;
                acertar_tempo();
                p.marcar(std::max(t_ge, p.t) + custo + (d.tercos() - tercos_antes), EvGe, 0, q.sinal_arg | 3u << 16);
                return false;
            }
            if (tipo == 0x0F) {
                espera_evento = kEsperaFim;
                acertar_tempo();
                p.marcar(std::max(t_ge, p.t) + custo + (d.tercos() - tercos_antes), EvGe, 0, (ant & 0xFFFF) | 0x80000000);
                return false;
            }
            if (tipo != 0x0E) return true;
            q.sinal = 0;
            const uint32_t qual = ant >> 16 & 255, arg = ant & 0xFFFF, alvo = (arg << 16 | (v & 0xFFFF));
            switch (qual) {
                case 3: q.pausa_pedida = 1, q.sinal_arg = arg; return true;     // para no FINISH seguinte
                case 1: case 2:
                    espera_evento = 1;
                    q.sinal_arg = arg;
                    acertar_tempo();
                    p.marcar(std::max(t_ge, p.t) + custo + (d.tercos() - tercos_antes), EvGe, 0, arg | qual << 16);
                    return false;
                case 8: q.sinal = kSincroniza; return true;
                case 0xF0: case 0xFF: return true;          // pontos de parada: o GE segue
                case 0x10: q.pc = alvo & ~3u; return true;
                case 0x11: case 0x14: case 0x16:
                    if (q.np < 32) {
                        q.pilha[q.np++] = {q.pc, q.base};
                        q.pc = (qual == 0x11 ? alvo : qual == 0x14 ? q.pc - 4 + alvo : q.base + alvo) & ~3u;
                    }
                    return true;
                case 0x12:
                    if (q.np) q.np--, q.pc = q.pilha[q.np].pc, q.base = q.pilha[q.np].base;
                    return true;
                case 0x13: q.pc = (q.pc - 4 + alvo) & ~3u; return true;
                case 0x15: q.pc = (q.base + alvo) & ~3u; return true;   // a origem marcada pelo comando 0x14
                default: break;
            }
            if ((qual >= 0x20 && qual < 0x28) || (qual >= 0x30 && qual < 0x38) || qual == 0x28 || qual == 0x38) {
                // Endereço de textura ou de CLUT, absoluto (0x2x) ou relativo ao comando (0x3x).
                uint32_t e1 = alvo & 0x00FFFFFF, larg = v >> 16 & 255;
                if (qual & 0x10) e1 = q.pc - 4 + (uint32_t)(int32_t)(int16_t)arg * 0x10000 + (v & 0xFFFF);
                else e1 = arg << 16 | (v & 0xFFFF);
                if (qual & 8) {
                    cmd[0xB0] = 0xB0000000 | (e1 & 0xFFFFFF), cmd[0xB1] = 0xB1000000 | (e1 >> 8 & 0xFF0000);
                } else {
                    const uint32_t k = qual & 7;
                    cmd[0xA0 + k] = (0xA0 + k) << 24 | (e1 & 0xFFFFFF);
                    cmd[0xA8 + k] = (0xA8 + k) << 24 | (e1 >> 8 & 0xFF0000) | (1u << (larg & 15));
                }
                sujo = true;
                return true;
            }
            // Sinal desconhecido: a lista fica presa até um sceGeBreak.
            q.presa = 1;
            return false;
        }
        case 0x13: q.base = v << 8; return true;
        case 0x14: q.base = q.pc - 4; return true;
        case 0x2A: n_osso = v & 127; return true;
        case 0x2B:
            if (n_osso < 96) osso[n_osso] = f();
            n_osso++;
            return true;
        case 0x3A: n_mundo = v & 15; return true;
        case 0x3B: if (n_mundo < 12) mundo[n_mundo++] = f(); return true;
        case 0x3C: n_camera = v & 15; return true;
        case 0x3D: if (n_camera < 12) camera[n_camera++] = f(); return true;
        case 0x3E: n_proj = v & 15; return true;
        case 0x3F: if (n_proj < 16) proj[n_proj++] = f(); return true;
        case 0x40: n_mtex = v & 15; return true;
        case 0x41: if (n_mtex < 12) mtex[n_mtex++] = f(); return true;
        case 0xC4: carregar_clut(), sujo = true; return true;
        case 0xCB: epoca++, sujo = true; return true;
        case 0xCC: return true;
        case 0xEA: copiar_bloco(); return true;
        default:
            if (antes != op) sujo = true;
            return true;
    }
}

void Ge::acordar_esperas() {
    for (int i = 0; i < 64; i++)
        if (l[i].estado == LstPronta || l[i].estado == LstNada) p.acordar_tipo(EspGe, i + 1, 0);
    if (fila.empty()) p.acordar_tipo(EspGe, 100, 0);
}
void Ge::terminou(int id) {
    Lista& q = l[id];
    q.estado = LstPronta;
    if (!fila.empty() && fila[0] == id) fila.erase(fila.begin());
    // A que estava parada debaixo desta (sceGeBreak e sceGeListEnQueueHead) volta a andar (D-569).
    if (!fila.empty() && l[fila[0]].estado == LstParada) l[fila[0]].estado = LstFila;
}

void Ge::evento(uint32_t w) {
    // A interrupção chega: com elas desligadas, tudo isto espera.
    p.interrupcao([this, w] {
        if (!espera_evento || fila.empty()) return;
        const int id = fila[0];
        Lista& q = l[id];
        const CallbackGe cb = q.cb >= 0 && cbs[q.cb].usado ? cbs[q.cb] : CallbackGe{};
        const uint32_t arg = w & 0xFFFF, onde = sdk_novo(p) ? q.pc : 0;
        if (w >> 31) {
            if (q.contexto) contexto(q.contexto, false);
            terminou(id);
            no_fim = id;
            if (cb.fim) p.chamar(cb.fim, arg, cb.fim_arg, onde);
            no_fim = -1;
            espera_evento = 0;
            acordar_esperas();
            rodar();
            return;
        }
        const uint32_t qual = w >> 16 & 7;
        if (qual == 2) {  // o GE seguiu enquanto a interrupção chegava
            espera_evento = 0;
            rodar();
            if (cb.sinal) p.chamar(cb.sinal, arg, cb.sinal_arg, onde);
            return;
        }
        q.pausa_pedida = 0;
        if (qual == 3) {
            q.estado = LstParada;
            espera_evento = 0;
            if (cb.sinal) p.chamar(cb.sinal, arg, cb.sinal_arg, onde);
            return;
        }
        q.no_tratador = 1;
        if (cb.sinal) p.chamar(cb.sinal, arg, cb.sinal_arg, onde);
        q.no_tratador = 0;
        espera_evento = 0;
        rodar();
    });
}

// ------------------------------------------------------------------ estado visto pelo jogo
uint32_t Ge::estado(int id) const {
    const Lista& q = l[id];
    switch (q.estado) {
        case LstFila: return 1;
        case LstRodando:
            if (q.no_tratador && !sdk_novo(p)) return 4;
            if (q.pausa_pedida && !espera_evento) return 4;
            return parou_em(q) && !espera_evento && !q.presa ? 3 : 2;
        case LstParada: return 4;
        default: return 0;
    }
}
uint32_t Ge::estado_geral() const {
    if (fila.empty()) return 0;
    const Lista& q = l[fila[0]];
    if (q.estado == LstParada || q.presa || q.no_tratador || espera_evento) return 2;
    return parou_em(q) ? 3 : 2;
}

std::string Ge::situacao() const {
    static const char* const nomes[] = {"livre", "na fila", "rodando", "parada", "pronta"};
    std::string s = std::to_string(fila.size()) + " listas na fila";
    char b[128];
    for (size_t k = 0; k < fila.size() && k < 4; k++) {
        const Lista& q = l[fila[k]];
        std::snprintf(b, sizeof b, "; lista %d %s em %08x, começou em %08x, espera em %08x, sinal %u", fila[k], nomes[q.estado], q.pc, q.ini, q.stall, q.sinal);
        s += b;
    }
    return s + (espera_evento ? "; à espera da interrupção" : "");
}
int Ge::enfileirar(bool cabeca) {
    const uint32_t ini = p.a(0), stall = p.a(1), arg = p.a(3);
    const auto erro = [&](uint32_t v) { return p.ret(v), -1; };
    if ((ini & 3) || (stall & 3) || !p.valido(ini)) return erro(ErrPonteiro);
    const uint32_t m = 0x1FFFFFFF;
    const uint32_t pilha = arg && p.r32(arg) >= 16 ? p.r32(arg + 12) : 0, np = arg && p.r32(arg) >= 16 ? p.r32(arg + 8) : 0;
    if (np >= 256) return erro(ErrTamanhoG);
    if (p.versao_sdk > 0x01FFFFFF) {
        if (no_fim >= 0 && (l[no_fim].ini & m) == (ini & m)) return erro(ErrOcupado);   // dentro do callback de fim dela
        for (int i : fila) {
            const Lista& q = l[i];
            // No PSP a que já chegou ao fim e só espera a interrupção não está mais na fila (D-563).
            if (espera_evento == kEsperaFim && i == fila[0]) continue;
            if (((q.estado == LstParada ? q.pc : q.ini) & m) == (ini & m)) return erro(ErrOcupado);
            if (pilha && q.pilha_jogo == pilha && q.comecou) return erro(ErrOcupado);
        }
    }
    int id = -1;
    for (int k = 0; k < 64 && id < 0; k++) {
        const int i = (int)((prox_id + (uint32_t)k) & 63);
        if (l[i].estado == LstNada) id = i;
    }
    for (int k = 0; k < 64 && id < 0; k++) {
        const int i = (int)((prox_id + (uint32_t)k) & 63);
        if (l[i].estado == LstPronta) id = i;
    }
    if (id < 0) return erro(ErrSemMem);
    if (cabeca && !fila.empty()) {
        Lista& q = l[fila[0]];
        if (q.estado != LstParada) return erro(ErrValor);
        if (!q.quebrada) q.estado = LstFila;
    }
    prox_id = (uint32_t)id + 1, listas++;
    Lista& q = l[id] = {};
    q.ini = q.pc = ini, q.stall = stall, q.cb = p.s(2) >= 0 && p.s(2) < 16 ? p.s(2) : -1;
    q.contexto = arg ? p.r32(arg + 4) : 0, q.pilha_jogo = pilha;
    q.estado = LstFila;
    if (cabeca) {
        if (!fila.empty()) q.estado = LstParada;
        fila.insert(fila.begin(), id);
    } else {
        fila.push_back(id);
    }
    p.ret((uint32_t)id ^ kMascId);
    p.gastar(490);
    rodar();
    return id;
}

namespace {

int id_de(Psp& p, uint32_t v) {
    const uint32_t i = v ^ kMascId;
    return i < 64 && p.ge->l[i].estado != LstNada ? (int)i : -1;
}
bool pode_esperar(Psp& p) {
    if (p.em_intr) return p.ret(ErrContexto), false;
    if (!p.despacho || !p.intr) return p.ret(ErrNaoPodeEsperar), false;
    return true;
}
bool ocupado(Psp& p) {
    Ge& g = *p.ge;
    if (g.fila.empty()) return false;
    const Lista& q = g.l[g.fila[0]];
    return q.estado == LstRodando && !q.no_tratador;
}
void soltar_prontas(Ge& g) {
    for (auto& q : g.l)
        if (q.estado == LstPronta) q.estado = LstNada;
}

const Funcao kGe[] = {
    {"sceGeEdramGetAddr", [](Psp& p) { p.ret(0x04000000); }},
    {"sceGeEdramGetSize", [](Psp& p) { p.ret(kVram); }},
    {"sceGeEdramSetAddrTranslation", [](Psp& p) {
        const uint32_t v = p.a(0);
        if (v && v != 0x200 && v != 0x400 && v != 0x800 && v != 0x1000) return p.ret(ErrValor);
        p.ret(p.ge->traducao), p.ge->traducao = v;
    }},
    {"sceGeListEnQueue", [](Psp& p) { p.ge->enfileirar(false); }},
    {"sceGeListEnQueueHead", [](Psp& p) { p.ge->enfileirar(true); }},
    {"sceGeListDeQueue", [](Psp& p) {
        Ge& g = *p.ge;
        const int i = id_de(p, p.a(0));
        if (i < 0) return p.ret(ErrId);
        if (g.l[i].estado == LstPronta || g.l[i].comecou) return p.ret(ErrOcupado);
        g.fila.erase(std::find(g.fila.begin(), g.fila.end(), i));
        g.l[i].estado = LstNada;
        p.ret(0);
        g.acordar_esperas();
    }},
    {"sceGeListUpdateStallAddr", [](Psp& p) {
        const int i = id_de(p, p.a(0));
        if (i < 0) return p.ret(ErrId);
        Lista& q = p.ge->l[i];
        if (q.estado == LstPronta) return p.ret(ErrJa);
        // Parada entre o sinal de pausa e o FINISH dele, a lista não anda mais: o PSP só avisa o GE da que está rodando.
        if (q.pausa_pedida && Ge::parou_em(q)) q.presa = 1;
        q.stall = p.a(1);
        p.ret(0);
        p.gastar(190);
        p.ge->rodar();
    }},
    {"sceGeListSync", [](Psp& p) {
        if (p.a(1) > 1) return p.ret(ErrModoG);
        const uint32_t k = p.a(0) ^ kMascId;
        if (k >= 64) return p.ret(ErrId);
        if (p.a(1) == 0 && !pode_esperar(p)) return;
        const int i = id_de(p, p.a(0));
        if (i < 0) return p.ret(ErrId);
        p.gastar(220);
        p.ret(p.a(1) ? p.ge->estado(i) : 0);
        if (p.a(1) == 0 && p.ge->l[i].estado != LstPronta) p.esperar(EspGe, i + 1);
    }},
    {"sceGeDrawSync", [](Psp& p) {
        Ge& g = *p.ge;
        if (p.a(0) > 1) return p.ret(ErrModoG);
        if (p.a(0) == 0) {
            if (!pode_esperar(p)) return;
            p.ret(0);
            if (g.fila.empty()) return soltar_prontas(g);
            return p.esperar(EspGe, 100);
        }
        p.gastar(220);
        p.ret(g.estado_geral());
    }},
    {"sceGeBreak", [](Psp& p) {
        Ge& g = *p.ge;
        if (p.a(0) > 1) return p.ret(ErrModoG);
        if (p.a(1) && ((p.a(1) >> 31) || !p.valido(p.a(1), 16))) return p.ret(0x80000023);
        if (g.fila.empty()) return p.ret(ErrJa);
        Lista& q = g.l[g.fila[0]];
        if (p.a(0) == 1) {
            g.fila.clear();
            for (auto& x : g.l) x = {};
            g.espera_evento = 0;
            p.desmarcar(EvGe, 0);
            return p.ret(0);
        }
        if (q.estado == LstParada || q.no_tratador || q.pausa_pedida) return p.ret(ErrOcupado);
        q.estado = LstParada, q.quebrada = 1, q.presa = 0;
        p.ret((uint32_t)g.fila[0] ^ kMascId);
    }},
    {"sceGeContinue", [](Psp& p) {
        Ge& g = *p.ge;
        p.ret(0);
        if (g.fila.empty()) return;
        Lista& q = g.l[g.fila[0]];
        if (q.estado == LstParada) {
            g.comecar(q);
            // O tratador de sinal que chamou continua antes da lista.
            return g.rodar();
        }
        if (q.pausa_pedida) return p.ret(ErrOcupado);
        p.ret(p.versao_sdk >= 0x02000000 ? (uint32_t)ErrJa : ~0u);
    }},
    {"sceGeSetCallback", [](Psp& p) {
        for (uint32_t i = 0; i < 16; i++) {
            CallbackGe& c = p.ge->cbs[i];
            if (c.usado) continue;
            const uint32_t e = p.a(0);
            c = {p.r32(e), p.r32(e + 4), p.r32(e + 8), p.r32(e + 12), 1};
            return p.ret(i);
        }
        p.ret(ErrSemMem);
    }},
    {"sceGeUnsetCallback", [](Psp& p) {
        if (p.a(0) >= 16) return p.ret(ErrId);
        p.ge->cbs[p.a(0)].usado = 0, p.ret(0);
    }},
    {"sceGeSaveContext", [](Psp& p) {
        if (ocupado(p)) return p.ret(~0u);
        p.ge->contexto(p.a(0), true), p.ret(0);
    }},
    {"sceGeRestoreContext", [](Psp& p) {
        if (ocupado(p)) return p.ret(ErrOcupado);
        p.ge->contexto(p.a(0), false), p.ret(0);
    }},
    {"sceGeGetCmd", [](Psp& p) { p.ret(p.a(0) < 256 ? p.ge->cmd[p.a(0)] : 0x80000102); }},
    {"sceGeGetMtx", [](Psp& p) {
        const uint32_t k = p.a(0);
        if (k >= 12) return p.ret(0x80000102);
        if (!p.valido4(p.a(1), k == 10 ? 64 : 48)) return p.ret(ErrPonteiro);
        const Ge& g = *p.ge;
        const float* m = k < 8 ? g.osso + 12 * k : k == 8 ? g.mundo : k == 9 ? g.camera : k == 10 ? g.proj : g.mtex;
        for (uint32_t i = 0; i < (k == 10 ? 16u : 12u); i++) {
            uint32_t x;
            std::memcpy(&x, m + i, 4);
            p.w32(p.a(1) + 4 * i, x >> 8);
        }
        p.ret(0);
    }},
    {"sceGeGetStack", [](Psp& p) {
        const Ge& g = *p.ge;
        if (g.fila.empty()) return p.ret(0);
        const Lista& q = g.l[g.fila[0]];
        const int k = p.s(0);
        if (k >= (int)q.np) return p.ret(0x80000102);
        if (k >= 0 && p.valido4(p.a(1), 32)) {
            const uint32_t e = p.a(1);
            p.w32(e, 0), p.w32(e + 4, q.pilha[k].pc), p.w32(e + 8, q.pilha[k].base), p.w32(e + 28, 0x10000000 | (g.cmd[0x10] & 0xFFFFFF));
        }
        p.ret(q.np);
    }},
};
}  // namespace

void registrar_video(Psp& p) { PSP_FUNCS(p, "sceGe_user", kGe); }

}  // namespace rhemu::psp
