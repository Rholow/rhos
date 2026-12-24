// RH-Emu — a fila dos desbloqueios que o site ainda não confirmou (Prompt 5B, D-171), em <raiz>/conquistas/fila.json.
//
// Cada item entra no cartão na hora em que a conquista acontece, antes de ir para o site, e só sai quando o site responde que
// recebeu, que ela já estava ganha, ou que a recusa de vez. Guarda só o necessário para mandar depois: o usuário, o jogo
// (número e hash), a conquista, o modo (sempre "normal", D-116) e a hora UTC em que ela aconteceu. Nunca o token nem a senha.
// Um item por linha, para o Relatório do RH Launcher poder contar sem ler JSON (pack/rhpack-entrada.md).
// Só a thread do jogo mexe nela.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rhemu::conquistas {

struct Desbloqueio {
  std::string usuario;
  uint32_t jogo = 0;
  std::string hash;            // o resumo do arquivo que o site reconheceu
  uint32_t conquista = 0;
  std::string modo = "normal";
  int64_t quando = 0;          // segundos desde 1970, UTC, pelo relógio do console
  bool esperou = false;        // na memória: já falhou uma vez ou veio do cartão (o aviso de "enviadas" só conta estas)
};

bool mesmo_usuario(const std::string& a, const std::string& b);   // o site não diferencia maiúsculas

class Fila {
 public:
  explicit Fila(std::string pasta);   // <raiz>/conquistas

  // Lê do cartão. Um arquivo estragado não trava: fica de lado com outro nome e a fila começa vazia. `log` recebe o que
  // aconteceu, sem dados da conta.
  void carregar(std::vector<std::string>& log);
  // false = esta conquista deste usuário já estava na fila (fica a hora mais antiga).
  bool adicionar(const Desbloqueio& d);
  void tirar(const std::string& usuario, uint32_t conquista);
  bool gravar(std::string& erro);     // arquivo temporário e troca pelo nome certo

  const std::vector<Desbloqueio>& itens() const { return v_; }
  std::vector<Desbloqueio>& itens() { return v_; }
  size_t de(const std::string& usuario) const;
  size_t outros(const std::string& usuario) const { return v_.size() - de(usuario); }
  const std::string& arquivo() const { return arq_; }

  // O texto do arquivo e a leitura dele (públicos para os testes).
  static std::string texto(const std::vector<Desbloqueio>& v);
  static bool ler(const std::string& t, std::vector<Desbloqueio>& v);

 private:
  std::string pasta_, arq_;
  std::vector<Desbloqueio> v_;
};

}  // namespace rhemu::conquistas
