//! Sessão console e 1º boot (item 9 de docs/rust/plano.md), no lugar de três scripts sh:
//!
//!   rhos cage      (= rhos-cage)     abre o cage com a sessão; 2 quedas rápidas → renderizador por software
//!   rhos sessao    (= rhos-sessao)   dentro do cage: gira o painel DSI, exporta o ambiente, abre a rhos-ui
//!   rhos crescer   (= rhos-crescer)  1º boot: o ext4 da raiz ocupa a partição inteira do cartão
//!
//! Mesmo comportamento e mesmos casos de tools/tests/test-rhos-sessao.sh. Para os testes, os caminhos e
//! programas trocam por variáveis: RHOS_CAGE, RHOS_SESSAO_DIR, RHOS_ETC, RHOS_UPTIME, RHOS_SESSAO_BIN,
//! RHOS_WLR_RANDR, RHOS_SYSTEMCTL, RHOS_DBUS_UPDATE, RHOS_UI, RHOS_VAR, RHOS_FINDMNT, RHOS_RESIZE2FS.

use std::ffi::CString;
use std::fs;
use std::os::unix::process::{CommandExt, ExitStatusExt};
use std::path::{Path, PathBuf};
use std::process::Command;

fn var(nome: &str, padrao: &str) -> String {
    std::env::var(nome)
        .ok()
        .filter(|v| !v.is_empty())
        .unwrap_or_else(|| padrao.to_string())
}

fn gravavel(d: &Path) -> bool {
    let Ok(c) = CString::new(d.as_os_str().as_encoded_bytes()) else {
        return false;
    };
    d.is_dir() && unsafe { libc::access(c.as_ptr(), libc::W_OK) } == 0
}

/// Segundos inteiros desde o boot (primeiro campo de /proc/uptime).
fn uptime_s(arquivo: &str) -> u64 {
    fs::read_to_string(arquivo)
        .ok()
        .and_then(|t| {
            t.split(['.', ' ', '\n'])
                .next()
                .and_then(|s| s.parse().ok())
        })
        .unwrap_or(0)
}

/// Código de saída como o sh mostra: o próprio código, ou 128 + sinal.
fn codigo(s: std::process::ExitStatus) -> i32 {
    s.code().unwrap_or_else(|| 128 + s.signal().unwrap_or(0))
}

// ---------------------------------------------------------------- rhos cage

/// Opções do cage e renderizador conforme as quedas seguidas (`n`) e a marca de software forçado.
pub fn plano_cage(n: u32, software_forcado: bool) -> (Vec<&'static str>, bool) {
    let mut op = vec!["-s", "-d", "-m", "last"];
    // a partir da 1ª falha, log detalhado do wlroots (-D) para o journal
    if n >= 1 {
        op.push("-D");
    }
    (op, n >= 2 || software_forcado)
}

pub fn cage(_args: &[String]) -> Result<(), String> {
    let mut d = PathBuf::from(var("RHOS_SESSAO_DIR", "/run/rhos/sessao"));
    if !gravavel(&d) {
        d = PathBuf::from(var("XDG_RUNTIME_DIR", "/tmp"));
    }
    let falhas = d.join("falhas");
    let n: u32 = fs::read_to_string(&falhas)
        .ok()
        .and_then(|t| t.trim().parse().ok())
        .unwrap_or(0);
    let etc = PathBuf::from(var("RHOS_ETC", "/etc/rhos"));
    let (opcoes, software) = plano_cage(n, etc.join("sessao-software").exists());
    let mut cmd = Command::new(var("RHOS_CAGE", "/usr/bin/cage"));
    cmd.args(&opcoes)
        .arg("--")
        .arg(var("RHOS_SESSAO_BIN", "/usr/libexec/rhos/rhos-sessao"));
    if software {
        cmd.env("WLR_RENDERER", "pixman");
        eprintln!("rhos-cage: {n} falhas seguidas; usando o renderizador por software (pixman)");
    }
    let render = if software {
        "pixman".to_string()
    } else {
        var("WLR_RENDERER", "auto")
    };
    let up = var("RHOS_UPTIME", "/proc/uptime");
    let inicio = uptime_s(&up);
    eprintln!(
        "rhos-cage: abrindo o cage ({}) WLR_RENDERER={render}",
        opcoes.join(" ")
    );
    let rc = match cmd.status() {
        Ok(s) => codigo(s),
        Err(e) => {
            eprintln!("rhos-cage: não executei o cage: {e}");
            127
        }
    };
    let dur = uptime_s(&up).saturating_sub(inicio);
    // queda rápida (EGL/GPU ou DRM que não abriu) conta; se ficou de pé, zera
    let _ = fs::write(&falhas, format!("{}\n", if dur < 30 { n + 1 } else { 0 }));
    eprintln!("rhos-cage: o cage saiu com {rc} depois de {dur}s");
    std::process::exit(rc);
}

// ---------------------------------------------------------------- rhos sessao

/// Valor de RHOS_GIRO no sessao.conf (formato sh: RHOS_GIRO=270, com ou sem aspas). Só os valores que o
/// wlr-randr aceita em --transform; outro valor é ignorado (o sh passaria adiante e o wlr-randr recusaria).
pub fn giro(conf: &str) -> Option<String> {
    let mut g = None;
    for l in conf.lines().map(str::trim) {
        let Some(v) = l.strip_prefix("RHOS_GIRO=") else {
            continue;
        };
        let v = v.trim().trim_matches(|c| c == '"' || c == '\'');
        if [
            "normal",
            "90",
            "180",
            "270",
            "flipped",
            "flipped-90",
            "flipped-180",
            "flipped-270",
        ]
        .contains(&v)
        {
            g = Some(v.to_string());
        }
    }
    g
}

/// Saídas DSI (o painel interno) na listagem do wlr-randr: o 1º campo das linhas que começam por "DSI".
pub fn saidas_dsi(listagem: &str) -> Vec<String> {
    listagem
        .lines()
        .filter(|l| l.starts_with("DSI"))
        .filter_map(|l| l.split_whitespace().next().map(str::to_string))
        .collect()
}

pub fn sessao(_args: &[String]) -> Result<(), String> {
    let conf = PathBuf::from(var("RHOS_ETC", "/etc/rhos")).join("sessao.conf");
    let giro = fs::read_to_string(conf)
        .ok()
        .and_then(|t| giro(&t))
        .unwrap_or_else(|| "90".into());
    // painel DSI em retrato (rotation=270 no DT): o wlroots não aplica sozinho; no dock não gira nada
    let randr = var("RHOS_WLR_RANDR", "wlr-randr");
    if let Ok(o) = Command::new(&randr).output() {
        for s in saidas_dsi(&String::from_utf8_lossy(&o.stdout)) {
            let ok = Command::new(&randr)
                .args(["--output", &s, "--transform", &giro])
                .status()
                .map(|x| x.success())
                .unwrap_or(false);
            if !ok {
                eprintln!("rhos-sessao: não girou {s}");
            }
        }
    }
    // o rhos-runtime abre a Steam e o Android com "systemd-run --user": o gerenciador do usuário não herda
    // o ambiente do cage, e sem WAYLAND_DISPLAY/DISPLAY nem os apps (ATL) nem a Steam acham a tela
    let ok = Command::new(var("RHOS_SYSTEMCTL", "systemctl"))
        .args([
            "--user",
            "import-environment",
            "WAYLAND_DISPLAY",
            "DISPLAY",
            "XDG_RUNTIME_DIR",
            "XDG_SESSION_TYPE",
        ])
        .stderr(std::process::Stdio::null())
        .status()
        .map(|x| x.success())
        .unwrap_or(false);
    if !ok {
        eprintln!("rhos-sessao: não exportei o ambiente para o systemd do usuário");
    }
    let _ = Command::new(var(
        "RHOS_DBUS_UPDATE",
        "dbus-update-activation-environment",
    ))
    .args([
        "--systemd",
        "WAYLAND_DISPLAY",
        "DISPLAY",
        "XDG_SESSION_TYPE",
    ])
    .stderr(std::process::Stdio::null())
    .status();
    let ui = var("RHOS_UI", "/usr/bin/rhos-ui");
    let e = Command::new(&ui).exec();
    Err(format!("não abri {ui}: {e}"))
}

// ---------------------------------------------------------------- rhos crescer

fn origem(findmnt: &str, alvo: &str) -> Option<String> {
    let o = Command::new(findmnt)
        .args(["-no", "SOURCE", alvo])
        .output()
        .ok()?;
    let s = String::from_utf8_lossy(&o.stdout).trim().to_string();
    (o.status.success() && !s.is_empty()).then_some(s)
}

/// Data no formato do `date -Iseconds` (em UTC), sem depender do date.
fn agora_iso() -> String {
    let t = unsafe { libc::time(std::ptr::null_mut()) };
    let mut tm: libc::tm = unsafe { std::mem::zeroed() };
    unsafe { libc::gmtime_r(&t, &mut tm) };
    format!(
        "{:04}-{:02}-{:02}T{:02}:{:02}:{:02}+00:00",
        tm.tm_year + 1900,
        tm.tm_mon + 1,
        tm.tm_mday,
        tm.tm_hour,
        tm.tm_min,
        tm.tm_sec
    )
}

/// O ostree monta /sysroot SOMENTE LEITURA (sysroot.readonly=1, journal do 1º boot) e o resize2fs
/// online pede escrita no ponto de montagem (EROFS). Como o próprio ostree faz para gravar: um namespace
/// de montagem só deste processo, com /sysroot reaberto para escrita; o resto do sistema não vê nada.
fn sysroot_gravavel_so_aqui() {
    if unsafe { libc::geteuid() } != 0 || !Path::new("/sysroot").is_dir() {
        return;
    }
    let raiz = CString::new("/").unwrap();
    let sysroot = CString::new("/sysroot").unwrap();
    unsafe {
        if libc::unshare(libc::CLONE_NEWNS) != 0 {
            eprintln!("rhos-crescer: sem namespace próprio; tentando direto");
            return;
        }
        // nada desta montagem volta para o sistema
        libc::mount(
            std::ptr::null(),
            raiz.as_ptr(),
            std::ptr::null(),
            libc::MS_REC | libc::MS_PRIVATE,
            std::ptr::null(),
        );
        // MS_REMOUNT|MS_BIND sem MS_RDONLY: tira só o "ro" desta montagem (o ext4 já está rw por baixo)
        if libc::mount(
            std::ptr::null(),
            sysroot.as_ptr(),
            std::ptr::null(),
            libc::MS_REMOUNT | libc::MS_BIND,
            std::ptr::null(),
        ) != 0
        {
            eprintln!(
                "rhos-crescer: não reabri /sysroot para escrita: {}",
                std::io::Error::last_os_error()
            );
        }
    }
}

pub fn crescer(_args: &[String]) -> Result<(), String> {
    let var_rhos = PathBuf::from(var("RHOS_VAR", "/var/lib/rhos"));
    let marca = var_rhos.join("raiz-crescida");
    if marca.exists() {
        return Ok(());
    }
    let fm = var("RHOS_FINDMNT", "findmnt");
    let dev = origem(&fm, "/sysroot")
        .or_else(|| origem(&fm, "/"))
        .unwrap_or_default();
    if !dev.starts_with("/dev/") {
        eprintln!("rhos-crescer: raiz não é um dispositivo ({dev})");
        return Ok(());
    }
    println!("rhos-crescer: aumentando {dev} até o fim da partição");
    sysroot_gravavel_so_aqui();
    let s = Command::new(var("RHOS_RESIZE2FS", "resize2fs"))
        .arg(&dev)
        .status()
        .map_err(|e| format!("resize2fs: {e}"))?;
    if !s.success() {
        return Err(format!("resize2fs {dev} saiu com {}", codigo(s)));
    }
    fs::create_dir_all(&var_rhos).map_err(|e| e.to_string())?;
    fs::write(&marca, agora_iso() + "\n").map_err(|e| format!("{}: {e}", marca.display()))
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn cage_sobe_o_log_e_depois_o_software() {
        assert_eq!(
            plano_cage(0, false),
            (vec!["-s", "-d", "-m", "last"], false)
        );
        assert_eq!(
            plano_cage(1, false),
            (vec!["-s", "-d", "-m", "last", "-D"], false)
        );
        assert_eq!(plano_cage(2, false).1, true);
        assert_eq!(
            plano_cage(0, true).1,
            true,
            "marca /etc/rhos/sessao-software"
        );
    }

    #[test]
    fn giro_so_aceita_o_que_o_wlr_randr_entende() {
        assert_eq!(giro("RHOS_GIRO=270\n"), Some("270".into()));
        assert_eq!(
            giro("# x\nRHOS_GIRO=\"flipped-90\"\n"),
            Some("flipped-90".into())
        );
        assert_eq!(giro("RHOS_GIRO=45\n"), None);
        assert_eq!(giro("OUTRA=1\n"), None);
    }

    #[test]
    fn saidas_dsi_da_listagem() {
        let l = "DSI-1 \"Panel\"\n  Enabled: yes\nDP-1 \"TV\"\n  Modes:\n";
        assert_eq!(saidas_dsi(l), vec!["DSI-1".to_string()]);
    }

    #[test]
    fn data_no_formato_do_date() {
        let d = agora_iso();
        assert_eq!(d.len(), 25);
        assert!(d.ends_with("+00:00") && d.as_bytes()[10] == b'T');
    }
}
