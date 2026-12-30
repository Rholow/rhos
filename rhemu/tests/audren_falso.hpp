// RH-Emu — um audren de mentira para os testes (Prompt S, D-535): o pedaço da libnx que src/switch/som_audren.hpp usa,
// com o relógio na mão do teste. É o próprio código do Switch que roda por cima dele.
//
// O que ele imita, conferido na libnx 4.12 (nx/source/audio/driver.c e voice.c):
//  - o serviço de som prepara 240 amostras a cada 5 ms (48.000 por segundo), com ou sem som na fila;
//  - ele só conhece 4 buffers por voz, os que foram entregues no último audrvUpdate; os outros esperam no app;
//  - o app só fica sabendo que um buffer acabou no audrvUpdate seguinte;
//  - ele lê a memória, não o cache da CPU: o que não passou pelo armDCacheFlush sai como estava antes;
//  - sem buffer, sai zero na hora, sem descida nenhuma (o estalo de uma falta de verdade).
// Tudo o que sairia nas caixas de som fica em `saiu`.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

#ifdef _WIN32
// O MinGW não tem aligned_alloc, e o som_audren.hpp a solta com free. No Windows o teste só compila
// (se um dia rodar lá, o audrvMemPoolAdd daqui acusa a memória sem alinhamento).
inline void* aligned_alloc(std::size_t, std::size_t tamanho) { return std::malloc(tamanho); }
#endif

using u8 = uint8_t;
using u32 = uint32_t;
using u64 = uint64_t;
using s32 = int32_t;
using Result = uint32_t;
#define R_FAILED(r) ((r) != 0)
#define R_SUCCEEDED(r) ((r) == 0)

enum { AudioRendererOutputRate_32kHz = 0, AudioRendererOutputRate_48kHz = 1 };
enum PcmFormat { PcmFormat_Int16 = 2 };
enum AudioDriverWaveBufState { AudioDriverWaveBufState_Free, AudioDriverWaveBufState_Waiting, AudioDriverWaveBufState_Queued,
                               AudioDriverWaveBufState_Playing, AudioDriverWaveBufState_Done };
constexpr size_t AUDREN_MEMPOOL_ALIGNMENT = 0x1000;
constexpr uintptr_t AUDREN_BUFFER_ALIGNMENT = 0x40;
constexpr int AUDREN_FINAL_MIX_ID = 0;
#define AUDREN_DEFAULT_DEVICE_NAME "MainAudioOut"

struct AudioRendererConfig { int output_rate, num_voices, num_effects, num_sinks, num_mix_objs, num_mix_buffers; };
struct AudioDriverWaveBuf {
  const void* data_raw;
  u64 size;
  s32 start_sample_offset, end_sample_offset;
  const void* context_addr;
  u64 context_sz;
  AudioDriverWaveBufState state;
  bool is_looping;
  u32 sequence_id;
  AudioDriverWaveBuf* next;
};
struct AudioDriver { int nada; };

// O console de mentira: um só, porque a libnx também só tem um serviço de som.
struct AudrenFalso {
  static constexpr int kPasso = 240;              // amostras por canal a cada 5 ms
  static constexpr double kPassoS = 0.005;
  std::vector<int16_t> saiu;                       // tudo o que tocou, estéreo
  std::vector<uint8_t> seco;                       // um por passo de 5 ms: 1 = faltou som no meio dele, com a voz tocando
  double agora = 0;                                // segundos
  uint64_t passos = 0;
  bool ligado = false, tocando = false;
  int erros = 0;                                   // uso errado da libnx (buffer mandado duas vezes, fora do alinhamento...)
  float mistura[2][2] = {}, volume = 1;
  int canais = 0, taxa = 0;
  // o que a CPU escreveu e o que já está na memória que o serviço lê
  const uint8_t* mem = nullptr;
  std::vector<uint8_t> memoria;
  struct NoServico { const AudioDriverWaveBuf* w; const int16_t* d; s32 pos, fim; };
  std::vector<NoServico> servico;                  // até 4
  std::vector<AudioDriverWaveBuf*> app;            // a lista do driver: mandados e ainda não dados como tocados
  size_t entregues = 0;                            // quantos de `app` o serviço conhece (depois do audrvUpdate)
  unsigned consumidos = 0, vistos = 0;
  u32 tocadas = 0, tocadas_vistas = 0;             // amostras; o app só vê a conta no audrvUpdate
  bool ja_tocou = false;
  uint64_t seca_amostras = 0;                      // amostras de zero por falta de som, depois da primeira

  static AudrenFalso& um() { static AudrenFalso a; return a; }
  void zerar() { *this = AudrenFalso(); }

  const int16_t* na_memoria(const void* p, s32 o) const {
    const size_t b = static_cast<size_t>(static_cast<const uint8_t*>(p) - mem) + static_cast<size_t>(o) * 4;
    return reinterpret_cast<const int16_t*>(memoria.data() + b);
  }
  // O serviço prepara os próximos 5 ms.
  void passo() {
    bool faltou = false;
    for (int i = 0; i < kPasso; i++) {
      float e = 0, d = 0;
      if (tocando && !servico.empty()) {
        NoServico& s = servico.front();
        const int16_t* v = na_memoria(s.w->data_raw, s.pos);
        e = (v[0] * mistura[0][0] + v[1] * mistura[1][0]) * volume;
        d = (v[0] * mistura[0][1] + v[1] * mistura[1][1]) * volume;
        ja_tocou = true;
        tocadas++;
        if (++s.pos >= s.fim) servico.erase(servico.begin()), consumidos++;
      } else if (ja_tocou) {
        seca_amostras++, faltou = true;
      }
      const auto sat = [](float x) { return static_cast<int16_t>(x > 32767 ? 32767 : x < -32768 ? -32768 : x); };
      saiu.push_back(sat(e)), saiu.push_back(sat(d));
    }
    seco.push_back(faltou);
    passos++;
  }
  void avancar_ate(double t) {
    while (static_cast<double>(passos + 1) * kPassoS <= t) {
      agora = static_cast<double>(passos + 1) * kPassoS;
      if (ligado) passo();
      else passos++;
      if (acordar) acordar();
    }
    agora = t;
  }
  void (*acordar)() = nullptr;                     // a thread do som do app, a cada 5 ms (audrenWaitFrame)

  void entregar() {  // _audrvVoiceQueueWaveBufs: enche os 4 lugares
    while (entregues < app.size() && entregues < 4) app[entregues++]->state = AudioDriverWaveBufState_Queued;
  }
};

inline Result audrenInitialize(const AudioRendererConfig*) { return 0; }
inline void audrenExit() { AudrenFalso::um().ligado = false; }
inline Result audrenStartAudioRenderer() { AudrenFalso::um().ligado = true; return 0; }
inline Result audrvCreate(AudioDriver*, const AudioRendererConfig* c, int n) { return n < c->num_mix_buffers ? 1 : 0; }
inline void audrvClose(AudioDriver*) {}
inline int audrvMemPoolAdd(AudioDriver*, void* p, size_t n) {
  AudrenFalso& a = AudrenFalso::um();
  if (reinterpret_cast<uintptr_t>(p) % AUDREN_MEMPOOL_ALIGNMENT || n % AUDREN_MEMPOOL_ALIGNMENT) a.erros++;
  a.mem = static_cast<const uint8_t*>(p);
  a.memoria.assign(n, 0xAA);                       // lixo até o primeiro flush
  return 0;
}
inline bool audrvMemPoolAttach(AudioDriver*, int) { return true; }
inline int audrvDeviceSinkAdd(AudioDriver*, const char*, int, const u8*) { return 0; }
inline void armDCacheFlush(const void* p, size_t n) {
  AudrenFalso& a = AudrenFalso::um();
  if (!a.mem) return;                              // antes do audrvMemPoolAdd: o teste guarda a memória depois
  std::memcpy(a.memoria.data() + (static_cast<const uint8_t*>(p) - a.mem), p, n);
}
inline bool audrvVoiceInit(AudioDriver*, int, int canais, PcmFormat f, int taxa) {
  AudrenFalso& a = AudrenFalso::um();
  a.canais = canais, a.taxa = taxa;
  if (f != PcmFormat_Int16 || canais != 2 || taxa != 48000) a.erros++;
  return true;
}
inline void audrvVoiceSetDestinationMix(AudioDriver*, int, int) {}
inline void audrvVoiceSetMixFactor(AudioDriver*, int, float g, int de, int para) { AudrenFalso::um().mistura[de][para] = g; }
inline void audrvVoiceSetVolume(AudioDriver*, int, float v) { AudrenFalso::um().volume = v; }
inline void audrvVoiceStart(AudioDriver*, int) { AudrenFalso::um().tocando = true; }
inline void audrvVoiceStop(AudioDriver*, int) {
  AudrenFalso& a = AudrenFalso::um();
  a.tocando = false;
  for (auto* w : a.app) w->state = AudioDriverWaveBufState_Done;
  a.app.clear(), a.servico.clear(), a.entregues = 0, a.vistos = a.consumidos;
}
inline bool audrvVoiceIsPlaying(AudioDriver*, int) { return AudrenFalso::um().tocando && !AudrenFalso::um().app.empty(); }
inline bool audrvVoiceAddWaveBuf(AudioDriver*, int, AudioDriverWaveBuf* w) {
  AudrenFalso& a = AudrenFalso::um();
  if ((w->state != AudioDriverWaveBufState_Free && w->state != AudioDriverWaveBufState_Done) ||
      reinterpret_cast<uintptr_t>(w->data_raw) % AUDREN_BUFFER_ALIGNMENT || w->end_sample_offset <= w->start_sample_offset)
    return a.erros++, false;
  w->state = AudioDriverWaveBufState_Waiting;
  a.app.push_back(w);
  a.entregar();
  return true;
}
inline u32 audrvVoiceGetPlayedSampleCount(AudioDriver*, int) { return AudrenFalso::um().tocadas_vistas; }
inline Result audrvUpdate(AudioDriver*) {
  AudrenFalso& a = AudrenFalso::um();
  // O serviço recebe os que foram postos nos 4 lugares desde a última vez.
  for (size_t i = a.consumidos - a.vistos + a.servico.size(); i < a.entregues; i++) {
    const AudioDriverWaveBuf* w = a.app[i];
    a.servico.push_back({w, nullptr, w->start_sample_offset, w->end_sample_offset});
  }
  a.tocadas_vistas = a.tocadas;
  // E conta quantos já tocou.
  for (; a.vistos != a.consumidos; a.vistos++) {
    a.app.front()->state = AudioDriverWaveBufState_Done;
    a.app.erase(a.app.begin());
    a.entregues--;
  }
  if (!a.app.empty()) a.app.front()->state = AudioDriverWaveBufState_Playing;
  a.entregar();   // estes só chegam ao serviço no próximo audrvUpdate, como na libnx
  return 0;
}
