// RH-Emu — S7: o vídeo do app no Switch pelo deko3d da libnx (D-112). Os sombreadores (src/video/) já vêm compilados pelo UAM no
// build e as contas ficam em src/video/plano.cpp: aqui só há memória, comandos e a troca de telas. Um dispositivo só deste
// arquivo; a placa dos consoles 3D (g3d/gpu.cpp e ps2/gs_gpu.cpp) tem o dela.
#include <switch.h>

#include <deko3d.h>

#include <algorithm>
#include <cstring>

#include "../app/registro.hpp"
#include "../video/plano.hpp"
#include "video.hpp"

extern const unsigned char kQuadroVert[], kJogoFrag[], kEasuFrag[], kRcasFrag[], kTelaFrag[];
extern const unsigned kQuadroVertTam, kJogoFragTam, kEasuFragTam, kRcasFragTam, kTelaFragTam;

namespace rhemu {
namespace {
constexpr uint32_t arredonda(uint32_t v, uint32_t a) { return (v + a - 1) / a * a; }

class VideoDeko final : public Video {
public:
    ~VideoDeko() override { fechar(); }

    bool iniciar() override {
        const bool ok = abrir();
        if (!ok) {
            RLOG("ERRO no vídeo (deko3d): %s", erro_ ? texto_erro_ : "faltou memória ou o sombreador não serviu");
            fechar();
        }
        return ok;
    }

    void subir_jogo(const Quadro& q) override {
        if (!q.pixels || !q.largura || !q.altura || q.formato != FormatoPixel::XRGB8888 || travado_) return;
        if (!livre(f_[vez_])) return;
        const bool metade = opcoes_.filtro == app::Filtro::Fsr && video::dobrada(q);
        const uint32_t l = q.largura >> metade, a = q.altura >> metade;
        Fatia& f = f_[vez_];
        if (!caber(f.jogo, f.jogo_n, l * a * 4)) return;
        video::copiar(q, static_cast<uint8_t*>(dkMemBlockGetCpuAddr(f.jogo)), metade);
        subir_l_ = l, subir_a_ = a;
    }

    void apresentar(bool com_jogo, const app::Tela& tela, bool tela_mudou) override {
        if (travado_) return svcSleepThread(16'666'667);
        acertar_tamanho();
        Fatia& f = f_[vez_];
        if (!livre(f) || !troca_) return svcSleepThread(16'666'667);
        const bool sobe_tela = (tela_mudou || tela.largura() != tela_.l || tela.altura() != tela_.a) && caber(f.tela, f.tela_n, tela.largura() * tela.altura() * 4);
        if (sobe_tela) std::memcpy(dkMemBlockGetCpuAddr(f.tela), tela.pixels(), (size_t)tela.largura() * tela.altura() * 4);
        // Imagem de tamanho novo: espera a placa terminar antes de trocar a memória dela.
        if (subir_l_ && (subir_l_ != jogo_.l || subir_a_ != jogo_.a)) {
            if (!imagem(jogo_, DescJogo, subir_l_, subir_a_, 0)) return;
            RLOG("Vídeo: imagem do jogo %ux%u", jogo_.l, jogo_.a);
        }
        if (sobe_tela && (tela.largura() != tela_.l || tela.altura() != tela_.a) && !imagem(tela_, DescTela, tela.largura(), tela.altura(), 0)) return;

        const int n = dkQueueAcquireImage(fila_, troca_);
        if (erro_ || n < 0 || n >= kTelas) return travar("dkQueueAcquireImage");
        const DkCmdBuf c = f.cmd;
        dkCmdBufClear(c);
        dkCmdBufAddMemory(c, f.mem, 0, kMemCmd);
        dkCmdBufBarrier(c, DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_Shader | DkInvalidateFlags_Descriptors | DkInvalidateFlags_L2Cache);
        if (subir_l_) copia(c, f.jogo, jogo_), subir_l_ = subir_a_ = 0;
        if (sobe_tela) copia(c, f.tela, tela_);
        dkCmdBufBarrier(c, DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache);

        const DkGpuAddr desc = dkMemBlockGetGpuAddr(mem_desc_);
        dkCmdBufBindImageDescriptorSet(c, desc, DescN);
        dkCmdBufBindSamplerDescriptorSet(c, desc + DescN * sizeof(DkImageDescriptor), 1);
        dkCmdBufBindUniformBuffer(c, DkStage_Fragment, 0, dkMemBlockGetGpuAddr(mem_dados_), kDados);
        DkRasterizerState rs;
        dkRasterizerStateDefaults(&rs), rs.cullMode = DkFace_None;
        dkCmdBufBindRasterizerState(c, &rs);
        DkDepthStencilState ds;
        dkDepthStencilStateDefaults(&ds), ds.depthTestEnable = ds.depthWriteEnable = false;
        dkCmdBufBindDepthStencilState(c, &ds);
        DkColorWriteState cw;
        dkColorWriteStateDefaults(&cw);
        dkCmdBufBindColorWriteState(c, &cw);

        const bool jogo = com_jogo && jogo_.bloco;
        const video::Plano p = jogo ? video::planejar(jogo_.l, jogo_.a, largura_, altura_, opcoes_) : video::Plano{};
        if (jogo && p.fsr) {
            alvo(c, meio_.imagem, 0, 0, p.meio.l, p.meio.a);
            passo(c, FragEasu, DescJogo, p.easu, false);
            dkCmdBufBarrier(c, DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache);
            if (p.esticar) {   // D-204: o RCAS no tamanho do meio; o jogo.frag (suave) estica até a tela
                alvo(c, meio2_.imagem, 0, 0, p.meio.l, p.meio.a);
                passo(c, FragRcas, DescMeio, p.rcas, false);
                dkCmdBufBarrier(c, DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache);
            }
        }
        alvo(c, telas_[n], 0, 0, largura_, altura_);
        dkCmdBufClearColorFloat(c, 0, DkColorMask_RGBA, 0, 0, 0, 1);
        if (jogo) {
            janela(c, p.destino.x, p.destino.y, p.destino.l, p.destino.a);
            if (p.fsr && p.esticar) passo(c, FragJogo, DescMeio2, p.fim, false);
            else if (p.fsr) passo(c, FragRcas, DescMeio, p.rcas, false);
            else passo(c, FragJogo, DescJogo, p.jogo, false);
        }
        if (tela_.bloco) {
            janela(c, 0, 0, largura_, altura_);
            passo(c, FragTela, DescTela, video::dados_da_tela(tela_.l, tela_.a, largura_, altura_), true);
        }
        dkQueueSubmitCommands(fila_, dkCmdBufFinishList(c));
        dkQueueSignalFence(fila_, &f.fim, true);
        dkQueuePresentImage(fila_, troca_, n);
        f.em_voo = true;
        vez_ = (vez_ + 1) % kFatias;
        if (erro_ || dkQueueIsInErrorState(fila_)) travar("envio");
    }

private:
    static constexpr int kTelas = 3, kFatias = 2;
    static constexpr uint32_t kMemCmd = 0x10000, kDados = 0x100;
    enum { DescJogo, DescTela, DescMeio, DescMeio2, DescN };
    enum { Vert, FragJogo, FragEasu, FragRcas, FragTela, SombN };
    struct Imagem { DkImage imagem{}; DkMemBlock bloco = nullptr; uint32_t l = 0, a = 0; };
    struct Fatia {
        DkMemBlock mem = nullptr, jogo = nullptr, tela = nullptr;
        uint32_t jogo_n = 0, tela_n = 0;
        DkCmdBuf cmd = nullptr;
        DkFence fim{};
        bool em_voo = false;
    };
    DkDevice dev_ = nullptr;
    DkQueue fila_ = nullptr;
    DkSwapchain troca_ = nullptr;
    DkMemBlock mem_cod_ = nullptr, mem_desc_ = nullptr, mem_dados_ = nullptr, mem_telas_ = nullptr;
    DkImage telas_[kTelas]{};
    DkShader somb_[SombN]{};
    Imagem jogo_, tela_, meio_, meio2_;   // meio_: a saída do EASU, do tamanho da tela; meio2_: a do RCAS, quando estica
    Fatia f_[kFatias];
    int vez_ = 0, largura_ = 0, altura_ = 0;
    uint32_t subir_l_ = 0, subir_a_ = 0;
    bool erro_ = false, travado_ = false;
    char texto_erro_[160] = {};

    // Sem o cbDebug, o deko3d fecharia o app no primeiro erro.
    static void anotar(void* u, const char* onde, DkResult r, const char* msg) {
        if (r == DkResult_Success) return;
        auto* v = static_cast<VideoDeko*>(u);
        if (!v->erro_) std::snprintf(v->texto_erro_, sizeof v->texto_erro_, "%s: erro %d (%s)", onde ? onde : "?", (int)r, msg ? msg : "");
        v->erro_ = true;
    }
    void travar(const char* onde) {
        travado_ = true;
        RLOG("ERRO no vídeo (deko3d), %s: %s. A imagem parou; feche o RH-Emu e abra segurando L e R para usar o OpenGL.", onde, texto_erro_);
    }
    DkMemBlock memoria(uint32_t n, uint32_t marcas) {
        DkMemBlockMaker m;
        dkMemBlockMakerDefaults(&m, dev_, arredonda(n, DK_MEMBLOCK_ALIGNMENT));
        m.flags = marcas;
        const DkMemBlock b = dkMemBlockCreate(&m);
        return erro_ ? nullptr : b;
    }
    bool caber(DkMemBlock& m, uint32_t& tem, uint32_t n) {   // só com a fatia livre
        if (n <= tem) return m;
        if (m) dkMemBlockDestroy(m);
        m = memoria(n, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
        tem = m ? n : 0;
        if (!m) travar("memória");
        return m;
    }
    bool livre(Fatia& f) {
        if (!f.em_voo) return true;
        if (dkFenceWait(&f.fim, 2'000'000'000) != DkResult_Success) return travar("a placa não respondeu em 2 segundos"), false;
        f.em_voo = false;
        return true;
    }

    bool abrir() {
        DkDeviceMaker md;
        dkDeviceMakerDefaults(&md);
        md.userData = this;
        md.cbDebug = anotar;
        if (!(dev_ = dkDeviceCreate(&md)) || erro_) return false;
        const struct { const unsigned char* p; unsigned n; } cod[SombN] = {{kQuadroVert, kQuadroVertTam}, {kJogoFrag, kJogoFragTam}, {kEasuFrag, kEasuFragTam}, {kRcasFrag, kRcasFragTam}, {kTelaFrag, kTelaFragTam}};
        uint32_t total = 0;
        for (const auto& c : cod) total += arredonda(c.n, DK_SHADER_CODE_ALIGNMENT);
        if (!(mem_cod_ = memoria(total + DK_SHADER_CODE_UNUSABLE_SIZE, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code))) return false;
        uint32_t onde = 0;
        for (int k = 0; k < SombN; onde += arredonda(cod[k].n, DK_SHADER_CODE_ALIGNMENT), k++) {
            std::memcpy(static_cast<uint8_t*>(dkMemBlockGetCpuAddr(mem_cod_)) + onde, cod[k].p, cod[k].n);
            DkShaderMaker ms;
            dkShaderMakerDefaults(&ms, mem_cod_, onde);
            dkShaderInitialize(&somb_[k], &ms);
            if (erro_ || !dkShaderIsValid(&somb_[k]) || dkShaderGetStage(&somb_[k]) != (k == Vert ? DkStage_Vertex : DkStage_Fragment)) return false;
        }
        constexpr uint32_t marcas = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;
        if (!(mem_desc_ = memoria(DescN * sizeof(DkImageDescriptor) + sizeof(DkSamplerDescriptor), marcas)) || !(mem_dados_ = memoria(kDados, marcas))) return false;
        std::memset(dkMemBlockGetCpuAddr(mem_desc_), 0, DescN * sizeof(DkImageDescriptor));
        DkSampler am;
        dkSamplerDefaults(&am);
        am.minFilter = am.magFilter = DkFilter_Linear;
        for (auto& w : am.wrapMode) w = DkWrapMode_ClampToEdge;
        DkSamplerDescriptor da;
        dkSamplerDescriptorInitialize(&da, &am);
        std::memcpy(static_cast<uint8_t*>(dkMemBlockGetCpuAddr(mem_desc_)) + DescN * sizeof(DkImageDescriptor), &da, sizeof da);
        for (Fatia& f : f_) {
            if (!(f.mem = memoria(kMemCmd, marcas))) return false;
            DkCmdBufMaker mc;
            dkCmdBufMakerDefaults(&mc, dev_);
            mc.userData = this;
            if (!(f.cmd = dkCmdBufCreate(&mc)) || erro_) return false;
        }
        DkQueueMaker mq;
        dkQueueMakerDefaults(&mq, dev_);
        mq.flags = DkQueueFlags_Graphics;
        if (!(fila_ = dkQueueCreate(&mq)) || erro_) return false;
        acertar_tamanho();
        if (!troca_ || erro_) return false;
        RLOG("Vídeo: deko3d, tela %dx%d, sombreadores prontos do build", largura_, altura_);
        return true;
    }

    // Portátil: 1280×720. TV: 1920×1080. Refaz as telas e a imagem do meio quando o modo muda.
    void acertar_tamanho() {
        const bool tv = appletGetOperationMode() == AppletOperationMode_Console;
        const int l = tv ? 1920 : 1280, a = tv ? 1080 : 720;
        if (troca_ && l == largura_) return;
        const bool primeira = !troca_;
        if (!parar()) return;
        soltar_telas();
        largura_ = l, altura_ = a;
        DkImageLayoutMaker ml;
        dkImageLayoutMakerDefaults(&ml, dev_);
        ml.flags = DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_HwCompression;
        ml.format = DkImageFormat_RGBA8_Unorm;
        ml.dimensions[0] = (uint32_t)l, ml.dimensions[1] = (uint32_t)a;
        DkImageLayout lay;
        dkImageLayoutInitialize(&lay, &ml);
        const uint32_t n = arredonda((uint32_t)dkImageLayoutGetSize(&lay), dkImageLayoutGetAlignment(&lay));
        if (!(mem_telas_ = memoria(n * kTelas, DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image))) return travar("memória das telas");
        const DkImage* v[kTelas];
        for (int k = 0; k < kTelas; k++) dkImageInitialize(&telas_[k], &lay, mem_telas_, n * (uint32_t)k), v[k] = &telas_[k];
        if (!imagem(meio_, DescMeio, (uint32_t)l, (uint32_t)a, DkImageFlags_UsageRender)) return;
        if (!imagem(meio2_, DescMeio2, (uint32_t)l, (uint32_t)a, DkImageFlags_UsageRender)) return;
        DkSwapchainMaker mt;
        dkSwapchainMakerDefaults(&mt, dev_, nwindowGetDefault(), v, kTelas);
        troca_ = dkSwapchainCreate(&mt);
        if (!troca_ || erro_) return travar("dkSwapchainCreate");
        dkSwapchainSetSwapInterval(troca_, 1);
        if (!primeira) RLOG("Vídeo: tela %dx%d", l, a);
    }
    void soltar_telas() {
        if (troca_) dkSwapchainDestroy(troca_), troca_ = nullptr;
        if (mem_telas_) dkMemBlockDestroy(mem_telas_), mem_telas_ = nullptr;
    }
    bool parar() {
        for (Fatia& f : f_) if (!livre(f)) return false;
        dkQueueWaitIdle(fila_);
        return true;
    }
    bool imagem(Imagem& i, int desc, uint32_t l, uint32_t a, uint32_t marcas) {
        if (!parar()) return false;
        if (i.bloco) dkMemBlockDestroy(i.bloco);
        i.bloco = nullptr, i.l = i.a = 0;
        DkImageLayoutMaker ml;
        dkImageLayoutMakerDefaults(&ml, dev_);
        ml.flags = marcas;
        ml.format = DkImageFormat_RGBA8_Unorm;
        ml.dimensions[0] = l, ml.dimensions[1] = a;
        DkImageLayout lay;
        dkImageLayoutInitialize(&lay, &ml);
        if (!(i.bloco = memoria(arredonda((uint32_t)dkImageLayoutGetSize(&lay), dkImageLayoutGetAlignment(&lay)), DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image))) return travar("memória da imagem"), false;
        dkImageInitialize(&i.imagem, &lay, i.bloco, 0);
        i.l = l, i.a = a;
        DkImageView v;
        dkImageViewDefaults(&v, &i.imagem);
        DkImageDescriptor d;
        dkImageDescriptorInitialize(&d, &v, false, false);
        std::memcpy(static_cast<uint8_t*>(dkMemBlockGetCpuAddr(mem_desc_)) + desc * sizeof d, &d, sizeof d);
        return true;
    }

    void copia(DkCmdBuf c, DkMemBlock de, const Imagem& para) {
        const DkCopyBuf o = {dkMemBlockGetGpuAddr(de), 0, 0};   // linhas sem folga
        DkImageView v;
        dkImageViewDefaults(&v, &para.imagem);
        const DkImageRect r = {0, 0, 0, para.l, para.a, 1};
        dkCmdBufCopyBufferToImage(c, &o, &v, &r, 0);
    }
    void janela(DkCmdBuf c, int x, int y, int l, int a) {
        const DkViewport v = {(float)x, (float)y, (float)l, (float)a, 0, 1};
        const DkScissor s = {(uint32_t)x, (uint32_t)y, (uint32_t)l, (uint32_t)a};
        dkCmdBufSetViewports(c, 0, &v, 1);
        dkCmdBufSetScissors(c, 0, &s, 1);
    }
    void alvo(DkCmdBuf c, const DkImage& i, int x, int y, int l, int a) {
        DkImageView v;
        dkImageViewDefaults(&v, &i);
        dkCmdBufBindRenderTarget(c, &v, nullptr);
        janela(c, x, y, l, a);
    }
    void passo(DkCmdBuf c, int frag, int desc, const video::Dados& d, bool misturar) {
        const DkShader* s[2] = {&somb_[Vert], &somb_[frag]};
        dkCmdBufBindShaders(c, DkStageFlag_GraphicsMask, s, 2);
        dkCmdBufBindTexture(c, DkStage_Fragment, 0, dkMakeTextureHandle((uint32_t)desc, 0));
        dkCmdBufPushConstants(c, dkMemBlockGetGpuAddr(mem_dados_), kDados, 0, sizeof d, &d);
        DkColorState cs;
        dkColorStateDefaults(&cs);
        dkColorStateSetBlendEnable(&cs, 0, misturar);
        dkCmdBufBindColorState(c, &cs);
        if (misturar) {   // o tela.frag já multiplica a cor pelo alfa
            DkBlendState b;
            dkBlendStateDefaults(&b);
            dkBlendStateSetFactors(&b, DkBlendFactor_One, DkBlendFactor_InvSrcAlpha, DkBlendFactor_One, DkBlendFactor_InvSrcAlpha);
            dkCmdBufBindBlendState(c, 0, &b);
        }
        dkCmdBufDraw(c, DkPrimitive_TriangleStrip, 4, 1, 0, 0);
    }

    void fechar() {
        if (!dev_) return;
        if (travado_ && fila_) return;   // esperar por uma placa parada travaria a saída; o sistema recolhe tudo ao fechar
        if (fila_) dkQueueWaitIdle(fila_);
        soltar_telas();
        if (fila_) dkQueueDestroy(fila_);
        for (Fatia& f : f_) {
            if (f.cmd) dkCmdBufDestroy(f.cmd);
            for (DkMemBlock m : {f.mem, f.jogo, f.tela}) if (m) dkMemBlockDestroy(m);
            f = {};
        }
        for (Imagem* i : {&jogo_, &tela_, &meio_, &meio2_}) {
            if (i->bloco) dkMemBlockDestroy(i->bloco);
            *i = {};
        }
        for (DkMemBlock* m : {&mem_cod_, &mem_desc_, &mem_dados_}) {
            if (*m) dkMemBlockDestroy(*m);
            *m = nullptr;
        }
        dkDeviceDestroy(dev_);
        dev_ = nullptr, fila_ = nullptr;
    }
};
}  // namespace

std::unique_ptr<Video> video_deko() { return std::make_unique<VideoDeko>(); }

}  // namespace rhemu
