# rhos-runtime (Runtime Manager)

Binário Rust pequeno (517 KB para aarch64) que orquestra o que pesa no Switch de 4 GB:

- **Android (Waydroid) sob demanda:** sobe o contêiner na slice `rhos-android.slice`, abre o app direto em tela cheia (`waydroid app launch`), **congela** pelo freezer do cgroup v2 (`cgroup.freeze`) e descongela na hora.
- **Steam só quando necessário:** cliente em modo console (Big Picture, `-gamepadui -720p`) na `rhos-jogo.slice`, com o ambiente de `services/steam-runtime/rhos-steam.env`.
- **Modo jogo:** congela o Android, aplica o perfil de energia do jogo pelo `rhos-power` (OC só se validado, ADR 0003), roda na `rhos-jogo.slice` e **restaura tudo ao sair, mesmo se o jogo falhar**.
- **Perfil por jogo** (`/etc/rhos/jogos/padrao.toml` + `<id>.toml`): rota nativo ARM64 → Box64 → Proton; Proton `arm64-a57` | `ge` | `experimental`; DXVK `sarek` | `dxvk`; VKD3D `2.3.1` | `atual` | `nenhum`; LSE-Emu só no processo; variáveis extras.
  - **Travas da plataforma** (detectadas no boot em `/run/rhos/plataforma.toml`; `/etc/rhos/plataforma.toml` tem a palavra final): com Vulkan >= 1.3 (trilha B, NVK) o padrão é o DXVK e o VKD3D do próprio Proton (ARM64X, nativos); com Vulkan < 1.3 (trilha A) eles viram DXVK-Sarek e VKD3D 2.3.1. ntsync só quando o kernel tem.

```toml
# /etc/rhos/jogos/hollow-knight.toml (exemplo)
nome = "Hollow Knight"
rota = "auto"
proton = "arm64-a57"
perfil_energia = "equilibrado"
[env]
DXVK_HUD = "fps"
```

```bash
cargo test --release                                            # 16 testes
cargo build --release --target aarch64-unknown-linux-gnu        # binário para o Switch (-C target-cpu=cortex-a57)
rhos-runtime jogo resolver hollow-knight windows                # mostra rota, energia e ambiente
rhos-runtime jogo jogar hollow-knight windows -- proton run HollowKnight.exe
rhos-runtime android abrir org.fdroid.fdroid
rhos-runtime status
```

Testado aqui: os 16 testes unitários (executor falso + cgroup simulado) e o binário aarch64 no qemu com `-cpu cortex-a57`. **Não testado no aparelho.**
