# Executáveis `~PSP` do PSP: PRX decrypter e motor KIRK

- Origem: https://github.com/hrydgard/ppsspp, commit `049b908fed6e5cf6d13776d54c9cca0e8c94e1c6` (25/12/2026).
- Arquivos, sem nenhuma mudança: `Core/ELF/PrxDecrypter.cpp` e a pasta `ext/libkirk/` (`kirk_engine`, `amctrl`, `AES`, `SHA1`,
  `bn`, `ec`). Nada mais do PPSSPP.
- Licença, arquivo por arquivo:
  - `kirk_engine.c/.h`: GPL 3 ou mais nova.
  - `bn.c` e `ec.c`: GPL 2 ou GPL 3 (só essas duas).
  - `AES.c/.h`: domínio público (Rijmen, Bosselaers e Barreto).
  - `SHA1.c/.h`: código de Peter Gutmann, A. M. Kuchling e David Ireland, publicado sem restrição; os arquivos não trazem licença.
  - `PrxDecrypter.cpp`, `amctrl.c/.h` e `kirk_common.h`: sem aviso próprio; vale o projeto, que é GPL 2.0 ou mais nova
    (README do PPSSPP; o texto está em `LICENSE.TXT`). Aqui são usados como GPL 3, a do RH-Emu.
- **Não veio:** `Core/ELF/PrxDecrypter.h`. O cabeçalho dele diz GPL "version 2.0", sem "ou mais nova", e isso não combina com a
  GPL 3. As declarações que o `.cpp` usa foram escritas de novo em `src/core/psp/cifra/Core/ELF/PrxDecrypter.h`; os
  `Common/*.h` do PPSSPP também não vieram e têm no lugar os nossos, mínimos, em `src/core/psp/cifra/Common/`.
- Uso: `src/core/psp/cripto.cpp` (executáveis e módulos `~PSP`, e a cifra dos dados salvos, que é nossa por cima do KIRK).
- Decisão: D-375.
