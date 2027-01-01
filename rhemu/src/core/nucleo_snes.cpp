// RH-Emu — núcleo de SNES. S1: LakeSnes inteiro (interpretador). S4: a CPU 65C816 passa a ser o tradutor do
// RH-Emu (src/core/w65816, D-73, D-74); o LakeSnes (MIT, third_party/lakesnes, ORIGEM.md) continua com a PPU,
// a DMA/HDMA, o SPC700/DSP, os registradores e o cartucho.
//
// Como as duas partes andam juntas (D-74):
//  * memória: a WRAM e a ROM vão direto no mapa do executor (páginas de 4 KB do espaço de 24 bits); o resto
//    (registradores, SRAM, CX4) passa pelo LakeSnes (snes_read/snes_write);
//  * tempo: Contexto::ciclos conta ciclos mestres, como Snes::cycles (base_ é a diferença). O LakeSnes fica
//    para trás e alcança a CPU a cada acesso a chip (na leitura, até 4 ciclos antes, como o snes_cpuRead) e no
//    fim de cada fatia, em passos de 8 ciclos com a HDMA entre eles; o que ele anda a mais (refresco da DRAM,
//    DMA, HDMA) atrasa a CPU;
//  * DMA: começa logo depois da escrita em $420B; a WRAM escrita por DMA ou pela porta $2180 avisa o executor
//    (código traduzido dali é descartado);
//  * NMI/IRQ: o LakeSnes marca nmiWanted/irqWanted; o executor termina o bloco e a interrupção entra entre
//    fatias; WAI espera a interrupção andando só o LakeSnes; STP para a CPU.
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

#ifdef __SWITCH__
#include <switch.h>
#endif
#include "cpu_traduzida.hpp"
#include "jit/cache_disco.hpp"
#include "jit/descoberta.hpp"
#include "jit/executor.hpp"
#include "rhemu/remendos.hpp"
#include "rhemu/core.hpp"
#include "rhemu/medidor.hpp"
#include "rhemu/util.hpp"
#include "snes/chips.hpp"
#include "w65816/interpretador.hpp"
#include "w65816/tradutor.hpp"

extern "C" {
#include "cart.h"
#include "cpu.h"
#include "dma.h"
#include "ppu.h"
#include "snes.h"
}

namespace rhemu {

namespace {

namespace w = rhemu::w65816;

// Prompt 9B (D-188): a PPU desenha a linha N nesta thread enquanto a CPU anda até a linha N+1. O LakeSnes chama
// "esperar" antes de qualquer mudança no estado que o desenho lê (ppu.c, PPU_ESPERA), então o quadro sai igual ao do
// desenho na mesma thread. No Switch fica no núcleo 1, com a prioridade do jogo (o 0 é da CPU e do app; o 2, da tradução).
class LinhaPpu {
 public:
  ~LinhaPpu() { parar(); }
  void ligar() {
    if (t_.joinable()) return;
    sair_.store(false);
    pedido_.store(0);
    t_ = std::thread([this] { laco(); });
    ppu_setThreadHooks(this, &LinhaPpu::linha_, &LinhaPpu::esperar_);
  }
  void parar() {
    if (!t_.joinable()) return;
    ppu_setThreadHooks(nullptr, nullptr, nullptr);  // espera a linha pendente antes
    sair_.store(true);
    pedido_.store(-1);
    pedido_.notify_one();
    t_.join();
  }
  bool ligada() const { return t_.joinable(); }
  uint64_t linhas() const { return linhas_.load(std::memory_order_relaxed); }
  uint64_t esperas() const { return esperas_.load(std::memory_order_relaxed); }

 private:
  static void linha_(void* d, Ppu* ppu, int l) {
    auto* s = static_cast<LinhaPpu*>(d);
    s->ppu_ = ppu;
    // D-393: a barreira impede que a leitura de dormindo_ passe na frente da escrita do pedido; sem ela, a thread
    // poderia dormir com a linha pedida, sem ninguém para acordá-la.
    s->pedido_.store(l, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    if (s->dormindo_.load()) s->pedido_.notify_one();
  }
  static void esperar_(void* d) {
    auto* s = static_cast<LinhaPpu*>(d);
    if (s->pedido_.load(std::memory_order_acquire) <= 0) return;
    s->esperas_.fetch_add(1, std::memory_order_relaxed);
    for (int i = 0; s->pedido_.load(std::memory_order_acquire) > 0; i++)
      if (i > 20000) {
#ifdef __SWITCH__
        std::this_thread::yield();
#else
        // No PC com todos os núcleos ocupados, ceder a vez custa uma fatia inteira do sistema a cada linha.
        std::this_thread::sleep_for(std::chrono::microseconds(20));
#endif
      }
  }
#ifdef __SWITCH__
  static constexpr std::chrono::microseconds kAcordada{1000};
#else
  static constexpr std::chrono::microseconds kAcordada{50};  // o PC divide os núcleos com outros programas
#endif
  void laco() {
#ifdef __SWITCH__
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, 1, 1u << 1);
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x2C);
#endif
    while (true) {
      int l = pedido_.load(std::memory_order_acquire);
      // Acordada por até 1 ms (kAcordada) sem linha (dormir e acordar a cada linha custa mais que a linha); depois, o vblank.
      if (l == 0) {
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 1; (l = pedido_.load(std::memory_order_acquire)) == 0; i++)
          if (!(i & 1023) && std::chrono::steady_clock::now() - t0 > kAcordada) break;
      }
      if (l == 0) {  // nada por kAcordada (o vblank): dorme até a próxima linha
        dormindo_.store(true);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        while ((l = pedido_.load(std::memory_order_acquire)) == 0) pedido_.wait(0);
        dormindo_.store(false);
      }
      if (l < 0 || sair_.load()) return;
      ppu_renderLineNow(ppu_, l);
      linhas_.fetch_add(1, std::memory_order_relaxed);
      pedido_.store(0, std::memory_order_release);
    }
  }
  std::thread t_;
  Ppu* ppu_ = nullptr;
  std::atomic<int> pedido_{0};  // a linha a desenhar; 0 = nada; -1 = sair
  std::atomic<bool> dormindo_{false}, sair_{false};
  std::atomic<uint64_t> linhas_{0}, esperas_{0};
};

class NucleoSnes final : public Core {
 public:
  NucleoSnes() : snes_(snes_init()), tela_(Largura * Altura) {
    mapa_.preparar(24, 12);
    mapa_.bits_pc = 27;
    mapa_.chip = this;
    mapa_.chip_ler = [](void* c, uint32_t e) -> uint32_t { return static_cast<NucleoSnes*>(c)->chip_ler(e); };
    mapa_.chip_esc = [](void* c, uint32_t e, uint32_t v) { static_cast<NucleoSnes*>(c)->chip_esc(e, (uint8_t)v); };
    ctx_.usuario = this;
    snes_->rhUsuario = this;
    snes_->rhEscritaRam = [](void* u, uint32_t adr) {
      auto* n = static_cast<NucleoSnes*>(u);
      if (n->exec_) n->exec_->escrita_externa(n->snes_->ram, adr & 0x1FFFF);
    };
  }
  ~NucleoSnes() override {
    std::string e;
    salvar_cache(e);
    exec_.reset();
    linha_ppu_.parar();
    soltar_chip();
    if (snes_) snes_free(snes_);
  }

  InfoNucleo info() const override { return {"snes", "RH-Emu S4 (65C816 traduzido) + LakeSnes 048a0d7", "sfc|smc"}; }

  bool carregar_jogo(const std::string& caminho, std::string& erro) override {
    std::vector<uint8_t> rom;
    if (!remendos::ler_rom(caminho, rom, erro)) return false;
    if (rom.size() < 0x8000 || rom.size() > 0x800000) {
      erro = "o arquivo não parece um jogo de SNES (" + std::to_string(rom.size()) + " bytes)";
      return false;
    }
    {
      std::string e2;
      salvar_cache(e2);  // o jogo anterior
    }
    exec_.reset();
    cache_.reset();
    arquivo_.clear();
    soltar_chip();
    if (!snes_loadRom(snes_, rom.data(), static_cast<int>(rom.size()))) {
      erro = "o LakeSnes não reconheceu o cabeçalho do cartucho";
      carregado_ = false;
      return false;
    }
    ligar_chip((uint32_t)(rom.size() & ~size_t(0x3FF)));
    montar_mapa();
    carregado_ = true;
    acumulado_ = 0;
    std::memset(tela_.data(), 0, tela_.size() * 4);
    if (!pasta_cache_.empty() && limite_ > 0) {
      const std::string nome = jit::pasta_do_jogo("snes", "", snes_->cart->rom, snes_->cart->romSize);
      arquivo_ = pasta_cache_ + "/" + nome + "/" + trad_.nome() + ".rhc";
      if (!so_mapa_) {
        cache_ = std::make_unique<jit::CacheDisco>(arquivo_, assinatura(), limite_);
        std::string aviso;
        cache_->abrir(aviso);
      }
    }
    configurar();
    cpu_do_reset();
    if (exec_) exec_->precarregar();
    if (ppu_thread_ && !sem_desenho_) linha_ppu_.ligar();  // D-188
    return true;
  }
  void descarregar_jogo() override {
    std::string e;
    salvar_cache(e);
    exec_.reset();
    cache_.reset();
    carregado_ = false;
  }

  InfoAV av() const override {
    InfoAV a;
    a.fps = pal() ? 50.0069789 : 60.0988118;
    a.taxa_audio = som_nativo_ ? TaxaNativa * a.fps / (pal() ? 50.0 : 60.0) : TaxaAudio;
    // D-177: 256x224 (ou 239) e 512 de largura só com alta resolução; o dobro da altura só com entrelaçado.
    a.largura = saida_fixa_ ? Largura : 256;
    a.altura = saida_fixa_ ? Altura : 224;
    a.largura_max = Largura;
    a.altura_max = saida_fixa_ ? Altura : 478;
    a.proporcao = 4.0f / 3.0f;
    return a;
  }

  unsigned portas() const override { return 2; }   // Prompt 4 (D-500)
  void definir_entrada(const Entrada& e) override {
    // A ordem dos bits do LakeSnes é a mesma do enum Botao (B, Y, Select, Start, direções, A, X, L, R).
    for (int j = 0; j < 2; j++) {
      uint32_t b = e.jogador[j].botoes;
      // Direções opostas juntas travam alguns jogos: o direcional digital do Switch não deixa, mas o
      // analógico convertido pode.
      if ((b & (1u << BotaoCima)) && (b & (1u << BotaoBaixo))) b &= ~(1u << BotaoBaixo);
      if ((b & (1u << BotaoEsquerda)) && (b & (1u << BotaoDireita))) b &= ~(1u << BotaoDireita);
      Input* in = j == 0 ? snes_->input1 : snes_->input2;
      in->currentState = static_cast<uint16_t>(b & 0x0FFF);
    }
  }

  void rodar_quadro(Saida& s) override {
    if (!carregado_) return;
    {
      Medidor::Trecho t(medidor_, parte_cpu_);
      // D-476: com entrelaçado cada quadro é metade das linhas: ali não pula.
      pulou_ = !(snes_->ppu->interlace || snes_->ppu->frameInterlace) && ot_.pulo.proximo();
      ppu_setSkip(pulou_);
      if (!exec_->diferenca()) quadro_cpu();
    }
    {
      Medidor::Trecho t(medidor_, parte_video_);
      int w = Largura, h = Altura;
      if (pulou_) w = larg_, h = alt_;
      else if (saida_fixa_) snes_setPixels(snes_, reinterpret_cast<uint8_t*>(tela_.data()));
      else ppu_putPixelsVar(snes_->ppu, reinterpret_cast<uint8_t*>(tela_.data()), &w, &h);
      larg_ = w, alt_ = h;
      Quadro q;
      q.pixels = pulou_ ? nullptr : tela_.data();
      q.largura = static_cast<unsigned>(w);
      q.altura = static_cast<unsigned>(h);
      q.passo = static_cast<size_t>(w) * 4;
      q.formato = FormatoPixel::XRGB8888;
      s.video(q);
    }
    {
      Medidor::Trecho t(medidor_, parte_audio_);
      if (som_nativo_) {   // D-539: as amostras do DSP como ele as fez; quem as leva a 48 kHz é o Reamostrador
        Dsp* d = snes_->apu->dsp;
        const int n = std::min<int>(static_cast<int>(d->sampleCount), MaxAmostras);
        d->sampleCount = 0;
        for (int i = 0; i < n; i++)
          std::memcpy(&som_[i * 2], &d->sampleBuffer[((d->sampleOffset - static_cast<uint32_t>(n - i)) & 0x7ff) * 2], 4);
        if (n) s.audio(som_, static_cast<size_t>(n));
        return;
      }
      // Amostras deste quadro a 48 kHz, com a fração acumulada (60,0988 Hz -> 798 ou 799).
      acumulado_ += TaxaAudio / av().fps;
      int n = static_cast<int>(acumulado_);
      acumulado_ -= n;
      if (n > MaxAmostras) n = MaxAmostras;
      snes_setSamples(snes_, som_, n);
      s.audio(som_, static_cast<size_t>(n));
    }
  }

  void reiniciar() override {
    if (!carregado_) return;
    snes_reset(snes_, false);
    ver_mapa();
    cpu_do_reset();
  }

  bool salvar_estado(std::vector<uint8_t>& d) override {
    if (!carregado_) return false;
    // O estado é o do LakeSnes (o mesmo formato da S1): os registradores da CPU vão para a Cpu dele.
    w::para_cpu(ctx_, snes_->cpu);
    snes_->cpu->waiting = ctx_.regs[w::ESPERA] != 0;
    snes_->cpu->stopped = ctx_.regs[w::PARADO] != 0;
    snes_->cpu->resetWanted = false;
    snes_->cpu->intWanted = false;
    int n = 0;
    uint8_t* e = snes_saveStateAlloc(snes_, &n);  // D-181: uma passada só (antes, duas)
    if (!e || n <= 0) return std::free(e), false;
    d.assign(e, e + n);
    std::free(e);
    return true;
  }
  bool carregar_estado(std::span<const uint8_t> d) override {
    if (!carregado_) return false;
    // O LakeSnes não muda os bytes, mas a assinatura não é const.
    std::vector<uint8_t> copia(d.begin(), d.end());
    if (!snes_loadState(snes_, copia.data(), static_cast<int>(copia.size()))) return false;
    ver_mapa();
    if (exec_) exec_->esquecer_tudo();  // a memória toda mudou
    cpu_do_lakesnes();
    return true;
  }

  // Prompt 4 (D-506): Game Genie e Pro Action Replay na ROM, pelo mapa do cartucho (LoROM, HiROM, ExHiROM), como o LakeSnes lê.
  std::span<uint8_t> memoria_rom() override {
    return carregado_ && snes_->cart->rom ? std::span<uint8_t>(snes_->cart->rom, snes_->cart->romSize) : std::span<uint8_t>();
  }
  std::vector<uint32_t> rom_do_endereco(uint32_t a) override {
    if (!carregado_ || !snes_->cart->rom || !snes_->cart->romSize) return {};
    const Cart* c = snes_->cart;
    const uint32_t banco = a >> 16 & 0xFF, b = banco & 0x7F, o = a & 0xFFFF, m = c->romSize - 1;
    if (o < 0x8000 && b < 0x40) return {};
    if (c->type == 2) return {(((b & 0x3F) << 16) | o) & m};
    if (c->type == 3) return {(((b & 0x3F) << 16) | (banco < 0x80 ? 0x400000u : 0u) | o) & m};
    if ((b >= 0x70 && b < 0x7E) && c->ramSize) return {};
    return {((b << 15) | (o & 0x7FFF)) & m};
  }
  void rom_mudou() override {
    if (exec_) exec_->esquecer_tudo();
  }

  std::vector<TrechoMemoria> memoria_conquistas() override {
    if (!carregado_) return {};
    std::vector<TrechoMemoria> v{{0, 0x20000, snes_->ram}};
    if (snes_->cart->ram && snes_->cart->ramSize) v.push_back({0x20000, std::min<uint32_t>(snes_->cart->ramSize, 0x80000), snes_->cart->ram});
    return v;
  }
  std::span<uint8_t> memoria_save() override {
    if (!carregado_ || !snes_->cart->hasBattery || !snes_->cart->ram) return {};
    return {snes_->cart->ram, snes_->cart->ramSize};
  }

  // cpu = tradutor | ir | interpretador (a CPU do LakeSnes, instrução por instrução), comparar = 0 | 1,
  // cache = pasta, cache_mb = N, thread = 0 | 1 (como no NES).
  void definir_opcao(const std::string& k, const std::string& v) override {
    if (k == "cpu") {
      jit::Motor m;
      if (v == "tradutor" || v == "jit") m = jit::motor_padrao();
      else if (v == "ir") m = jit::Motor::InterpretadorIR;
      else if (v == "interpretador" || v == "interp" || v == "lakesnes") m = jit::Motor::Referencia;
      else return;
      if (m != motor_) {
        motor_ = m;
        configurar();
      }
    } else if (k == "comparar") {
      const bool c = v == "1" || v == "sim" || v == "true";
      if (c != comparar_) {
        comparar_ = c;
        configurar();
      }
    } else if (k == "preconverter") {
      so_mapa_ = v == "1";
    } else if (k == "cache") {
      pasta_cache_ = v;
    } else if (k == "cache_mb") {
      limite_ = (uint64_t)std::strtoull(v.c_str(), nullptr, 10) << 20;
    } else if (k == "thread") {
      thread_ = !(v == "0" || v == "nao" || v == "não" || v == "false");
    } else if (k == "ppu_desenho") {  // só para medir (D-188): 0 = não desenha as linhas (a conta da CPU sozinha)
      sem_desenho_ = v == "0";
      linha_ppu_.parar();
      if (sem_desenho_) ppu_setThreadHooks(this, [](void*, Ppu*, int) {}, [](void*) {});
      else ppu_setThreadHooks(nullptr, nullptr, nullptr);
      ppu_thread_ = false;
    } else if (k == "ppu_thread") {  // D-188: 0 = a PPU desenha na mesma thread da CPU
      ppu_thread_ = !(v == "0" || v == "nao" || v == "não" || v == "false");
      if (!ppu_thread_) linha_ppu_.parar();
      else if (carregado_ && !sem_desenho_) linha_ppu_.ligar();
    } else if (k == "som_nativo") {  // D-539: 1 = o som do DSP como ele é (32 kHz), sem o repetir de amostras do LakeSnes
      som_nativo_ = v == "1";
    } else if (ot_.definir(k, v)) {
    } else if (k == "saida") {
      // Prompt 9B (D-177): "fixa" = 512x480 com as bordas, como antes da PPU por linha (para conferir os hashes).
      saida_fixa_ = v == "fixa";
    }
  }

  void quadro_atrasado(bool sim) override { ot_.pulo.atrasado(sim); }

  void ligar_medidor(Medidor* m) override {
    medidor_ = m;
    if (m) {
      m->definir_partes({"cpu", "video", "audio"});
      parte_cpu_ = m->indice("cpu");
      parte_video_ = m->indice("video");
      parte_audio_ = m->indice("audio");
    }
  }

  // S7 (D-114): a ROM inteira cabe no mapa de 24 bits, sem bancos a adivinhar. Só segue código na ROM.
  void partes_de_codigo(std::vector<jit::ParteCodigo>& v) override {
    if (!carregado_ || arquivo_.empty()) return;
    jit::ParteCodigo p;
    p.nome = "65C816", p.trad = &trad_, p.mapa = &mapa_, p.arquivo = arquivo_, p.assinatura = assinatura();
    p.entradas.push_back(ctx_.pc);
    const uint8_t* z = mapa_.ler[0xF];  // $00:F000, onde ficam os vetores
    if (z) {
      const auto vetor = [&](uint32_t e) { return (uint32_t)z[e & 0xFFF] | (uint32_t)z[(e & 0xFFF) + 1] << 8; };
      // No modo nativo a largura de A e de X/Y é a do momento da interrupção: as quatro combinações.
      for (uint32_t e : {0xFFEAu, 0xFFEEu, 0xFFE4u, 0xFFE6u})
        for (uint32_t mx = 0; mx < 4; mx++)
          if (vetor(e) >= 0x8000 && vetor(e) != 0xFFFF) p.entradas.push_back(w::montar_pc(0, vetor(e), 0, mx >> 1, mx & 1));
      for (uint32_t e : {0xFFFAu, 0xFFFEu})
        if (vetor(e) >= 0x8000 && vetor(e) != 0xFFFF) p.entradas.push_back(w::montar_pc(0, vetor(e), 1, 1, 1));
    }
    v.push_back(std::move(p));
  }

  std::string status() const override {
    if (!carregado_ || !exec_) return {};
    std::string st = exec_->descrever();
    if (linha_ppu_.ligada())
      st += "\nPPU: em outra thread (núcleo 1 no Switch); " + std::to_string(linha_ppu_.linhas()) + " linhas, " +
            std::to_string(linha_ppu_.esperas()) + " esperas da CPU";
    else
      st += "\nPPU: na mesma thread da CPU";
    if (chip_) st += std::string("\nChip do cartucho: ") + chip_->nome() + "\n" + chip_->status();
    return st;
  }
  std::string parada() const override {
    return !carregado_ || !exec_ ? std::string() : exec_->diferenca() ? exec_->relatorio() : chip_ ? chip_->parada() : std::string();
  }

 private:
  static constexpr unsigned Largura = 512, Altura = 480;
  static constexpr double TaxaAudio = 48000.0;
  static constexpr double TaxaNativa = 32040.0;   // a do apu.c do LakeSnes, para 60 (ou 50) quadros exatos
  static constexpr int MaxAmostras = 1024;
  static constexpr uint32_t kFatia = 128;  // ciclos mestres por fatia do executor (~1/10 de linha)

  bool pal() const { return carregado_ && snes_->palTiming; }

  static jit::Assinatura assinatura() {
    jit::Assinatura a;
    a.tradutor = w::Tradutor().versao();
    a.bits_pagina = 12;
    a.mascara_end = 0xFFFFFF;
    a.despacho_rapido = jit::OpcoesExecutor{}.despacho_rapido;
    return a;
  }

  bool salvar_cache(std::string& erro) {
    if (!cache_) return true;
    if (exec_) {
      exec_->receber();
      exec_->exportar_para_cache();
    }
    if (!cache_->mudou()) return true;
    return cache_->salvar(erro);
  }

  void configurar() {
    if (!carregado_) return;
    jit::OpcoesExecutor o;
    o.motor = motor_;
    o.memoria = 16u << 20;
    o.cache = cache_.get();
    o.segundo_plano = thread_;
    exec_.reset();
    exec_ = std::make_unique<jit::Executor>(trad_, ref_, ctx_, mapa_, o);
    exec_->comparar(comparar_ && motor_ != jit::Motor::Referencia);
    if (chip_) {   // a CPU do SA-1, com as mesmas opções
      OpcoesCpu c;
      c.motor = motor_, c.comparar = comparar_, c.thread = thread_, c.so_mapa = so_mapa_;
      c.pasta_cache = pasta_cache_, c.limite = limite_;
      chip_->configurar(c, jit::pasta_do_jogo("snes", "", snes_->cart->rom, snes_->cart->romSize));
    }
  }

  // ---- memória

  // Página de 4 KB que vai direto ao mapa (ROM só leitura, WRAM leitura e escrita); nulo = chip.
  const uint8_t* rom_da_pagina(uint32_t banco, uint32_t a) const {
    const Cart* c = snes_->cart;
    const uint32_t tam = c->romSize;
    if (!c->rom || tam < 0x1000) return nullptr;
    if (const uint8_t* p; chip_ && chip_->pagina(banco << 16 | a, p)) return p;
    const uint32_t b7 = banco & 0x7F;
    switch (c->type) {
      case 1: {  // LoROM
        const bool sram = ((banco >= 0x70 && banco < 0x7E) || banco >= 0xF0) &&
                          (tam >= 0x200000 ? a < 0x8000 : true) && c->ramSize > 0;
        if (sram) return nullptr;
        if (a >= 0x8000 || b7 >= 0x40) return c->rom + (((b7 << 15) | (a & 0x7FFF)) & (tam - 1));
        return nullptr;
      }
      case 2:    // HiROM
      case 3: {  // ExHiROM
        if (b7 < 0x40 && a >= 0x6000 && a < 0x8000) return nullptr;  // SRAM (ou nada)
        if (a >= 0x8000 || b7 >= 0x40) {
          const uint32_t metade = (c->type == 3 && banco < 0x80) ? 0x400000 : 0;
          return c->rom + ((((b7 & 0x3F) << 16) | metade | a) & (tam - 1));
        }
        return nullptr;
      }
      default:  // sem cartucho, CX4: tudo pelo LakeSnes
        return nullptr;
    }
  }

  // ---- chips especiais do cartucho (D-393)

  void ligar_chip(uint32_t arquivo) {
    std::string falta;
    chip_ = snes_chips::criar(snes_, arquivo, falta);
    if (!falta.empty()) {
      anotar("SNES: o cartucho pede o chip %s, que o RH-Emu não tem", falta.c_str());
      avisar_dono("Este jogo usa o chip " + falta + ", que o RH-Emu não tem: pode travar ou ficar sem imagem.");
    }
    if (!chip_) return;
    anotar("SNES: chip do cartucho: %s", chip_->nome());
    Cart* c = snes_->cart;
    c->rhChip = chip_.get();
    c->rhLer = [](void* p, uint32_t e) { return static_cast<snes_chips::Chip*>(p)->ler(e); };
    c->rhEsc = [](void* p, uint32_t e, uint8_t v) -> int { return static_cast<snes_chips::Chip*>(p)->esc(e, v); };
    c->rhReset = [](void* p) { static_cast<snes_chips::Chip*>(p)->ligar(); };
    c->rhEstado = [](void* p, StateHandler* sh) { static_cast<snes_chips::Chip*>(p)->estado(sh); };
    chip_->ligar();
  }
  void soltar_chip() {
    if (snes_) snes_->cart->rhChip = nullptr;
    chip_.reset();
  }
  // O chip trocou os bancos: só as páginas diferentes são avisadas ao executor.
  void ver_mapa() {
    if (!chip_ || !chip_->mapa_mudou) return;
    chip_->mapa_mudou = false;
    const auto antes = mapa_.ler;
    montar_mapa();
    if (!exec_) return;
    for (uint32_t i = 0; i < mapa_.ler.size(); i++) {
      if (mapa_.ler[i] == antes[i]) continue;
      uint32_t f = i + 1;
      while (f < mapa_.ler.size() && mapa_.ler[f] != antes[f]) f++;
      exec_->mapa_mudou(i, f - i);
      i = f;
    }
  }

  void montar_mapa() {
    std::fill(mapa_.ler.begin(), mapa_.ler.end(), nullptr);
    std::fill(mapa_.esc.begin(), mapa_.esc.end(), nullptr);
    for (uint32_t banco = 0; banco < 0x100; banco++) {
      if (banco == 0x7E || banco == 0x7F) {
        mapa_.ligar(banco << 16, 0x10000, snes_->ram + ((banco & 1) << 16), true, true);
        continue;
      }
      const bool io = banco < 0x40 || (banco >= 0x80 && banco < 0xC0);
      for (uint32_t a = 0; a < 0x10000; a += 0x1000) {
        const uint32_t pg = (banco << 16 | a) >> 12;
        if (io && a < 0x2000) {
          mapa_.ler[pg] = mapa_.esc[pg] = snes_->ram + a;
          continue;
        }
        mapa_.ler[pg] = const_cast<uint8_t*>(rom_da_pagina(banco, a));
      }
    }
  }

  // ---- tempo

  uint32_t agora() const { return (uint32_t)(snes_->cycles - base_); }

  // O LakeSnes anda até o ciclo `t` da CPU (passos de 8, com a HDMA entre eles). Devolve quanto ele passou
  // (refresco da DRAM, HDMA): a CPU atrasa isso.
  uint32_t sincronizar(uint32_t t) {
    for (;;) {
      const int32_t falta = (int32_t)(t - agora());
      if (falta <= 0) return (uint32_t)(-falta);
      int passo = falta > 8 ? 8 : falta;
      passo = (passo + 1) & ~1;
      dma_handleDma(snes_->dma, passo);
      snes_runCycles(snes_, passo);
    }
  }

  bool irq_pedida() const { return snes_->cpu->irqWanted || (chip_ && chip_->irq()); }
  bool interrupcao_pendente() const {
    return snes_->cpu->nmiWanted || (irq_pedida() && !(ctx_.regs[w::FI] & 1));
  }
  void ver_interrupcao() {
    if (exec_ && interrupcao_pendente()) exec_->sair();
  }

  uint32_t chip_ler(uint32_t end) {
    ctx_.ciclos += sincronizar(ctx_.ciclos - 4);
    const uint8_t v = snes_read(snes_, end);
    ver_mapa();
    ver_interrupcao();
    return v;
  }

  void chip_esc(uint32_t end, uint8_t v) {
    ctx_.ciclos += sincronizar(ctx_.ciclos);
    snes_write(snes_, end, v);
    const uint32_t banco = end >> 16, a = end & 0xFFFF;
    if (banco < 0x40 || (banco >= 0x80 && banco < 0xC0)) {
      if (a == 0x420B && snes_->dma->dmaState) {
        // a DMA começa logo (o LakeSnes começa dois acessos depois) e a CPU espera o fim dela
        dma_handleDma(snes_->dma, 8);
        dma_handleDma(snes_->dma, 8);
        const int32_t passou = (int32_t)(agora() - ctx_.ciclos);
        if (passou > 0) ctx_.ciclos += (uint32_t)passou;
      } else if (a == 0x420D) {
        ctx_.regs[w::VEL_RAPIDA] = snes_->fastMem ? 6 : 8;
      } else if (chip_ && a >= 0x4300 && a < 0x4380) {
        chip_->reg_dma(a, v);
      }
    }
    ver_mapa();
    ver_interrupcao();
  }

  // ---- CPU

  // Os registradores da CPU do LakeSnes (depois de carregar um estado) vão para o Contexto.
  void cpu_do_lakesnes() {
    const Cpu* p = snes_->cpu;
    w::do_cpu(p, ctx_);
    ctx_.regs[w::ESPERA] = p->waiting;
    ctx_.regs[w::PARADO] = p->stopped;
    ctx_.regs[w::VEL_RAPIDA] = snes_->fastMem ? 6 : 8;
    base_ = snes_->cycles - ctx_.ciclos;
    if (p->resetWanted) cpu_do_reset();
  }

  // O reset da CPU como o cpu_runOpcode do LakeSnes com resetWanted (snes_reset já foi chamado).
  void cpu_do_reset() {
    Cpu* p = snes_->cpu;
    p->resetWanted = false;
    w::do_cpu(p, ctx_);
    ctx_.regs[w::ESPERA] = ctx_.regs[w::PARADO] = 0;
    ctx_.regs[w::VEL_RAPIDA] = snes_->fastMem ? 6 : 8;
    base_ = snes_->cycles - ctx_.ciclos;
    // leitura, ciclo interno e três leituras da pilha
    ctx_.ciclos += 8 + 6 + 3 * 8;
    sincronizar(ctx_.ciclos);
    ctx_.regs[w::S] = 0x100 | ((ctx_.regs[w::S] - 3) & 0xFF);
    ctx_.regs[w::FE] = ctx_.regs[w::FM] = ctx_.regs[w::FX] = ctx_.regs[w::FI] = 1;
    ctx_.regs[w::FD] = 0;
    ctx_.regs[w::X] &= 0xFF;
    ctx_.regs[w::Y] &= 0xFF;
    ctx_.ciclos += 8;
    sincronizar(ctx_.ciclos - 4);
    uint32_t pc = snes_read(snes_, 0xFFFC);
    ctx_.ciclos += 8;
    sincronizar(ctx_.ciclos - 4);
    pc |= (uint32_t)snes_read(snes_, 0xFFFD) << 8;
    ctx_.pc = w::pc_do_contexto(ctx_, 0, pc);
  }

  void fatia() {
    Cpu* p = snes_->cpu;
    if (ctx_.regs[w::PARADO]) {  // STP: só o resto do console anda
      ctx_.ciclos += kFatia;
      sincronizar(ctx_.ciclos);
      return;
    }
    if (ctx_.regs[w::ESPERA]) {  // WAI: espera NMI ou IRQ (mesmo com I = 1)
      if (!p->nmiWanted && !irq_pedida()) {
        ctx_.ciclos += 8;
        ctx_.ciclos += sincronizar(ctx_.ciclos);
        return;
      }
      ctx_.regs[w::ESPERA] = 0;
      ctx_.ciclos += 12;  // dois ciclos internos
      ctx_.ciclos += sincronizar(ctx_.ciclos);
    }
    if (p->nmiWanted) {
      p->nmiWanted = false;
      w::entrar_interrupcao(ctx_, exec_->barramento(), true);
    } else if (irq_pedida() && !(ctx_.regs[w::FI] & 1)) {
      w::entrar_interrupcao(ctx_, exec_->barramento(), false);
    }
    exec_->rodar(ctx_.ciclos + kFatia);
    ctx_.ciclos += sincronizar(ctx_.ciclos);
  }

  void quadro_cpu() {
    while (snes_->inVblank && !exec_->diferenca()) fatia_com_chip();
    const uint32_t f = snes_->frames;
    while (!snes_->inVblank && f == snes_->frames && !exec_->diferenca()) fatia_com_chip();
  }
  void fatia_com_chip() {
    fatia();
    if (chip_) chip_->andar(snes_->cycles), ver_mapa();
  }

  Snes* snes_;
  std::vector<uint32_t> tela_;
  bool saida_fixa_ = false;
  bool ppu_thread_ = true;  // D-188
  bool sem_desenho_ = false, pulou_ = false;
  int larg_ = Largura, alt_ = Altura;   // da última imagem entregue
  Otimiza ot_;
  LinhaPpu linha_ppu_;
  int16_t som_[2 * MaxAmostras] = {};
  bool som_nativo_ = false;
  double acumulado_ = 0;
  bool carregado_ = false;
  Medidor* medidor_ = nullptr;
  int parte_cpu_ = -1, parte_video_ = -1, parte_audio_ = -1;

  jit::Mapa mapa_;
  jit::Contexto ctx_;
  w::Tradutor trad_;
  w::Interpretador ref_;
  std::unique_ptr<snes_chips::Chip> chip_;  // o chip especial do cartucho (D-393)
  std::unique_ptr<jit::Executor> exec_;
  std::unique_ptr<jit::CacheDisco> cache_;
  jit::Motor motor_ = jit::motor_padrao();
  bool comparar_ = false, thread_ = false;
  bool so_mapa_ = false;       // preconverter=1
  std::string arquivo_;        // do cache deste jogo
  std::string pasta_cache_;
  uint64_t limite_ = 1ull << 40;
  uint64_t base_ = 0;  // Snes::cycles - Contexto::ciclos
};

}  // namespace

std::unique_ptr<Core> criar_nucleo_snes() { return std::make_unique<NucleoSnes>(); }

}  // namespace rhemu
