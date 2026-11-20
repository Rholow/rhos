//! Desenho da primeira inicialização (boas-vindas, Wi-Fi com teclado na tela, "Atualizando o sistema"),
//! no mesmo visual "Linha" das abas.

use crate::estado::{ALTURA, LARGURA, MARGEM};
use crate::primeiro::{
    caixa_item, caixa_tecla, Fase, FaseWifi, ItemLista, Primeiro, Tecla, BOTAO, ETAPAS, VISIVEIS,
};
use crate::tela::{Status, Tela, APAGADO, BOM, FRACO, RUIM, TEXTO, TURQUESA};

const VIDRO: u32 = 0xFFFFFF;
const ESCURO_FOCO: u32 = 0x041615;
const CAMPO: u32 = 0x0D1517;

impl Tela {
    /// Bolinhas "passo 1, 2, 3" no alto.
    fn passos(&mut self, atual: usize) {
        let nomes = ["Boas-vindas", "Wi-Fi", "Atualização"];
        let mut x = MARGEM;
        for (i, n) in nomes.iter().enumerate() {
            let feito = i < atual;
            let c = if i == atual {
                TURQUESA
            } else if feito {
                BOM
            } else {
                FRACO
            };
            self.circulo(x as f32 + 8.0, 44.0, 7.0, c, 255);
            let w = self.texto(
                x + 24,
                33,
                18,
                if i == atual { TEXTO } else { APAGADO },
                255,
                n,
            );
            x += 24 + w + 28;
        }
    }

    fn relogio(&mut self, st: &Status) {
        let hw = self.fonte.largura(&st.hora, 22);
        self.texto(LARGURA - MARGEM - hw, 30, 22, APAGADO, 255, &st.hora);
    }

    fn dicas_lista(&mut self, dicas: &[(&str, &str)]) {
        let y = ALTURA - 52;
        let mut xr = LARGURA - MARGEM;
        for (botao, rotulo) in dicas.iter().rev() {
            let tw = self.fonte.largura(rotulo, 18);
            xr -= tw;
            self.texto(xr, y + 2, 18, APAGADO, 255, rotulo);
            let gw = (self.fonte.largura(botao, 18) + 14).max(26);
            xr -= gw + 8;
            self.preencher(xr as f32, y as f32, gw as f32, 26.0, 13.0, 0x1F2E31, 255);
            self.texto_centro(xr, y + 2, gw, 18, TEXTO, botao);
            xr -= 26;
        }
    }

    fn botao(&mut self, rotulo: &str) {
        let (x, y, w, h) = BOTAO;
        self.preencher(
            x as f32 + 3.0,
            y as f32 + 6.0,
            w as f32,
            h as f32,
            32.0,
            0x000000,
            90,
        );
        self.preencher(x as f32, y as f32, w as f32, h as f32, 32.0, TURQUESA, 255);
        self.texto_centro(x, y + 17, w, 26, ESCURO_FOCO, rotulo);
    }

    /// Ícone de sinal: 4 barras, acesas conforme o sinal.
    fn sinal(&mut self, x: i32, y: i32, sinal: u8, cor_acesa: u32) {
        let acesas = match sinal {
            0..=24 => 1,
            25..=49 => 2,
            50..=74 => 3,
            _ => 4,
        };
        for i in 0..4 {
            let h = 6.0 + i as f32 * 5.0;
            let c = if i < acesas { cor_acesa } else { FRACO };
            self.preencher((x + i * 8) as f32, y as f32 + 22.0 - h, 5.0, h, 1.5, c, 255);
        }
    }

    /// Cadeado pequeno (rede com senha).
    fn cadeado(&mut self, x: i32, y: i32, c: u32) {
        self.preencher(x as f32 + 2.0, y as f32, 12.0, 12.0, 6.0, c, 255);
        self.preencher(x as f32 + 5.0, y as f32 + 3.0, 6.0, 9.0, 3.0, CAMPO, 255);
        self.preencher(x as f32, y as f32 + 8.0, 16.0, 13.0, 3.0, c, 255);
    }

    /// Roda girando (o quadro muda a cada segundo).
    fn girando(&mut self, cx: f32, cy: f32, r: f32, quadro: u64) {
        for i in 0..8 {
            let a = (i as f32 + quadro as f32) * std::f32::consts::TAU / 8.0;
            let alfa = 90 + (i * 165 / 7) as u8;
            self.circulo(
                cx + r * a.cos(),
                cy + r * a.sin(),
                (r * 0.24).max(2.6),
                TURQUESA,
                alfa,
            );
        }
    }

    fn boas_vindas(&mut self) {
        self.marca(LARGURA as f32 / 2.0, 220.0, 62.0);
        self.texto_centro(0, 318, LARGURA, 52, TEXTO, "Bem-vindo ao RhOS");
        self.texto_centro(
            0,
            398,
            LARGURA,
            22,
            APAGADO,
            "Vamos deixar o seu console pronto: conectar à internet",
        );
        self.texto_centro(
            0,
            430,
            LARGURA,
            22,
            APAGADO,
            "e baixar a Steam, o Proton e o Android. Leva alguns minutos.",
        );
        self.botao("Começar");
        self.dicas_lista(&[("A", "Começar")]);
    }

    fn lista_redes(&mut self, p: &Primeiro) {
        self.texto(240, 96, 36, TEXTO, 255, "Escolha uma rede Wi-Fi");
        let itens = p.itens();
        if itens.is_empty() {
            let msg = if p.procurando {
                "Procurando redes..."
            } else if let Some(e) = &p.erro_lista {
                e.as_str()
            } else {
                "Nenhuma rede encontrada. Aperte X para procurar de novo."
            };
            if p.procurando {
                self.girando(LARGURA as f32 / 2.0, 330.0, 22.0, crate::sistema::quadro());
            }
            self.texto_centro(
                0,
                380,
                LARGURA,
                22,
                if p.erro_lista.is_some() && !p.procurando {
                    RUIM
                } else {
                    APAGADO
                },
                msg,
            );
        }
        let r0 = p.rolagem();
        for (v, i) in (r0..itens.len()).take(VISIVEIS).enumerate() {
            let (x, y, w, h) = caixa_item(v);
            let focado = i == p.foco;
            self.preencher(
                x as f32,
                y as f32,
                w as f32,
                h as f32,
                18.0,
                if focado { TURQUESA } else { VIDRO },
                if focado { 255 } else { 16 },
            );
            let (ct, cd) = if focado {
                (ESCURO_FOCO, 0x0A3A36)
            } else {
                (TEXTO, APAGADO)
            };
            match &itens[i] {
                ItemLista::Continuar(ssid) => {
                    self.texto(x + 24, y + 16, 24, ct, 255, "Continuar");
                    let t = format!("conectado a {ssid}");
                    let tw = self.fonte.largura(&t, 18);
                    self.texto(x + w - 24 - tw, y + 21, 18, cd, 255, &t);
                }
                ItemLista::Rede(k) => {
                    let r = &p.redes[*k];
                    self.texto(x + 24, y + 16, 24, ct, 255, &r.ssid);
                    if r.em_uso {
                        let tw = self.fonte.largura(&r.ssid, 24);
                        self.texto(
                            x + 40 + tw,
                            y + 21,
                            18,
                            if focado { ct } else { BOM },
                            255,
                            "conectada",
                        );
                    }
                    if r.segura {
                        self.cadeado(x + w - 100, y + 20, cd);
                    }
                    self.sinal(x + w - 60, y + 18, r.sinal, if focado { ct } else { TEXTO });
                }
            }
        }
        if itens.len() > VISIVEIS {
            let t = format!("{} de {}", p.foco + 1, itens.len());
            self.texto(240, ALTURA - 96, 18, APAGADO, 255, &t);
        }
        let mut d = vec![("A", "Escolher")];
        if !p.procurando {
            d.push(("X", "Procurar de novo"));
        }
        if !p.modo_config {
            d.push(("Y", "Pular"));
        }
        d.push(("B", "Voltar"));
        self.dicas_lista(&d);
    }

    fn senha(&mut self, ssid: &str, texto: &str, ver: bool, t: &crate::primeiro::Teclado) {
        self.texto(190, 96, 32, TEXTO, 255, &format!("Senha de \"{ssid}\""));
        // campo
        let (x, y, w, h) = (190, 160, 900, 76);
        self.preencher(x as f32, y as f32, w as f32, h as f32, 18.0, CAMPO, 255);
        self.preencher(
            x as f32,
            (y + h - 3) as f32,
            w as f32,
            3.0,
            1.0,
            TURQUESA,
            255,
        );
        let mostra: String = if ver {
            texto.to_string()
        } else {
            "•".repeat(texto.chars().count())
        };
        let tw = if mostra.is_empty() {
            self.texto(x + 24, y + 22, 26, FRACO, 255, "mínimo de 8 caracteres");
            0
        } else {
            // texto comprido: mostra o fim (onde se digita)
            let mut s = mostra.clone();
            while self.fonte.largura(&s, 30) > w - 60 {
                s.remove(0);
            }
            self.texto(x + 24, y + 20, 30, TEXTO, 255, &s)
        };
        if !mostra.is_empty() {
            self.preencher(
                (x + 28 + tw) as f32,
                (y + 18) as f32,
                3.0,
                40.0,
                1.0,
                TURQUESA,
                255,
            );
        }
        let n = texto.chars().count();
        let cont = format!("{n}/63");
        let cw = self.fonte.largura(&cont, 16);
        self.texto(
            x + w - 20 - cw,
            y + h + 8,
            16,
            if n < 8 { FRACO } else { BOM },
            255,
            &cont,
        );
        let rot_ver = if ver { "ocultar" } else { "mostrar" };
        self.teclado_na_tela(t, ver, rot_ver, "Conectar", n >= 8);
        self.dicas_lista(&[
            ("A", "Tecla"),
            ("X", "Apagar"),
            ("Y", "Maiúsculas"),
            ("B", "Voltar"),
            ("+", "Conectar"),
        ]);
    }

    fn conectando(&mut self, ssid: &str) {
        self.girando(LARGURA as f32 / 2.0, 300.0, 30.0, crate::sistema::quadro());
        self.texto_centro(
            0,
            370,
            LARGURA,
            30,
            TEXTO,
            &format!("Conectando a \"{ssid}\"..."),
        );
        self.texto_centro(0, 420, LARGURA, 20, APAGADO, "pode levar até meio minuto");
    }

    fn erro_wifi(&mut self, ssid: &str, msg: &str) {
        self.circulo(LARGURA as f32 / 2.0, 260.0, 40.0, RUIM, 255);
        self.texto_centro(LARGURA / 2 - 40, 236, 80, 44, 0x2A0A0A, "!");
        self.texto_centro(
            0,
            330,
            LARGURA,
            30,
            TEXTO,
            &format!("Não conectou a \"{ssid}\""),
        );
        self.texto_centro(0, 380, LARGURA, 22, APAGADO, msg);
        self.botao("Tentar de novo");
        self.dicas_lista(&[("A", "Tentar de novo"), ("B", "Outra rede")]);
    }

    fn atualizando(&mut self, p: &Primeiro) {
        let pr = &p.preparo;
        self.texto(240, 96, 36, TEXTO, 255, "Atualizando o sistema");
        let sub = if pr.falhou() {
            "O download parou. Confira a internet."
        } else {
            "Não desligue o console: instalando o que já vem no cartão."
        };
        self.texto(
            240,
            150,
            20,
            if pr.falhou() { RUIM } else { APAGADO },
            255,
            sub,
        );
        // barra de andamento
        let (bx, by, bw) = (240.0, 200.0, 800.0);
        self.preencher(bx, by, bw, 12.0, 6.0, CAMPO, 255);
        let frac = pr.fracao();
        self.preencher(bx, by, bw * frac.max(0.02), 12.0, 6.0, TURQUESA, 255);
        let pct = format!("{}%", (frac * 100.0) as u32);
        let pw = self.fonte.largura(&pct, 20);
        self.texto((bx + bw) as i32 - pw, 222, 20, TEXTO, 255, &pct);
        // etapas
        let atual = pr.atual();
        for (i, (_, nome)) in ETAPAS.iter().enumerate() {
            let y = 270 + i as i32 * 62;
            let feita = pr.feitas.get(i).copied().unwrap_or(false) || pr.tudo;
            let agora = atual == Some(i);
            self.preencher(
                240.0,
                y as f32,
                800.0,
                52.0,
                16.0,
                VIDRO,
                if agora { 30 } else { 12 },
            );
            if feita {
                self.circulo(272.0, y as f32 + 26.0, 11.0, BOM, 255);
                self.circulo(272.0, y as f32 + 26.0, 4.0, ESCURO_FOCO, 255);
            } else if agora && !pr.falhou() {
                self.girando(272.0, y as f32 + 26.0, 11.0, crate::sistema::quadro());
            } else if agora {
                self.circulo(272.0, y as f32 + 26.0, 11.0, RUIM, 255);
            } else {
                self.circulo(272.0, y as f32 + 26.0, 11.0, FRACO, 120);
            }
            self.texto(
                300,
                y + 13,
                22,
                if feita || agora { TEXTO } else { APAGADO },
                255,
                nome,
            );
            let p_etapa = pr.progresso.get(i).copied().flatten();
            let estado = if feita {
                "pronto".to_string()
            } else if agora && pr.falhou() {
                "parou".to_string()
            } else if agora {
                match p_etapa {
                    Some(p) => format!("instalando {p}%"),
                    None => "instalando".to_string(),
                }
            } else {
                "na fila".to_string()
            };
            // barra fina da etapa em andamento
            if agora && !feita {
                if let Some(p) = p_etapa {
                    self.preencher(300.0, y as f32 + 42.0, 600.0, 4.0, 2.0, CAMPO, 255);
                    self.preencher(
                        300.0,
                        y as f32 + 42.0,
                        (600.0 * p as f32 / 100.0).max(4.0),
                        4.0,
                        2.0,
                        TURQUESA,
                        255,
                    );
                }
            }
            let estado = estado.as_str();
            let ew = self.fonte.largura(estado, 18);
            self.texto(
                1040 - 24 - ew,
                y + 16,
                18,
                if feita { BOM } else { APAGADO },
                255,
                estado,
            );
        }
        if let Some(l) = &pr.linha {
            self.texto(240, 530, 18, APAGADO, 255, l);
        }
        if let Some(s) = &p.conectado {
            let t = format!("Wi-Fi: {s}");
            let tw = self.fonte.largura(&t, 18);
            self.texto(1040 - tw, 530, 18, APAGADO, 255, &t);
        }
        if pr.falhou() {
            self.dicas_lista(&[("A", "Escolher outra rede"), ("Y", "Continuar depois")]);
        }
    }

    /// Tela de Bluetooth das Configurações (mesmo visual da lista de redes).
    pub fn desenhar_bt(&mut self, b: &crate::bt::Bt, st: &Status) {
        use crate::bt::{caixa_item as caixa_bt, VISIVEIS as VIS_BT};
        self.limpar();
        self.relogio(st);
        self.texto(240, 96, 36, TEXTO, 255, "Bluetooth");
        if b.dispositivos.is_empty() {
            let msg = if b.procurando {
                "Procurando aparelhos... (controles: segure o botão de sincronização)"
            } else {
                "Nenhum aparelho. Deixe-o em modo de pareamento e aperte X."
            };
            if b.procurando {
                self.girando(LARGURA as f32 / 2.0, 330.0, 22.0, crate::sistema::quadro());
            }
            self.texto_centro(0, 380, LARGURA, 22, APAGADO, msg);
        }
        let r0 = b.rolagem();
        for (v, i) in (r0..b.dispositivos.len()).take(VIS_BT).enumerate() {
            let (x, y, w, h) = caixa_bt(v);
            let focado = i == b.foco;
            self.preencher(
                x as f32,
                y as f32,
                w as f32,
                h as f32,
                18.0,
                if focado { TURQUESA } else { VIDRO },
                if focado { 255 } else { 16 },
            );
            let (ct, cd) = if focado {
                (ESCURO_FOCO, 0x0A3A36)
            } else {
                (TEXTO, APAGADO)
            };
            let d = &b.dispositivos[i];
            self.texto(x + 24, y + 16, 24, ct, 255, &d.nome);
            let estado = if d.conectado {
                "conectado"
            } else if d.pareado {
                "pareado"
            } else {
                "novo"
            };
            let tw = self.fonte.largura(estado, 18);
            self.texto(
                x + w - 24 - tw,
                y + 21,
                18,
                if d.conectado && !focado { BOM } else { cd },
                255,
                estado,
            );
        }
        let rodape = b.ocupado.as_deref().or(b.mensagem.as_deref());
        if let Some(m) = rodape {
            if b.ocupado.is_some() {
                self.girando(252.0, 620.0, 10.0, crate::sistema::quadro());
            }
            let cor = if b.erro && b.ocupado.is_none() {
                RUIM
            } else {
                APAGADO
            };
            self.texto(272, 608, 20, cor, 255, m);
        }
        let mut d = vec![("A", "Conectar")];
        if !b.procurando {
            d.push(("X", "Procurar"));
        }
        d.push(("Y", "Esquecer"));
        d.push(("B", "Voltar"));
        self.dicas_lista(&d);
    }

    /// Teclado na tela (senha do Wi-Fi e busca da loja): `rot_ver`/`rot_ok` são os rótulos das teclas
    /// "ver" e "Ok"; com `ok_pronto` a tecla Ok fica verde.
    pub(crate) fn teclado_na_tela(
        &mut self,
        t: &crate::primeiro::Teclado,
        ver_ligado: bool,
        rot_ver: &str,
        rot_ok: &str,
        ok_pronto: bool,
    ) {
        for (li, linha) in t.linhas().iter().enumerate() {
            for (ci, tecla) in linha.iter().enumerate() {
                let (kx, ky, kw, kh) = caixa_tecla(li, ci);
                let focado = li == t.lin && ci == t.col.min(linha.len() - 1);
                let ligado = matches!(tecla, Tecla::Maiusculas) && t.maiusculas
                    || matches!(tecla, Tecla::Simbolos) && t.simbolos
                    || matches!(tecla, Tecla::Ver) && ver_ligado;
                let especial_ok = matches!(tecla, Tecla::Ok);
                let (fundo, alfa) = if focado {
                    (TURQUESA, 255)
                } else if especial_ok && ok_pronto {
                    (BOM, 200)
                } else if ligado {
                    (TURQUESA, 70)
                } else {
                    (VIDRO, 22)
                };
                self.preencher(
                    kx as f32, ky as f32, kw as f32, kh as f32, 12.0, fundo, alfa,
                );
                let rotulo: String = match tecla {
                    Tecla::Letra(c) => c.to_string(),
                    Tecla::Maiusculas => "Aa".into(),
                    Tecla::Simbolos => if t.simbolos { "abc" } else { "&123" }.into(),
                    Tecla::Espaco => "espaço".into(),
                    Tecla::Apagar => "apagar".into(),
                    Tecla::Ver => rot_ver.into(),
                    Tecla::Ok => rot_ok.into(),
                };
                let px = if matches!(tecla, Tecla::Letra(_)) {
                    28
                } else {
                    20
                };
                let cor_t = if focado || (especial_ok && ok_pronto) {
                    ESCURO_FOCO
                } else {
                    TEXTO
                };
                self.texto_centro(kx, ky + (kh - px as i32) / 2 - 3, kw, px, cor_t, &rotulo);
            }
        }
    }

    /// Loja de apps: teclado de busca ou a lista de resultados.
    pub fn desenhar_loja(&mut self, l: &crate::loja::Loja, st: &Status) {
        use crate::loja::{caixa_item as caixa_loja, FaseLoja, VISIVEIS as VIS_LOJA};
        self.limpar();
        self.relogio(st);
        match l.fase {
            FaseLoja::Teclado => {
                self.texto(190, 96, 32, TEXTO, 255, "Loja de apps");
                self.texto(
                    470,
                    106,
                    18,
                    APAGADO,
                    255,
                    "F-Droid, rodando nativo no RhOS",
                );
                let (x, y, w, h) = (190, 160, 900, 76);
                self.preencher(x as f32, y as f32, w as f32, h as f32, 18.0, CAMPO, 255);
                self.preencher(
                    x as f32,
                    (y + h - 3) as f32,
                    w as f32,
                    3.0,
                    1.0,
                    TURQUESA,
                    255,
                );
                if l.texto.is_empty() {
                    self.texto(
                        x + 24,
                        y + 22,
                        26,
                        FRACO,
                        255,
                        "nome do app (ex.: newpipe, vlc)",
                    );
                } else {
                    let mut s = l.texto.clone();
                    while self.fonte.largura(&s, 30) > w - 60 {
                        s.remove(0);
                    }
                    let tw = self.texto(x + 24, y + 20, 30, TEXTO, 255, &s);
                    self.preencher(
                        (x + 28 + tw) as f32,
                        (y + 18) as f32,
                        3.0,
                        40.0,
                        1.0,
                        TURQUESA,
                        255,
                    );
                }
                let pronto = !l.texto.trim().is_empty() && l.ocupado.is_none();
                self.teclado_na_tela(&l.teclado, false, "limpar", "Buscar", pronto);
                self.rodape_loja(l, 248);
                let b = if l.resultados.is_empty() {
                    "Sair"
                } else {
                    "Resultados"
                };
                self.dicas_lista(&[("A", "Tecla"), ("X", "Apagar"), ("B", b), ("+", "Buscar")]);
            }
            FaseLoja::Resultados => {
                self.texto(190, 96, 32, TEXTO, 255, &format!("\"{}\"", l.buscado));
                let r0 = l.rolagem();
                for (v, i) in (r0..l.resultados.len()).take(VIS_LOJA).enumerate() {
                    let (x, y, w, h) = caixa_loja(v);
                    let focado = i == l.foco;
                    self.preencher(
                        x as f32,
                        y as f32,
                        w as f32,
                        h as f32,
                        18.0,
                        if focado { TURQUESA } else { VIDRO },
                        if focado { 255 } else { 16 },
                    );
                    let (ct, cd) = if focado {
                        (ESCURO_FOCO, 0x0A3A36)
                    } else {
                        (TEXTO, APAGADO)
                    };
                    let it = &l.resultados[i];
                    self.texto(x + 24, y + 10, 24, ct, 255, &it.nome);
                    let mut resumo = it.resumo.clone();
                    while !resumo.is_empty() && self.fonte.largura(&resumo, 17) > w - 220 {
                        resumo.pop();
                    }
                    if resumo.len() < it.resumo.len() {
                        resumo.push('…');
                    }
                    self.texto(x + 24, y + 44, 17, cd, 255, &resumo);
                    let instalado = l.instalado(&it.id);
                    let estado = if instalado {
                        "instalado".to_string()
                    } else {
                        format!("{} MB", it.mb)
                    };
                    let tw = self.fonte.largura(&estado, 18);
                    self.texto(
                        x + w - 24 - tw,
                        y + 26,
                        18,
                        if instalado && !focado { BOM } else { cd },
                        255,
                        &estado,
                    );
                }
                self.rodape_loja(l, 600);
                let a = match l.resultados.get(l.foco) {
                    Some(it) if l.instalado(&it.id) => "Abrir",
                    _ => "Instalar",
                };
                self.dicas_lista(&[("A", a), ("Y", "Buscar"), ("X", "Atualizar"), ("B", "Sair")]);
            }
        }
    }

    /// Entrar na Steam: o QR do rhos-steam desenhado aqui, com as instruções ao lado.
    pub fn desenhar_login_steam(&mut self, l: &crate::login_steam::LoginSteam, st: &Status) {
        use crate::login_steam::{modulos_qr, FaseLogin};
        self.limpar();
        self.relogio(st);
        self.texto(190, 96, 32, TEXTO, 255, "Entrar na Steam");
        match &l.fase {
            FaseLogin::Conectando => {
                self.girando(LARGURA as f32 / 2.0, 340.0, 22.0, crate::sistema::quadro());
                self.texto_centro(0, 390, LARGURA, 22, APAGADO, "Falando com a Steam...");
                self.dicas_lista(&[("B", "Voltar")]);
            }
            FaseLogin::Qr(url) => {
                // QR em fundo branco (com a margem de 4 módulos que os leitores pedem)
                if let Some((lado, m)) = modulos_qr(url) {
                    let total = 360.0;
                    let px = (total / (lado as f32 + 8.0)).floor();
                    let tam = px * (lado as f32 + 8.0);
                    let (x0, y0) = (190.0, 160.0);
                    self.preencher(x0, y0, tam, tam, 12.0, 0xFFFFFF, 255);
                    for (i, escuro) in m.iter().enumerate() {
                        if *escuro {
                            let (cx, cy) = ((i % lado) as f32, (i / lado) as f32);
                            self.preencher(
                                x0 + (cx + 4.0) * px,
                                y0 + (cy + 4.0) * px,
                                px,
                                px,
                                0.0,
                                0x000000,
                                255,
                            );
                        }
                    }
                }
                let passos = [
                    "1. Abra o app Steam no celular",
                    "2. Toque no escudo (Steam Guard)",
                    "3. Escolha \"Escanear um QR code\"",
                    "4. Aponte para este código e aprove",
                ];
                for (i, p) in passos.iter().enumerate() {
                    self.texto(600, 190 + i as i32 * 52, 24, TEXTO, 255, p);
                }
                self.texto(
                    600,
                    420,
                    18,
                    APAGADO,
                    255,
                    "Sua senha nunca passa pelo RhOS.",
                );
                self.texto(600, 448, 18, APAGADO, 255, "O código se renova sozinho.");
                self.dicas_lista(&[("B", "Voltar")]);
            }
            FaseLogin::Pronto(c) => {
                self.texto_centro(0, 330, LARGURA, 30, BOM, &format!("Pronto, {c}!"));
                self.texto_centro(
                    0,
                    380,
                    LARGURA,
                    20,
                    APAGADO,
                    "Trazendo sua biblioteca para a aba Steam...",
                );
                self.dicas_lista(&[("A", "Continuar")]);
            }
            FaseLogin::Erro(m) => {
                self.texto_centro(0, 330, LARGURA, 26, RUIM, "Não deu para entrar");
                self.texto_centro(0, 380, LARGURA, 20, APAGADO, m);
                self.dicas_lista(&[("A", "Tentar de novo"), ("B", "Voltar")]);
            }
        }
    }

    /// Linha de andamento/mensagem da loja.
    fn rodape_loja(&mut self, l: &crate::loja::Loja, y: i32) {
        let Some(m) = l.ocupado.as_deref().or(l.mensagem.as_deref()) else {
            return;
        };
        let mut x = 190;
        if l.ocupado.is_some() {
            self.girando(202.0, y as f32 + 12.0, 10.0, crate::sistema::quadro());
            x = 222;
        }
        let cor = if l.erro && l.ocupado.is_none() {
            RUIM
        } else {
            APAGADO
        };
        self.texto(x, y, 20, cor, 255, m);
    }

    /// Tela inteira da primeira inicialização.
    pub fn desenhar_primeiro(&mut self, p: &Primeiro, st: &Status) {
        self.limpar();
        let passo = match p.fase {
            Fase::BoasVindas => 0,
            Fase::Wifi => 1,
            Fase::Atualizando => 2,
        };
        // Wi-Fi das Configurações: sem os passos do 1º boot
        if !p.modo_config {
            self.passos(passo);
        }
        self.relogio(st);
        match p.fase {
            Fase::BoasVindas => self.boas_vindas(),
            Fase::Wifi => match &p.wifi {
                FaseWifi::Lista => self.lista_redes(p),
                FaseWifi::Senha {
                    ssid,
                    texto,
                    ver,
                    teclado,
                } => self.senha(ssid, texto, *ver, teclado),
                FaseWifi::Conectando { ssid } => self.conectando(ssid),
                FaseWifi::Erro { ssid, msg } => self.erro_wifi(ssid, msg),
            },
            Fase::Atualizando => self.atualizando(p),
        }
    }
}

#[cfg(test)]
mod testes {
    use super::*;
    use crate::estado::Entrada;
    use crate::primeiro::{Preparo, RedeVista, Resposta};

    #[test]
    fn desenha_todas_as_telas_do_primeiro_boot() {
        let Ok(mut t) = Tela::nova() else { return }; // sem fonte no sistema de testes: pula
        let st = Status {
            hora: "12:34".into(),
            bateria: None,
            aviso: None,
        };
        let mut p = Primeiro::default();
        t.desenhar_primeiro(&p, &st);
        p.entrada(Entrada::A);
        t.desenhar_primeiro(&p, &st); // procurando
        let redes = (0..9)
            .map(|i| RedeVista {
                ssid: format!("Rede {i}"),
                sinal: (i * 11) as u8,
                segura: i % 2 == 0,
                em_uso: false,
            })
            .collect();
        p.resposta(Resposta::Redes(Ok(redes)));
        for _ in 0..8 {
            p.entrada(Entrada::Baixo);
        }
        t.desenhar_primeiro(&p, &st); // lista rolada
        p.entrada(Entrada::A);
        for c in "uma senha bem comprida que passa da largura do campo de texto".chars() {
            p.entrada(Entrada::Caractere(c));
        }
        t.desenhar_primeiro(&p, &st); // senha comprida
        p.fase = crate::primeiro::Fase::Atualizando;
        p.preparo = Preparo {
            feitas: vec![true, true, false],
            linha: Some("Baixando as camadas de DirectX (3/4)".into()),
            tudo: false,
            progresso: vec![],
        };
        t.desenhar_primeiro(&p, &st);
    }

    #[test]
    fn desenha_a_loja() {
        use crate::loja::{ItemLoja, Loja, RespostaLoja};
        let Ok(mut t) = Tela::nova() else { return };
        let st = Status {
            hora: "12:34".into(),
            bateria: None,
            aviso: None,
        };
        let (mut l, _) = Loja::abrir(false, vec!["b.0".into()]);
        t.desenhar_loja(&l, &st); // baixando o catálogo
        l.resposta(RespostaLoja::Catalogo(Ok("pronto".into())));
        for c in "um termo de busca bem comprido que passa do campo".chars() {
            l.entrada(Entrada::Caractere(c));
        }
        t.desenhar_loja(&l, &st);
        l.entrada(Entrada::Mais);
        let v = (0..8)
            .map(|i| ItemLoja {
                nome: format!("App {i}"),
                id: format!("b.{i}"),
                versao: "1".into(),
                mb: "3.4".into(),
                resumo: "resumo bem comprido ".repeat(12),
            })
            .collect();
        l.resposta(RespostaLoja::Resultados(Ok(v)));
        for _ in 0..7 {
            l.entrada(Entrada::Baixo);
        }
        t.desenhar_loja(&l, &st); // rolada
        l.entrada(Entrada::A);
        t.desenhar_loja(&l, &st); // instalando
        l.resposta(RespostaLoja::Instalado(Err("sem internet".into())));
        t.desenhar_loja(&l, &st);
    }

    #[test]
    fn desenha_o_login_da_steam() {
        use crate::login_steam::{FaseLogin, LoginSteam};
        let Ok(mut t) = Tela::nova() else { return };
        let st = Status {
            hora: "12:34".into(),
            bateria: None,
            aviso: None,
        };
        let mut l = LoginSteam {
            fase: FaseLogin::Conectando,
        };
        t.desenhar_login_steam(&l, &st);
        l.fase = FaseLogin::Erro("a Steam não respondeu (confira a internet)".into());
        t.desenhar_login_steam(&l, &st);
        l.fase = FaseLogin::Pronto("rho".into());
        t.desenhar_login_steam(&l, &st);
        l.fase = FaseLogin::Qr("https://s.team/q/1/2861597823736587312".into());
        t.desenhar_login_steam(&l, &st);
        if let Some(png) = std::env::var_os("RHOS_TESTE_PNG") {
            t.pix.save_png(png).unwrap();
        }
    }
}
