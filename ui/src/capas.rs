//! Capas dos jogos (JPEG do cache da Steam) já no tamanho do cartão: decodifica uma vez (com a redução
//! do próprio JPEG, 1/2, 1/4 ou 1/8, que poupa o Cortex-A57), recorta em "cover" e guarda; cada quadro
//! depois é só uma cópia.

use std::collections::HashMap;
use std::path::{Path, PathBuf};
use tiny_skia::{FilterQuality, Pixmap, PixmapPaint, Transform};

#[derive(Default)]
pub struct Capas {
    /// None = arquivo que não deu para ler (não tenta de novo a cada quadro).
    mapa: HashMap<(PathBuf, u32, u32), Option<Pixmap>>,
}

fn decodificar(p: &Path, w: u32, h: u32) -> Option<Pixmap> {
    let f = std::fs::File::open(p).ok()?;
    let mut d = jpeg_decoder::Decoder::new(std::io::BufReader::new(f));
    d.read_info().ok()?;
    // pede ao decodificador o menor tamanho que ainda cobre o cartão
    d.scale(w.min(u16::MAX as u32) as u16, h.min(u16::MAX as u32) as u16)
        .ok()?;
    let px = d.decode().ok()?;
    let info = d.info()?;
    let (sw, sh) = (info.width as u32, info.height as u32);
    let mut src = Pixmap::new(sw, sh)?;
    let dst = src.data_mut();
    match info.pixel_format {
        jpeg_decoder::PixelFormat::RGB24 => {
            for (o, i) in dst.chunks_exact_mut(4).zip(px.chunks_exact(3)) {
                o.copy_from_slice(&[i[0], i[1], i[2], 255]);
            }
        }
        jpeg_decoder::PixelFormat::L8 => {
            for (o, &l) in dst.chunks_exact_mut(4).zip(px.iter()) {
                o.copy_from_slice(&[l, l, l, 255]);
            }
        }
        _ => return None,
    }
    let mut saida = Pixmap::new(w, h)?;
    let s = (w as f32 / sw as f32).max(h as f32 / sh as f32);
    let (dx, dy) = (
        (w as f32 - sw as f32 * s) / 2.0,
        (h as f32 - sh as f32 * s) / 2.0,
    );
    let paint = PixmapPaint {
        quality: FilterQuality::Bilinear,
        ..Default::default()
    };
    saida.draw_pixmap(
        0,
        0,
        src.as_ref(),
        &paint,
        Transform::from_scale(s, s).post_translate(dx, dy),
        None,
    );
    Some(saida)
}

impl Capas {
    pub fn obter(&mut self, p: &Path, w: u32, h: u32) -> Option<&Pixmap> {
        self.mapa
            .entry((p.to_path_buf(), w, h))
            .or_insert_with(|| decodificar(p, w, h))
            .as_ref()
    }
}
