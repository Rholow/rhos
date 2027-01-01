#!/usr/bin/env bash
# Medição de desempenho do RH-Emu (Prompt 9B, item 1; D-175). Só programas de teste livres (tests/baixar-externos.sh),
# nunca jogos comerciais, BIOS de fábrica ou chaves.
#
#   tools/medir-desempenho.sh [opções]
#     --pc <rhemu-headless>        headless do PC (padrão: build/rhemu-headless)
#     --arm64 <rhemu-headless>     headless ARM64 (-mcpu=cortex-a57); com ele, conta as instruções pelo qemu
#     --qemu <qemu-aarch64>        qemu com plugins (padrão: qemu-aarch64 do PATH)
#     --plugin <libinsn.so>        plugin "insn" do qemu (tests/tcg/plugins/libinsn.so)
#     --quadros <n>                quadros por programa (padrão: 600)
#     --so <console,...>           só estes consoles (ex.: snes,gb)
#     --saida <arquivo.tsv>        tabela (padrão: medicao.tsv)
#     --md <arquivo.md>            também a tabela em markdown
#     --modo <modo>                exato (padrão), equilibrado ou rapido: as otimizações do Prompt O, com todo quadro contado como
#                                  atrasado (o pulo automático no máximo: 3 de cada 4). No Switch, o jogo que cabe no tempo não pula.
#     --temp <pasta>               pasta temporária (padrão: mktemp)
#     --sem-pc                     não mede no PC (só conta as instruções do ARM64)
#     --juntar <a.tsv> <b.tsv>...  junta tabelas (a 1ª com o PC, as outras com o ARM64) em --saida/--md e sai
#
# No Actions (rhemu.yml, job "Medição"): primeiro o PC sozinho, sem disputa de CPU, depois a contagem do qemu em
# quatro grupos de consoles ao mesmo tempo (a contagem de instruções não muda com a disputa), e por fim --juntar.
#
# Para cada programa: ms por quadro no PC (média e p99 do --medidor; 1 núcleo do executor do Actions) e, com
# --arm64, as instruções ARM64 por quadro: (instruções com N quadros − instruções com 0 quadros) ÷ N, pelo plugin insn
# do qemu (todas as threads somadas). A estimativa do Switch é instruções ÷ 1,1 bilhão por segundo (A57 a 1020 MHz)
# e ÷ 1,9 bilhão por segundo (1785 MHz). Núcleos com threads (PS2, PSP, N64...) somam as threads: a estimativa
# é pessimista para eles.
set -uo pipefail
cd "$(dirname "$0")/.."
raiz_rhemu=$PWD
ext=$raiz_rhemu/tests/externos
pc=build/rhemu-headless
arm=""
qemu=qemu-aarch64
plugin=""
quadros=600
so=""
saida=medicao.tsv
md=""
tmp=""
sem_pc=0
modo=()
juntar=()
while [ $# -gt 0 ]; do
  case $1 in
    --sem-pc) sem_pc=1 ;;
    --juntar) shift; while [ $# -gt 0 ] && [ "${1#--}" = "$1" ]; do juntar+=("$1"); shift; done; continue ;;
    --pc) pc=$2; shift ;;
    --arm64) arm=$2; shift ;;
    --qemu) qemu=$2; shift ;;
    --plugin) plugin=$2; shift ;;
    --quadros) quadros=$2; shift ;;
    --so) so=$2; shift ;;
    --modo) [ "$2" = exato ] || modo=(--modo "$2" --atrasado); shift ;;
    --saida) saida=$2; shift ;;
    --md) md=$2; shift ;;
    --temp) tmp=$2; shift ;;
    *) echo "opção desconhecida: $1" >&2; exit 2 ;;
  esac
  shift
done
gravar_md() {
  [ -n "$md" ] || return 0
  {
    echo "| Console | Programa | PC ms/quadro (média) | PC p99 | Instruções ARM64 por quadro | Switch 1020 MHz (ms) | Switch 1785 MHz (ms) | Obs. |"
    echo "|---|---|---|---|---|---|---|---|"
    tail -n +2 "$saida" | awk -F'\t' '{printf "| %s | %s | %s | %s | %s | %s | %s | %s |\n", $1, $2, $3, $4, $5, $6, $7, $8}'
  } > "$md"
}
if [ ${#juntar[@]} -gt 0 ]; then
  # A 1ª tabela dá a ordem e as colunas do PC; as outras, as do ARM64 (colunas 5 a 7) e as observações.
  awk -F'\t' -v OFS='\t' 'FNR == 1 { if (NR == 1) print; next }
    NR == FNR { k = $1 FS $2; ordem[++n] = k; linha[k] = $0; next }
    { k = $1 FS $2; if ($5 != "-") { a5[k] = $5; a6[k] = $6; a7[k] = $7 } if ($8 != "") a8[k] = $8 }
    END { for (i = 1; i <= n; i++) { k = ordem[i]; split(linha[k], c, FS)
      if (k in a5) { c[5] = a5[k]; c[6] = a6[k]; c[7] = a7[k] }
      if (k in a8) c[8] = (c[8] == "" ? a8[k] : c[8] "; " a8[k])
      print c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8] } }' "${juntar[@]}" > "$saida.novo"
  mv "$saida.novo" "$saida"
  gravar_md
  cat "$saida"
  exit 0
fi
[ -n "$tmp" ] || tmp=$(mktemp -d)
mkdir -p "$tmp"
[ "$sem_pc" = 1 ] || [ -x "$pc" ] || { echo "sem o headless do PC: $pc" >&2; exit 2; }
if [ -n "$arm" ] && [ -z "$plugin" ]; then echo "--arm64 precisa de --plugin" >&2; exit 2; fi

# console | núcleo | arquivo (relativo a tests/externos, ou absoluto) | opções do núcleo (chave=valor,...)
lista() {
  cat <<EOF
nes|nes|240pee.nes|
gb|gb|gb/gb240p.gb|
gbc|gbc|gb/ucity.gbc|
gba|gba|gba/ucity-advance.gba|
gba|gba|gba/240pee_mb.gba|
md|md|sega/estrelas.md|
md|md|sega/cubo.md|
sms|sms|sega/SMSTestSuite.sms|
snes|snes|snes/Games/MonsterFarmJump/MonsterFarmJump.sfc|
snes|snes|snes/PPU/Mode7/Perspective/Perspective.sfc|
snes|snes|snes/SPC700/Axel-F/Axel-F.sfc|
snes|snes|snes/CHIP/GSU/8BPP/FillPoly/256x192/GSU8BPP256x192FillPoly.sfc|
snes|snes|snes/CHIP/GSU/8BPP/PlotLine/256x192/GSU8BPP256x192PlotLine.sfc|
snes|snes|$raiz_rhemu/build/tmp-snes-chips/sa1-carga.sfc|
snes|snes|$raiz_rhemu/build/tmp-snes-chips/gsu-carga.sfc|
ps1|ps1|ps1/240p/240pTestSuitePS1-EMU.cue|
psp|psp|pspautotests/demos/cube.pbp|
psp|psp|pspautotests/demos/celshading.pbp|
psp|psp|pspautotests/demos/blend.pbp|
ps2|ps2|ps2autotests/tests/gs/label.elf|
ps2|ps2|ps2autotests/tests/gs/signal.elf|
n64|n64|n64/CP1/Fractal/32BPP/320X240/Mandelbrot/Single/Mandelbrot32BPP320X240.N64|
n64|n64|n64/RDP/16BPP/Triangle/Cube/FillTriangle320x240/CubeFillTriangle16BPP320X240.N64|
n64|n64|$raiz_rhemu/build/tmp-n64/rsp.z64|
nds|nds|$raiz_rhemu/build/tmp-nds/teste.nds|
dc|dc|$raiz_rhemu/build/tmp-dc/teste.elf|bios=livre
saturn|saturn|$raiz_rhemu/build/tmp-sat/tradutor/teste.cue|bios=livre
ps1|ps1|$raiz_rhemu/build/tmp-velocidade/ps1/teste.cue|
ps2|ps2|$raiz_rhemu/build/tmp-velocidade/ps2.iso|
ps2|ps2|$raiz_rhemu/build/tmp-velocidade/ps2-jogo.iso|
gba|gba|$raiz_rhemu/build/tmp-velocidade/cartucho.gba|
EOF
}

# Uma raiz nova por rodada (sem cache de tradução de outra), com a OpenBIOS livre para o PS1.
nova_raiz() {
  local r=$1
  rm -rf "$r"
  mkdir -p "$r/bios"
  [ -f "$ext/ps1/bios/openbios.bin" ] && cp "$ext/ps1/bios/openbios.bin" "$r/bios/"
}

opcoes_args() {  # "a=b,c=d" -> --opcao a=b --opcao c=d
  local IFS=,
  for o in $1; do [ -n "$o" ] && printf -- '--opcao\n%s\n' "$o"; done
}

instrucoes() {  # headless núcleo arquivo quadros opções raiz -> número de instruções (ou vazio)
  local h=$1 n=$2 j=$3 q=$4 op=$5 r=$6 log
  log=$r.insn.log
  nova_raiz "$r"
  mapfile -t extra < <(opcoes_args "$op")
  "$qemu" -L /usr/aarch64-linux-gnu -plugin "$plugin" -d plugin -D "$log" \
    "$h" --nucleo "$n" --jogo "$j" --quadros "$q" "${modo[@]}" --sem-bmp --raiz "$r" --saida "$r/saida" "${extra[@]}" \
    > "$r.out" 2>&1 || true
  grep -oE 'total insns: *[0-9]+' "$log" 2>/dev/null | grep -oE '[0-9]+' | tail -1
}

medir_estado=""
[ -n "$pc" ] && "$pc" --ajuda 2>&1 | grep -q -- --medir-estado && medir_estado=--medir-estado
printf 'console\tprograma\tms_pc_media\tms_pc_p99\tinsn_por_quadro\tms_a57_1020\tms_a57_1785\tobs\n' > "$saida"
while IFS='|' read -r con nuc arq op; do
  [ -z "$con" ] && continue
  if [ -n "$so" ] && ! printf ',%s,' "$so" | grep -q ",$con,"; then continue; fi
  case $arq in /*) jogo=$arq ;; *) jogo=$ext/$arq ;; esac
  nome=$(basename "$arq")
  if [ ! -f "$jogo" ]; then
    printf '%s\t%s\t-\t-\t-\t-\t-\tsem o arquivo\n' "$con" "$nome" >> "$saida"
    echo "-- $con $nome: sem o arquivo ($jogo)" >&2
    continue
  fi
  media=- p99=- obs=""
  if [ "$sem_pc" = 0 ]; then
    r=$tmp/pc-$con-$nome
    nova_raiz "$r"
    mapfile -t extra < <(opcoes_args "$op")
    "$pc" --nucleo "$nuc" --jogo "$jogo" --quadros "$quadros" "${modo[@]}" --medidor --sem-bmp --raiz "$r" --saida "$r/saida" \
      "${extra[@]}" $medir_estado > "$r.out" 2>&1
    media=$(awk '$1=="quadro" && NF>=5 {print $2; exit}' "$r/saida/resumo.txt" 2>/dev/null)
    p99=$(awk '$1=="quadro" && NF>=5 {print $4; exit}' "$r/saida/resumo.txt" 2>/dev/null)
    grep -q "^Quadros:  $quadros " "$r/saida/resumo.txt" 2>/dev/null || obs="parou antes de $quadros quadros"
    [ -n "$media" ] || { media=-; p99=-; obs="não rodou (ver $r.out)"; }
    # D-181: o custo de uma foto do voltar no tempo (só no PC; headless com --medir-estado).
    est=$(sed -n 's/^Estado: *\([0-9]* KB\); salvar leva \([0-9.]*\) ms.*/estado \1 em \2 ms/p' "$r/saida/resumo.txt" 2>/dev/null)
    [ -n "$est" ] && obs="${obs:+$obs; }$est"
  fi
  ipq=- e1=- e2=-
  if [ -n "$arm" ]; then
    # D-188: no qemu a thread da PPU do SNES conta também as voltas de espera; conta-se tudo numa thread e, à parte,
    # só a CPU (sem desenhar). O tempo no Switch é o caminho mais longo das duas threads (a maior das duas partes).
    opa=$op
    duas="" sem="" com=""
    [ "$nuc" = snes ] && duas=PPU opa="${op:+$op,}ppu_thread=0" sem="${op:+$op,}ppu_desenho=0"
    # D-406 e D-423: o Saturn, o Dreamcast, o DS, o PSP e o N64, com o desenho pelo processador (o qemu não tem placa). "com" conta a CPU
    # com as cópias que ela faz para a outra thread, que sem ela não existem.
    case $nuc in saturn|dc|nds|psp|n64)
      duas=vídeo opa="${op:+$op,}video3d=processador,video_thread=0" sem="$opa,video_desenho=0" com="${op:+$op,}video3d=processador,video_thread=1,video_desenho=0" ;;
      # D-443: a VU1 e o VIF1 ficam no mesmo núcleo do desenho, mas aqui contam com a CPU (separados: tools/partes.py --nucleo ps2).
      # D-446: pelo processador, metade das linhas fica no núcleo 2: conta-se uma metade.
      ps2) duas="metade do GS" opa="${op:+$op,}video3d=processador,vu_thread=0,video_thread=0,video_metade=1" sem="$opa,video_desenho=0"
           com="${op:+$op,}video3d=processador,vu_thread=0,video_thread=1,video_desenho=0" ;;
    esac
    i0=$(instrucoes "$arm" "$nuc" "$jogo" 0 "$opa" "$tmp/a0-$con-$nome")
    iN=$(instrucoes "$arm" "$nuc" "$jogo" "$quadros" "$opa" "$tmp/aN-$con-$nome")
    if [ -n "$i0" ] && [ -n "$iN" ]; then
      ipq=$(( (iN - i0) / quadros ))
      if [ -n "$duas" ]; then
        c0=$(instrucoes "$arm" "$nuc" "$jogo" 0 "$sem" "$tmp/c0-$con-$nome")
        cN=$(instrucoes "$arm" "$nuc" "$jogo" "$quadros" "$sem" "$tmp/cN-$con-$nome")
        if [ -n "$c0" ] && [ -n "$cN" ]; then
          cpq=$(( (cN - c0) / quadros )); ppq=$(( ipq - cpq ))
          if [ -n "$com" ]; then
            c0=$(instrucoes "$arm" "$nuc" "$jogo" 0 "$com" "$tmp/d0-$con-$nome")
            cN=$(instrucoes "$arm" "$nuc" "$jogo" "$quadros" "$com" "$tmp/dN-$con-$nome")
            [ -n "$c0" ] && [ -n "$cN" ] && cpq=$(( (cN - c0) / quadros ))
          fi
          obs="${obs:+$obs; }numa thread $ipq; CPU $cpq + $duas $ppq em paralelo"
          ipq=$(( cpq > ppq ? cpq : ppq ))
        fi
      fi
      e1=$(awk -v i="$ipq" 'BEGIN {printf "%.1f", i / 1.1e9 * 1000}')
      e2=$(awk -v i="$ipq" 'BEGIN {printf "%.1f", i / 1.9e9 * 1000}')
    else
      obs="${obs:+$obs; }sem contagem no qemu"
    fi
  fi
  printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$con" "$nome" "$media" "$p99" "$ipq" "$e1" "$e2" "$obs" >> "$saida"
  echo "== $con $nome: PC $media ms (p99 $p99); ARM64 $ipq instr/quadro -> $e1 ms a 1020 MHz, $e2 ms a 1785 MHz ${obs:+($obs)}" >&2
done < <(lista)

gravar_md
cat "$saida"
