//! rhos-runtime: Runtime Manager do RhOS.
//!
//!   rhos-runtime status
//!   rhos-runtime android iniciar | parar | congelar | descongelar | abrir <pacote>
//!   rhos-runtime steam iniciar | parar
//!   rhos-runtime jogo resolver <id> <plataforma>            mostra rota, energia e ambiente
//!   rhos-runtime jogo jogar <id> <plataforma> -- <comando>  roda em modo jogo
//!
//! <plataforma>: linux-arm64 | linux-x86 | windows
//! Perfis: /etc/rhos/jogos/padrao.toml + /etc/rhos/jogos/<id>.toml
//! Capacidades: /etc/rhos/plataforma.toml (vulkan = "1.2", ntsync = false, fsync = true);
//! sem o arquivo, o ntsync vem de /dev/ntsync (trilha B) e o Vulkan fica no mínimo (1.2)
//! Ambiente base: /usr/share/rhos/rhos-steam.env

mod cgroup;
mod exec;
mod profile;
mod runtime;

use profile::{Capacidades, Perfil, Plataforma};
use std::path::PathBuf;
use std::process::ExitCode;

fn etc() -> PathBuf {
    std::env::var_os("RHOS_ETC").map(PathBuf::from).unwrap_or_else(|| "/etc/rhos".into())
}

fn capacidades() -> Capacidades {
    let dev = std::env::var_os("RHOS_DEV").map(PathBuf::from).unwrap_or_else(|| "/dev".into());
    capacidades_em(&etc(), &dev)
}

/// Capacidades da plataforma. O ntsync é detectado pelo próprio kernel (/dev/ntsync existe na
/// trilha B); o plataforma.toml, se existir, tem a palavra final em tudo.
fn capacidades_em(etc: &std::path::Path, dev: &std::path::Path) -> Capacidades {
    #[derive(serde::Deserialize, Default)]
    #[serde(default)]
    struct C {
        vulkan: Option<String>,
        ntsync: Option<bool>,
        fsync: Option<bool>,
    }
    let mut cap = Capacidades { ntsync: dev.join("ntsync").exists(), ..Capacidades::default() };
    if let Ok(t) = std::fs::read_to_string(etc.join("plataforma.toml")) {
        if let Ok(c) = toml::from_str::<C>(&t) {
            if let Some((a, b)) = c.vulkan.as_deref().and_then(|v| v.split_once('.')) {
                if let (Ok(a), Ok(b)) = (a.parse(), b.parse()) {
                    cap.vulkan = (a, b);
                }
            }
            cap.ntsync = c.ntsync.unwrap_or(cap.ntsync);
            cap.fsync = c.fsync.unwrap_or(cap.fsync);
        }
    }
    cap
}

fn perfil(id: &str) -> Result<Perfil, String> {
    if !id.chars().all(|c| c.is_ascii_alphanumeric() || c == '-' || c == '_') {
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
    let f = std::env::var_os("RHOS_STEAM_ENV").map(PathBuf::from).unwrap_or_else(|| "/usr/share/rhos/rhos-steam.env".into());
    std::fs::read_to_string(f).map(|t| profile::ler_env(&t)).unwrap_or_default()
}

fn uso() -> ExitCode {
    eprintln!("{}", include_str!("main.rs").lines().take(11).skip(1).map(|l| l.trim_start_matches("//!")).collect::<Vec<_>>().join("\n"));
    ExitCode::from(2)
}

fn main() -> ExitCode {
    let a: Vec<String> = std::env::args().skip(1).collect();
    let s: Vec<&str> = a.iter().map(String::as_str).collect();
    let runner = exec::SystemRunner;
    let cg_root = std::env::var_os("RHOS_CGROUP_ROOT").map(PathBuf::from).unwrap_or_else(|| "/sys/fs/cgroup".into());
    let mut cfg = runtime::Config::default();
    let base = env_base();
    if let Some((_, f)) = base.iter().find(|(k, _)| k == "RHOS_STEAM_FLAGS") {
        cfg.steam_flags = f.split_whitespace().map(String::from).collect();
    }
    let rt = runtime::Runtime { run: &runner, cg: cgroup::Cgroups::new(cg_root), cfg };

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
        ["steam", "iniciar"] => rt.steam_iniciar(&base).map_err(|e| e.to_string()),
        ["steam", "parar"] => rt.steam_parar().map_err(|e| e.to_string()),
        ["jogo", "resolver", id, plat] | ["jogo", "jogar", id, plat, "--", ..] => {
            let Some(plat) = Plataforma::parse(plat) else { return uso() };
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
                        let _ = writeln!(o, "rota={:?} proton={} energia={}", plano.rota, plano.proton.as_deref().unwrap_or("-"), plano.perfil_energia);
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
    fn ntsync_vem_do_kernel_e_o_arquivo_manda() {
        let t = std::env::temp_dir().join(format!("rhos-cap-{}", std::process::id()));
        let (etc, dev) = (t.join("etc"), t.join("dev"));
        std::fs::create_dir_all(&etc).unwrap();
        std::fs::create_dir_all(&dev).unwrap();
        assert!(!capacidades_em(&etc, &dev).ntsync, "sem /dev/ntsync (trilha A)");
        std::fs::write(dev.join("ntsync"), "").unwrap();
        let c = capacidades_em(&etc, &dev);
        assert!(c.ntsync, "com /dev/ntsync (trilha B)");
        assert_eq!(c.vulkan, (1, 2), "Vulkan fica no mínimo sem o arquivo");
        std::fs::write(etc.join("plataforma.toml"), "vulkan = \"1.3\"\nntsync = false\n").unwrap();
        let c = capacidades_em(&etc, &dev);
        assert!(!c.ntsync, "o arquivo tem a palavra final");
        assert_eq!(c.vulkan, (1, 3));
        std::fs::remove_dir_all(&t).unwrap();
    }
}
