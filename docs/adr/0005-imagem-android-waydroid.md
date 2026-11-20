# ADR 0005: imagem Android = LineageOS 20 GAPPS do Waydroid (só como motor dos apps)

- **Status:** substituída em 2026-11-20: o dono quer APKs nativos, sem Android por baixo ("só nativo"); os apps rodam pelo ATL (`rhos apk`, `image/atl.sh`) e o Waydroid saiu da imagem.
- **Data:** 2026-11-19
- **Decisão de:** dono do projeto (Rholow): "pode implementar o waydroid mesmo", depois da comparação LineageOS do Waydroid × AOSP próprio.

## Contexto

O RhOS precisa rodar APK nativo com Play Store ("Entrar com Google, 1 vez"), F-Droid e Aurora, e jogos Android com GPU (trilha B).
O pedido "sem LineageOS" vale para a **base do sistema**, que é Fedora bootc + linux-nx. Dentro do contêiner, a imagem é só o motor dos apps: o usuário vê a interface do RhOS e o app em tela cheia.

## Decisão

1. **Imagem:** LineageOS **20** (Android 13), versão **GAPPS**, arm64, com vendor **MAINLINE** (kernel linux-nx). Vem dos canais OTA oficiais do Waydroid.
2. **Instalação:** `android/waydroid/rhos-waydroid-imagem`.
   - Confere cada zip pelo SHA-256 que o próprio canal publica (o mesmo que o `waydroid init` confere).
   - Grava a escolha em `/etc/rhos/waydroid-imagem.conf`: reinstalar traz a mesma imagem.
   - Instala em `/etc/waydroid-extra/images` (imagens pré-instaladas). Assim o `waydroid init` **desliga o OTA automático** e nada muda sem passar pelo RhOS.
3. **O que é do RhOS entra pelo overlay** do Waydroid, sem recompilar a imagem: GPU (`rhos-waydroid-gpu`), Mesa para Android (pendência 2.4) e ajustes de vídeo.
4. **Nunca no Git:** a imagem é proprietária (GApps).

## Por que não um AOSP próprio

Não destrava nada do que foi pedido e custa muito mais:
- build de centenas de GB;
- porte dos patches do Waydroid;
- integração do Google Play à mão;
- atualizações de segurança por nossa conta.

A GPU (nouveau + minigbm) ✅ já está na imagem oficial. Dá para trocar no futuro sem mexer no resto.

## Consequências

- (+) Play Store, F-Droid e Aurora no mesmo Android; GPU na trilha B; atualização controlada pelo RhOS (`rhos-waydroid-imagem atualizar`).
- (−) A GAPPS pede o registro do aparelho no Google uma vez (`rhos-waydroid-imagem android-id` mostra o ID para a página "uncertified device").
- (−) Play Integrity forte, alguns apps de banco e anti-cheat não funcionam (limitação externa, `android-gpu.md` seção 4).
- (−) Se o canal parar de oferecer a LineageOS 20, a ferramenta recusa e avisa; aí este ADR precisa ser revisto.

## Rollback

`rhos-waydroid-imagem restaurar` volta à imagem anterior e à fixação dela. Para trocar de imagem, apagar `/etc/rhos/waydroid-imagem.conf` e rodar `instalar`.
