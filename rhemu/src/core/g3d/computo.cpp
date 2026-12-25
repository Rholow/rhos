// RH-Emu — sombreador de cálculo pelo deko3d. Ver computo.hpp.
#include "computo.hpp"

#include <cstring>

namespace rhemu::g3d {
std::unique_ptr<Computo> (*fabrica_computo_de_teste)(const DescricaoComputo&) = nullptr;
}

#ifdef __SWITCH__
#include <deko3d.h>

#include "rhemu/util.hpp"

namespace rhemu::g3d {
namespace {
constexpr uint32_t arredonda(uint32_t v, uint32_t a) { return (v + a - 1) / a * a; }

class Deko final : public Computo {
public:
    explicit Deko(const DescricaoComputo& d) : d_(d) {}
    ~Deko() override {
        if (travada_) return;   // a placa não respondeu: esperar por ela travaria o app
        if (fila_) dkQueueWaitIdle(fila_), dkQueueDestroy(fila_);
        for (int n = 0; n < d_.fatias; n++) {
            Fatia& f = f_[n];
            if (f.cmd) dkCmdBufDestroy(f.cmd);
            for (int k = 0; k < d_.blocos; k++) if (f.mem[k] && (!n || !(d_.fixos >> k & 1))) dkMemBlockDestroy(f.mem[k]);
            if (f.mem_cmd) dkMemBlockDestroy(f.mem_cmd);
        }
        if (mem_cod_) dkMemBlockDestroy(mem_cod_);
        if (dev_) dkDeviceDestroy(dev_);
    }
    bool abrir() {
        DkDeviceMaker md;
        dkDeviceMakerDefaults(&md);
        md.userData = this;
        md.cbDebug = [](void* u, const char*, DkResult r, const char*) { if (r != DkResult_Success) static_cast<Deko*>(u)->erro_ = true; };
        if (!(dev_ = dkDeviceCreate(&md)) || erro_) return false;
        if (!(mem_cod_ = memoria(d_.tam_codigo + DK_SHADER_CODE_UNUSABLE_SIZE, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code))) return false;
        std::memcpy(dkMemBlockGetCpuAddr(mem_cod_), d_.codigo, d_.tam_codigo);
        DkShaderMaker ms;
        dkShaderMakerDefaults(&ms, mem_cod_, 0);
        dkShaderInitialize(&shader_, &ms);
        if (erro_ || !dkShaderIsValid(&shader_) || dkShaderGetStage(&shader_) != DkStage_Compute) return false;
        for (int n = 0; n < d_.fatias; n++) {
            Fatia& f = f_[n];
            for (int k = 0; k < d_.blocos; k++) {
                if (n && (d_.fixos >> k & 1)) { f.mem[k] = f_[0].mem[k]; continue; }
                const uint32_t cpu = d_.voltam >> k & 1 ? DkMemBlockFlags_CpuCached : DkMemBlockFlags_CpuUncached;
                if (!(f.mem[k] = memoria(d_.palavras[k] * 4, cpu | DkMemBlockFlags_GpuCached))) return false;
            }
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
    uint32_t* bloco(int f, int b) override { return static_cast<uint32_t*>(dkMemBlockGetCpuAddr(f_[f].mem[b])); }
    bool enviar(int n, uint32_t grupos, const uint32_t* usadas) override {
        if (travada_) return false;
        Fatia& f = f_[n];
        DkBufExtents e[kMaxBlocosComputo];
        for (int k = 0; k < d_.blocos; k++) {
            if ((d_.voltam >> k & 1) && usadas[k]) dkMemBlockFlushCpuCache(f.mem[k], 0, arredonda(usadas[k] * 4, 64));
            e[k] = {dkMemBlockGetGpuAddr(f.mem[k]), d_.palavras[k] * 4};
        }
        dkCmdBufClear(f.cmd);
        dkCmdBufAddMemory(f.cmd, f.mem_cmd, 0, kMemCmd);
        dkCmdBufBarrier(f.cmd, DkBarrier_Full, DkInvalidateFlags_Shader | DkInvalidateFlags_L2Cache);
        const DkShader* s = &shader_;
        dkCmdBufBindShaders(f.cmd, DkStageFlag_Compute, &s, 1);
        dkCmdBufBindStorageBuffers(f.cmd, DkStage_Compute, 0, e, (uint32_t)d_.blocos);
        dkCmdBufDispatchCompute(f.cmd, grupos, 1, 1);
        dkCmdBufBarrier(f.cmd, DkBarrier_Full, DkInvalidateFlags_L2Cache);
        dkQueueSubmitCommands(fila_, dkCmdBufFinishList(f.cmd));
        dkQueueSignalFence(fila_, &f.fim, true);
        dkQueueFlush(fila_);
        f.em_voo = true;
        return !erro_;
    }
    bool esperar(int n, const uint32_t* voltam) override {
        Fatia& f = f_[n];
        if (travada_) return false;
        if (!f.em_voo) return !erro_;
        f.em_voo = false;
        if (medir_espera_placa([&] { return dkFenceWait(&f.fim, 2'000'000'000); }) != DkResult_Success || erro_ || dkQueueIsInErrorState(fila_)) return !(travada_ = true);
        for (int k = 0; k < d_.blocos; k++) if (voltam[k]) dkMemBlockFlushCpuCache(f.mem[k], 0, arredonda(voltam[k] * 4, 64));   // joga fora o que estava velho no cache
        return true;
    }

private:
    static constexpr uint32_t kMemCmd = 0x10000;
    struct Fatia { DkMemBlock mem[kMaxBlocosComputo] = {}, mem_cmd = nullptr; DkCmdBuf cmd = nullptr; DkFence fim{}; bool em_voo = false; };
    DkMemBlock memoria(uint32_t n, uint32_t marcas) {
        DkMemBlockMaker mm;
        dkMemBlockMakerDefaults(&mm, dev_, arredonda(n, DK_MEMBLOCK_ALIGNMENT));
        mm.flags = marcas;
        const DkMemBlock m = dkMemBlockCreate(&mm);
        return erro_ ? nullptr : m;
    }
    DescricaoComputo d_;
    DkDevice dev_ = nullptr;
    DkMemBlock mem_cod_ = nullptr;
    DkQueue fila_ = nullptr;
    DkShader shader_{};
    Fatia f_[kMaxFatiasComputo];
    bool erro_ = false, travada_ = false;
};
}  // namespace

std::unique_ptr<Computo> abrir_computo(const DescricaoComputo& d) {
    auto p = std::make_unique<Deko>(d);
    return p->abrir() ? std::move(p) : nullptr;
}
}  // namespace rhemu::g3d

#else
namespace rhemu::g3d {
std::unique_ptr<Computo> abrir_computo(const DescricaoComputo& d) { return fabrica_computo_de_teste ? fabrica_computo_de_teste(d) : nullptr; }
}  // namespace rhemu::g3d
#endif
