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
