# OpenBIOS

- **O que é:** a BIOS livre do PlayStation, do projeto PCSX-Redux. O RH-Emu usa quando o dono não tem a BIOS do console dele
  em `bios/` (D-380).
- **Origem:** GitHub `pcsx-redux/nugget`, commit `8b157ceb04a2963611ac773d0767ab45093042dc`, que é o submódulo `src/mips` do
  `grumpycoders/pcsx-redux` no commit `574ebbd0ab7008f080fdc21e22bfa3cca1426639`.
- **O que veio, sem mudança:** de `openbios/`, o que a montagem do PS1 usa (sem as placas de arcade, o cartucho e o monitor); de
  `common/` e `monitor/`, só os cabeçalhos e arquivos que ela inclui.
- **Nosso:** `montar.sh`, no lugar do `Makefile`.
- **Licença:** MIT (`LICENSE`). `common/libc/xprintf.c` é de domínio público (D. Richard Hipp) e as fontes de `charset/` também
  (ver o `README.md` de lá).
- O binário é montado a cada build, do código desta pasta, e vai dentro do app. Nenhum binário de BIOS fica no repositório.
