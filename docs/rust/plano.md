# Migração para Rust: plano (pedido do dono, 19/11/2026)

Pedido: "utilizar Rust em tudo possível, mesmo coisas mais fechadinhas". Começa **depois** da revisão
(`docs/revisao-pc-2026-11-19.md`) e do 1º boot da trilha B. Regras: mesmo comportamento e mesmos testes
(os testes atuais viram a régua: o Rust tem de passar neles antes de substituir), um componente por
branch e por commit, e o script antigo fica até o novo ser conferido no aparelho.

## Por que vale (o que muda de verdade no Switch)

- **Boot e memória:** cada script bash/python que roda no boot carrega um interpretador (python3 pesa
  ~10 MB de RSS e ~100 ms de partida no A57). Binários Rust pequenos partem em poucos ms.
- **Um binário só para o sistema:** `rhos` com subcomandos (`rhos power`, `rhos memoria`, ...): uma
  dependência, uma build, testes juntos, e o serviço privilegiado (D-Bus/polkit) que falta (seção 3 da
  revisão) nasce no mesmo código.
- **Erros de parsing e de caminho viram erros de tipo** (os bugs desta revisão: modo 0666 dos zips,
  `\\` no nome, tag × commit, propriedades do Waydroid).

## Inventário e ordem

| # | Componente | Hoje | Linhas | Vira | Por que nesta ordem |
|---|---|---|---|---|---|
| 1 | `rhos-plataforma` | bash | 60 | `rhos plataforma` | pequeno, roda no boot, testes prontos |
| 2 | `rhos-io-escalonador` | sh | 21 | `rhos io` | idem (regra udev chama) |
| 3 | `rhos-memory` | bash | 161 | `rhos memoria` | boot; lógica de modos e swapfile testável |
| 4 | `rhos-power` (+ guard) | bash | 271 | `rhos power` + serviço | OC seguro: tipos para kHz/Hz e tetos, guard sem fork a cada 2 s |
| 5 | `rhos-waydroid-gpu` | python | 166 | `rhos android gpu` | tira o python do boot do Android |
| 6 | `rhos-waydroid-imagem` | python | 266 | `rhos android imagem` | download + SHA-256 + zip |
| 7 | `rhos-steam-cliente` | python | 192 | `rhos steam cliente` | idem (zips da Valve) |
| 8 | `rhos-proton-camadas` | bash | 197 | `rhos proton` | links + backup + patch binário do win32u |
| 9 | `rhos-sessao`, `rhos-crescer` | sh | 26 | dentro da `rhos-ui` / `rhos` | triviais |
| 10 | serviço privilegiado | não existe | – | `rhosd` (D-Bus de sistema) | substitui a regra polkit por API própria: perfil, Android, Wi-Fi |
| 11 | **Steam opção B** | C# (.NET 8 + SteamKit2) | 769 | `rhos-steam-rs` | entrada própria no Hekate para comparar com a opção A (decisão do dono) |
| 12 | ferramentas do PC | bash | ~530 | `xtask` (cargo) | `fetch-sources`, `collect-logs`, `oc-validate`, firmware: por último (rodam fora do aparelho, menos ganho) |

Já em Rust: `rhos-runtime`, `rhos-loja`, `rhos-ui`. Ficam fora (não são nossos ou não há ganho):
kernel e patches de DT, U-Boot/ATF, Mesa, Waydroid/LXC, systemd, units/regras/configs (são dados).

## Andamento (20/11/2026)

Todos no binário `system/rhos` (um só, ~800 KB no A57, 0 LSE sem guarda), que responde também pelos nomes
antigos (links), e cada um passa nos MESMOS casos do teste do script:

| # | Componente | Subcomando | Casos | Dados reais |
|---|---|---|---|---|
| 1 | rhos-plataforma | `rhos plataforma` | 11/11 | |
| 2 | rhos-io-escalonador | `rhos io` | 7/7 | |
| 3 | rhos-memory | `rhos memoria` | 26/26 | |
| 4 | rhos-power | `rhos power` | 44/44 (+ 18/18 do oc-validate com ele) | |
| 5 | rhos-waydroid-gpu | `rhos android-gpu` | 20/20 | |
| 6 | rhos-waydroid-imagem | `rhos waydroid-imagem` | 16/16 | |
| 7 | rhos-steam-cliente | `rhos steam-cliente` | 18/18 | árvore idêntica ao script nos 35 pacotes reais |
| 8 | rhos-proton-camadas | `rhos proton` | 18/18 | Proton A57 real: aplicar/restaurar idêntico (o real achou o win32u.so 0444) |
| novo | Wi-Fi do cartão | `rhos wifi-cartao` | 4 testes | |
| novo | preparo da 1ª vez | `rhos preparar` | 2 testes | |
| 9 | rhos-cage, rhos-sessao, rhos-crescer | `rhos cage`, `rhos sessao`, `rhos crescer` | 33/33 (`test-rhos-sessao.sh`, novo) | o `crescer` achou o `/sysroot` só leitura do ostree (EROFS no resize2fs): corrigido nos dois |

**20/11/2026 (2º boot no Switch):** a pedido do dono ("tudo já pronto e otimizado em Rust"), a imagem passou a
usar o `rhos` no lugar dos scripts (links com os nomes antigos, `image/build.sh`); os scripts ficam no repositório
como referência e rollback (`RHOS_SCRIPTS=1`). Também novos: `rhos relogio` (hora pelo RTC + diferença, sem gravar
no RTC do Horizon) e os arquivos do 1º boot dentro da imagem (`/usr/share/rhos/pre`, `image/pre.sh`).

Falta: conferir no aparelho (coleta) cada componente trocado, itens 10-12, `rhos-steam-abrir` (sh).

## O que ainda falta passar para Rust (registro do dono, 20/11/2026)

Situação depois do 3º boot no Switch: **tudo o que é nosso e roda no console já é Rust**, menos o
serviço da Steam. Ordem combinada com o dono (depois de validar o cartão atual):

| Ordem | O quê | Hoje | Vira | Por que | Tamanho |
|---|---|---|---|---|---|
| 1 | Scripts substituídos (15: `rhos-memory`, `rhos-power`, `rhos-plataforma`, `rhos-io-escalonador`, `rhos-waydroid-gpu`, `rhos-waydroid-imagem`, `rhos-steam-cliente`, `rhos-proton-camadas`, `rhos-steam-abrir`, `rhos-cage`, `rhos-sessao`, `rhos-crescer`, `rhos-coleta-cartao`, `collect-logs.sh`, `oc-validate.sh`) | bash/python no repositório, **fora da imagem** (rollback `RHOS_SCRIPTS=1`) | apagar | o `rhos` passa nos mesmos 252 casos e já roda no aparelho (crescer 11→116 GB, coleta, relógio, sessão) | pequeno |
| 2 | **Compositor** (no lugar do cage) | C (wlroots) | `rhos-compositor` (smithay) | HOME volta ao RhOS por cima da Steam/Android, troca de apps, volume e avisos por cima dos jogos, giro/dock/desempenho sob nosso controle | grande (semanas) |
| 3 | **Serviço da Steam** (opção B, item 11 abaixo) | C# .NET 8 + SteamKit2, 1.132 linhas | `rhos-steam-rs` (steam-vent) | entrada própria no Hekate para comparar com a opção A (.NET): RAM, tempo até a biblioteca, login | grande |
| 4 | **Gerenciador do Android** (no lugar das ferramentas do Waydroid) | Python (~10 mil linhas, upstream) | `rhos android` (contêiner LXC, sessão, D-Bus, config) | Android liga mais rápido e o Python sai da RAM (a medir); o AOSP em si continua | médio/grande |
| 5 | Ferramentas do PC (`image/build.sh`, `sd.sh`, `pre.sh`, `boot/build-boot.sh`, `kernel/build*.sh`, `graphics/mesa/build-mesa-nx.sh`, `firmware/rhos-firmware-b.sh`, `tools/fetch-sources.sh`, `gen-third-party.sh`, `importar-legado.sh`, `build-host/*`, `build-a57/*`, `audio/verificar-ucm.sh`, `steam-deps.sh`, `device/teste-lse-emu.sh`, `image/gravar-cartao.ps1`) | bash/PowerShell | `cargo xtask` | organização e um só jeito de montar (não muda desempenho no Switch) | médio |

**O que NÃO vai para Rust, e por quê** (decisão registrada):

- **systemd** (~1,5 milhão de linhas C): coração do sistema (init, journald, logind, udev); não há substituto
  maduro em Rust e o ganho seria quase nenhum.
- **Mesa/NVK** (~3 milhões de linhas): driver Vulkan inteiro. A parte crítica para os jogos, o compilador de
  shaders **NAK, já é Rust**.
- **Kernel Linux**: já usamos Rust dentro dele (`CONFIG_ANDROID_BINDER_IPC_RUST=y`); driver novo nosso, quando
  precisar, nasce em Rust (Rust-for-Linux).
- **U-Boot e ATF**: pequenos, rodam uma vez por boot e são críticos para ligar; reescrever só traria risco.
- **AOSP** (o Android em si, dentro do Waydroid): não é reescrevível.

## Steam opção B (item 11)

Base: crate `steam-vent` 0.5 (MIT): conexão CM, logon por token (`Connection::access`), mensagens PICS e
todos os protobufs. Falta: **login por QR** (`Authentication.BeginAuthSessionViaQR` +
`PollAuthSessionStatus`), que precisa de funções internas do crate (`service_method_un_authenticated`
é `pub(crate)`). Caminho: patch pequeno no steam-vent (fork fixado por commit, `[patch]` no Cargo) que
expõe o login por QR, e o resto (licenças com token, PICS em lotes de 200, Cloud com backup) portado do
C# com os mesmos 33 testes. Medir contra a opção A: RAM em repouso (o .NET 8 pesa ~60-70 MB ❓ a medir),
tempo até a biblioteca, estabilidade do login.

## Como cada migração é aceita

1. os testes do componente antigo rodam contra o binário novo (mesmos casos, mesma saída);
2. clippy limpo, build aarch64 com 0 LSE sem guarda (`tools/build-a57/verificar-lse.sh`);
3. a imagem troca o script pelo binário numa branch; o script antigo continua no repositório;
4. confirmado no aparelho (coleta), o script sai.

### Build mais rápido (pedido do dono, 20/11/2026)
- `image/sd.sh`: o deploy do ostree no raiz.ext4 roda emulado (qemu, ~20 min na v8). O deploy só copia e confere
  arquivos, então pode rodar nativo no x86: ostree do host ou uma ferramenta própria em Rust (xtask) que extrai as
  camadas e monta o ostree. Meta: 2 a 3 minutos.
