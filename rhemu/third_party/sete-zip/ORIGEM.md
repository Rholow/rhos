# Leitor de .7z: a parte em C do 7-Zip

- Origem: https://github.com/ip7z/7zip, versão 26.02, commit `f9d78aff31a5f2521ae7ddbdc97c4a8855808959`, pasta `C/`. É a mesma
  versão do LZMA que já vem dentro do libchdr.
- Arquivos, sem nenhuma mudança: só os que leem um .7z (`7zArcIn`, `7zDec`, `7zStream`, `7zBuf`, `7zCrc`, `7zCrcOpt`, `7zAlloc`,
  `LzmaDec`, `Lzma2Dec`, `Ppmd7`, `Ppmd7Dec`, `Bcj2`, `Bra`, `Bra86`, `BraIA64`, `Delta`, `CpuArch` e os cabeçalhos deles). Nada
  da parte em C++ nem do código do RAR.
- Licença: domínio público (Igor Pavlov). O `License.txt` do 7-Zip diz que vale o que está escrito em cada arquivo, e todos
  estes dizem "Public domain".
- Montado com `Z7_PPMD_SUPPORT` e `Z7_EXTRACT_ONLY`.
- Uso: `src/core/leitor/pacote.cpp`. Decisão: D-381.
