# Horizon OC no RH Pack

Resumo do que o pack usa. Detalhes: `decisoes-v0.1.md` (D2, D4, E2.5-x, E6-1), `packages.json` e
`tools/patch_hoc_kip.py`.

- **Versão:** Horizon OC 2.6.2, fixa. O `hoc.kip` é compilado para um Atmosphère só, o do `ams_ver.txt` do commit
  que gerou a release (`2381f85`, branch 2.6.0): **1.12.3**. A tag 2.6.2 aponta para a `main`, onde o `ams_ver.txt`
  (1.11.2) está desatualizado. O Atmosphère do pack fica sempre nessa versão; os dois só sobem juntos.
- **`atmosphere/kips/hoc.kip`** (carregado só na emuNAND, `kip1=` do `hekate_ipl.ini`): valores gravados e
  relidos pelo `patch_hoc_kip.py`. RAM no máximo a 1600 MHz (sem overclock), CPU até 1963,5 MHz, `TBREAK_1683`,
  CPU sem undervolt ("Padrão"; os níveis são do RH Boot, Avançado > Undervolt), GPU HiOPT com Vmin 610 e Vmax 800.
- **Undervolt (RH Boot, Avançado > Undervolt, só Mariko e só na emuNAND):** Padrão e Níveis 1 a 5 (CPU Low/High
  1 a 5), todos liberados; escolher grava na hora os 8 bytes `marikoCpuUVLow/High` do `hoc.kip` e o
  `config.ini` (D3-60). Um nível não testado mostra o aviso e liga a proteção: autoboot desligado e boots contados no
  `rhpack/undervolt.ini` (`novo`, `tentativas`, `anterior`, `travou`); sem o sinal `rhpack/uv-ok.txt` do sysmodule
  `rh-uv-ok` (`atmosphere/contents/4200000000525548`, grava 60 s depois de iniciar) em dois boots seguidos, volta
  sozinho para o último nível que funcionou (D3-61, D3-62). "Testar estabilidade" continua, com a pergunta no boot
  seguinte. VOL- ao ligar e Y na tela inicial: "Voltar o undervolt para Padrão" (D3-63). Cópia em
  `rhpack/undervolt/hoc.kip.bak` antes de cada mudança.
- **`config/horizon-oc/config.ini`:** `uncapped_clocks=0`, limite térmico de 70 °C ligado, `live_cpu_uv=0`. O perfil
  global é a seção `[A111111111111111]` (não existe = Original, clocks de fábrica).
- **Perfis** em `config/horizon-oc/rhpack/`: `seguro-oled`, `desempenho-oled`, `seguro-lite`, `desempenho-lite`.
  Trocados pelo pacote **RH Perfis** do Ultrahand ou pelo RH Setup, na hora, sem reiniciar.
- **Recuperar:** cópia do `hoc.kip` em `rhpack/recuperar-oc/`, com o LEIA-ME.
