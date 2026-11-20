//! rhos-runtime: Runtime Manager do RhOS.
//!
//!   rhos-runtime status
//!   rhos-runtime android iniciar | parar | congelar | descongelar | abrir <pacote>
//!   rhos-runtime android apps | instalar <arquivo.apk> | instalar-novos   (o Android fica escondido)
//!   rhos-runtime steam iniciar | parar | jogar <appid> | instalar <appid>
//!   rhos-runtime fechar                                     fecha a Steam e o Android (HOME segurado)
//!   rhos-runtime jogo resolver <id> <plataforma>            mostra rota, energia e ambiente
//!   rhos-runtime jogo jogar <id> <plataforma> -- <comando>  roda em modo jogo
//!   rhos-runtime video <https://... | /arquivo>              vídeo em modo jogo (mpv, sem AV1)
//!
//! <plataforma>: linux-arm64 | linux-x86 | windows
//! Perfis: /etc/rhos/jogos/padrao.toml + /etc/rhos/jogos/<id>.toml
//! Capacidades: /run/rhos/plataforma.toml (detectado no boot pelo rhos-plataforma) e
//! /etc/rhos/plataforma.toml (ajuste manual, palavra final): vulkan = "1.3", ntsync, fsync
//! Ambiente base: /usr/share/rhos/rhos-steam.env

mod cgroup;
mod exec;
mod profile;
mod runtime;

use profile::{Capacidades, Perfil, Plataforma};
use std::path::PathBuf;
use std::process::ExitCode;

fn etc() -> PathBuf {
    std::env::var_os("RHOS_ETC")
        .map(PathBuf::from)
        .unwrap_or_else(|| "/etc/rhos".into())
}

fn capacidades() -> Capacidades {
    let dev = std::env::var_os("RHOS_DEV")
        .map(PathBuf::from)
        .unwrap_or_else(|| "/dev".into());
    let run = std::env::var_os("RHOS_RUN")
        .map(PathBuf::from)
        .unwrap_or_else(|| "/run/rhos".into());
    capacidades_em(&etc(), &run, &dev)
}

/// Capacidades da plataforma, em camadas: padrão (trilha A, Vulkan 1.2) → ntsync do kernel
/// (/dev/ntsync) → o que o rhos-plataforma detectou no boot (/run/rhos/plataforma.toml) →
/// ajuste manual (/etc/rhos/plataforma.toml), que tem a palavra final.
fn capacidades_em(
    etc: &std::path::Path,
    run: &std::path::Path,
    dev: &std::path::Path,
) -> Capacidades {
    #[derive(serde::Deserialize, Default)]
    #[serde(default)]
    struct C {
        vulkan: Option<String>,
        ntsync: Option<bool>,
        fsync: Option<bool>,
    }
    let mut cap = Capacidades {
        ntsync: dev.join("ntsync").exists(),
        ..Capacidades::default()
    };
    for arquivo in [run.join("plataforma.toml"), etc.join("plataforma.toml")] {
        let Ok(t) = std::fs::read_to_string(&arquivo) else {
            continue;
        };
        let Ok(c) = toml::from_str::<C>(&t) else {
            eprintln!("rhos-runtime: {} inválido; ignorado", arquivo.display());
            continue;
        };
        if let Some((a, b)) = c.vulkan.as_deref().and_then(|v| v.split_once('.')) {
            if let (Ok(a), Ok(b)) = (a.parse(), b.parse()) {
                cap.vulkan = (a, b);
            }
        }
        cap.ntsync = c.ntsync.unwrap_or(cap.ntsync);
        cap.fsync = c.fsync.unwrap_or(cap.fsync);
    }
    cap
}

fn perfil(id: &str) -> Result<Perfil, String> {
    if !id
        .chars()
        .all(|c| c.is_ascii_alphanumeric() || c == '-' || c == '_')
    {
        return Err(format!("id de jogo inválido: {id}"));
    }
    let dir = etc().join("jogos");
    let mut p = Perfil::default();
    for f in [dir.join("padrao.toml"), dir.join(format!("{id}.toml"))] {
        if f.exists() {
            p = p.sobre(&Perfil::carregar(&f)?);
        }
    }
    Ok(p)
}

fn env_base() -> Vec<(String, String)> {
    let f = std::env::var_os("RHOS_STEAM_ENV")
        .map(PathBuf::from)
        .unwrap_or_else(|| "/usr/share/rhos/rhos-steam.env".into());
    std::fs::read_to_string(f)
        .map(|t| profile::ler_env(&t))
        .unwrap_or_default()
}

fn uso() -> ExitCode {
    eprintln!(
        "{}",
        include_str!("main.rs")
            .lines()
            .take_while(|l| l.starts_with("//!"))
            .skip(1)
            .map(|l| l.trim_start_matches("//!"))
            .collect::<Vec<_>>()
            .join("\n")
    );
    ExitCode::from(2)
}

fn main() -> ExitCode {
    let a: Vec<String> = std::env::args().skip(1).collect();
    let s: Vec<&str> = a.iter().map(String::as_str).collect();
    let runner = exec::SystemRunner;
    let cg_root = std::env::var_os("RHOS_CGROUP_ROOT")
        .map(PathBuf::from)
        .unwrap_or_else(|| "/sys/fs/cgroup".into());
    let mut cfg = runtime::Config::default();
    let base = env_base();
    if let Some((_, f)) = base.iter().find(|(k, _)| k == "RHOS_STEAM_FLAGS") {
        cfg.steam_flags = f.split_whitespace().map(String::from).collect();
    }
    let rt = runtime::Runtime {
        run: &runner,
        cg: cgroup::Cgroups::new(cg_root),
        cfg,
    };

    let r: Result<(), String> = match s.as_slice() {
        ["status"] => {
            println!("android={}", rt.android_estado());
            Ok(())
        }
        ["android", "iniciar"] => rt.android_iniciar().map_err(|e| e.to_string()),
        ["android", "parar"] => rt.android_parar().map_err(|e| e.to_string()),
        ["android", "congelar"] => rt.android_congelar().map_err(|e| e.to_string()),
        ["android", "descongelar"] => rt.android_descongelar().map_err(|e| e.to_string()),
        ["android", "abrir", pacote] => rt.android_abrir(pacote).map_err(|e| e.to_string()),
        ["android", "apps"] => rt
            .android_apps()
            .map(|v| v.iter().for_each(|(n, p)| println!("{n}\t{p}")))
            .map_err(|e| e.to_string()),
        ["android", "instalar", apk] => rt.android_instalar(apk).map_err(|e| e.to_string()),
        ["android", "instalar-novos"] => rt.android_instalar_novos().map_err(|e| e.to_string()),
        ["steam", "iniciar"] => rt.steam_iniciar(&base).map_err(|e| e.to_string()),
        ["steam", "jogar", id] => match id.parse::<u32>() {
            Ok(id) => rt
                .steam_url(&base, &format!("steam://rungameid/{id}"))
                .map_err(|e| e.to_string()),
            Err(_) => Err(format!("appid inválido: {id}")),
        },
        ["steam", "instalar", id] => match id.parse::<u32>() {
            Ok(id) => rt
                .steam_url(&base, &format!("steam://install/{id}"))
                .map_err(|e| e.to_string()),
            Err(_) => Err(format!("appid inválido: {id}")),
        },
        ["steam", "parar"] => rt.steam_parar().map_err(|e| e.to_string()),
        ["fechar"] => rt.fechar_apps().map_err(|e| e.to_string()),
        ["video", endereco] => rt.video(endereco).map(|_| ()).map_err(|e| e.to_string()),
        ["jogo", "resolver", id, plat] | ["jogo", "jogar", id, plat, "--", ..] => {
            let Some(plat) = Plataforma::parse(plat) else {
                return uso();
            };
            match perfil(id) {
                Err(e) => Err(e),
                Ok(p) => {
                    let plano = profile::resolver(&p, plat, &capacidades(), &base);
                    for w in &plano.avisos {
                        eprintln!("aviso: {w}");
                    }
                    if s[1] == "resolver" {
                        // saída fechada (ex.: `| head`) não é erro
                        use std::io::Write;
                        let mut o = std::io::stdout().lock();
                        let _ = writeln!(
                            o,
                            "rota={:?} proton={} energia={}",
                            plano.rota,
                            plano.proton.as_deref().unwrap_or("-"),
                            plano.perfil_energia
                        );
                        for (k, v) in &plano.env {
                            if writeln!(o, "{k}={v}").is_err() {
                                break;
                            }
                        }
                        Ok(())
                    } else {
                        let cmd: Vec<String> = a[5..].to_vec();
                        match rt.jogar(&plano, &cmd) {
                            Ok(true) => Ok(()),
                            Ok(false) => Err("o jogo terminou com erro".into()),
                            Err(e) => Err(e.to_string()),
                        }
                    }
                }
            }
        }
        _ => return uso(),
    };
    match r {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("rhos-runtime: {e}");
            ExitCode::FAILURE
        }
    }
}

#[cfg(test)]
mod testes {
    use super::capacidades_em;

    #[test]
    fn camadas_padrao_kernel_detectado_e_manual() {
        let t = std::env::temp_dir().join(format!("rhos-cap-{}", std::process::id()));
        let (etc, run, dev) = (t.join("etc"), t.join("run"), t.join("dev"));
        for d in [&etc, &run, &dev] {
            std::fs::create_dir_all(d).unwrap();
        }
        let c = capacidades_em(&etc, &run, &dev);
        assert!(!c.ntsync, "sem /dev/ntsync (trilha A)");
        assert_eq!(c.vulkan, (1, 2), "sem detecção, Vulkan fica no mínimo");
        std::fs::write(dev.join("ntsync"), "").unwrap();
        assert!(
            capacidades_em(&etc, &run, &dev).ntsync,
            "com /dev/ntsync (trilha B)"
        );
        std::fs::write(run.join("plataforma.toml"), "vulkan = \"1.3\"\n").unwrap();
        assert_eq!(
            capacidades_em(&etc, &run, &dev).vulkan,
            (1, 3),
            "detectado no boot"
        );
        std::fs::write(
            etc.join("plataforma.toml"),
            "vulkan = \"1.2\"\nntsync = false\n",
        )
        .unwrap();
        let c = capacidades_em(&etc, &run, &dev);
        assert_eq!(c.vulkan, (1, 2), "o manual tem a palavra final");
        assert!(!c.ntsync);
        std::fs::write(etc.join("plataforma.toml"), "isto não é toml = = =").unwrap();
        assert_eq!(
            capacidades_em(&etc, &run, &dev).vulkan,
            (1, 3),
            "manual inválido é ignorado"
        );
        std::fs::remove_dir_all(&t).unwrap();
    }
}
