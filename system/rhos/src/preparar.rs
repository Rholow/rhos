//! rhos preparar: na 1ª vez com rede, baixa o que não pode ir na imagem (proprietário ou grande demais),
//! cada parte conferida por hash pelo próprio script que a baixa:
//!   1. cliente Steam 1776387948 (rhos-steam-cliente, na pasta do usuário rhos)
//!   2. Proton 11 ARM64 A57 + camadas DXVK-Sarek/VKD3D (rhos-proton-camadas)
//!   3. imagem Android LineageOS 20 GAPPS (rhos-waydroid-imagem)
//!
//! Cada etapa feita fica marcada em /var/lib/rhos/preparado/<etapa> e não se repete. Sem rede, a etapa
//! falha e o serviço tenta de novo depois (rhos-preparar.service, Restart=on-failure).
//! Andamento em /run/rhos/preparo (uma linha), que a interface mostra.
//! Testes: RHOS_PREPARO_DIR troca /var/lib/rhos/preparado, RHOS_RUN troca /run/rhos e
//! RHOS_PREPARO_ETAPAS troca as etapas ("nome=comando args;nome2=...", sem shell).

use std::fs;
use std::path::PathBuf;
use std::process::Command;

pub struct Etapa {
    pub nome: String,
    pub titulo: String,
    pub cmd: Vec<String>,
}

const LIBEXEC: &str = "/usr/libexec/rhos";

fn etapas() -> Vec<Etapa> {
    if let Ok(e) = std::env::var("RHOS_PREPARO_ETAPAS") {
        return e
            .split(';')
            .filter_map(|p| p.split_once('='))
            .map(|(n, c)| Etapa {
                nome: n.into(),
                titulo: n.into(),
                cmd: c.split_whitespace().map(String::from).collect(),
            })
            .collect();
    }
    let s = |v: &[&str]| v.iter().map(|x| x.to_string()).collect::<Vec<_>>();
    let compat = "/var/home/rhos/.local/share/Steam/compatibilitytools.d";
    vec![
        Etapa {
            nome: "steam-cliente".into(),
            titulo: "Instalando a Steam".into(),
            // na pasta do usuário da sessão (o cliente roda como ele)
            cmd: s(&[
                "runuser",
                "-u",
                "rhos",
                "--",
                &format!("{LIBEXEC}/rhos-steam-cliente"),
                "instalar",
            ]),
        },
        Etapa {
            nome: "proton".into(),
            titulo: "Instalando o Proton (jogos de Windows)".into(),
            cmd: s(&[
                "runuser",
                "-u",
                "rhos",
                "--",
                &format!("{LIBEXEC}/rhos-proton-camadas"),
                "baixar-proton-a57",
                compat,
            ]),
        },
        Etapa {
            nome: "camadas".into(),
            titulo: "Instalando as camadas de DirectX".into(),
            cmd: s(&[&format!("{LIBEXEC}/rhos-proton-camadas"), "baixar"]),
        },
        Etapa {
            nome: "android".into(),
            titulo: "Preparando o Android".into(),
            cmd: s(&[&format!("{LIBEXEC}/rhos-waydroid-imagem"), "instalar"]),
        },
    ]
}

fn dir_marcas() -> PathBuf {
    PathBuf::from(
        std::env::var("RHOS_PREPARO_DIR").unwrap_or_else(|_| "/var/lib/rhos/preparado".into()),
    )
}

fn arquivo_status() -> PathBuf {
    PathBuf::from(std::env::var("RHOS_RUN").unwrap_or_else(|_| "/run/rhos".into())).join("preparo")
}

fn status(txt: &str) {
    let f = arquivo_status();
    if let Some(d) = f.parent() {
        let _ = fs::create_dir_all(d);
    }
    let tmp = f.with_extension("tmp");
    if fs::write(&tmp, format!("{txt}\n")).is_ok() {
        let _ = fs::rename(&tmp, &f);
    }
}

pub fn rodar(_args: &[String]) -> Result<(), String> {
    let marcas = dir_marcas();
    fs::create_dir_all(&marcas).map_err(|e| format!("{}: {e}", marcas.display()))?;
    let lista = etapas();
    let total = lista.len();
    let mut falhou = Vec::new();
    for (i, e) in lista.iter().enumerate() {
        let marca = marcas.join(&e.nome);
        if marca.exists() {
            continue;
        }
        status(&format!("{} ({}/{total})", e.titulo, i + 1));
        eprintln!("rhos-preparar: {}: {}", e.nome, e.cmd.join(" "));
        let prog = crate::progresso::pasta();
        let _ = fs::create_dir_all(&prog);
        let _ = fs::write(prog.join(&e.nome), "0\n");
        let ok = Command::new(&e.cmd[0])
            .args(&e.cmd[1..])
            .env("RHOS_ETAPA", &e.nome)
            .status()
            .map(|s| s.success())
            .unwrap_or(false);
        if ok {
            let _ = fs::write(&marca, "");
        } else {
            eprintln!(
                "rhos-preparar: {} falhou (sem rede?); tento de novo depois",
                e.nome
            );
            falhou.push(e.nome.clone());
        }
    }
    if falhou.is_empty() {
        let _ = fs::write(marcas.join("tudo"), "");
        let _ = fs::remove_file(arquivo_status());
        eprintln!("rhos-preparar: tudo pronto");
        Ok(())
    } else {
        status(&format!(
            "Sem internet para terminar: {} (tenta de novo sozinho)",
            falhou.join(", ")
        ));
        Err(format!("faltou: {}", falhou.join(", ")))
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    // um teste só: as variáveis de ambiente são do processo inteiro (testes em paralelo brigariam)
    #[test]
    fn etapas_padrao_marca_e_nova_tentativa() {
        let _trava = crate::TRAVA_PROGRAMAS_FALSOS
            .lock()
            .unwrap_or_else(|e| e.into_inner());
        std::env::remove_var("RHOS_PREPARO_ETAPAS");
        let n: Vec<String> = etapas().into_iter().map(|e| e.nome).collect();
        assert_eq!(n, ["steam-cliente", "proton", "camadas", "android"]);

        let d = std::env::temp_dir().join(format!("rhos-prep-{}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        std::env::set_var("RHOS_PREPARO_DIR", d.join("marcas"));
        std::env::set_var("RHOS_RUN", d.join("run"));
        std::env::set_var("RHOS_PREPARO_ETAPAS", "a=true;b=false;c=true");
        assert!(rodar(&[]).is_err(), "b falhou");
        assert!(
            d.join("marcas/a").exists()
                && d.join("marcas/c").exists()
                && !d.join("marcas/b").exists()
        );
        assert!(fs::read_to_string(d.join("run/preparo"))
            .unwrap()
            .contains("b"));
        // b passa a funcionar: só ela roda (a e c já estão marcadas)
        std::env::set_var("RHOS_PREPARO_ETAPAS", "a=false;b=true;c=false");
        assert!(rodar(&[]).is_ok());
        assert!(!d.join("run/preparo").exists(), "tudo pronto: o aviso some");
        assert!(
            d.join("marcas/tudo").exists(),
            "marca final para o serviço não rodar mais"
        );
        fs::remove_dir_all(&d).unwrap();
        std::env::remove_var("RHOS_PREPARO_ETAPAS");
    }
}
