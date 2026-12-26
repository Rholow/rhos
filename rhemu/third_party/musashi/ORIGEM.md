# Musashi — referência do 68000 no modo de comparação (S4, D-77)

- Página original: https://github.com/kstenerud/Musashi (branch `master`), baixado em 18/12/2026 pelo
  `raw.githubusercontent.com` (a API do GitHub não responde desta sessão, então o commit não foi lido; cada
  arquivo fica identificado pelo sha256 abaixo). Versão no cabeçalho: 4.60.
- Licença: **MIT** (cabeçalho de cada arquivo; o repositório não tem um arquivo LICENSE separado).
- **Sem o SoftFloat 2b** (pasta `softfloat/` do Musashi, D-374): só a FPU do 68040 usa, e a licença dele (quem usa
  assume a responsabilidade e indeniza os autores) não combina com a GPL. No lugar entra `src/core/m68k/softfloat/`,
  nosso, só com os tipos e funções vazias para o `m68kfpu.c` compilar.
- **Sem mudanças** nos arquivos do Musashi. `m68kconf.h` fica como veio (sem prefetch, sem erro de endereço).
- `m68kops.c` e `m68kops.h` são **gerados** pelo `m68kmake` do próprio Musashi a partir do `m68k_in.c`
  (`gcc -o m68kmake m68kmake.c && ./m68kmake <pasta> m68k_in.c`) e guardados aqui para o build cruzado
  (Switch, ARM64) não precisar rodar o gerador.
- O RH-Emu liga isto pela ponte `src/core/m68k/m68k_ponte.c`; os acessos de 32 bits viram dois de 16.

| Arquivo | sha256 |
|---|---|
| readme.txt | ecff54ee43a229d39aaa6def046c95d5133f8f936ba83a6e62af50ac01832a4f |
| m68k.h | 7fb10f51ee36d45f6e2be38d72aa0c57853810a816f1cf19e0f0c600bd1afa4a |
| m68kconf.h | 8193cf670f6bfe61ad373055e7f44039427174195109bee78167ff3e0630dca4 |
| m68kcpu.c | 0d98c1bfd104929ca393ab6020c05adaa3de5433961cbf924d0ab78a82778405 |
| m68kcpu.h | 372d2086a9c39aadf87d9e0fa42104c5849bd4972ce74b191c0d458208193635 |
| m68kdasm.c | c31b1d3a9863c4271fd0ddcddf3cde8fadac691909ca994db6ec41941696dca2 |
| m68kfpu.c | e86c9eaaa51993c2d0fac1f6d489bafbe3d4209ff74163e97b7720011fe4327a |
| m68kmake.c | c6da040b9f9b4a2a30aabc7b26f7228796ef6090934002d9c8a788d754904788 |
| m68kmmu.h | 66bdbef424dc672c79d316cad6060d487a9cd574b0c12d008e82505a4a27df89 |
| m68k_in.c | 7a5836fa60ac5c59f77adbcfe086a288d5356c3d373ab15d337986a4e51e0132 |
| m68kops.c (gerado) | f36a23ff55ba012081b0b28815c23c975782dbca5eb1e10dbaf8825d14bb117e |
| m68kops.h (gerado) | f7a4709892d071901c677afafbab575fd99945c76cf1e9869789b54fac13199a |
