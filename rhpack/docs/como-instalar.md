# Como instalar — RH Pack v0.1

A instalação completa (backup, espaço, FAT32, cópia do pack) está no `LEIA-ME.txt` da raiz
do zip. Este arquivo explica o que muda com o RH Boot e como voltar ao hekate oficial.
O RH Launcher (menu de homebrew) e o app fixo estão em `instalacao.md`.

## O que o RH Boot é no microSD

O modchip carrega o arquivo **`payload.bin`** da raiz do microSD. No RH Pack esse arquivo é o
**RH Boot**, um fork do hekate. O hekate oficial, idêntico ao da página
github.com/CTCaer/hekate, vai junto como reserva:

| Arquivo no microSD | O que é |
|---|---|
| `payload.bin` | RH Boot (o que o modchip abre) |
| `bootloader/update.bin` | cópia do RH Boot (o hekate usa para se atualizar) |
| `bootloader/sys/nyx.bin`, `libsys_lp0.bso`, `libsys_minerva.bso` | partes do RH Boot |
| `bootloader/payloads/hekate_oficial.bin` | **hekate oficial, reserva** |
| `bootloader/sys/res.pak`, `thk.bin`, `emummc.kipm`, `l4t/`, `bootloader/res/` | do zip oficial do hekate |

O RH Boot é o hekate 6.5.6 com o menu do RH Pack: NAND original, Criar emuNAND (ou Entrar na emuNAND),
Usar padrão e Avançado. O menu está explicado na parte 4 do `LEIA-ME.txt`.

## Se o RH Boot não abrir: voltar para o hekate oficial (só copiando arquivos)

Sinais de problema: tela preta depois do logo, o console reinicia em loop ou aparece uma tela
de erro em vez do menu.

1. Desligue o console. Se ele não desligar, segure o botão POWER por 15 segundos.
2. Tire o microSD e coloque num leitor de cartão (no computador ou no celular).
3. Na raiz do microSD, **renomeie** `payload.bin` para `payload-rhboot.bin`. Assim ele fica
   guardado para quando o problema for resolvido.
4. **Copie** `bootloader/payloads/hekate_oficial.bin` para a raiz do microSD e **renomeie a
   cópia** para `payload.bin`. Deixe o original na pasta `payloads`.
5. Ejete o microSD com segurança, coloque no console e ligue.

Isso troca só o programa que o modchip abre. A emuNAND (`emuMMC/`), os backups (`backup/`),
o `bootloader/hekate_ipl.ini` e o resto do pack não mudam.

### Se o hekate oficial abrir mas o Nyx (a tela com toque) der erro

O hekate oficial usa o `bootloader/sys/nyx.bin` que estiver no cartão, e no RH Pack esse é o
do RH Boot. Para voltar tudo ao oficial:

1. Abra **github.com/CTCaer/hekate/releases** (a página original) e baixe o zip
   `hekate_ctcaer_<versão>_Nyx_<versão>.zip` da mesma versão do pack. Hoje é a v6.5.6; a versão
   está em `rhpack/apps/rhboot/UPSTREAM.txt` e a do hekate oficial em `rhpack/terceiros.lock`.
2. Extraia o zip.
3. Copie a pasta **`bootloader`** do zip para a raiz do microSD e aceite substituir os
   arquivos. O zip oficial não tem `hekate_ipl.ini`, então a sua configuração continua.
4. Renomeie o `hekate_ctcaer_<versão>.bin` do zip para `payload.bin` e copie para a raiz do
   microSD, substituindo o que estiver lá.

### Voltar para o RH Boot depois

Faça o caminho contrário: apague o `payload.bin` oficial da raiz e renomeie
`payload-rhboot.bin` de volta para `payload.bin`. Se você copiou a pasta `bootloader` do zip
oficial, copie de novo a pasta `bootloader` do RH-Pack-v0.1.zip por cima.

### Não faça

- Não apague `emuMMC/` nem `backup/`: são a emuNAND e os backups da NAND.
- Não formate o cartão para "consertar" o boot. O problema está só no `payload.bin`.
- Não baixe o hekate de outros sites. Use só github.com/CTCaer/hekate.
