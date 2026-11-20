//! Busca unificada da aba Loja: junta as fontes e mostra de onde vem cada app.
//! Ordem de preferência (Fase 5): Play Store > F-Droid > Aurora (experimental).

use crate::fdroid::App;

#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
pub enum Fonte {
    Play,
    FDroid,
    Aurora,
}

impl Fonte {
    pub fn rotulo(self) -> &'static str {
        match self {
            Fonte::Play => "Play Store",
            Fonte::FDroid => "F-Droid",
            Fonte::Aurora => "Aurora (experimental)",
        }
    }
}

pub trait Provedor {
    fn fonte(&self) -> Fonte;
    fn buscar(&self, termo: &str) -> Vec<App>;
}

/// F-Droid: busca no índice em cache (sem rede e sem abrir o Android).
pub struct FDroidLocal {
    pub apps: Vec<App>,
}

impl Provedor for FDroidLocal {
    fn fonte(&self) -> Fonte {
        Fonte::FDroid
    }
    fn buscar(&self, termo: &str) -> Vec<App> {
        self.apps
            .iter()
            .filter(|a| pontuar(a, &normalizar(termo)) > 0)
            .cloned()
            .collect()
    }
}

#[derive(Debug, Clone, PartialEq)]
pub struct Resultado {
    pub app: App,
    /// Todas as fontes onde o app existe, na ordem de preferência. A primeira é a usada para instalar.
    pub fontes: Vec<Fonte>,
    pub pontos: u32,
}

/// Minúsculas e sem acento, para "camera" achar "Câmera".
pub fn normalizar(s: &str) -> String {
    s.chars()
        .flat_map(char::to_lowercase)
        .map(|c| match c {
            'á' | 'à' | 'â' | 'ã' | 'ä' => 'a',
            'é' | 'è' | 'ê' | 'ë' => 'e',
            'í' | 'ì' | 'î' | 'ï' => 'i',
            'ó' | 'ò' | 'ô' | 'õ' | 'ö' => 'o',
            'ú' | 'ù' | 'û' | 'ü' => 'u',
            'ç' => 'c',
            c => c,
        })
        .collect()
}

/// Nome exato > começo do nome > contém no nome > id do pacote > resumo.
fn pontuar(a: &App, termo: &str) -> u32 {
    if termo.is_empty() {
        return 0;
    }
    let nome = normalizar(&a.nome);
    if nome == termo {
        100
    } else if nome.starts_with(termo) {
        80
    } else if nome.contains(termo) {
        60
    } else if a.id.to_lowercase().contains(termo) {
        40
    } else if normalizar(&a.resumo).contains(termo) {
        20
    } else {
        0
    }
}

pub fn buscar(provedores: &[&dyn Provedor], termo: &str) -> Vec<Resultado> {
    let t = normalizar(termo.trim());
    let mut out: Vec<Resultado> = Vec::new();
    let mut ordem: Vec<&&dyn Provedor> = provedores.iter().collect();
    ordem.sort_by_key(|p| p.fonte());
    for p in ordem {
        for app in p.buscar(&t) {
            let pts = pontuar(&app, &t).max(1);
            if let Some(r) = out.iter_mut().find(|r| r.app.id == app.id) {
                if !r.fontes.contains(&p.fonte()) {
                    r.fontes.push(p.fonte());
                }
                r.pontos = r.pontos.max(pts);
            } else {
                out.push(Resultado {
                    app,
                    fontes: vec![p.fonte()],
                    pontos: pts,
                });
            }
        }
    }
    out.sort_by(|a, b| {
        b.pontos
            .cmp(&a.pontos)
            .then_with(|| a.app.nome.cmp(&b.app.nome))
    });
    out
}
