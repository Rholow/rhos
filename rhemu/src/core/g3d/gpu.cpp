// RH-Emu — desenhista 3D pela placa de vídeo do Switch (S5, D-99), com o deko3d da libnx. Só no Switch; nos outros
// alvos não há. O ubershader já vem compilado pelo UAM (ubershader.comp -> .dksh, no CMake do alvo switch).
#include "lote.hpp"

#ifdef __SWITCH__
#include <deko3d.h>

#include "guarda.hpp"
#include "barreiras.hpp"
#include "rhemu/libretro_core.hpp"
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
        if (travada_) { deixar_placa_parada(); return; }   // D-562: depois de uma falha nada da placa é mexido
        com_guarda("fechar", [&] { largar(); });
    }
    bool abrir() {
        bool ok = false;
        return com_guarda("abrir a placa", [&] { ok = abrir_(); }) && ok;
    }
    void largar() {
        if (fila_) dkQueueWaitIdle(fila_), dkQueueDestroy(fila_);
        if (cmd_) dkCmdBufDestroy(cmd_);
        for (DkMemBlock m : mem_) if (m) dkMemBlockDestroy(m);
        if (mem_cmd_) dkMemBlockDestroy(mem_cmd_);
        if (mem_cod_) dkMemBlockDestroy(mem_cod_);
        if (dev_) dkDeviceDestroy(dev_);
    }
    bool abrir_() {
        if (placa_perdida()) return false;
        DkDeviceMaker md;
        dkDeviceMakerDefaults(&md);
        if (!(dev_ = dkDeviceCreate(&md))) return false;
        for (int k = 0; k < kNumBlocos; k++) {
            DkMemBlockMaker mm;
            dkMemBlockMakerDefaults(&mm, dev_, arredonda(kPalavras[k] * 4, DK_MEMBLOCK_ALIGNMENT));
            // O alvo é lido de volta pelo processador; o resto só vai.
            mm.flags = (k == BlCor || k == BlFundo ? DkMemBlockFlags_CpuCached : DkMemBlockFlags_CpuUncached) | DkMemBlockFlags_GpuCached;
            if (!(mem_[k] = dkMemBlockCreate(&mm))) return false;
        }
        DkMemBlockMaker mm;
        dkMemBlockMakerDefaults(&mm, dev_, arredonda(kUbershaderTam + DK_SHADER_CODE_UNUSABLE_SIZE, DK_MEMBLOCK_ALIGNMENT));
        mm.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code;
        if (!(mem_cod_ = dkMemBlockCreate(&mm))) return false;
        std::memcpy(dkMemBlockGetCpuAddr(mem_cod_), kUbershader, kUbershaderTam);
        consertar_barreiras(static_cast<uint8_t*>(dkMemBlockGetCpuAddr(mem_cod_)), kUbershaderTam);   // D-561
        DkShaderMaker ms;
        dkShaderMakerDefaults(&ms, mem_cod_, 0);
        dkShaderInitialize(&shader_, &ms);
        if (!dkShaderIsValid(&shader_) || dkShaderGetStage(&shader_) != DkStage_Compute) return false;
        dkMemBlockMakerDefaults(&mm, dev_, kMemCmd);
        if (!(mem_cmd_ = dkMemBlockCreate(&mm))) return false;
        DkCmdBufMaker mc;
        dkCmdBufMakerDefaults(&mc, dev_);
        if (!(cmd_ = dkCmdBufCreate(&mc))) return false;
        DkQueueMaker mq;
        dkQueueMakerDefaults(&mq, dev_);
        mq.flags = DkQueueFlags_Compute;
        return (fila_ = dkQueueCreate(&mq));
    }
    const char* nome() const override { return "placa de vídeo (deko3d)"; }
    uint32_t* bloco(Bloco b) override { return static_cast<uint32_t*>(dkMemBlockGetCpuAddr(mem_[b])); }
    bool enviar(uint32_t grupos, const uint32_t (&usadas)[kNumBlocos]) override {
        if (travada_ || dkQueueIsInErrorState(fila_)) return !(travada_ = true);
        if (passos_ < kPassos) registrar(kRegistroJa, "3D na placa, lote " + std::to_string(passos_ + 1) + ": " + std::to_string(usadas[BlTriangulos] / 52) + " triângulos, " + std::to_string(grupos) + " quadrados");
        fim_ = {};
        if (!com_guarda("envio 3D", [&] { enviar_(grupos, usadas, fim_); }) || dkQueueIsInErrorState(fila_)) return !(travada_ = true);
        return true;
    }
    bool esperar(const uint32_t (&usadas)[kNumBlocos]) override {
        if (travada_) return false;
        DkResult r = DkResult_Fail;
        const bool ok = com_guarda("lote 3D", [&] { r = medir_espera_placa([&] { return dkFenceWait(&fim_, 2'000'000'000); }); });
        if (!ok || r != DkResult_Success || dkQueueIsInErrorState(fila_)) {
            if (ok) anotar_erro_placa(r == DkResult_Timeout ? "a placa não respondeu em 2 segundos" : "espera da placa");
            return !(travada_ = true);
        }
        if (passos_ < kPassos) registrar(kRegistroJa, "3D na placa, lote " + std::to_string(++passos_) + ": pronto");
        // Joga fora o que o processador tiver adiantado para o cache enquanto a placa escrevia.
        for (Bloco b : {BlCor, BlFundo}) dkMemBlockFlushCpuCache(mem_[b], 0, usadas[b] * 4);
        return true;
    }
    void enviar_(uint32_t grupos, const uint32_t (&usadas)[kNumBlocos], DkFence& f) {
        for (Bloco b : {BlCor, BlFundo}) dkMemBlockFlushCpuCache(mem_[b], 0, usadas[b] * 4);
        dkCmdBufClear(cmd_);
        dkCmdBufAddMemory(cmd_, mem_cmd_, 0, kMemCmd);
        dkCmdBufBarrier(cmd_, DkBarrier_Full, DkInvalidateFlags_Shader | DkInvalidateFlags_L2Cache);
        const DkShader* s = &shader_;
        dkCmdBufBindShaders(cmd_, DkStageFlag_Compute, &s, 1);
        DkBufExtents e[kNumBlocos];
        for (int k = 0; k < kNumBlocos; k++) e[k] = {dkMemBlockGetGpuAddr(mem_[k]), kPalavras[k] * 4};
        dkCmdBufBindStorageBuffers(cmd_, DkStage_Compute, 0, e, kNumBlocos);
        if (grupos) dkCmdBufDispatchCompute(cmd_, grupos, 1, 1);
        dkCmdBufBarrier(cmd_, DkBarrier_Full, DkInvalidateFlags_L2Cache);
        dkQueueSubmitCommands(fila_, dkCmdBufFinishList(cmd_));
        dkQueueSignalFence(fila_, &f, true);
        dkQueueFlush(fila_);
    }

private:
    static constexpr uint32_t kMemCmd = 0x10000;
    static constexpr int kPassos = 3;
    int passos_ = 0;
    DkDevice dev_ = nullptr;
    DkMemBlock mem_[kNumBlocos] = {}, mem_cod_ = nullptr, mem_cmd_ = nullptr;
    DkCmdBuf cmd_ = nullptr;
    DkQueue fila_ = nullptr;
    DkFence fim_{};
    DkShader shader_{};
    bool travada_ = false;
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
