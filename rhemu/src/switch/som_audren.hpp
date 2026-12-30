// RH-Emu — o som do Switch: a fila de som (src/app/fila_som.hpp) no audren, pelo driver da libnx.
//
// Num arquivo só dele para os testes rodarem este mesmo código no PC, com um audren de mentira (tests/audren_falso.hpp)
// no lugar da libnx (Prompt S, D-535). Quem inclui já incluiu o <switch.h> ou o audren de mentira.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "../app/fila_som.hpp"
#include "../app/registro.hpp"

namespace rhemu::app {

class AudioAudren {
 public:
  static constexpr int NumBuffers = 10;
  static constexpr int AmostrasPorBuffer = 512;  // 10,7 ms a 48 kHz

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
    RLOG("Som: audren 48 kHz, %d buffers de %d amostras", NumBuffers, AmostrasPorBuffer);
    return true;
  }

  void encerrar() {
    if (drv_ok_) {
      audrvVoiceStop(&drv_, 0);
      audrvClose(&drv_);
    }
    if (ren_) audrenExit();
    std::free(mem_);
    mem_ = nullptr;
    ok_ = drv_ok_ = ren_ = false;
  }

  // D-179: a fila (src/app/fila_som.hpp) tira só o excesso quando enche e desce até zero quando o jogo atrasa.
  void enviar(const int16_t* a, size_t n) {
    if (!ok_) return;
    fila_som_.entrar(a, n);
    fila_som_.descarregar(
        [this] {
          for (int i = 0; i < NumBuffers; i++)
            if (wb_[i].state == AudioDriverWaveBufState_Free || wb_[i].state == AudioDriverWaveBufState_Done) return i;
          return -1;
        },
        [this](int i, const int16_t* dados) {
          int16_t* dst = mem_ + i * AmostrasPorBuffer * 2;
          std::memcpy(dst, dados, AmostrasPorBuffer * 2 * sizeof(int16_t));
          armDCacheFlush(dst, AmostrasPorBuffer * 2 * sizeof(int16_t));
          audrvVoiceAddWaveBuf(&drv_, 0, &wb_[i]);
        },
        [this] { return fila(); });
    int na_fila = fila();
    if (na_fila == 0 && tinha_fila_ && !fila_som_.em_silencio()) faltas_++;  // a seca sem a descida
    tinha_fila_ = na_fila > 0;
    if (!audrvVoiceIsPlaying(&drv_, 0)) audrvVoiceStart(&drv_, 0);
    audrvUpdate(&drv_);
  }

  double ocupacao() const { return ok_ ? fila_som_.ocupacao(fila()) : 0.5; }
  // Faltas: a fila esvaziou ou o som desceu até zero porque o jogo atrasou.
  unsigned faltas() const { return faltas_ + fila_som_.silencios(); }
  unsigned long long descartadas() const { return fila_som_.descartadas(); }

 private:
  AudioDriver drv_{};
  AudioDriverWaveBuf wb_[NumBuffers]{};
  int16_t* mem_ = nullptr;
  size_t tam_ = 0;
  bool ok_ = false, drv_ok_ = false, ren_ = false, tinha_fila_ = false;
  unsigned faltas_ = 0;
  FilaSom fila_som_{AmostrasPorBuffer, NumBuffers};

  int fila() const {
    int n = 0;
    for (const auto& w : wb_)
      if (w.state == AudioDriverWaveBufState_Queued || w.state == AudioDriverWaveBufState_Playing ||
          w.state == AudioDriverWaveBufState_Waiting)
        n++;
    return n;
  }
  bool falha(const char* o_que, Result rc) {
    RLOG("ERRO no som: %s (0x%x); o app segue sem som", o_que, rc);
    return false;
  }
};

}  // namespace rhemu::app
