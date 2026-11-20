//! rhos apks-cartao: traz os APKs que o dono copiou no PC para rhos/apks na FAT do cartão (label RHOS)
//! para /var/lib/rhos/apks/novos, onde a interface os instala sozinha em segundo plano (rhos-runtime
//! android instalar-novos). Pedido do dono (20/11/2026): "só quero poder instalar os APKs", sem abrir o
//! Android. Roda no boot (rhos-apks-cartao.service), como root (a FAT só monta assim).
//! Cada APK copiado vai, no cartão, para rhos/apks/copiados (não é copiado de novo no próximo boot).
//! Testes: RHOS_APKS_FAT (pasta que faz o papel da FAT, sem montar) e RHOS_APKS_NOVOS.

use std::fs;
use std::os::unix::fs::PermissionsExt;
use std::path::{Path, PathBuf};
use std::process::Command;

/// UID/GID do usuário da sessão (sysusers: rhos = 1000).
const RHOS_UID: u32 = 1000;

fn destino() -> PathBuf {
    PathBuf::from(
        std::env::var("RHOS_APKS_NOVOS").unwrap_or_else(|_| "/var/lib/rhos/apks/novos".into()),
    )
}

/// Nome seguro para o arquivo copiado (sem barras, só o que o Android aceita num nome de arquivo).
pub fn nome_seguro(n: &str) -> Option<String> {
    let base = Path::new(n).file_name()?.to_string_lossy().into_owned();
    if !base.to_ascii_lowercase().ends_with(".apk") || base.starts_with('.') {
        return None;
    }
    Some(
        base.chars()
            .map(|c| {
                if c.is_ascii_alphanumeric() || ".-_".contains(c) {
                    c
                } else {
                    '_'
                }
            })
            .collect(),
    )
}

/// Copia os .apk de `fat`/rhos/apks para o destino e move cada original para rhos/apks/copiados.
fn trazer(fat: &Path) -> Result<usize, String> {
    let pasta = fat.join("rhos/apks");
    let Ok(rd) = fs::read_dir(&pasta) else {
        return Ok(0);
    };
    let dest = destino();
    fs::create_dir_all(&dest).map_err(|e| format!("{}: {e}", dest.display()))?;
    let copiados = pasta.join("copiados");
    let mut n = 0;
    for e in rd.flatten() {
        let p = e.path();
        if !p.is_file() {
            continue;
        }
        let Some(nome) = nome_seguro(&e.file_name().to_string_lossy()) else {
            continue;
        };
        let alvo = dest.join(&nome);
        fs::copy(&p, &alvo).map_err(|x| format!("{}: {x}", p.display()))?;
        let _ = fs::set_permissions(&alvo, fs::Permissions::from_mode(0o644));
        // a interface (usuário rhos) apaga cada um depois de instalar
        let c = std::ffi::CString::new(alvo.as_os_str().as_encoded_bytes())
            .map_err(|x| x.to_string())?;
        unsafe { libc::chown(c.as_ptr(), RHOS_UID, RHOS_UID) };
        let _ = fs::create_dir_all(&copiados);
        let _ = fs::rename(&p, copiados.join(e.file_name()));
        eprintln!("rhos-apks: {nome} trazido do cartão");
        n += 1;
    }
    Ok(n)
}

pub fn rodar(_args: &[String]) -> Result<(), String> {
    if let Ok(f) = std::env::var("RHOS_APKS_FAT") {
        return trazer(Path::new(&f)).map(|_| ());
    }
    let dev = Path::new("/dev/disk/by-label/RHOS");
    if !dev.exists() {
        return Ok(());
    }
    let ponto = PathBuf::from("/run/rhos/fat-apks");
    fs::create_dir_all(&ponto).map_err(|e| e.to_string())?;
    let montou = Command::new("mount")
        .args(["-t", "vfat", "-o", "rw,nosuid,nodev,noexec,umask=022"])
        .arg(dev)
        .arg(&ponto)
        .status()
        .map(|s| s.success())
        .unwrap_or(false);
    if !montou {
        return Err("não montei a FAT do cartão (LABEL=RHOS)".into());
    }
    // a pasta existe para o dono saber onde pôr os APKs (o sd.sh já cria; aqui só garante)
    let _ = fs::create_dir_all(ponto.join("rhos/apks"));
    let r = trazer(&ponto);
    unsafe { libc::sync() };
    let _ = Command::new("umount").arg(&ponto).status();
    match r {
        Ok(0) => Ok(()),
        Ok(n) => {
            println!("rhos-apks: {n} APK(s) do cartão prontos para instalar");
            Ok(())
        }
        Err(e) => Err(e),
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn so_apk_e_nome_limpo() {
        assert_eq!(nome_seguro("VLC 3.6.apk").as_deref(), Some("VLC_3.6.apk"));
        assert_eq!(nome_seguro("app.APK").as_deref(), Some("app.APK"));
        assert!(nome_seguro("leia.txt").is_none());
        assert!(nome_seguro(".oculto.apk").is_none());
        assert_eq!(nome_seguro("../../etc/x.apk").as_deref(), Some("x.apk"));
    }

    #[test]
    fn traz_do_cartao_e_move_o_original() {
        let d = std::env::temp_dir().join(format!("rhos-apks-{}", std::process::id()));
        fs::create_dir_all(d.join("fat/rhos/apks")).unwrap();
        fs::write(d.join("fat/rhos/apks/Meu App.apk"), b"PK").unwrap();
        fs::write(d.join("fat/rhos/apks/LEIA-ME.txt"), b"x").unwrap();
        std::env::set_var("RHOS_APKS_NOVOS", d.join("novos"));
        assert_eq!(trazer(&d.join("fat")).unwrap(), 1);
        assert!(d.join("novos/Meu_App.apk").is_file());
        assert!(
            d.join("fat/rhos/apks/copiados/Meu App.apk").is_file(),
            "o original sai do caminho"
        );
        assert!(d.join("fat/rhos/apks/LEIA-ME.txt").is_file());
        assert_eq!(trazer(&d.join("fat")).unwrap(), 0, "não traz de novo");
        fs::remove_dir_all(&d).unwrap();
    }
}
