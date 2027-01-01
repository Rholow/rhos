#include "otimizacoes.hpp"

#include <cctype>
#include <sstream>

#include "sistemas.hpp"
#include "otimizacoes_jogos.hpp"   // gerado pelo CMake: config/otimizacoes-jogos.txt

namespace rhemu::otimizacoes {
namespace {
constexpr const char* k3D = " ps1 ps2 psp n64 nds dc saturn ";
bool na_lista(const char* l, const std::string& s) { return !*l || std::string(l).find(" " + s + " ") != std::string::npos; }
const std::vector<Opcao> kSimNao = {{"0", "Não"}, {"1", "Sim"}};
}  // namespace

const std::vector<Item>& itens() {
  static const std::vector<Item> v = {
      {"pular_quadros", "Pular quadros", "", {{"0", "Desligado"}, {"1", "1"}, {"2", "2"}, {"3", "3"}, {"auto", "Automático"}},
       "O jogo e o som andam na velocidade certa; só a imagem é desenhada menos vezes. No Automático, só quando o Switch não dá conta."},
      {"cpu_console", "Velocidade da CPU do console", k3D,
       {{"rapida", "Mais rápida", " psp ps2 n64 "}, {"normal", "Normal"}, {"leve", "Mais leve"}, {"muito_leve", "Muito mais leve"}},
       "Mais leve dá menos trabalho ao Switch; mais rápida tira a lentidão do próprio jogo. Fora do Normal, pode quebrar alguns jogos."},
      {"pular_efeitos", "Pular efeitos de buffer", " psp ps2 n64 dc ", kSimNao,
       "Não desenha as telas pequenas que o jogo usa em reflexos, sombras e telões. Mais rápido, mas esses efeitos somem ou ficam errados."},
      {"pular_leituras", "Pular leituras da placa", " psp ps2 n64 nds dc saturn ", kSimNao,
       "Quando o jogo lê a própria imagem, usa a do quadro anterior em vez de esperar a placa de vídeo. Alguns efeitos podem falhar."},
      {"textura_preguicosa", "Cache de texturas preguiçoso", " psp ", kSimNao,
       "Confere as texturas que não mudam só de vez em quando. Raramente, uma textura animada demora um pouco a trocar."},
      {"pular_repetidos", "Pular quadros repetidos", " psp ps2 ", kSimNao, "Não monta de novo uma tela igual à anterior. A imagem não muda."},
      {"disco_rapido", "Leitura de disco rápida", " ps1 ps2 psp dc saturn nds ", kSimNao,
       "Os carregamentos ficam mais curtos. Alguns jogos contam com a demora do disco: se um vídeo ou uma música falhar, desligue."},
      {"resolucao", "Resolução interna", " dc ", {{"0.5", "0,5x"}, {"1", "1x"}, {"2", "2x (só na TV)"}},
       "0,5x é mais leve e menos nítida. 2x deixa o 3D mais nítido, pesa bem mais e só vale na TV."},
      {"video_thread", "Vídeo em outro núcleo", " ps2 psp n64 nds dc saturn ", kSimNao,
       "Desenha ao lado da CPU do console, em outro núcleo do Switch. A imagem é a mesma. Se o jogo travar ou fechar, experimente Não."},
  };
  return v;
}
const Item* item(const std::string& chave) {
  for (const Item& i : itens()) if (chave == i.chave) return &i;
  return nullptr;
}
bool tem(const Item& i, const std::string& s) { return s.empty() || na_lista(i.consoles, s); }
bool tem(const Item& i, const std::string& s, const std::string& valor) {
  if (!tem(i, s)) return false;
  for (const Opcao& o : i.opcoes) if (valor == o.valor) return s.empty() || na_lista(o.consoles, s);
  return false;
}

const char* nome(Modo m) { return m == Exato ? "Exato" : m == Rapido ? "Rápido" : "Equilibrado"; }
bool modo_de(const std::string& v, Modo& m) {
  if (v == "exato") m = Exato;
  else if (v == "equilibrado") m = Equilibrado;
  else if (v == "rapido" || v == "rápido") m = Rapido;
  else return false;
  return true;
}
Modo modo_de_fabrica(const std::string& s) { return !s.empty() && na_lista(k3D, s) ? Equilibrado : Exato; }

std::string do_modo(const std::string& s, const std::string& c, Modo m) {
  if (c == "video_thread") return "1";   // a imagem, o som e os estados são os mesmos, byte por byte (D-401 a D-407)
  if (c == "resolucao") return "1";
  if (c == "cpu_console") return m == Rapido ? "leve" : "normal";
  if (c == "pular_quadros") return m == Exato ? "0" : "auto";
  if (m == Exato) return "0";
  if (c == "textura_preguicosa" || c == "pular_repetidos") return "1";
  // No PSP os jogos também rodavam do cartão de memória, bem mais rápido que o disco, e no DS cada cartucho tem a sua velocidade.
  if (c == "disco_rapido") return m == Rapido || s == "psp" || s == "nds" ? "1" : "0";
  return m == Rapido ? "1" : "0";   // pular_efeitos, pular_leituras
}

std::string limpar_codigo(const std::string& c) {
  std::string r;
  for (const char x : c) if (std::isalnum(static_cast<unsigned char>(x))) r += static_cast<char>(std::toupper(static_cast<unsigned char>(x)));
  return r;
}

void ListaPorJogo::ler(const std::string& texto, std::vector<std::string>* erros) {
  std::istringstream f(texto);
  std::string linha, sistema;
  std::vector<size_t> daqui;   // as regras da seção
  for (int n = 1; std::getline(f, linha); n++) {
    const auto erro = [&](const std::string& o) { if (erros) erros->push_back("linha " + std::to_string(n) + ": " + o); };
    if (const size_t c = linha.find(';'); c != std::string::npos) linha.erase(c);
    if (n == 1 && linha.rfind("\xEF\xBB\xBF", 0) == 0) linha.erase(0, 3);
    std::istringstream l(linha);
    std::string p;
    const size_t a = linha.find('['), b = linha.find(']');
    if (a != std::string::npos) {
      sistema.clear(), daqui.clear();
      std::istringstream t(linha.substr(a + 1, (b == std::string::npos ? linha.size() : b) - a - 1));
      t >> sistema;
      int modos = 0;
      const size_t ini = regras_.size();
      while (t >> p) {
        Modo m;
        const size_t ig = p.find('=');
        if (modo_de(p, m)) { modos |= 1 << m; continue; }
        const std::string chave = p.substr(0, ig), valor = ig == std::string::npos ? "" : p.substr(ig + 1);
        const Item* i = item(chave);
        if (!i || !sistema_por_id(sistema) || !tem(*i, sistema, valor)) { erro("\"" + p + "\" não existe no console \"" + sistema + "\""); continue; }
        daqui.push_back(regras_.size()), regras_.push_back({0, chave, valor});
      }
      for (size_t k = ini; k < regras_.size(); k++) regras_[k].modos = modos ? modos : 1 << Equilibrado | 1 << Rapido;
      continue;
    }
    while (l >> p) {
      if (daqui.empty()) { erro("\"" + p + "\" não está em nenhuma seção que valha"); continue; }
      std::vector<size_t>& v = jogos_[sistema + " " + limpar_codigo(p)];
      v.insert(v.end(), daqui.begin(), daqui.end());
    }
  }
}
std::map<std::string, std::string> ListaPorJogo::obter(const std::string& sistema, const std::string& codigo, Modo m) const {
  std::map<std::string, std::string> r;
  if (m == Exato || codigo.empty()) return r;
  const auto i = jogos_.find(sistema + " " + limpar_codigo(codigo));
  if (i == jogos_.end()) return r;
  for (const size_t k : i->second) if (regras_[k].modos >> m & 1) r[regras_[k].chave] = regras_[k].valor;
  return r;
}
bool ListaPorJogo::fala_de(const std::string& s) const {
  const auto i = jogos_.lower_bound(s + " ");
  return i != jogos_.end() && i->first.rfind(s + " ", 0) == 0;
}
const ListaPorJogo& lista_de_fabrica() {
  static const ListaPorJogo l = [] { ListaPorJogo x; x.ler(kOtimizacoesJogos); return x; }();
  return l;
}

Decisao decidir(const std::string& s, const std::string& codigo, bool tv, const std::function<std::string(const std::string&)>& dono, const ListaPorJogo* do_cartao) {
  Decisao d;
  d.modo_do_dono = modo_de(dono(kModo), d.modo);
  if (!d.modo_do_dono) d.modo = modo_de_fabrica(s);
  auto lista = lista_de_fabrica().obter(s, codigo, d.modo);
  if (do_cartao) for (const auto& [k, v] : do_cartao->obter(s, codigo, d.modo)) lista[k] = v;
  for (const Item& i : itens()) {
    if (!tem(i, s)) continue;
    Valor v{i.chave, dono(i.chave), De::DoDono};
    if (!tem(i, s, v.valor)) {   // "", "modo" ou um valor que este console não tem
      const auto l = lista.find(i.chave);
      v.de = l == lista.end() ? De::DoModo : De::DaLista;
      v.valor = l == lista.end() ? do_modo(s, i.chave, d.modo) : l->second;
    }
    if (v.chave == "resolucao" && v.valor == "2" && !tv) v.valor = "1";
    d.valores.push_back(std::move(v));
  }
  return d;
}
std::string Decisao::texto() const {
  std::string t = std::string("modo ") + nome(modo) + (modo_do_dono ? " (escolhido)" : " (de fábrica)");
  for (const Valor& v : valores) t += ", " + v.chave + "=" + v.valor + (v.de == De::DaLista ? " (lista do jogo)" : v.de == De::DoDono ? " (escolhido)" : "");
  return t;
}

}  // namespace rhemu::otimizacoes
