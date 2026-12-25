// RH-Emu — overclock opcional (D-106, D-117): pede os clocks do jogo ao serviço que o dono tem, o Horizon OC ("hoc:clk",
// o do RH Pack) ou o sys-clk ("sys:clk"). Só pede; quem muda os clocks é ele. A conversa fica atrás de ServicoClk, para
// os testes usarem serviços falsos; no Switch ela é src/switch/sysclk.cpp.
#pragma once
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>

namespace rhemu {

// Um pedido por vez, com o que os dois serviços usam: dados pequenos na mensagem ou um buffer de saída.
struct ServicoClk {
    virtual ~ServicoClk() = default;
    virtual bool existe(const char* nome) = 0;
    virtual bool abrir(const char* nome) = 0;
    virtual void fechar() = 0;
    // Resposta dentro da própria mensagem ("sai" recebe exatamente "ts" bytes).
    virtual bool pedir(uint32_t comando, const void* entra, size_t te, void* sai, size_t ts) = 0;
    // Resposta num buffer do cliente, que pode ser maior que o do serviço.
    virtual bool pedir_buffer(uint32_t comando, void* sai, size_t ts) = 0;
};

class Clocks {
public:
    explicit Clocks(ServicoClk& s) : s_(s) {}
    ~Clocks() { fechar(); }
    // Pede os clocks em MHz ("cpu", "gpu", "mem"); vazio = devolve. O texto vai para o log.
    std::string pedir(const std::map<std::string, uint32_t>& mhz);
    void fechar();
    // Prompt 9B (D-178): o Horizon OC ou o sys-clk está aberto (respondeu ao último pedido).
    bool ativo() const { return tipo_ != Tipo::nenhum; }
    // v0.4, Prompt 1 (D-231): o arquivo que diz o que o RH-Emu deixou forçado (gravado ao forçar, apagado ao devolver).
    void marcar_em(std::string caminho) { marca_ = std::move(caminho); }
    // Na abertura: a marca ficou de uma vez que fechou sem devolver (HOME na v0.3, app travado): devolve o que ela diz,
    // se o serviço ainda mostra esse valor. Texto para o log ("" = nada a fazer).
    std::string desfazer_anterior();
    // No tratador de exceção (pela thread de socorro): devolve só o que é nosso, com o serviço já aberto, e apaga a marca.
    void devolver_ja();

private:
    enum class Tipo { nenhum, horizon_oc, sys_clk };
    bool abrir(std::string& porque);
    bool forcar(uint32_t modulo, uint32_t hz);
    bool ler_forcadas(uint32_t (&forcada)[3], bool& sem_limites, std::string& porque);
    void gravar_marca();
    std::string marca_;
    ServicoClk& s_;
    Tipo tipo_ = Tipo::nenhum;
    bool nosso_[3] = {};
    uint32_t ultimo_[3] = {};   // o último valor nosso: o serviço demora um pouco para tirar da lista o que foi devolvido
};

}  // namespace rhemu
