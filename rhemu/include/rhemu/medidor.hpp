// RH-Emu — medidor por quadro: quanto tempo cada parte do console gastou (ex.: EE, VU1, GS, áudio).
//
// O núcleo declara as partes e soma o tempo de cada uma; o front-end abre e fecha cada quadro.
// Além das partes do núcleo há sempre:
//   "outros"   — tempo que não caiu em nenhuma parte (threads sem nome conhecido);
//   "frontend" — tempo do próprio RH-Emu dentro do quadro (hash da imagem, cópia do som).
// O CSV traz uma linha por quadro; o resumo traz média, mediana, p99 e pior de cada coluna.
#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace rhemu {

class Medidor {
 public:
  // Partes do núcleo; "outros" e "frontend" são acrescentadas sozinhas no fim.
  void definir_partes(const std::vector<std::string>& partes);
  const std::vector<std::string>& partes() const { return partes_; }
  int indice(const std::string& parte) const;  // -1 se não existe

  void comecar_quadro();
  void somar(int parte, double ms);
  void somar(const std::string& parte, double ms);
  // Fecha o quadro: "parede_ms" é o tempo de relógio do quadro inteiro (rodar_quadro).
  void fechar_quadro(uint64_t hash_quadro);

  size_t quadros() const { return linhas_.size(); }
  double soma(int parte) const;
  double parede_total_ms() const;

  bool gravar_csv(const std::string& caminho, std::string& erro) const;
  std::string resumo() const;

  // Linha extra para o resumo (ex.: tabela de threads do adaptador libretro).
  void anotar(const std::string& texto) { notas_.push_back(texto); }

  // Mede um trecho com o relógio e soma na parte ao sair do escopo.
  class Trecho {
   public:
    Trecho(Medidor* m, int parte) : m_(m), parte_(parte), t0_(std::chrono::steady_clock::now()) {}
    ~Trecho();
    Trecho(const Trecho&) = delete;
    Trecho& operator=(const Trecho&) = delete;

   private:
    Medidor* m_;
    int parte_;
    std::chrono::steady_clock::time_point t0_;
  };

  int parte_outros() const { return static_cast<int>(partes_.size()) - 2; }
  int parte_frontend() const { return static_cast<int>(partes_.size()) - 1; }

 private:
  struct Linha {
    double parede_ms;
    std::vector<double> ms;
    uint64_t hash;
  };
  std::vector<std::string> partes_{"outros", "frontend"};
  std::vector<double> atual_;
  std::chrono::steady_clock::time_point inicio_{};
  bool aberto_ = false;
  std::vector<Linha> linhas_;
  std::vector<std::string> notas_;
};

// Tempo de CPU de cada thread do processo (para atribuir tempo às partes pelo nome da thread).
struct InfoThread {
  uint64_t id = 0;
  std::string nome;
  uint64_t cpu_ns = 0;  // acumulado desde que a thread nasceu
};

class AmostradorThreads {
 public:
  AmostradorThreads();
  ~AmostradorThreads();
  AmostradorThreads(const AmostradorThreads&) = delete;
  AmostradorThreads& operator=(const AmostradorThreads&) = delete;

  // false no Switch e em sistemas sem tempo de CPU por thread.
  bool suportado() const;
  void amostrar(std::vector<InfoThread>& saida);
  static uint64_t id_thread_atual();

 private:
  struct Impl;
  Impl* impl_;
};

// Regras "nome da thread -> parte": padrões com '*' (sem diferença de maiúsculas).
// "@principal" casa a thread que chama rodar_quadro.
struct RegraThread {
  std::string parte;
  std::string padrao;
};

bool casa_padrao(const std::string& padrao, const std::string& nome);
// Lê regras no formato "PARTE = padrão, padrão" (uma por linha, '#' comenta).
bool ler_regras(const std::string& texto, std::vector<RegraThread>& regras, std::string& erro);
// Regras de fábrica por núcleo (pcsx2/LRPS2: EE, VU1, GS, audio; outros: nucleo, audio).
std::vector<RegraThread> regras_de_fabrica(const std::string& nome_nucleo);
std::vector<std::string> partes_das_regras(const std::vector<RegraThread>& regras);

}  // namespace rhemu
