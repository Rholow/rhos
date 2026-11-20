# Android (Waydroid) no RhOS

## Imagem (ADR 0005)

`rhos-waydroid-imagem` instala a **LineageOS 20 GAPPS** (Android 13, arm64, vendor MAINLINE) dos canais OTA oficiais do Waydroid.

- Confere o SHA-256 que o próprio canal publica.
- Fixa a escolha em `/etc/rhos/waydroid-imagem.conf`.
- Instala em `/var/lib/rhos/waydroid-extra/images` (o `/etc/waydroid-extra` é um link para lá: o `/etc` da imagem bootc é copiado a cada atualização). Com as imagens ali, o `waydroid init` desliga o OTA automático.

```bash
rhos-waydroid-imagem instalar      # 1ª vez (no aparelho, com rede)
rhos-waydroid-imagem atualizar     # pega a mais nova da LineageOS 20 e fixa ela
rhos-waydroid-imagem restaurar     # rollback para a anterior
rhos-waydroid-imagem android-id    # ID para registrar o aparelho no Google (Play Store), uma vez
```

Teste sem rede: `tools/tests/test-waydroid-imagem.sh` (canais falsos `file://`). Não foi baixada na nuvem: o `ota.waydro.id` está bloqueado aqui (pendência 3.14).

## Integrado, não "um Android inteiro"

O `rhos-waydroid-gpu` grava `persist.waydroid.multi_windows=true` antes de o contêiner subir. ✅ No código do Waydroid (`app_manager.py`):
- com `false`, o Android aparece inteiro numa janela só, com a tela inicial e a barra de navegação;
- com `true`, **cada app vira uma janela própria em tela cheia** (`immersive.full`), sem a tela inicial do Android.

O `rhos-runtime android abrir <pacote>` abre só o app. Ao fechar, a janela some e a interface do RhOS volta. A volta pela tecla Home (congelar o Android e mostrar a Biblioteca) depende do compositor da interface (decisão P0.2).

# GPU do Android (Waydroid) no RhOS

`rhos-waydroid-gpu` ajusta o `/var/lib/waydroid/waydroid.cfg` **antes** de o contêiner subir.
O `rhos-runtime android iniciar` chama ele sozinho (descongelar não reconfigura).

| Trilha | O que fica configurado | Resultado |
|---|---|---|
| **B** (linux-nx + nouveau) | `drm_device` = render node do **nouveau** (achado por `DRIVER=nouveau` no sysfs); gralloc `minigbm_gbm_mesa`; EGL `mesa`; Vulkan `nouveau` se existir o overlay NVK, senão `lvp` | OpenGL ES na GPU com a **imagem oficial do Waydroid** (ela já traz o gallium nouveau) |
| **Principal** (L4S 4.9 + NVIDIA) | gralloc `default`; EGL `swiftshader`; sem Vulkan; `drm_device` removido | Android em software, de forma **explícita** (sem tela preta) |

Por que fixar o render node: o Waydroid 1.6.3 escolhe o primeiro render node "não nvidia".
No Switch com o kernel novo ele pode ser o do **tegra-drm** (só tela), e a imagem do Waydroid não tem o driver gallium "tegra": cairia em software sem avisar.

## Uso

```bash
rhos-waydroid-gpu --status       # trilha, Vulkan e render node detectados
rhos-waydroid-gpu --dry-run      # mostra o que mudaria
rhos-waydroid-gpu                # aplica (backup em waydroid.cfg.rhos-original)
rhos-waydroid-gpu --restaurar    # rollback
```

Um `waydroid.cfg` malformado é recusado (saída 1) e fica intocado.
Teste fora do aparelho: `tools/tests/test-waydroid-gpu.sh` (sysfs e Waydroid simulados).

## Vulkan acelerado no Android (NVK)

Depende de uma Mesa bionic no overlay `overlay/vendor/lib64/hw/vulkan.nouveau.so` (pendência 2.4). Até lá: lavapipe.

## Loja

A ponte Play Store / Aurora / F-Droid fica em `services/app-center` (`rhos-loja instalar|abrir|buscar-na-loja|instalados`).
