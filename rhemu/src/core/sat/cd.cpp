// license:BSD-3-Clause
// copyright-holders:David Haywood, Angelo Salese, R. Belmont, Mariusz Wojcieszek
// RH-Emu — bloco do CD do Saturn. Ver cd.hpp.
#include "cd.hpp"

#include <algorithm>
#include <cstring>

namespace rhemu::sat {
namespace {
enum Tipo : uint32_t { TNada, TPalavras, TLer, TLerApagar, TGravar };
constexpr uint64_t kNada = ~0ull;
constexpr uint32_t kTam[4] = {2048, 2336, 2340, 2352};
uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
void p32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v; }
uint32_t comeco(uint32_t tam, const uint8_t* d) { return tam == 2048 || tam == 2324 ? (d[15] == 2 ? 24 : 16) : tam == 2336 ? 16 : tam == 2340 ? 12 : 0; }
}  // namespace

void BlocoCd::reiniciar(uint64_t t) {
    e = {};
    for (Bloco& b : bloco) b.usado = 0;
    e.t_cmd = e.t_busca = kNada;
    e.t_setor = t + hz / 150, e.t_period = t + hz / 60;
    e.hirq = Cmok | Dchg | Esel | Ehst | Ecpy | Efls | Scdq | Mped | Mpcm | Mpst;
    e.velocidade = 2, e.entra = e.sai = 2048, e.livres = kBlocos, e.ultimo_buffer = e.disp = 0xFF;
    for (int k = 0; k < kFiltros; k++) filtro_novo(k);
    e.fad = 150, e.cdrom = 0;
    e.situacao = disco.tem() ? Pausa : SemDisco;
    responder('C', 'D' << 8 | 'B', 'L' << 8 | 'O', 'C' << 8 | 'K');
    e.le_resp = 1;
    dir.clear();
}

// A tampa (D-387): o jogo vê a situação "aberta" e o aviso DCHG; com o disco novo, ele tem de conferir e ler a raiz de novo.
void BlocoCd::abrir_tampa() {
    disco.fechar(), dir.clear(), dir_fad_ = dir_tam_ = 0;
    parar(Aberto);
    e.t_busca = kNada, e.cheio = 0, e.autenticado = 0, e.cdda_n = e.cdda_pos = 0;
    const bool lia = e.lendo_arq;
    e.lendo_arq = 0;
    aviso(lia ? Dchg | Efls : Dchg);
}
void BlocoCd::fechar_tampa(uint64_t t) {
    e.fad = 150, e.cdrom = 0, e.repete = e.max_repete = 0;
    if (disco.tem()) buscar(t, 150, Pausa);
    else parar(SemDisco);
    aviso(Dchg);
}

uint64_t BlocoCd::passo() const {   // um setor; o som sempre em velocidade normal
    const auto* f = disco.faixa_em((int32_t)e.fad - 150);
    return hz / (e.velocidade == 1 || (f && f->audio) ? 75 : rapido ? 600 : 150);
}
uint16_t BlocoCd::topo(uint8_t extra) const { return (uint16_t)((e.situacao | extra | (e.tr_tipo != TNada ? 0x40 : 0)) << 8); }
void BlocoCd::padrao(uint8_t extra) {
    const uint32_t fad = e.situacao == Procurando ? e.destino : e.fad;
    if (!disco.tem()) return responder((uint16_t)(topo(extra) | 0xFF), 0xFFFF, 0xFFFF, 0xFFFF);
    const auto* f = disco.faixa_em((int32_t)fad - 150);
    const int n = f ? f->numero : 0xAA;
    const uint8_t ctl = f && f->audio ? 0x01 : 0x41;
    const int ind = f && (int32_t)fad - 150 < f->musica ? 0 : 1;
    responder((uint16_t)(topo(extra) | e.cdrom << 7 | e.repete), (uint16_t)(ctl << 8 | (n > 99 ? 0xAA : n)), (uint16_t)(ind << 8 | (fad >> 16 & 0xFF)), (uint16_t)fad);
}
void BlocoCd::esperar() { padrao(0x80); aviso(Cmok); }

uint32_t BlocoCd::ler(uint32_t o, uint64_t) {
    switch (o & 0x3C) {
        case 0x08: return e.hirq;
        case 0x0C: return e.mascara;
        case 0x18: return e.resp[0];
        case 0x1C: return e.resp[1];
        case 0x20: return e.resp[2];
        case 0x24: { const uint32_t v = e.resp[3]; e.le_resp = 0; return v; }
        default: return 0;
    }
}
void BlocoCd::esc(uint32_t o, uint16_t v, uint64_t t) {
    switch (o & 0x3C) {
        case 0x08: e.hirq &= v; mudou(dono); break;
        case 0x0C: e.mascara = v; mudou(dono); break;
        case 0x18: e.cr[0] = v, e.pendente = 1; break;
        case 0x1C: e.cr[1] = v; break;
        case 0x20: e.cr[2] = v; break;
        case 0x24: e.cr[3] = v, e.pendente = 1, e.t_cmd = t + hz / 12000; break;
        default: break;
    }
}
uint16_t BlocoCd::ler_dado() {
    if (e.tr_tipo == TPalavras) {
        if (e.tr_pos >= e.tr_n) return 0xFFFF;
        const uint16_t v = (uint16_t)(e.buf[e.tr_pos] << 8 | e.buf[e.tr_pos + 1]);
        e.tr_pos += 2, e.tr_palavras++;
        return v;
    }
    if (e.tr_tipo != TLer && e.tr_tipo != TLerApagar) return 0xFFFF;
    const Particao& p = e.p[e.tr_part];
    if (e.tr_n >= e.tr_qtd || e.tr_ini + e.tr_n >= p.n) return 0xFFFF;
    const Bloco& b = bloco[p.b[e.tr_ini + e.tr_n]];
    const uint32_t de = comeco(b.tam == 2352 ? e.sai : b.tam, b.d) + e.tr_pos;
    const uint16_t v = (uint16_t)(b.d[de] << 8 | b.d[de + 1]);
    e.tr_palavras++;
    if ((e.tr_pos += 2) >= (b.tam == 2352 ? e.sai : b.tam)) e.tr_pos = 0, e.tr_n++;
    return v;
}
void BlocoCd::esc_dado(uint16_t v) {
    if (e.tr_tipo != TGravar || e.tr_n >= e.tr_qtd) return;
    Particao& p = e.p[e.tr_part];
    Bloco& b = bloco[p.b[e.tr_ini + e.tr_n]];
    const uint32_t de = comeco(e.entra, b.d) + e.tr_pos;
    b.d[de] = (uint8_t)(v >> 8), b.d[de + 1] = (uint8_t)v;
    e.tr_palavras++;
    if ((e.tr_pos += 2) >= e.entra) e.tr_pos = 0, e.tr_n++;
}

// ---------------------------------------------------------------- a memória de setores
int BlocoCd::livre() {
    for (int k = 0; k < kBlocos; k++) if (!bloco[(size_t)k].usado) return k;
    return -1;
}
void BlocoCd::soltar(int k, uint32_t ini, uint32_t n) {
    Particao& p = e.p[k];
    if (ini >= p.n) return;
    n = std::min(n, p.n - ini);
    for (uint32_t i = 0; i < n; i++) bloco[p.b[ini + i]].usado = 0;
    std::memmove(p.b + ini, p.b + ini + n, p.n - ini - n);
    p.n -= n, e.livres += n;
}
bool BlocoCd::faixa(int k, uint32_t& ini, uint32_t& n) const {   // 0xFFFF: o último, ou até o fim
    const Particao& p = e.p[k];
    if (!p.n) return false;
    if (ini == 0xFFFF) ini = p.n - 1;
    if (n == 0xFFFF) n = ini < p.n ? p.n - ini : 0;
    return n && ini + n <= p.n;
}
bool BlocoCd::guardar(uint32_t fad, const uint8_t* cru) {
    const bool m2 = cru[15] == 2;
    const uint8_t fid = m2 ? cru[16] : 0, ch = m2 ? cru[17] : 0, sm = m2 ? cru[18] : 0, ci = m2 ? cru[19] : 0;
    int k = e.disp;
    for (int volta = 0; volta < kFiltros && k < kFiltros; volta++) {
        const Filtro& f = e.f[k];
        bool ok = true;
        if (f.modo & 0x40) ok = fad >= f.fad && fad < f.fad + f.n;
        if (ok && (f.modo & 0x1F)) {
            bool s = true;
            if (f.modo & 1) s &= fid == f.fid;
            if (f.modo & 2) s &= ch == f.chan;
            if (f.modo & 4) s &= (sm & f.smm) == f.smv;
            if (f.modo & 8) s &= (ci & f.cim) == f.civ;
            ok = f.modo & 0x10 ? !s : s;
        }
        if (!ok) { k = f.nao; continue; }
        if (f.sim >= kFiltros) return true;
        const int b = livre();
        if (b < 0) return false;
        Bloco& x = bloco[(size_t)b];
        std::memcpy(x.d, cru, 2352);
        x.fad = fad, x.fid = fid, x.chan = ch, x.sub = sm, x.cod = ci, x.usado = 1;
        x.tam = (uint16_t)(e.entra == 2048 && m2 && (sm & 0x20) ? 2324 : e.entra);
        Particao& p = e.p[f.sim];
        p.b[p.n++] = (uint8_t)b, e.livres--;
        e.ultimo_buffer = f.sim;
        aviso(Csct);
        return true;
    }
    return true;
}

// ---------------------------------------------------------------- o leitor
void BlocoCd::buscar(uint64_t t, uint32_t fad, uint8_t depois) {
    e.destino = fad, e.depois = depois, e.situacao = Procurando;
    const uint32_t d = fad > e.fad ? fad - e.fad : e.fad - fad;
    e.t_busca = t + (hz / 10 + (uint64_t)hz * 7 / 10 * std::min(d, 300000u) / 300000) / (rapido ? 4 : 1);   // 0,1 s para parar no lugar, mais 0,7 s de ponta a ponta
    e.cdda_n = e.cdda_pos = 0;
}
bool BlocoCd::dados(uint32_t fad, uint8_t* d) {
    uint8_t s[2352];
    disco.ler((int32_t)fad - 150, s);
    std::memcpy(d, s + (s[15] == 2 ? 24 : 16), 2048);
    return true;
}
void BlocoCd::setor(uint64_t) {
    if (e.situacao != Tocando) return;
    if (e.fad >= e.fim) {
        const auto fim = [&] {
            parar(Pausa);
            if (e.lendo_arq) e.lendo_arq = 0, aviso(Efls);
            aviso(Pend);
        };
        if (e.max_repete && (e.max_repete == 15 || e.repete < e.max_repete)) {
            if (e.repete < 14) e.repete++;
            e.fad = e.ini;
        } else return fim();
    }
    const auto* f = disco.faixa_em((int32_t)e.fad - 150);
    if (f && f->audio) {
        uint8_t s[2352];
        disco.ler((int32_t)e.fad - 150, s);
        if (e.cdda_pos) std::memmove(e.cdda, e.cdda + 2 * e.cdda_pos, (e.cdda_n - e.cdda_pos) * 4), e.cdda_n -= e.cdda_pos, e.cdda_pos = 0;
        if (e.cdda_n + 588 <= 4 * 588) {
            std::memcpy(e.cdda + 2 * e.cdda_n, s, 2352);
            e.cdda_n += 588;
        }
        e.cdrom = 0;
    } else {
        uint8_t s[2352];
        disco.ler((int32_t)e.fad - 150, s);
        e.cdrom = 1;
        if (!e.livres) {          // sem lugar: espera o jogo tirar algum setor
            e.cheio = 1, parar(Pausa), aviso(Bful);
            return;
        }
        guardar(e.fad, s);
    }
    e.fad++;
}
void BlocoCd::som(int16_t* s) {
    if (e.cdda_pos < e.cdda_n) s[0] = e.cdda[2 * e.cdda_pos], s[1] = e.cdda[2 * e.cdda_pos + 1], e.cdda_pos++;
    else s[0] = s[1] = 0;
}
void BlocoCd::andar(uint64_t t) {
    if (e.t_cmd <= t) {
        e.t_cmd = kNada;
        e.pendente = 0, e.le_resp = 1;
        comando(t);
        e.t_period = t + hz / 75;
    }
    if (e.t_busca <= t) {
        e.t_busca = kNada;
        e.fad = e.destino, e.situacao = e.depois;
        const auto* f = disco.faixa_em((int32_t)e.fad - 150);
        e.cdrom = f && !f->audio;
        e.t_setor = t + passo();
    }
    if (e.t_setor <= t) {
        e.t_setor = std::max(e.t_setor + passo(), t);
        if (e.cheio && e.livres) e.cheio = 0, parar(Tocando);
        setor(t);
    }
    if (e.t_period <= t) {   // o relatório que o bloco publica sozinho
        e.t_period = t + hz / (e.situacao == Tocando ? 75 * e.velocidade : 60);
        if (!e.pendente && !e.le_resp) padrao(0x20);
        aviso(Scdq);
    }
}

uint32_t BlocoCd::fad_da_faixa(int n) const {
    const auto* f = disco.faixa(n);
    return (uint32_t)((f ? f->musica : disco.fim()) + 150);
}
void BlocoCd::tocar(uint64_t t) {
    const uint32_t a = (uint32_t)(e.cr[0] & 0xFF) << 16 | e.cr[1], b = (uint32_t)(e.cr[2] & 0xFF) << 16 | e.cr[3];
    const uint8_t modo = (uint8_t)(e.cr[2] >> 8);
    uint32_t onde = e.fad;
    const bool volta = a == 0xFFFFFF;
    if (!volta) {
        if (a & 0x800000) e.ini = onde = a & 0x7FFFFF;
        else {
            const int n = std::max<int>(a >> 8 & 0xFF, disco.tem() ? disco.faixas().front().numero : 1);
            e.ini = onde = fad_da_faixa(n);
        }
    } else if (e.situacao == Procurando) onde = e.destino;
    if (b != 0xFFFFFF) {
        if (b & 0x800000) e.fim = e.ini + (b & 0x7FFFFF);
        else {
            const int n = (int)(b >> 8 & 0xFF), ult = disco.tem() ? disco.faixas().back().numero : 1;
            e.fim = n == 0 || n >= ult ? (uint32_t)disco.fim() + 150 : fad_da_faixa(n + 1);
        }
    }
    if ((modo & 0x7F) != 0x7F) e.max_repete = modo & 15;
    e.repete = 0, e.cheio = 0, e.lendo_arq = 0;
    if (modo & 0x80) onde = e.situacao == Procurando ? e.destino : e.fad;   // começa de onde a cabeça está
    if (volta && e.situacao == Tocando) return;
    buscar(t, onde, Tocando);
}
void BlocoCd::fim_transferencia() {
    const uint32_t tipo = e.tr_tipo, n = e.tr_palavras;
    e.tr_tipo = TNada;
    if (tipo == TNada) return responder((uint16_t)(topo() | 0xFF), 0xFFFF, 0, 0);
    responder((uint16_t)(topo() | (n >> 16 & 0xFF)), (uint16_t)n, 0, 0);
    if (tipo == TLerApagar) soltar((int)e.tr_part, e.tr_ini, e.tr_qtd);
    if (tipo != TPalavras) aviso(Ehst);
    e.tr_palavras = 0;
}

// ---------------------------------------------------------------- o sistema de arquivos
void BlocoCd::ler_dir(uint32_t fad, uint32_t tam) {
    dir_fad_ = fad, dir_tam_ = tam;
    dir.clear();
    uint8_t s[2048];
    if (!fad) return;
    for (uint32_t k = 0; k < (tam + 2047) / 2048 && k < 512; k++) {
        dados(fad + k, s);
        for (uint32_t o = 0; o + 33 < 2048 && s[o] >= 34; o += s[o]) {
            Arquivo a{};
            a.fad = be32(s + o + 6) + 150, a.tam = be32(s + o + 14);
            a.unidade = s[o + 26], a.espaco = s[o + 27];
            a.atrib = s[o + 25] & 2;
            const uint32_t nome = s[o + 32], xa = o + 33 + nome + (nome & 1 ? 0 : 1);   // atributos XA
            if (xa + 14 <= o + s[o] && s[xa + 6] == 'X' && s[xa + 7] == 'A') a.atrib |= s[xa + 4] & 0xF8, a.fid = s[xa + 8];
            dir.push_back(a);
        }
    }
}

void BlocoCd::comando(uint64_t t) {
    const uint16_t c1 = e.cr[0], c2 = e.cr[1], c3 = e.cr[2], c4 = e.cr[3];
    const int part = c3 >> 8;
    const auto feito = [&](uint16_t h) { padrao(); aviso((uint16_t)(Cmok | h)); };
    const auto preparar = [&](uint32_t bytes) {   // uma tabela para o programa buscar
        e.tr_tipo = TPalavras, e.tr_pos = 0, e.tr_n = bytes, e.tr_palavras = 0;
        responder(topo(), (uint16_t)(bytes / 2), 0, 0), aviso(Cmok | Drdy);
    };
    switch (c1 >> 8) {
        case 0x00: feito(0); break;
        case 0x01: responder(topo(), 0x0001, 0x0000, 0x0400), aviso(Cmok); break;
        case 0x02: {
            std::memset(e.buf, 0xFF, 408);
            const auto& fs = disco.faixas();
            if (!fs.empty()) {
                const auto ctl = [](const ps1::Disco::Faixa& f) { return f.audio ? 0x01000000u : 0x41000000u; };
                for (const auto& f : fs) if (f.numero >= 1 && f.numero <= 99) p32(&e.buf[(f.numero - 1) * 4], ctl(f) | (uint32_t)(f.musica + 150));
                p32(&e.buf[99 * 4], ctl(fs.front()) | (uint32_t)fs.front().numero << 16), p32(&e.buf[100 * 4], ctl(fs.back()) | (uint32_t)fs.back().numero << 16);
                p32(&e.buf[101 * 4], ctl(fs.back()) | (uint32_t)(disco.fim() + 150));
            }
            preparar(408);
            break;
        }
        case 0x03: {
            const uint32_t fim = (uint32_t)disco.fim() + 150;
            if ((c1 & 0xFF) == 0) responder(topo(), 0, (uint16_t)(0x0100 | fim >> 16), (uint16_t)fim);
            else if ((c1 & 0xFF) == 1) responder(topo(), 0, 0x0100, 150);
            else responder(topo(), 0, 0xFFFF, 0xFFFF);
            aviso(Cmok);
            break;
        }
        case 0x04:
            e.velocidade = c1 & 0x10 ? 1 : 2;
            if (!(c1 & 0x80)) {
                e.cheio = 0, e.lendo_arq = 0, e.tr_tipo = TNada, e.repete = e.max_repete = 0;
                if (c1 & 1) {
                    for (int k = 0; k < kFiltros; k++) soltar(k, 0, kBlocos), filtro_novo(k);
                    e.disp = 0xFF, e.entra = e.sai = 2048;
                }
                if (disco.tem()) buscar(t, 150, Pausa);
            }
            feito(Esel);
            break;
        case 0x06: fim_transferencia(), aviso(Cmok); break;
        case 0x10: if (disco.tem()) tocar(t); feito(0); break;
        case 0x11: {
            const uint32_t a = (uint32_t)(c1 & 0xFF) << 16 | c2;
            e.cheio = 0, e.lendo_arq = 0;
            if (!disco.tem()) {}
            else if (a == 0xFFFFFF) { if (e.situacao == Procurando) e.depois = Pausa; else parar(Pausa); e.cdda_n = e.cdda_pos = 0; }
            else if (a & 0x800000) buscar(t, a & 0x7FFFFF, Pausa);
            else if (c2 >> 8) buscar(t, fad_da_faixa(c2 >> 8), Pausa);
            else e.t_busca = kNada, parar(Parado), e.cdda_n = e.cdda_pos = 0;
            feito(0);
            break;
        }
        case 0x12: feito(0); break;
        case 0x20:
            if ((c1 & 0xFF) == 0) {
                uint8_t q[12] = {};
                disco.sub_q((int32_t)e.fad - 150, q);
                std::memcpy(e.buf, q, 10);
                preparar(10);
            } else std::memset(e.buf, 0xFF, 24), preparar(24);
            break;
        // ---- leitor e filtros
        case 0x30: e.disp = (uint8_t)part, feito(Esel); break;
        case 0x31: responder(topo(), 0, (uint16_t)(e.disp << 8), 0), aviso(Cmok); break;
        case 0x32: responder(topo(), 0, (uint16_t)(e.ultimo_buffer << 8), 0), aviso(Cmok); break;
        case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47: {
            if (part >= kFiltros) return rejeitar();
            Filtro& f = e.f[part];
            switch (c1 >> 8 & 7) {
                case 0: f.fad = (uint32_t)(c1 & 0xFF) << 16 | c2, f.n = (uint32_t)(c3 & 0xFF) << 16 | c4, feito(Esel); break;
                case 1: responder((uint16_t)(topo() | (f.fad >> 16 & 0xFF)), (uint16_t)f.fad, (uint16_t)(part << 8 | (f.n >> 16 & 0xFF)), (uint16_t)f.n), aviso(Cmok | Esel); break;
                case 2: f.chan = (uint8_t)c1, f.smm = (uint8_t)(c2 >> 8), f.cim = (uint8_t)c2, f.fid = (uint8_t)c3, f.smv = (uint8_t)(c4 >> 8), f.civ = (uint8_t)c4, feito(Esel); break;
                case 3: responder((uint16_t)(topo() | f.chan), (uint16_t)(f.smm << 8 | f.cim), (uint16_t)(part << 8 | f.fid), (uint16_t)(f.smv << 8 | f.civ)), aviso(Cmok | Esel); break;
                case 4:
                    if (c1 & 0x80) { const uint8_t s = f.sim, n = f.nao; filtro_novo(part), f.sim = s, f.nao = n; }
                    else f.modo = c1 & 0x7F;
                    feito(Esel);
                    break;
                case 5: responder((uint16_t)(topo() | f.modo), 0, (uint16_t)(part << 8), 0), aviso(Cmok | Esel); break;
                case 6:
                    if (c1 & 1) f.sim = (uint8_t)(c2 >> 8);
                    if (c1 & 2) f.nao = (uint8_t)c2;
                    feito(Esel);
                    break;
                default: responder(topo(), (uint16_t)(f.sim << 8 | f.nao), (uint16_t)(part << 8), 0), aviso(Cmok | Esel); break;
            }
            break;
        }
        case 0x48: {
            const uint32_t q = c1 & 0xFF;
            if (!q) { if (part < kFiltros) soltar(part, 0, kBlocos); }
            else for (int k = 0; k < kFiltros; k++) {
                Filtro& f = e.f[k];
                if (q & 0x04) soltar(k, 0, kBlocos);
                if (q & 0x10) { const uint8_t s = f.sim, n = f.nao; filtro_novo(k), f.sim = s, f.nao = n; }
                if (q & 0x20) e.disp = 0xFF;
                if (q & 0x40) f.sim = (uint8_t)k;
                if (q & 0x80) f.nao = 0xFF;
            }
            feito(Esel);
            break;
        }
        // ---- memória de setores
        case 0x50: responder(topo(), (uint16_t)e.livres, 0x1800, kBlocos), aviso(Cmok); break;
        case 0x51: responder(topo(), 0, 0, (uint16_t)(part < kFiltros ? e.p[part].n : 0)), aviso(Cmok); break;
        case 0x52: {
            uint32_t ini = c2, n = c4;
            if (part >= kFiltros) return rejeitar();
            if (!faixa(part, ini, n)) return esperar();
            e.tam_calc = 0;
            for (uint32_t k = 0; k < n; k++) { const Bloco& b = bloco[e.p[part].b[ini + k]]; e.tam_calc += (b.tam == 2352 ? e.sai : b.tam) / 2; }
            feito(Esel);
            break;
        }
        case 0x53: responder((uint16_t)(topo() | (e.tam_calc >> 16 & 0xFF)), (uint16_t)e.tam_calc, 0, 0), aviso(Cmok); break;
        case 0x54: {
            uint32_t ini = c2, n = 1;
            if (part >= kFiltros) return rejeitar();
            if (!faixa(part, ini, n)) return esperar();
            const Bloco& b = bloco[e.p[part].b[ini]];
            responder((uint16_t)(topo() | (b.fad >> 16 & 0xFF)), (uint16_t)b.fad, (uint16_t)(b.fid << 8 | b.chan), (uint16_t)(b.sub << 8 | b.cod)), aviso(Cmok);
            break;
        }
        case 0x55: {   // procura um FAD na partição; o resultado sai no 0x56
            uint32_t melhor = 0xFFFF, dist = ~0u;
            const uint32_t alvo = (uint32_t)(c3 & 0xFF) << 16 | c4;
            if (part >= kFiltros) return rejeitar();
            for (uint32_t k = c2 == 0xFFFF ? 0 : c2; k < e.p[part].n; k++) { const uint32_t f = bloco[e.p[part].b[k]].fad; if (f <= alvo && alvo - f < dist) dist = alvo - f, melhor = k; }
            e.tam_calc = melhor;
            std::memcpy(e.buf + 408, &melhor, 4);
            e.tr_n = (uint32_t)part;
            feito(Esel);
            break;
        }
        case 0x56: {
            uint32_t k;
            std::memcpy(&k, e.buf + 408, 4);
            const int p = (int)std::min<uint32_t>(e.tr_n, kFiltros - 1);
            const uint32_t f = k < e.p[p].n ? bloco[e.p[p].b[k]].fad : 0xFFFFFF;
            responder(topo(), (uint16_t)k, (uint16_t)(p << 8 | (f >> 16 & 0xFF)), (uint16_t)f), aviso(Cmok);
            break;
        }
        case 0x60:
            if ((c1 & 0xFF) < 4) e.entra = kTam[c1 & 3];
            if ((c2 >> 8) < 4) e.sai = kTam[c2 >> 8 & 3];
            feito(Esel);
            break;
        case 0x61: case 0x63: {
            uint32_t ini = c2, n = c4;
            if (part >= kFiltros) return rejeitar();
            if (e.tr_tipo != TNada || !faixa(part, ini, n)) return esperar();
            e.tr_tipo = c1 >> 8 == 0x61 ? TLer : TLerApagar;
            e.tr_part = (uint32_t)part, e.tr_ini = ini, e.tr_qtd = n, e.tr_pos = e.tr_n = e.tr_palavras = 0;
            feito(Drdy | Ehst);
            break;
        }
        case 0x62: {
            uint32_t ini = c2, n = c4;
            if (part >= kFiltros) return rejeitar();
            if (!faixa(part, ini, n)) return esperar();
            soltar(part, ini, n);
            feito(Ehst);
            break;
        }
        case 0x64: {
            const uint32_t n = c4;
            if (part >= kFiltros) return rejeitar();
            if (e.tr_tipo != TNada || n > e.livres || !n) return esperar();
            Particao& p = e.p[part];
            e.tr_tipo = TGravar, e.tr_part = (uint32_t)part, e.tr_ini = p.n, e.tr_qtd = n, e.tr_pos = e.tr_n = e.tr_palavras = 0;
            for (uint32_t k = 0; k < n; k++) {
                const int b = livre();
                Bloco& x = bloco[(size_t)b];
                std::memset(&x, 0, sizeof x);
                x.usado = 1, x.tam = (uint16_t)e.entra, x.d[15] = 1;
                p.b[p.n++] = (uint8_t)b, e.livres--;
            }
            feito(Drdy);
            break;
        }
        case 0x65: case 0x66: {
            uint32_t ini = c2, n = c4;
            const int para = c1 & 0xFF;
            if (part >= kFiltros || para >= kFiltros) return rejeitar();
            if (!faixa(part, ini, n) || (c1 >> 8 == 0x65 && n > e.livres)) return esperar();
            Particao &a = e.p[part], &b = e.p[para];
            if (c1 >> 8 == 0x65) for (uint32_t k = 0; k < n; k++) {
                const int x = livre();
                bloco[(size_t)x] = bloco[a.b[ini + k]];
                b.b[b.n++] = (uint8_t)x, e.livres--;
            } else {
                uint8_t m[kBlocos];
                std::memcpy(m, a.b + ini, n);
                std::memmove(a.b + ini, a.b + ini + n, a.n - ini - n), a.n -= n;
                std::memcpy(b.b + b.n, m, n), b.n += n;
            }
            feito(Ecpy);
            break;
        }
        case 0x67: responder(topo(), 0, 0, 0), aviso(Cmok); break;
        // ---- arquivos
        case 0x70: case 0x71: {
            const uint32_t id = (uint32_t)(c3 & 0xFF) << 16 | c4;
            if (c1 >> 8 == 0x70) {
                if (id == 0xFFFFFF || dir.empty()) {
                    uint8_t s[2048];
                    dados(166, s);
                    if (!std::memcmp(s + 1, "CD001", 5)) ler_dir(be32(s + 162) + 150, be32(s + 170));
                }
                if (id != 0xFFFFFF && id < dir.size() && (dir[id].atrib & 2)) { const Arquivo a = dir[id]; ler_dir(a.fad, a.tam); }
                e.arq_prim = 2;
            } else if (id != 0xFFFFFF) e.arq_prim = std::max<uint32_t>(id, 2);
            feito(Efls);
            break;
        }
        case 0x72: {
            const uint32_t n = dir.size() > e.arq_prim ? std::min<uint32_t>((uint32_t)dir.size() - e.arq_prim, 254) : 0;
            const bool resto = dir.size() <= e.arq_prim + n;
            responder(topo(), (uint16_t)n, (uint16_t)((resto ? 0x0100 : 0) | (e.arq_prim >> 16 & 0xFF)), (uint16_t)e.arq_prim), aviso(Cmok);
            break;
        }
        case 0x73: {
            const uint32_t id = (uint32_t)(c3 & 0xFF) << 16 | c4;
            const auto por = [&](uint8_t* d, uint32_t k) {
                const Arquivo a = k < dir.size() ? dir[k] : Arquivo{};
                p32(d, a.fad), p32(d + 4, a.tam), d[8] = a.unidade, d[9] = a.espaco, d[10] = a.fid, d[11] = a.atrib;
            };
            if (id == 0xFFFFFF) {
                const uint32_t n = dir.size() > e.arq_prim ? std::min<uint32_t>((uint32_t)dir.size() - e.arq_prim, 254) : 0;
                for (uint32_t k = 0; k < n; k++) por(e.buf + 12 * k, e.arq_prim + k);
                preparar(12 * std::max(n, 1u));
            } else {
                if (id >= dir.size()) return rejeitar();
                por(e.buf, id), preparar(12);
            }
            break;
        }
        case 0x74: {
            const uint32_t desl = (uint32_t)(c1 & 0xFF) << 16 | c2, id = (uint32_t)(c3 & 0xFF) << 16 | c4;
            if (part >= kFiltros || id >= dir.size()) return rejeitar();
            const Arquivo& a = dir[id];
            e.disp = (uint8_t)part;
            const uint32_t n = (a.tam + 2047) / 2048;
            e.ini = a.fad + desl, e.fim = a.fad + std::max(n, desl), e.repete = e.max_repete = 0, e.cheio = 0;
            e.f[part].modo |= 0x40, e.f[part].fad = e.ini, e.f[part].n = e.fim - e.ini;
            buscar(t, e.ini, Tocando);
            e.lendo_arq = 1;
            feito(0);
            break;
        }
        case 0x75: e.lendo_arq = 0, e.cheio = 0; if (e.situacao == Tocando || e.situacao == Procurando) e.t_busca = kNada, parar(Pausa); feito(Efls); break;
        // ---- cartão de vídeo: não há
        case 0x90: case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97: case 0x98: case 0x99: case 0x9A: case 0x9B: case 0x9C: case 0x9D: case 0x9E: case 0x9F:
        case 0xA0: case 0xA1: case 0xA2: case 0xAE: case 0xAF: rejeitar(); break;
        case 0xE0:
            if (c2 == 1) { responder(topo(), 0, 0, 0), aviso(Cmok | Mpcm); break; }
            e.autenticado = 1;
            feito(Efls | Csct);
            break;
        case 0xE1: responder(topo(), (uint16_t)(c2 == 1 ? 0 : disco.tem() ? 4 : 0), 0, 0), aviso(Cmok); break;
        case 0xE2: rejeitar(); break;
        default: feito(0); break;
    }
}

}  // namespace rhemu::sat
