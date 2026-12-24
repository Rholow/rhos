#include "barra.hpp"

#include <algorithm>

namespace rhemu::app {

void Barra::pagina(const std::string& titulo, std::vector<ItemBarra> itens, const std::string& rodape) {
  titulo_ = titulo;
  rodape_ = rodape;
  itens_ = std::move(itens);
  int& s = sel_[titulo_];
  s = std::clamp(s, 0, std::max(0, static_cast<int>(itens_.size()) - 1));
}

void Barra::usar(const Teclas& t) {
  const int n = static_cast<int>(itens_.size());
  if (!n) return;
  int& s = sel_[titulo_];
  if (t.repete(TBaixo)) s = (s + 1) % n;
  if (t.repete(TCima)) s = (s + n - 1) % n;
  ItemBarra i = itens_[static_cast<size_t>(s)];   // cópia: a ação pode trocar a página
  if (!i.desligado.empty()) return;
  if (i.mudar && t.repete(TEsquerda)) i.mudar(-1);
  if (i.mudar && t.repete(TDireita)) i.mudar(1);
  if (t.apertou(TA)) {
    if (i.acao) i.acao();
    else if (i.mudar) i.mudar(1);
  }
}

void Barra::desenhar(Tela& t, uint32_t fundo) const {
  const int a = static_cast<int>(t.altura()), n = static_cast<int>(itens_.size());
  t.limpar(fundo);
  t.retangulo(0, 0, kLargura, a, 0xF0181C22);
  t.retangulo(kLargura, 0, 1, a, 0xF03D8BFD);
  t.texto(12, 10, titulo_, cor::Texto, 2);
  const int y0 = 34, passo = 14, linhas = (a - y0 - 66) / passo;
  const int s = n ? sel_.at(titulo_) : 0;
  const int topo = std::clamp(s - linhas + 1, 0, std::max(0, n - linhas));
  for (int k = topo; k < std::min(n, topo + linhas); k++) {
    const ItemBarra& i = itens_[static_cast<size_t>(k)];
    const int y = y0 + (k - topo) * passo;
    const bool sel = k == s;
    if (sel) t.retangulo(6, y - 3, kLargura - 12, passo, i.desligado.empty() ? cor::Destaque : cor::Painel);
    const uint32_t c = !i.desligado.empty() ? cor::Apagado : sel ? 0xFFFFFFFF : cor::Texto;
    t.texto(12, y, i.texto, c);
    if (!i.valor.empty()) {
      const std::string v = i.mudar && i.desligado.empty() ? "< " + i.valor + " >" : i.valor;
      t.texto(kLargura - 12 - Tela::largura_texto(v), y, v, c);
    }
  }
  if (n > linhas) t.texto(kLargura - 40, a - 60, std::to_string(s + 1) + "/" + std::to_string(n), cor::Apagado);
  std::string r = rodape_;
  uint32_t c = cor::Apagado;
  if (n) {
    const ItemBarra& i = itens_[static_cast<size_t>(s)];
    if (!i.desligado.empty()) r = i.desligado, c = cor::Aviso;
    else if (!i.ajuda.empty()) r = i.ajuda;
  }
  t.retangulo(12, a - 64, kLargura - 24, 1, cor::Painel);
  int y = a - 58;
  for (const auto& l : Tela::quebrar(r, (kLargura - 24) / 8)) {
    if (y > a - 24) break;
    t.texto(12, y, l, c);
    y += 11;
  }
  t.texto(12, a - 12, "A: escolher   B: voltar", cor::Apagado);
}

}  // namespace rhemu::app
