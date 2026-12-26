# rhemu

Siga as regras do CLAUDE.md da raiz. Responda sempre em português do Brasil.

## Regras do dono (17/12/2026)

- **O dono não roda nada no PC.** Compilar, testar e publicar é só no GitHub: na sessão da nuvem e no
  GitHub Actions. Nenhum passo a passo pode pedir PC, nxlink, devkitPro ou linha de comando ao dono.
- **Nenhum teste no Switch entre fases.** Existe um teste só, o do sistema todo junto, feito uma vez
  depois da release do RH Pack: `docs/teste-final.md`. Nenhuma fase para esperando teste no console;
  cada fase segue com os testes da nuvem (PC e ARM64 pelo qemu) e **acrescenta a seção dela** no
  `teste-final.md` (seção 6, "O que conferir, por fase"), em vez de pedir teste.

## Regra do dono (26/12/2026): sem travas

- **Nenhum núcleo recusa abrir um jogo por escolha nossa.** Onde falta algo, o RH-Emu tenta abrir mesmo assim, avisa o que
  pode sair errado (`avisar_dono`, em `rhemu/util.hpp`) e grava o motivo no `log.txt` (`anotar`). Só um arquivo que não é jogo
  daquele console dá erro. A lista das travas que existiam e o que foi feito de cada uma está na D-370.
