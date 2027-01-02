// RH-Emu — "Digitar pelo celular" (Prompt R, D-650): um servidor HTTP pequeno, só enquanto a tela do QR está aberta, para o
// celular mandar o usuário e a senha do RetroAchievements. O mesmo código no PC dos testes e no Switch (sockets BSD, sem
// thread: o app chama passo() a cada quadro e nada aqui espera). No Windows não há servidor (abrir() diz que não dá).
//
// Regras: só endereços da rede local (10.x, 172.16-31.x, 192.168.x; 127.x só nos testes); um pedido por vez; o pedido inteiro
// tem até 8 KB e 10 s para chegar; o código de 6 números confere o pedido. Nada do que chega vai para o log: quem usa só anota
// "celular: recebido" ou "celular: código errado". O corpo do pedido (que tem a senha) é apagado da memória logo depois de lido.
#pragma once
#include <chrono>
#include <cstdint>
#include <string>

namespace rhemu::app::celular {

// Zera o texto na memória e o esvazia (a senha, depois de usada).
void apagar_texto(std::string& t);
// `ip` na ordem normal (o primeiro número nos 8 bits de cima).
bool endereco_local(uint32_t ip, bool aceitar_127);
// Seis números ao acaso ("042917").
std::string sortear_codigo();
// A página do celular e as respostas (públicas para os testes).
std::string pagina_formulario();
std::string pagina_resposta(const std::string& titulo, const std::string& texto);
// Um campo de um corpo application/x-www-form-urlencoded ("" = não tem).
std::string campo_do_formulario(const std::string& corpo, const std::string& nome);

struct Recebido {
  std::string usuario, senha;
};

class Servidor {
 public:
  ~Servidor() { fechar(); }
  // Tenta a porta e as `reserva` seguintes. false = não abriu (o erro diz por quê).
  bool abrir(uint16_t porta, int reserva, bool aceitar_127, std::string& erro);
  void fechar();
  bool aberto() const { return escuta_ >= 0; }
  uint16_t porta() const { return porta_; }
  void codigo(const std::string& c) { codigo_ = c; }
  const std::string& codigo() const { return codigo_; }
  int erros() const { return erros_; }

  enum class Evento : uint8_t { Nada, Pagina, Recebido, CodigoErrado, Recusado };
  // Atende o que chegou, sem esperar. Recebido: `r` tem o usuário e a senha (quem usa apaga a senha depois).
  Evento passo(Recebido& r);

 private:
  Evento atender(Recebido& r);
  void responder(int codigo, const std::string& html);
  void largar_cliente();

  int escuta_ = -1, cliente_ = -1;
  uint16_t porta_ = 0;
  bool aceitar_127_ = false;
  std::string codigo_, pedido_;
  int erros_ = 0;
  std::chrono::steady_clock::time_point prazo_{}, aceito_{};   // aceito_: quando o cliente de agora entrou
};

}  // namespace rhemu::app::celular
