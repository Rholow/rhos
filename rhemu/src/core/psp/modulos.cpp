// RH-Emu — PSP: carregador de ELF/PRX/PBP, ligação das funções importadas, módulos e memória do sistema (S5, D-87).
//
// O EBOOT.BIN e os módulos dos discos comerciais são criptografados ("~PSP"): abrem aqui, só na memória (D-375).
#include <algorithm>

#include "cripto.hpp"
#include "io.hpp"
#include "psp.hpp"
#include "rhemu/util.hpp"

namespace rhemu::psp {

namespace {

struct Segmento { uint32_t tipo, off, vaddr, paddr, filesz, memsz, flags, alinha; };
struct Secao { uint32_t nome, tipo, flags, addr, off, tam, link, info, alinha, ent; };

// Aplica as realocações do PRX: o endereço de cada segmento entra nas instruções e nas tabelas.
class Realocador {
public:
    Realocador(Psp& p, const std::vector<uint32_t>& base) : p_(p), base_(base) {}
    void aplicar(uint32_t tipo, uint32_t onde, uint32_t soma, uint32_t lo_ext = 0, bool tem_lo = false) {
        if (!p_.valido4(onde)) return;
        uint32_t op = p_.r32(onde);
        switch (tipo) {
            case 2: op += soma; break;
            case 4: op = (op & 0xFC000000) | (((op & 0x03FFFFFF) + (soma >> 2)) & 0x03FFFFFF); break;
            case 5: {
                const uint32_t baixo = tem_lo ? lo_ext : 0;
                const uint32_t v = (op << 16) + (uint32_t)(int32_t)(int16_t)baixo + soma;
                op = (op & 0xFFFF0000) | ((v + 0x8000) >> 16);
                break;
            }
            case 1: case 6: op = (op & 0xFFFF0000) | ((op + soma) & 0xFFFF); break;
            default: return;  // 0 e 7 (relativo ao gp): nada a fazer
        }
        p_.w32(onde, op);
    }
    void tipo_a(const uint8_t* d, uint32_t n) {
        const uint32_t k = n / 8;
        std::vector<uint32_t> orig(k);
        const auto ent = [&](uint32_t i, uint32_t& off, uint32_t& info) { std::memcpy(&off, d + 8 * i, 4), std::memcpy(&info, d + 8 * i + 4, 4); };
        const auto seg = [&](uint32_t s) { return s < base_.size() ? base_[s] : 0; };
        for (uint32_t i = 0; i < k; i++) {
            uint32_t off, info;
            ent(i, off, info);
            orig[i] = p_.r32(off + seg(info >> 8 & 0xFF));
        }
        for (uint32_t i = 0; i < k; i++) {
            uint32_t off, info;
            ent(i, off, info);
            uint32_t lo = 0;
            bool tem = false;
            if ((info & 0xFF) == 5)
                for (uint32_t j = i + 1; j < k && !tem; j++) {
                    uint32_t o2, i2;
                    ent(j, o2, i2);
                    if ((i2 & 0xFF) == 6 || (i2 & 0xFF) == 1) lo = orig[j] & 0xFFFF, tem = true;
                }
            aplicar(info & 0xFF, off + seg(info >> 8 & 0xFF), seg(info >> 16 & 0xFF), lo, tem);
        }
    }
    // Formato compacto (0x700000A1): comandos de 16 bits com campos de tamanho variável e duas tabelas.
    void tipo_b(const uint8_t* d, uint32_t n, uint32_t meu) {
        const uint8_t* fim = d + n;
        if (n < 8) return;
        const uint32_t bf = d[2], bt = d[3];
        uint32_t bs = 1;
        while ((1u << bs) < meu) bs++;
        d += 4;
        const uint8_t* tf = d;
        d += tf[0];
        if (d >= fim) return;
        const uint8_t* tt = d;
        d += tt[0];
        uint32_t onde = 0, seg_onde = 0, lo = 0, tipo_ant = ~0u;
        const auto u16 = [&] { const uint32_t v = d[0] | d[1] << 8; return d += 2, v; };
        const auto u32 = [&] { const uint32_t v = u16(); return v | u16() << 16; };
        while (fim - d >= 2) {
            const uint32_t c = u16();
            const uint32_t f = tf[c & ((1u << bf) - 1)], s = c >> bf & ((1u << bs) - 1), t = tt[c >> (bf + bs) & ((1u << bt) - 1)];
            if (!(f & 1)) {
                seg_onde = s;
                if ((f & 6) == 0) onde = c >> (bf + bs);
                else if ((f & 6) == 4 && fim - d >= 4) onde = u32();
                continue;
            }
            const int32_t rel = (int32_t)(int16_t)c >> (bf + bs + bt);
            if ((f & 6) == 0) onde += (uint32_t)rel;
            else if ((f & 6) == 2 && fim - d >= 2) onde += (uint32_t)rel << 16 | u16();
            else if ((f & 6) == 4 && fim - d >= 4) onde = u32();
            if (s >= base_.size() || seg_onde >= base_.size()) continue;
            if ((f & 0x38) == 0) lo = 0;
            else if ((f & 0x38) == 8) lo = tipo_ant != 4 ? 0 : lo;
            else if ((f & 0x38) == 0x10 && fim - d >= 2) lo = u16();
            tipo_ant = t;
            const uint32_t e = onde + base_[seg_onde], soma = base_[s];
            switch (t) {
                case 1: case 5: aplicar(6, e, soma); break;
                case 2: aplicar(2, e, soma); break;
                case 3: aplicar(4, e, soma); break;
                case 4: aplicar(5, e, soma, lo, true); break;
                case 6: case 7: {  // j e jal
                    const uint32_t alvo = ((p_.r32(e) & 0x03FFFFFF) + (soma >> 2)) & 0x03FFFFFF;
                    p_.w32(e, (t == 6 ? 0x08000000u : 0x0C000000u) | alvo);
                    break;
                }
            }
        }
    }

private:
    Psp& p_;
    const std::vector<uint32_t>& base_;
};

}  // namespace

std::vector<uint8_t> Psp::desembrulhar(const std::vector<uint8_t>& d, std::string& erro) {
    if (d.size() >= 0x28 && !std::memcmp(d.data(), "\0PBP", 4)) {
        uint32_t o[8];
        std::memcpy(o, d.data() + 8, 32);
        if (o[6] >= d.size() || o[7] > d.size() || o[7] < o[6]) return erro = "PBP cortado", std::vector<uint8_t>{};
        return desembrulhar({d.begin() + o[6], d.begin() + o[7]}, erro);
    }
    if (d.size() >= 4 && (!std::memcmp(d.data(), "~PSP", 4) || !std::memcmp(d.data(), "~SCE", 4))) return abrir_psp(d, erro);
    if (d.size() < 52 || std::memcmp(d.data(), "\x7f" "ELF", 4)) return erro = "não é um programa de PSP (ELF, PRX ou PBP)", std::vector<uint8_t>{};
    return d;
}

Modulo* Psp::carregar_modulo(const std::vector<uint8_t>& d, const std::string& nome, std::string& erro) {
    const auto u32 = [&](size_t o) { uint32_t v = 0; if (o + 4 <= d.size()) std::memcpy(&v, d.data() + o, 4); return v; };
    const auto u16 = [&](size_t o) { uint16_t v = 0; if (o + 2 <= d.size()) std::memcpy(&v, d.data() + o, 2); return v; };
    const uint32_t entrada = u32(24), po = u32(28), so = u32(32), np = u16(44), ns = u16(48), snome = u16(50);
    const bool prx = u16(16) != 2;
    std::vector<Segmento> segs(np);
    for (uint32_t i = 0; i < np; i++) {
        if (po + 32 * (i + 1) > d.size()) return erro = "ELF cortado", nullptr;
        std::memcpy(&segs[i], d.data() + po + 32 * i, 32);
    }
    std::vector<Secao> secs(ns);
    for (uint32_t i = 0; i < ns; i++)
        if (so + 40 * (i + 1) <= d.size()) std::memcpy(&secs[i], d.data() + so + 40 * i, 40);
    uint32_t menor = ~0u, maior = 0;
    for (const Segmento& s : segs)
        if (s.tipo == 1 && s.memsz) menor = std::min(menor, s.vaddr), maior = std::max(maior, s.vaddr + s.memsz);
    if (maior <= menor || maior - menor > kRam) return erro = "ELF sem segmentos", nullptr;
    uint32_t base = 0;
    if (prx) {
        base = part_usuario.alocar(maior, false, nome);
    } else if (!part_usuario.alocar(maior - menor, false, nome, 256, menor)) {
        base = ~0u;
    }
    if (!base && prx) base = ~0u;
    if (base == ~0u) return erro = "sem memória para o módulo", nullptr;

    Modulo* m = novo<Modulo>(ObjModulo, nome);
    m->bloco = (int)(prx ? base : menor & ~255u);
    m->base = base + (prx ? 0 : menor), m->tam = maior - (prx ? 0 : menor);
    std::vector<uint32_t> bases(np, base);
    for (uint32_t i = 0; i < np; i++) {
        const Segmento& s = segs[i];
        if (s.tipo != 1) continue;
        bases[i] = base + s.vaddr;
        uint8_t* alvo = ptr(base + s.vaddr, s.memsz);
        if (!alvo || (uint64_t)s.off + s.filesz > d.size() || s.filesz > s.memsz) {
            erro = "segmento fora da memória";
            return nullptr;
        }
        std::memcpy(alvo, d.data() + s.off, s.filesz);
        std::memset(alvo + s.filesz, 0, s.memsz - s.filesz);
        if (m->nseg < 4) m->seg_ini[m->nseg] = base + s.vaddr, m->seg_tam[m->nseg++] = s.memsz;
        m->bss += s.memsz - s.filesz;
    }
    if (prx) {
        Realocador r(*this, bases);
        bool por_secao = false;
        for (const Secao& s : secs)
            if (s.tipo == 0x700000A0 && (uint64_t)s.off + s.tam <= d.size()) r.tipo_a(d.data() + s.off, s.tam), por_secao = true;
        for (uint32_t i = 0; i < np && !por_secao; i++) {
            const Segmento& s = segs[i];
            if ((uint64_t)s.off + s.filesz > d.size()) continue;
            if (s.tipo == 0x700000A0) r.tipo_a(d.data() + s.off, s.filesz);
            if (s.tipo == 0x700000A1) r.tipo_b(d.data() + s.off, s.filesz, i);
        }
    }
    mudou(m->base, m->tam);
    m->texto = m->base;
    for (const Secao& s : secs) {
        if (snome < ns && secs[snome].off + s.nome < d.size()) {
            const std::string n = reinterpret_cast<const char*>(d.data() + secs[snome].off + s.nome);
            if (n == ".text") m->texto = base + s.addr, m->tam_texto = s.tam;
            if (n == ".data") m->dados = s.tam;
            if (n == ".bss") m->bss = s.tam;
        }
    }
    m->entrada = entrada == ~0u ? 0 : base + entrada;
    m->inicio = entrada == ~0u ? 0 : m->entrada;

    // Informações do módulo: o endereço físico do primeiro segmento aponta para elas no arquivo.
    uint32_t info = 0;
    if (np) info = base + segs[0].vaddr + ((segs[0].paddr & 0x7FFFFFFF) - segs[0].off);
    // Prompt 9B (D-187): num ELF fixo (EXEC, os EBOOT antigos do SDK, como o cube.pbp) o endereço físico é o próprio
    // endereço do segmento, e as informações ficam na seção .rodata.sceModuleInfo. Sem isto as funções importadas não
    // eram ligadas e o programa parava nos primeiros blocos: a tela ficava preta.
    if (!prx && snome < ns)
        for (const Secao& s : secs)
            if (secs[snome].off + s.nome < d.size() &&
                !std::strcmp(reinterpret_cast<const char*>(d.data() + secs[snome].off + s.nome), ".rodata.sceModuleInfo"))
                info = s.addr;
    if (!valido4(info, 52)) return m;
    m->info_attr = r16(info);
    m->versao[0] = r8(info + 2), m->versao[1] = r8(info + 3);
    m->nome = txt(info + 4, 28);
    m->gp = r32(info + 32);
    const uint32_t exp = r32(info + 36), exp_fim = r32(info + 40), imp = r32(info + 44), imp_fim = r32(info + 48);
    for (uint32_t e = exp; e + 16 <= exp_fim;) {
        const uint32_t pn = r32(e), n = r8(e + 8), nv = r8(e + 9), nf = r16(e + 10), tab = r32(e + 12);
        const std::string lib = pn ? txt(pn, 64) : "";
        for (uint32_t i = 0; i < nf + nv; i++) {
            const uint32_t nid = r32(tab + 4 * i), alvo = r32(tab + 4 * (nf + nv + i));
            if (!pn && i < nf) {
                if (nid == 0xD632ACDB) m->inicio = alvo;
                if (nid == 0xCEE8593C) m->parar = alvo;
            } else if (!pn && nid == 0x0F7C276C) {
                const uint32_t k = r32(alvo);
                if (k >= 1) m->prio = r32(alvo + 4);
                if (k >= 2) m->pilha = r32(alvo + 8);
                if (k >= 3) m->attr_thread = r32(alvo + 12);
            } else if (pn && i < nf) {
                exportados[{lib, nid}] = alvo;
            }
        }
        if (!n) break;
        e += 4 * n;
    }
    for (uint32_t e = imp; e + 20 <= imp_fim;) {
        const std::string lib = txt(r32(e), 64);
        const uint32_t n = r8(e + 8), nf = r16(e + 10), nids = r32(e + 12), stubs = r32(e + 16);
        for (uint32_t i = 0; i < nf; i++) sem_dono.push_back({lib, r32(nids + 4 * i), stubs + 8 * i});
        if (!n) break;
        e += 4 * n;
    }
    // Liga o que já tem dono, inclusive importações antigas que este módulo resolve.
    for (size_t i = 0; i < sem_dono.size();) {
        const Pendente q = sem_dono[i];
        const auto dono = exportados.find({q.lib, q.nid});
        int k = achar_funcao(q.lib, q.nid);
        if (dono != exportados.end() && k < 0) {
            w32(q.stub, 0x08000000 | (dono->second >> 2 & 0x03FFFFFF)), w32(q.stub + 4, 0);
            mudou(q.stub, 8);
            sem_dono.erase(sem_dono.begin() + (long)i);
            continue;
        }
        if (k < 0)
            for (size_t j = funcoes.size(); j-- > 0 && k < 0;)
                if (!funcoes[j].f && funcoes[j].nid == q.nid && funcoes[j].lib == q.lib) k = (int)j;
        if (k < 0) {
            k = (int)funcoes.size();
            funcoes.push_back({q.lib, nullptr, q.nid});
        }
        w32(q.stub, 0x03E00008), w32(q.stub + 4, (uint32_t)k << 6 | 0x0C);
        mudou(q.stub, 8);
        if (funcoes[(size_t)k].f) sem_dono.erase(sem_dono.begin() + (long)i);
        else i++;
    }
    return m;
}

bool Psp::iniciar_jogo(const std::vector<uint8_t>& arquivo, const std::string& caminho, std::string& erro) {
    const std::vector<uint8_t> d = desembrulhar(arquivo, erro);
    if (d.empty()) return false;
    argv0 = caminho;
    Modulo* m = carregar_modulo(d, "jogo", erro);
    if (!m) return false;
    if (!m->inicio) return erro = "o programa não tem início", false;
    c.ctx.regs[28] = m->gp;
    uint32_t e = 0;
    const int id = criar_thread("root", m->inicio, (int)(m->prio >= 8 && m->prio <= 0x77 ? m->prio : 0x20), m->pilha, m->attr_thread & 0xF8F060FF, 0, e);
    if (!id) return erro = "sem memória para a pilha", false;
    Thread* th = thread(id);
    th->gp = m->gp, th->modulo = m->uid;
    m->estado = 1;
    // Os argumentos passam por um canto da memória do sistema e vão para a pilha da thread.
    w_txt(0x08000200, caminho, 0x100);
    iniciar_thread(*th, (uint32_t)caminho.size() + 1, 0x08000200);
    t = 0;
    return true;
}

namespace {

// ------------------------------------------------------------------ memória do sistema
uint32_t novo_bloco(Psp& p, int part, const std::string& nome, uint32_t tipo, uint32_t tam, uint32_t e) {
    Alocador& al = *p.particao(part);
    uint32_t r = 0;
    if (tam <= al.fim - al.ini) r = al.alocar(tam, tipo == 1 || tipo == 4, nome, tipo >= 3 ? e : 256, tipo == 2 ? std::max(e, 1u) : 0);
    if (!r) return ErrSemBloco;
    BlocoMem* b = p.novo<BlocoMem>(ObjBloco, nome);
    b->ini = r, b->part = part;
    return (uint32_t)b->uid;
}
void solta_bloco(Psp& p, uint32_t erro) {
    BlocoMem* b = p.pega<BlocoMem>(p.s(0), ObjBloco);
    if (!b) return p.ret(erro);
    p.particao(b->part)->soltar(b->ini);
    p.apagar(b->uid);
    p.ret(0);
}
void sdk(Psp& p) { p.versao_sdk = p.a(0), p.ret(0); }

const Funcao kMemoria[] = {
    {"sceKernelMaxFreeMemSize", [](Psp& p) { p.ret(p.part_usuario.maior()); }},
    {"sceKernelTotalFreeMemSize", [](Psp& p) { p.ret(p.part_usuario.livre()); }},
    {"sceKernelDevkitVersion", [](Psp& p) { p.ret(0x06060010); }},
    {"sceKernelAllocPartitionMemory", [](Psp& p) {
        const int part = p.s(0);
        const uint32_t tipo = p.a(2), tam = p.a(3), e = p.a(4);
        if (!p.a(1)) return p.ret(ErrGeral);
        if (!tam) return p.ret(ErrSemBloco);
        if (part < 1 || part > 6) return p.ret(ErrArgumento);
        if (!p.particao(part)) return p.ret(ErrParticao);
        if (tipo > 4) return p.ret(ErrTipoBloco);
        if (tipo >= 3 && (!e || (e & (e - 1)))) return p.ret(ErrAlinhamento);
        p.ret(novo_bloco(p, part, p.txt(p.a(1), 32), tipo, tam, e));
    }},
    {"sceKernelFreePartitionMemory", [](Psp& p) { solta_bloco(p, ErrUidDesconhecido); }},
    {"sceKernelGetBlockHeadAddr", [](Psp& p) {
        BlocoMem* b = p.pega<BlocoMem>(p.s(0), ObjBloco);
        p.ret(b ? b->ini : 0);
    }},
    {"sceKernelAllocMemoryBlock", [](Psp& p) {
        const uint32_t op = p.a(3);
        if (!p.a(0)) return p.ret(ErrGeral);
        if (op && p.r32(op) != 4) return p.ret(ErrArgumento);
        if (p.a(1) > 1) return p.ret(ErrTipoBloco);
        if (!p.a(2)) return p.ret(ErrSemBloco);
        p.ret(novo_bloco(p, 2, p.txt(p.a(0), 32), p.a(1), p.a(2), 0));
    }, 0, 0xFE707FDF},
    {"sceKernelFreeMemoryBlock", [](Psp& p) { solta_bloco(p, ErrUidDesconhecido); }, 0, 0x50F61D8A},
    {"sceKernelGetMemoryBlockPtr", [](Psp& p) {
        BlocoMem* b = p.pega<BlocoMem>(p.s(0), ObjBloco);
        if (!b) return p.ret(ErrUidDesconhecido);
        p.w32(p.a(1), b->ini);
        p.ret(0);
    }, 0, 0xDB83A952},
    {"sceKernelQueryMemoryInfo", [](Psp& p) {
        const uint32_t e0 = p.a(0), pp = p.a(1), pb = p.a(2), e = e0 & 0x1FFFFFFF;
        if ((pp >> 31) || (pb >> 31)) return p.ret(ErrPermissao);
        if ((e0 >> 31) && pb) return p.ret(ErrPermissao);
        if (e < 0x08000000 || e >= 0x0A000000) return p.ret(ErrEndereco);
        const uint32_t part = e < 0x08300000 ? 1 : e < 0x08400000 ? 4 : e < 0x08800000 ? 5 : 2;
        if (pb) {
            const Alocador* al = p.particao((int)part);
            uint32_t uid = 0;
            bool achou = false;
            if (al && e == e0)
                for (const auto& b : al->blocos)
                    if (e >= b.ini && e - b.ini < b.tam) {
                        for (auto& [id, o] : p.objetos)
                            if (o->tipo == ObjBloco && static_cast<BlocoMem*>(o.get())->ini == b.ini) uid = (uint32_t)id;
                        for (auto& [id, o] : p.objetos)
                            if (o->tipo == ObjModulo && (uint32_t)static_cast<Modulo*>(o.get())->bloco == b.ini) return p.ret(ErrPermissao);
                        if (!uid) uid = b.ini >> 4;
                        achou = true;
                    }
            if (!achou) return p.ret(ErrUidDesconhecido);
            p.w32(pb, uid);
        }
        if (pp) p.w32(pp, part);
        p.ret(0);
    }},
    {"sceKernelSetCompiledSdkVersion", sdk, 0, 0x7591C7DB},
    {"sceKernelSetCompiledSdkVersion370", sdk, 0, 0x342061E5},
    {"sceKernelSetCompiledSdkVersion380_390", sdk, 0, 0x315AD3A0},
    {"sceKernelSetCompiledSdkVersion395", sdk, 0, 0xEBD5C3E6},
    {"sceKernelSetCompiledSdkVersion401_402", sdk, 0, 0x91DE343C},
    {"sceKernelSetCompiledSdkVersion500_505", sdk, 0, 0x057E7380},
    {"sceKernelSetCompiledSdkVersion507", sdk, 0, 0x7893F79A},
    {"sceKernelSetCompiledSdkVersion600_602", sdk, 0, 0x35669D4C},
    {"sceKernelSetCompiledSdkVersion603_605", sdk, 0, 0x1B4217BC},
    {"sceKernelSetCompiledSdkVersion606", sdk, 0, 0x358CA1BB},
    {"sceKernelGetCompiledSdkVersion", [](Psp& p) { p.ret(p.versao_sdk); }, 0, 0xFC114573},
    {"sceKernelSetCompilerVersion", [](Psp& p) { p.versao_compilador = p.a(0), p.ret(0); }, 0, 0xF77D77CB},
    {"sceKernelPrintf", [](Psp& p) { p.ret(0); }, 0, 0x13A5ABEF},
};

// ------------------------------------------------------------------ módulos
// Módulos do firmware que o HLE atende: carregar é só responder que deu certo.
bool do_sistema(const std::string& caminho, const std::string& nome) {
    if (caminho.rfind("flash0:", 0) == 0) return true;
    // Os nomes mudam de maiúscula para minúscula de um jogo para outro.
    const auto igual = [&](const char* n) {
        return nome.size() == std::strlen(n) && std::equal(nome.begin(), nome.end(), n, [](char a, char b) { return std::tolower((unsigned char)a) == std::tolower((unsigned char)b); });
    };
    static const char* k[] = {"sceATRAC3plus_Library", "sceFont_Library", "sceMpeg_library", "SceFont_Library_Module", "sceMp3_Library", "sceNetApctl_Library",
                              "sceNetAdhoc_Library", "sceNetAdhocctl_Library", "sceNetAdhocMatching_Library", "sceNetAdhocDownload_Library", "sceNetIfhandle_Service",
                              "sceNetInet_Library", "sceNetResolver_Library", "sceNet_Library", "scePsmf_library", "scePsmfP_library", "sceSAScore", "sceCcc_Library",
                              "sceHttp_Library", "sceSsl_Module", "sceParseHttp_Library", "sceParseUri_Library", "sceMp4_Library", "sceAAC_Library", "sceVshCommonUtil_Module",
                              "sceDeflt", "sceG729_Library", "sceMemab", "sceHeap", "sceATRAC3plus", "sceAdler", "sceSircs_IrDA_Driver", "sceMD5", "sceSHA256", "sceVaudio",
                              "sceVideocodec_Driver", "sceAudiocodec_Driver", "sceMpegVsh_library", "sceMgr_Driver", "sceChnnlsv", "sceNp", "sceNpAuth", "sceNpService",
                              "sceP3da_Library", "sceGameUpdate_Library", "sceUsbCam_Driver", "sceUsbMic_Driver", "sceUSBGps_Driver", "sceMpegbase_Driver",
                              // Desde que os módulos do disco abrem (D-375), a lista precisa de todos os que são do firmware.
                              "sceNetAdhocDiscover_Library", "sceNetApDialogDummy_Library", "sceNetAdhocAuth_Service", "sceAvcodec_driver", "sceAudiocodec",
                              "sceVideocodec", "sceMpegbase", "scePsmfPlayer", "mp4msv_module", "SceParseHTTPheader_Library", "SceParseURI_Library",
                              "sceDEFLATE_Library", "sceADLER32_Library", "sceMD5_Library", "sceSHA256_Library", "sceMT19937_Library", "sceSfmt19937_Library",
                              "sceHeap_Library", "sceJpeg", "sceJpeg_Library", "sceNpDrm", "sceNpCommerce2", "sceNpMatching2", "sceNpInstall_Driver",
                              "sceDNASCore_Library", "sceDNAS_Library", "sceOpenPSID_Service", "sceMemab_Library", "sceUsb_Driver", "sceUsbPspcm_Driver",
                              "sceUsbStorBoot_Driver", "sceUsbAcc_Driver", "sceLFatFs_Updater_Driver"};
    for (const char* n : k)
        if (igual(n)) return true;
    return false;
}
void carregar_por_caminho(Psp& p, const std::string& caminho) {
    p.gastar_us(500);
    if (caminho.rfind("flash0:", 0) == 0) {
        Modulo* m = p.novo<Modulo>(ObjModulo, caminho.substr(caminho.rfind('/') + 1));
        m->nomod = 1;
        return p.ret((uint32_t)m->uid);
    }
    std::vector<uint8_t> d;
    const uint32_t e = p.io->ler_tudo(p, caminho, d);
    if (e) return p.ret(e == ErrNoEnt ? (uint32_t)ErrNoEnt : e);
    std::string erro, n;
    if (e_psp(d)) {
        n = nome_psp(d);
        if (do_sistema(caminho, n) || do_nucleo_psp(d)) {  // biblioteca do firmware: o HLE já atende
            Modulo* m = p.novo<Modulo>(ObjModulo, n);
            m->nomod = 1;
            return p.ret((uint32_t)m->uid);
        }
    }
    const std::vector<uint8_t> x = p.desembrulhar(d, erro);
    if (x.empty() && !n.empty()) {  // o jogo segue sem o módulo, e o log diz por quê
        anotar("PSP: o módulo %s (%s) não abriu: %s", caminho.c_str(), n.c_str(), erro.c_str());
        Modulo* m = p.novo<Modulo>(ObjModulo, n);
        m->nomod = 2;
        return p.ret((uint32_t)m->uid);
    }
    if (x.empty()) return p.ret(ErrTipoPrx);
    Modulo* m = p.carregar_modulo(x, "modulo", erro);
    if (!m) return p.ret(ErrMemoria);
    if (do_sistema(caminho, m->nome)) m->nomod = 1;
    p.ret((uint32_t)m->uid);
}
// Cria a thread de module_start/module_stop e faz quem chamou esperar por ela.
void rodar_do_modulo(Psp& p, Modulo& m, bool parar, uint32_t tam, uint32_t arg, uint32_t pont) {
    const uint32_t func = parar ? m.parar : m.inicio;
    if (m.nomod || !func || func == ~0u) {
        if (p.valido4(pont)) p.w32(pont, 0);
        m.estado = parar ? 2 : 1;
        return p.ret(parar ? 0 : (uint32_t)m.uid);
    }
    uint32_t e = 0;
    const int prio = m.prio >= 8 && m.prio <= 0x77 ? (int)m.prio : 0x20;
    const int id = p.criar_thread(m.nome, func, prio, m.pilha, m.attr_thread & 0xF8F060FF, 0, e);
    if (!id) return p.ret(e);
    Thread* th = p.thread(id);
    th->gp = m.gp, th->modulo = m.uid;
    m.thread_inicio = id, m.esperando = p.atual, m.pont_status = pont, m.parando = parar;
    p.ret(0);
    p.esperar(EspModulo, 0);
    p.iniciar_thread(*th, tam, arg);
}
const Funcao kModulos[] = {
    {"sceKernelLoadModule", [](Psp& p) {
        if (!p.a(0)) return p.ret(ErrEndereco);
        carregar_por_caminho(p, p.txt(p.a(0)));
    }},
    {"sceKernelLoadModuleBufferUsbWlan", [](Psp& p) { p.ret(ErrModulo); }},
    {"sceKernelLoadModuleByID", [](Psp& p) {
        std::vector<uint8_t> d;
        std::string erro;
        if (!p.io->ler_aberto(p, p.s(0), d)) return p.ret(ErrBadf);
        if (e_psp(d))
            if (const std::string n = nome_psp(d); do_sistema("", n) || do_nucleo_psp(d)) {
                Modulo* m = p.novo<Modulo>(ObjModulo, n);
                m->nomod = 1;
                return p.ret((uint32_t)m->uid);
            }
        const std::vector<uint8_t> x = p.desembrulhar(d, erro);
        if (x.empty()) {
            anotar("PSP: um módulo do jogo não abriu: %s", erro.c_str());
            Modulo* m = p.novo<Modulo>(ObjModulo, "modulo");
            m->nomod = 2;
            return p.ret((uint32_t)m->uid);
        }
        Modulo* m = p.carregar_modulo(x, "modulo", erro);
        p.ret(m ? (uint32_t)m->uid : (uint32_t)ErrMemoria);
    }},
    {"sceKernelStartModule", [](Psp& p) {
        Modulo* m = p.pega<Modulo>(p.s(0), ObjModulo);
        if (!m) return p.ret(ErrModulo);
        if (m->estado == 1) return p.ret(ErrJaIniciado);
        const uint32_t op = p.a(4);
        if (p.valido4(op, 20) && p.r32(op) >= 20) {
            if (p.r32(op + 8)) m->pilha = p.r32(op + 8);
            if (p.r32(op + 12)) m->prio = p.r32(op + 12);
            if (p.r32(op + 16)) m->attr_thread = p.r32(op + 16);
        }
        rodar_do_modulo(p, *m, false, p.a(1), p.a(2), p.a(3));
    }, NI | ND},
    {"sceKernelStopModule", [](Psp& p) {
        Modulo* m = p.pega<Modulo>(p.s(0), ObjModulo);
        if (!m) return p.ret(ErrModulo);
        if (m->estado == 0) return p.ret(ErrNaoIniciado);
        if (m->estado == 2) return p.ret(ErrJaParado);
        rodar_do_modulo(p, *m, true, p.a(1), p.a(2), p.a(3));
    }, NI | ND},
    {"sceKernelUnloadModule", [](Psp& p) {
        Modulo* m = p.pega<Modulo>(p.s(0), ObjModulo);
        if (!m) return p.ret(ErrModulo);
        if (m->estado == 1) return p.ret(ErrNaoParado);
        const int id = m->uid;
        if (m->bloco) p.part_usuario.soltar((uint32_t)m->bloco);
        for (auto it = p.exportados.begin(); it != p.exportados.end();)
            it = it->second - m->base < m->tam ? p.exportados.erase(it) : std::next(it);
        p.apagar(id);
        p.ret((uint32_t)id);
    }},
    {"sceKernelStopUnloadSelfModule", [](Psp& p) { p.ret(0), p.eu() ? p.fim_da_thread(*p.eu(), 0, true) : void(); }},
    {"sceKernelSelfStopUnloadModule", [](Psp& p) { p.ret(0), p.eu() ? p.fim_da_thread(*p.eu(), p.a(0), true) : void(); }},
    {"sceKernelStopUnloadSelfModuleWithStatus", [](Psp& p) { p.ret(0), p.eu() ? p.fim_da_thread(*p.eu(), p.a(0), true) : void(); }},
    {"sceKernelGetModuleId", [](Psp& p) { p.ret(p.eu() ? (uint32_t)p.eu()->modulo : (uint32_t)ErrContexto); }},
    {"sceKernelGetModuleIdByAddress", [](Psp& p) {
        for (auto& [id, o] : p.objetos)
            if (o->tipo == ObjModulo)
                if (const auto* m = static_cast<Modulo*>(o.get()); p.a(0) - m->base < m->tam) return p.ret((uint32_t)id);
        p.ret(ErrModulo);
    }},
    {"sceKernelGetModuleIdList", [](Psp& p) {
        uint32_t n = 0;
        for (auto& [id, o] : p.objetos)
            if (o->tipo == ObjModulo) {
                if (4 * n + 4 <= p.a(1)) p.w32(p.a(0) + 4 * n, (uint32_t)id);
                n++;
            }
        p.w32(p.a(2), n);
        p.ret(0);
    }},
    {"sceKernelQueryModuleInfo", [](Psp& p) {
        Modulo* m = p.pega<Modulo>(p.s(0), ObjModulo);
        const uint32_t e = p.a(1);
        if (!m) return p.ret(ErrModulo);
        if (!p.valido4(e, 96)) return p.ret(ErrEndereco);
        const uint32_t tam = p.r32(e);
        p.w8(e + 4, (uint8_t)m->nseg);
        for (int i = 0; i < 4; i++) p.w32(e + 8 + 4 * i, m->seg_ini[i]), p.w32(e + 24 + 4 * i, m->seg_tam[i]);
        p.w32(e + 40, m->entrada), p.w32(e + 44, m->gp), p.w32(e + 48, m->texto), p.w32(e + 52, m->tam_texto), p.w32(e + 56, m->dados), p.w32(e + 60, m->bss);
        if (tam == 96) p.w16(e + 64, (uint16_t)m->info_attr), p.w8(e + 66, m->versao[0]), p.w8(e + 67, m->versao[1]), p.w_txt(e + 68, m->nome, 28);
        p.ret(0);
    }},
};

const Funcao kExec[] = {
    {"sceKernelExitGame", [](Psp& p) { p.saiu = true, p.ret(0); }},
    {"sceKernelExitGameWithStatus", [](Psp& p) { p.saiu = true, p.ret(0); }},
    {"sceKernelRegisterExitCallback", [](Psp& p) {
        if (!p.pega<Callback>(p.s(0), ObjCallback)) return p.ret(p.versao_sdk > 0x03090500 ? (uint32_t)ErrArgumento : 0);
        p.ret(0);
    }},
    {"sceKernelLoadExec", [](Psp& p) {
        std::vector<uint8_t> d;
        const std::string cam = p.txt(p.a(0));
        if (const uint32_t e = p.io->ler_tudo(p, cam, d)) return p.ret(e);
        std::string arg = cam;
        if (const uint32_t op = p.a(1); p.valido4(op, 16)) {
            const uint32_t n = p.r32(op + 4), q = p.r32(op + 8);
            if (const uint8_t* b = n && n < 256 ? p.ptr(q, n) : nullptr) arg.assign(b, b + n), arg.resize(std::strlen(arg.c_str()));
        }
        p.trocar_por = std::move(d), p.trocar_arg = arg;
        p.saiu = true;
        p.ret(0);
    }},
};

}  // namespace

void registrar_sistema_geral(Psp& p);

void registrar_sistema(Psp& p) {
    PSP_FUNCS(p, "SysMemUserForUser", kMemoria);
    PSP_FUNCS(p, "ModuleMgrForUser", kModulos);
    PSP_FUNCS(p, "LoadExecForUser", kExec);
    registrar_sistema_geral(p);
}

}  // namespace rhemu::psp
