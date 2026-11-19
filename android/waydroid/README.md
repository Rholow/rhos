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
