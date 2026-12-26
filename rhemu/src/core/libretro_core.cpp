// RH-Emu — adaptador libretro (carga dinâmica, ambiente, vídeo, som, entrada, estados, medidor).
#include "rhemu/libretro_core.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "../../third_party/libretro/libretro.h"
#include "rhemu/util.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif !defined(__SWITCH__)
#include <dlfcn.h>
#endif

namespace rhemu {

// ---------------------------------------------------------------- registro

static std::mutex g_registro_mutex;
static std::function<void(int, const std::string&)> g_registro;

void definir_registro(std::function<void(int, const std::string&)> f) {
  std::lock_guard<std::mutex> g(g_registro_mutex);
  g_registro = std::move(f);
}

void registrar(int nivel, const std::string& texto) {
  std::lock_guard<std::mutex> g(g_registro_mutex);
  if (g_registro) {
    g_registro(nivel, texto);
  } else if (nivel >= 2) {
    std::fprintf(stderr, "%s%s\n", nivel == 3 ? "erro: " : nivel == 2 ? "aviso: " : "", texto.c_str());
  }
}

// ---------------------------------------------------------------- biblioteca dinâmica

#if defined(__SWITCH__)
static void* abrir_lib(const std::string&, std::string& erro) {
  erro = "o Switch homebrew não carrega bibliotecas dinâmicas (núcleos libretro só no PC)";
  return nullptr;
}
static void* simbolo(void*, const char*) { return nullptr; }
static void fechar_lib(void*) {}
#elif defined(_WIN32)
static void* abrir_lib(const std::string& caminho, std::string& erro) {
  int n = MultiByteToWideChar(CP_UTF8, 0, caminho.c_str(), -1, nullptr, 0);
  std::wstring w(static_cast<size_t>(n > 0 ? n : 1), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, caminho.c_str(), -1, w.data(), n);
  // A pasta do núcleo entra na busca das DLLs dele.
  HMODULE h = LoadLibraryExW(w.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
  if (!h) {
    erro = "não consegui carregar " + caminho + " (erro " + std::to_string(GetLastError()) + ")";
    return nullptr;
  }
  return reinterpret_cast<void*>(h);
}
static void* simbolo(void* lib, const char* nome) {
  return reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(lib), nome));
}
static void fechar_lib(void* lib) { FreeLibrary(reinterpret_cast<HMODULE>(lib)); }
#else
static void* abrir_lib(const std::string& caminho, std::string& erro) {
  std::string c = caminho;
  if (c.find('/') == std::string::npos) c = "./" + c;
  void* h = dlopen(c.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!h) erro = std::string("não consegui carregar ") + caminho + ": " + dlerror();
  return h;
}
static void* simbolo(void* lib, const char* nome) { return dlsym(lib, nome); }
static void fechar_lib(void* lib) { dlclose(lib); }
#endif

// ---------------------------------------------------------------- símbolos

struct NucleoLibretro::Simbolos {
  void (*set_environment)(retro_environment_t);
  void (*set_video_refresh)(retro_video_refresh_t);
  void (*set_audio_sample)(retro_audio_sample_t);
  void (*set_audio_sample_batch)(retro_audio_sample_batch_t);
  void (*set_input_poll)(retro_input_poll_t);
  void (*set_input_state)(retro_input_state_t);
  void (*init)(void);
  void (*deinit)(void);
  unsigned (*api_version)(void);
  void (*get_system_info)(retro_system_info*);
  void (*get_system_av_info)(retro_system_av_info*);
  void (*set_controller_port_device)(unsigned, unsigned);
  void (*reset)(void);
  void (*run)(void);
  size_t (*serialize_size)(void);
  bool (*serialize)(void*, size_t);
  bool (*unserialize)(const void*, size_t);
  void (*cheat_reset)(void);
  void (*cheat_set)(unsigned, bool, const char*);
  bool (*load_game)(const retro_game_info*);
  void (*unload_game)(void);
  void* (*get_memory_data)(unsigned);
  size_t (*get_memory_size)(unsigned);
};

// O núcleo libretro só aceita funções C sem contexto: um adaptador ativo por vez.
static std::atomic<NucleoLibretro*> g_atual{nullptr};

struct NucleoLibretro::Ponte {
  static bool ambiente(unsigned cmd, void* dados) {
    NucleoLibretro* n = g_atual.load();
    return n ? n->ambiente(cmd, dados) : false;
  }
  static void video(const void* dados, unsigned w, unsigned h, size_t passo) {
    NucleoLibretro* n = g_atual.load();
    if (!n || !n->saida_) return;
    auto t0 = std::chrono::steady_clock::now();
    Quadro q;
    q.pixels = (dados == RETRO_HW_FRAME_BUFFER_VALID) ? nullptr : dados;
    q.largura = w;
    q.altura = h;
    q.passo = passo;
    q.formato = n->formato_;
    n->saida_->video(q);
    n->frontend_ms_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  }
  static void amostra(int16_t l, int16_t r) {
    NucleoLibretro* n = g_atual.load();
    if (!n || !n->saida_) return;
    n->audio_solto_.push_back(l);
    n->audio_solto_.push_back(r);
  }
  static size_t lote(const int16_t* d, size_t quadros) {
    NucleoLibretro* n = g_atual.load();
    if (!n || !n->saida_) return quadros;
    auto t0 = std::chrono::steady_clock::now();
    n->saida_->audio(d, quadros);
    n->frontend_ms_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return quadros;
  }
  static void sondar() {}
  static int16_t estado(unsigned porta, unsigned dispositivo, unsigned indice, unsigned id) {
    NucleoLibretro* n = g_atual.load();
    if (!n || porta >= MaxJogadores) return 0;
    const EntradaJogador& j = n->entrada_.jogador[porta];
    switch (dispositivo & RETRO_DEVICE_MASK) {
      case RETRO_DEVICE_JOYPAD:
        if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return static_cast<int16_t>(j.botoes & 0xFFFF);
        return (id < TotalBotoes && (j.botoes >> id) & 1) ? 1 : 0;
      case RETRO_DEVICE_ANALOG:
        if (indice < 2 && id < 2) return j.analogico[indice][id];
        return 0;
      default:
        return 0;
    }
  }
  static void log(enum retro_log_level nivel, const char* fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    std::string s = buf;
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    registrar(static_cast<int>(nivel), "[núcleo] " + s);
  }
  static bool vibrar(unsigned, enum retro_rumble_effect, uint16_t) { return true; }
  static retro_time_t usec() {
    return std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
  }
  static retro_perf_tick_t contador() {
    return static_cast<retro_perf_tick_t>(std::chrono::steady_clock::now().time_since_epoch().count());
  }
  static uint64_t cpu_features() { return 0; }
  static void perf_nada(struct retro_perf_counter*) {}
  static void perf_log() {}
};

static retro_log_callback g_log_cb = {&NucleoLibretro::Ponte::log};
static retro_rumble_interface g_rumble = {&NucleoLibretro::Ponte::vibrar};
static retro_perf_callback g_perf = {&NucleoLibretro::Ponte::usec,         &NucleoLibretro::Ponte::cpu_features,
                                     &NucleoLibretro::Ponte::contador,     &NucleoLibretro::Ponte::perf_nada,
                                     &NucleoLibretro::Ponte::perf_nada,    &NucleoLibretro::Ponte::perf_nada,
                                     &NucleoLibretro::Ponte::perf_log};

// ---------------------------------------------------------------- abrir / fechar

std::unique_ptr<NucleoLibretro> NucleoLibretro::abrir(const std::string& caminho, const Pastas& pastas,
                                                      std::string& erro) {
  if (g_atual.load()) {
    erro = "já há um núcleo libretro aberto";
    return nullptr;
  }
  std::unique_ptr<NucleoLibretro> n(new NucleoLibretro());
  n->caminho_ = caminho;
  n->pastas_ = pastas;
  n->lib_ = abrir_lib(caminho, erro);
  if (!n->lib_) return nullptr;
  n->s_ = std::make_unique<Simbolos>();
  Simbolos& s = *n->s_;
  bool ok = true;
  auto pegar = [&](auto& ptr, const char* nome) {
    void* p = simbolo(n->lib_, nome);
    if (!p) {
      ok = false;
      erro = std::string("o núcleo não tem a função ") + nome + " (não é um núcleo libretro?)";
    }
    ptr = reinterpret_cast<std::remove_reference_t<decltype(ptr)>>(p);
  };
  pegar(s.set_environment, "retro_set_environment");
  pegar(s.set_video_refresh, "retro_set_video_refresh");
  pegar(s.set_audio_sample, "retro_set_audio_sample");
  pegar(s.set_audio_sample_batch, "retro_set_audio_sample_batch");
  pegar(s.set_input_poll, "retro_set_input_poll");
  pegar(s.set_input_state, "retro_set_input_state");
  pegar(s.init, "retro_init");
  pegar(s.deinit, "retro_deinit");
  pegar(s.api_version, "retro_api_version");
  pegar(s.get_system_info, "retro_get_system_info");
  pegar(s.get_system_av_info, "retro_get_system_av_info");
  pegar(s.set_controller_port_device, "retro_set_controller_port_device");
  pegar(s.reset, "retro_reset");
  pegar(s.run, "retro_run");
  pegar(s.serialize_size, "retro_serialize_size");
  pegar(s.serialize, "retro_serialize");
  pegar(s.unserialize, "retro_unserialize");
  pegar(s.cheat_reset, "retro_cheat_reset");
  pegar(s.cheat_set, "retro_cheat_set");
  pegar(s.load_game, "retro_load_game");
  pegar(s.unload_game, "retro_unload_game");
  pegar(s.get_memory_data, "retro_get_memory_data");
  pegar(s.get_memory_size, "retro_get_memory_size");
  if (!ok) return nullptr;
  if (s.api_version() != RETRO_API_VERSION) {
    erro = "versão da API libretro diferente (" + std::to_string(s.api_version()) + ")";
    return nullptr;
  }
  retro_system_info si{};
  s.get_system_info(&si);
  n->info_.nome = si.library_name ? si.library_name : "";
  n->info_.versao = si.library_version ? si.library_version : "";
  n->info_.extensoes = si.valid_extensions ? si.valid_extensions : "";
  n->precisa_caminho_ = si.need_fullpath;

  criar_pastas(pastas.bios);
  criar_pastas(pastas.saves);
  criar_pastas(pastas.dados);
  n->pasta_bios_ = pastas.bios;
  n->pasta_saves_ = pastas.saves;
  n->pasta_dados_ = pastas.dados;
  n->regras_ = regras_de_fabrica(n->info_.nome + " " + nome_sem_extensao(caminho));

  g_atual.store(n.get());
  s.set_environment(&Ponte::ambiente);
  s.set_video_refresh(&Ponte::video);
  s.set_audio_sample(&Ponte::amostra);
  s.set_audio_sample_batch(&Ponte::lote);
  s.set_input_poll(&Ponte::sondar);
  s.set_input_state(&Ponte::estado);
  s.init();
  n->iniciado_ = true;
  registrar(1, "núcleo " + n->info_.nome + " " + n->info_.versao + " carregado de " + caminho);
  return n;
}

NucleoLibretro::~NucleoLibretro() {
  if (s_) {
    if (jogo_carregado_) s_->unload_game();
    if (iniciado_) s_->deinit();
  }
  if (g_atual.load() == this) g_atual.store(nullptr);
  // A biblioteca não é descarregada: vários núcleos (PCSX2 entre eles) deixam threads e
  // destrutores estáticos que quebram com dlclose; o processo termina logo depois.
  (void)fechar_lib;
}

InfoNucleo NucleoLibretro::info() const { return info_; }

bool NucleoLibretro::carregar_jogo(const std::string& caminho, std::string& erro) {
  if (jogo_carregado_) descarregar_jogo();
  caminho_jogo_ = caminho;
  retro_game_info gi{};
  gi.path = caminho_jogo_.c_str();
  if (!precisa_caminho_) {
    if (!ler_arquivo(caminho, conteudo_, erro)) return false;
    gi.data = conteudo_.data();
    gi.size = conteudo_.size();
  } else if (!existe(caminho)) {
    erro = "não achei o jogo " + caminho;
    return false;
  }
  if (!s_->load_game(&gi)) {
    erro = "o núcleo " + info_.nome + " não carregou o jogo (veja o registro: BIOS faltando?)";
    return false;
  }
  jogo_carregado_ = true;
  retro_system_av_info avi{};
  s_->get_system_av_info(&avi);
  av_.fps = avi.timing.fps > 0 ? avi.timing.fps : 60.0;
  av_.taxa_audio = avi.timing.sample_rate > 0 ? avi.timing.sample_rate : 48000.0;
  av_.largura = avi.geometry.base_width;
  av_.altura = avi.geometry.base_height;
  av_.largura_max = avi.geometry.max_width;
  av_.altura_max = avi.geometry.max_height;
  av_.proporcao = avi.geometry.aspect_ratio;
  for (unsigned p = 0; p < MaxJogadores; p++) s_->set_controller_port_device(p, RETRO_DEVICE_JOYPAD);
  return true;
}

void NucleoLibretro::descarregar_jogo() {
  if (!jogo_carregado_) return;
  s_->unload_game();
  jogo_carregado_ = false;
  conteudo_.clear();
}

InfoAV NucleoLibretro::av() const { return av_; }

void NucleoLibretro::definir_entrada(const Entrada& e) { entrada_ = e; }

void NucleoLibretro::reiniciar() { s_->reset(); }

bool NucleoLibretro::salvar_estado(std::vector<uint8_t>& dados) {
  size_t n = s_->serialize_size();
  if (n == 0) return false;
  dados.assign(n, 0);
  return s_->serialize(dados.data(), dados.size());
}

bool NucleoLibretro::carregar_estado(std::span<const uint8_t> dados) {
  return s_->unserialize(dados.data(), dados.size());
}

std::span<uint8_t> NucleoLibretro::memoria_save() {
  void* p = s_->get_memory_data(RETRO_MEMORY_SAVE_RAM);
  size_t n = s_->get_memory_size(RETRO_MEMORY_SAVE_RAM);
  if (!p || !n) return {};
  return {static_cast<uint8_t*>(p), n};
}

void NucleoLibretro::limpar_trapacas() { s_->cheat_reset(); }

void NucleoLibretro::definir_trapaca(unsigned indice, bool ligada, const std::string& codigo) {
  s_->cheat_set(indice, ligada, codigo.c_str());
}

// ---------------------------------------------------------------- opções

void NucleoLibretro::registrar_opcao(const std::string& chave, const std::string& padrao) {
  Opcao& o = opcoes_[chave];
  o.padrao = padrao;
  auto it = pedidas_antes_.find(chave);
  if (it != pedidas_antes_.end()) {
    o.valor = it->second;
    o.definida_pelo_usuario = true;
  }
}

void NucleoLibretro::definir_opcao(const std::string& chave, const std::string& valor) {
  pedidas_antes_[chave] = valor;
  auto it = opcoes_.find(chave);
  if (it != opcoes_.end()) {
    it->second.valor = valor;
    it->second.definida_pelo_usuario = true;
  }
  opcoes_mudaram_ = true;
}

std::map<std::string, std::string> NucleoLibretro::opcoes_declaradas() const {
  std::map<std::string, std::string> m;
  for (auto& [k, o] : opcoes_) m[k] = o.padrao;
  return m;
}

std::string NucleoLibretro::valor_opcao(const std::string& chave) const {
  auto it = opcoes_.find(chave);
  if (it == opcoes_.end()) {
    auto p = pedidas_antes_.find(chave);
    return p == pedidas_antes_.end() ? std::string() : p->second;
  }
  return it->second.definida_pelo_usuario ? it->second.valor : it->second.padrao;
}

// ---------------------------------------------------------------- ambiente

static std::string primeiro_valor_v0(const char* texto) {
  // "Descrição; valor1|valor2|..." -> "valor1"
  std::string s = texto ? texto : "";
  auto p = s.find("; ");
  if (p == std::string::npos) return {};
  s = s.substr(p + 2);
  auto b = s.find('|');
  return b == std::string::npos ? s : s.substr(0, b);
}

bool NucleoLibretro::ambiente(unsigned cmd, void* d) {
  const unsigned c = cmd & ~static_cast<unsigned>(RETRO_ENVIRONMENT_EXPERIMENTAL);
  auto sem_exp = [](unsigned x) { return x & ~static_cast<unsigned>(RETRO_ENVIRONMENT_EXPERIMENTAL); };

  switch (c) {
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
      *static_cast<const char**>(d) = pasta_bios_.c_str();
      return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
      *static_cast<const char**>(d) = pasta_saves_.c_str();
      return true;
    case RETRO_ENVIRONMENT_GET_CORE_ASSETS_DIRECTORY:
      *static_cast<const char**>(d) = pasta_dados_.c_str();
      return true;
    case RETRO_ENVIRONMENT_GET_LIBRETRO_PATH:
      *static_cast<const char**>(d) = caminho_.c_str();
      return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
      auto f = *static_cast<const retro_pixel_format*>(d);
      if (f == RETRO_PIXEL_FORMAT_0RGB1555) formato_ = FormatoPixel::XRGB1555;
      else if (f == RETRO_PIXEL_FORMAT_XRGB8888) formato_ = FormatoPixel::XRGB8888;
      else if (f == RETRO_PIXEL_FORMAT_RGB565) formato_ = FormatoPixel::RGB565;
      else return false;
      return true;
    }
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
      *static_cast<retro_log_callback*>(d) = g_log_cb;
      return true;
    case RETRO_ENVIRONMENT_GET_PERF_INTERFACE:
      *static_cast<retro_perf_callback*>(d) = g_perf;
      return true;
    case RETRO_ENVIRONMENT_GET_RUMBLE_INTERFACE:
      *static_cast<retro_rumble_interface*>(d) = g_rumble;
      return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
      *static_cast<bool*>(d) = true;
      return true;
    case RETRO_ENVIRONMENT_GET_OVERSCAN:
      *static_cast<bool*>(d) = false;
      return true;
    case RETRO_ENVIRONMENT_GET_LANGUAGE:
      *static_cast<unsigned*>(d) = RETRO_LANGUAGE_PORTUGUESE_BRAZIL;
      return true;
    case RETRO_ENVIRONMENT_GET_USERNAME:
      *static_cast<const char**>(d) = "rhemu";
      return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
      return true;
    case RETRO_ENVIRONMENT_GET_INPUT_MAX_USERS:
      *static_cast<unsigned*>(d) = MaxJogadores;
      return true;
    case RETRO_ENVIRONMENT_GET_FASTFORWARDING:
      *static_cast<bool*>(d) = false;
      return true;
    case RETRO_ENVIRONMENT_GET_JIT_CAPABLE:
      *static_cast<bool*>(d) = true;
      return true;
    case RETRO_ENVIRONMENT_GET_MESSAGE_INTERFACE_VERSION:
      *static_cast<unsigned*>(d) = 1;
      return true;
    case RETRO_ENVIRONMENT_SET_MESSAGE: {
      auto* m = static_cast<const retro_message*>(d);
      if (m && m->msg) registrar(1, std::string("[mensagem do núcleo] ") + m->msg);
      return true;
    }
    case RETRO_ENVIRONMENT_SET_MESSAGE_EXT: {
      auto* m = static_cast<const retro_message_ext*>(d);
      if (m && m->msg) registrar(1, std::string("[mensagem do núcleo] ") + m->msg);
      return true;
    }
    case RETRO_ENVIRONMENT_SHUTDOWN:
      fechar_ = true;
      return true;

    // vídeo
    case RETRO_ENVIRONMENT_SET_HW_RENDER:
      registrar(1, "o núcleo pediu GPU (SET_HW_RENDER); o RH-Emu headless só desenha pela CPU");
      return false;
    case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER:
      *static_cast<unsigned*>(d) = RETRO_HW_CONTEXT_NONE;
      return true;
    case RETRO_ENVIRONMENT_SET_GEOMETRY: {
      auto* g = static_cast<const retro_game_geometry*>(d);
      av_.largura = g->base_width;
      av_.altura = g->base_height;
      av_.proporcao = g->aspect_ratio;
      return true;
    }
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: {
      auto* a = static_cast<const retro_system_av_info*>(d);
      av_.fps = a->timing.fps;
      av_.taxa_audio = a->timing.sample_rate;
      av_.largura = a->geometry.base_width;
      av_.altura = a->geometry.base_height;
      av_.largura_max = a->geometry.max_width;
      av_.altura_max = a->geometry.max_height;
      av_.proporcao = a->geometry.aspect_ratio;
      return true;
    }
    case RETRO_ENVIRONMENT_SET_ROTATION:
      return *static_cast<const unsigned*>(d) == 0;
    case RETRO_ENVIRONMENT_GET_TARGET_REFRESH_RATE & ~RETRO_ENVIRONMENT_EXPERIMENTAL:
      *static_cast<float*>(d) = 60.0f;
      return true;
    case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE & ~RETRO_ENVIRONMENT_EXPERIMENTAL:
      *static_cast<int*>(d) = 3;  // vídeo e som
      return true;
    case RETRO_ENVIRONMENT_GET_SAVESTATE_CONTEXT & ~RETRO_ENVIRONMENT_EXPERIMENTAL:
      *static_cast<int*>(d) = RETRO_SAVESTATE_CONTEXT_NORMAL;
      return true;

    // opções
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
      *static_cast<unsigned*>(d) = 2;
      return true;
    case RETRO_ENVIRONMENT_SET_VARIABLES: {
      for (auto* v = static_cast<const retro_variable*>(d); v && v->key; v++)
        registrar_opcao(v->key, primeiro_valor_v0(v->value));
      return true;
    }
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL: {
      const retro_core_option_definition* def =
          c == RETRO_ENVIRONMENT_SET_CORE_OPTIONS ? static_cast<const retro_core_option_definition*>(d)
                                                  : static_cast<const retro_core_options_intl*>(d)->us;
      for (; def && def->key; def++) {
        std::string padrao = def->default_value ? def->default_value : (def->values[0].value ? def->values[0].value : "");
        registrar_opcao(def->key, padrao);
      }
      return true;
    }
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL: {
      const retro_core_options_v2* o2 =
          c == RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2 ? static_cast<const retro_core_options_v2*>(d)
                                                     : static_cast<const retro_core_options_v2_intl*>(d)->us;
      if (!o2) return false;
      for (auto* def = o2->definitions; def && def->key; def++) {
        std::string padrao = def->default_value ? def->default_value : (def->values[0].value ? def->values[0].value : "");
        registrar_opcao(def->key, padrao);
      }
      return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
      auto* v = static_cast<retro_variable*>(d);
      if (!v || !v->key) return false;
      auto it = opcoes_.find(v->key);
      if (it == opcoes_.end()) {
        auto p = pedidas_antes_.find(v->key);
        if (p == pedidas_antes_.end()) {
          v->value = nullptr;
          return false;
        }
        v->value = p->second.c_str();
        return true;
      }
      v->value = it->second.definida_pelo_usuario ? it->second.valor.c_str() : it->second.padrao.c_str();
      return true;
    }
    case RETRO_ENVIRONMENT_SET_VARIABLE: {
      auto* v = static_cast<const retro_variable*>(d);
      if (!v) return true;  // consulta de suporte
      if (!v->key || !v->value) return false;
      auto it = opcoes_.find(v->key);
      if (it == opcoes_.end()) return false;
      it->second.valor = v->value;
      it->second.definida_pelo_usuario = true;
      return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
      *static_cast<bool*>(d) = opcoes_mudaram_;
      opcoes_mudaram_ = false;
      return true;
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_UPDATE_DISPLAY_CALLBACK:
      return true;

    case RETRO_ENVIRONMENT_SET_FRAME_TIME_CALLBACK: {
      auto* f = static_cast<const retro_frame_time_callback*>(d);
      frame_time_cb_ = reinterpret_cast<void*>(f->callback);
      frame_time_ref_ = f->reference;
      return true;
    }

    // aceitos sem efeito (informação para a interface, que o headless não tem)
    case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL:
    case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
    case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
    case RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO:
    case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
    case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS:
    case RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS:
    case RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK:
    case RETRO_ENVIRONMENT_SET_PROC_ADDRESS_CALLBACK:
    case RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE:
    case RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE:
    case RETRO_ENVIRONMENT_SET_CONTENT_INFO_OVERRIDE:
    case RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY:
      return true;

    default:
      if (c == sem_exp(RETRO_ENVIRONMENT_SET_HW_SHARED_CONTEXT)) return false;
      registrar(0, "pedido de ambiente libretro não atendido: " + std::to_string(cmd));
      return false;
  }
}

// ---------------------------------------------------------------- quadro e medidor

void NucleoLibretro::ligar_medidor(Medidor* m) {
  medidor_ = m;
  if (m) m->definir_partes(partes_das_regras(regras_));
  ultimo_cpu_.clear();
  vistas_.clear();
}

void NucleoLibretro::definir_regras(const std::vector<RegraThread>& regras) {
  regras_ = regras;
  if (medidor_) ligar_medidor(medidor_);
}

std::string NucleoLibretro::parte_da_thread(const std::string& nome, bool principal) const {
  for (auto& r : regras_) {
    if (r.padrao == "@principal") {
      if (principal) return r.parte;
      continue;
    }
    if (!r.padrao.empty() && !nome.empty() && casa_padrao(r.padrao, nome)) return r.parte;
  }
  return "outros";
}

void NucleoLibretro::rodar_quadro(Saida& s) {
  saida_ = &s;
  frontend_ms_ = 0;
  audio_solto_.clear();
  bool medir = medidor_ && amostrador_.suportado();
  if (medir) amostrador_.amostrar(antes_);
  if (frame_time_cb_) reinterpret_cast<retro_frame_time_callback_t>(frame_time_cb_)(frame_time_ref_);
  auto t0 = std::chrono::steady_clock::now();
  s_->run();
  double parede = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  if (!audio_solto_.empty()) {
    auto ta = std::chrono::steady_clock::now();
    s.audio(audio_solto_.data(), audio_solto_.size() / 2);
    frontend_ms_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - ta).count();
  }
  if (medidor_) atribuir_tempos(parede);
  saida_ = nullptr;
}

void NucleoLibretro::atribuir_tempos(double parede_ms) {
  int i_front = medidor_->parte_frontend();
  medidor_->somar(i_front, frontend_ms_);
  if (!amostrador_.suportado()) {
    // Sem tempo por thread: o quadro inteiro (menos o front-end) vai para a parte "@principal".
    std::string p = parte_da_thread("", true);
    medidor_->somar(p == "outros" ? medidor_->parte_outros() : medidor_->indice(p),
                    std::max(0.0, parede_ms - frontend_ms_));
    return;
  }
  amostrador_.amostrar(depois_);
  uint64_t eu = AmostradorThreads::id_thread_atual();
  std::map<uint64_t, uint64_t> antes_map;
  for (auto& t : antes_) antes_map[t.id] = t.cpu_ns;
  for (auto& t : depois_) {
    bool principal = (t.id == eu);
    uint64_t base;
    if (principal) {
      // A thread principal só conta o que gastou dentro do retro_run.
      auto it = antes_map.find(t.id);
      base = it != antes_map.end() ? it->second : t.cpu_ns;
    } else {
      // As outras contam tudo desde o quadro anterior (elas trabalham também entre os quadros).
      auto it = ultimo_cpu_.find(t.id);
      if (it != ultimo_cpu_.end()) base = it->second;
      else {
        auto a = antes_map.find(t.id);
        base = a != antes_map.end() ? a->second : 0;  // nasceu durante o quadro
      }
    }
    ultimo_cpu_[t.id] = t.cpu_ns;
    double ms = t.cpu_ns >= base ? (t.cpu_ns - base) / 1e6 : 0.0;
    if (principal) ms = std::max(0.0, ms - frontend_ms_);
    std::string parte = parte_da_thread(t.nome, principal);
    int idx = parte == "outros" ? medidor_->parte_outros() : medidor_->indice(parte);
    medidor_->somar(idx, ms);
    ThreadVista& v = vistas_[t.id];
    v.nome = t.nome;
    v.parte = parte;
    v.principal = principal;
    v.total_ms += ms;
  }
}

std::string NucleoLibretro::tabela_threads() const {
  std::string s = "Threads do processo (tempo de CPU somado nos quadros medidos):\n";
  char buf[200];
  std::snprintf(buf, sizeof buf, "  %-10s %-28s %-10s %12s\n", "id", "nome", "parte", "CPU (ms)");
  s += buf;
  for (auto& [id, v] : vistas_) {
    if (v.total_ms < 0.05) continue;
    std::string nome = v.nome.empty() ? "(sem nome)" : v.nome;
    if (v.principal) nome += " [retro_run]";
    std::snprintf(buf, sizeof buf, "  %-10llu %-28s %-10s %12.1f\n", static_cast<unsigned long long>(id),
                  nome.c_str(), v.parte.c_str(), v.total_ms);
    s += buf;
  }
  if (!amostrador_.suportado()) s += "  (este sistema não dá o tempo de CPU por thread)\n";
  return s;
}

}  // namespace rhemu
