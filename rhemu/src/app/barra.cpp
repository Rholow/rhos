#include "barra.hpp"

#include <algorithm>

namespace rhemu::app {

void Barra::pagina(const std::string& titulo, std::vector<ItemBarra> itens, const std::string& rodape, const std::string& situacao) {
  titulo_ = titulo;
  situacao_ = situacao;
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
  if (i.limpar && t.apertou(TY)) return i.limpar();
  if (t.apertou(TA)) {
    if (i.acao) i.acao();
    else if (i.mudar) i.mudar(1);
  }
}

std::string Barra::selecionado() const {
  const auto it = sel_.find(titulo_);
  return it == sel_.end() || itens_.empty() ? std::string() : itens_[static_cast<size_t>(it->second)].texto;
}

void Barra::desenhar(Tela& t, uint32_t fundo) const {
  const int a = static_cast<int>(t.altura()), n = static_cast<int>(itens_.size());
  t.limpar(fundo);
  t.retangulo(0, 0, kLargura, a, 0xF0181C22);
  t.retangulo(kLargura, 0, 1, a, 0xF03D8BFD);
  t.texto(12, 10, titulo_, cor::Texto, 2);
  int y0 = 34;
  for (const auto& l : Tela::quebrar(situacao_, (kLargura - 24) / 8)) {
    if (y0 > 34 + 3 * 11) break;
    t.texto(12, y0, l, cor::Apagado);
    y0 += 11;
  }
  if (!situacao_.empty()) y0 += 6;
  // O rodapé cresce com o texto (até 8 linhas), e a lista fica com o resto.
  std::string r = rodape_;
  uint32_t cr = cor::Apagado;
  const int s = n ? sel_.at(titulo_) : 0;
  if (n) {
    const ItemBarra& i = itens_[static_cast<size_t>(s)];
    if (!i.desligado.empty()) r = i.desligado, cr = cor::Aviso;
    else if (!i.ajuda.empty()) r = i.ajuda;
  }
  auto pe = Tela::quebrar(r, (kLargura - 24) / 8);
  if (pe.size() > 8) pe.resize(8);
  const int ype = a - 14 - 11 * std::max(4, static_cast<int>(pe.size())), passo = 14, linhas = (ype - 8 - y0) / passo;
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
  if (n > linhas) t.texto(kLargura - 40, ype - 17, std::to_string(s + 1) + "/" + std::to_string(n), cor::Apagado);
  t.retangulo(12, ype - 6, kLargura - 24, 1, cor::Painel);
  for (size_t k = 0; k < pe.size(); k++) t.texto(12, ype + 11 * static_cast<int>(k), pe[k], cr);
  t.texto(12, a - 12, n && itens_[static_cast<size_t>(s)].limpar ? "A: trocar  Y: sem botão  B: voltar" : "A: escolher   B: voltar", cor::Apagado);
}

}  // namespace rhemu::app
