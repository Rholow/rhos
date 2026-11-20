//! RhOS App Center (aba Loja): índice F-Droid v2 + busca unificada com origem de cada app.
pub mod busca;
pub mod catalogo;
pub mod fdroid;
pub mod ponte;

use busca::{Fonte, Provedor};
use fdroid::App;
use serde::Deserialize;

/// Resultados vindos do lado Android (ponte da Play Store / Aurora dentro do contêiner),
/// gravados como JSON simples. A ponte em si roda no Android e ainda é pendente.
pub struct ProvedorCache {
    pub fonte: Fonte,
    pub apps: Vec<App>,
}

#[derive(Deserialize)]
struct AppCache {
    id: String,
    nome: String,
    #[serde(default)]
    resumo: String,
    #[serde(default)]
    versao: Option<String>,
}

impl ProvedorCache {
    pub fn de_json(fonte: Fonte, json: &str) -> Result<Self, String> {
        let v: Vec<AppCache> =
            serde_json::from_str(json).map_err(|e| format!("cache {}: {e}", fonte.rotulo()))?;
        let apps = v
            .into_iter()
            .filter(|a| {
                a.id.chars()
                    .all(|c| c.is_ascii_alphanumeric() || c == '.' || c == '_')
            })
            .map(|a| App {
                id: a.id,
                nome: a.nome,
                resumo: a.resumo,
                licenca: None,
                categorias: vec![],
                versao: a.versao,
                versao_codigo: 0,
                apk: None,
            })
            .collect();
        Ok(Self { fonte, apps })
    }
}

impl Provedor for ProvedorCache {
    fn fonte(&self) -> Fonte {
        self.fonte
    }
    fn buscar(&self, termo: &str) -> Vec<App> {
        let t = busca::normalizar(termo);
        self.apps
            .iter()
            .filter(|a| {
                busca::normalizar(&a.nome).contains(&t)
                    || a.id.to_lowercase().contains(&t)
                    || busca::normalizar(&a.resumo).contains(&t)
            })
            .cloned()
            .collect()
    }
}
