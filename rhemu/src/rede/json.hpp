// RH-Emu — leitor de JSON pequeno, para as respostas do Google e do RetroAchievements e para a chave colada no nuvem.ini.
// Quem não existe ou é de outro tipo lê como vazio: j["a"]["b"].texto() nunca falha.
#pragma once
#include <string>
#include <utility>
#include <vector>

namespace rhemu::rede {

class Json {
 public:
  enum Tipo { Nada, Logico, Numero, Texto, Lista, Objeto };
  static bool ler(const std::string& t, Json& j);   // false = não é JSON

  Tipo tipo() const { return tipo_; }
  const std::string& texto() const { return tipo_ == Texto ? s_ : vazio().s_; }
  double numero(double padrao = 0) const { return tipo_ == Numero ? n_ : padrao; }
  bool logico() const { return tipo_ == Logico && n_ != 0; }
  const std::vector<Json>& lista() const { return tipo_ == Lista ? v_ : vazio().v_; }
  const std::vector<std::pair<std::string, Json>>& campos() const { return c_; }
  const Json& operator[](const std::string& nome) const {
    for (const auto& [n, v] : c_) if (n == nome) return v;
    return vazio();
  }

 private:
  static const Json& vazio();
  friend struct LeitorJson;
  Tipo tipo_ = Nada;
  double n_ = 0;
  std::string s_;
  std::vector<Json> v_;
  std::vector<std::pair<std::string, Json>> c_;
};

std::string aspas(const std::string& t);   // o texto pronto para ir num JSON, com as aspas

}  // namespace rhemu::rede
