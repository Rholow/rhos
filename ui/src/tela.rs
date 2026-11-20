//! Desenho da interface (visual "Linha" da 2.x, aprovado pelo dono): fundo escuro com degradê e
//! dither (sem faixas no OLED), turquesa de destaque, abas em texto com sublinhado, relógio e bateria.
//! Tudo em software (tiny-skia + fontdue) numa tela lógica de 1280x720.

use crate::estado::{Estado, ABAS, ALTURA, LARGURA, MARGEM};
use std::collections::HashMap;
use tiny_skia::{Color, FillRule, Paint, PathBuilder, Pixmap, Rect, Transform};

pub const TURQUESA: u32 = 0x19D3C5;
pub const TURQUESA_CLARO: u32 = 0x7FF3EA;
pub const TEXTO: u32 = 0xEAF6F5;
pub const APAGADO: u32 = 0x8FA6A4;
pub const FRACO: u32 = 0x52696A;
pub const RUIM: u32 = 0xFF6464;
pub const BOM: u32 = 0x53E39B;
const ESCURO_FOCO: u32 = 0x041615;

/// Fontes procuradas, na ordem (a imagem traz a Noto Sans; o PC de testes costuma ter Ubuntu ou DejaVu).
const FONTES: [&str; 6] = [
    "/usr/share/fonts/google-noto-vf/NotoSans[wght].ttf",
    "/usr/share/fonts/google-noto/NotoSans-Regular.ttf",
    "/usr/share/fonts/google-noto-sans-fonts/NotoSans-Regular.ttf",
    "/usr/share/fonts/truetype/ubuntu/UbuntuSans[wdth,wght].ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
];

pub struct Fonte {
    fonte: fontdue::Font,
    cache: HashMap<(char, u32), (fontdue::Metrics, Vec<u8>)>,
}

impl Fonte {
    pub fn carregar() -> Result<Self, String> {
        let caminho = std::env::var("RHOS_UI_FONTE").ok();
        let lista: Vec<String> = caminho
            .into_iter()
            .chain(FONTES.iter().map(|s| s.to_string()))
            .collect();
        for p in &lista {
            if let Ok(bytes) = std::fs::read(p) {
                let fonte = fontdue::Font::from_bytes(bytes, fontdue::FontSettings::default())
                    .map_err(|e| format!("{p}: {e}"))?;
                return Ok(Self {
                    fonte,
                    cache: HashMap::new(),
                });
            }
        }
        Err(format!(
            "nenhuma fonte encontrada (procurei {})",
            lista.join(", ")
        ))
    }

    fn glifo(&mut self, c: char, px: u32) -> &(fontdue::Metrics, Vec<u8>) {
        let f = &self.fonte;
        self.cache
            .entry((c, px))
            .or_insert_with(|| f.rasterize(c, px as f32))
    }

    pub fn largura(&mut self, texto: &str, px: u32) -> i32 {
        texto
            .chars()
            .map(|c| self.glifo(c, px).0.advance_width)
            .sum::<f32>()
            .round() as i32
    }
}

fn cor(rgb: u32, alfa: u8) -> Color {
    Color::from_rgba8((rgb >> 16) as u8, (rgb >> 8) as u8, rgb as u8, alfa)
}

pub struct Tela {
    pub pix: Pixmap,
    fundo: Pixmap,
    pub fonte: Fonte,
    capas: crate::capas::Capas,
}

/// Fundo da 2.x: dois brilhos suaves (turquesa no alto à esquerda, azul embaixo à direita) + dither 4x4.
fn gerar_fundo() -> Pixmap {
    let mut p = Pixmap::new(LARGURA as u32, ALTURA as u32).expect("pixmap");
    let dados = p.data_mut();
    for y in 0..ALTURA {
        for x in 0..LARGURA {
            let (dx, dy) = ((x as f32 - 220.0) / 900.0, (y as f32 + 120.0) / 620.0);
            let a = 1.0 - (dx * dx + dy * dy);
            let (ex, ey) = ((x as f32 - 1180.0) / 760.0, (y as f32 - 760.0) / 520.0);
            let b = 1.0 - (ex * ex + ey * ey);
            let (mut r, mut g, mut bl) = (4.0f32, 7.0f32, 8.0f32);
            if a > 0.0 {
                r += a * a * 4.0;
                g += a * a * 30.0;
                bl += a * a * 30.0;
            }
            if b > 0.0 {
                r += b * b * 3.0;
                g += b * b * 10.0;
                bl += b * b * 22.0;
            }
            let d = if ((x & 3) * 4 + (y & 3)) % 3 == 0 {
                1.0
            } else {
                0.0
            };
            let i = ((y * LARGURA + x) * 4) as usize;
            dados[i] = (r + d) as u8;
            dados[i + 1] = (g + d) as u8;
            dados[i + 2] = (bl + d) as u8;
            dados[i + 3] = 255;
        }
    }
    p
}

/// Caminho de retângulo com cantos arredondados (raio limitado à metade do lado menor).
fn retangulo_redondo(x: f32, y: f32, w: f32, h: f32, r: f32) -> Option<tiny_skia::Path> {
    let r = r.min(w / 2.0).min(h / 2.0);
    let k = 0.552_284_8 * r; // aproximação de quarto de círculo por cúbica
    let mut pb = PathBuilder::new();
    pb.move_to(x + r, y);
    pb.line_to(x + w - r, y);
    pb.cubic_to(x + w - r + k, y, x + w, y + r - k, x + w, y + r);
    pb.line_to(x + w, y + h - r);
    pb.cubic_to(x + w, y + h - r + k, x + w - r + k, y + h, x + w - r, y + h);
    pb.line_to(x + r, y + h);
    pb.cubic_to(x + r - k, y + h, x, y + h - r + k, x, y + h - r);
    pb.line_to(x, y + r);
    pb.cubic_to(x, y + r - k, x + r - k, y, x + r, y);
    pb.close();
    pb.finish()
}

pub struct Status {
    pub hora: String,
    /// Bateria em % e se está carregando (None no PC sem bateria).
    pub bateria: Option<(u8, bool)>,
    /// Faixa de aviso embaixo: ação que falhou ou o preparo da 1ª vez (baixando Steam, Android...).
    pub aviso: Option<String>,
}

impl Tela {
    pub fn nova() -> Result<Self, String> {
        Ok(Self {
            pix: Pixmap::new(LARGURA as u32, ALTURA as u32).ok_or("pixmap")?,
            fundo: gerar_fundo(),
            fonte: Fonte::carregar()?,
            capas: Default::default(),
        })
    }

    #[allow(clippy::too_many_arguments)] // retângulo + raio + cor + alfa: mais claro assim que numa struct
    pub(crate) fn preencher(&mut self, x: f32, y: f32, w: f32, h: f32, r: f32, rgb: u32, alfa: u8) {
        let mut paint = Paint::default();
        paint.set_color(cor(rgb, alfa));
        paint.anti_alias = true;
        if r <= 0.0 {
            if let Some(rect) = Rect::from_xywh(x, y, w, h) {
                self.pix
                    .fill_rect(rect, &paint, Transform::identity(), None);
            }
        } else if let Some(p) = retangulo_redondo(x, y, w, h, r) {
            self.pix
                .fill_path(&p, &paint, FillRule::Winding, Transform::identity(), None);
        }
    }

    pub(crate) fn circulo(&mut self, cx: f32, cy: f32, r: f32, rgb: u32, alfa: u8) {
        let mut paint = Paint::default();
        paint.set_color(cor(rgb, alfa));
        paint.anti_alias = true;
        if let Some(p) = PathBuilder::from_circle(cx, cy, r) {
            self.pix
                .fill_path(&p, &paint, FillRule::Winding, Transform::identity(), None);
        }
    }

    /// Texto com a linha de base em `y + px` (topo aproximado em `y`). Devolve a largura.
    pub fn texto(&mut self, x: i32, y: i32, px: u32, rgb: u32, alfa: u8, s: &str) -> i32 {
        let (w, h) = (self.pix.width() as i32, self.pix.height() as i32);
        let base = y + px as i32;
        let mut cx = x as f32;
        let (cr, cg, cb) = (
            (rgb >> 16) as u8 as u32,
            (rgb >> 8) as u8 as u32,
            rgb as u8 as u32,
        );
        for ch in s.chars() {
            let (m, bits) = self.fonte.glifo(ch, px).clone();
            let gx = cx.round() as i32 + m.xmin;
            let gy = base - m.height as i32 - m.ymin;
            let dados = self.pix.data_mut();
            for j in 0..m.height as i32 {
                for i in 0..m.width as i32 {
                    let (px_x, px_y) = (gx + i, gy + j);
                    if px_x < 0 || px_y < 0 || px_x >= w || px_y >= h {
                        continue;
                    }
                    let cobertura =
                        bits[(j * m.width as i32 + i) as usize] as u32 * alfa as u32 / 255;
                    if cobertura == 0 {
                        continue;
                    }
                    let o = ((px_y * w + px_x) * 4) as usize;
                    let inv = 255 - cobertura;
                    dados[o] = ((cr * cobertura + dados[o] as u32 * inv) / 255) as u8;
                    dados[o + 1] = ((cg * cobertura + dados[o + 1] as u32 * inv) / 255) as u8;
                    dados[o + 2] = ((cb * cobertura + dados[o + 2] as u32 * inv) / 255) as u8;
                    dados[o + 3] = 255;
                }
            }
            cx += m.advance_width;
        }
        cx.round() as i32 - x
    }

    pub(crate) fn texto_centro(&mut self, x: i32, y: i32, w: i32, px: u32, rgb: u32, s: &str) {
        let tw = self.fonte.largura(s, px);
        self.texto(x + (w - tw) / 2, y, px, rgb, 255, s);
    }

    /// Marca do RhOS: anel turquesa aberto com um ponto (a mesma da 2.x).
    pub(crate) fn marca(&mut self, cx: f32, cy: f32, r: f32) {
        let mut paint = Paint::default();
        paint.set_color(cor(TURQUESA, 255));
        paint.anti_alias = true;
        let mut pb = PathBuilder::new();
        pb.push_circle(cx, cy, r);
        pb.push_circle(cx, cy, r * 0.74);
        if let Some(p) = pb.finish() {
            self.pix
                .fill_path(&p, &paint, FillRule::EvenOdd, Transform::identity(), None);
        }
        self.circulo(
            cx + 0.644 * r * 0.87,
            cy - 0.765 * r * 0.87,
            r * 0.24,
            TURQUESA_CLARO,
            255,
        );
    }

    fn barra(&mut self, est: &mut Estado, st: &Status) {
        self.marca((MARGEM + 14) as f32, 44.0, 13.0);
        let mut x = MARGEM + 60;
        est.faixas_abas.clear();
        for (i, nome) in ABAS.iter().enumerate() {
            let w = self.fonte.largura(nome, 22);
            let c = if i == est.aba { TEXTO } else { 0x6F8786 };
            self.texto(x, 30, 22, c, 255, nome);
            if i == est.aba {
                self.preencher(x as f32, 62.0, w as f32, 3.0, 1.0, TURQUESA, 255);
            }
            est.faixas_abas.push((x, w));
            x += w + 30;
        }
        // relógio e bateria à direita
        let mut xr = LARGURA - MARGEM;
        if let Some((cap, carregando)) = st.bateria {
            let c = if cap <= 15 && !carregando {
                RUIM
            } else if carregando {
                BOM
            } else {
                TEXTO
            };
            xr -= 30;
            self.preencher(xr as f32, 35.0, 27.0, 15.0, 4.0, APAGADO, 255);
            self.preencher(xr as f32 + 2.0, 37.0, 23.0, 11.0, 3.0, 0x0A1213, 255);
            self.preencher(xr as f32 + 28.0, 39.0, 3.0, 7.0, 1.0, APAGADO, 255);
            let w = (21.0 * cap as f32 / 100.0).max(2.0);
            self.preencher(xr as f32 + 3.0, 38.0, w, 9.0, 2.0, c, 255);
            let t = format!("{cap}%");
            xr -= self.fonte.largura(&t, 18) + 8;
            self.texto(xr, 32, 18, APAGADO, 255, &t);
        }
        let hw = self.fonte.largura(&st.hora, 26);
        xr -= 28 + hw;
        self.texto(xr, 26, 26, TEXTO, 255, &st.hora);
    }

    fn cartoes(&mut self, est: &Estado) {
        let rol = est.rolagem();
        for (i, c) in est.cartoes().iter().enumerate() {
            let (x, y, w, h) = crate::estado::caixa_cartao_rolada(i, rol);
            // fora da área dos cartões (rolado para cima ou abaixo da faixa de dicas): não desenha
            if y < 100 || y + h > ALTURA - 70 {
                continue;
            }
            let focado = i == est.foco && !est.painel;
            // sombra, corpo de vidro e, no foco, a borda turquesa
            self.preencher(
                x as f32 + 4.0,
                y as f32 + 8.0,
                w as f32,
                h as f32,
                22.0,
                0x000000,
                90,
            );
            if let Some(p) = &c.capa {
                if self.cartao_com_capa(p, (x, y, w, h), focado, c) {
                    continue;
                }
            }
            self.preencher(
                x as f32,
                y as f32,
                w as f32,
                h as f32,
                22.0,
                if focado { TURQUESA } else { 0xFFFFFF },
                if focado { 255 } else { 16 },
            );
            let (ct, cd) = if focado {
                (ESCURO_FOCO, 0x0A3A36)
            } else {
                (TEXTO, APAGADO)
            };
            self.texto(x + 24, y + h - 78, 28, ct, 255, &c.titulo);
            self.texto(x + 24, y + h - 40, 18, cd, 255, &c.detalhe);
        }
    }

    /// Cartão de jogo: a capa da Steam com cantos redondos, faixa escura embaixo para o nome e, no foco,
    /// a borda turquesa. Falso se a imagem não abriu (o cartão vira o comum).
    fn cartao_com_capa(
        &mut self,
        p: &std::path::Path,
        (x, y, w, h): (i32, i32, i32, i32),
        focado: bool,
        c: &crate::estado::Cartao,
    ) -> bool {
        let (xf, yf, wf, hf) = (x as f32, y as f32, w as f32, h as f32);
        if self.capas.obter(p, w as u32, h as u32).is_none() {
            return false;
        }
        if focado {
            self.preencher(
                xf - 5.0,
                yf - 5.0,
                wf + 10.0,
                hf + 10.0,
                26.0,
                TURQUESA,
                255,
            );
        }
        if let (Some(img), Some(caminho)) = (
            self.capas.obter(p, w as u32, h as u32),
            retangulo_redondo(xf, yf, wf, hf, 22.0),
        ) {
            let paint = Paint {
                shader: tiny_skia::Pattern::new(
                    img.as_ref(),
                    tiny_skia::SpreadMode::Pad,
                    tiny_skia::FilterQuality::Nearest,
                    1.0,
                    Transform::from_translate(xf, yf),
                ),
                anti_alias: true,
                ..Default::default()
            };
            self.pix.fill_path(
                &caminho,
                &paint,
                FillRule::Winding,
                Transform::identity(),
                None,
            );
        }
        // faixa escura embaixo (degradê) para o nome ler bem em qualquer capa
        if let (Some(r), Some(g)) = (
            retangulo_redondo(xf, yf + hf - 92.0, wf, 92.0, 22.0),
            tiny_skia::LinearGradient::new(
                tiny_skia::Point::from_xy(0.0, yf + hf - 92.0),
                tiny_skia::Point::from_xy(0.0, yf + hf),
                vec![
                    tiny_skia::GradientStop::new(0.0, Color::from_rgba8(0, 0, 0, 0)),
                    tiny_skia::GradientStop::new(1.0, Color::from_rgba8(0, 0, 0, 220)),
                ],
                tiny_skia::SpreadMode::Pad,
                Transform::identity(),
            ),
        ) {
            let paint = Paint {
                shader: g,
                anti_alias: true,
                ..Default::default()
            };
            self.pix
                .fill_path(&r, &paint, FillRule::Winding, Transform::identity(), None);
        }
        let mut t = c.titulo.clone();
        while !t.is_empty() && self.fonte.largura(&t, 26) > w - 48 {
            t.pop();
        }
        if t.len() < c.titulo.len() {
            t.push('…');
        }
        self.texto(x + 24, y + h - 70, 26, TEXTO, 255, &t);
        self.texto(
            x + 24,
            y + h - 34,
            16,
            if focado { TURQUESA } else { APAGADO },
            255,
            &c.detalhe,
        );
        true
    }

    fn dicas(&mut self, est: &Estado) {
        let y = ALTURA - 52;
        let dicas: &[(&str, &str)] = if est.painel {
            &[("B", "Fechar")]
        } else {
            &[("A", "Abrir"), ("Y", "Painel rápido"), ("L R", "Abas")]
        };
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

    fn painel(&mut self) {
        // escurece a tela e abre o cartão do painel rápido (Y)
        self.preencher(0.0, 0.0, LARGURA as f32, ALTURA as f32, 0.0, 0x000000, 150);
        let (w, h) = (560.0, 300.0);
        let (x, y) = ((LARGURA as f32 - w) / 2.0, (ALTURA as f32 - h) / 2.0);
        self.preencher(x + 6.0, y + 10.0, w, h, 30.0, 0x000000, 120);
        self.preencher(x, y, w, h, 30.0, 0x0D1517, 255);
        self.texto_centro(
            x as i32,
            y as i32 + 28,
            w as i32,
            30,
            TEXTO,
            "Painel rápido",
        );
        self.texto_centro(
            x as i32,
            y as i32 + 120,
            w as i32,
            20,
            APAGADO,
            "Wi-Fi, Bluetooth, volume e brilho",
        );
        self.texto_centro(
            x as i32,
            y as i32 + 156,
            w as i32,
            20,
            APAGADO,
            "chegam na próxima versão da interface",
        );
    }

    fn faixa_aviso(&mut self, txt: &str) {
        let y = ALTURA - 56;
        let w = (self.fonte.largura(txt, 18) + 44).min(LARGURA - 2 * MARGEM - 420);
        self.preencher(MARGEM as f32, y as f32, w as f32, 34.0, 17.0, 0x0D1517, 235);
        self.circulo(MARGEM as f32 + 18.0, y as f32 + 17.0, 5.0, TURQUESA, 255);
        self.texto(MARGEM + 32, y + 6, 18, TEXTO, 255, txt);
    }

    /// Volta ao fundo (degradê com dither).
    /// Indicador de volume (como na 2.x): caixa no alto, ao centro, com a barra e o número.
    pub fn indicador_volume(&mut self, v: Option<u8>) {
        let (x, y, w, h) = (440.0, 24.0, 400.0, 64.0);
        self.preencher(x, y, w, h, 18.0, 0x101820, 250);
        match v {
            Some(p) => {
                self.texto(468, 41, 24, 0xFFFFFF, 255, "Volume");
                let (bx, by, bw) = (580.0, 51.0, 180.0);
                self.preencher(bx, by, bw, 10.0, 5.0, 0x3A4A55, 255);
                if p > 0 {
                    self.preencher(
                        bx,
                        by,
                        (bw * p as f32 / 100.0).max(10.0),
                        10.0,
                        5.0,
                        0x1ED6C5,
                        255,
                    );
                }
                self.texto(778, 42, 22, 0xFFFFFF, 255, &format!("{p}"));
            }
            None => self.texto_centro(x as i32, 41, w as i32, 24, 0xFFFFFF, "Sem saída de som"),
        }
    }

    /// Tela toda preta (a interface atrás de um app: nada dela pode vazar).
    pub fn limpar_preto(&mut self) {
        self.pix.fill(tiny_skia::Color::BLACK);
    }

    pub(crate) fn limpar(&mut self) {
        self.pix.data_mut().copy_from_slice(self.fundo.data());
    }

    /// Desenha a tela inteira para o estado atual.
    pub fn desenhar(&mut self, est: &mut Estado, st: &Status) {
        self.limpar();
        self.barra(est, st);
        self.cartoes(est);
        self.dicas(est);
        if let Some(a) = &st.aviso {
            self.faixa_aviso(a);
        }
        if est.painel {
            self.painel();
        }
    }

    /// Copia para um buffer XRGB8888 do Wayland (little-endian: B, G, R, X).
    pub fn copiar_xrgb(&self, destino: &mut [u8]) {
        for (o, i) in destino
            .chunks_exact_mut(4)
            .zip(self.pix.data().chunks_exact(4))
        {
            o[0] = i[2];
            o[1] = i[1];
            o[2] = i[0];
            o[3] = 255;
        }
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    fn tela() -> Option<Tela> {
        Tela::nova().ok() // sem fonte no sistema de testes: pula
    }

    #[test]
    fn aba_steam_com_capas() {
        // capa de verdade só se houver um JPEG (RHOS_TESTE_JPG); a PNG sai em RHOS_TESTE_PNG para conferir
        let Some(mut t) = tela() else { return };
        let jpg = std::env::var_os("RHOS_TESTE_JPG").map(std::path::PathBuf::from);
        let st = Status {
            hora: "12:34".into(),
            bateria: None,
            aviso: None,
        };
        let jogo = |appid, nome: &str, capa: Option<std::path::PathBuf>| crate::steam::Jogo {
            appid,
            nome: nome.into(),
            capa,
            tamanho: 3_500_000_000,
            instalado: true,
        };
        let mut e = Estado {
            aba: crate::estado::ABA_STEAM,
            foco: 2,
            jogos: vec![
                jogo(1, "Hollow Knight", jpg.clone()),
                jogo(
                    2,
                    "Um jogo com um nome comprido demais para o cartão",
                    jpg.clone(),
                ),
                jogo(3, "Sem capa", None),
                jogo(4, "Capa quebrada", Some("/nao/existe.jpg".into())),
            ],
            ..Default::default()
        };
        t.desenhar(&mut e, &st);
        e.foco = 3;
        t.desenhar(&mut e, &st);
        if let Some(png) = std::env::var_os("RHOS_TESTE_PNG") {
            t.pix.save_png(png).unwrap();
        }
    }

    #[test]
    fn desenha_todas_as_abas_e_o_painel() {
        let Some(mut t) = tela() else { return };
        let st = Status {
            hora: "12:34".into(),
            bateria: Some((80, false)),
            aviso: Some("Baixando a Steam (1/4)".into()),
        };
        for aba in 0..ABAS.len() {
            let mut e = Estado {
                aba,
                ..Default::default()
            };
            t.desenhar(&mut e, &st);
            assert_eq!(
                e.faixas_abas.len(),
                ABAS.len(),
                "faixas de toque preenchidas"
            );
            assert!(
                e.faixas_abas.windows(2).all(|w| w[0].0 < w[1].0),
                "abas em ordem"
            );
        }
        let mut e = Estado {
            painel: true,
            ..Default::default()
        };
        t.desenhar(&mut e, &st);
    }

    #[test]
    fn copia_para_xrgb_troca_r_e_b() {
        let Some(mut t) = tela() else { return };
        t.pix.fill(Color::from_rgba8(10, 20, 30, 255));
        let mut buf = vec![0u8; (LARGURA * ALTURA * 4) as usize];
        t.copiar_xrgb(&mut buf);
        assert_eq!(&buf[0..4], &[30, 20, 10, 255]);
    }

    #[test]
    fn foco_pinta_o_cartao_de_turquesa() {
        let Some(mut t) = tela() else { return };
        let mut e = Estado::default();
        t.desenhar(
            &mut e,
            &Status {
                hora: "--:--".into(),
                bateria: None,
                aviso: None,
            },
        );
        let (x, y, _, _) = crate::estado::caixa_cartao(0);
        let i = (((y + 10) * LARGURA + x + 30) * 4) as usize;
        let d = t.pix.data();
        assert_eq!(
            (d[i], d[i + 1], d[i + 2]),
            (0x19, 0xD3, 0xC5),
            "cartão focado em turquesa"
        );
    }
}
