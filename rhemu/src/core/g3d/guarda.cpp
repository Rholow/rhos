// RH-Emu — o deko3d sem fechar o app (D-371). Ver guarda.hpp. Sem LTO: o --wrap do ligador troca símbolos entre arquivos.
#include "guarda.hpp"

#ifdef __SWITCH__
#include <switch.h>

#include <atomic>
#include <cstdio>
#include <mutex>

#include "rhemu/libretro_core.hpp"

namespace rhemu::g3d {
thread_local GuardaPlaca* guarda_placa = nullptr;
namespace {
std::mutex g_mu;
char g_placa[160] = "";   // o que a placa contou da última falha
std::string g_ultimo;
int g_codigo = 0;
}  // namespace

void anotar_erro_placa(const char* onde) {
    static const char* const kNomes[] = {"nenhum", "falha", "tempo esgotado", "falta de memória", "não existe", "tamanho desalinhado", "dado desalinhado", "pedido errado", "marcas erradas", "estado errado"};
    std::lock_guard<std::mutex> l(g_mu);
    char t[320];
    std::snprintf(t, sizeof t, "%s: %s%s%s", onde, g_codigo >= 0 && g_codigo < 10 ? kNomes[g_codigo] : "erro", g_placa[0] ? "; " : "", g_placa);
    g_ultimo = t, g_codigo = 0, g_placa[0] = 0;
    registrar(kRegistroJa, std::string("ERRO na placa de vídeo (deko3d), ") + t);
}
namespace {
std::atomic<int> g_paradas{0};
}
void deixar_placa_parada() {
    const int n = ++g_paradas;
    registrar(kRegistroJa, "A placa falhou: o que era dela fica parado até o app fechar (" + std::to_string(n) + " de 3), e o desenho segue pelo processador.");
}
bool placa_perdida() { return g_paradas >= 3; }
std::string erro_da_placa() {
    std::lock_guard<std::mutex> l(g_mu);
    return g_ultimo;
}
}  // namespace rhemu::g3d

using namespace rhemu::g3d;

extern "C" {
[[noreturn]] void __real__ZN2dk6detail10RaiseErrorE8DkResult(int r);
[[noreturn, gnu::used]] void __wrap__ZN2dk6detail10RaiseErrorE8DkResult(int r) {
    g_codigo = r;
    if (GuardaPlaca* g = guarda_placa) std::longjmp(g->volta, 1);
    anotar_erro_placa("fora da guarda");   // o app fecha, mas agora o log diz por quê
    __real__ZN2dk6detail10RaiseErrorE8DkResult(r);
}
// O deko3d de release pergunta à placa o que houve e joga a resposta fora.
Result __real_nvGpuChannelGetErrorInfo(NvGpuChannel* c, NvError* e);
[[gnu::used]] Result __wrap_nvGpuChannelGetErrorInfo(NvGpuChannel* c, NvError* e) {
    const Result r = __real_nvGpuChannelGetErrorInfo(c, e);
    if (R_FAILED(r)) return r;
    std::lock_guard<std::mutex> l(g_mu);
    switch (e->type) {
        case 1: std::snprintf(g_placa, sizeof g_placa, "a placa %s o endereço 0x%02x%08x, que não existe (0x%08x)", e->info[3] == 2 ? "gravou" : "leu", e->info[1], e->info[2], e->info[0]); break;
        case 2: std::snprintf(g_placa, sizeof g_placa, "a placa recusou o comando [%04x:%03x] = 0x%08x (0x%08x)", e->info[4], (e->info[1] & 0xFFFF) / 4, e->info[3], e->info[0]); break;
        case 3: std::snprintf(g_placa, sizeof g_placa, "a placa recusou a lista de comandos"); break;
        case 4: std::snprintf(g_placa, sizeof g_placa, "a placa passou do tempo"); break;
        default: std::snprintf(g_placa, sizeof g_placa, "falha %u da placa, sem detalhe", e->type); break;
    }
    return r;
}
}
#endif
