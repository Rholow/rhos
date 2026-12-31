# Inter (fonte do app)

- Origem: https://github.com/rsms/inter (página do autor, Rasmus Andersson), release **v4.1**, tag `v4.1` no commit
  `e3a3d4c57d5ecc01453a575621882a384c1995a3`, arquivo `Inter-4.1.zip`
  (sha256 `9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e`).
- Arquivos tirados do zip, sem nenhuma mudança: `extras/ttf/Inter-Regular.ttf`
  (sha256 `40d692fce188e4471e2b3cba937be967878f631ad3ebbbdcd587687c7ebe0c82`), `extras/ttf/Inter-SemiBold.ttf`
  (sha256 `78a843fade9d4612a5567302fb595b56976eb5fcebf4fea5a5912d638bafcde3`) e `LICENSE.txt` (aqui `OFL.txt`).
- Licença: **SIL Open Font License 1.1** (`OFL.txt`). A OFL deixa usar a fonte embutida num programa de qualquer licença,
  inclusive a GPL 3.0, desde que a licença vá junto: ela vai nos dois zips do pack (`rhpack/licencas/Inter-OFL-1.1.txt`) e
  no `CREDITOS.txt`. A fonte não é vendida sozinha nem renomeada.
- Uso (Prompt V, D-455): todo texto do app (lista, barra lateral, avisos, Mostrar FPS, testes) vai dentro do `rhemu.nro`
  (`cmake/embutir.cmake`). Tem todos os acentos do português e os símbolos dos botões (×, ○, □, △, −, ←, →, ↑, ↓).
