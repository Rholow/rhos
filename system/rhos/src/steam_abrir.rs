//! rhos steam-abrir [opções da Steam] (= rhos-steam-abrir): abre o cliente Steam ARM64 fixado do jeito
//! que ele espera ser aberto pelo próprio steam.sh: links em ~/.steam, bibliotecas do steamrtarm64 (e do
//! pv-runtime, se a Steam o baixar) no LD_LIBRARY_PATH, e reabre quando a Steam pede (código 42).
//! Chamado pelo rhos-runtime ("steam iniciar"), já na slice de jogo e com o ambiente do rhos-steam.env.
//! Saída 3 = cliente ainda não instalado. Mesmos casos de tools/tests/test-steam-abrir.sh que o script.
//! Testes: RHOS_STEAM_ROOT e RHOS_STEAM_HOME.

use std::fs;
use std::os::unix::fs::{symlink, PermissionsExt};
use std::os::unix::process::ExitStatusExt;
use std::path::{Path, PathBuf};
use std::process::Command;

/// ln -sfn alvo link (só se o alvo existir; um diretório de verdade no lugar do link fica como está).
fn ligar(alvo: &Path, link: &Path) {
    if !alvo.exists() {
        return;
    }
    if let Ok(m) = link.symlink_metadata() {
        if m.is_dir() {
            return;
        }
        let _ = fs::remove_file(link);
    }
    let _ = symlink(alvo, link);
}

/// Primeira pasta (em ordem alfabética, como o ls) `base/steamrt*_platform_*/files`.
fn plataforma(base: &Path) -> Option<PathBuf> {
    let mut v: Vec<PathBuf> = fs::read_dir(base)
        .ok()?
        .flatten()
        .filter(|e| {
            let n = e.file_name().to_string_lossy().into_owned();
            n.starts_with("steamrt") && n.contains("_platform_")
        })
        .map(|e| e.path().join("files"))
        .filter(|p| p.is_dir())
        .collect();
    v.sort();
    v.into_iter().next()
}

pub fn bibliotecas(root: &Path) -> String {
    let mut l = vec![root.join("steamrtarm64").display().to_string()];
    if let Some(a) = plataforma(&root.join("steamrtarm64/pv-runtime/steam-runtime-steamrt-arm64")) {
        l.push(a.join("lib/aarch64-linux-gnu").display().to_string());
        l.push(a.join("lib").display().to_string());
    }
    l.push(root.join("steamrt64").display().to_string());
    if let Some(x) = plataforma(&root.join("steamrt64/pv-runtime/steam-runtime-steamrt")) {
        l.push(x.join("lib/x86_64-linux-gnu").display().to_string());
        l.push(x.join("lib").display().to_string());
    }
    l.join(":")
}

pub fn rodar(args: &[String]) -> Result<(), String> {
    let home = PathBuf::from(std::env::var("HOME").unwrap_or_else(|_| "/root".into()));
    let root = std::env::var_os("RHOS_STEAM_ROOT")
        .map(PathBuf::from)
        .unwrap_or_else(|| home.join(".local/share/Steam"));
    let sh = std::env::var_os("RHOS_STEAM_HOME")
        .map(PathBuf::from)
        .unwrap_or_else(|| home.join(".steam"));
    let bin = root.join("steamrtarm64/steam");
    let exec = fs::metadata(&bin)
        .map(|m| m.is_file() && m.permissions().mode() & 0o111 != 0)
        .unwrap_or(false);
    if !exec {
        eprintln!("rhos-steam-abrir: a Steam ainda está sendo instalada: aguarde o aviso sumir");
        std::process::exit(3);
    }
    // links que o cliente procura (os mesmos que o bootstrap da Valve cria)
    fs::create_dir_all(&sh).map_err(|e| format!("{}: {e}", sh.display()))?;
    for (de, para) in [
        ("", "steam"),
        ("", "root"),
        ("linux32", "sdk32"),
        ("linux64", "sdk64"),
        ("linuxarm64", "sdkarm64"),
        ("ubuntu12_32", "bin32"),
        ("ubuntu12_64", "bin64"),
    ] {
        let alvo = if de.is_empty() {
            root.clone()
        } else {
            root.join(de)
        };
        ligar(&alvo, &sh.join(para));
    }
    ligar(&sh.join("bin32"), &sh.join("bin"));
    if !root.join("steamrtarm32").exists() {
        ligar(&root.join("steamrtarm64"), &root.join("steamrtarm32"));
    }
    let mut libs = bibliotecas(&root);
    if let Ok(v) = std::env::var("LD_LIBRARY_PATH") {
        if !v.is_empty() {
            libs = format!("{libs}:{v}");
        }
    }
    let preferir =
        std::env::var("STEAM_RUNTIME_PREFER_HOST_LIBRARIES").unwrap_or_else(|_| "0".into());
    // 42 = a Steam pediu para ser reaberta (ex.: depois de trocar de conta ou de idioma)
    loop {
        let s = Command::new(&bin)
            .args(args)
            .env("LD_LIBRARY_PATH", &libs)
            .env("STEAM_RUNTIME_PREFER_HOST_LIBRARIES", &preferir)
            .status()
            .map_err(|e| format!("{}: {e}", bin.display()))?;
        let rc = s.code().unwrap_or_else(|| 128 + s.signal().unwrap_or(0));
        if rc != 42 {
            std::process::exit(rc);
        }
        eprintln!("rhos-steam-abrir: a Steam pediu para reabrir");
    }
}
