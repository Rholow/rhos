// Núcleo libretro de teste (só para os testes do RH-Emu): imita o jeito do LRPS2 com o patch
// patches/lrps2/0001 — uma thread "EE" e uma "MTVU" trabalham a cada quadro e o "GS" roda na
// thread que chama retro_run. Determinístico; declara a opção "teste_cor" (opções v2).
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include "../third_party/libretro/libretro.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define EXPORTA extern "C" __declspec(dllexport)
#else
#include <pthread.h>
#define EXPORTA extern "C" __attribute__((visibility("default")))
#endif

namespace {

retro_environment_t ambiente;
retro_video_refresh_t video;
retro_audio_sample_batch_t audio_lote;
retro_input_state_t entrada;
retro_input_poll_t sondar;
retro_log_printf_t registro = nullptr;

constexpr unsigned L = 256, A = 224;
uint32_t tela[L * A];
uint8_t sram[512];
uint64_t quadro = 0;
uint32_t semente = 0, cor = 0, ee_acc = 1, vu_acc = 1;

void nomear(const char* nome) {
#if defined(_WIN32)
  using F = HRESULT(WINAPI*)(HANDLE, PCWSTR);
  F f = reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetThreadDescription")));
  wchar_t w[32];
  size_t i = 0;
  for (; nome[i] && i < 31; i++) w[i] = static_cast<wchar_t>(nome[i]);
  w[i] = 0;
  if (f) f(GetCurrentThread(), w);
#elif defined(__linux__)
  pthread_setname_np(pthread_self(), nome);
#endif
}

uint32_t trabalho(uint32_t x, int n) {
  for (int i = 0; i < n; i++) x = x * 1664525u + 1013904223u;
  return x;
}

// Uma thread trabalhadora: espera o pedido do quadro, trabalha, avisa que acabou.
struct Trabalhadora {
  std::thread t;
  std::mutex m;
  std::condition_variable cv;
  uint64_t pedido = 0, feito = 0;
  bool sair = false;
  uint32_t* acc;
  int carga;
  const char* nome;

  void iniciar(const char* n, uint32_t* a, int c) {
    nome = n;
    acc = a;
    carga = c;
    t = std::thread([this] {
      nomear(nome);
      std::unique_lock<std::mutex> lk(m);
      for (;;) {
        cv.wait(lk, [this] { return sair || pedido > feito; });
        if (sair) return;
        lk.unlock();
        *acc = trabalho(*acc, carga);
        lk.lock();
        feito++;
        cv.notify_all();
      }
    });
  }
  void pedir() {
    std::lock_guard<std::mutex> g(m);
    pedido++;
    cv.notify_all();
  }
  void esperar() {
    std::unique_lock<std::mutex> lk(m);
    cv.wait(lk, [this] { return feito == pedido; });
  }
  void parar() {
    {
      std::lock_guard<std::mutex> g(m);
      sair = true;
      cv.notify_all();
    }
    if (t.joinable()) t.join();
  }
};

Trabalhadora ee, mtvu;

void ler_opcoes() {
  retro_variable v{"teste_cor", nullptr};
  if (ambiente(RETRO_ENVIRONMENT_GET_VARIABLE, &v) && v.value) cor = static_cast<uint32_t>(std::strtoul(v.value, nullptr, 10));
}

}  // namespace

EXPORTA void retro_set_environment(retro_environment_t cb) {
  ambiente = cb;
  static retro_core_option_v2_definition defs[] = {
      {"teste_cor", "Cor", nullptr, "Cor da imagem", nullptr, nullptr, {{"0", nullptr}, {"1", nullptr}, {"7", nullptr}, {nullptr, nullptr}}, "0"},
      {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, {{nullptr, nullptr}}, nullptr}};
  static retro_core_option_v2_category cats[] = {{nullptr, nullptr, nullptr}};
  static retro_core_options_v2 opcoes = {cats, defs};
  static retro_log_callback lc;
  if (cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &lc)) registro = lc.log;
  unsigned versao = 0;
  if (cb(RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION, &versao) && versao >= 2) cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, &opcoes);
}
EXPORTA void retro_set_video_refresh(retro_video_refresh_t cb) { video = cb; }
EXPORTA void retro_set_audio_sample(retro_audio_sample_t) {}
EXPORTA void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio_lote = cb; }
EXPORTA void retro_set_input_poll(retro_input_poll_t cb) { sondar = cb; }
EXPORTA void retro_set_input_state(retro_input_state_t cb) { entrada = cb; }
EXPORTA unsigned retro_api_version(void) { return RETRO_API_VERSION; }
EXPORTA void retro_init(void) {
  ee.iniciar("EE", &ee_acc, 400000);
  mtvu.iniciar("MTVU", &vu_acc, 200000);
}
EXPORTA void retro_deinit(void) {
  ee.parar();
  mtvu.parar();
}
EXPORTA void retro_get_system_info(retro_system_info* i) {
  std::memset(i, 0, sizeof *i);
  i->library_name = "teste-libretro";
  i->library_version = "1";
  i->valid_extensions = "bin";
  i->need_fullpath = false;
}
EXPORTA void retro_get_system_av_info(retro_system_av_info* i) {
  std::memset(i, 0, sizeof *i);
  i->timing.fps = 60.0;
  i->timing.sample_rate = 48000.0;
  i->geometry.base_width = i->geometry.max_width = L;
  i->geometry.base_height = i->geometry.max_height = A;
  i->geometry.aspect_ratio = 4.0f / 3.0f;
}
EXPORTA void retro_set_controller_port_device(unsigned, unsigned) {}
EXPORTA void retro_reset(void) {
  quadro = 0;
  ee_acc = vu_acc = 1;
}
EXPORTA void retro_run(void) {
  bool mudou = false;
  if (ambiente(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &mudou) && mudou) ler_opcoes();
  sondar();
  int16_t mascara = entrada(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_MASK);
  if (mascara & (1 << RETRO_DEVICE_ID_JOYPAD_A)) sram[quadro % sizeof sram]++;
  ee.pedir();
  mtvu.pedir();
  // "GS" na thread do retro_run.
  uint32_t gs = trabalho(static_cast<uint32_t>(quadro), 300000);
  ee.esperar();
  mtvu.esperar();
  for (unsigned y = 0; y < A; y++)
    for (unsigned x = 0; x < L; x++)
      tela[y * L + x] = (x * y + static_cast<uint32_t>(quadro)) ^ semente ^ (ee_acc & 0xFF) ^ ((vu_acc & 0xFF) << 8) ^ (cor << 16) ^ (gs & 0x10);
  video(tela, L, A, L * 4);
  int16_t som[800 * 2];
  for (int i = 0; i < 800 * 2; i++) som[i] = static_cast<int16_t>((quadro * 800 + i) & 0x3FF);
  audio_lote(som, 800);
  // Imita as linhas do perfilador interno do LRPS2 (-DPROFILER=ON), a cada 60 quadros.
  if (registro && quadro % 60 == 59) {
    registro(RETRO_LOG_INFO, "[profile] 60 frames in %.1f ms wall (%.2f ms/frame)\n", 30.0, 0.5);
    registro(RETRO_LOG_INFO, "[profile]   %-12s %8.2f ms raw  %8.2f ms net  %6.2f%%  %10llu calls  %7.0f ns/call\n",
             "SPU2 mix", 1.25, 1.20, 4.0, 60ull, 20000.0);
    registro(RETRO_LOG_INFO, "[profile]   %-12s %8.2f ms raw  %8.2f ms net  %6.2f%%  %10llu calls  %7.0f ns/call\n",
             "VU1", 3.10, 3.00, 10.0, 600ull, 5000.0);
  }
  quadro++;
}
EXPORTA size_t retro_serialize_size(void) { return sizeof quadro + sizeof ee_acc + sizeof vu_acc + sizeof sram; }
EXPORTA bool retro_serialize(void* d, size_t n) {
  if (n < retro_serialize_size()) return false;
  uint8_t* p = static_cast<uint8_t*>(d);
  std::memcpy(p, &quadro, sizeof quadro);
  std::memcpy(p + 8, &ee_acc, 4);
  std::memcpy(p + 12, &vu_acc, 4);
  std::memcpy(p + 16, sram, sizeof sram);
  return true;
}
EXPORTA bool retro_unserialize(const void* d, size_t n) {
  if (n < retro_serialize_size()) return false;
  const uint8_t* p = static_cast<const uint8_t*>(d);
  std::memcpy(&quadro, p, sizeof quadro);
  std::memcpy(&ee_acc, p + 8, 4);
  std::memcpy(&vu_acc, p + 12, 4);
  std::memcpy(sram, p + 16, sizeof sram);
  return true;
}
EXPORTA void retro_cheat_reset(void) {}
EXPORTA void retro_cheat_set(unsigned, bool, const char*) {}
EXPORTA bool retro_load_game(const retro_game_info* g) {
  if (!g || !g->data) return false;
  semente = 0;
  const uint8_t* p = static_cast<const uint8_t*>(g->data);
  for (size_t i = 0; i < g->size; i++) semente = semente * 31 + p[i];
  retro_pixel_format f = RETRO_PIXEL_FORMAT_XRGB8888;
  if (!ambiente(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &f)) return false;
  ler_opcoes();
  retro_reset();
  return true;
}
EXPORTA bool retro_load_game_special(unsigned, const retro_game_info*, size_t) { return false; }
EXPORTA void retro_unload_game(void) {}
EXPORTA unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }
EXPORTA void* retro_get_memory_data(unsigned id) { return id == RETRO_MEMORY_SAVE_RAM ? sram : nullptr; }
EXPORTA size_t retro_get_memory_size(unsigned id) { return id == RETRO_MEMORY_SAVE_RAM ? sizeof sram : 0; }
