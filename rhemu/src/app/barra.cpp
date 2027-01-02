#include "barra.hpp"

#include <algorithm>

#include "visual.hpp"

namespace rhemu::app {

void Barra::pagina(const std::string& titulo, std::vector<ItemBarra> itens, const std::string& rodape, const std::string& situacao, bool aviso) {
  titulo_ = titulo;
  situacao_ = situacao;
  aviso_ = aviso;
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

// Prompt V (D-459): na letra lisa, tudo em pontos e posto pela largura medida: o título numa linha (diminui se for longo), o
// valor à direita e o nome do item até ele, o rodapé quebrado em linhas dentro da coluna e as dicas em botõezinhos.
void Barra::desenhar(Tela& t, uint32_t fundo, bool limpar) const {
  const float A = Tela::kLogA, L = kLargura, m = 12, larg = L - 2 * m;
  const int n = static_cast<int>(itens_.size());
  if (limpar) t.limpar(fundo);
  t.retangulo(0, 0, kLargura, static_cast<int>(A), 0xF0141922);
  t.retangulo(kLargura, 0, 1, static_cast<int>(A), 0xF03D8BFD);
  Tela::Letra le;
  le.tam = 17;
  le.forte = true;
  le.largura_max = larg;
  le.linhas_max = 2;
  float y0 = 9 + t.escrever(m, 9, titulo_, cor::Texto, le) + 3;
  if (!situacao_.empty()) {
    le = {};
    le.tam = 9.5f;
    le.largura_max = larg;
    le.linhas_max = 3;
    le.encolher = 1;
    y0 += t.escrever(m, y0, situacao_, aviso_ ? cor::Aviso : cor::Apagado, le) + 4;
  }
  y0 += 4;
  // O rodapé cresce com o texto (até 8 linhas), e a lista fica com o resto.
  std::string r = rodape_;
  uint32_t cr = cor::Apagado;
  const int s = n ? sel_.at(titulo_) : 0;
  if (n) {
    const ItemBarra& i = itens_[static_cast<size_t>(s)];
    if (!i.desligado.empty()) r = i.desligado, cr = cor::Aviso;
    else if (!i.ajuda.empty()) r = i.ajuda;
  }
  const float tam_pe = 9.5f, lh_pe = t.altura_linha(tam_pe);
  const size_t linhas_pe = std::min<size_t>(8, std::max<size_t>(4, t.quebrar_l(r, larg, tam_pe).size()));
  const float alto_dica = 12, y_dica = A - Tela::kMargemY - alto_dica;
  const float ype = y_dica - 6 - lh_pe * static_cast<float>(linhas_pe), passo = 16;
  int linhas = std::max(1, static_cast<int>((ype - 8 - y0) / passo));
  if (n > linhas) linhas = std::max(1, static_cast<int>((ype - 9 - t.altura_linha(9) - y0) / passo));   // e a conta "3/19" embaixo
  const int topo = std::clamp(s - linhas + 1, 0, std::max(0, n - linhas));
  for (int k = topo; k < std::min(n, topo + linhas); k++) {
    const ItemBarra& i = itens_[static_cast<size_t>(k)];
    const float y = y0 + static_cast<float>(k - topo) * passo;
    const bool sel = k == s;
    if (sel) t.arredondado(6, y, L - 12, passo - 1, 4, i.desligado.empty() ? cor::Destaque : cor::Painel);
    const uint32_t c = !i.desligado.empty() ? cor::Apagado : sel ? 0xFFFFFFFF : cor::Texto;
    Tela::Letra li;
    li.tam = 11;
    li.linhas_max = 1;
    float wv = 0;
    if (!i.valor.empty()) {
      const std::string v = i.mudar && i.desligado.empty() ? "< " + i.valor + " >" : i.valor;
      Tela::Letra lv = li;
      lv.alinhar = 2;
      lv.largura_max = larg * 0.55f;
      wv = std::min(lv.largura_max, t.medir(v, li.tam)) + 8;
      t.escrever(L - m, y + (passo - 1 - t.altura_linha(li.tam)) / 2, v, c, lv);
    }
    li.largura_max = larg - wv;
    t.escrever(m, y + (passo - 1 - t.altura_linha(li.tam)) / 2, i.texto, c, li);
  }
  if (n > linhas) {
    le = {};
    le.tam = 9;
    le.alinhar = 2;
    t.escrever(L - m, ype - 7 - t.altura_linha(9), std::to_string(s + 1) + "/" + std::to_string(n), cor::Apagado, le);
  }
  t.retangulo(static_cast<int>(m), static_cast<int>(ype - 5), static_cast<int>(larg), 1, cor::Painel);
  le = {};
  le.tam = tam_pe;
  le.largura_max = larg;
  le.linhas_max = 8;
  le.encolher = 1;
  t.escrever(m, ype, r, cr, le);
  std::vector<visual::Dica> d;
  if (n && itens_[static_cast<size_t>(s)].limpar) d = {{"A", "trocar"}, {"Y", "sem botão"}, {"B", "voltar"}};
  else d = {{"A", "escolher"}, {"B", "voltar"}};
  float x = m;
  for (const auto& x_d : d) {
    x += visual::botao(t, x, y_dica, x_d.botao, alto_dica) + 4;
    Tela::Letra ld;
    ld.tam = 9.5f;
    ld.largura_max = L - m - x;
    ld.linhas_max = 1;
    t.escrever(x, y_dica + (alto_dica - t.altura_linha(9.5f)) / 2, x_d.texto, cor::Apagado, ld);
    x += t.medir(x_d.texto, 9.5f) + 12;
  }
}

}  // namespace rhemu::app
