# Decisões

Escolhas feitas sem perguntar ao dono (por ordem do próprio pedido: "escolha o padrão razoável,
anote e siga"). Cada uma pode ser revista; o número não muda.

| # | Data | Decisão | Por quê |
|---|---|---|---|
| D-1 | 17/12 | **Linguagem: C++20** para o RH-Emu inteiro (tradutor, núcleos, app). O RhOS era Rust. | O homebrew do Switch é feito com devkitA64/libnx (C/C++); Dynarmic, ARMSX2, PCSX2 e os chips de vídeo/som reaproveitáveis são C/C++. Uma base só compila igual no `.nro`, no Windows e no Linux. |
| D-2 | 17/12 | **Build:** CMake para o PC e para os testes; `Makefile` padrão do devkitPro para o `.nro` (S1). Saída sempre em `rhemu/build*/` (fora do git) e a build anterior é apagada antes (`tools/compilar.sh`). | Padrão de cada plataforma; segue a regra "apagar builds antigas". |
| D-3 | 17/12 | **IR:** valores de 32 bits em SSA, blocos lineares com **saídas laterais** (`SaiSe`) e uma saída final; registradores do console num vetor `regs[]`; memória por funções de leitura/escrita; **chamada de ajuda** (`Ajuda`) para HLE e casos raros (BCD). 64 bits e ponto flutuante entram na S4–S7 como tipos novos da mesma IR. | Simples de traduzir para ARM64 e x86-64, e fácil de serializar no cache. |
| D-4 | 17/12 | **Flags separadas:** cada flag do console é um registrador próprio na IR (N, Z, C, V...). O otimizador apaga a flag escrita e sobrescrita antes de ser lida. | É a técnica clássica que tira a maior parte do custo de flags (o mesmo princípio das flags preguiçosas do MAME UML). |
| D-5 | 17/12 | **Geradores da Fase 1** guardam cada valor numa área da pilha (sem alocação de registradores ainda). A alocação de registradores entra no nível "otimizado" na S2. | Primeiro a correção, provada nos três caminhos; depois a velocidade, medida. |
| D-6 | 17/12 | **O cache guarda a IR otimizada, não o código de máquina.** Chave: xxh3-64 dos bytes originais do bloco + versão do tradutor + CPU + endereço. O código de máquina é regenerado ao carregar (microssegundos por bloco). | O código de máquina tem endereços absolutos do processo (ASLR, memória JIT do Switch); a IR serve para os dois geradores e sobrevive a atualizações do gerador sem invalidar o cache. |
| D-7 | 17/12 | **Arquivo do cache:** `cache/<id-do-jogo>/<cpu>.rhc`, só acrescentado (um registro por bloco), compactado quando metade dos registros fica velha. `id-do-jogo` = xxh3 do cabeçalho/executável principal. | Gravar sem reescrever o arquivo todo; um registro corrompido no fim (bateria) é ignorado. |
| D-8 | 17/12 | **Níveis:** 0 = rápido (dobra de constantes e código morto), 1 = otimizado (todas as passagens, repetidas até estabilizar). O reotimizador roda numa thread de prioridade baixa. | É o "traduzir às pressas e reotimizar em segundo plano" do pedido. |
| D-9 | 17/12 | **Memória executável:** Linux `mmap` RWX (ou W^X com `mprotect`), Windows `VirtualAlloc`, Switch `jitCreate` (libnx, mapa duplo). | O que cada sistema permite. |
| D-10 | 17/12 | **Validação do 6502:** teste funcional público de Klaus Dormann, baixado por script (`tests/baixar-externos.sh`) para `tests/externos/` (fora do git, licença GPL-3 dele). | Teste independente e completo; não redistribuímos. |
| D-11 | 17/12 | **"S" = trilha Switch, "P" = trilha PC.** S1 app, S2 NES/SNES/MD, S3 GBA, S3b Pré-converter/Otimizar, S4 PS1, S5 Saturn/Dreamcast, S6 PSP, S7 PS2 + RH Pack. P1 base, P2 2D+GBA, P3 PS1/Saturn/DC/PSP, P4 PS2, P5 pacote e recursos completos. | O pedido deu os nomes das fases sem conteúdo; esta divisão vai do leve ao pesado, como o RhOS fazia. |
| D-12 | 17/12 | GB/GBC, N64, DS e 3DS (que o rhos-emu tinha) **não** entram nesta versão. | A lista de consoles do pedido não os inclui. |
| D-13 | 17/12 | Nada fora de `rhemu/` é alterado; a entrada no RH Pack fica descrita em `pack/rhpack-entrada.md` para a S7. | Pedido: "trabalhe só dentro de rhemu/". |
| D-14 | 17/12 | Código do rhos-emu, quando acessível, vai para `rhemu/consulta/` (só leitura, fora da build). | "Nunca apague código de consulta"; fica separado do código novo. |
| D-15 | 17/12 | 6502: duas variantes — `NMOS` (com BCD) e `2A03` (NES, flag D sem efeito). Opcodes ilegais estáveis do NMOS entram na S2 (alguns jogos de NES usam). | O teste funcional cobre os oficiais; os ilegais precisam de testes próprios. |
