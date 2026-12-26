// RH-Emu — utilidades do rhemu-core: arquivos (gravação atômica) e hash dos quadros.
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "rhemu/core.hpp"

namespace rhemu {

bool ler_arquivo(const std::string& caminho, std::vector<uint8_t>& dados, std::string& erro);

// Grava em "<caminho>.tmp", força ao disco (fsync, no Switch também) e troca pelo nome final (o arquivo antigo só some
// quando o novo está inteiro). No Switch, que não troca por cima, são duas trocas: o antigo vira "<caminho>.old" e o
// ".tmp" vira o final (gravar_atomico_duas_trocas).
bool gravar_atomico(const std::string& caminho, std::span<const uint8_t> dados, std::string& erro);
// As duas trocas do Switch, em qualquer plataforma (os testes usam no PC). `parar_em` (só nos testes) para como se o
// console desligasse: 1 com o ".tmp" gravado, 2 com o final já virado ".old", 3 com o ".tmp" já virado final.
bool gravar_atomico_duas_trocas(const std::string& caminho, std::span<const uint8_t> dados, std::string& erro, int parar_em = 0);
// Lê o final. Se ele sumiu no meio da troca: o ".tmp", se `inteiro` disser que ele está inteiro (estado: cabeçalho RHES
// com o xxh3; save: o tamanho que o núcleo espera); senão o ".old" (D-233).
bool ler_arquivo_atomico(const std::string& caminho, std::vector<uint8_t>& dados, std::string& erro,
                         const std::function<bool(std::span<const uint8_t>)>& inteiro = {});

bool criar_pastas(const std::string& caminho);
bool existe(const std::string& caminho);
std::string nome_sem_extensao(const std::string& caminho);  // "x/y/God of War.iso" -> "God of War"
std::string juntar(const std::string& a, const std::string& b);

// v0.4, Prompt 1 (D-238): o tempo que o núcleo passou esperando a placa de vídeo (dkFenceWait no Switch), somado desde a
// abertura do app, de todas as threads. O app tira a diferença por quadro (Mostrar FPS, medidas.txt, Teste de velocidade).
void somar_espera_placa(uint64_t ns);
uint64_t espera_placa_ns();
template <class F>
auto medir_espera_placa(F&& f) {
  const auto t0 = std::chrono::steady_clock::now();
  auto r = f();
  somar_espera_placa(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count()));
  return r;
}

// Prompt Correção (D-375): o núcleo fala com o app sem depender dele. anotar() vai para o log.txt, já gravado no cartão;
// avisar_dono() também aparece na tela, uma vez, por cima do jogo (o que pode sair errado num jogo que abriu mesmo assim).
// Sem app (headless, testes) as duas saem no stderr.
void anotar(const char* fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;
void avisar_dono(const std::string& texto);
std::string tomar_aviso();                          // o próximo aviso para a tela; vazio = nenhum
void ao_anotar(void (*f)(const char* linha));       // o app põe o log dele aqui

uint64_t xxh3(const void* dados, size_t n);
std::string hex64(uint64_t v);

// Hash dos quadros: xxh3 de cada quadro (só os pixels visíveis, linha a linha, mais largura,
// altura e formato) e um hash acumulado de todos os quadros, na ordem.
class HashQuadros {
 public:
  // Devolve o hash deste quadro (um quadro repetido tem o hash do anterior).
  uint64_t somar(const Quadro& q);
  uint64_t ultimo() const { return ultimo_; }
  uint64_t acumulado() const { return acumulado_; }
  uint64_t quadros() const { return n_; }

 private:
  uint64_t ultimo_ = 0;
  uint64_t acumulado_ = 0;
  uint64_t n_ = 0;
};

}  // namespace rhemu
