//! Catálogo local da loja (F-Droid) para o console: o index-v2.json do F-Droid tem dezenas de MB e ler
//! isso a cada busca no Cortex-A57 seria lento. O "rhos-loja atualizar" baixa o índice uma vez, filtra o que
//! roda NATIVO no RhOS (ATL, ARM64) e guarda só o necessário num TSV pequeno; buscar e instalar leem dele.
//! Uma linha por app: id, nome, resumo, url do APK, sha256, tamanho, versão (TAB entre os campos).

use crate::fdroid::{Apk, App};
use std::fs;
use std::path::Path;

/// Tira TAB e quebras de linha (separadores do TSV) de um texto.
fn limpo(s: &str) -> String {
    s.replace(['\t', '\n', '\r'], " ").trim().to_string()
}

pub fn gravar(apps: &[App], destino: &Path) -> std::io::Result<usize> {
    let mut t = String::new();
    let mut n = 0;
    for a in apps {
        let Some(apk) = &a.apk else { continue };
        t.push_str(&format!(
            "{}\t{}\t{}\t{}\t{}\t{}\t{}\n",
            limpo(&a.id),
            limpo(&a.nome),
            limpo(&a.resumo),
            limpo(&apk.url),
            limpo(&apk.sha256),
            apk.tamanho,
            limpo(a.versao.as_deref().unwrap_or(""))
        ));
        n += 1;
    }
    if let Some(d) = destino.parent() {
        fs::create_dir_all(d)?;
    }
    let tmp = destino.with_extension("tmp");
    fs::write(&tmp, t)?;
    fs::rename(&tmp, destino)?;
    Ok(n)
}

pub fn ler(origem: &Path) -> Vec<App> {
    fs::read_to_string(origem)
        .unwrap_or_default()
        .lines()
        .filter_map(|l| {
            let c: Vec<&str> = l.split('\t').collect();
            if c.len() < 7 {
                return None;
            }
            Some(App {
                id: c[0].to_string(),
                nome: c[1].to_string(),
                resumo: c[2].to_string(),
                licenca: None,
                categorias: vec![],
                versao: Some(c[6].to_string()).filter(|v| !v.is_empty()),
                versao_codigo: 0,
                apk: Some(Apk {
                    url: c[3].to_string(),
                    sha256: c[4].to_string(),
                    tamanho: c[5].parse().unwrap_or(0),
                }),
            })
        })
        .collect()
}

/// Busca simples sem diferença de maiúsculas/acentos comuns: nome primeiro, depois resumo e id.
pub fn buscar(apps: &[App], termo: &str, limite: usize) -> Vec<App> {
    let norm = |s: &str| {
        s.to_lowercase()
            .chars()
            .map(|c| match c {
                'á' | 'à' | 'â' | 'ã' => 'a',
                'é' | 'ê' => 'e',
                'í' => 'i',
                'ó' | 'ô' | 'õ' => 'o',
                'ú' => 'u',
                'ç' => 'c',
                o => o,
            })
            .collect::<String>()
    };
    let t = norm(termo.trim());
    if t.is_empty() {
        return vec![];
    }
    let mut v: Vec<(u8, &App)> = apps
        .iter()
        .filter_map(|a| {
            let nome = norm(&a.nome);
            let pos = if nome == t {
                0
            } else if nome.starts_with(&t) {
                1
            } else if nome.contains(&t) {
                2
            } else if norm(&a.resumo).contains(&t) || a.id.to_lowercase().contains(&t) {
                3
            } else {
                return None;
            };
            Some((pos, a))
        })
        .collect();
    v.sort_by(|a, b| {
        a.0.cmp(&b.0)
            .then_with(|| a.1.nome.to_lowercase().cmp(&b.1.nome.to_lowercase()))
    });
    v.into_iter().take(limite).map(|(_, a)| a.clone()).collect()
}

#[cfg(test)]
mod testes {
    use super::*;

    fn app(id: &str, nome: &str, resumo: &str) -> App {
        App {
            id: id.into(),
            nome: nome.into(),
            resumo: resumo.into(),
            licenca: None,
            categorias: vec![],
            versao: Some("1.0".into()),
            versao_codigo: 1,
            apk: Some(Apk {
                url: format!("https://f-droid.org/repo/{id}_1.apk"),
                sha256: "a".repeat(64),
                tamanho: 10,
            }),
        }
    }

    #[test]
    fn grava_le_e_busca() {
        let d = std::env::temp_dir().join(format!("rhos-catalogo-{}", std::process::id()));
        let f = d.join("catalogo.tsv");
        let apps = vec![
            app("net.newpipe.newpipe", "NewPipe", "YouTube leve"),
            app("org.videolan.vlc", "VLC", "Player de\tvídeo"),
            app("x.y", "Outro", "faz pipe de dados"),
        ];
        assert_eq!(gravar(&apps, &f).unwrap(), 3);
        let lidos = ler(&f);
        assert_eq!(lidos.len(), 3);
        assert_eq!(
            lidos[1].resumo, "Player de vídeo",
            "TAB do texto não quebra o TSV"
        );
        let r = buscar(&lidos, "pipe", 10);
        assert_eq!(
            r[0].nome, "NewPipe",
            "nome que começa com o termo vem antes do resumo"
        );
        assert_eq!(r.len(), 2);
        assert_eq!(buscar(&lidos, "VIDEO", 10)[0].id, "org.videolan.vlc");
        assert!(buscar(&lidos, "  ", 10).is_empty());
        fs::remove_dir_all(&d).unwrap();
    }
}
