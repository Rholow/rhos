# RH Pack v0.4.4 — decisões

Continuação de `decisoes-v0.4.3.md`. Numeração D44-1, D44-2...; cada prompt da v0.4.4 acrescenta a sua parte, na sua seção, nos
números que recebeu. O que é só do RH-Emu fica em `rhemu/docs/decisoes.md`. A versão do pack fica 0.4.3 até a publicação da
v0.4.4.

## Prompt R: login do RetroAchievements mais claro, e uma conta só no RH-Emu, no RH Setup e no RH Launcher (02/01/2027)

Números D44-1 a D44-19. As do RH-Emu são a D-645 a D-654 (`rhemu/docs/decisoes.md`).

- **D44-1 — RH Setup 0.4.1: o passo 5, "Conquistas".** Depois da nuvem, o assistente ganhou o passo "Conquistas: entre com a
  sua conta do RetroAchievements" (as abas agora são Tema, Horizon OC, App fixo, Nuvem, Conquistas e Fim; no console, "Passo N
  de 5"). Um item, "Entrar no RetroAchievements" (ou "Ver a conta no RH-Emu", com a conta ligada), com a pílula "Não ligada" ou
  "Conta ligada". A abre o `sdmc:/switch/rhemu/rhemu.nro` com `--conquistas --voltar rhsetup` (`envSetNextLoad`, como o passo
  da nuvem, D43-1; D-653); X pula ("depois: RH-Emu, − → Conquistas, ou RH Launcher → Ajustes"). Antes de sair, o `estado.ini`
  fica com `tela=5` e `concluido=0`. Sem o `rhemu.nro` no cartão, o passo diz isso e deixa pular. O RH Setup não tem login
  próprio: a conta é a do RH-Emu.
- **D44-2 — RH Launcher 0.3.5: Ajustes → "Conquistas do RH-Emu".** O terceiro item da aba Ajustes abre o RH-Emu com
  `--conquistas --voltar rhlauncher` (`util_conquistas_rhemu`, a mesma base do `util_nuvem_rhemu`, D43-5): sem conta, a página de
  entrar; com ela, "Conectado como X" e "Sair da conta". Sem o `rhemu.nro`, o aviso de sempre. Sem login próprio.
- **D44-3 — A volta: `--voltou-das-conquistas`.** O RH-Emu abre o RH Setup com esse argumento (D-653). O RH Setup volta ao passo
  5 e mostra "Conta ligada" ou "Não ligada" olhando **só** se `switch/rhemu/conquistas/conta.txt` existe (não lê o arquivo). Com a
  conta ligada, segue para o Fim; sem ela, fica no passo 5 (A tenta de novo, X pula). A volta da nuvem com a conta ligada agora
  vai para o passo 5, não para o Fim.
- **D44-4 — Os testes.** RH Setup (`testes/logica-pc.sh`): a seção 12 do `teste-logica.c` (o passo 5, o argv com
  `--conquistas --voltar rhsetup`, a volta com e sem `conta.txt`, o X que pula, sem o `rhemu.nro`), e as telas novas no
  `tela-pc.sh` (4a-conquistas, conquistas-ligada e 17-conquistas-sem-rhemu), olhadas uma a uma. RH Launcher
  (`testes/logica-pc.sh`): o argv com `--conquistas --voltar rhlauncher` (com espaço no caminho), sem o `rhemu.nro`, o item 2 de
  Ajustes e nenhum teclado nem senha no `main.c`; a tela `24-ajustes-conquistas` no `tela-pc.sh`.

As D44-5 a D44-19 (reservadas para o Prompt R) ficaram sem uso.
