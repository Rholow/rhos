# RH Pack v0.4.3 — decisões

Continuação de `decisoes-v0.4.2.md`. Numeração D43-1, D43-2...; cada prompt da v0.4.3 acrescenta a sua parte, na sua seção, nos
números que recebeu. O que é só do RH-Emu fica em `rhemu/docs/decisoes.md`. A versão do pack continua 0.4.2 até o prompt que publicar
a v0.4.3.

## Prompt T: RH Transfer mais rápido e sem as opções de BIOS e de nuvem (01/01/2027)

Números D43-20 a D43-39.

- **D43-20 — Medir antes de mudar: a linha "medição" no registro e o `testes/velocidade-pc.sh`.** Cada envio termina com uma linha
  `envio: medição "<nome>": X MB em Y s (Z MB/s); rede A s (B MB/s); cartão C s (D MB/s); rede parada esperando o cartão E s; N
  blocos de M MiB` no `switch/rh-transfer/log.txt`. "Rede" é o tempo em `poll()` + `recv()`; "cartão" é o tempo dentro do
  `gravar_escrever` (o `fsFileWrite`); "parada" é o tempo em que a rede não pôde ler porque todos os blocos esperavam o cartão. O
  teste novo manda 300 MB por localhost para o servidor compilado no PC, com o **cartão de mentira lento** (`RHT_CARTAO_MBS`, padrão
  25 MB/s: cada gravação espera o tempo de um microSD dessa velocidade) e uma **rede do tamanho de um Wi-Fi** (o cliente manda no
  máximo 20 MB/s, com buffer de envio de 64 KiB, e o servidor usa o buffer de recepção de 256 KiB do Switch, `RHT_RCVBUF`; sem isso o
  Linux guarda vários MB no buffer e esconde a rede parada). O arquivo gravado é conferido pelo SHA-256. A parte comum dos dois testes
  do servidor (compilar no PC) saiu para `testes/montar-servidor-pc.sh`. Antes da mudança, com o código da v0.4.2 (recebe e grava na
  mesma thread, blocos de 1 MiB): **13,7 MB/s** (300 MB em 21,9 s; cartão 12,2 s e rede 9,5 s, um depois do outro), quando a rede dá
  20 e o cartão 25. De passagem: o texto do último erro do `gravar.c` passou de 48 para 96 bytes (a mensagem "capas, trapaças e
  patches do RH-Emu: não apaga" era cortada, e o gcc avisava).
