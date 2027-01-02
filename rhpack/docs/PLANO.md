# RH Pack — onde parou

> **Comece pelo `ESTADO.md`** (resumo de tudo: versão publicada, o que existe, pendências, regras e próximo passo).
> Este PLANO guarda o histórico de cada prompt.

Decisões completas em `decisoes-v0.1.md`, `decisoes-v0.2.md`, `decisoes-v0.3.md` `decisoes-v0.4.md`, `decisoes-v0.4.1.md`, `decisoes-v0.4.2.md`, `decisoes-v0.4.3.md` e `decisoes-v0.4.4.md`; **roteiro único do teste no console em `teste-final.md`** (o detalhe de cada
parte do pack fica em `testes.md`; o do RH-Emu em `rhemu/docs/teste-final.md`); auditoria em `auditoria-v0.1.md`.

## Prompt F4 (02/01/2027): v0.4.4, textos e publicação — feito
Decisões em `decisoes-v0.4.4.md`, seção "Prompt F4" (D44-40 a D44-47; D44-48 a D44-59 sem uso). Do RH-Emu: D-665 a D-667 (D-668 a D-674 sem uso).
- [x] 0. P1 e R com o "[fim]" no `main`; nada para esperar nem desligar (D44-40).
- [x] 1. Pack 0.4.4 e RH-Emu 0.4.4; v0.4.4 acima da v0.4.3 no `logica-pc.sh` (D44-41, D-665).
- [x] 2. LEIA-ME com o novo na v0.4.4; os dois `teste-final.md` com o roteiro único da v0.4.4 (D44-42, D-666).
- [x] 3. A chave do cache do `rhemu.nro` sem `-g0` (`-g837e650b96ed`) e o cliente embutido no `.nro` da release (D44-44, D-667).
- [x] 4. [v0.4.4](https://github.com/Rholow/rhos/releases/tag/v0.4.4) publicada, tag no `18a5541`, conferência 24/24; por fora, 107 certas e 0 falhas (D44-43 a D44-45).
- [x] 5. Limpeza com `manter=v0.4.4`: só a v0.4.4 ficou (D44-46).
- [x] 6. ESTADO dos dois e o resumo; nada ficou de fora (D44-47).

**Próximo passo:** o Rholow baixa o `RH-Pack-v0.4.4-microSD.zip`, copia por cima na raiz do microSD e faz o roteiro da v0.4.4, no topo do
`teste-final.md` (o login das conquistas, o Budokai 3 pela placa por 30 s e o God of War: Ghost of Sparta), e manda os arquivos do passo 9 (o
`sdmc:/switch/rhemu/log.txt` de cada passo e, se existir, o `sdmc:/switch/rhemu/ps2-preso.txt`). Depois, a v0.5.

## Prompt R (02/01/2027): login do RetroAchievements mais claro e uma conta só — feito
Decisões em `decisoes-v0.4.4.md`, seção "Prompt R" (D44-1 a D44-5; D44-6 a D44-19 sem uso). Do RH-Emu: D-645 a D-654 (D-655 a D-664 sem uso).
- [x] 1. O teclado do Switch com título, subtexto, guia e máximo (D-645).
- [x] 2. A página "Entrar no RetroAchievements" (D-649).
- [x] 3. As mensagens em português, que ficam na tela; o usuário fora do log (D-646 a D-648, D-652).
- [x] 4. "Digitar pelo celular": servidor local com QR e código (D-650, D-651).
- [x] 5. `--conquistas` no RH-Emu (D-653); RH Setup 0.4.1, passo 5 (D44-1, D44-3); RH Launcher 0.3.5, Ajustes → Conquistas do RH-Emu (D44-2).
- [x] 6. Testes: ctest do RH-Emu, `logica-pc.sh` e `tela-pc.sh` dos dois apps (D-654, D44-4); no Actions, a bateria do RH-Emu verde no
  [53250307798](https://github.com/Rholow/rhos/actions/runs/53250307798) (`fab8dcc`) e o build no [53267104580](https://github.com/Rholow/rhos/actions/runs/53267104580) (`bafbc11`, 24/24), depois de corrigir o Windows (D-654) e o build (D44-5).
- [x] 7. LEIA-ME (partes 9, 10 e 12), os dois `teste-final.md` (7.0n, "novo na v0.4.4: login das conquistas"), ESTADO e PLANO.

**Próximo passo (feito no Prompt F4: a v0.4.4 saiu):** o Rholow faz a parte 7.0n do `teste-final.md` (sair da conta, o teclado, a senha errada de
propósito, o celular com o QR, RH Launcher → Ajustes → Conquistas do RH-Emu) e manda o `log.txt` pelo RH Transfer.

## Prompt F3 (01/01/2027): v0.4.3, textos e publicação — feito
Decisões em `decisoes-v0.4.3.md`, seção "Prompt F3" (D43-40 a D43-46; D43-47 a D43-59 sem uso). Do RH-Emu: D-615 a D-617 (D-618 a D-624 sem uso).
- [x] 0. T, U e L com o "[fim]" no `main`; nada para esperar nem desligar (D43-40).
- [x] 1. Pack 0.4.3 e RH-Emu 0.4.3; v0.4.3 acima da v0.4.2 no `logica-pc.sh` (D43-41, D-615); as mensagens do "mande pelo RH Transfer" (D43-42).
- [x] 2. LEIA-ME com o novo na v0.4.3; os dois `teste-final.md` com o roteiro único da v0.4.3 (D43-43, D-616).
- [x] 3. A chave do cache do `rhemu.nro` sem `-g0` (`-g837e650b96ed`) e o cliente embutido no `.nro` da release (D43-44, D-617).
- [x] 4. [v0.4.3](https://github.com/Rholow/rhos/releases/tag/v0.4.3) publicada, tag no `ed173a7`, conferência 24/24; por fora, 72 certas e 0 falhas (D43-44, D43-45).
- [x] 5. Limpeza com `manter=v0.4.3`: só a v0.4.3 ficou (D43-46).
- [x] 6. ESTADO dos dois e o resumo.

**Próximo passo:** o Rholow baixa o `RH-Pack-v0.4.3-microSD.zip`, copia por cima na raiz do microSD e faz o roteiro da v0.4.3, no topo do
`teste-final.md` (o RH Transfer, o PS2, o PSP, a lista nova e a nuvem), e manda os arquivos do passo 8. Depois, a v0.5.

## Prompt U (01/01/2027): a nuvem com um login só, o QR do RH-Emu, no RH Setup e no RH Launcher — feito
Decisões em `decisoes-v0.4.3.md`, seção "Prompt U" (D43-1 a D43-8; D43-9 a D43-19 sem uso). Do RH-Emu: D-605 a D-608 (D-609 a D-614 sem uso).
- [x] 1. RH-Emu com `--nuvem --voltar rhsetup|rhlauncher`: abre no QR e volta para quem chamou (D-605 a D-607).
- [x] 2. RH Setup 0.4.0: o passo 4 abre o RH-Emu; saíram a página, o servidor, a rede e os campos do cliente (D43-1 a D43-4).
- [x] 3. RH Launcher 0.3.4: Ajustes → Nuvem do RH-Emu abre o RH-Emu (D43-5).
- [x] 4. `build.py`, `conferir.py` e `build.yml` sem o que era da página antiga; `nuvem.html` recusado nos zips (D43-6).
- [x] 5. Testes do RH-Emu, do RH Setup e do RH Launcher (D43-7, D-608).
- [x] 6. LEIA-ME e os dois `teste-final.md` (parte 7.0k, "novo na v0.4.3") (D43-8).
- [x] 7. ESTADO e o resumo.

**Próximo passo:** na próxima release (v0.4.3), o Rholow faz a parte 7.0k do `teste-final.md`: entrar pelo RH Launcher → Ajustes → Nuvem
do RH-Emu, ver a conta ligada no RH-Emu, sair da conta no RH-Emu e ver o RH Setup mostrar "Não ligada".

## Prompt T (01/01/2027): RH Transfer mais rápido e sem as opções de BIOS e de nuvem — feito
Decisões em `decisoes-v0.4.3.md`, seção "Prompt T" (D43-20 a D43-26; D43-27 a D43-39 sem uso).
- [x] 1. Medição de rede e cartão no registro e `testes/velocidade-pc.sh` (antes: 13,7 MB/s) (D43-20).
- [x] 2. Thread de gravação com 3 blocos de 4 MiB (depois: 19,7 MB/s no mesmo teste) (D43-21).
- [x] 3. Buffers de TCP maiores, em escada, e Wi-Fi com prioridade (D43-22).
- [x] 4. Processador em FastLoad e console acordado durante a transferência (D43-23).
- [x] 5. MB/s ao vivo e tempo que falta na tela e na página (D43-24).
- [x] 6. Saem "BIOS do RH-Emu" e "Nuvem do RH-Emu" (D43-25).
- [x] 7. LEIA-ME, `teste-final.md` (novo na v0.4.3), `rhtransfer-notas.md`; RH Transfer 0.2.4 (D43-26).
- [x] 8. ESTADO e o resumo.

**Próximo passo:** na próxima release, o Rholow faz a parte 2 do `teste-final.md` ("novo na v0.4.3"): um jogo de 1 GB no Wi-Fi de 5 GHz,
os MB/s da tela e do "Concluído" e o `rh-transfer-log.txt`. Com a linha `envio: medição` dá para ver se o limite ficou no Wi-Fi ou no
cartão, e qual configuração de rede o Switch aceitou.

## Prompt F2 (01/01/2027): v0.4.2, textos e publicação — feito
Decisões em `decisoes-v0.4.2.md`, seção "Prompt F2" (D42-20 a D42-26; a D42-22 foi substituída pela D42-24; D42-27 a D42-39 sem uso). Do RH-Emu:
D-550 a D-553 (D-554 a D-559 sem uso).
- [x] 0. Os oito prompts têm o "[fim]" no `main` (5, 6, PS2, V, Correção PS2 e PSP, N, O e 4), e todos entram (D42-20).
- [x] 1. Versões: pack 0.4.2, RH-Emu 0.4.2, RH Launcher 0.3.3 e RH Transfer 0.2.3; RH Setup e RH Boot iguais. As três partes foram
  testadas no `logica-pc.sh` (D42-21, D-550).
- [x] 2. Tabela v0.4.1 → v0.4.2 por console, nos três modos, no `rhemu/docs/desempenho.md` (run 53125806525, D-552).
- [x] 3. LEIA-ME com o novo na v0.4.2, e os dois `teste-final.md` com o roteiro único da v0.4.2 (D42-23).
- [x] Secrets do Google: chegaram. A chave do cache é `-g837e650b96ed`, e o cliente está embutido no `rhemu.nro`; os textos dizem "só o QR", e a
  P-21 está com os dois passos feitos (D42-24, D-551).
- [x] 4. v0.4.2 publicada, como a `latest`, com a tag no `cb832db` e a conferência 24/24. Os zips foram conferidos por fora, com 0 falhas
  (D42-25, D-553).
- [x] 5. Limpeza com `manter=v0.4.2`: ficam só a release e a tag v0.4.2, com 0 artefatos (D42-26).
- [x] 6. ESTADO dos dois projetos e o resumo.

**Próximo passo:** o Rholow baixa o `RH-Pack-v0.4.2-microSD.zip` e faz o roteiro do topo do `teste-final.md` (Teste de velocidade, PS2,
PSP, lista com capas, som, outros consoles, Otimizações, dois jogadores, nuvem pelo QR). Depois manda o `rhemu-teste-velocidade.txt`, o
`rhemu-medidas.txt`, os `rhemu-log.txt` e os arquivos do Teste de som. Com eles, fechar as pendências do RH-Emu ou seguir de onde pararam.
Depois vem a v0.5 (3DS, jogos só de DSi e o resto do `pendencias.md`).

## Prompt F1 (30/12/2026): v0.4.1 só com as correções, textos e publicação — feito
Decisões em `decisoes-v0.4.1.md`, seção "Prompt F1" (D41-20 a D41-25; D41-26 a D41-39 sem uso); do RH-Emu, D-515 (D-516 a D-524 sem uso).
- [x] 0. Entram o Prompt S e o PS2 Correção (os dois com o "[fim]"); as melhorias ficam para a v0.5 (D41-20)
- [x] 1. Pack 0.4.1, RH-Emu 0.4.1, RH Transfer 0.2.2; três partes conferidas e testadas no `logica-pc.sh` (D41-21, D-515); DBI (PT-BR)
  trocado pelo autor na origem, lock novo (D41-22)
- [x] 2. LEIA-ME e os dois `teste-final.md` com o roteiro curto da v0.4.1 (D41-23)
- [x] 3. Publicada a v0.4.1 (latest, tag no b82cc3b), 22/22 e zips conferidos por fora (D41-24)
- [x] 4. Limpeza com `manter=v0.4.1`: só a release e a tag v0.4.1, 0 artefatos (D41-25)
- [x] 5. ESTADO dos dois projetos e o resumo

**Próximo passo:** o Rholow baixa o `RH-Pack-v0.4.1-microSD.zip` e faz o roteiro curto do topo do `teste-final.md`
(PS2 primeiro, depois o som), mandando os logs e os dois arquivos do Teste de som. Com eles, fechar a P-20 e a P-24 do RH-Emu ou
seguir de onde pararam. Depois vem a v0.5.

## Prompt S (30/12/2026): som sem ruído no RH-Emu — feito, no `main`, sem release
Decisões do RH-Emu, D-535 a D-542. No pack: RH Transfer e `conferir.py` com o `teste-som.txt` e o `teste-som.wav`, LEIA-ME partes 11 e 12, e a
parte 7.0b do `teste-final.md`. **Próximo passo:** publicar a v0.4.1 (outro prompt) e fazer a parte 7.0b no console.

## Prompt 7 (26/12/2026): RH Pack v0.4 (Parte 1), textos e publicação — feito
Decisões em `decisoes-v0.4.md`, seção "Prompt 7" (D4-40 a D4-45; D4-46 a D4-59 sem uso); do RH-Emu, D-330 a D-332.
- [x] 0. A v0.4 é a Parte 1 (Prompts 1, 2 e Correção); O, 4, 3, 5 e 6 para a v0.5 (D4-40)
- [x] 1. Pack 0.4, RH-Emu 0.4.0, RH Transfer 0.2.1; os outros apps sem mudança de código ficam (D4-41, D-330)
- [x] 2. Medição (run 51934143976): tabela v0.3 → v0.4 e a razão do Teste de velocidade em `rhemu/docs/desempenho.md`; Exato,
  Equilibrado e Rápido são do Prompt O; estimativas do PS2 e do Saturn trocadas (D-331)
- [x] 3. LEIA-ME com o "Novo na v0.4" e roteiro único na parte 7.0 do `teste-final.md` (D4-42, D4-43)
- [x] 4. v0.4 publicada no `3139ba5` ([run 51955216329](https://github.com/Rholow/rhos/actions/runs/51955216329), 22/22), zips
  conferidos baixando da release, 0 falhas (D4-44, D-332)
- [x] 5. Limpeza com `manter=v0.4`: só a v0.4 ficou (D4-45)
- [x] 6. ESTADO dos dois projetos e o resumo

**Próximo passo:** o Rholow baixa o `RH-Pack-v0.4-microSD.zip` da [release v0.4](https://github.com/Rholow/rhos/releases/tag/v0.4),
copia na raiz do microSD e faz o teste com `teste-final.md` (o RH-Emu começa pela parte 7.0); com o resultado, a v0.5 (Prompts O, 4,
3, 5 e 6, layout novo, capas, 3DS e DSi).

## Prompt Correção RH-Emu (26/12/2026): sem travas nos emuladores, PS2, PSP e correções gerais — feito

- RH-Emu: D-370 a D-395 (`rhemu/docs/decisoes.md`; a lista das travas na D-370). Pack: D4-75 (GPL 3.0 nos zips), D4-76 (`rhemu.ini`
  numa fonte só) D4-77 (formatos novos e o 3DS para a v0.5) e D4-78 (conferência do LEIA-ME).
- LEIA-ME parte 12 e `teste-final.md` parte 9c. Nada publicado: a versão segue 0.3.
- **Próximo passo:** o próximo prompt da v0.4; no console, as partes 9b e 9c do `teste-final.md`.

## v0.4, Prompt 1 (25/12/2026): RH-Emu sem perder nada ao fechar, e medidas do teste no console — feito

- RH-Emu (D-230 a D-241, em `rhemu/docs/decisoes.md`): HOME > Fechar salva pelo caminho normal; clock com marca, desfeito
  na abertura e no tratador de exceção; sem o foco e no sono o jogo para como na pausa; `fsync` e o `.tmp` conferido no
  Switch; no applet, console que não cabe na memória não abre (os 2D sim); tabela da raiz do RSP sem laço; testes sem
  `tests/externos` pulam com 77; `medidas.txt`, Teste de velocidade e espera da placa no "Mostrar FPS"; job do ASan e
  UBSan no `rhemu.yml` (não segura o build do pack) e o que ele achou (P-22 aberta).
- Pack (D4-1 a D4-3, `decisoes-v0.4.md`): RH Transfer pega os dois arquivos novos; LEIA-ME partes 11 e 12; `teste-final.md`
  parte 9b e parte 10.
- Nada publicado: a versão segue 0.3 (RH-Emu 0.3.0) até o Prompt 7.
- **Próximo passo:** o Prompt 2 da v0.4 (o que o dono mandar); no console, a parte 9b do `teste-final.md` junto do teste
  final, mandando o `rhemu-teste-velocidade.txt` e o `rhemu-medidas.txt` para o Claude comparar com a estimativa.

## Prompt U3 (25/12/2026): apps de mods, todos os temas de uma vez e a v0.3 republicada — feito
Decisões em `decisoes-v0.3.md`, seção "Prompt U3" (D3-80 a D3-86; D3-87 a D3-99 sem uso). Versão 0.3.
- [x] A. SimpleModDownloader 2.3.0 e SimpleModManager 2.1.4 (repositórios originais, SHA-256 no `terceiros.lock`,
  GPLv3), nomes "Baixar mods e traduções" e "Gerenciar mods", RH Updater e `switch/MeusApps` (D3-80 a D3-82)
- [x] B. NXThemes original já instala vários (`installtheme=a,b,...`, seleção múltipla): sem versão do pack (D3-83);
  RH Setup 0.3.0 com "Instalar todos os temas (TOTK Pattern)" e a contagem na volta; testes (D3-84, D3-85)
- [x] C. Conferência (item "Apps de mods e NXThemes Installer"), LEIA-ME, `teste-final.md`, v0.3 republicada no
  `f938e48` ([run 51834120046](https://github.com/Rholow/rhos/actions/runs/51834120046), 22/22), zips conferidos e
  limpeza (D3-86)

**Próximo passo:** o Rholow baixa o `RH-Pack-v0.3-microSD.zip` da release v0.3 e faz o teste no console com
`teste-final.md` (partes 3, 3b e 6 têm os passos novos do U3); com o resultado, a v0.4.

## Prompt U2 (25/12/2026): undervolt direto e pack sem os .nsp — feito
Decisões em `decisoes-v0.3.md`, seção "Prompt U2" (D3-60 a D3-66; D3-67 a D3-69 sem uso). Versão 0.3; quem
republica é o Prompt U3.
- [x] A. Undervolt: escolha direta com aviso, proteção de dois boots com o sinal do sysmodule `rh-uv-ok`, autoboot
  desligado até confirmar, Y "Voltar o undervolt para Padrão", testes no `menu-pc.sh` (D3-60 a D3-63)
- [x] B. Zips sem os forwarders e sem `rhpack/instalar/`; `forwarders.yml` e `PROD_KEYS` fora; conferência "Nenhum
  .nsp para instalar"; `CLAUDE.md` da raiz (D3-64, D3-65)
- [x] C. Textos (LEIA-ME partes 6 e 14, `horizon-oc.md`, `teste-final.md`), build e testes verdes, ESTADO (D3-66)

**Próximo passo:** (feito no Prompt U3) a v0.3 republicada; o Rholow pode apagar o segredo `PROD_KEYS`.

## Prompt 9B (25/12/2026): RH-Emu rápido e com som limpo, v0.3 republicada — feito
Decisões do RH-Emu em `rhemu/docs/decisoes.md` (D-175 a D-190; D-191 a D-194 sem uso); do pack em `decisoes-v0.3.md`,
seção "Prompt 9B" (D3-50 a D3-52; D3-53 a D3-59 sem uso). Números em `rhemu/docs/desempenho.md`.
- [x] 1-15. RH-Emu: medição, CPU a 1785 MHz, GB, SNES (PPU por linha e numa segunda thread), GBA, som, voltar no tempo,
  log, LTO, Pré-converter, PSP, 3D medidos, applet, FPS; todos os testes da nuvem verdes (run 51804149502)
- [x] 16. Textos: LEIA-ME parte 12 e os dois `teste-final.md` (D3-51)
- [x] 17. v0.3 republicada no `d888b4a` (run 51816575308, 21/21), zips conferidos, limpeza com `manter=v0.3` (D3-52)
- [x] 18. ESTADO dos dois projetos e o resumo

**Próximo passo:** o teste no console com `teste-final.md` (parte 1, itens "(corrigido na v0.3)", e o passo 7b2 de
velocidade e som) e a v0.4, com a escolha do Rholow entre os caminhos da D-189.

## Correção sysNAND (25/12/2026): nada muda na NAND original e a emuNAND sem a Nintendo — feito
Decisões em `decisoes-v0.3.md`, seção "Correção sysNAND" (D3-35 a D3-44; D3-45 a D3-49 sem uso). Versão 0.3; a
republicação é do Prompt 9B.
- [x] 1. Auditoria de cada caminho do RH Boot e do autoboot: nenhuma escrita na eMMC nem na `Nintendo/` da raiz;
  três brechas fechadas (D3-35)
- [x] 2. `[NAND original]` sempre em stock (lista branca), regravada só nessa seção; autoboot não inicia uma diferente;
  o limite do Mariko explicado (D3-36)
- [x] 3. Trava de escrita na eMMC no `sdmmc_storage_write` e no `emmc_part_write`, ligada no payload e no Nyx (D3-37)
- [x] 4. Pasta Nintendo separada: Nyx confere e regrava o `emummc.ini`; `secmon_exo.c` e `hos.c` nunca usam a raiz;
  conferência nova no Criar e no Usar; `payload.bin` 114.376 bytes (D3-38, D3-39)
- [x] 5. Copiar os jogos do microSD para a emuNAND: caixa no Criar e item no Avançado (D3-40)
- [x] 6. Hosts com o IP do guia e mais domínios; `[eupld] upload_enabled = u8!0x0`; conferência nos dois zips (D3-41)
- [x] 7. Textos: RH Boot, LEIA-ME (partes 4 e 8), `instalacao.md`, `teste-final.md` (D3-42)
- [x] 8. Testes: eMMC falsa, mutante sem a trava, hash da `Nintendo/` da raiz em todos os casos, 9 casos novos,
  `conferir_teste.py` (D3-43)
- [x] 9. Docs, `build.py` (`DECISOES_V03_RHBOOT` e o cabeçalho do `RH-BOOT-MUDANCAS-v0.3.txt`), `UPSTREAM.txt`
- [x] 10. Build de teste do `main` e testes verdes (run 51787728409, `631b443`, 21/21; D3-44); ESTADO e resumo

**Próximo passo:** o Prompt 9B republica a v0.3 com esta correção; depois, o teste no console com `teste-final.md`
(parte 1, itens "(corrigido na v0.3)"), e a v0.4.

## Prompt 8B (25/12/2026): cópia de todos os .nro em switch/MeusApps — feito
Decisões em `decisoes-v0.3.md`, seção "Prompt 8B" (D3-32 a D3-34). Versão 0.3.
- [x] 1. `switch/MeusApps/` nos dois zips: 17 cópias com o nome do app e o `LEIA-ME.txt`; lista única no `meusapps.h` (D3-32)
- [x] 2. RH Updater troca a cópia ao instalar (e ao trocar um `.rhnovo`); RH Launcher 0.3.2 confere ao abrir, numa
  thread depois da lista, e anota no `log.txt`; pasta ou cópia apagada volta; nada do dono é apagado (D3-32)
- [x] 3. A lista do RH Launcher pula `switch/MeusApps/`; testado no PC (`logica-pc.sh` 53/53, `updater-pc.sh` 128 ok) (D3-32)
- [x] 4. Conferência "switch/MeusApps (dois zips)"; `conferir_teste.py` com 5 casos (D3-32)
- [x] 5. Textos: LEIA-ME (partes 7 e 10) e `teste-final.md` (parte 4, três passos novos; parte 5) (D3-33)
- [x] 6. v0.3 republicada no `f316e46` (run 51711404603, 21/21), conferida baixando da release; limpeza (D3-34)
- [x] 7. ESTADO e resumo

**Próximo passo:** o teste no console com `teste-final.md` (parte 4: as cópias em `switch/MeusApps/`, a lista sem
apps em dobro e a troca à mão do `NXThemesInstaller.nro`); depois, a v0.4.

## Prompt 8 (25/12/2026): segurar R em qualquer jogo abre o RH Launcher — feito
Decisões em `decisoes-v0.3.md`, seção "Prompt 8" (D3-29 a D3-31). Versão 0.3.
- [x] 1. `override_config.ini`: `override_any_app=true` e `override_any_app_key=R`; o Álbum continua com `!R` (D3-29)
- [x] 2. RH Setup ("App fixo") mantém as duas linhas e não duplica nem apaga o Álbum; testado no PC (D3-29)
- [x] 3. RH Updater não troca o `override_config.ini` (`preservar=atmosphere/config/*`, caso novo no `updater-pc.py`);
  conferência exige as duas linhas nos dois zips (D3-29)
- [x] 4. Textos: LEIA-ME, RH Setup, RH Launcher e passo "(corrigido na v0.3)" no `teste-final.md`, parte 3 (D3-30)
- [x] 5. v0.3 republicada no `8ecf281` (run 51708880679, 20/20), conferida baixando da release; limpeza (D3-31)
- [x] 6. ESTADO e resumo

**Próximo passo:** o teste no console com `teste-final.md` (o passo novo da parte 3 confere o R); depois, a v0.4.

## Prompt 7 (25/12/2026): acertos finais da v0.3 — feito
Decisões em `decisoes-v0.3.md`, seção "Prompt 7" (D3-26 a D3-28). Nada que roda no console mudou; versão 0.3.
- [x] 1. `RH-Boot-src-v0.3.zip` com `RH-BOOT-MUDANCAS-v0.3.txt` (Correção emuNAND, D3-10 e D3-23, tirados do
  `decisoes-v0.3.md`), `LEIA-ME-FONTE.txt` e `UPSTREAM.txt` citando os três; a conferência exige os três; todo trecho
  mudado do hekate tem "RH Boot" (conferido contra o v6.5.6; nenhum mudou na v0.3) (D3-26)
- [x] 2. `instalacao.md` com `versao = v0.3`; exemplos e comentários com a v0.3 (D3-27)
- [x] 3. v0.3 republicada no `e4f3213` (run 51694540433, 20/20), conferida baixando da release; limpeza (D3-28)
- [x] 4. ESTADO e resumo

**Próximo passo:** o mesmo: o teste no console com `teste-final.md`; depois, a v0.4.

## Prompt 6 (24 e 25/12/2026): juntar tudo e publicar a v0.3 — feito
Decisões em `decisoes-v0.3.md`, seção "Prompt 6" (D3-19 a D3-25).
- [x] 1. Estado: build e RH-Emu do `529e952` verdes
- [x] 2. Consoles iguais no `consoles.json`, LEIA-ME (com os avisos e "Chegam na v0.4"), RH Transfer, biblioteca e
  roteiro: 15 prontos e o 3DS em breve (D3-22)
- [x] 3. Licença do FFmpeg nos dois zips (D3-20); Relatório com as conquistas na fila e o login do RetroAchievements,
  RH Launcher 0.3.1 (D3-19); fila e conta das conquistas nunca no zip (D3-21)
- [x] 4. Versão 0.3 em tudo (D3-23)
- [x] 5. Roteiro único da v0.3 (`teste-final.md`, D3-24)
- [x] 6–7. v0.3 publicada no `933633f`, conferida, e v0.2, `rhpack-teste`, artefatos e caches antigos apagados (D3-25)

**Próximo passo:** o Rholow faz o teste no console com `teste-final.md` e manda a lista, a tabela de FPS, os
relatórios e os logs. Depois, a v0.4 (lista no `ESTADO.md`).

## Prompt 2 (24/12/2026): terceiros em dia, RH Boot, RH Transfer, Relatório do teste e nuvem.ini — feito
Decisões em `decisoes-v0.3.md`, seção "Prompt 2" (D3-9 a D3-18). Nada publicado; a versão continua 0.2 (D3-2).
- [x] 1. Terceiros: os 19 já na última estável da página original; nenhuma troca; `terceiros.py conferir` ok (D3-9)
- [x] 2. RH Boot: hekate sem release depois da v6.5.6; tabelas do pkg1 iguais ao master (última 20260930);
  `menu-pc.sh` 27 casos ok; payload 111826 bytes (D3-10)
- [x] 3. RH Updater sem combinação nova; `updater-pc.sh` verde (D3-11)
- [x] 4–6. RH Transfer 0.2.0: Jogos do RH-Emu (pasta pelo `rhemu/consoles.json`), BIOS do RH-Emu, Nuvem do RH-Emu e
  "Pegar do console" (D3-12 a D3-14, D3-18); `servidor-pc.sh` 164 ok
- [x] 7. RH Launcher 0.3.0: aba Ajustes com o Relatório do teste (D3-15); `logica-pc.sh` 52 ok
- [x] 8. `nuvem.ini` nunca se perde: RH Updater, zips, `meus-arquivos`, build.yml e conferência (D3-16);
  `updater-pc.sh` 123 ok, `conferir_teste.py` com 10 casos novos
- [x] 9. RH Setup 0.2.0 com a tela Nuvem do RH-Emu (QR, código, colar pelo celular, confirmação no console; D3-17);
  `nuvem-pc.sh` 54 ok, `logica-pc.sh` 49, `tela-pc.sh` 18 imagens
- [x] 10. Guia do cliente do Google (`teste-final.md`, 7v3): atalho do RhOS antigo e as duas formas do passo 7
- [x] 11–12. Testes nos workflows; LEIA-ME (partes 9 a 12) e `teste-final.md` (parte 6v3, logs pelo RH Transfer,
  Relatório do teste no último passo; D3-18)
- [x] 13. Build verde com a conferência inteira (20/20, logs sem chave, os 5 forwarders do cache) e pré-release
  `rhpack-teste` no `73badeb` pelo [run 51562710048](https://github.com/Rholow/rhos/actions/runs/51562710048). O run
  anterior (51562013154, do `783c304`) caiu só no teste do RH Transfer: o `.chd` passou a abrir no PS1, PS2 e PSP
  (D-120 do Prompt 4) e o caso "extensão que nenhum console abre" usava `.chd`; agora usa `.xyz`

**Próximo passo:** Prompt 3 a 5 seguem na pasta `rhemu`; o Prompt 6 junta e publica a v0.3 (sobe o `packages.json`
para 0.3 e o título do `teste-final.md`). No console: `teste-final.md`, partes 6v3 e 7v3.

## Prompt 1 (23 e 24/12/2026): base leve, documentos em dia e Actions mais rápido — feito
Decisões em `decisoes-v0.3.md`, seção "Prompt 1" (D3-1 a D3-8). Nada publicado; a versão continua 0.2 (D3-2).
- [x] 1. v0.2 publicada com os dois zips, sem v0.1; build e RH-Emu do `main` verdes (D3-1)
- [x] 2. `CLAUDE.md` da raiz (apagar sem perguntar, menos os branches antigos e o Drive; ler os ESTADO; não pedir
  confirmação; pull, commit e push por item) e `rhemu/CLAUDE.md` sem a v0.1
- [x] 3. `rhpack/docs/ESTADO.md` e `rhemu/docs/ESTADO.md`; os PLANO apontam para eles (D3-3)
- [x] 4. Visão do RH-Emu, P-3, P-4 e P-14 fechadas, próximo passo da v0.3, frases da v0.1 como atual corrigidas
- [x] 5. `decisoes-v0.3.md` criado (D3-2: versão 0.2 até o Prompt 6)
- [x] 6. Falha do run 51425894882: o GitHub não entregou o artefato meio segundo depois do envio. Nome único por
  execução, downloads com nova tentativa, limpeza sem apagar artefato de menos de 2 horas; dois builds seguidos no mesmo
  commit verdes (D3-4)
- [x] 7. Os 5 forwarders no cache do Actions, refeitos só quando mudam; com o cache, o `forwarders.yml` não roda e o
  segredo não é usado; a conferência liga cada `.nsp` ao Title ID pelo log do run que os gerou (D3-5)
- [x] 8. Um build por commit, pelo `decidir.py`; sem concurrency por job (D3-6)
- [x] 9. Publicar sem o prefixo `rhpack-parte-`, imprime os caches que ficam e limpa artefatos que sobraram (D3-7)
- [x] 10. Medida antes e agora (D3-8)
- [x] 11. Testes (`decidir_teste.py` 36 casos, `artefatos_teste.py`, `conferir_teste.py` com o cache) e
  `tudo-no-github.md`. Builds verdes com a conferência inteira (19/19) e os logs sem chave: 51469341630 (gera e guarda os
  forwarders) e 51477604157 (forwarders do cache). Pré-release `rhpack-teste` no `51b826e` pelo
  [run 51489982091](https://github.com/Rholow/rhos/actions/runs/51489982091) (chamado pelo RH-Emu verde do `abb8179`):
  19/19, logs sem chave, forwarders do cache sem usar o `PROD_KEYS`, `RH-Pack-v0.2.zip` e `-microSD.zip` com 283
  entradas cada. Antes dele, os RH-Emu vermelhos do Prompt 3 (`1bb418d`, `48c47a8`, `6220a84`) seguraram a pré-release
- [x] 12. ESTADO das duas pastas e resumo

**Próximo passo:** Prompt 2 (terceiros, RH Boot, RH Transfer e relatório), em paralelo ao Prompt 3 (S7), que segue na
pasta `rhemu`.

## Correção emuNAND (23/12/2026): "Criar emuNAND" terminava em "Não deu certo" — feito, entra na v0.3
Decisões em `decisoes-v0.3.md`, seção "Correção emuNAND" (CE-1 a CE-7). Nada publicado e a versão não mudou (D3-2).
- [x] 1. Pasta prevista como o Nyx: `f_mkdir("emuMMC")` antes e `FR_NO_PATH` = "não existe"; o resultado vale pela pasta
  do `emummc.ini`, com as conferências do CE-2; numa falha, o `emummc.ini` volta ao de antes e só sai o que esta cópia
  deixou incompleto (CE-1, CE-2)
- [x] 2. "Usar a emuNAND que já está no microSD (emuMMC/SDxx)" (só grava o `emummc.ini`) e "Apagar cópias incompletas"
  na janela "Criar emuNAND" (CE-3)
- [x] 3. Log `sdmc:/rhpack/logs/rhboot-emunand.txt` (o anterior em `rhboot-emunand-anterior.txt`) e tela de falha com
  "Parou na etapa: ..." e "Log: ..." (CE-4, CE-5)
- [x] 4. Simulador com `FR_NO_PATH`/`FR_NO_FILE` e o `dump_emummc_file()` real numa eMMC falsa esparsa; casos novos
  `sd_novo`, `sd01`, `usar`, `antiga_ligada`, `apagar`, `falha_escrita` e `falha_leitura` (CE-6, CE-7). `menu-pc.sh`:
  27 casos, 0 falhas; com o `gui_rhboot.c` da v0.2 o `sd_novo` falha como no console. Build
  [run 51468861359](https://github.com/Rholow/rhos/actions/runs/51468861359) verde no `805eb1d` (testes, RH Boot,
  forwarders, conferência 19/19); a pré-release sai no build do commit seguinte do `main`
- [x] 5. Documentos: `apps/rhboot/CLAUDE.md`, `teste-final.md` (dois itens "(novo na v0.3)" na parte 1), este PLANO e o
  `ESTADO.md` (E-1)

**Próximo passo:** no teste final da v0.3, o Rholow confere a parte 1 do `teste-final.md` (criar num microSD sem
`emuMMC`, ou "Usar a emuNAND que já está no microSD" com a emuNAND que a v0.2 deixou) e manda o
`rhpack/logs/rhboot-emunand.txt`. Os outros prompts da v0.3 seguem a lista de "Próximo passo: a v0.3".

## Prompt Unificação v0.2 (23/12/2026): juntar tudo e publicar a v0.2
Decisões em `decisoes-v0.2.md` (D2-7 a D2-10). A S7 fica para a v0.3.
- [x] 1. Estado verde no `b83dae2`: RH-Emu (PC, ARM64, Windows) e build com a pré-release (D2-7)
- [x] 2. Consoles: 11 prontos (com o PS2) e 5 "(em breve)" (Saturn, Dreamcast, N64, DS, 3DS); LEIA-ME diz que o PS2 não
  precisa de BIOS (D2-8)
- [x] 3. Versão 0.2 (pack, `version.json`, RH-Emu 0.2.0, fonte do RH Boot com `RH-BOOT-MUDANCAS-v0.2.txt`) (D2-9).
  RH-Emu do `17eb174` verde ([run 51446910558](https://github.com/Rholow/rhos/actions/runs/51446910558))
- [x] 4. `teste-final.md` da v0.2, com "(novo na v0.2)" e a tabela de FPS (D2-10)
- [x] 5. [v0.2](https://github.com/Rholow/rhos/releases/tag/v0.2) publicada pelo build com `versao=v0.2`
  ([run 51453802539](https://github.com/Rholow/rhos/actions/runs/51453802539)), tag no `6643a4c`, conferência **19/19**
  (logs sem chave). `RH-Pack-v0.2.zip` e `RH-Pack-v0.2-microSD.zip` com 95.760.874 bytes cada (iguais), os dois com os 5
  forwarders em `rhpack/instalar/`, os 5 temas em `themes/`, o `payload.bin` e o `nyx.bin` com o Desligar deste build e o
  `rhemu.nro` 0.2.0 do RH-Emu verde (SHA-256 `822b4afd…`, o mesmo da release). Na release, só os dois zips e os sete
  arquivos do RH Updater; `releases/latest` é a v0.2. A `rhpack-teste` foi apagada pelo Publicar
- [x] 6. Limpeza pelo workflow novo `limpeza.yml` com `manter=v0.2` (D2-11;
  [run 51454853158](https://github.com/Rholow/rhos/actions/runs/51454853158)): release e tag **v0.1** apagadas; só a v0.2
  e a tag `v0.2` ficam. Artefatos: nenhum. Caches: ficaram só as partes do código atual e os terceiros do `terceiros.lock`;
  saíram também os `rhemu-testado-*` e o `dkp-portlibs`, então o próximo RH-Emu refaz os testes e baixa as portlibs uma
  vez. O `limpeza.yml` agora guarda o mais novo de cada um desses
- [x] 7. Resumo enviado

**Próximo passo (na época):** o Rholow faz o teste único no console com a v0.2 (`teste-final.md`) e manda a lista, os logs e a tabela
de FPS. Depois, a **v0.3** (lista em "Próximo passo: a v0.3", abaixo) com a **S7** do RH-Emu (`rhemu/docs/PLANO.md`, "Versões"). Versões antigas: depois de cada
release nova, rodar o `limpeza.yml` com a versão nova.

## Prompt C (23/12/2026): temas e Desligar no RH Boot, para a v0.2
Decisões em `decisoes-v0.2.md` (D2-1 a D2-5). Nada publicado: a v0.1 fica como está; a v0.2 sai no Prompt Unificação v0.2.
- [x] 1. Os 5 temas "TOTK Pattern by Nui" do Themezer (11B10 Home, 11B0F All Apps, 11B11 Lockscreen, 11B12 Player
  Select, 11B13 Settings) baixados de `api.themezer.net` no build, fixados por SHA-256 na lista `temas` do
  `terceiros.lock`, em `themes/totk-*.nxtheme` nos dois zips; nenhum aplicado (D2-1, D2-2)
- [x] 2. **Desligar** no menu principal do RH Boot, a última opção (D2-3); casos `desligar` e `desligar_botoes` no
  `menu-pc.sh` (20 casos, 0 falhas); compilado na nuvem com o devkitARM (payload 111.832 bytes, dentro do limite)
- [x] 3. Conferência com os temas e o RH Boot novo (D2-5); `teste-final.md` (parte 1: Desligar; parte 3b: aplicar os
  5 temas no NXThemes) e este PLANO
- [x] 4. Build de teste: [run 51406011756](https://github.com/Rholow/rhos/actions/runs/51406011756) verde no `7014b29`,
  conferência **19/19** (logs sem chave). Pré-release `rhpack-teste` no `7014b29`: `RH-Pack-v0.1.zip` e
  `RH-Pack-v0.1-microSD.zip` com 95.469.667 bytes cada (iguais), 282 entradas, os 5 temas em `themes/`, os 5 forwarders
  em `rhpack/instalar/` e o `payload.bin` novo (111.808 bytes, RHBT; o `nyx.bin` com o Desligar). Os zips ainda se
  chamam v0.1 (D2-6). A release v0.1 (tag no `c76ffac`) não mudou
- [x] 5. Resumo enviado

**Próximo passo:** Prompt 11 (RH-Emu S6, PS2), que roda em paralelo na pasta `rhemu`; depois o Prompt Unificação v0.2,
que sobe a versão para 0.2 e publica.

## Prompt Forwarders + Rejunção (23/12/2026): v0.1 completa com os forwarders
- [x] 1. `forwarders.yml` sem o aviso de repositório público e sem `retention-days: 1`; pode ser chamado pelo `build.yml`
  (C11-4, C11-5). [Run 51393457485](https://github.com/Rholow/rhos/actions/runs/51393457485) verde no `e0f12ae` com a
  `prod.keys` real: `RH-Emu.nsp` 0552484C45000000, `RH-Launcher.nsp` 0552484C41000000, `GeForce-NOW.nsp` 0552484C47000000,
  `Xbox-Cloud-Gaming.nsp` 0552484C58000000, `Moonlight.nsp` 0552484C4D000000 (os mesmos de antes)
- [x] 2. `build.yml` chama o `forwarders.yml` e põe os cinco em `rhpack/instalar/` nos dois zips (C11-7). A conferência
  espera os forwarders, liga cada um ao Title ID conferido pelo hactool (C11-6) e procura chave nos logs do Actions
  (C11-8). Pré-release do `0185368` com 18/18
- [x] 3. RH Updater e RH Setup: nada a corrigir (C11-10). `updater-pc.sh` 115 certos, incluindo o repositório privado
- [x] 4. `teste-final.md` (parte 0 com a pasta e o Title ID de cada forwarder; parte 9 com os ícones), este PLANO,
  `tudo-no-github.md`, LEIA-ME parte 14 e um aviso nos guias antigos dos forwarders
- [x] 5. [v0.1](https://github.com/Rholow/rhos/releases/tag/v0.1) refeita no lugar (C10-4) pelo
  [run 51395679468](https://github.com/Rholow/rhos/actions/runs/51395679468), tag no `c76ffac`, conferência 18/18 (logs
  sem chave). `RH-Pack-v0.1.zip` e `RH-Pack-v0.1-microSD.zip` com 92.707.518 bytes cada (iguais: `meus-arquivos` só tem o
  `.gitkeep`), os dois com os cinco em `rhpack/instalar/`; na release, só esses dois zips e os sete arquivos do RH Updater
  (C11-11), nenhum `.nsp` solto. Pré-release `rhpack-teste`, o artefato `forwarders-v0.1` e o cache do build apagados

## Prompt N (31/12/2026): a nuvem do RH-Emu só com o QR Code — feito, sem release

Os secrets do cliente do Google vão só ao build do `rhemu.nro`, embaralhados lá dentro; o `nuvem.ini` virou opcional nos textos; parte 7.0g do
`teste-final.md` (D42-55 a D42-58). **Próximo passo:** o dono grava os dois secrets e publica o app do Google (P-21 de `rhemu/docs/pendencias.md`);
depois, publicar a v0.4.2 e o dono fazer a parte 7.0g.

## Prompt V (31/12/2026): o visual novo do RH-Emu no pack — feito, sem release

`switch/rhemu/capas/` vai só com o LEIA-ME; nenhuma capa entra em zip; a licença da Inter (OFL) vai nos dois zips e no CREDITOS.txt; o RH Updater e o
RH Transfer não apagam `capas/` (D42-1 a D42-3). **Próximo passo:** publicar a v0.4.2 (com os Prompts 5, 6, PS2 e V) e o dono fazer a parte 7.0f do
`teste-final.md`.

## Prompt Forwarders (23/12/2026): os .nsp com o repositório público — feito
- [x] 1. `forwarders.yml` roda com o repositório público (só avisa; decisão do dono, C11-1). Artefato `forwarders-v0.1`
  (1 dia, C11-2)
- [x] 2. Chave: `set +x`, `trap` nos intermediários, `shred` em toda a pasta temporária (C11-3); artefato só com os `.nsp`
- [x] 3. [Run 51391451387](https://github.com/Rholow/rhos/actions/runs/51391451387) verde no `ebcf87e`, com a `prod.keys`
  real: `forwarders-v0.1` (822.035 bytes, expira 24/12/2026 17:14 UTC) com `RH-Emu.nsp` 0552484C45000000,
  `RH-Launcher.nsp` 0552484C41000000, `GeForce-NOW.nsp` 0552484C47000000, `Xbox-Cloud-Gaming.nsp` 0552484C58000000,
  `Moonlight.nsp` 0552484C4D000000 (os mesmos do run 50300030032). Nada da chave no log
- [x] 4. RH Updater com o repositório privado: funciona pelo código (C9-1/C9-2): 404 vira "Atualize pelo zip da release"
  nas partes do RH, Atmosphère e Horizon OC ficam na combinação instalada; nada mudado
- (Valia até o Prompt Forwarders + Rejunção: agora os forwarders vêm no zip e o artefato é apagado pelo build.)

## Prompt B (23/12/2026): unificação e v0.1 até o PSP — feito
- [x] 1. Estado conferido: S5 e Prompt A terminados; o RH-Emu do `7139bb8` (run 51358327515: PC, ARM64 e Windows) e o
  build do `9fcddb6` verdes. Nada a corrigir
- [x] 2. `rhemu/consoles.json` gerado pelo build do RH-Emu; o pack lê só ele; `consoles-reserva.json` apagado (C10-1)
- [x] 3. RH-Emu na v0.1 com os dez consoles prontos: o `rhemu.nro` do RH-Emu verde do `6320182` (run 51362939941, com o
  teste `consoles`) já está na pré-release do `a6b699f`, com as dez pastas e o LEIA-ME certos
- [x] 4. Unificação: os dois PLANO, o roteiro único `teste-final.md`, o LEIA-ME
- [x] 5. Release v0.1 refeita no lugar pelo Actions (C10-4): [v0.1](https://github.com/Rholow/rhos/releases/tag/v0.1),
  tag no `9dc3f43`, run 51369046489 (conferência 16/16). `RH-Pack-v0.1.zip` e `RH-Pack-v0.1-microSD.zip` com 91.883.638
  bytes cada (iguais: `meus-arquivos` só tem o `.gitkeep`). Pré-release `rhpack-teste` e o artifact antigo apagados
- [x] 6. Forwarders **não rodados**: o repositório está público. O workflow **forwarders** só deve rodar com o repositório
  privado (o artefato tem `.nsp` feitos com a `prod.keys` do Rholow)

## O que a v0.1 tinha (histórico; a versão atual é a v0.2, resumo no `ESTADO.md`)
- **RH-Emu:** a lista vem só de `rhemu/consoles.json` (C10-1). Prontos: NES, Super Nintendo, Game Boy, Game Boy Color,
  Game Boy Advance, Master System, Game Gear, Mega Drive, PlayStation e PSP. "(em breve)": PlayStation 2, Saturn,
  Dreamcast, Nintendo 64, Nintendo DS e Nintendo 3DS.
- **Forwarders:** os cinco `.nsp` (RH-Emu, RH Launcher, GeForce NOW, Xbox Cloud Gaming, Moonlight) em `rhpack/instalar/`
  nos dois zips (C11-4).
- **Tudo no GitHub** (`tudo-no-github.md`), arquivos de terceiros fixados em `rhpack/terceiros.lock`, `meus-arquivos`
  versionada. Nada foi testado num console ainda.

## v0.2 (publicada em 23/12/2026)
- Os 5 temas em `themes/`, o **Desligar** do RH Boot e o RH-Emu 0.2.0 com o **PS2** (S6). 11 consoles prontos; "(em
  breve)": Saturn, Dreamcast, Nintendo 64, Nintendo DS e Nintendo 3DS.

## v0.3 (próxima)
- RH-Emu **S7** (saves na nuvem e o que sobrou do app); os chips de vídeo e som de Dreamcast, Saturn, Nintendo 64,
  Nintendo DS e Nintendo 3DS quando o dono pedir (`rhemu/docs/PLANO.md`, "Versões").

## Próximo passo: a v0.3
Cada prompt anota as decisões em `decisoes-v0.3.md` (D3-1...) ou, no que é só do RH-Emu, em `rhemu/docs/decisoes.md`
(D-108...). A versão fica 0.2 no `packages.json` até o Prompt 6 (D3-2).
1. **Correção emuNAND** (RH Boot) — feita (CE-1 a CE-7)
2. **Prompt 1:** base leve (ESTADO.md, documentos em dia) e Actions mais rápido
3. **Prompt 2:** terceiros, RH Boot, RH Transfer e relatório — feito (D3-9 a D3-18)
4. **Prompt 3:** S7 inteira do RH-Emu
5. **Prompt 4:** PS2 e PSP
6. **Prompt 5:** N64, DS, Dreamcast, Saturn e 3DS
7. **Prompt 6:** juntar e publicar a v0.3

Fora dos prompts: o Rholow faz o teste único no console (`teste-final.md`); só ele resolve o que está em
`auditoria-v0.1.md`, "Só o Rholow resolve".

## Prompt anterior: Prompt A (23/12/2026), auditoria e correções da v0.1 — feito
Itens feitos (cada um tem o seu commit "Prompt A, item N"):
- [x] 1. Auditoria completa (`auditoria-v0.1.md`)
- [x] 2. RH Updater sem enxergar as releases do RH Pack
- [x] 3. Forwarders e cota de artifacts
- [x] 4. Economia de minutos do Actions
- [x] 5. Arquivos de terceiros fixados numa lista só
- [x] 6. Consoles do RH-Emu lidos de um arquivo só
- [x] 7. LEIA-ME e documentação
- [x] 8. O resto da auditoria

Fechado em 23/12/2026: conferência 16/16, todos os testes certos e o
[build do `7139bb8`](https://github.com/Rholow/rhos/actions/runs/51358327569) verde, com a pré-release atualizada.

## Prompt anterior (18/12/2026): forwarders "todos" com os cinco .nsp (D-80)
- O segredo `PROD_KEYS` já existe: o run 50298456308 publicou `forwarders-todos` com os cinco, mas com
  nomes de espaço e colchetes. Agora cada um tem nome fixo (`RH-Emu.nsp`, `RH-Launcher.nsp`,
  `GeForce-NOW.nsp`, `Xbox-Cloud-Gaming.nsp`, `Moonlight.nsp`) e o workflow baixa o artefato publicado e
  falha se não tiver exatamente os esperados. Run 50300030032 verde; artefato conferido com os cinco
  (vale até 19/12 12:59).

## Prompt anterior (18/12/2026): forwarders pelo GitHub Actions
- Feito: workflow `.github/workflows/forwarders.yml` (só manual; todos, rhemu, rhlauncher, geforcenow,
  xboxcloud, moonlight). Monta os `.nsp` com `tools/nsp_pack.py` (o hacBrewPack original não existe mais)
  e confere com o hactool; artefato de 1 dia, nunca release nem zip. Rodou com chave de teste: os cinco
  montados e conferidos (run 50294908597). Moonlight: padrão `Moonlight-Switch*.nro` (a v1.5.0 publica
  `Moonlight-Switch.nro`). `instalacao.md`, `testes.md` (seção 15) e o LEIA-ME do forwarder atualizados.
- Não feito: segredo `PROD_KEYS` (o proxy da sessão recusa a API de segredos e o conector do Drive só
  entrega a chave dentro da conversa). Detalhes e como criar: `rhemu/docs/pendencias.md` P-4.
