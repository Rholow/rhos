# Vídeo (YouTube e afins) na trilha B

> Pesquisa de 2026-11-19. Pedido do dono: "preciso que funcione o vídeo (YouTube e afins... além de jogos Android)".
> ✅ confirmado (fonte primária / código lido) · 🟡 hipótese · ❓ a medir no aparelho

## 1. Onde estamos

| Peça | Estado na B (linux-nx 7.4) |
|---|---|
| Driver NVDEC no kernel (`drivers/gpu/drm/tegra/nvdec.c`, compatível `nvidia,tegra210-nvdec`) | ✅ compilado no nosso kernel |
| Nó NVDEC no device tree do Switch | ❌ **desligado de propósito** em `tegra210b01-nx.dtsi` (`status = "disabled"`) ✅ lido no código |
| Firmware `nvidia/tegra210/nvdec.bin` | ✅ **está no linux-firmware** (versão l4t-r32.7.6, redistribuível) e entra pelo `firmware/rhos-firmware-b.sh` com hash |
| Programa que use o NVDEC pela UAPI do TegraDRM (mainline) | ❌ nada pronto para uso |
| Decodificação em software (CPU) | ✅ funciona (FFmpeg/dav1d/libvpx), limitada pelos 4 núcleos A57 ❓ |

O chip do X1 decodifica H.264, HEVC, VP8 e VP9 por hardware. **Não decodifica AV1** ✅ (só gerações posteriores do NVDEC têm AV1).
O YouTube usa AV1, VP9 e H.264: no RhOS ele precisa ser levado a VP9 ou H.264.

## 2. O que existe para aproveitar

| Projeto | O que faz | Kernel que usa | Licença |
|---|---|---|---|
| **FFmpeg `nvtegra`** (averne, `github.com/averne/FFmpeg` branch `nvtegra`, commit `caeec83b791b`, out/2024) | backend de hardware completo para o NVDEC/VIC do X1: H.264, HEVC, VP8, **VP9**, MPEG-1/2/4, VC-1, MJPEG. Feito para o Horizon (homebrew do Switch) e o L4T. O autor publicou benchmarks acima do `nvv4l2` da NVIDIA (ex.: HEVC 10 bits 1080p: 402 × 229 fps) | ✅ código lido: no Linux abre `/dev/nvmap` e `/dev/nvhost-*`, que **só existem no kernel 4.9 (trilha A)** | GPL |
| **vaapi-tegra-driver** (Mikko Perttunen, da NVIDIA, autor do driver `nvdec` do mainline; `github.com/cyndis/vaapi-tegra-driver`, commit `49a56d392a21`, jul/2021) | VA-API pelo NVDEC usando a **UAPI do TegraDRM do mainline**; suporta T210 | ✅ mainline (UAPI v8, a que entrou no 5.15) | MIT |

O vaapi-tegra-driver é experimental e só tem MPEG-2 e H.264 (com problemas conhecidos), mas mostra **como falar com o NVDEC no kernel novo**. O FFmpeg nvtegra tem os codecs, mas fala a interface do kernel antigo.

## 3. Plano

### V0: vídeo em software, bem feito (agora)
1. **YouTube sem AV1:** no player do RhOS (mpv + yt-dlp), escolher `vp9` ou `avc1` até 1080p e nunca `av01`. No navegador, desligar AV1 (estilo h264ify).
2. **Modo vídeo** no `rhos-runtime`: perfil de energia dentro do teto validado durante a reprodução, voltando ao normal no fim.
3. **Android (app do YouTube no Waydroid):** os decodificadores do Android são em software. Limitar AV1/VP9 a 720p nos `media_codecs` do overlay, para o app escolher uma resolução que o A57 aguente 🟡.
4. ❓ Medir no aparelho até onde vai: 720p e 1080p, H.264 × VP9, perfil Nintendo × Desempenho.

### V1: vídeo por hardware na B
1. **Kernel:** patch no DT ligando o `nvdec@54480000` (hoje `disabled`). Compila na nuvem; boot no aparelho ❓.
2. **Firmware:** ✅ resolvido: o `nvidia/tegra210/nvdec.bin` do linux-firmware entra pelo `firmware/rhos-firmware-b.sh`. ❓ Se carrega no Mariko com o driver mainline (o driver foi testado no T186).
3. **FFmpeg nvtegra portado para a UAPI do TegraDRM:** trocar a camada de memória e de envio (`nvmap` + canais `nvhost`) pela do TegraDRM (`GEM`, `CHANNEL_OPEN/MAP/SUBMIT`, syncpoints), usando o vaapi-tegra-driver como referência. Os decodificadores por codec ficam iguais. Compila e roda nos testes da nuvem; decodificação só no aparelho.
4. **Player:** mpv com `--hwdec=nvtegra` + yt-dlp, aberto em tela cheia pela interface console (bloco "YouTube/Vídeo").
5. Depois: VA-API a partir disso (navegador com hardware) e, se der, um Codec2 para o Android.

### Patentes e codecs (👤 decisão)
O Fedora tira os decodificadores H.264/HEVC do `ffmpeg-free` por causa de patentes. Para H.264/HEVC (em software ou no NVDEC), o RhOS precisa de um FFmpeg próprio (o nvtegra já é um build próprio) ou do RPM Fusion. Isso é decisão sua; VP9 não tem esse problema.

## 4. E na trilha A?

Na A, o FFmpeg nvtegra deve funcionar sem porte, porque usa a interface do kernel 4.9 🟡. A A também tem o vídeo da NVIDIA (gstreamer `nvv4l2`). Mas a A não tem GPU no Android, então não resolve os jogos Android: o caminho certo continua sendo a B com a V1.

## 5. Jogos Android

- ✅ OpenGL ES na GPU com `rhos-waydroid-gpu` (B).
- ❌ Vulkan acelerado no Android: Mesa NDK (pendência 2.4, 🖥️).
- ❌ Joy-Con como controle dentro do Android (pendência 4.9).
- 🟡 Jogos só de 32 bits: o A57 roda AArch32; conferir as bibliotecas `armeabi-v7a` na imagem.
- ❓ FPS: medir.

## Fontes (acessadas em 2026-11-19)

- FFmpeg nvtegra, série de patches: https://ffmpeg.org/pipermail/ffmpeg-devel/2024-May/328549.html
- Código: https://github.com/averne/FFmpeg/tree/nvtegra (`libavutil/nvtegra.c`, lido)
- vaapi-tegra-driver: https://github.com/cyndis/vaapi-tegra-driver
- Driver NVDEC do mainline (série original): https://lists.freedesktop.org/archives/dri-devel/2021-February/297472.html
- Device tree do nosso kernel: `arch/arm64/boot/dts/nvidia/tegra210b01-nx.dtsi` (linux-nx `07e0c419b9f5`)
