# Plano — RH Updater (prompt 5)

Tela nova dentro do RH Launcher (aba **RH Updater**, a 4ª aba do L/R), no estilo do Kefir e do
AIO Switch Updater, mais o fluxo para atualizar o firmware da emuNAND sem refazer a emuNAND.
As decisões que mudam o pedido ficam em `decisoes-v0.1.md` (etapa 5, E5-x).

## O que já existia (etapa 2.6 do RH Boot)

- O RH Boot já copia o firmware da NAND original para o microSD (Avançado > Atualizar firmware
  da emuNAND) e já tem o modo automático por arquivo de pedido (E2.6-6). Esta etapa reaproveita
  tudo isso: o botão manual pedido no prompt **já existe**; muda só o caminho dos arquivos
  (`sdmc:/switch/rh-launcher/firmware/`, como o prompt pede, no lugar de
  `sdmc:/rhpack/firmware-emunand/` da D5) e entra a leitura da versão da NAND original a cada boot.

## Arquivos

### RH Launcher (`rhpack/apps/rhlauncher/`)
| Arquivo | O que faz |
|---|---|
| `source/regras.c/.h` | Lista "nunca" (a mesma do `build.py`: chaves, firmware, jogos, sigpatches...), caminhos protegidos do RH Boot e do launcher, comparação com curinga. |
| `source/updater_ini.c/.h` | Lê `updater.ini` (componentes) e lê/grava `versoes.ini` (versões instaladas). |
| `source/rede.c/.h` | libcurl: GET para a memória (API do GitHub) e download para arquivo com progresso e cancelamento. |
| `source/github.c/.h` | jansson: última release estável (`/releases/latest`), release por tag, lista de releases (notas do Atmosphère), escolha do arquivo pelo padrão. |
| `source/zipx.c/.h` | minizip: confere e extrai o zip na pasta `tmp/`. |
| `source/sistema.c/.h` | Bateria e carregador (psm), internet (nifm), espaço livre, firmware atual (setsys), emuNAND (spl/exosphère), reinício no RH Boot (`bpc:ams` SetRebootPayload + `spsmShutdown`). No PC: valores de teste por variáveis de ambiente. |
| `source/updater.c/.h` | Estado da aba, procura de versões, fila "Atualizar"/"Atualizar tudo", instalação (tmp/ → por cima), arquivos em uso (`.rhnovo` + `pendentes.ini`), suporte de firmware (notas do Atmosphère, `sysnand_fw.txt`, lista aprovada do RH). Roda numa thread. |
| `source/firmware.c/.h` | Parte B: `sysnand_fw.txt`, `firmware.ini`, pedido para o RH Boot, instalação na emuNAND pelo `ams:su` do Atmosphère (lógica do Daybreak, GPLv2). |
| `source/amssu.c/.h` | Cliente do serviço `ams:su` (adaptado do `troposphere/daybreak/source/ams_su.c`, GPLv2). |
| `source/tela.c/.h` | Desenho da aba, das janelas (pergunta, progresso, carregador, reinício, instalação do firmware) e do rodapé, com as mesmas cores; reserva em texto. (No plano era um `tela_updater.c` separado; ficou no `tela.c` para usar as mesmas funções de desenho.) |
| `source/main.c`, `apps.h` | 4ª aba, entrada do updater, tela de instalação do firmware ao abrir. |
| `Makefile` | `-lcurl -ljansson -lminizip -lz` (portlibs do devkitPro); `updater.ini` embutido como reserva. |
| `testes/updater-pc.sh`, `updater-pc.py`, `updater-driver.c`, `servidor-falso.py` | Testes no PC com uma "API do GitHub" falsa local (sem internet). `tela-pc.sh` ganhou as telas do updater. |

### RH Boot (`rhpack/apps/rhboot/`)
| Arquivo | Mudança |
|---|---|
| `nyx/nyx_gui/frontend/rhboot_fw.h` | Caminhos novos em `switch/rh-launcher/`; `RH_FW_PKG1_MAX`; `rh_fw_ler_nand()`. |
| `nyx/nyx_gui/frontend/rhboot_fw.c` | `rh_fw_ler_nand()`: package1, chaves só na RAM, versão da SYSTEM da NAND original, grava `sysnand_fw.txt`, apaga as chaves. A cópia também grava o `sysnand_fw.txt`. |
| `nyx/nyx_gui/frontend/gui_rhboot.c` | Ao abrir: lê a versão quando há o sinal `ler-sysnand.flag` (ou falta o `.txt`) e, se o "Usar padrão" estiver ligado, inicia a entrada padrão logo depois. Textos com o caminho novo. |
| `bootloader/main.c` | Ao iniciar a NAND original grava o sinal `ler-sysnand.flag`; no boot normal, com o sinal (ou sem o `.txt`) ou com o pedido de firmware, abre o menu em vez do autoboot. Caminho novo do pedido. |

### Pack
| Arquivo | Mudança |
|---|---|
| `sd-overlay/switch/rh-launcher/updater.ini` | Componentes e repositórios oficiais (mesma fonte embutida no `.nro`). |
| `build.py` | Gera `switch/rh-launcher/versoes.ini` (tags do lock); confere o `updater.ini` contra o `packages.json`; gera `build/release/` (arquivos para uma release do RH: `RH-Boot.zip`, `RH-Launcher.nro`, `rh-transfer.nro`, `hoc.kip`, `rh-aprovados.ini`); confere o `RH_FW_PKG1_MAX` contra a tabela do package1. |
| `licencas/Bibliotecas-apps-nro.txt` | Licenças da libcurl, jansson e minizip. |
| `docs/instalacao.md`, `docs/testes.md`, `sd-overlay/LEIA-ME.txt` | Como usar e testes no console. |

## Bibliotecas (portlibs do devkitPro)
- **libcurl** (`switch-curl`, licença curl/MIT): HTTPS pelo serviço SSL do próprio console.
- **jansson** (`switch-jansson`, MIT): JSON da API do GitHub.
- **minizip** (`switch-zlib`/minizip, licença zlib): zips das releases.

## Fluxo da Parte A (componentes)
1. "Procurar" (X, ou ao abrir a aba a 1ª vez): confere a internet; para cada componente,
   `GET /repos/<repo>/releases/latest` (sem pre-release e sem rascunho); Atmosphère e Horizon OC
   seguem a lista aprovada do RH (E5-4).
2. Linha de cada componente: nome, instalada → nova, botão **Atualizar**; no topo **Atualizar tudo**.
3. Antes de baixar: internet, espaço livre (tamanho × 3 + 64 MB) e bateria (abaixo de 30% sem
   carregador: janela "Conecte o carregador", que segue sozinha quando o carregador entra).
4. Baixa para `switch/rh-launcher/tmp/`, confere o zip e cada nome (lista "nunca", protegidos),
   extrai em `tmp/`, move por cima. Arquivo em uso → `<arquivo>.rhnovo` + `pendentes.ini`
   (terminado na próxima abertura do launcher). Apaga `tmp/` no fim.
5. Se algum componente pede reinício (Atmosphère, Horizon OC, sysmodules, RH Boot) ou ficou
   arquivo pendente: reinicia no RH Boot (payload com a marca RHBT, `bpc:ams`).

## Fluxo da Parte B (firmware)
1. RH Boot grava `switch/rh-launcher/sysnand_fw.txt` (E5-9).
2. Updater compara com o firmware da emuNAND; confere Atmosphère (notas) e RH Boot (package1).
3. Sem suporte → "Espere". Com suporte em versões novas → atualiza e reinicia.
4. Mostra "Agora você pode atualizar a NAND original pelo jeito normal da Nintendo
   (Configurações do sistema > Sistema > Atualização do sistema)."
5. NAND original mais nova → "Atualizar firmware": grava o pedido e reinicia; o RH Boot copia e
   volta para a emuNAND; o launcher abre a tela de instalação (carregador, espaço livre),
   instala pelo `ams:su` mantendo os dados, apaga `firmware/` e reinicia.
