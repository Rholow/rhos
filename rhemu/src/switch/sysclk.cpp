// RH-Emu — conversa com os serviços "hoc:clk" e "sys:clk" pela libnx, como os clientes publicados por eles
// (Source/hoc-clk/common/src/client/ipc.c e common/src/client/ipc.c).
#define NX_SERVICE_ASSUME_NON_DOMAIN
#include "sysclk.hpp"

namespace rhemu {

// smGetService espera para sempre por um serviço que não existe: antes, vê se o nome já tem dono.
bool ServicoClkLibnx::existe(const char* nome) {
    const SmServiceName n = smEncodeName(nome);
    Handle h;
    if (R_FAILED(smRegisterService(&h, n, false, 1))) return true;
    svcCloseHandle(h);
    smUnregisterService(n);
    return false;
}
bool ServicoClkLibnx::abrir(const char* nome) { return R_SUCCEEDED(smGetService(&srv_, nome)); }
void ServicoClkLibnx::fechar() { serviceClose(&srv_); }
bool ServicoClkLibnx::pedir(uint32_t comando, const void* entra, size_t te, void* sai, size_t ts) {
    SfDispatchParams p = {};
    return R_SUCCEEDED(serviceDispatchImpl(&srv_, comando, entra, (u32)te, sai, (u32)ts, p));
}
bool ServicoClkLibnx::pedir_buffer(uint32_t comando, void* sai, size_t ts) {
    SfDispatchParams p = {};
    p.buffer_attrs.attr0 = SfBufferAttr_HipcAutoSelect | SfBufferAttr_Out;
    p.buffers[0] = {sai, ts};
    return R_SUCCEEDED(serviceDispatchImpl(&srv_, comando, nullptr, 0, nullptr, 0, p));
}

}  // namespace rhemu
