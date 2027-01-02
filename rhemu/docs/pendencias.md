# Pendências

## P-1. Código-fonte do rhos-emu (Rust) não acessível nesta sessão — aberta

- No Drive, a pasta `RhOS` tem os **documentos** do rhos-emu (lidos; ver `inventario.md`), mas o
  **código** (`emu/`, `ui/`, `lib/` do repositório `~/rhos`) só aparece dentro de
  `RhOS/RHOS - WORK/ubuntu-backup.tar.gz` (68,6 GB). A ferramenta do Drive desta sessão devolve o
  arquivo inteiro em base64; não dá para ler só uma parte de um `.tar.gz` desse tamanho.
- Os branches de consulta do `Rholow/rhos` (`cloud/*`, `importa/rhos-2.5.0`, `pc/*`) **não têm** o
  rhos-emu.
- **Releases (conferido em 17/12/2026):**
  - O `Rholow/rhos` no GitHub não tem nenhum release nem tag.
  - No Drive, a pasta `release/RhOS_3.0-v27alfa-20261211-4f4f032` tem só `Instalar RhOS.exe`,
    `LEIA-ME.txt` e `dados/`. A pasta `dados/` traz `hekate/`, `fat/`, `VERSAO` e `raiz.ext4`.
  - O `raiz.ext4` é a imagem do sistema já compilado (11 GB, ext4), com os binários e não com o
    código Rust. A ferramenta do Drive desta sessão não consegue baixá-lo.
  - Busca no Drive inteiro por `.rs`, `Cargo.toml`, `Cargo.lock`, `rhos-ui`, `rhos-nuvem` e `armsx2`:
    nenhum código do rhos-emu.
  - As pastas `sgo-os/src` (sistema antigo em C) e `src_ext` (fontes do box64) não são do RH-Emu.
  - Não será feito (seria no PC): montar o `raiz.ext4` só para leitura (`mount -o ro,loop raiz.ext4 /mnt`) e rodar
    `strings` no binário do rhos-emu e no `.so` do ARMSX2. Isso confirma o commit 46f1575 e o JIT
    (P-6), mas não substitui o código-fonte.
- **Fase 1 (rhemu-core, 17/12/2026):** conferido de novo, só leitura; nada novo do `rhos-emu` no Drive desde
  16/12. Por isso os recursos foram **reescritos** pelas descrições (D-28, `origem.md`). Quando o código
  aparecer, cada parte do `rhemu-core` deve ser conferida com o arquivo Rust que `origem.md` aponta.
- **Nada foi inventado:** os recursos foram levantados só pelos documentos.
- **Fechado sem passo no PC** (nada roda no PC do dono): os recursos já foram reescritos (D-28). Só se um dia
  o código aparecer no GitHub, conferir. O comando seria extrair do backup só as pastas `emu/`,
  `ui/src/painel.rs`, `lib/nuvem`, `lib/http`, `lib/alsa` e `componentes/emu/` e copiar para
  `rhemu/consulta/rhos-emu/` (só consulta, não compila com o RH-Emu). Exemplo:
  `tar -xzf ubuntu-backup.tar.gz --wildcards '*/rhos/emu/*' '*/rhos/componentes/emu/*'`.

## P-2. devkitPro na nuvem — resolvida (17/12/2026; na S1 já estava instalado, com o switch-mesa)

- `tools/preparar-nuvem.sh` (raiz) instalou o devkitPro pelas imagens Docker oficiais. O alvo `switch` do
  CMake gera `build-switch/rhemu-headless.nro`. Ele foi compilado, mas **não rodou** num Switch nesta sessão.

## P-3. Integração com o RH Pack — fechada (23/12/2026)

- **Fechada em 23/12/2026:** o `rhemu.nro` entrou no pack nos Prompts A e B (lista do `rhemu/consoles.json`, pastas
  `bios/` e `cache/`, RH Updater) e saiu nas releases v0.1 e v0.2.

- O pedido é trabalhar **só em `rhemu/`**. A entrada do `rhemu.nro` no `rhpack/packages.json`, no
  `updater.ini` do RH Updater e as pastas vazias `switch/rhemu/bios` e `switch/rhemu/cache` no zip
  ficam descritas em `rhemu/pack/rhpack-entrada.md` para serem aplicadas na S7, quando houver um
  `rhemu.nro` de verdade.

## P-4. Forwarders `.nsp` — fechada (23/12/2026) (D-59, D-60, D-79)

- **Fechada em 23/12/2026:** o segredo `PROD_KEYS` existe e os cinco forwarders saem no build, em `rhpack/instalar/`
  nos dois zips (C11-4 do `rhpack/docs/decisoes-v0.1.md`). O texto abaixo é o histórico.

- **Pronto (18/12):** o workflow `forwarders` (Actions, só manual) gera e confere os cinco: RH-Emu,
  RH Launcher, GeForce NOW, Xbox Cloud Gaming e Moonlight. Rodou com chave de teste (run 50294908597):
  os cinco montados e conferidos, e descartados.
- **O que faltou nesta sessão (Etapa 1 do prompt "forwarders pelo GitHub Actions"):** gravar o segredo
  `PROD_KEYS`. A sessão **não leu** a `prod.keys` nem gravou o segredo, por dois motivos:
  1. **Gravar segredo:** o proxy da sessão recusa a API de segredos do GitHub Actions
     (`gh secret list` → HTTP 403 "Access to this GitHub Actions path is not permitted through this
     proxy"). `gh secret set` usa a mesma API.
  2. **Ler a chave sem expor:** o conector do Google Drive só entrega um arquivo **dentro da conversa**
     (base64 no resultado da ferramenta), e passar isso para o `gh secret set` exigiria colar o conteúdo
     num comando, que fica no histórico do chat. O prompt proíbe mostrar ou colar a chave em qualquer
     lugar. Por isso a `RhOS/prod.keys` não foi baixada (nada foi lido, criado ou mudado no Drive).
- **Para destravar (o dono, uma vez só, pelo navegador do celular):** github.com/Rholow/rhos →
  **Settings** → **Secrets and variables** → **Actions** → **New repository secret** → Name
  `PROD_KEYS` → Secret: o **texto inteiro** da `prod.keys` (ou ela em base64; o workflow aceita os dois)
  → **Add secret**. Depois: **Actions** → **forwarders** → **Run workflow** → "todos". Passo a passo
  completo na seção 10 do `teste-final.md`.
- **Continua:** o `.nsp` só instala e abre num console que já tenha sigpatches, que não fazem parte do
  pack (D-60). Sem eles, fica o app fixo.

## P-5. FPS "antes" do PS2 no RhOS — aberta (depende do dono)

- Passo a passo em `medir-fps.md`. Falta o dono jogar o God of War II e mais dois jogos de PS2 no RhOS
  atual e mandar a tabela (ou a coleta). Os números entram no `PLANO.md` como referência.
- Não achei nos documentos do Drive o que dispara a coleta (`rhos-coleta`). O passo a passo explica
  como contornar sem mudar nada no RhOS.

## P-6. Conferências do diagnóstico que dependem do código — abertas

- Se o commit `46f1575` do ARMSX2 (o do RhOS) já tinha os JITs de EE, IOP, VU0 e VU1 que o README atual
  anuncia, e o que é o "VU1 vu-aot comp" visto no console.
- O formato e o tamanho do cartão de memória do PS2 que o ARMSX2 grava em `saves/ps2/`.
- A causa do "conflito" na primeira subida da nuvem (12/12).
- Os três dependem do código (P-1) ou do cartão do console; nenhum bloqueia as fases seguintes.

## P-7. Windows: rodar os testes e compilar com o Visual Studio — sem dono por enquanto (D-58)

- **Regra nova (17/12):** o dono não roda nada no PC. O Windows passa a ser conferido só por compilação na
  nuvem e no GitHub Actions; rodar no Windows fica para quando houver um executor Windows no Actions.

- Nesta sessão o RH-Emu foi **compilado** para Windows com MinGW (GCC 13 cruzado, sem avisos), mas não rodou:
  o Wine do container quebra até num `cmd /c echo` (D-33). O Visual Studio 2022 não foi testado.
- O que conferir num executor Windows do Actions, quando houver:
  - o `ctest` passa no Windows;
  - o tempo por thread do Windows (`QueryThreadCycleTime` + `GetThreadDescription`) mostra EE, MTVU e GS
    com o LRPS2 do patch;
  - o hash final do núcleo `teste` é `6d1e52e838002f5e`, igual ao do Linux x86-64 e do ARM64 (teste
    `headless-teste`).
- Qualquer erro de compilação ou de execução entra aqui, com a mensagem.

## P-8. God of War com o medidor no PC — sem dono por enquanto (D-58)

- **Regra nova (17/12):** o dono não roda nada no PC, e a BIOS e a ISO nunca vão para a nuvem. A medida do
  PS2 fica para o teste final no Switch, quando o PS2 entrar (S6); o `teste-fase1.md` fica só como consulta.

- `teste-fase1.md` fica só como consulta; o dono não roda isso no PC.
- Os números do PC **não** se comparam 1:1 com o FPS do RhOS (P-5): outra CPU e o GS em software (D-30, D-31).
  Servem de linha de base do medidor e de hash de referência para as fases seguintes.

## P-9. `rhemu.nro` no Switch de verdade: 60 FPS no portátil e na TV — junto no teste final (D-58)

- **Regra nova (17/12):** nenhum teste no Switch entre fases. O que esta pendência pedia virou a seção
  "S1" de `teste-final.md`, feito uma vez só, depois da release v0.1 do RH Pack. O texto abaixo é o
  histórico.

- Nesta sessão o `rhemu.nro` foi **compilado** (devkitA64 + libnx 4.12 + switch-mesa 20.1), sem avisos.
  Não há Switch na nuvem: vídeo, som, controles, modo Álbum e FPS de verdade **não foram vistos rodando**.
- A lógica do app (lista, jogo, pausa, estado, `.srm`, aviso do applet, log, limite de tempo) passou no
  teste `app`, com uma plataforma falsa no PC. O núcleo de SNES passou no teste `snes` e no
  `headless-snes`, com o mesmo hash no x86-64 e no ARM64 (qemu).
- (Trocado pelo `teste-final.md`.) O `teste-s1.md` pedia os dois `RESUMO` (portátil e TV). Se algo der errado, manda também o
  `log.txt`.
- Risco conhecido: a velocidade do LakeSnes no Cortex-A57 (D-35).

## P-10. Retirar o tradutor antigo da Fase 1 — decidida (D-56), remoção marcada para a P2

- A lista do que sai, o que fica e o motivo está na D-56 de `decisoes.md`. Não espera mais aprovação.
- **Quando:** no começo da P2, no mesmo commit que traz o gerador x86-64 da IR nova (`src/core/jit`).
  Até lá, `src/tradutor` e `src/cpu` ficam intocados e os testes `ir` e `6502` continuam rodando.

## P-11. Teste da S2 no Switch — junto no teste final (D-58)

- Nenhum teste no Switch entre fases (regra nova de 17/12). O NES por 10 minutos com o modo de comparação
  virou a seção "S2" de `teste-final.md`. No Switch, o item **"Teste de 10 minutos"** do menu de pausa
  dispensa o nxlink e o PC (D-57).
- **Não há Switch na nuvem:** a `jitCreate` de verdade e a velocidade só serão vistas no teste final. O
  gerador ARM64 roda em todos os testes da nuvem pelo qemu (`jit`, `nes`, `app`).

## P-12. RH Transfer sem destino para o RH-Emu nem para baixar o log — para o RH Pack

- O RH Transfer da v0.1 (`rhpack/apps/rhtransfer`) só **recebe** arquivos, e só em três destinos:
  `/rhpack/instalar/`, `/switch/` e `/themes/`. Por isso o `teste-final.md` usa o microSD para pôr os jogos
  em `switch/rhemu/jogos/<console>/` e para pegar o `log.txt`.
- Ideia para o RH Pack (fora da pasta `rhemu/`, então não mexi): um destino "Jogos do RH-Emu" que escolhe
  `jogos/nes` ou `jogos/snes` pela extensão, e uma página "Pegar do console" com o `log.txt`, o
  `log-anterior.txt` e os `comparacao-*.txt`. Se entrar, o `teste-final.md` troca o microSD por ele.

## P-13. Cache (S3) no Switch de verdade — junto no teste final (D-58)

O cache, a thread no núcleo 2 com prioridade 0x3B e a instalação antes da primeira tela só rodaram na
nuvem (x86 e ARM64 pelo qemu). No Switch falta ver: a thread aceita o núcleo 2 e a prioridade (o log diz
`RECUSADO`/`RECUSADA` se não), o arquivo é gravado ao voltar à lista e lido na 2ª abertura (`sessão 2`), e
quanto tempo a leitura leva (`lidos do disco em X ms`). Está na seção 6, "Cache (S3)", do `teste-final.md`.

## P-14. Primeira execução do workflow do Actions — fechada (23/12/2026)

- **Fechada em 23/12/2026:** o workflow RH-Emu roda verde no Actions desde a S3 (PC, ARM64 pelo qemu, Windows e
  Switch), até o run 51446910558 da v0.2. O texto abaixo é o histórico.

O `.github/workflows/rhemu.yml` foi criado na S3 e roda o `tools/testar-ci.sh` (PC, ARM64 pelo qemu e
Windows) e a build do Switch na imagem oficial `devkitpro/devkita64`. A medida dos quadros acima de 33 ms
(exigida no ARM64) foi calibrada nesta sessão: 57 → 0, com o pior quadro da 2ª rodada em 21–24 ms. Se o
computador do GitHub for bem mais lento, a 2ª rodada pode ter alguns quadros acima de 33 ms; o teste
continua passando enquanto ela tiver **menos** que a 1ª. Se falhar no Actions, a ROM de estresse pode
espalhar mais o código novo (menos blocos novos por quadro, `kPorTrecho` em `tests/teste_cache.cpp`).

## P-15. Pré-converter e Otimizar (S3b) no Switch de verdade — junto no teste final (D-58)

A biblioteca, a thread de fundo no núcleo 2 e a leitura do dock e do carregador (`psmGetChargerType`) só
rodaram na nuvem (a energia por uma plataforma falsa). No Switch falta ver: o dock e o carregador liberam
e a bateria pausa, a thread aceita o núcleo e a prioridade, e o Pré-converter termina com o jogo de NES
do dono. Está na seção 6, "Pré-converter e Otimizar (S3b)", do `teste-final.md`.

## P-16. Formatos de disco `.cdi` e `.pbp` — **fechada** (D-381, 26/12)

O `.pbp` do PS1 (também com vários discos), o `.cdi`, o `.cso` da versão 2, o ZSO, o `.cue` com faixas em WAVE e o jogo dentro de
um `.zip` ou `.7z` abrem. Fica sem abrir: pacote com senha.

## P-17. Jogos comerciais de PSP com o `EBOOT.BIN` criptografado — **fechada** (D-375, 26/12)

O `EBOOT.BIN` e os módulos `~PSP` abrem na memória. O `<nome da ISO>.EBOOT.BIN` ao lado da ISO continua valendo e tem
preferência. Provado com um programa nosso; um jogo comercial só no teste final.

## P-18. PSP: o que falta no núcleo (D-90, D-99) — aberta

- v0.4.4 (02/01): no God of War Ghost of Sparta o dono vê o aviso 'O jogo está rodando, mas nenhuma imagem chegou à tela ainda' (o mesmo do PS2 antes do P1); falta o log.txt dessa partida.
- Quando um jogo de PSP pede para sair, o título da parada ainda é o de "diferença entre tradutor e interpretador": falta o
  `tipo_parada` do PSP (D-683).
- **Som comprimido e vídeo:** feitos na v0.3 (D-121): MP3, ATRAC3, ATRAC3+ e os vídeos PMF. Conferidos com os programas livres
  do pspautotests, nenhum jogo. O som AAC, os vídeos MP4 (`sceMp4`) e o `sceVideocodec` vieram em 26/12 (D-390). Falta medir a
  velocidade do vídeo no Switch.
- `sceSasCore` básico (12 programas `audio/sascore`): códigos de erro e curvas de envelope diferentes do PSP em casos de canto.
- Mipmaps interpolados, eco do SAS, fontes do sistema, rede, tela de escolha de saves.
- A velocidade do ubershader no Switch não foi medida. Se for baixa, o primeiro lugar para olhar é o alvo de desenho que vira
  textura no mesmo quadro: hoje a placa para e a imagem volta para a memória do processador.

## P-19. Chips de vídeo e som de Dreamcast, Nintendo 64, Saturn, DS e 3DS (D-96) — aberta (o 3DS e o DSi na v0.5)

Os tradutores dos processadores estão prontos e conferidos no CI. Nos quatro consoles da v0.3 os chips também estão feitos; falta o
3DS e o que está listado em cada um.

**Nintendo 64: feito** (24/12, D-123 e D-124): vídeo na placa, som, controle, saves, estado salvo, pré-converter e conquistas. Fica
aberto:
- **Velocidade no Switch nunca medida.** Desde 31/12 o RSP é traduzido (D-416) e o RDP pinta noutra thread (D-423). Se um jogo
  ainda ficar lento, a lista do que falta, em ordem de ganho, está na D-425.
- Nenhum jogo comercial testado (jogo não entra na nuvem).
- Rumble Pak e Transfer Pak; filtros de borda da saída de vídeo; 64DD; os três
  bancos de SRAM do Dezaemon 3D; `LoadTLUT` com textura que não é de 16 bits e as instruções reservadas do RSP (nenhum jogo usa).

**Nintendo DS: feito** (24/12, D-125 a D-128): as duas telas, 3D na placa, som, caneta, saves, estado salvo, pré-converter e
conquistas. Fica aberto:
- **Velocidade no Switch nunca medida**, e nenhum jogo comercial testado.
- Wi-Fi, microfone e cartucho de GBA no slot 2. O começo cifrado sem a `bios7.bin` do dono (D-382).
- Proteções de memória do ARM9 (data abort) e o tempo exato da fila de comandos do 3D: num exemplo do devkitPro (BoxTest) a conta de
  tempo mostrada na tela é outra.
- 3D: bordas suavizadas com um nível de cor de diferença em alguns pixels (D-126).

**Dreamcast: feito** (24/12, D-129 a D-132): vídeo na placa, som, controle, VMU, disco com música, estado salvo, pré-converter e
conquistas. Fica aberto:
- **Velocidade no Switch nunca medida**, e nenhum jogo comercial testado.
- Vibração, teclado, pistola, tela da VMU e modem. Os jogos de **Windows CE** abrem (a MMU existe, D-383), mas nenhum foi testado.
- A fonte da BIOS livre não tem kana nem kanji: jogo japonês que escreve com a fonte do console mostra quadrados, a não ser que o
  `dc_boot.bin` do dono esteja em `bios/`.
- Vídeo: três detalhes em que a escolha foi nossa e só um console de verdade confirma (nível do mipmap, textura sem filtro na divisa
  exata e cor extra com névoa; D-130).

**Saturn: feito** (24/12, D-133 a D-138): VDP1 e VDP2 na placa, som com o 68000 e o DSP, controle comum e 3D, saves, disco com música,
estado salvo, pré-converter e conquistas. Fica aberto:
- **Velocidade no Switch nunca medida**, e nenhum jogo comercial testado. O vídeo já está noutra
  thread (D-402), mas os três processadores seguem numa só: é o primeiro lugar para olhar se um jogo ficar lento (pôr o som, com o
  68000, noutra thread; aumentar a fatia dos dois SH-2).
- ~~A CPU não paga a espera das memórias lentas~~: feito em 26/12 (D-392).
- A BIOS do dono é usada, mas nunca foi testada aqui.
- ~~Segundo controle~~ (Prompt 4, D-500); pistola, mouse, placa de MPEG e cartucho de saves.
- Tempo do VDP1 é uma conta aproximada: um jogo que dependa de o desenho não caber no quadro pode mostrar diferença.

**Nintendo 3DS e Nintendo DSi: ficam para a v0.5** (Prompt Correção, 26/12). São consoles novos inteiros. O 3DS continua "(em
breve)"; o jogo que é só de DSi diz isso na tela (os que rodam também no DS comum abrem). O DSi pede a segunda memória, o ARM9 mais
rápido, o cartão interno e o AES; o 3DS, dois ARM11, a placa PICA200 e o sistema. Um jogo de 3DS criptografado precisa das chaves do
dono, que nunca entram aqui.

## P-20. O que falta no PlayStation 2 (S6) — aberta

- **Jogos de verdade:** nenhum rodou, porque jogo não entra na nuvem (P-17). Os testes são os programas livres do ps2autotests e um
  disco nosso.
- **IPU:** feita na v0.3 (D-118) e conferida só com vídeos nossos. Se um jogo parar na abertura, ou o vídeo sair em blocos, é o
  primeiro lugar para olhar; o tempo por macrobloco é uma estimativa.
- **Budokai 3 (D-371 a D-373, D-435 a D-439):** a queda do app foi fechada na v0.4. No teste dela (26/12) o jogo abre e fica com a tela
  toda preta. O log não chegou; na revisão do Prompt PS2 Correção, a causa **mais provável** é a partida do jogo: pontos da conversa com
  o IOP em que ele giraria para sempre antes de ligar a tela, todos corrigidos e testados com um programa nosso. **Não está provado com o
  jogo.** O `log.txt` da v0.4.1 chegou em 31/12 (Prompt Correção PS2 e PSP): a placa leu 0x17b0000 (**causa provada**, uma espera errada do
  compilador de sombreadores, corrigida na D-561) e o jogo para antes de carregar módulos, com a tela desligada (**causa provável**: o
  `scePrintf` da Sony girando à espera do console de depuração, corrigido na D-566 e reproduzido num programa nosso). **Não era essa** (Prompt P1, D-625): com o log seguinte, a causa é a troca da
  chamada do sistema 0x83, que o nosso kernel recusava, e a procura da tabela de chamadas, que não existia. Reproduzida com o mesmo retrato
  num programa nosso e corrigida (D-626); **o que o jogo faz depois disso só ele diz**. **O log da v0.4.4 chegou em 02/01** (Prompt P2): o jogo passa da busca
  e para no quadro 1. Causa nova, reproduzida com programas nossos e corrigida (D-675 a D-682): o nosso kernel respondia no lugar da função
  que o jogo pôs na chamada 0x5B; a função do jogo voltava para o lugar errado e pulava o resto do código; e um tratador que demorava
  fechava o jogo, com o título errado de "diferença". **Só o jogo diz:** quem chama as chamadas 1 e 0, qual tratador não voltava e o que
  ele espera. O próximo log responde (D-684). Fecha com o `log.txt`, o `comparacao-<jogo>.txt` e, se existir, o
  `comparacao-ps2-preso.txt` da v0.4.5 (`teste-final.md`, "Novo na v0.4.5: PS2 passando do quadro 1"). **O fechamento do
  RH-Emu não tem causa provada:** os caminhos suspeitos foram fechados (D-562), o log é gravado na hora e o relatório do Atmosphère entra nele
  (D-560). Fecha com os logs da v0.4.2 (`teste-final.md`, "Novo na v0.4.2: PS2 e PSP abrindo e com imagem").
- **PSP, God of War: Ghost of Sparta (D-563 a D-569):** tela preta na v0.4.1, com a CPU rodando. A causa provável é uma espera que nunca acabava
  (a fila do GE ou a leitura de arquivo com callback); as duas foram corrigidas contra a saída de um PSP de verdade. Não está provado com o
  jogo. O log agora mostra, a cada segundo, o framebuffer, as listas do GE e as funções mais chamadas e, com 5 s de preto, o que cada thread espera.
- ~~Vibração~~ (Prompt 4, D-504); segundo cartão e USB.
- **Diferenças conhecidas do ps2autotests:** 6 programas, com o motivo de cada um em `tests/ps2_conhecidos.txt` (os dois que
  podiam estragar um jogo, o da tri-Ace entre eles, foram feitos na D-391; a EFU bate bit a bit desde a D-447). Cinco são o expoente 255
  preso da FPU, no modo rápido (D-101), e um são quatro desvios seguidos.
- **VUs:** marcas de estouro (O/U) e bits D/T (D-102).
- **Velocidade no Switch:** só o Budokai 3 na v0.4: 17,6 FPS, 56,4 ms de núcleo. O Prompt PS2 (D-441 a D-448, no main para a v0.4.2) mexeu no que
  pesava, com imagem e som iguais nos testes: o núcleo 0 fica em 6 a 8 ms nas nossas cenas. **Falta medir com o jogo**, pela placa e
  pelo processador (`teste-final.md`, "Novo na v0.4.2: PlayStation 2 mais rápido"). Se continuar lento pela placa, olhar no log a espera da
  placa: o tempo dela é o único que nunca foi medido. Pelo processador, uma cena cheia de transparência ainda passa de 33 ms.

## P-21. Nuvem e conquistas com conta de verdade (S7) — aberta

O Google Drive (D-115) e o RetroAchievements (D-116) só foram usados com servidores de mentira.

**Dois passos do dono, uma vez só, pelo navegador (Prompt N, D-580 a D-585) — os dois FEITOS em 01/01/2027** (Prompt F2, D-551 e D42-24
do pack): os secrets chegaram ao Actions (a chave do cache do `rhemu.nro` passou de `-g0` para `-g837e…` no
[run 53132778848](https://github.com/Rholow/rhos/actions/runs/53132778848)) e o app do Google está "Em produção", segundo o dono. O
`rhemu.nro` da v0.4.2 é o primeiro com o cliente embutido. O texto abaixo fica como registro (e para trocar os secrets um dia).

1. **[feito] Gravar os dois secrets do GitHub** (esta sessão não pôde: o proxy recusa os secrets do Actions; D-585). Os valores estão no
   `nuvem.ini` da raiz da pasta **RhOS** do seu Google Drive (abra pelo app do Drive, ou baixe e abra num editor de texto). No
   navegador: **GitHub → Rholow/rhos → Settings → Secrets and variables → Actions → New repository secret**, duas vezes:
   - **Name** `RHEMU_GOOGLE_ID`; **Secret**: o texto depois de `identificador=` (termina em `.apps.googleusercontent.com`);
     **Add secret**.
   - **Name** `RHEMU_GOOGLE_SEGREDO`; **Secret**: o texto depois de `segredo=` (começa com `GOCSPX-`); **Add secret**.
   Copie só o valor, sem espaço nem o `identificador=`/`segredo=`. Os valores nunca vão para o repositório nem para um log (o
   GitHub mostra `***`). O próximo build do `rhemu.nro` (qualquer push no `rhemu/` ou o Run workflow do RH-Emu) já sai com o
   cliente dentro: a chave do cache muda sozinha quando os secrets mudam.
2. **[feito] Publicar o app do Google** (senão o login cai a cada 7 dias e a conta pode ser recusada): no navegador do celular, em
   **Versão para computador**, `console.cloud.google.com` → projeto **RhOS** → **APIs e serviços → Tela de consentimento OAuth**
   (ou **Google Auth Platform → Público-alvo**) → **Publicar app**: o status passa de **Em teste** para **Em produção**. Não
   precisa mandar para verificação: o escopo `drive.file` não pede.

Falta, no teste final (`teste-final.md`, "S7 parte 2" e "Novo na v0.4.2: a nuvem só com o QR"):

- entrar só pelo QR, sem `nuvem.ini` (`rhpack/docs/teste-final.md`, 7.0g), e conferir os nomes dos botões em português;
- entrar nas duas contas, no console, e ver um save subir e uma conquista valer;
- **hardcore:** só depois de o site aprovar o RH-Emu (6 meses público e pedido à equipe).

## P-22. Resultados que mudavam só no build instrumentado (ASan e UBSan) — fechada (26/12, D-389)

Era um defeito do GCC 13 com o UBSan em `(cond ? a : b)[indice]`, não memória lida antes de escrita. Os quatro lugares do
código foram reescritos e os dois testes voltaram ao job do ASan.

## P-23. Chips do SNES (D-393) — aberta

- **DSP-3** (SD Gundam GX), **ST-0011** e **ST-0018** (dois jogos de shogi): só com o firmware do chip, que não entra aqui. O jogo abre
  com aviso.
- A espera do SA-1 quando as duas CPUs pedem a mesma memória não é contada; os conversores de gráficos dele seguem o ares e não têm
  programa livre que os confira.
- ~~SuperFX e SA-1 são interpretados~~: os dois estão no tradutor universal desde 31/12 (D-419, D-421). Com o chip trabalhando sem
  parar, a conta dá 8,7 ms (SA-1) e 10,8 ms (SuperFX) por quadro a 1785 MHz, contra 12,9 e 16,1 antes. **Falta medir num Switch**
  (o Teste de velocidade agora tem os dois) e testar um jogo comercial de cada.
- ~~Duas linhas do topo nos PlotPixel 256x192~~: não era erro; a imagem do autor é de uma versão mais velha do programa (D-422).
- Se um jogo ainda ficar lento: o que sobra é quase todo do LakeSnes (uns 6 ms de vídeo, som e DMA), igual ao de um jogo sem chip.

## P-24. Som sem ruído (Prompt S, D-535 a D-542) — aberta: falta ouvir num Switch

- A causa foi achada e corrigida na nuvem, com uma imitação do serviço de som escrita a partir da libnx. Fecha com o `log.txt`, o
  `teste-som.txt` e o `teste-som.wav` do console (`teste-final.md`, "Novo na v0.4.1"). O log do dono de antes não chegou a esta sessão.
- **Se o `.wav` estiver limpo e o ruído continuar**, o defeito está depois do RH-Emu (serviço de som, saída). **Se houver faltas com o jogo a
  60 FPS**, a thread do som não está acordando a tempo: olhar o núcleo e a prioridade dela no log.
- **PS1:** 2 dB a mais de volume que o mednafen, e **Game Boy** uns 3 dB a mais que o gambatte. É volume, não ruído; ficou como está.
- O custo do reamostrador novo no Switch não foi medido (43 µs por quadro no PC).

## P-25. Thread de vídeo dos consoles 3D (Prompt 5, D-400 a D-407) — aberta: falta medir num Switch

- As estimativas são o melhor caso (a maior das duas partes, sem as esperas de uma pela outra). O número real é o "núcleo N ms" do Mostrar
  FPS, com `video_thread` 1 e 0 (`teste-final.md`, "Novo na v0.4.2"). O `Status` do log diz quantas vezes e por quanto tempo a CPU esperou.
- **DS com captura** (os jogos que mostram 3D nas duas telas): o motor A das linhas capturadas fica na thread da CPU, porque ele grava na VRAM
  do jogo. Se um deles ficar lento, dá para capturar na outra thread com a tranca de páginas da D-403.
- **Dreamcast com Windows CE:** a imagem é gravada no aviso de fim de desenho, sem tranca, então ali a CPU espera mais.
- **Saturn pelo processador: 45,7 ms, quase tudo vídeo** (`desempenho.md`). O próximo ganho é repartir as linhas do VDP2 com o núcleo da CPU, que fica
  parado esperando, e com o 2, quando não há tradução. Só vale se a placa não servir para algum jogo.
- **Um trabalho por vez na placa.** Dois em voo só valem a pena se a espera da placa aparecer no Mostrar FPS.
- **SH-2 escravo do Saturn:** segue na thread do mestre (D-402).
