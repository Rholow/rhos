//! Leitor do índice F-Droid v2 (`index-v2.json`), o mesmo formato do cliente oficial.
//! O índice fica em cache no cartão; a busca não precisa abrir o Android.

use serde::Deserialize;
use std::collections::BTreeMap;

type Loc = BTreeMap<String, String>;

#[derive(Deserialize)]
struct Indice {
    #[serde(default)]
    repo: Option<Repo>,
    #[serde(default)]
    packages: BTreeMap<String, Pacote>,
}

#[derive(Deserialize)]
struct Repo {
    address: String,
}

#[derive(Deserialize)]
struct Pacote {
    metadata: Metadados,
    #[serde(default)]
    versions: BTreeMap<String, Versao>,
}

#[derive(Deserialize, Default)]
#[serde(rename_all = "camelCase", default)]
struct Metadados {
    name: Loc,
    summary: Loc,
    license: Option<String>,
    categories: Vec<String>,
}

#[derive(Deserialize)]
struct Versao {
    manifest: Manifesto,
    file: Option<Arquivo>,
}

#[derive(Deserialize)]
struct Arquivo {
    name: String,
    sha256: String,
    #[serde(default)]
    size: u64,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct Manifesto {
    version_name: Option<String>,
    version_code: u64,
    #[serde(default)]
    uses_sdk: Option<UsesSdk>,
    #[serde(default)]
    nativecode: Vec<String>,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct UsesSdk {
    min_sdk_version: u32,
}

#[derive(Debug, Clone, PartialEq)]
pub struct App {
    pub id: String,
    pub nome: String,
    pub resumo: String,
    pub licenca: Option<String>,
    pub categorias: Vec<String>,
    pub versao: Option<String>,
    pub versao_codigo: u64,
    /// De onde baixar o APK (só F-Droid): URL completa, SHA-256 e tamanho do índice.
    pub apk: Option<Apk>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct Apk {
    pub url: String,
    pub sha256: String,
    pub tamanho: u64,
}

/// ABIs que a caixa do ATL executa: só ARM64 (não há bibliotecas de 32 bits na caixa; um app só com
/// armeabi-v7a instalaria e nunca abriria). Apps sem código nativo rodam em qualquer uma.
const ABIS_OK: [&str; 1] = ["arm64-v8a"];

/// Escolhe o texto na língua do usuário: pt-BR > pt > en-US > en > qualquer.
pub fn localizado(m: &Loc) -> String {
    for l in ["pt-BR", "pt", "en-US", "en"] {
        if let Some(v) = m.get(l) {
            let v = v.trim();
            if !v.is_empty() {
                return v.to_string();
            }
        }
    }
    m.values()
        .map(|v| v.trim())
        .find(|v| !v.is_empty())
        .unwrap_or("")
        .to_string()
}

/// Lê o índice e devolve só apps instaláveis: a versão mais nova que roda em ARM
/// (sem código nativo, ou com arm64-v8a/armeabi-v7a) e no Android do contêiner (`sdk_android`).
pub fn ler(json: &str, sdk_android: u32) -> Result<Vec<App>, String> {
    let idx: Indice =
        serde_json::from_str(json).map_err(|e| format!("índice F-Droid inválido: {e}"))?;
    let endereco = idx
        .repo
        .as_ref()
        .map(|r| r.address.trim_end_matches('/').to_string());
    let mut out = Vec::new();
    for (id, p) in idx.packages {
        let melhor = p
            .versions
            .values()
            .filter(|v| {
                v.manifest.nativecode.is_empty()
                    || v.manifest
                        .nativecode
                        .iter()
                        .any(|a| ABIS_OK.contains(&a.as_str()))
            })
            .filter(|v| {
                v.manifest
                    .uses_sdk
                    .as_ref()
                    .is_none_or(|u| u.min_sdk_version <= sdk_android)
            })
            .max_by_key(|v| v.manifest.version_code);
        let Some(v) = melhor else { continue };
        let nome = localizado(&p.metadata.name);
        out.push(App {
            nome: if nome.is_empty() { id.clone() } else { nome },
            resumo: localizado(&p.metadata.summary),
            licenca: p.metadata.license.clone(),
            categorias: p.metadata.categories.clone(),
            versao: v.manifest.version_name.clone(),
            versao_codigo: v.manifest.version_code,
            apk: match (&endereco, &v.file) {
                // só https, hash de 64 hex e caminho sem ".." (o índice vem da rede)
                (Some(base), Some(f))
                    if base.starts_with("https://")
                        && f.sha256.len() == 64
                        && f.sha256.chars().all(|c| c.is_ascii_hexdigit())
                        && !f.name.contains("..") =>
                {
                    Some(Apk {
                        url: format!("{base}{}", f.name),
                        sha256: f.sha256.to_lowercase(),
                        tamanho: f.size,
                    })
                }
                _ => None,
            },
            id,
        });
    }
    Ok(out)
}
