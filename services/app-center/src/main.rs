//! rhos-loja atualizar                                    baixa o índice do F-Droid e grava o catálogo local
//! rhos-loja buscar <termo>                                busca no catálogo local (nome<TAB>id<TAB>versão<TAB>MB<TAB>resumo)
//! rhos-loja instalar <pacote>                             do catálogo: baixa, confere SHA-256 e instala nativo
//! rhos-loja buscar <termo> [--fdroid index-v2.json] [--play cache.json] [--aurora cache.json] [--sdk N]
//! rhos-loja instalar <pacote> --fdroid index-v2.json      baixa, confere SHA-256 e instala no Android
//! rhos-loja abrir <pacote> play|aurora                    abre a página do app na loja
//! rhos-loja buscar-na-loja <termo> play|aurora             abre a busca da própria loja
//! rhos-loja instalados
use rhos_loja::busca::{self, FDroidLocal, Fonte, Provedor};
use rhos_loja::{fdroid, ProvedorCache};
use std::process::ExitCode;

/// Endereço do índice do repositório principal do F-Droid.
const INDICE_FDROID: &str = "https://f-droid.org/repo/index-v2.json";

fn pasta_cache() -> std::path::PathBuf {
    std::env::var_os("XDG_CACHE_HOME")
        .map(std::path::PathBuf::from)
        .unwrap_or_else(|| {
            std::path::PathBuf::from(std::env::var_os("HOME").unwrap_or_default()).join(".cache")
        })
        .join("rhos/loja")
}

fn arquivo_catalogo() -> std::path::PathBuf {
    pasta_cache().join("catalogo.tsv")
}

/// Baixa o index-v2.json, filtra o que roda no RhOS (ARM64, SDK 33) e grava o catálogo pequeno.
fn atualizar() -> Result<(), String> {
    let pasta = pasta_cache();
    std::fs::create_dir_all(&pasta).map_err(|e| e.to_string())?;
    let json = pasta.join("index-v2.json");
    let json_s = json.to_string_lossy().into_owned();
    println!("baixando o índice do F-Droid...");
    let ok = std::process::Command::new("curl")
        .args([
            "-fsSL",
            "--proto",
            "=https",
            "--retry",
            "3",
            "--compressed",
            "-o",
            &json_s,
            INDICE_FDROID,
        ])
        .status()
        .map_err(|e| e.to_string())?
        .success();
    if !ok {
        let _ = std::fs::remove_file(&json);
        return Err("não consegui baixar o índice do F-Droid (sem internet?)".into());
    }
    println!("montando o catálogo...");
    let texto = std::fs::read_to_string(&json).map_err(|e| e.to_string());
    let _ = std::fs::remove_file(&json);
    let apps = fdroid::ler(&texto?, 33)?;
    let n = rhos_loja::catalogo::gravar(&apps, &arquivo_catalogo()).map_err(|e| e.to_string())?;
    println!("pronto: {n} apps no catálogo");
    Ok(())
}

fn ponte(
    exec: &rhos_loja::ponte::ExecutorReal,
) -> rhos_loja::ponte::Ponte<'_, rhos_loja::ponte::ExecutorReal> {
    let cache = pasta_cache();
    rhos_loja::ponte::Ponte {
        exec,
        cache,
        iniciar_android: vec!["rhos-runtime".into(), "android".into(), "iniciar".into()],
    }
}

fn fonte(s: &str) -> Option<Fonte> {
    match s {
        "play" => Some(Fonte::Play),
        "aurora" => Some(Fonte::Aurora),
        _ => None,
    }
}

fn main() -> ExitCode {
    let a: Vec<String> = std::env::args().skip(1).collect();
    let exec = rhos_loja::ponte::ExecutorReal;
    let r: Option<Result<(), String>> =
        match a.iter().map(String::as_str).collect::<Vec<_>>().as_slice() {
            ["atualizar"] => Some(atualizar()),
            ["buscar", termo] => {
                let apps = rhos_loja::catalogo::ler(&arquivo_catalogo());
                if apps.is_empty() {
                    Some(Err("catálogo vazio: rode rhos-loja atualizar".into()))
                } else {
                    for x in rhos_loja::catalogo::buscar(&apps, termo, 40) {
                        let mb = x
                            .apk
                            .as_ref()
                            .map(|k| k.tamanho as f64 / 1_048_576.0)
                            .unwrap_or(0.0);
                        println!(
                            "{}	{}	{}	{mb:.1}	{}",
                            x.nome,
                            x.id,
                            x.versao.as_deref().unwrap_or("-"),
                            x.resumo
                        );
                    }
                    Some(Ok(()))
                }
            }
            ["instalar", id] => Some(
                rhos_loja::catalogo::ler(&arquivo_catalogo())
                    .into_iter()
                    .find(|x| x.id == *id)
                    .ok_or_else(|| format!("{id} não está no catálogo (rode rhos-loja atualizar)"))
                    .and_then(|app| {
                        ponte(&exec)
                            .instalar_fdroid(&app)
                            .map_err(|e| e.to_string())
                    }),
            ),
            ["instalar", id, "--fdroid", idx] => Some(
                std::fs::read_to_string(idx)
                    .map_err(|e| e.to_string())
                    .and_then(|j| fdroid::ler(&j, 33))
                    .and_then(|apps| {
                        apps.into_iter()
                            .find(|x| x.id == *id)
                            .ok_or_else(|| format!("{id} não está no índice F-Droid"))
                    })
                    .and_then(|app| {
                        ponte(&exec)
                            .instalar_fdroid(&app)
                            .map_err(|e| e.to_string())
                    }),
            ),
            ["abrir", id, f] => Some(
                fonte(f)
                    .ok_or("fonte: play|aurora".to_string())
                    .and_then(|f| ponte(&exec).abrir_na_loja(f, id).map_err(|e| e.to_string())),
            ),
            ["buscar-na-loja", t, f] => Some(
                fonte(f)
                    .ok_or("fonte: play|aurora".to_string())
                    .and_then(|f| ponte(&exec).buscar_na_loja(f, t).map_err(|e| e.to_string())),
            ),
            ["instalados"] => Some(
                ponte(&exec)
                    .instalados()
                    .map(|v| v.iter().for_each(|p| println!("{p}")))
                    .map_err(|e| e.to_string()),
            ),
            _ => None,
        };
    if let Some(r) = r {
        return match r {
            Ok(()) => ExitCode::SUCCESS,
            Err(e) => {
                eprintln!("rhos-loja: {e}");
                ExitCode::FAILURE
            }
        };
    }
    if a.first().map(String::as_str) != Some("buscar") || a.len() < 2 {
        eprintln!("uso: rhos-loja buscar <termo> [--fdroid idx] [--play cache] [--aurora cache] [--sdk 33] | instalar <pacote> --fdroid idx | abrir <pacote> play|aurora | buscar-na-loja <termo> play|aurora | instalados");
        return ExitCode::from(2);
    }
    let termo = &a[1];
    let mut sdk = 33u32; // Waydroid atual: Android 13
    let mut provs: Vec<Box<dyn Provedor>> = Vec::new();
    let mut i = 2;
    while i + 1 < a.len() {
        let txt = |p: &str| std::fs::read_to_string(p).map_err(|e| format!("{p}: {e}"));
        let r: Result<(), String> = match a[i].as_str() {
            "--sdk" => a[i + 1]
                .parse()
                .map(|v| sdk = v)
                .map_err(|_| "sdk inválido".into()),
            "--fdroid" => txt(&a[i + 1])
                .and_then(|j| fdroid::ler(&j, sdk))
                .map(|apps| provs.push(Box::new(FDroidLocal { apps }))),
            "--play" => txt(&a[i + 1])
                .and_then(|j| ProvedorCache::de_json(Fonte::Play, &j))
                .map(|p| provs.push(Box::new(p))),
            "--aurora" => txt(&a[i + 1])
                .and_then(|j| ProvedorCache::de_json(Fonte::Aurora, &j))
                .map(|p| provs.push(Box::new(p))),
            outro => Err(format!("opção desconhecida: {outro}")),
        };
        if let Err(e) = r {
            eprintln!("rhos-loja: {e}");
            return ExitCode::FAILURE;
        }
        i += 2;
    }
    let refs: Vec<&dyn Provedor> = provs.iter().map(|b| b.as_ref()).collect();
    for r in busca::buscar(&refs, termo) {
        let fontes: Vec<&str> = r.fontes.iter().map(|f| f.rotulo()).collect();
        println!(
            "{}\t{}\t{}\t[{}]",
            r.app.nome,
            r.app.id,
            r.app.versao.as_deref().unwrap_or("-"),
            fontes.join(", ")
        );
    }
    ExitCode::SUCCESS
}
