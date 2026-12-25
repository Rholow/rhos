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

## P-16. Formatos de disco ainda não lidos: `.cdi` e `.pbp` (D-66, D-120)

O `.chd` e o `.cso` abrem desde a v0.3 no PS1, no PS2 e no PSP, e o `.chd` também no Dreamcast (D-129). O leitor dá erro claro nos
outros: `.cdi`, `.pbp`, `.cso` da versão 2 e ZSO (LZ4).

## P-17. Jogos comerciais de PSP: `EBOOT.BIN` descriptografado (D-88) — depende do dono, só no teste final

O RH-Emu não traz chaves. Para o jogo comercial abrir, o dono põe `<nome da ISO>.EBOOT.BIN`, já descriptografado, ao lado da
ISO. O CI prova o PSP com os programas livres do pspautotests; nenhum jogo comercial foi testado.

## P-18. PSP: o que falta no núcleo (D-90, D-99) — aberta

- **Som comprimido e vídeo:** feitos na v0.3 (D-121): MP3, ATRAC3, ATRAC3+ e os vídeos PMF. Conferidos com os programas livres
  do pspautotests, nenhum jogo. Falta: som **AAC** (raro; o jogo segue em silêncio), `sceVideocodec` direto e vídeo MP4
  (`sceMp4`), que um ou outro jogo usa no lugar do PMF, e a velocidade do vídeo no Switch, não medida.
- `sceSasCore` básico (12 programas `audio/sascore`): códigos de erro e curvas de envelope diferentes do PSP em casos de canto.
- Mipmaps interpolados, eco do SAS, fontes do sistema, rede, tela de escolha de saves, saves criptografados.
- A velocidade do ubershader no Switch não foi medida. Se for baixa, o primeiro lugar para olhar é o alvo de desenho que vira
  textura no mesmo quadro: hoje a placa para e a imagem volta para a memória do processador.

## P-19. Chips de vídeo e som de Dreamcast, Nintendo 64, Saturn, DS e 3DS (D-96) — aberta (v0.3; o 3DS na v0.4)

Os tradutores dos processadores estão prontos e conferidos no CI. Nos quatro consoles da v0.3 os chips também estão feitos; falta o
3DS e o que está listado em cada um.

**Nintendo 64: feito** (24/12, D-123 e D-124): vídeo na placa, som, controle, saves, estado salvo, pré-converter e conquistas. Fica
aberto:
- **Velocidade no Switch nunca medida.** O RSP é interpretado, na mesma thread da CPU: é o primeiro lugar para olhar se um jogo
  ficar lento (traduzi-lo, ou pô-lo em outra thread).
- Nenhum jogo comercial testado (jogo não entra na nuvem).
- Rumble Pak e Transfer Pak; filtros de borda da saída de vídeo; ASID do TLB; exceção de endereço desalinhado; 64DD; os três
  bancos de SRAM do Dezaemon 3D; `LoadTLUT` com textura que não é de 16 bits e as instruções reservadas do RSP (nenhum jogo usa).

**Nintendo DS: feito** (24/12, D-125 a D-128): as duas telas, 3D na placa, som, caneta, saves, estado salvo, pré-converter e
conquistas. Fica aberto:
- **Velocidade no Switch nunca medida**, e nenhum jogo comercial testado.
- Wi-Fi, microfone, cartucho de GBA no slot 2 e DSi.
- Proteções de memória do ARM9 (data abort) e o tempo exato da fila de comandos do 3D: num exemplo do devkitPro (BoxTest) a conta de
  tempo mostrada na tela é outra.
- 3D: bordas suavizadas com um nível de cor de diferença em alguns pixels (D-126).

**Dreamcast: feito** (24/12, D-129 a D-132): vídeo na placa, som, controle, VMU, disco com música, estado salvo, pré-converter e
conquistas. Fica aberto:
- **Velocidade no Switch nunca medida**, e nenhum jogo comercial testado.
- Jogos de **Windows CE** (precisam da MMU do SH-4), segundo controle, vibração, teclado, pistola, tela da VMU, modem e `.cdi`.
- O disco comandado direto pelos registradores, sem a BIOS, só tem as respostas que os programas livres usam. Se um jogo parar na
  abertura ou acusar falta de disco, é o primeiro lugar para olhar.
- A fonte da BIOS livre não tem kana nem kanji: jogo japonês que escreve com a fonte do console mostra quadrados, a não ser que o
  `dc_boot.bin` do dono esteja em `bios/`.
- Vídeo: três detalhes em que a escolha foi nossa e só um console de verdade confirma (nível do mipmap, textura sem filtro na divisa
  exata e cor extra com névoa; D-130).

**Saturn: feito** (24/12, D-133 a D-138): VDP1 e VDP2 na placa, som com o 68000 e o DSP, controle comum e 3D, saves, disco com música,
estado salvo, pré-converter e conquistas. Fica aberto:
- **Velocidade no Switch nunca medida**, e nenhum jogo comercial testado. São três processadores numa thread só: é o primeiro lugar
  para olhar se um jogo ficar lento (pôr o som, com o 68000, noutra thread; aumentar a fatia dos dois SH-2).
- A CPU não paga a espera das memórias lentas (D-133): um jogo pode andar adiantado ou, raramente, travar por chegar cedo demais.
- A BIOS do dono é usada, mas nunca foi testada aqui.
- **Troca de disco** (jogos de dois ou mais CDs), segundo controle, pistola, mouse, multitap, placa de MPEG, cartucho de saves e
  cartuchos de ROM (The King of Fighters '95 e Ultraman).
- Tempo do VDP1 é uma conta aproximada: um jogo que dependa de o desenho não caber no quadro pode mostrar diferença.

**Nintendo 3DS: fica para a v0.4** (decisão do dono, Prompt 5). Continua "(em breve)".

## P-20. O que falta no PlayStation 2 (S6) — aberta

- **Jogos de verdade:** nenhum rodou, porque jogo não entra na nuvem (P-17). Os testes são os programas livres do ps2autotests e um
  disco nosso.
- **IPU:** feita na v0.3 (D-118) e conferida só com vídeos nossos. Se um jogo parar na abertura, ou o vídeo sair em blocos, é o
  primeiro lugar para olhar; o tempo por macrobloco é uma estimativa.
- **Voltar no tempo:** desligado, porque o estado passa de 8 MB e de 6 ms (D-119). O estado salvo existe desde a v0.3.
- Multitap, vibração, segundo cartão e USB.
- **Diferenças conhecidas do ps2autotests:** 9 programas, com o motivo de cada um em `tests/ps2_conhecidos.txt`. O
  `vu/games/triace` importa para os jogos da tri-Ace (Star Ocean 3, Valkyrie Profile 2, Radiata Stories): se um deles travar, é o
  primeiro lugar para olhar, com um ajuste só do perfil do jogo.
- **VUs:** marcas de estouro (O/U) e bits D/T (D-102).
- **Velocidade no Switch:** não medida; o roteiro está em `teste-final.md`, "PS2 (S6)".

## P-21. Nuvem e conquistas com conta de verdade (S7) — aberta

O Google Drive (D-115) e o RetroAchievements (D-116) só foram usados com servidores de mentira. Falta, no teste final
(`teste-final.md`, "S7 parte 2"):

- o dono pôr o `nuvem.ini` dele (pasta RhOS do Drive) no console (`rhpack/docs/teste-final.md`, 7g) e conferir os nomes dos botões em português;
- entrar nas duas contas, no console, e ver um save subir e uma conquista valer;
- **hardcore:** só depois de o site aprovar o RH-Emu (6 meses público e pedido à equipe).

## P-22. Resultados que mudam só no build instrumentado (ASan e UBSan) e no valgrind (v0.4, Prompt 1, D-241) — aberta

Achado pelo job novo "PC com ASan e UBSan" (D-240). No build de sempre os testes passam; no build com
`-fsanitize=address,undefined`, sem nenhum erro do ASan e sem aviso do UBSan (fora os de terceiros suprimidos):

- `nds-cenas`: as telas das cenas mudam de hash (a cena 1, 2D, sai `d8fa9c518630edd9` em vez de `264905ac8b0da7b0`),
  sempre os mesmos valores, em Release e em RelWithDebInfo, com ou sem o preenchimento da memória nova pelo ASan
  (`max_malloc_fill_size=0`). O `nds-comparar` passa: tradutor e interpretador concordam entre si.
- `ps2-cpu`: `cpu/ee_simd/muldiv.elf` sai com o `pmaddh` diferente em ±1 em duas palavras (os dois caminhos
  concordam). Em RelWithDebInfo (`-O2`) o modo de comparação ainda acusava diferença no mesmo programa.
- `ee` (programas aleatórios): passa no build do ASan em Release, mas falhava em RelWithDebInfo (o `$16`, bits 64–95)
  e falha com o binário de sempre no valgrind (o `$f23`), sem erro do memcheck.

O valgrind achou, e já foi corrigido, um valor não inicializado no `nds::Vram::refazer()` (D-241); depois disso o
memcheck fica limpo na cena 1 do DS, e a diferença do ASan continua. Suspeitas: conta que depende do `MXCSR` (FTZ/DAZ,
que o valgrind não segue), leitura de outro membro além do fim de um vetor dentro da mesma estrutura (o ASan não vê),
ou conversão de float para inteiro fora da faixa (`-fsanitize=float-cast-overflow`, não ligado). Próximo passo:
compilar só com `-fsanitize=address` e só com `-fsanitize=undefined` para separar os dois, e reduzir a cena 1 do DS.
O job do ASan deixa `nds-cenas` e `ps2-cpu` de fora até isto fechar.
