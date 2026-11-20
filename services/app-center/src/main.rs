//! rhos-loja atualizar          baixa o índice do F-Droid e grava o catálogo local (só o que roda no RhOS)
//! rhos-loja buscar <termo>     busca no catálogo local (nome<TAB>id<TAB>versão<TAB>MB<TAB>resumo)
//! rhos-loja instalar <pacote>  do catálogo: baixa, confere SHA-256 e instala nativo (rhos apk)
//! rhos-loja instalados         pacotes já instalados
use rhos_loja::fdroid;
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
    rhos_loja::ponte::Ponte {
        exec,
        cache: pasta_cache(),
    }
}

fn main() -> ExitCode {
    let a: Vec<String> = std::env::args().skip(1).collect();
    let exec = rhos_loja::ponte::ExecutorReal;
    let r: Result<(), String> = match a.iter().map(String::as_str).collect::<Vec<_>>().as_slice() {
        ["atualizar"] => atualizar(),
        ["buscar", termo] => {
            let apps = rhos_loja::catalogo::ler(&arquivo_catalogo());
            if apps.is_empty() {
                Err("catálogo vazio: rode rhos-loja atualizar".into())
            } else {
                for x in rhos_loja::catalogo::buscar(&apps, termo, 40) {
                    let mb = x
                        .apk
                        .as_ref()
                        .map(|k| k.tamanho as f64 / 1_048_576.0)
                        .unwrap_or(0.0);
                    println!(
                        "{}\t{}\t{}\t{mb:.1}\t{}",
                        x.nome,
                        x.id,
                        x.versao.as_deref().unwrap_or("-"),
                        x.resumo
                    );
                }
                Ok(())
            }
        }
        ["instalar", id] => rhos_loja::catalogo::ler(&arquivo_catalogo())
            .into_iter()
            .find(|x| x.id == *id)
            .ok_or_else(|| format!("{id} não está no catálogo (rode rhos-loja atualizar)"))
            .and_then(|app| {
                ponte(&exec)
                    .instalar_fdroid(&app)
                    .map_err(|e| e.to_string())
            }),
        ["instalados"] => ponte(&exec)
            .instalados()
            .map(|v| v.iter().for_each(|p| println!("{p}")))
            .map_err(|e| e.to_string()),
        _ => {
            eprintln!("uso: rhos-loja atualizar | buscar <termo> | instalar <pacote> | instalados");
            return ExitCode::from(2);
        }
    };
    match r {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("rhos-loja: {e}");
            ExitCode::FAILURE
        }
    }
}
