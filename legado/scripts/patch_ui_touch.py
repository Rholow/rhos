"""One-off source patch: adds the touch orientation setting to ui.c and the apps."""
import io
def sub(path, pairs):
    s = io.open(path, encoding="utf-8").read()
    for a, b in pairs:
        assert s.count(a) == 1, (path, a, s.count(a))
        s = s.replace(a, b)
    io.open(path, "w", encoding="utf-8", newline="\n").write(s)

ui = "/mnt/c/SGO_Work/sgo-os/src/ui.c"
sub(ui, [
 ("static int n_hits, brightness = -1, bright_max, rot_cfg = -1;", "static int n_hits, brightness = -1, bright_max, rot_cfg = -1, touch_cfg = -1;"),
 ('fprintf(f, "brightness=%d\\nrotate=%d\\n", brightness, rot_cfg);', 'fprintf(f, "brightness=%d\\nrotate=%d\\ntouch=%d\\n", brightness, rot_cfg, touch_cfg);'),
 ('if (sscanf(line, "rotate=%d", &v) == 1) rot_cfg = v; }', 'if (sscanf(line, "rotate=%d", &v) == 1) rot_cfg = v; if (sscanf(line, "touch=%d", &v) == 1) touch_cfg = v; }'),
 ("    for (int i = 0; i < 2; ++i) {\n        int y = 160 + i * 96, f = focus == 1 && sel[P_CONFIG] == i && !modal;",
  "    static const char *tn[] = { \"Automático\", \"0°\", \"90°\", \"180°\", \"270°\" };\n    for (int i = 0; i < 3; ++i) {\n        int y = 160 + i * 96, f = focus == 1 && sel[P_CONFIG] == i && !modal;"),
 ("        } else {\n            g_text(&font_m, 286, y + 12, \"Rotação da tela\", C_TEXT);",
  "        } else if (i == 2) {\n            g_text(&font_m, 286, y + 12, \"Orientação do toque\", C_TEXT);\n            g_text(&font_s, 286, y + 44, \"mude só se o toque cair no lugar errado\", C_DIM);\n            g_text(&font_m, 1218 - g_textw(&font_m, tn[touch_cfg + 1]), y + 24, tn[touch_cfg + 1], C_TURQ);\n        } else {\n            g_text(&font_m, 286, y + 12, \"Rotação da tela\", C_TEXT);"),
 ('g_text(&font_s, 262, 372, "Sobre", C_DIM);', 'g_text(&font_s, 262, 460, "Sobre", C_DIM);'),
 ("g_text(&font_m, 262, 396,", "g_text(&font_m, 262, 484,"),
 ("g_text(&font_s, 262, 428,", "g_text(&font_s, 262, 516,"),
 ("g_text(&font_s, 262, 452,", "g_text(&font_s, 262, 540,"),
 ("page == P_CONFIG || page == P_POWER ? 2 : 0; }", "page == P_CONFIG ? 3 : page == P_POWER ? 2 : 0; }"),
 ("    case P_CONFIG: if (arg == 1) { rot_cfg = (gfx_rotation() + 1) % 4; gfx_close(); gfx_open(rot_cfg); save_config(); } break;",
  "    case P_CONFIG:\n        if (arg == 1) { rot_cfg = (gfx_rotation() + 1) % 4; gfx_close(); gfx_open(rot_cfg); save_config(); }\n        if (arg == 2) { touch_cfg = touch_cfg >= 3 ? -1 : touch_cfg + 1; input_set_touch_rot(touch_cfg); save_config(); }\n        break;"),
 ("        else if (t == IN_RIGHT && *s == 1) activate(1);", "        else if (t == IN_LEFT && *s == 2) focus = 0;\n        else if (t == IN_RIGHT && *s >= 1) activate(*s);"),
 ('setenv("SGO_ROTATE", rotenv, 1);', 'setenv("SGO_ROTATE", rotenv, 1); { char tr[8]; snprintf(tr, sizeof tr, "%d", touch_cfg); setenv("SGO_TOUCH_ROT", tr, 1); }'),
 ("    input_open();\n    find_backlight(); apply_brightness();", "    input_open(); input_set_touch_rot(touch_cfg);\n    find_backlight(); apply_brightness();"),
])
for app in ("controles", "orbe"):
    sub(f"/mnt/c/SGO_Work/sgo-os/apps/{app}/main.c", [("    input_open();\n", "    input_open();\n    if (getenv(\"SGO_TOUCH_ROT\")) input_set_touch_rot(atoi(getenv(\"SGO_TOUCH_ROT\")));\n")])
sub("/mnt/c/SGO_Work/sgo-os/apps/controles/main.c", [
 ('        snprintf(b, sizeof b, "Tela: %s    Toque: %s %d, %d", gfx_info(), t ? "pressionado em" : "último em", tx, ty);',
  '        { int rx, ry, mx, my; input_touch_raw(&rx, &ry, &mx, &my);\n          snprintf(b, sizeof b, "Tela: %s   Toque: %s %d,%d   bruto %d,%d de %dx%d", gfx_info(), t ? "em" : "último", tx, ty, rx, ry, mx, my); }'),
])
print("patch ok")
