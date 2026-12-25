// RH-Emu — cliente do Horizon OC e do sys-clk (D-106, D-117). Nosso, a partir das interfaces publicadas:
//   Horizon OC: Source/hoc-clk/common/include/hocclk/{ipc,clock_manager,config}.h, versão 2 (igual na 2.6.0, 2.6.2 e na main)
//   sys-clk   : common/include/sysclk/{ipc,clock_manager}.h, versão 4
// Os números dos comandos são os mesmos (o Horizon OC nasceu do sys-clk); o contexto é outro e vem por buffer.
#include "clocks.hpp"

#include <cstdio>
#include <cstring>

namespace rhemu {
namespace {
enum Comando : uint32_t { Versao = 0, Contexto = 2, Forcar = 8, Ajustes = 9 };
constexpr uint32_t kApiHoc = 2, kApiSys = 4;

struct ContextoSys {   // SysClkContext da API 4
    uint8_t ligado;
    uint64_t jogo;
    uint32_t perfil, freq[3], freq_real[3], forcada[3], temperatura[3];
    int32_t energia[2];
    uint32_t carga_ram[2];
};
static_assert(sizeof(ContextoSys) == 88);
// Começo do HocClkContext: a parte "stable", que o Horizon OC promete nunca mudar para quem é de fora.
struct ContextoHoc {
    uint32_t freq[5], freq_real[5], forcada[5];
};
constexpr size_t kBufferHoc = 0x1000;       // o contexto tem 0x500 bytes e a lista de ajustes uns 1.500
constexpr size_t kSemLimites = 5;           // HocClkConfigValue_UncappedClocks na lista de ajustes (uint64_t cada um)
constexpr uint32_t kCpuSemLimites = 1581;   // o limite de CPU que os dois serviços usam no portátil do primeiro modelo

const char* const kNomes[3] = {"cpu", "gpu", "mem"};
}  // namespace

bool Clocks::forcar(uint32_t modulo, uint32_t hz) {
    const struct { uint32_t modulo, hz; } a = {modulo, hz};
    return s_.pedir(Forcar, &a, sizeof a, nullptr, 0);
}

bool Clocks::abrir(std::string& porque) {
    if (tipo_ != Tipo::nenhum) return true;
    static const struct { Tipo tipo; const char *servico, *nome; uint32_t api; } quais[] = {
        {Tipo::horizon_oc, "hoc:clk", "Horizon OC", kApiHoc},
        {Tipo::sys_clk, "sys:clk", "sys-clk", kApiSys},
    };
    for (const auto& q : quais) {
        if (!s_.existe(q.servico)) continue;
        const std::string nome = q.nome;
        uint32_t v = 0;
        if (!s_.abrir(q.servico)) {
            porque += (porque.empty() ? "o " : "; o ") + nome + " não respondeu";
        } else if (!s_.pedir(Versao, nullptr, 0, &v, sizeof v) || v != q.api) {
            s_.fechar();
            porque += (porque.empty() ? "versão do " : "; versão do ") + nome + " diferente da que o RH-Emu conhece (" + std::to_string(v) + ")";
        } else {
            tipo_ = q.tipo;
            return true;
        }
    }
    if (porque.empty()) porque = "nem o Horizon OC nem o sys-clk estão rodando";
    return false;
}

bool Clocks::ler_forcadas(uint32_t (&forcada)[3], bool& sem_limites, std::string& porque) {
    sem_limites = false;
    if (tipo_ == Tipo::horizon_oc) {
        alignas(8) uint8_t b[kBufferHoc] = {};
        if (!s_.pedir_buffer(Contexto, b, sizeof b)) return porque = "o Horizon OC não respondeu", false;
        ContextoHoc c;
        std::memcpy(&c, b, sizeof c);
        std::memcpy(forcada, c.forcada, sizeof forcada);
        std::memset(b, 0, sizeof b);
        uint64_t v = 1;   // sem resposta, vale o mais cauteloso
        if (s_.pedir_buffer(Ajustes, b, sizeof b)) std::memcpy(&v, b + kSemLimites * 8, 8);
        sem_limites = v != 0;
    } else {
        ContextoSys c = {};
        if (!s_.pedir(Contexto, nullptr, 0, &c, sizeof c)) return porque = "o sys-clk não respondeu", false;
        if (!c.ligado) return porque = "o sys-clk está desligado", false;
        std::memcpy(forcada, c.forcada, sizeof forcada);
    }
    return true;
}

// v0.4, Prompt 1 (D-231): a marca no cartão diz o que está forçado por nós. Gravada logo depois de forçar, apagada ao
// devolver tudo; se o app for fechado à força, ela fica e a próxima abertura desfaz.
void Clocks::gravar_marca() {
    if (marca_.empty()) return;
    bool algum = false;
    for (const bool n : nosso_) algum |= n;
    if (!algum) {
        std::remove(marca_.c_str());
        return;
    }
    if (std::FILE* f = std::fopen(marca_.c_str(), "wb")) {
        std::fprintf(f, "# RH-Emu: clocks forçados no %s. Se o RH-Emu fechar sem devolver, a próxima abertura desfaz.\n",
                     tipo_ == Tipo::horizon_oc ? "Horizon OC" : "sys-clk");
        for (uint32_t k = 0; k < 3; k++) if (nosso_[k]) std::fprintf(f, "%s %u\n", kNomes[k], ultimo_[k]);
        std::fclose(f);
    }
}

std::string Clocks::desfazer_anterior() {
    if (marca_.empty()) return {};
    std::FILE* f = std::fopen(marca_.c_str(), "rb");
    if (!f) return {};
    uint32_t marcado[3] = {};
    char linha[160];
    while (std::fgets(linha, sizeof linha, f)) {
        char nome[8] = {};
        unsigned v = 0;
        if (linha[0] == '#' || std::sscanf(linha, "%7s %u", nome, &v) != 2) continue;
        for (uint32_t k = 0; k < 3; k++) if (!std::strcmp(nome, kNomes[k])) marcado[k] = v;
    }
    std::fclose(f);
    std::string porque;
    uint32_t forcada[3] = {};
    bool sem_limites = false;
    if (!abrir(porque)) {
        std::remove(marca_.c_str());   // sem o serviço, não há clock forçado
        return "Clock de uma vez anterior: " + porque + "; nada a desfazer";
    }
    if (!ler_forcadas(forcada, sem_limites, porque)) return "Clock de uma vez anterior não desfeito: " + porque + " (tenta de novo na próxima abertura)";
    std::string t;
    for (uint32_t k = 0; k < 3; k++) {
        if (!marcado[k] || !forcada[k]) continue;
        if (forcada[k] != marcado[k]) {
            t += std::string(" ") + kNomes[k] + " (ficou o que foi mudado depois)";
            continue;
        }
        if (forcar(k, 0)) t += std::string(" ") + kNomes[k] + " " + std::to_string(marcado[k] / 1000000u) + " MHz";
    }
    std::remove(marca_.c_str());
    const std::string nome = tipo_ == Tipo::horizon_oc ? "Horizon OC" : "sys-clk";
    return t.empty() ? "Clock de uma vez anterior: nada ficou forçado no " + nome
                     : "Clock que ficou forçado de uma vez anterior (o RH-Emu fechou sem devolver), devolvido ao " + nome + ":" + t;
}

void Clocks::devolver_ja() {
    if (tipo_ == Tipo::nenhum) return;
    for (uint32_t k = 0; k < 3; k++) if (nosso_[k]) forcar(k, 0), nosso_[k] = false;
    if (!marca_.empty()) std::remove(marca_.c_str());
}

std::string Clocks::pedir(const std::map<std::string, uint32_t>& mhz) {
    const auto nome = [&] { return std::string(tipo_ == Tipo::horizon_oc ? "Horizon OC" : "sys-clk"); };
    if (mhz.empty()) {
        if (tipo_ == Tipo::nenhum) return {};
        std::string t;
        for (uint32_t k = 0; k < 3; k++) if (nosso_[k]) forcar(k, 0), nosso_[k] = false, t = "clocks devolvidos ao " + nome();
        gravar_marca();
        return t;
    }
    std::string porque;
    if (!abrir(porque)) return "sem overclock: " + porque;
    uint32_t forcada[3] = {};
    bool sem_limites = false;
    if (!ler_forcadas(forcada, sem_limites, porque)) return "sem overclock: " + porque;
    std::string t;
    for (uint32_t k = 0; k < 3; k++) {
        const auto i = mhz.find(kNomes[k]);
        if (i == mhz.end() || !i->second) continue;
        uint32_t valor = i->second;
        if (forcada[k] && !nosso_[k] && forcada[k] != ultimo_[k]) {
            t += std::string(" ") + kNomes[k] + " (fica o que você fixou no " + nome() + ")";
            continue;
        }
        // Com "Uncapped Clocks" ligado o Horizon OC deixa de segurar o limite de cada modo: aí nós seguramos (D-117).
        if (sem_limites && k == 1) {
            t += " gpu (não mexi: \"Uncapped Clocks\" está ligado no Horizon OC, sem limite no portátil)";
            continue;
        }
        if (sem_limites && k == 0 && valor > kCpuSemLimites) valor = kCpuSemLimites;
        if (!forcar(k, valor * 1000000u)) continue;
        nosso_[k] = true;
        ultimo_[k] = valor * 1000000u;
        t += std::string(" ") + kNomes[k] + " " + std::to_string(valor) + " MHz";
    }
    gravar_marca();
    return "overclock pedido ao " + nome() + ":" + (t.empty() ? " nada" : t);
}

void Clocks::fechar() {
    if (tipo_ == Tipo::nenhum) return;
    pedir({});
    s_.fechar();
    tipo_ = Tipo::nenhum;
}
}  // namespace rhemu
