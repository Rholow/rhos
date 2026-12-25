// RH-Emu — desenhista 3D pela placa de vídeo do Switch (S5, D-99), com o deko3d da libnx. Só no Switch; nos outros
// alvos não há. O ubershader já vem compilado pelo UAM (ubershader.comp -> .dksh, no CMake do alvo switch).
#include "lote.hpp"

#ifdef __SWITCH__
#include <deko3d.h>

#include "rhemu/util.hpp"

#include <cstring>


extern const unsigned char kUbershader[];
extern const unsigned kUbershaderTam;

namespace rhemu::g3d {
namespace {

constexpr uint32_t arredonda(uint32_t v, uint32_t a) { return (v + a - 1) / a * a; }

class Deko final : public Aparelho {
public:
    ~Deko() override {
        if (travada_) return;  // a placa não respondeu: esperar por ela travaria o app
        if (fila_) dkQueueWaitIdle(fila_), dkQueueDestroy(fila_);
        if (cmd_) dkCmdBufDestroy(cmd_);
        for (DkMemBlock m : mem_) if (m) dkMemBlockDestroy(m);
        if (mem_cmd_) dkMemBlockDestroy(mem_cmd_);
        if (mem_cod_) dkMemBlockDestroy(mem_cod_);
        if (dev_) dkDeviceDestroy(dev_);
    }
    bool abrir() {
        DkDeviceMaker md;
        dkDeviceMakerDefaults(&md);
        md.userData = this;
        // Sem isto o deko3d fecha o app no primeiro erro.
        md.cbDebug = [](void* u, const char*, DkResult r, const char*) { if (r != DkResult_Success) static_cast<Deko*>(u)->erro_ = true; };
        if (!(dev_ = dkDeviceCreate(&md)) || erro_) return false;
        for (int k = 0; k < kNumBlocos; k++) {
            DkMemBlockMaker mm;
            dkMemBlockMakerDefaults(&mm, dev_, arredonda(kPalavras[k] * 4, DK_MEMBLOCK_ALIGNMENT));
            // O alvo é lido de volta pelo processador; o resto só vai.
            mm.flags = (k == BlCor || k == BlFundo ? DkMemBlockFlags_CpuCached : DkMemBlockFlags_CpuUncached) | DkMemBlockFlags_GpuCached;
            if (!(mem_[k] = dkMemBlockCreate(&mm)) || erro_) return false;
        }
        DkMemBlockMaker mm;
        dkMemBlockMakerDefaults(&mm, dev_, arredonda(kUbershaderTam + DK_SHADER_CODE_UNUSABLE_SIZE, DK_MEMBLOCK_ALIGNMENT));
        mm.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code;
        if (!(mem_cod_ = dkMemBlockCreate(&mm)) || erro_) return false;
        std::memcpy(dkMemBlockGetCpuAddr(mem_cod_), kUbershader, kUbershaderTam);
        DkShaderMaker ms;
        dkShaderMakerDefaults(&ms, mem_cod_, 0);
        dkShaderInitialize(&shader_, &ms);
        if (erro_ || !dkShaderIsValid(&shader_) || dkShaderGetStage(&shader_) != DkStage_Compute) return false;
        dkMemBlockMakerDefaults(&mm, dev_, kMemCmd);
        if (!(mem_cmd_ = dkMemBlockCreate(&mm)) || erro_) return false;
        DkCmdBufMaker mc;
        dkCmdBufMakerDefaults(&mc, dev_);
        if (!(cmd_ = dkCmdBufCreate(&mc)) || erro_) return false;
        DkQueueMaker mq;
        dkQueueMakerDefaults(&mq, dev_);
        mq.flags = DkQueueFlags_Compute;
        return (fila_ = dkQueueCreate(&mq)) && !erro_;
    }
    const char* nome() const override { return "placa de vídeo (deko3d)"; }
    uint32_t* bloco(Bloco b) override { return static_cast<uint32_t*>(dkMemBlockGetCpuAddr(mem_[b])); }
    bool rodar(uint32_t grupos, const uint32_t (&usadas)[kNumBlocos]) override {
        for (Bloco b : {BlCor, BlFundo}) dkMemBlockFlushCpuCache(mem_[b], 0, usadas[b] * 4);
        dkCmdBufClear(cmd_);
        dkCmdBufAddMemory(cmd_, mem_cmd_, 0, kMemCmd);
        dkCmdBufBarrier(cmd_, DkBarrier_Full, DkInvalidateFlags_Shader | DkInvalidateFlags_L2Cache);
        const DkShader* s = &shader_;
        dkCmdBufBindShaders(cmd_, DkStageFlag_Compute, &s, 1);
        DkBufExtents e[kNumBlocos];
        for (int k = 0; k < kNumBlocos; k++) e[k] = {dkMemBlockGetGpuAddr(mem_[k]), kPalavras[k] * 4};
        dkCmdBufBindStorageBuffers(cmd_, DkStage_Compute, 0, e, kNumBlocos);
        dkCmdBufDispatchCompute(cmd_, grupos, 1, 1);
        dkCmdBufBarrier(cmd_, DkBarrier_Full, DkInvalidateFlags_L2Cache);
        dkQueueSubmitCommands(fila_, dkCmdBufFinishList(cmd_));
        DkFence f;
        dkQueueSignalFence(fila_, &f, true);
        dkQueueFlush(fila_);
        if (medir_espera_placa([&] { return dkFenceWait(&f, 2'000'000'000); }) != DkResult_Success || erro_ || dkQueueIsInErrorState(fila_)) return !(travada_ = true);
        // Joga fora o que o processador tiver adiantado para o cache enquanto a placa escrevia.
        for (Bloco b : {BlCor, BlFundo}) dkMemBlockFlushCpuCache(mem_[b], 0, usadas[b] * 4);
        return true;
    }

private:
    static constexpr uint32_t kMemCmd = 0x10000;
    DkDevice dev_ = nullptr;
    DkMemBlock mem_[kNumBlocos] = {}, mem_cod_ = nullptr, mem_cmd_ = nullptr;
    DkCmdBuf cmd_ = nullptr;
    DkQueue fila_ = nullptr;
    DkShader shader_{};
    bool erro_ = false, travada_ = false;
};

}  // namespace

std::unique_ptr<Desenhista> criar_gpu() {
    auto d = std::make_unique<Deko>();
    if (!d->abrir()) return nullptr;  // quem chama fica com o desenhista por software
    auto g = criar_por_lote(std::move(d));
    // Uma vez por abertura do app: a placa tem de dar o mesmo que o software numa cena de cada formato de cor.
    static int conferida = -1;
    if (conferida < 0) {
        auto s = criar_software();
        conferida = 1;
        for (uint32_t k = 1; k <= 4; k++) conferida &= conferir(*g, *s, 8, k, 24) <= 20;
        g->pixels = g->triangulos = 0;
    }
    return conferida ? std::move(g) : nullptr;
}
}  // namespace rhemu::g3d

#else
namespace rhemu::g3d {
std::unique_ptr<Desenhista> criar_gpu() { return fabrica_de_teste ? fabrica_de_teste() : nullptr; }
}  // namespace rhemu::g3d
#endif
