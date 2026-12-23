# rhpack/apps/rhboot

Siga as regras do CLAUDE.md da raiz. Responda sempre em português do Brasil.

Mudou o menu? Rode `testes/menu-pc.sh [pasta]`: testa todas as telas no PC, com hardware falso, e salva as imagens na pasta.

Menu principal (`nyx/nyx_gui/frontend/gui_rhboot.c`): NAND original, emuNAND (Criar/Entrar), "Usar padrão", "Avançado" e,
por último, "Desligar" (D2-3: `power_set_state(POWER_OFF_RESET)`, o mesmo do "Power Off" do Nyx, sem abrir o Nyx e sem
gravar nada). Os casos `desligar` e `desligar_botoes` do `testes/simulador.c` testam o Desligar; o `power_set_state` do
simulador é falso (só anota o pedido).
