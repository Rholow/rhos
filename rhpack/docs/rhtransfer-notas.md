# RH Transfer — notas de levantamento e arquitetura (Etapa 3.1)

16/12/2026. Só levantamento e projeto: nenhum código do app nesta etapa.
Decisões curtas em `decisoes-v0.1.md` (seção E3.1); aqui fica o detalhe.

O RH Transfer é um `.nro` (libnx) do RH Pack, aberto pelo menu de homebrew dentro da emuNAND. Com a
tela aberta, ele recebe arquivos do celular ou do PC na mesma rede Wi-Fi, por QR Code ou link local,
e grava no microSD em três destinos: **Jogos para instalar**, **Homebrew** e **Temas**.

---

## 1. Onde procurei

| Fonte | Como | Resultado |
|---|---|---|
| Branches `cloud/*` (12) | `git ls-tree` + `git grep` por `8478`, `multipart`, `upload`, `Content-Length`, `listen(`, `bind(`, `accept(`, `qrcode`, `tiny_http`, `axum`, `hyper`, "adicionar jogos"… | Nada do envio (só patches de kernel com `listen`/`bind` no nome de funções). |
| `importa/rhos-2.5.0`, `pc/1o-boot-tela-preta`, `pc/revalidacao` | o mesmo | QR em C (`legado/sgo-os`), scripts de QR, tela com QR (`ui.c`), login Steam por QR em Rust (`ui/`). **Nenhum servidor HTTP nem upload.** |
| Todos os branches | procurar pastas `emu/` e `lib/` (onde ficava o `rhos-emu`) e o commit `2d72006` citado no Drive | **Não existem.** O crate `rhos-emu` só existiu no `~/rhos` do PC do dono, nunca foi enviado ao GitHub. |
| Pasta "RhOS" do Drive (só leitura) | busca por título e texto: `8478`, `upload`, `multipart`, `servir`, `.rs`, `Cargo`, `src`, `.c`, `.html`, `.zip`, `.tar` | Documentos que **descrevem** o `emu/src/servir.rs`, capturas da tela, cópias do `legado/sgo-os/src` (iguais às do branch), zips `SGO_DevBase_0.1–0.7` (sem servidor), dezenas de `coleta-*.tar.gz` (logs), `ubuntu-backup.tar.gz` (**68 GB**, não aberto). **O `servir.rs` em si não está lá.** |

Conclusão: o código do envio do RhOS (servidor web, página HTML, recebimento do upload, gravação, progresso)
**não está em nenhuma fonte acessível**. Sobraram a descrição do comportamento, as capturas e o QR em C.
Única chance de recuperar: o `ubuntu-backup.tar.gz` (68 GB) do Drive, que deve ser o backup do WSL com o
`~/rhos` dentro. Não dá para abrir na nuvem (tamanho) e nada é feito no PC do dono:
não é necessário, o app foi escrito do zero.

---

## 2. Inventário: cada arquivo encontrado

### 2.1 QR Code

| Caminho | Onde | Função | Bibliotecas (licença) |
|---|---|---|---|
| `legado/sgo-os/src/sgo_qr.c` (107 linhas) e `sgo_qr.h` | branches `importa/rhos-2.5.0`, `pc/1o-boot-tela-preta`, `pc/revalidacao`; cópia no Drive (`RHOS - WORK/…/src`) | Codificador de QR próprio: modo byte, correção L, versões 1–5 (um bloco Reed-Solomon), máscara fixa 0, até 37×37 módulos (≈106 bytes). `qr_encode(texto, saida, &tamanho)`. | Só `string.h`/`stdint.h`. Código do próprio RhOS (sem arquivo de licença em `legado/sgo-os`; autoria do dono). |
| `legado/sgo-os/src/ui.c`, função `draw_qr_text` (≈ linha 1521) | mesmos branches; cópia idêntica no Drive (`ui.c`, conferido byte a byte) | Desenha o QR: fundo branco arredondado, módulo = `(caixa − 24) / tamanho` px, centralizado. Usado na tela "Liberar Play Store" e no login Steam. | `sgo_gfx` (próprio, framebuffer Linux), `sgo_qr`. |
| `legado/sgo-os/tests/test_qr.c` + `test_qr.sh` | mesmos branches; cópia no Drive | Teste no PC: gera PGM do QR e lê de volta com o detector de QR do OpenCV (5 textos, até 106 bytes). | OpenCV (Apache-2.0), Python 3 (PSF). Só PC. |
| `legado/scripts/86_qr_png.py` | mesmos branches | Converte `qr.txt` (matriz 0/1) num PNG grande para escanear na tela do PC. | Pillow (licença MIT-CMU/HPND). Só PC. |
| `legado/scripts/55_qr_screen.sh` | mesmos branches; cópia no Drive | Lê o QR de uma captura da interface com OpenCV. | OpenCV (Apache-2.0). Só PC. |
| `legado/scripts/42_test_qr.sh`, `43_test_qr_x64.sh` | mesmos branches | QR do login da **Steam** (DepotDownloader sob qemu-user). Não é envio de arquivo. | DepotDownloader (GPL-2.0), qemu-user (GPL-2.0). |
| `ui/src/login_steam.rs` (linhas ≈100–115) | `pc/1o-boot-tela-preta` (o `ui/` também em `pc/revalidacao`) | QR do login da Steam na interface Rust do RhOS 3.0 (correção M). | crate `qrcode` 0.14 (MIT ou Apache-2.0), `tiny-skia` 0.11 (BSD-3-Clause), `fontdue` 0.9 (MIT/Apache-2.0/Zlib). O crate `rhos-ui` é GPL-3.0-or-later. |

### 2.2 Servidor web, página, upload, gravação, progresso, arquivos grandes

| Caminho | Onde | Função | Bibliotecas (licença) |
|---|---|---|---|
| `emu/src/servir.rs` (**ausente**) | só citado: `rhos-retomada.md`, `13-alfa27.md`, `13.6-jogos-drive.md` (Drive) | Comando `rhos-emu servir`: página da rede local "Adicionar jogos", porta **8478**, chave no QR (`?t=`), só com a tela aberta. O celular **envia o arquivo** ou **cola um link** e o console baixa. Funções citadas: `escolher_nome` (nome pelo `Content-Disposition`; aceita `.bin`, não `.rom0`), `link_do_drive` (troca link do Drive pelo endereço direto com `confirm=t`), "página não é arquivo" (apaga e avisa se chegou HTML). Também recebia **foto de capa** (`servir capa <rom>`). | Desconhecidas (código ausente). Pelo doc: `lib/http` = `rhos-http` (ureq, MIT/Apache-2.0; rustls, Apache-2.0/ISC/MIT; webpki-roots, CDLA-Permissive-2.0 nas versões novas e MPL-2.0 nas antigas) e crate `qrcode` (MIT/Apache-2.0). Servidor HTTP: crate não identificado. |
| `emu/src/biblioteca.rs` `importar()` (**ausente**) | só citado em `rhos-retomada.md` | Depois do upload: reconhecia o sistema pelo conteúdo e movia para `roms/<sistema>`; zip com BIOS dentro. | Desconhecidas. |
| Página HTML do envio (**ausente**) | estava embutida no `rhos-emu` (não há `.html` dela no Drive; o único `index.html` do Drive é a página pública do RhOS sobre o Google Drive, sem relação) | — | — |
| `emu-adicionar.png`, `emu-capa-qr.png`, `emu-ra-qr.png` | Drive (`RHOS - WORK`, capturas) | **Referência visual** da tela: QR à esquerda, link `http://<IP>:8478/?t=<16 hex>`, passos "1. Aponte a câmera… 2. Cole o link… ou envie o arquivo", "Só funciona na mesma rede Wi-Fi do console, enquanto esta tela estiver aberta", contador "2 jogos novos chegaram", "B Voltar". | — |
| `RESUMO.txt` das coletas (`coleta-*.tar.gz`) | Drive | Log: `rhos-emu: página para adicionar jogos na porta 8478` e uma linha `✓`/`✗` por arquivo recebido. | — |
| `legado/sgo-os/runtime/linux/usr/lib/sgo/netd` | branches `importa`/`pc` | Serviço de Wi-Fi do RhOS em Linux (wpa_supplicant + dhcpcd); expõe `status` com o IP. Não é envio, mas era a fonte do IP mostrado na tela. | wpa_supplicant (BSD-3-Clause), dhcpcd (BSD-2-Clause). |

**Progresso e arquivos grandes:** nenhum código encontrado. O doc `13.6` fala de envio "em pedaços, lendo do
cartão, sem carregar tudo na memória" e arquivo `.parcial` renomeado no fim, mas para o Google Drive (ideia
deixada de lado), não para a página local.

---

## 3. O que dá para reaproveitar num .nro (libnx) e o que precisa ser refeito

| Item | Reaproveita? | Por quê |
|---|---|---|
| `sgo_qr.c` | **Não (só consulta).** | Compila na libnx (C puro), mas só vai até a versão 5 e usa máscara fixa. O `nayuki/QR-Code-generator` (MIT) escolhe a máscara e a versão sozinho e é testado por muita gente (E3.0-2). |
| Ideia do `draw_qr_text` | **Sim, a lógica.** | Fundo branco + módulos inteiros centralizados + zona quieta. Reescrita com `SDL_RenderFillRect`. |
| `test_qr.sh` (OpenCV) | **Sim, no PC.** | Mesmo método para conferir o QR do RH Transfer: gerar a matriz no PC e ler de volta com OpenCV. |
| Textos e fluxo das capturas | **Sim.** | Passos 1-2-3, aviso "mesma rede Wi-Fi, com esta tela aberta", contador, linha ✓/✗ por arquivo, B para sair. |
| Porta 8478 | **Sim.** | Mesma do RhOS. |
| Chave de 16 hex no link | **Muda.** | Vira o **código de 4 dígitos** pedido agora (seção 4.5). |
| `servir.rs`, página HTML, upload, gravação, progresso | **Refazer** | Código ausente, e era Rust em Linux (std::net, sistema de arquivos ext4). No .nro: sockets BSD da libnx, FAT32/exFAT do microSD pelo `fs` do Horizon, limite de 4 GB por arquivo no FAT32. |
| "Cole o link" (console baixa da internet) | **Fora da v0.1** | Já decidido em E3.0-2. Precisa de HTTPS (curl+mbedtls do portlibs) e tratamento do Drive; fica para depois. |
| `importar()` (reconhecer sistema da ROM) | **Não se aplica** | O RH Transfer não organiza ROMs de emulador; grava nos três destinos do Switch. |
| `netd` (Wi-Fi) | **Não se aplica** | No Switch quem cuida do Wi-Fi é o próprio Horizon; o app só lê o IP (`nifm`). |
| `login_steam.rs`, `ui/` (Rust) | **Não** | Rust/Wayland; não roda num .nro. |

---

## 4. Arquitetura

### 4.1 Visão geral

```
 Celular/PC (navegador)                         Switch (.nro, libnx)
 ─────────────────────                          ─────────────────────────────────────────────
 escaneia o QR  ──► http://IP:8478/?c=4817 ──►  thread do servidor (servidor.c, http.c)
 página do envio ◄── HTML embutido (pagina.html)     │  confere código/sessão (codigo.c)
 PUT /enviar?d=..&n=..  (corpo = arquivo) ────►      │  valida destino/nome/espaço (destinos.c)
 barra de progresso (XHR upload.onprogress)          │  grava em pedaços (gravar.c) ─► microSD
                                                     ▼
                                               estado compartilhado (estado.c, com mutex)
                                                     ▲
                                               thread principal: controle + tela (main.c, tela.c)
```

- **Duas threads:** a principal (controle, tela a 60 Hz, sair com B) e a do servidor (aceita uma conexão
  por vez, recebe e grava). Elas só se falam pelo **estado compartilhado** (mutex da libnx).
- **Uma conexão por vez:** a página envia os arquivos **em fila**, um após o outro. Assim não há duas
  gravações disputando o microSD, e o progresso na tela é simples. As outras conexões esperam no `listen`.
- **Servidor só com a tela aberta:** o socket abre quando o app abre e fecha quando sai.

### 4.2 Módulos (`rhpack/apps/rhtransfer/`)

| Arquivo | Responsabilidade |
|---|---|
| `Makefile` | Modelo do devkitPro para `.nro` (`$(DEVKITPRO)/libnx/switch_rules`); `data/` vira array em C (bin2o). Saída copiada para `rhpack/build/` (apaga o `.nro` anterior). |
| `source/main.c` | Inicia serviços (`socketInitialize` com config própria, `nifm`, `pl`, `romfs` não é necessário), `appletSetMediaPlaybackState(true)` para a tela não apagar durante o envio, laço da tela, `padUpdate`: **B** sai (pede confirmação se houver envio em andamento), **Y** gera código novo. |
| `source/rede.c/.h` | IP atual (`nifmGetCurrentIpAddress`), estado do Wi-Fi (`nifmGetInternetConnectionStatus`), nome da rede se disponível. Sem Wi-Fi: tela "Conecte o console a uma rede Wi-Fi nas Configurações do sistema" e tenta de novo a cada segundo. |
| `source/servidor.c/.h` | Thread (`threadCreate`), `socket`/`bind`/`listen` na **8478** (se ocupada: 8479–8481), `accept`, despacha as rotas, tempo-limite de 30 s sem dados. |
| `source/http.c/.h` | Lê a linha do pedido e os cabeçalhos (limite 8 KB), decodifica `%XX` da URL, lê `Cookie`, `Content-Length`; respostas com `Content-Length`, sem keep-alive (`Connection: close`). |
| `source/codigo.c/.h` | Código de 4 dígitos (`randomGet`, CSPRNG do Horizon), sessão por cookie (16 hex aleatórios), contagem de erros. |
| `source/destinos.c/.h` | Tabela dos três destinos (rótulo, pasta, extensões), limpeza do nome, criação da pasta, espaço livre (`fsFsGetFreeSpace`). |
| `source/gravar.c/.h` | Descobre FAT32/exFAT; cria o arquivo temporário (ou, no FAT32, a pasta de partes com o atributo de concatenação, E3.6), grava em blocos de 1 MiB, `fsFileFlush`, renomeia no fim; apaga o temporário se a conexão cair. |
| `source/estado.c/.h` | Estado compartilhado: arquivo atual, bytes recebidos/total, velocidade (média de 2 s), contador da sessão, últimas 6 linhas ✓/✗, porta, código. |
| `source/tela.c/.h` | Desenho (4.7). Única parte que muda entre "texto" e "gráfico". |
| `source/registro.c/.h` | Log curto em `sdmc:/switch/rh-transfer/log.txt` (caminho mudado na etapa 3.2, E3.2-1) (uma linha ✓/✗ por arquivo, como o `RESUMO.txt` do RhOS); passa de 64 KB → guarda o anterior como `.1`. |
| `data/pagina.html` | Página do envio (HTML+CSS+JS num arquivo só, sem nada externo, ~8 KB). |
| `third_party/qrcodegen/` | `qrcodegen.c/.h` do `nayuki/QR-Code-generator` (pasta `c/`), sem mudanças, com o `LICENSE` (MIT). |
| `tests/` (PC) | Compila `http.c`, `destinos.c`, `codigo.c` e o servidor com `-DRHT_PC` (gravação por stdio) para testar com `curl` no Linux; QR conferido com OpenCV (como `test_qr.sh`). |

### 4.3 Biblioteca de QR

- **nayuki/QR-Code-generator**, versão C (`c/qrcodegen.c`, `c/qrcodegen.h`), da página original no GitHub,
  licença **MIT**. Sem alocação de memória; `qrcodegen_encodeText` com correção **M**, versão automática,
  máscara automática. O link `http://192.168.100.200:8478/?c=1234` tem 36 bytes → versão 3 (29×29) com M.
- Desenho: 29 módulos + 4 de zona quieta de cada lado = 37 módulos; caixa de ~370 px → 10 px por módulo.
- O `sgo_qr.c` do RhOS fica só como consulta (E3.0-2).

### 4.4 Servidor HTTP em thread

Escrito do zero em C (≈500 linhas), sem biblioteca de servidor: o protocolo usado é mínimo e evita
licença extra (mongoose é GPL-2.0, libmicrohttpd é LGPL).

Rotas:

| Pedido | Resposta |
|---|---|
| `GET /` sem sessão válida | Página pedindo o código de 4 dígitos (já preenchido e enviado sozinho se veio `?c=` pelo QR). |
| `POST /api/codigo` (corpo `1234`) | Certo → JSON `{ok:true}` + `Set-Cookie: rht=<sessão>; HttpOnly; SameSite=Strict`. Errado → 403 "Código incorreto" e contagem (4.5). *(Era `POST /entrar`; mudado na etapa 3.3, E3.3-2.)* |
| `GET /` com sessão | Página do envio. |
| `GET /api/verificar?d=..&n=..&t=<bytes>` | JSON `{ok, existe, nome, pasta}` ou `{ok:false, erro}`: a página confere cada arquivo antes de enviar. *(Etapa 3.4, E3.4-1; substitui `GET /info`.)* |
| `PUT /api/enviar?d=<jogos\|homebrew\|temas>&n=<nome>&sub=<0\|1>` | Corpo = o arquivo, `Content-Length` obrigatório. Resposta JSON `{ok, nome, pasta, substituiu}` ou `{ok:false, erro}`. *(Era `/enviar`; etapa 3.4, E3.4-1.)* |
| ~~`GET /estado`~~ | Não feito: o fim de cada arquivo vem na resposta do PUT (E3.4-1). |
| Qualquer outro | 404. |

Por que **PUT com o arquivo puro** e não formulário `multipart`: o tamanho vem antes (dá para recusar sem
espaço e criar o arquivo grande do jeito certo), não há fronteira para procurar no meio dos dados, e o
console grava direto do socket para o microSD. A barra de progresso na página vem do próprio navegador
(`XMLHttpRequest.upload.onprogress`). Precisa de JavaScript, que todo celular e PC atual tem.

Recebimento (mudou no Prompt T, RH Transfer 0.2.4; seção 6): a rede enche blocos de **4 MiB** e uma thread de
gravação grava (`fsFileWrite` no deslocamento certo) enquanto a rede já enche o próximo; são **3 blocos** que se
revezam. Até a 0.2.3 era um buffer de 1 MiB na mesma thread: a rede parava enquanto o cartão gravava.
Sockets com buffers bem maiores que o padrão, numa escada que recua se o Switch recusar (seção 6).

Erros devolvidos à página (e mostrados na tela como ✗):

| Caso | Código | Mensagem |
|---|---|---|
| Sem sessão | 401 | "Digite o código que aparece no console." |
| Destino desconhecido / extensão não aceita | 415 | "Homebrew aceita só .nro." (etc.) |
| Sem espaço (tamanho + 16 MiB de folga) | 507 | "Falta espaço no microSD: precisa de X, livre Y." |
| Já existe e `sub=0` | 409 | "Já existe <nome> em <destino>. Marque 'Substituir' para trocar." |
| Conexão caiu / tempo esgotado | — | arquivo temporário apagado; ✗ na tela e no log. |

### 4.5 Código de 4 dígitos

- Gerado ao abrir o app (e com **Y**), de `0000` a `9999`, pelo `randomGet` (CSPRNG do Horizon).
- **No QR o código já vai no link** (`?c=1234`): quem escaneia não digita nada. No PC, a pessoa digita
  `http://IP:8478` e o código que está grande na tela.
- Código certo → cookie de sessão de 16 hex (aleatório); a página não pede de novo até o app fechar.
- **5 erros seguidos** (de qualquer aparelho) → o código troca sozinho e a tela mostra o novo, e todo
  pedido fica recusado por 30 s. Com 10 000 combinações e 5 tentativas, a chance de acertar no chute é
  0,05% por código, e só na mesma rede, com a tela aberta.
- Sessões e código somem ao sair do app (nada gravado no microSD).

### 4.6 Destinos

| Destino (rótulo na página) | Pasta no microSD | Aceita | Observação |
|---|---|---|---|
| **Jogos para instalar** | `/rhpack/instalar/` | `.nsp`, `.nsz`, `.xci`, `.xcz` | O rhpack não tinha pasta definida (procurei em `packages.json`, `build.py`, `sd-overlay`, `docs`): **escolhida `/rhpack/instalar/`** (E3.1-1). Depois, no DBI: "Instalar do cartão SD" → `rhpack/instalar`. O RH Transfer não instala nada. |
| **Homebrew** | `/switch/` | `.nro` | O menu de homebrew lê `/switch/*.nro` e `/switch/*/*.nro`. Grava em `/switch/<nome>.nro`. |
| **Temas** | `/themes/` | `.nxtheme` | Pasta padrão do NXThemes Installer (já no pack). **`.szs` recusado** (regra do pack: nada de `.szs`). |

Nome do arquivo:
- Só o nome (sem pasta), sem `..`, sem `\ / : * ? " < > |` nem caracteres de controle; sem ponto ou espaço
  no fim; até 200 bytes em UTF-8. Extensão conferida sem diferenciar maiúsculas.
- Já existe → por padrão recusa (409); a página tem a caixa **"Substituir se já existir"** (desmarcada).
  Com ela marcada, o antigo só é apagado **depois** que o novo chegou inteiro.
- Pasta do destino criada se não existir.

Arquivos grandes:
- Grava primeiro em `<nome>.rht-parcial` na mesma pasta; no fim, `fsFileFlush`, fecha e renomeia.
- **Acima de 4 GB** (mudou na etapa 3.6, E3.6): o app descobre ao abrir se o microSD é FAT32 ou exFAT.
  - exFAT: arquivo comum, de qualquer tamanho.
  - FAT32: `.nsp`/`.xci` em "Jogos para instalar" viram uma pasta com o nome do arquivo, partes `00`,
    `01`, … de no máximo `0xFFFF0000` bytes e o atributo de concatenação
    (`fsdevSetConcatenationFileAttribute`); o DBI, o Atmosphère e o Horizon leem como um arquivo só.
    Qualquer outro arquivo acima de 4 GB é recusado: "Arquivo maior que 4 GB: o microSD em FAT32 não aceita."
- Até 4 GB (`0xFFFFFFFF` bytes): arquivo comum, criado já com o tamanho final.
- Espaço livre conferido antes de começar (tamanho + 16 MiB de folga).
- Se a conexão cai, o console dorme ou o app sai: o `.rht-parcial` é apagado. Ao abrir, o app apaga
  `.rht-parcial` que tenham sobrado nos três destinos.

### 4.7 Tela

**Agora (texto):** fundo preto, só texto e o QR, 1280×720, sem imagens nem animação. Texto pelo
**SDL2 + SDL2_ttf** com a **fonte do próprio console** (`plGetSharedFontByType(PlSharedFontType_Standard)`,
lida na hora; nenhuma fonte vai no pack). Motivo: a fonte do console de texto da libnx (`consoleInit`) tem
256 caracteres de 1 byte e não lê UTF-8 (num conjunto do tipo CP437 faltam `ã` e `õ`), e o app é em português.

```
 RH Transfer                                                       Wi-Fi: Casa  ·  192.168.0.23
 ┌──────────────┐   1. Aponte a câmera do celular para o QR,
 │              │      ou abra no navegador do PC:  http://192.168.0.23:8478
 │      QR      │   2. Código:  4 8 1 7
 │              │   3. Escolha o destino e envie os arquivos.
 └──────────────┘   Só funciona na mesma rede Wi-Fi, com esta tela aberta.

 Recebendo: jogo.nsp → Jogos para instalar
 1,2 GB de 4,0 GB (30%)   8,4 MB/s   falta ~6 min

 Recebidos agora: 2
  ✓ jogo-a.nsp → Jogos para instalar
  ✗ tema.szs → recusado (Temas aceita só .nxtheme)

 Livre no microSD: 120 GB                                  Y Código novo    B Sair
```

- **B** durante um envio: "Um envio está em andamento. Sair cancela e apaga o arquivo incompleto.
  A Sair · B Continuar".
- Se a fonte do console não carregar: cai no `consoleInit` da libnx, sem acento ("Codigo"), para não
  ficar sem tela.

**Depois (gráfico):** os mesmos módulos; só o `tela.c` muda: cartões, barra de progresso desenhada,
ícones dos destinos, toque na tela, cores do RH Pack. Nada no servidor muda.

### 4.8 Página (celular e PC)

- Um arquivo (`data/pagina.html`) embutido no `.nro`; nada de internet (sem CDN, sem fontes externas).
- Três botões grandes de destino; cada um abre o seletor de arquivos já filtrado pelas extensões aceitas
  (`accept=".nsp,.nsz,.xci,.xcz"` etc.); aceita vários arquivos; também arrastar e soltar no PC.
- Fila com uma barra por arquivo, velocidade e tempo restante; ✓/✗ com a mensagem do console.
- Caixa "Substituir se já existir".
- Avisos: "Não feche esta página nem bloqueie o celular até terminar." e "Mantenha o console com a tela do
  RH Transfer aberta."
- Português do Brasil, letras grandes, funciona em tela de celular.

### 4.9 Sono, HOME e modo applet

- Durante o envio (e até 10 s depois do último arquivo): `appletSetMediaPlaybackState(true)` e
  `appletSetAutoSleepDisabled(true)`, a tela não apaga e o console não dorme sozinho. Sem envio, liberado
  (mudou na etapa 3.6, E3.6-5; antes ficava bloqueado com o app aberto).
- Se o console dormir ou a pessoa apertar HOME: a conexão pode cair; o arquivo incompleto é apagado e a
  página mostra ✗. **Comportamento a conferir no console.**
- Aberto pelo Álbum (modo applet) a memória é menor, mas o app usa < 32 MB (buffer de 1 MiB + SDL).

### 4.10 Bibliotecas do app novo (todas do portlibs/devkitPro, ligadas estaticamente)

| Biblioteca | Para quê | Licença |
|---|---|---|
| libnx | sistema (sockets, fs, nifm, pl, applet, pad) | ISC |
| SDL2 | janela, desenho | zlib |
| SDL2_ttf | texto | zlib |
| FreeType (dep. do SDL2_ttf) | fonte | FreeType License (FTL) (dupla com GPL-2.0; usamos a FTL, que pede crédito) |
| HarfBuzz (dep. do FreeType/SDL2_ttf) | formas de texto | MIT ("Old MIT") |
| libpng, zlib, bzip2 (dep. do FreeType) | — | libpng License v2, zlib, licença do bzip2 (estilo BSD) |
| Mesa/EGL do switch (dep. do SDL2) | GPU | MIT |
| nayuki QR-Code-generator | QR | MIT |
| Fonte do console | texto | Nintendo; lida do sistema em tempo de execução, **não vai no pack** |

Na etapa de código: textos das licenças que faltam em `rhpack/licencas/` (hoje tem GPL-2.0, GPL-3.0, ISC
do nx-ovlloader, OFL e avisos do Horizon OC) e linha no `CREDITOS.txt`.

### 4.11 No pack

- `.nro` em `/switch/rh-transfer/rh-transfer.nro` (caminho mudado na etapa 3.2, E3.2-1; entra pelo `build.py` na etapa de empacotar).
- A pasta `/rhpack/instalar/` não vai no zip; o app cria quando precisar.

---

## 5. Próximas etapas

1. **3.2 — Código, tela em texto:** módulos da seção 4, build em `rhpack/build/rh-transfer.nro`. Primeiro passo feito: esqueleto (E3.2).
2. **3.3 — Testes no PC:** servidor com `-DRHT_PC` + `curl` (código certo/errado, bloqueio, extensões,
   nome perigoso, sem espaço, 409/substituir, conexão cortada no meio apagando o parcial), QR lido pelo
   OpenCV, página aberta num navegador.
3. **Teste no console** (Rholow): lista em `docs/testes.md` quando houver `.nro`.
4. **Tela gráfica**: feita na etapa 3.5 (E3.5), com QR Code e aviso "Concluído".


---

## 6. Velocidade (Prompt T, RH Transfer 0.2.4, 01/01/2027)

O dono mediu **0,9 MB/s** na v0.4.2 (um jogo de 1,2 GB, uns 20 minutos). Não havia limite de propósito no código. Decisões
D43-20 a D43-26 em `decisoes-v0.4.3.md`.

**Medição (D43-20).** Cada envio deixa no `switch/rh-transfer/log.txt` uma linha
`envio: medição "<nome>": X MB em Y s (Z MB/s); rede A s (B MB/s); cartão C s (D MB/s); rede parada esperando o cartão E s; 3 blocos de 4 MiB`.
"Rede" = tempo em `poll()` + `recv()`; "cartão" = tempo no `gravar_escrever`; "parada" = a rede sem poder ler porque todos os blocos
esperam o cartão. Se "parada" for grande, o cartão é o limite; se "rede" for quase todo o tempo, é o Wi-Fi.

**Receber e gravar ao mesmo tempo (D43-21).**

```
 thread do servidor (núcleo 1)                 thread de gravação (núcleo 2)
 recv → bloco 0 cheio ──entrega──►             grava o bloco 0
 recv → bloco 1 cheio ──entrega──►             grava o bloco 1
 recv → bloco 2 cheio ──entrega──►             grava o bloco 2
 recv → bloco 0 (espera só se os 3 estão na fila do cartão)
```

- 3 blocos de 4 MiB (12 MiB fixos, `g_blocos`); nunca o arquivo inteiro na memória.
- A gravação para no primeiro erro; a rede vê no bloco seguinte e o envio falha com "erro ao gravar no microSD". Conexão caída,
  app fechado, cartão com erro: o `.rht-parcial` é apagado, como antes.
- O tamanho continua conferido (o envio só termina com os bytes do `Content-Length`); a divisão em partes do FAT32 continua no
  `gravar_escrever` (um bloco pode cair entre duas partes).
- As pthreads da libnx nascem no núcleo do programa, o mesmo da tela: o servidor pede o núcleo 1 e a gravação o 2
  (`svcSetThreadCoreMask`); se o sistema recusar, ficam onde estão.

**Rede (D43-22).** `socketInitialize` numa escada, da maior para a menor, pulando as que não cabem na memória:

| Configuração | rx (inicial → máximo) | tx (inicial → máximo) | sb_efficiency | Memória |
|---|---|---|---|---|
| grande | 1 MiB → 4 MiB | 1 MiB → 4 MiB | 12 | ~97 MiB |
| média | 1 MiB → 4 MiB | 512 KiB → 2 MiB | 8 | ~48 MiB |
| pequena | 512 KiB → 2 MiB | 256 KiB → 1 MiB | 8 | ~24 MiB |
| a da 0.2.3 | 256 KiB → 1 MiB | 32 KiB → 256 KiB | 8 | ~10 MiB |
| padrão da libnx | — | — | — | — |

No modo applet (Álbum) as acima de 32 MiB são puladas. O Wi-Fi pede prioridade
(`appletSetWirelessPriorityMode(OptimizedForWlan)`) e volta ao padrão ao sair. O registro diz qual configuração ficou.

**Processador e sono (D43-23).** `appletSetCpuBoostMode(FastLoad)` durante a transferência (volta ao normal 2 s depois do
último arquivo, no erro e ao sair); o console não dorme e a tela não apaga (o que já havia, agora também no "Pegar do
console").

**Na tela e na página (D43-24).** MB/s dos últimos ~3 s e o tempo que falta; o "Concluído" traz a média do arquivo.

**Teste no PC (`testes/velocidade-pc.sh`).** 300 MB por localhost, cartão de mentira de 25 MB/s, rede limitada a 20 MB/s com os
buffers pequenos do Switch. **Antes (um bloco de 1 MiB, como a 0.2.3): 13,7 MB/s. Depois: 19,7 MB/s** (a rede sem parar). O
`build.yml` roda os dois e falha se o ganho for menor que 1,25 vez. O que o Switch dá de verdade só o teste no console diz
(`teste-final.md`, parte 2, "novo na v0.4.3").

**Destinos (D43-25).** Saíram "BIOS do RH-Emu" e "Nuvem do RH-Emu". Ficam quatro: Jogos para instalar, Homebrew, Temas e Jogos
do RH-Emu. A BIOS vai direto no cartão em `switch/rhemu/bios/`; o RH-Emu traz o cliente do Google embutido desde a v0.4.2.
