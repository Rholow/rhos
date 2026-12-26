#!/usr/bin/env bash
# Baixa os arquivos de teste de terceiros para tests/externos/ (fora do git; licença própria, não
# redistribuímos). Cada arquivo tem o sha256 conferido.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p externos
# O GitHub limita os pedidos (429) quando vários testes rodam ao mesmo tempo: o curl espera o que ele mandar e insiste.
INSISTIR=(--retry 8 --retry-max-time 600 --retry-connrefused --connect-timeout 30)
baixar() {  # url arquivo sha256
    local url=$1 arq=externos/$2 sha=$3
    if [ -f "$arq" ] && echo "$sha  $arq" | sha256sum -c --status 2>/dev/null; then return 0; fi
    curl -fsSL "${INSISTIR[@]}" -o "$arq.tmp" "$url"
    echo "$sha  $arq.tmp" | sha256sum -c --status || { echo "sha256 diferente: $arq" >&2; rm -f "$arq.tmp"; exit 1; }
    mv "$arq.tmp" "$arq"
}
# S4: o começo de cada arquivo de uma pasta do SingleStepTests (os arquivos inteiros têm gigabytes): baixa os
# primeiros N bytes de cada um (em paralelo) e confere um sha256 só, de todos juntos em ordem de nome.
baixar_comecos() {  # url_base pasta bytes sha256_total arquivo...
    local base=$1 dir=externos/$2 n=$3 sha=$4
    shift 4
    mkdir -p "$dir"
    local soma
    soma=$( (cd "$dir" && printf '%s\n' "$@" | LC_ALL=C sort | while read -r f; do if [ -f "$f" ]; then cat "$f"; fi; done) | sha256sum | cut -d' ' -f1)
    [ "$soma" = "$sha" ] && return 0
    # Baixa na pasta .novo, e só o que ainda falta a cada volta: um limite do GitHub no meio não perde o que já veio.
    local cfg volta falta novo=$dir/.novo
    cfg=$(mktemp)
    rm -rf "$novo"
    mkdir -p "$novo"
    for volta in 1 2 3 4 5 6; do
        : > "$cfg"
        falta=0
        for f in "$@"; do
            [ -f "$dir/$f.ok" ] && continue
            falta=$((falta + 1))
            printf 'url = "%s/%s"\nrange = 0-%s\noutput = "%s/%s"\n' "$base" "$f" $((n - 1)) "$novo" "$f" >> "$cfg"
        done
        [ "$falta" = 0 ] && break
        [ "$volta" = 1 ] || { echo "faltam $falta de $dir; tentando de novo" >&2; sleep $((volta * 15)); }
        if curl -fsS "${INSISTIR[@]}" --parallel --parallel-max 8 -K "$cfg"; then break; fi
        for f in "$@"; do if [ -s "$novo/$f" ]; then mv "$novo/$f" "$dir/$f"; : > "$dir/$f.ok"; fi; done
    done
    for f in "$@"; do if [ -s "$novo/$f" ]; then mv "$novo/$f" "$dir/$f"; fi; rm -f "$dir/$f.ok"; done
    rm -rf "$novo" "$cfg"
    soma=$( (cd "$dir" && printf '%s\n' "$@" | LC_ALL=C sort | while read -r f; do cat "$f"; done) | sha256sum | cut -d' ' -f1)
    [ "$soma" = "$sha" ] || { echo "sha256 diferente: $dir" >&2; exit 1; }
}
# Teste funcional do 6502 (Klaus Dormann, GPL-3.0): sucesso = laço em $3469, modo decimal ligado.
baixar https://raw.githubusercontent.com/Klaus2m5/6502_65C02_functional_tests/master/bin_files/6502_functional_test.bin \
    6502_functional_test.bin fa12bfc761e6f9057e4cc01a665a7b800ff01ae91f598af1e39a1201d01953fd
# ROMs de teste do NES (nes-test-roms, commit fixo; D-52): nestest (kevtris) e instr_test-v5 (blargg).
NTR=https://raw.githubusercontent.com/christopherpow/nes-test-roms/95d8f621ae55cee0d09b91519a8989ae0e64753b
baixar $NTR/other/nestest.nes nestest.nes f67d55fd6b3cf0bad1cc85f1df0d739c65b53e79cecb7fea8f77ec0eadab0004
baixar $NTR/other/nestest.log nestest.log 442c4dd5539c7e88b3fd73c7b732a7eadbd22b47c2cd9e58397ef147f64f6f8f
baixar $NTR/instr_test-v5/official_only.nes instr_official_only.nes 589b8835deb5cbc69618dac193a3dbd675540f7f2794e2d2a92e97beb8abc3cb
baixar $NTR/instr_test-v5/all_instrs.nes instr_all_instrs.nes 353870c157242e3d428ef7387109deaee0d2e158bdb432ab9aae4e657072c785
# Mappers (D-386): o contador de linhas do MMC3 (blargg) e código rodando na ExRAM do MMC5 (Quietust), do mesmo commit.
baixar $NTR/mmc3_test_2/rom_singles/1-clocking.nes mmc3_1_clocking.nes b06d8a97f0ca672be92c841d6af7d1e650696e86e9cc0cf6eeb90d67a6ab499b
baixar $NTR/mmc3_test_2/rom_singles/2-details.nes mmc3_2_details.nes e7af16c764b119e60effb7b1cfeec3dd8e2e657041283693cdbbeedb4081f1e3
baixar $NTR/mmc3_test_2/rom_singles/3-A12_clocking.nes mmc3_3_a12.nes b375f15b9f9d372c8084b9c50928be9e41a3ac48be831ce82d203c18891433ad
baixar $NTR/mmc3_test_2/rom_singles/5-MMC3.nes mmc3_5_mmc3.nes e0824123d60b83868dac1189b28250f8e10376a01be468a5a74aa59937cb32ca
baixar $NTR/exram/mmc5exram.nes mmc5exram.nes 8297cfb986a8393ffbd47549b120d16fac53c1bf96da4f26ceb9ff30ecca50d2
# 240p test suite do NES (Damian Yerrick, licença zlib; cópia do mesmo commit fixo): um programa de
# verdade com o código na ROM, para o teste do cache em disco (S3).
baixar $NTR/240pee/240pee.nes 240pee.nes 228a370b32daacec4c95927aa18243a57be2d45d1d038479ba9d4bb19d05985e
# SingleStepTests/r3000 (MIPS R3000A do PS1, gerados pelo interpretador do Ares; S4): um arquivo .json.bin por instrução.
R3K=https://raw.githubusercontent.com/SingleStepTests/r3000/main/v1
mkdir -p externos/r3000
baixar $R3K/ADD.json.bin r3000/ADD.json.bin e1e11f8d96e35c11e90503d328c3279772531e644c9352a72accf565738883bb
baixar $R3K/ADDI.json.bin r3000/ADDI.json.bin ca73e94efc9a69cc650fff3db2ce6fadd9dba053f8e99331ec54c8944314df8c
baixar $R3K/ADDIU.json.bin r3000/ADDIU.json.bin f04c6bc425ffa97cb952653af33c7568264ad37d4d6ecba5fde1beb67248ae69
baixar $R3K/ADDU.json.bin r3000/ADDU.json.bin f886d27d26f4b89a4de43f005a1d6bfdcd1e752501019329be26e059ff32bbcf
baixar $R3K/AND.json.bin r3000/AND.json.bin cc733a72a0359d6eba41bfcae66ff07752e1fe14a55244b251c457507201b684
baixar $R3K/ANDI.json.bin r3000/ANDI.json.bin 7f7ee0117d424deff5254e5d3660448d6634d983f67e5b3e5c39f927d94557e0
baixar $R3K/BEQ.json.bin r3000/BEQ.json.bin 8d2c47243e5abdf70c9711296b9dd5714f9baf031dc5332656f8f94e1d83e6e9
baixar $R3K/BGTZ.json.bin r3000/BGTZ.json.bin 0eef68875a743423f3f1d69fa2d09def0253a314686cedb4a10bc41bb59200db
baixar $R3K/BLEZ.json.bin r3000/BLEZ.json.bin d96d2a8d02a5b47c896b04381e2518735044fc8974a64cea5639ae2c4d011d34
baixar $R3K/BNE.json.bin r3000/BNE.json.bin 87db1fd744198957d0460cffcc6042762385a15c649238a7559ebc3a6117c9fb
baixar $R3K/BREAK.json.bin r3000/BREAK.json.bin a68e542f2aa83b0c91afe84645120c8da6ee85a669ad856d31cae88ef469c7f6
baixar $R3K/DIV.json.bin r3000/DIV.json.bin 74fb72c5141f40ab1f719d8f8d09969122be76449ef22059d8c878e62cfb911a
baixar $R3K/DIVU.json.bin r3000/DIVU.json.bin 4a5424058e4b64fa2de6fa535c570b3c592eb18c44282aaf4293c0ef6934e117
baixar $R3K/J.json.bin r3000/J.json.bin 383e5017e7cb256a34cb5214ee6f1ff6e3aa6f9321d763ba93126c50350588df
baixar $R3K/JAL.json.bin r3000/JAL.json.bin f37ec471892669d97dbfe82f056cb3d84b1618c612a2002868a788a060d54e59
baixar $R3K/JALR.json.bin r3000/JALR.json.bin 083241b8b142fb9a5fd638d7708c221c8f1c68587858e3e0a38db48878321d31
baixar $R3K/JR.json.bin r3000/JR.json.bin fd9cdbe12542a5dd9779489e17ad0c0631c632041cdd7c5f3a78329be75dd086
baixar $R3K/LB.json.bin r3000/LB.json.bin 799b12786b65a19ac2d1e6894e9da4573fa93e63f9027cbffcba6ac2d36d00f1
baixar $R3K/LBU.json.bin r3000/LBU.json.bin 3cdccffba21f099694529433a8e0b05d4c6e0345bbe0bec2ecc431657822571a
baixar $R3K/LH.json.bin r3000/LH.json.bin 5ddb427d20694bb2b7dd06e037b84f78e4643abb56aea7837e6a1b2fe76c74a4
baixar $R3K/LHU.json.bin r3000/LHU.json.bin a872c0596cb7ca2ada16986314c31b02159bcd55ee3f8502418e5cd94b66d85e
baixar $R3K/LUI.json.bin r3000/LUI.json.bin f8581db8f7a0459d76f4bfbec74753bf98adee1c4a0d2c295e463d167e9bf0d8
baixar $R3K/LW.json.bin r3000/LW.json.bin 08fe23b2d7393473223bde7f603d13b8ccc1b2522c26579af9149e2662d63579
baixar $R3K/LWL.json.bin r3000/LWL.json.bin c3aa34313dbf7e7900d76ac584fbd6d5b94a2bd588eb87f28110227be1019c71
baixar $R3K/LWR.json.bin r3000/LWR.json.bin 3dbb3fbc51ad3435d92c0310b5ebe18b5e3b1a845519efd28d18cbd03bf02d7c
baixar $R3K/MFHI.json.bin r3000/MFHI.json.bin 2163f6ac7ca87b4495a192351c106402e1ab86a328fef3a8ddce4b0eb1e216b7
baixar $R3K/MFLO.json.bin r3000/MFLO.json.bin 99f48e372ad46bb2dc872ad60611a3b463f933442c1dc06de72776cdb5ecee99
baixar $R3K/MTHI.json.bin r3000/MTHI.json.bin 13a79e92108bc6ad8f010aa5f0ef9725a9afde110edb14edbfc0d30a46c71b20
baixar $R3K/MTLO.json.bin r3000/MTLO.json.bin 6cb89401b3d9092cfe02b68763981ea310e248a582863c3b801b2a6f894c5027
baixar $R3K/MULT.json.bin r3000/MULT.json.bin 1b188cbd0ae6b22e37eea7f51fd03bd3fde9cd278435004c08bcfad31670f9b0
baixar $R3K/MULTU.json.bin r3000/MULTU.json.bin 9d0c841477c9055ed6a0d24c67982e3527ca8dcc2d00a0a73ffc84b49aec7422
baixar $R3K/NOR.json.bin r3000/NOR.json.bin 07abaf3f5d131006e728f945cf48143525a43ef811f1fa8cddc9f5bbdfea5d1d
baixar $R3K/OR.json.bin r3000/OR.json.bin f733b46d5da6ca7525dbcd45d8677b8eba2c0f1c2da6653519b8cb4819c3ee4c
baixar $R3K/ORI.json.bin r3000/ORI.json.bin 2f06466bc5a211e825c2a1381c6068a0b003e3e0454fc2538f65ceafee028241
baixar $R3K/SB.json.bin r3000/SB.json.bin f268c90722b9c7a1bb06333fca41843590678b83f65f7ceb5050454349fea431
baixar $R3K/SLL.json.bin r3000/SLL.json.bin 8dc42ee2733d62ec536c3da97d9617f7dadd375b91a290206b8d38a088afd9f2
baixar $R3K/SLLV.json.bin r3000/SLLV.json.bin 519e24dad0ef87cb1c205bb85b6b66c560e6f8599a9d84904c20f248206d1ef7
baixar $R3K/SLT.json.bin r3000/SLT.json.bin a1c3a00e4d4abf4c139f6d0c88ebbd202f702de6b657c74844550c772118fc3f
baixar $R3K/SLTI.json.bin r3000/SLTI.json.bin 1e6c8d1e6774e69a14698117e746afd93aae497e63fe47970631a2b9d0d57bf7
baixar $R3K/SLTIU.json.bin r3000/SLTIU.json.bin f8a782855b178a9d6e4281d4b9615cfcd28217e32930b29d22b3f1c2505ff521
baixar $R3K/SLTU.json.bin r3000/SLTU.json.bin 113b8add0240c945d26394c020e5c3ec523130e6ac43cc14d4c585c8362ccec8
baixar $R3K/SRA.json.bin r3000/SRA.json.bin 2f305bf73dd0fd2bd954f54fd68f7815b67a03d4aab05ef8b73fe7dcc01ad2c0
baixar $R3K/SRAV.json.bin r3000/SRAV.json.bin b263f5a5a8ac9f6d08df155be6b345274ae152cecc8b0b16bd9763ebedc27bac
baixar $R3K/SRL.json.bin r3000/SRL.json.bin 526ae4c7fbfa4e6c7c5b52181c9cf36852d3c41962fbf44b23012ff8d0c1569d
baixar $R3K/SRLV.json.bin r3000/SRLV.json.bin 5f047b35961eab0337b1eb129d12a08891ef35a99f29e6590ad5f9fc1bf46fe7
baixar $R3K/SUB.json.bin r3000/SUB.json.bin 2accef7c8dab34269414b723a448e4d6f277c4f663032d118dfeaad43d1804a8
baixar $R3K/SUBU.json.bin r3000/SUBU.json.bin e1fb5675b1d96d13e82f45d903b047f796eb35b6a56e9e25989fb2d3075f4ec5
baixar $R3K/SW.json.bin r3000/SW.json.bin a5f5fc771eca8fa04bec8465c2d353b978724c338f0179710bebcf614b8d031d
baixar $R3K/SWL.json.bin r3000/SWL.json.bin a25a07362d068417f29f6435f760b3a8e60d4167d423d2aa0bfe32496b7c579d
baixar $R3K/SWR.json.bin r3000/SWR.json.bin 7fac501a86b6e58e087aeb8545c5cd0f3dce4cf97c5d57ad7645fe324bbc213e
baixar $R3K/SYSCALL.json.bin r3000/SYSCALL.json.bin 5807b3ad215cac0787c5fd183d934236c041a01d47d92f25bae3735b2fdedcf2
baixar $R3K/XOR.json.bin r3000/XOR.json.bin ca47a3799b7169096e6b1181fb34ae26b6d43ecbcab36ff571565e6c4a625c4b
baixar $R3K/XORI.json.bin r3000/XORI.json.bin 96f05d9ccce7de4123298721f50097e33a6e8d5669a8c6ad8e8c5ab3e33f631c
# S4: jsmolka/gba-tests (MIT): ARM7TDMI (ARM e Thumb)
GBAT=https://raw.githubusercontent.com/jsmolka/gba-tests/master
mkdir -p externos/gba-tests
baixar $GBAT/arm/arm.gba gba-tests/arm.gba 77ee88662552bdc885c1080c0172ff119d54db791bd73b21808cf1ff1fe5b40e
baixar $GBAT/thumb/thumb.gba gba-tests/thumb.gba b5cb2291df4ab314b31c598acd9bff2ccfa0b38efff29daadfe97422ce369b67

# S4: SingleStepTests/65816 (WDC 65C816; os primeiros 25 KB de cada um dos 512 arquivos, ~50 testes cada)
L65=""
for i in $(seq 0 255); do L65="$L65 $(printf '%02x.e.json %02x.n.json' "$i" "$i")"; done
# shellcheck disable=SC2086
baixar_comecos https://raw.githubusercontent.com/SingleStepTests/65816/main/v1 65816 25000 \
    6dbf114e5119fb0b15dff74b1a3c013e67764ed28e13bff737891f23ffc8d33b $L65

# S4: SingleStepTests/z80 (Zilog Z80; os primeiros 16 KB de cada um dos 1.604 arquivos, ~10 testes cada; a lista
# está em dados/z80-arquivos.txt, com os espaços dos nomes como %20)
LZ80=$(cat dados/z80-arquivos.txt)
# shellcheck disable=SC2086
baixar_comecos https://raw.githubusercontent.com/SingleStepTests/z80/main/v1 z80 16000 \
    92db4bf6fd013b9ebc732e32f8d9bdacd363cbdbc8fcedaaffb38dee2046541b $LZ80

# S4: SingleStepTests/sm83 (Sharp SM83 do Game Boy; os primeiros 32 KB de cada um dos 500 arquivos, ~70 testes
# cada; lista em dados/sm83-arquivos.txt)
LSM83=$(cat dados/sm83-arquivos.txt)
# shellcheck disable=SC2086
baixar_comecos https://raw.githubusercontent.com/SingleStepTests/sm83/main/v1 sm83 32000 \
    03e1abaf6c4e0a6d5636fa3a1a0f2e7434835cfa8f889cecb3a82565997504f1 $LSM83

# S4: SingleStepTests/680x0 (Motorola 68000; os primeiros 48 KB de cada um dos 123 arquivos .json.gz, ~75 testes
# cada; lista em dados/680x0-arquivos.txt). O começo é descompactado aqui (o gzip avisa do fim cortado; o leitor
# de JSON do teste para no último teste inteiro).
L68K=$(cat dados/680x0-arquivos.txt)
# shellcheck disable=SC2086
baixar_comecos https://raw.githubusercontent.com/SingleStepTests/680x0/main/68000/v1 680x0 48000 \
    c449f4f03fe31f5f3c3fac4733683c8a3a89d3d58e79a064cdad4ddbcd22cb0b $L68K
for f in $L68K; do
    j=externos/680x0/${f%.gz}
    [ -s "$j" ] || { gzip -dc "externos/680x0/$f" 2>/dev/null > "$j" || true; }
done

# S4b: Game Boy e Color. dmg-acid2 e cgb-acid2 (mattcurrie, MIT), ROMs de teste do blargg (retrio/gb-test-roms,
# distribuídas para teste, como as do NES; D-52), 240p test suite (pinobatch, GPL-2.0) e µCity (AntonioND, GPL-3.0).
mkdir -p externos/gb
baixar https://github.com/mattcurrie/dmg-acid2/releases/download/v1.0/dmg-acid2.gb gb/dmg-acid2.gb 464e14b7d42e7feea0b7ede42be7071dc88913f75b9ffa444299424b63d1dff1
baixar https://github.com/mattcurrie/cgb-acid2/releases/download/v1.1/cgb-acid2.gbc gb/cgb-acid2.gbc 197fb0bcec544f0400527fc707e0a94f55435974986e6986b424ace5de81720e
GBB=https://raw.githubusercontent.com/retrio/gb-test-roms/master
baixar $GBB/cpu_instrs/cpu_instrs.gb gb/cpu_instrs.gb 8c5e12f41e0ba5bbca796944f92ffe6de28809198682c4332e38d1b3cf56fcf2
baixar $GBB/instr_timing/instr_timing.gb gb/instr_timing.gb 646067b3d6c79fda810e9c3f1cb7c0efd5abb0a7ac06437c54e65720c15d9925
baixar $GBB/mem_timing-2/mem_timing.gb gb/mem_timing.gb ab9daf4c51f417c468ad0a61dab66872cf8b5a50e6eb08d989b581d15f3cf461
baixar $GBB/halt_bug.gb gb/halt_bug.gb ddebfb81f992132954a5580e16cfb97346a4e061c762634d7701328e23fea7c6
baixar $GBB/interrupt_time/interrupt_time.gb gb/interrupt_time.gb 1a8f8f3bc609a92a5838214c00906c81e7cc77b3b9a63be5a1ec6d513f234929
baixar $GBB/dmg_sound/dmg_sound.gb gb/dmg_sound.gb c34e740664eb14b42c39750434e3e105fc92d774a98fb671594a48e972401630
baixar $GBB/cgb_sound/cgb_sound.gb gb/cgb_sound.gb de2101eb718a2bf5f778df76e73a63f4598d9b471559f9a85adc26efa692053b
baixar https://github.com/pinobatch/240p-test-mini/releases/download/v0.23/gb240p.gb gb/gb240p.gb 733eb6e7ec0719752ddd5fcda4e715c2f2e20f4ac4bc971c4bd1d49272f9bb04
baixar https://github.com/AntonioND/ucity/releases/download/v1.3/ucity.gbc gb/ucity.gbc 9422ee2ca7b7ea1d46b58b2a429fff3f354dfd3e732dee1e7ae6220f148ce6e0

# S4b: Mega Drive, Master System e Game Gear. Exemplos prontos do SGDK (Stephane-D, MIT), SMS Test Suite (sverx,
# distribuído para teste, sem licença escrita) e GG Test Suite (do mesmo autor, no repositório anisse/gears, MIT).
mkdir -p externos/sega
SGDK=https://raw.githubusercontent.com/Stephane-D/SGDK/d63c5bd24088bf4ef0cdb8ff371e0399ad6023fb
baixar $SGDK/sample/fx/hilight-shadow/out/release/rom.bin sega/sombra-brilho.md b1fc91c8ff555e9b8ad76e9d9a3e4b44b52e9be11616bea05156f0027d3a60f9
baixar $SGDK/sample/fx/h-int/wobble/out/release/rom.bin sega/onda.md 269764722d0f7dbdee556a48cf53969c4bf6d43c25b7c0caf204d6f7f48dc0ca
baixar $SGDK/sample/fx/h-int/scaling/out/release/rom.bin sega/escala.md 5c741fdf926846a303b1f4c0a5ec4aabc18dda1a2041b4a502d405184df713fe
baixar $SGDK/sample/fx/scroll/linescroll/out/release/rom.bin sega/rolagem-linha.md 6c5db4f5b5913029ff09f680648f7b7538d23bda27562d8fa19984a382b6b5da
baixar $SGDK/sample/demo/starfield-donut/out/release/rom.bin sega/estrelas.md 564d50968a388c87fece96940c6dd142c31bb14f8445e86f390ae181e2c3ff1a
baixar $SGDK/sample/bitmap/cube-3D/out/release/rom.bin sega/cubo.md 6f87e1d0d6b4826c6f553296d62d35b8a3db6c4a83fd870c86365ba4ec3c4527
baixar $SGDK/project/template/out/rom.bin sega/sgdk.md 9615e04c72d6ae4af9fee17f8e61d93e4d0ce52cbeb8b141951b70bb1c513521
baixar https://github.com/sverx/SMSTestSuite/releases/download/v0.36/SMSTestSuite.sms sega/SMSTestSuite.sms 4b4a81fb60732f9f3cc81fd029120e0bc2df0db39c6aabc08a5c65009e186b4e
baixar https://raw.githubusercontent.com/anisse/gears/0d576c35e225b369d053f2789bd4172716a4771f/web/resources/GGTestSuite.gg sega/GGTestSuite.gg d297a6f424127546002561ae19ddd590fdfb425fff7c6baeef5a316fc85aae8c

# S4b: Game Boy Advance. Mais do gba-tests (paleta, texto, memória, BIOS e saves), 240p Test Suite (pinobatch,
# GPL-2.0) e µCity Advance (AntonioND, código GPL-3.0; jogo livre com som por DMA).
mkdir -p externos/gba
GBAF=https://raw.githubusercontent.com/jsmolka/gba-tests/a7113b67e63f83a9b321696ddd7042ccfad6c881
baixar $GBAF/ppu/shades.gba gba-tests/shades.gba 127ce348f17e4d5fd8a0821a7af757eda6109c66c9f7b8f7d1e0fa31831b407d
baixar $GBAF/ppu/stripes.gba gba-tests/stripes.gba 80d6cc05b5f289b9a2392621fc245270f08e9f0d77fd33982120cef240f5a504
baixar $GBAF/ppu/hello.gba gba-tests/hello.gba 38aed48b67bc0f701e8aa222b0c3334bd306bd29888707bb7224d81f5576c264
baixar $GBAF/memory/memory.gba gba-tests/memory.gba 21024fb6aae6343f5f0466dd54e3149de1fbeb23f78e7d85a015c983684d2f87
baixar $GBAF/bios/bios.gba gba-tests/bios.gba 9d7b369fa1aa661ff03692b3d79c6f644b623d72983d0fc890e6d87a0409a3c9
baixar $GBAF/save/flash64.gba gba-tests/flash64.gba 7e2aa32e943aedde88bd750eadcdbf55152d3a1ec61385011b7f15cd85b07c02
baixar $GBAF/save/flash128.gba gba-tests/flash128.gba 9ac50e51d3ce4209dbdf85e472e70c067d5827e9af1bb3e707f6bd9059d5f0c6
baixar $GBAF/save/none.gba gba-tests/none.gba edb34ba6590d070c8a50cf0f3566b1e3cc679377b978224ff1b872d27f2b1630
baixar https://github.com/pinobatch/240p-test-mini/releases/download/v0.23/240pee_mb.gba gba/240pee_mb.gba 47844f7140738a06f8f3bc09780da3ab095539a250b870f614feed561d9d6f34
baixar https://github.com/AntonioND/ucity-advance/releases/download/v1.0.1/ucity-advance-v1.0.1.gba gba/ucity-advance.gba c94413b46c45af5d4ba050f69a53db0df7a4bd5f58b13e347f64f8eed03cff7a

# S4b: PlayStation. ps1-tests (JaCzekanski, MIT: GPU, MDEC, DMA, SPU, com capturas do console), 240p Test Suite
# (Filip Aláč, GPL-2.0, imagem de CD) e a OpenBIOS (nugget/PCSX-Redux, MIT) compilada pelo Libreboot: é uma BIOS livre,
# só para os testes; a de verdade é do dono e nunca passa por aqui (D-84).
mkdir -p externos/ps1/bios
desempacotar() {  # zip pasta
    [ "$2" -nt "$1" ] && return 0
    rm -rf "$2"
    mkdir -p "$2"
    unzip -qo "$1" -d "$2"
    touch "$2"
}
baixar https://github.com/JaCzekanski/ps1-tests/releases/download/build-98/tests.zip ps1/tests.zip 43de48261b9fc0e7185ae235138d5ffa1833c4131319cd626ad6fd9814b7b6bc
baixar https://github.com/filipalac/240pTestSuite-PS1/releases/download/19122020/240pTestSuitePS1-EMU.zip ps1/240p.zip 63f64dcd61bd35d277f9164d17563afc2de8e1adcd316a8e0a45ea753bfbf542
desempacotar externos/ps1/tests.zip externos/ps1/tests
desempacotar externos/ps1/240p.zip externos/ps1/240p
OB=57253fe00a1b2148e61da9955d0f327e21400ae84324e27c09a15c26252710ca
for m in https://mirrors.mit.edu/libreboot https://www.mirrorservice.org/sites/libreboot.org/release https://mirror.math.princeton.edu/pub/libreboot; do
    (baixar $m/stable/20241206/roms/playstation/openbios.bin ps1/bios/openbios.bin $OB) && break
done
[ -f externos/ps1/bios/openbios.bin ] || { echo "a OpenBIOS não baixou" >&2; exit 1; }

# S5: programas de teste do PSP com a saída de um PSP de verdade (hrydgard/pspautotests; sem licença escrita: só para
# testar, nunca redistribuído). O número do commit do git já confere o conteúdo.
clonar() {  # url commit pasta
    [ "$(git -C "externos/$3" rev-parse HEAD 2>/dev/null)" = "$2" ] && return 0
    rm -rf "externos/$3"
    git init -q "externos/$3"
    git -C "externos/$3" fetch -q --depth 1 "$1" "$2"
    git -C "externos/$3" -c advice.detachedHead=false checkout -q FETCH_HEAD
    [ "$(git -C "externos/$3" rev-parse HEAD)" = "$2" ] || { echo "commit diferente: $3" >&2; exit 1; }
}
clonar https://github.com/hrydgard/pspautotests 49ed32cd5890d3817d18d253fa7ea95b7faa8279 pspautotests
# SH-4 e SH-2: 231 instruções, 500 casos cada
clonar https://github.com/SingleStepTests/sh4 48975cb1a9569abb5a0cba587013ea54edf79100 sh4
# S6: programas de teste do PS2 já compilados, com a saída de um console de verdade (unknownbrackets/ps2autotests, ISC).
clonar https://github.com/unknownbrackets/ps2autotests 97469ffbed8631277b94e28d01dabd702aa97ef3 ps2autotests

# Prompt 5 da v0.3: programas de teste do N64 (PeterLemon/N64, domínio público, Unlicense). Só os da lista dados/n64.txt: o
# repositório inteiro tem quase 1 GB. O número do commit confere o conteúdo.
clonar_parte() {  # url commit pasta, com a lista de arquivos na entrada
    local lista; lista=$(cat)
    local marca; marca="$2 $(printf '%s' "$lista" | sha256sum)"
    [ "$(cat "externos/$3/.git/rhemu-parte" 2>/dev/null)" = "$marca" ] && return 0
    rm -rf "externos/$3"
    git init -q "externos/$3"
    git -C "externos/$3" config core.sparseCheckout true
    printf '%s\n' "$lista" | sed 's/[][*?!#\\]/\\&/g; s|^|/|' > "externos/$3/.git/info/sparse-checkout"
    git -C "externos/$3" remote add origin "$1"
    git -C "externos/$3" fetch -q --depth 1 --filter=blob:none origin "$2"
    git -C "externos/$3" -c advice.detachedHead=false checkout -q FETCH_HEAD
    [ "$(git -C "externos/$3" rev-parse HEAD)" = "$2" ] || { echo "commit diferente: $3" >&2; exit 1; }
    printf '%s' "$marca" > "externos/$3/.git/rhemu-parte"
}
grep -v '^#' dados/n64.txt | cut -d' ' -f4- | clonar_parte https://github.com/PeterLemon/N64 7085543e4a19d8c539fc9e0a4d2869e788b4ed4b n64

# Prompt 9B: programas de teste do SNES (PeterLemon/SNES, domínio público como o do N64). Só os da lista dados/snes.txt.
grep -v '^#' dados/snes.txt | cut -d' ' -f4- | clonar_parte https://github.com/PeterLemon/SNES 350b394e86ec5d62f600b5cbf64cdce3721bb6ef snes

# D-386: Holy Mapperel (Damian Yerrick, licença zlib), que confere cada banco de 17 mappers. Vem só em código: monta aqui
# com o cc65 e o Pillow. Sem eles, o teste roda com as outras ROMs.
clonar https://github.com/pinobatch/holy-mapperel 4e48b59432b5f1d3c011ac830e40ddf7ed5bbc61 mapperel-fonte
if [ ! -f externos/mapperel/.ok ]; then
    if command -v ca65 > /dev/null && python3 -c 'import PIL' 2>/dev/null; then
        (cd externos/mapperel-fonte && mkdir -p obj/nes testroms && make mapperel-primary.nes && cd tools && python3 make_roms.py) > /dev/null
        rm -rf externos/mapperel
        mkdir -p externos/mapperel
        cp externos/mapperel-fonte/testroms/*.nes externos/mapperel/
        : > externos/mapperel/.ok
    else
        echo "Holy Mapperel: faltam o cc65 e o python3-pil (só ele fica de fora)" >&2
    fi
fi

echo "externos ok"
