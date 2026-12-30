// RH-Emu — o som do Switch: a fila de som (src/app/fila_som.hpp) no audren, pelo driver da libnx.
//
// Num arquivo só dele para os testes rodarem este mesmo código no PC, com um audren de mentira (tests/audren_falso.hpp)
// no lugar da libnx (Prompt S, D-535). Quem inclui já incluiu o <switch.h> ou o audren de mentira.
//
// O serviço de som prepara 5 ms por vez, conhece no máximo 4 buffers por voz e só recebe buffer novo no audrvUpdate. Até a
// v0.4 o app falava com ele uma vez por quadro do jogo (16,7 ms), e ele secava várias vezes por segundo com a fila do app
// cheia: era o ruído de todos os consoles (D-535). Agora uma thread só do som repõe os 4 buffers a cada 5 ms (D-536).
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

#include "../app/fila_som.hpp"
#include "../app/registro.hpp"

namespace rhemu::app {

class AudioAudren {
 public:
  static constexpr int NumBuffers = 4;           // o que o serviço conhece por voz
  static constexpr int AmostrasPorBuffer = 480;  // 10 ms a 48 kHz: dois passos do serviço

  bool iniciar() {
    static const AudioRendererConfig cfg = {
        .output_rate = AudioRendererOutputRate_48kHz,
        .num_voices = 4,
        .num_effects = 0,
        .num_sinks = 1,
        .num_mix_objs = 1,
        .num_mix_buffers = 2,
    };
    Result rc = audrenInitialize(&cfg);
    if (R_FAILED(rc)) return falha("audrenInitialize", rc);
    ren_ = true;
    rc = audrvCreate(&drv_, &cfg, 2);
    if (R_FAILED(rc)) return falha("audrvCreate", rc);
    drv_ok_ = true;
    tam_ = (NumBuffers * AmostrasPorBuffer * 2 * sizeof(int16_t) + (AUDREN_MEMPOOL_ALIGNMENT - 1)) &
           ~static_cast<size_t>(AUDREN_MEMPOOL_ALIGNMENT - 1);
    mem_ = static_cast<int16_t*>(aligned_alloc(AUDREN_MEMPOOL_ALIGNMENT, tam_));
    if (!mem_) return falha("memória do som", 0);
    std::memset(mem_, 0, tam_);
    armDCacheFlush(mem_, tam_);
    int pool = audrvMemPoolAdd(&drv_, mem_, tam_);
    audrvMemPoolAttach(&drv_, pool);
    static const u8 canais[] = {0, 1};
    audrvDeviceSinkAdd(&drv_, AUDREN_DEFAULT_DEVICE_NAME, 2, canais);
    rc = audrvUpdate(&drv_);
    if (R_FAILED(rc)) return falha("audrvUpdate", rc);
    rc = audrenStartAudioRenderer();
    if (R_FAILED(rc)) return falha("audrenStartAudioRenderer", rc);
    audrvVoiceInit(&drv_, 0, 2, PcmFormat_Int16, 48000);
    audrvVoiceSetDestinationMix(&drv_, 0, AUDREN_FINAL_MIX_ID);
    audrvVoiceSetMixFactor(&drv_, 0, 1.0f, 0, 0);
    audrvVoiceSetMixFactor(&drv_, 0, 0.0f, 0, 1);
    audrvVoiceSetMixFactor(&drv_, 0, 0.0f, 1, 0);
    audrvVoiceSetMixFactor(&drv_, 0, 1.0f, 1, 1);
    audrvVoiceStart(&drv_, 0);
    for (int i = 0; i < NumBuffers; i++) {
      wb_[i] = {};
      wb_[i].data_raw = mem_;
      wb_[i].size = tam_;
      wb_[i].start_sample_offset = i * AmostrasPorBuffer;
      wb_[i].end_sample_offset = (i + 1) * AmostrasPorBuffer;
    }
    ok_ = true;
#ifdef __SWITCH__
    // Prioridade acima da do jogo (0x2C) e da tradução (0x3B): ela acorda, repõe os buffers em microssegundos e dorme.
    for (const int prioridade : {0x2B, 0x2C})
      for (const int nucleo : {1, 2, -2})
        if (!fio_ok_ && R_SUCCEEDED(threadCreate(&fio_, entrada_, this, nullptr, 0x4000, prioridade, nucleo))) {
          fio_ok_ = R_SUCCEEDED(threadStart(&fio_));
          if (!fio_ok_) threadClose(&fio_);
        }
    com_fio = fio_ok_;
#endif
    RLOG("Som: audren 48 kHz, %d buffers de %d amostras, %s", NumBuffers, AmostrasPorBuffer,
         com_fio ? "repostos a cada 5 ms por uma thread" : "repostos a cada quadro (a thread do som não abriu)");
    return true;
  }

  void encerrar() {
#ifdef __SWITCH__
    if (fio_ok_) {
      sair_ = true;
      threadWaitForExit(&fio_);
      threadClose(&fio_);
      fio_ok_ = false;
    }
#endif
    if (drv_ok_) {
      audrvVoiceStop(&drv_, 0);
      audrvClose(&drv_);
    }
    if (ren_) audrenExit();
    std::free(mem_);
    mem_ = nullptr;
    ok_ = drv_ok_ = ren_ = false;
  }

  // Som novo do jogo. Quem conversa com o serviço é a thread do som; sem ela, repõe aqui mesmo.
  void enviar(const int16_t* a, size_t n) {
    if (!ok_) return;
    fila_.entrar(a, n);
    if (!com_fio) passo();
  }

  // Uma volta da thread do som: repõe os buffers que já tocaram.
  void passo() {
    audrvUpdate(&drv_);   // primeiro, o que tocou até agora; sem isto, a conta fica 5 ms atrás
    int resta = 0;
    for (int i = 0; i < NumBuffers; i++)
      if (ocupado(wb_[i])) resta += tam_bloco(i);
      else if (na_mao_[i]) tocadas_ += static_cast<u32>(tam_bloco(i)), na_mao_[i] = false;
    // O quanto do buffer de agora já tocou, pela conta do serviço: no máximo um buffer, se ela vier errada.
    const u32 conta = audrvVoiceGetPlayedSampleCount(&drv_, 0);
    if (resta == 0) {
      if (tocou_) fila_.secou();
      tocadas_ = conta;
    } else {
      resta -= std::clamp(static_cast<int>(conta - tocadas_), 0, std::min(resta, AmostrasPorBuffer) - 1);
    }
    for (int i = 0; i < NumBuffers; i++) {
      if (ocupado(wb_[i])) continue;
      int16_t* dst = mem_ + i * AmostrasPorBuffer * 2;
      const int b = fila_.tirar(dst, AmostrasPorBuffer, resta);
      if (!b) break;
      armDCacheFlush(dst, static_cast<size_t>(b) * 2 * sizeof(int16_t));
      wb_[i].end_sample_offset = wb_[i].start_sample_offset + b;
      if (!audrvVoiceAddWaveBuf(&drv_, 0, &wb_[i])) break;
      na_mao_[i] = tocou_ = true;
      resta += b;
      if (gravando_) gravar_bloco(dst, b);
    }
    fila_.no_servico(resta);
    if (!audrvVoiceIsPlaying(&drv_, 0)) audrvVoiceStart(&drv_, 0);
    audrvUpdate(&drv_);
  }

  double ocupacao() const { return ok_ ? fila_.ocupacao() : 0.5; }
  // Faltas: o som desceu até zero, ou o serviço secou, porque o jogo atrasou.
  unsigned faltas() const { return fila_.faltas(); }
  FilaSom::Medida medida(bool zerar) { return fila_.medida(zerar); }

  // "Teste de som" (D-541): guarda uma cópia do que foi mandado ao serviço, até `max` amostras.
  void gravar(size_t max) {
    std::lock_guard<std::mutex> l(mu_gravado_);
    gravado_.clear();
    gravado_.reserve(max * 2);
    max_gravado_ = max;
    gravando_ = max > 0;
  }
  std::vector<int16_t> gravado() {
    std::lock_guard<std::mutex> l(mu_gravado_);
    gravando_ = false;
    return std::move(gravado_);
  }

  bool com_fio = false;   // os testes ligam e chamam passo() no lugar da thread

 private:
  AudioDriver drv_{};
  AudioDriverWaveBuf wb_[NumBuffers]{};
  int16_t* mem_ = nullptr;
  size_t tam_ = 0;
  bool ok_ = false, drv_ok_ = false, ren_ = false, tocou_ = false;
  bool na_mao_[NumBuffers] = {};   // mandado ao serviço e ainda não contado como tocado
  u32 tocadas_ = 0;                // amostras dos buffers que já terminaram
  FilaSom fila_;
  std::atomic<bool> gravando_{false};
  std::mutex mu_gravado_;
  std::vector<int16_t> gravado_;
  size_t max_gravado_ = 0;
#ifdef __SWITCH__
  Thread fio_{};
  bool fio_ok_ = false;
  std::atomic<bool> sair_{false};
  static void entrada_(void* p) {
    auto* eu = static_cast<AudioAudren*>(p);
    while (!eu->sair_) {
      eu->passo();
      // O próximo passo do serviço (5 ms). Com prazo: no sono ou ao sair, ele pode não avisar mais.
      if (R_FAILED(eventWait(audrenGetFrameEvent(), 100'000'000))) svcSleepThread(5'000'000);
    }
  }
#endif

  static bool ocupado(const AudioDriverWaveBuf& w) { return w.state != AudioDriverWaveBufState_Free && w.state != AudioDriverWaveBufState_Done; }
  int tam_bloco(int i) const { return wb_[i].end_sample_offset - wb_[i].start_sample_offset; }
  void gravar_bloco(const int16_t* d, int n) {
    std::lock_guard<std::mutex> l(mu_gravado_);
    if (gravado_.size() < max_gravado_ * 2) gravado_.insert(gravado_.end(), d, d + n * 2);
  }
  bool falha(const char* o_que, Result rc) {
    RLOG("ERRO no som: %s (0x%x); o app segue sem som", o_que, rc);
    return false;
  }
};

}  // namespace rhemu::app
