// RH-Emu — saves do cartucho e estados com gravação atômica.
#include "rhemu/estados.hpp"

#include <algorithm>
#include <cstring>

#include "rhemu/util.hpp"

namespace rhemu {

namespace {
constexpr char Magica[4] = {'R', 'H', 'E', 'S'};
constexpr char MagicaAnexo[4] = {'R', 'H', 'A', 'N'};
constexpr uint32_t VersaoEstado = 1;

void por32(std::vector<uint8_t>& v, uint32_t x) {
  for (int i = 0; i < 4; i++) v.push_back(static_cast<uint8_t>(x >> (8 * i)));
}
void por64(std::vector<uint8_t>& v, uint64_t x) {
  for (int i = 0; i < 8; i++) v.push_back(static_cast<uint8_t>(x >> (8 * i)));
}
uint64_t ler_n(const uint8_t* p, int n) {
  uint64_t x = 0;
  for (int i = 0; i < n; i++) x |= static_cast<uint64_t>(p[i]) << (8 * i);
  return x;
}
}  // namespace

std::string caminho_save(const LocalJogo& l) {
  return juntar(juntar(juntar(l.raiz, "saves"), l.sistema), l.jogo + ".srm");
}

std::string caminho_estado(const LocalJogo& l, int slot) {
  std::string nome = l.jogo;
  if (slot == SlotAuto) nome += ".auto";
  else if (slot >= 2) nome += "." + std::to_string(slot);
  return juntar(juntar(juntar(l.raiz, "estados"), l.sistema), nome + ".state");
}

// Cabeçalho: "RHES" | versão u32 | tamanho do nome u32 | nome | tamanho u64 | xxh3 u64 | dados
// Depois dos dados, se houver anexo: "RHAN" | tamanho u32 | xxh3 u64 | anexo
std::vector<uint8_t> empacotar_estado(const std::string& nucleo, std::span<const uint8_t> dados, std::span<const uint8_t> anexo) {
  std::vector<uint8_t> v;
  v.reserve(dados.size() + 48 + nucleo.size() + anexo.size());
  v.insert(v.end(), Magica, Magica + 4);
  por32(v, VersaoEstado);
  por32(v, static_cast<uint32_t>(nucleo.size()));
  v.insert(v.end(), nucleo.begin(), nucleo.end());
  por64(v, dados.size());
  por64(v, xxh3(dados.data(), dados.size()));
  v.insert(v.end(), dados.begin(), dados.end());
  if (!anexo.empty()) {
    v.insert(v.end(), MagicaAnexo, MagicaAnexo + 4);
    por32(v, static_cast<uint32_t>(anexo.size()));
    por64(v, xxh3(anexo.data(), anexo.size()));
    v.insert(v.end(), anexo.begin(), anexo.end());
  }
  return v;
}

bool desempacotar_estado(std::span<const uint8_t> a, std::vector<uint8_t>& dados, std::string& nucleo,
                         std::string& erro, std::vector<uint8_t>* anexo) {
  if (anexo) anexo->clear();
  nucleo.clear();
  if (a.size() < 12 || std::memcmp(a.data(), Magica, 4) != 0) {
    dados.assign(a.begin(), a.end());  // estado cru (rhos-emu antigo / RetroArch)
    return true;
  }
  uint32_t ver = static_cast<uint32_t>(ler_n(a.data() + 4, 4));
  uint32_t tn = static_cast<uint32_t>(ler_n(a.data() + 8, 4));
  if (ver != VersaoEstado || a.size() < 12ull + tn + 16) {
    erro = "estado com cabeçalho inválido";
    return false;
  }
  nucleo.assign(reinterpret_cast<const char*>(a.data() + 12), tn);
  const uint8_t* p = a.data() + 12 + tn;
  uint64_t tam = ler_n(p, 8), h = ler_n(p + 8, 8);
  const uint64_t fim = 12ull + tn + 16 + tam;
  uint64_t resto = tam <= a.size() && a.size() >= fim ? a.size() - fim : UINT64_MAX;
  const uint8_t* x = p + 16 + tam;
  if (resto != UINT64_MAX && resto > 16 && std::memcmp(x, MagicaAnexo, 4) == 0 && ler_n(x + 4, 4) == resto - 16) {
    // Um anexo estragado não invalida o estado: só fica de fora.
    if (anexo && xxh3(x + 16, resto - 16) == ler_n(x + 8, 8)) anexo->assign(x + 16, x + resto);
    resto = 0;
  }
  if (resto != 0) {
    erro = "estado cortado (tamanho não confere)";
    return false;
  }
  if (xxh3(p + 16, tam) != h) {
    erro = "estado corrompido (xxh3 não confere)";
    return false;
  }
  dados.assign(p + 16, p + 16 + tam);
  return true;
}

bool estado_inteiro(std::span<const uint8_t> a) {
  if (a.size() < 12 || std::memcmp(a.data(), Magica, 4) != 0) return false;   // só com o cabeçalho RHES
  std::vector<uint8_t> dados;
  std::string nucleo, erro;
  return desempacotar_estado(a, dados, nucleo, erro, nullptr);
}

bool salvar_estado_arquivo(Core& c, const std::string& caminho, std::string& erro, std::span<const uint8_t> anexo) {
  std::vector<uint8_t> dados;
  if (!c.salvar_estado(dados)) {
    erro = "o núcleo não salvou o estado";
    return false;
  }
  if (c.discos() > 1) {   // D-387: qual disco está no leitor
    dados.insert(dados.end(), {'R', 'H', 'D', 'C'});
    por32(dados, static_cast<uint32_t>(c.disco_atual() + 1));
  }
  auto arq = empacotar_estado(c.info().nome, dados, anexo);
  return gravar_atomico(caminho, arq, erro);
}

bool carregar_estado_arquivo(Core& c, const std::string& caminho, std::string& erro, std::vector<uint8_t>* anexo) {
  std::vector<uint8_t> arq, dados;
  std::string nucleo;
  if (!ler_arquivo_atomico(caminho, arq, erro, estado_inteiro)) return false;
  if (!desempacotar_estado(arq, dados, nucleo, erro, anexo)) return false;
  if (!nucleo.empty() && nucleo != c.info().nome) {
    erro = "estado é do núcleo " + nucleo + ", não de " + c.info().nome;
    return false;
  }
  if (const size_t t = dados.size(); t > 8 && std::memcmp(&dados[t - 8], "RHDC", 4) == 0) {
    const size_t n = static_cast<size_t>(ler_n(&dados[t - 4], 4));
    dados.resize(t - 8);
    if (n && n != c.disco_atual() + 1 && !c.trocar_disco(n - 1, erro, true)) {
      erro = "o estado é do disco " + std::to_string(n) + " (" + erro + ")";
      return false;
    }
  }
  if (!c.carregar_estado(dados)) {
    erro = "o núcleo recusou o estado";
    return false;
  }
  return true;
}

bool salvar_estado(Core& c, const LocalJogo& l, int slot, std::string& erro, std::span<const uint8_t> anexo) {
  return salvar_estado_arquivo(c, caminho_estado(l, slot), erro, anexo);
}

bool carregar_estado(Core& c, const LocalJogo& l, int slot, std::string& erro, std::vector<uint8_t>* anexo) {
  return carregar_estado_arquivo(c, caminho_estado(l, slot), erro, anexo);
}

bool SaveCartucho::carregar(Core& c, const LocalJogo& l, std::string& erro) {
  auto mem = c.memoria_save();
  if (mem.empty()) return true;
  std::vector<uint8_t> dados;
  std::string e2;
  // D-233: um .tmp que ficou da troca só vale com o tamanho do save do núcleo.
  const size_t quer = mem.size();
  if (!ler_arquivo_atomico(caminho_save(l), dados, e2, [quer](std::span<const uint8_t> d) { return d.size() == quer; })) {
    hash_gravado_ = xxh3(mem.data(), mem.size());
    return true;  // jogo sem save ainda
  }
  std::memcpy(mem.data(), dados.data(), std::min(mem.size(), dados.size()));
  hash_gravado_ = xxh3(mem.data(), mem.size());
  return true;
}

bool SaveCartucho::gravar_se_mudou(Core& c, const LocalJogo& l, std::string& erro) {
  auto mem = c.memoria_save();
  if (mem.empty()) return true;
  uint64_t h = xxh3(mem.data(), mem.size());
  if (h == hash_gravado_) return true;
  if (!gravar_atomico(caminho_save(l), mem, erro)) return false;
  hash_gravado_ = h;
  return true;
}

}  // namespace rhemu
