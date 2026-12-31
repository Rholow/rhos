// RH-Emu — a segunda thread de vídeo dos consoles 3D (D-401), no molde da PPU do SNES (D-188). A CPU do console pede as tarefas
// de desenho, que rodam uma por vez e na ordem do pedido; antes de mexer em algo que um desenho pendente lê, ou de ler o que ele
// escreve, ela espera. No Switch a thread fica no núcleo 1, com a prioridade do jogo (o 0 é da CPU e do app; o 2, da tradução).
// Desligada (video_thread=0), a tarefa roda na hora, no mesmo lugar: o resultado é o mesmo nos dois modos.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <type_traits>

#include "../jit/fp_host.hpp"

namespace rhemu::g3d {

class FilaVideo {
public:
    FilaVideo() = default;
    FilaVideo(const FilaVideo&) = delete;
    FilaVideo& operator=(const FilaVideo&) = delete;
    ~FilaVideo() { ligar(false); }

    // Liga ou desliga a thread (espera o que estiver pendente). Se o sistema não der a thread, segue tudo na mesma.
    void ligar(bool sim);
    bool ligada() const { return t_.joinable(); }
    // Quem pede também está no núcleo 1 (a VU1 do PS2, D-443): a de vídeo fica com prioridade menor, e quem espera dorme em vez de girar.
    void no_nucleo_do_dono(bool sim) { junto_ = sim; }
    // A segunda metade do desenho do GS (D-446): no núcleo 2, dividindo a vez com a tradução. Também antes de ligar().
    void no_nucleo_2() { junto_ = true, nucleo_ = 2; }
    // Só para medir (video_desenho=0): as tarefas não rodam, e a conta é a da CPU sozinha.
    void soltar(bool sim) { esperar(), soltar_ = sim; }
    bool solta() const { return soltar_; }
    // Quem desenha pelo processador está na thread de vídeo? Então fica nela: outra thread tomaria o lugar da CPU do console.
    static bool aqui() { return na_fila_; }
    static inline bool de_fabrica = true;   // os testes de sempre rodam também com 0 (RHEMU_TESTE_VIDEO_THREAD)

    // Pede uma tarefa: uma lambda pequena, que se copia byte a byte (ponteiros e números). Volta a senha dela.
    template <class F>
    uint32_t pedir(const F& f) {
        static_assert(sizeof(F) <= sizeof(Tarefa::dados) && std::is_trivially_copyable_v<F> && std::is_trivially_destructible_v<F>);
        const uint32_t n = pedidas_ + 1;
        if (soltar_ || !ligada()) {
            if (!soltar_) f();
            pedidas_ = n, feitas_.store(n, std::memory_order_relaxed);
            return n;
        }
        if ((int32_t)(n - feitas_.load(std::memory_order_acquire)) > (int32_t)kVagas) esperar(n - kVagas);
        Tarefa& t = v_[n % kVagas];
        t.roda = [](const void* d) { (*static_cast<const F*>(d))(); };
        t.fp = jit::fp_guardar();   // o DC monta o quadro no modo de ponto flutuante em que o SH-4 estava
        std::memcpy(t.dados, &f, sizeof f);
        pedidas_ = n;
        publicar(n);
        return n;
    }
    bool pronta(uint32_t senha) const { return (int32_t)(feitas_.load(std::memory_order_acquire) - senha) >= 0; }
    void esperar(uint32_t senha) { if (!pronta(senha)) esperar_(senha); }
    void esperar() { esperar(pedidas_); }

    // Para o status(): "vídeo em outra thread (núcleo 1 no Switch); N tarefas, N esperas da CPU (N ms)".
    std::string texto() const;
    uint64_t esperas() const { return esperas_; }

private:
    static constexpr uint32_t kVagas = 512;
    struct Tarefa {
        void (*roda)(const void*) = nullptr;
        uint64_t fp = 0;
        alignas(16) unsigned char dados[64];
    };
    void publicar(uint32_t n);
    void esperar_(uint32_t senha);
    void laco();

    static inline thread_local bool na_fila_ = false;
    Tarefa v_[kVagas];
    std::thread t_;
    uint32_t pedidas_ = 0;                                  // só a CPU mexe
    uint64_t esperas_ = 0, ns_ = 0;
    bool soltar_ = false, junto_ = false;
    int nucleo_ = 1;
    alignas(64) std::atomic<uint32_t> pedido_{0};           // até onde a thread pode ir
    alignas(64) std::atomic<uint32_t> feitas_{0};
    alignas(64) std::atomic<bool> dormindo_{false};
    std::atomic<bool> sair_{false};
};

}  // namespace rhemu::g3d
