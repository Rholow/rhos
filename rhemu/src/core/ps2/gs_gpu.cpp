// RH-Emu — o GS do PS2 pela placa de vídeo do Switch (S6, D-104), com o deko3d da libnx. O gs.comp já vem compilado pelo
// UAM (no CMake do alvo switch): nada é compilado durante o jogo.
#include "gs_gpu.hpp"

#ifdef __SWITCH__
#include <deko3d.h>

#include "rhemu/util.hpp"

extern const unsigned char kGsComp[];
extern const unsigned kGsCompTam;

namespace rhemu::ps2 {
namespace {
constexpr uint32_t arredonda(uint32_t v, uint32_t a) { return (v + a - 1) / a * a; }

class DekoGs final : public PlacaGs {
public:
    ~DekoGs() override {
        if (travada_) return;   // a placa não respondeu: esperar por ela travaria o app
        if (fila_) dkQueueWaitIdle(fila_), dkQueueDestroy(fila_);
        for (Fatia& f : f_) {
            if (f.cmd) dkCmdBufDestroy(f.cmd);
            for (DkMemBlock m : f.mem) if (m) dkMemBlockDestroy(m);
            if (f.mem_cmd) dkMemBlockDestroy(f.mem_cmd);
        }
        if (vram_) dkMemBlockDestroy(vram_);
        if (mem_cod_) dkMemBlockDestroy(mem_cod_);
        if (dev_) dkDeviceDestroy(dev_);
    }
    bool abrir() {
        DkDeviceMaker md;
        dkDeviceMakerDefaults(&md);
        md.userData = this;
        md.cbDebug = [](void* u, const char*, DkResult r, const char*) { if (r != DkResult_Success) static_cast<DekoGs*>(u)->erro_ = true; };
        if (!(dev_ = dkDeviceCreate(&md)) || erro_) return false;
        if (!(vram_ = memoria(kVram, DkMemBlockFlags_CpuCached | DkMemBlockFlags_GpuCached))) return false;
        std::memset(dkMemBlockGetCpuAddr(vram_), 0, kVram);
        dkMemBlockFlushCpuCache(vram_, 0, kVram);
        if (!(mem_cod_ = memoria(kGsCompTam + DK_SHADER_CODE_UNUSABLE_SIZE, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code))) return false;
        std::memcpy(dkMemBlockGetCpuAddr(mem_cod_), kGsComp, kGsCompTam);
        DkShaderMaker ms;
        dkShaderMakerDefaults(&ms, mem_cod_, 0);
        dkShaderInitialize(&shader_, &ms);
        if (erro_ || !dkShaderIsValid(&shader_) || dkShaderGetStage(&shader_) != DkStage_Compute) return false;
        for (Fatia& f : f_) {
            for (int k = BgEstados; k < kBlocosGs; k++) if (!(f.mem[k] = memoria(kPalavrasGs[k] * 4, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached))) return false;
            if (!(f.mem_cmd = memoria(kMemCmd, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached))) return false;
            DkCmdBufMaker mc;
            dkCmdBufMakerDefaults(&mc, dev_);
            if (!(f.cmd = dkCmdBufCreate(&mc)) || erro_) return false;
        }
        DkQueueMaker mq;
        dkQueueMakerDefaults(&mq, dev_);
        mq.flags = DkQueueFlags_Compute;
        return (fila_ = dkQueueCreate(&mq)) && !erro_;
    }
    const char* nome() const override { return "placa de vídeo (deko3d)"; }
    uint32_t* bloco(int f, BlocoGs b) override { return static_cast<uint32_t*>(dkMemBlockGetCpuAddr(f_[f].mem[b])); }
    bool enviar(int n, uint32_t copias, uint32_t inicio, uint32_t grupos, const uint32_t (&)[kBlocosGs]) override {
        if (travada_) return false;
        Fatia& f = f_[n];
        dkCmdBufClear(f.cmd);
        dkCmdBufAddMemory(f.cmd, f.mem_cmd, 0, kMemCmd);
        dkCmdBufBarrier(f.cmd, DkBarrier_Full, DkInvalidateFlags_Shader | DkInvalidateFlags_L2Cache);
        const DkShader* s = &shader_;
        dkCmdBufBindShaders(f.cmd, DkStageFlag_Compute, &s, 1);
        DkBufExtents e[kBlocosGs];
        e[BgVram] = {dkMemBlockGetGpuAddr(vram_), kVram};
        for (int k = BgEstados; k < kBlocosGs; k++) e[k] = {dkMemBlockGetGpuAddr(f.mem[k]), kPalavrasGs[k] * 4};
        dkCmdBufBindStorageBuffers(f.cmd, DkStage_Compute, 0, e, kBlocosGs);
        if (copias) {
            dkCmdBufDispatchCompute(f.cmd, copias, 1, 1);
            dkCmdBufBarrier(f.cmd, DkBarrier_Full, DkInvalidateFlags_L2Cache);
        }
        e[BgLista].addr += inicio * 32, e[BgLista].size -= inicio * 32;
        dkCmdBufBindStorageBuffers(f.cmd, DkStage_Compute, BgLista, &e[BgLista], 1);
        dkCmdBufDispatchCompute(f.cmd, grupos, 1, 1);
        dkCmdBufBarrier(f.cmd, DkBarrier_Full, DkInvalidateFlags_L2Cache);
        dkQueueSubmitCommands(fila_, dkCmdBufFinishList(f.cmd));
        dkQueueSignalFence(fila_, &f.fim, true);
        dkQueueFlush(fila_);
        f.em_voo = true;
        return !erro_;
    }
    bool esperar(int n) override {
        Fatia& f = f_[n];
        if (travada_) return false;
        if (!f.em_voo) return !erro_;
        f.em_voo = false;
        if (medir_espera_placa([&] { return dkFenceWait(&f.fim, 2'000'000'000); }) != DkResult_Success || erro_ || dkQueueIsInErrorState(fila_)) return !(travada_ = true);
        return true;
    }
    bool trazer(uint8_t* para, uint32_t ini, uint32_t n) override {
        if (travada_) return false;
        dkMemBlockFlushCpuCache(vram_, ini, n);   // joga fora o que estava velho no cache do processador
        std::memcpy(para, static_cast<const uint8_t*>(dkMemBlockGetCpuAddr(vram_)) + ini, n);
        return true;
    }

private:
    static constexpr uint32_t kMemCmd = 0x10000;
    struct Fatia { DkMemBlock mem[kBlocosGs] = {}, mem_cmd = nullptr; DkCmdBuf cmd = nullptr; DkFence fim{}; bool em_voo = false; };
    DkMemBlock memoria(uint32_t n, uint32_t marcas) {
        DkMemBlockMaker mm;
        dkMemBlockMakerDefaults(&mm, dev_, arredonda(n, DK_MEMBLOCK_ALIGNMENT));
        mm.flags = marcas;
        const DkMemBlock m = dkMemBlockCreate(&mm);
        return erro_ ? nullptr : m;
    }
    DkDevice dev_ = nullptr;
    DkMemBlock vram_ = nullptr, mem_cod_ = nullptr;
    DkQueue fila_ = nullptr;
    DkShader shader_{};
    Fatia f_[kFatiasGs];
    bool erro_ = false, travada_ = false;
};
}  // namespace

std::unique_ptr<Desenhista> desenhista_gpu() {
    const auto novo = []() -> std::unique_ptr<Desenhista> {
        auto d = std::make_unique<DekoGs>();
        return d->abrir() ? desenhista_por_lote(std::move(d)) : nullptr;
    };
    auto g = novo();
    if (!g) return nullptr;
    // Uma vez por abertura do app: a placa deste aparelho tem de dar o mesmo que o processador, senão não é usada.
    static int conferida = -1;
    if (conferida < 0) {
        auto s = desenhista_software();
        conferida = 1;
        for (uint32_t k = 1; k <= 4; k++) conferida &= conferir_gs(*g, *s, 8, k, 16) <= 20 && !g->falhou();
        if (conferida) g.reset(), g = novo();   // memória limpa
    }
    return conferida ? std::move(g) : nullptr;
}
}  // namespace rhemu::ps2

#else
namespace rhemu::ps2 {
std::unique_ptr<Desenhista> desenhista_gpu() { return fabrica_gs_de_teste ? fabrica_gs_de_teste() : nullptr; }
}  // namespace rhemu::ps2
#endif
