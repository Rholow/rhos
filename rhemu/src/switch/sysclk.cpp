// RH-Emu — cliente do serviço "sys:clk" (S6, D-106). Nosso, a partir da interface publicada pelo sys-clk
// (common/include/sysclk/ipc.h, versão 4 da API, licença Beerware).
#include "sysclk.hpp"

#include <switch.h>

namespace rhemu {
namespace {
constexpr u32 kApi = 4;
enum Comando : u32 { Versao = 0, Contexto = 2, Forcar = 8 };
struct ContextoClk {   // SysClkContext da API 4
    u8 ligado;
    u64 jogo;
    u32 perfil, freq[3], freq_real[3], forcada[3], temperatura[3];
    s32 energia[2];
    u32 carga_ram[2];
};
Service srv;

// smGetService espera para sempre por um serviço que não existe: antes, vê se o nome já tem dono.
bool existe(SmServiceName nome) {
    Handle h;
    if (R_FAILED(smRegisterService(&h, nome, false, 1))) return true;
    svcCloseHandle(h);
    smUnregisterService(nome);
    return false;
}
Result forcar(u32 modulo, u32 hz) {
    const struct { u32 modulo, hz; } a = {modulo, hz};
    return serviceDispatchIn(&srv, Forcar, a);
}
}  // namespace

bool SysClk::abrir(std::string& porque) {
    if (aberto_) return true;
    const SmServiceName nome = smEncodeName("sys:clk");
    if (!existe(nome)) return porque = "o sys-clk não está instalado ou não está rodando", false;
    if (R_FAILED(smGetService(&srv, "sys:clk"))) return porque = "o sys-clk não respondeu", false;
    u32 v = 0;
    if (R_FAILED(serviceDispatchOut(&srv, Versao, v)) || v != kApi) {
        serviceClose(&srv);
        return porque = "versão do sys-clk diferente da que o RH-Emu conhece (" + std::to_string(v) + ")", false;
    }
    return aberto_ = true;
}
std::string SysClk::pedir(const std::map<std::string, uint32_t>& mhz) {
    static const char* const nomes[3] = {"cpu", "gpu", "mem"};
    std::string t;
    if (mhz.empty()) {
        if (!aberto_) return {};
        for (u32 k = 0; k < 3; k++) if (nosso_[k]) forcar(k, 0), nosso_[k] = false, t = "clocks devolvidos ao sys-clk";
        return t;
    }
    if (!abrir(t)) return "sem overclock: " + t;
    ContextoClk c = {};
    if (R_FAILED(serviceDispatchOut(&srv, Contexto, c))) return "sem overclock: o sys-clk não respondeu";
    if (!c.ligado) return "sem overclock: o sys-clk está desligado";
    for (u32 k = 0; k < 3; k++) {
        const auto i = mhz.find(nomes[k]);
        if (i == mhz.end() || !i->second) continue;
        if (c.forcada[k] && !nosso_[k]) { t += std::string(" ") + nomes[k] + " (fica o que você fixou no sys-clk)"; continue; }
        if (R_SUCCEEDED(forcar(k, i->second * 1000000u))) nosso_[k] = true, t += std::string(" ") + nomes[k] + " " + std::to_string(i->second) + " MHz";
    }
    return "overclock pedido ao sys-clk:" + t;
}
void SysClk::fechar() {
    if (!aberto_) return;
    pedir({});
    serviceClose(&srv);
    aberto_ = false;
}
}  // namespace rhemu
