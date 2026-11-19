# Plataforma: o que o rhos-runtime precisa saber

- `rhos-plataforma` (+ `rhos-plataforma.service`): no boot, grava `/run/rhos/plataforma.toml` com a trilha (A/B), a maior versão de Vulkan entre as GPUs reais (`vulkaninfo --summary`) e o ntsync. O `rhos-runtime` lê esse arquivo; `/etc/rhos/plataforma.toml` tem a palavra final (ajuste manual).
- `90-rhos-nvk.conf` → `/usr/lib/environment.d/`: liga `NVK_I_WANT_A_BROKEN_VULKAN_DRIVER=1`. ✅ Lido no código da Mesa 26.2.6 com os patches do L4S: sem isso, o NVK recusa o GM20B (Tegra) e a trilha B fica sem Vulkan.

**O que se espera na B** (✅ do código; ❓ no aparelho):
- o NVK expõe **Vulkan 1.3** no GM20B (Maxwell B); o 1.4 só existe a partir de Turing;
- o `rhos-runtime` usa então o **DXVK e o VKD3D do próprio Proton**. São ARM64X (nativos no A57) e pedem Vulkan 1.3. Todos os recursos que o DXVK 3.1.1 marca como obrigatórios existem no NVK para Maxwell B.

Teste fora do aparelho: `tools/tests/test-rhos-plataforma.sh`.
