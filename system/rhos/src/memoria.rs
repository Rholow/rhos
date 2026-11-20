//! rhos memoria apply|status [--dry-run]: memória do RhOS para 4 GB (porta de system/memory/rhos-memory).
//! Dois modos (MODO=zram|zswap em /etc/rhos/memoria.conf):
//!   zram  (padrão): swap comprimido em RAM (zram-generator, prioridade 100) + swapfile só como transbordo (10)
//!   zswap         : cache comprimido na frente do swapfile; zram desligado
//! Ajusta swappiness, page-cluster, watermark, escrita suja, THP, MGLRU e escolhe o OOM (oomd com PSI,
//! earlyoom sem PSI). Testes: RHOS_SYSFS troca o prefixo de /sys e /proc (e simula os comandos);
//! RHOS_ETC troca /etc/rhos.

use std::fs;
use std::path::{Path, PathBuf};
use std::process::Command;

struct Ctx {
    p: String,
    dry: bool,
    simulado: bool,
    conf: String,
}

fn log(m: &str) {
    eprintln!("rhos-memory: {m}");
}

impl Ctx {
    fn caminho(&self, rel: &str) -> PathBuf {
        PathBuf::from(format!("{}{rel}", self.p))
    }

    /// Valor de KEY=valor (só [A-Za-z0-9_./-]; a última ocorrência vale; nada é executado).
    fn get(&self, chave: &str, padrao: &str) -> String {
        self.conf
            .lines()
            .rev()
            .filter_map(|l| {
                l.trim_start()
                    .strip_prefix(chave)
                    .and_then(|r| r.strip_prefix('='))
            })
            .map(|v| {
                v.chars()
                    .take_while(|c| c.is_ascii_alphanumeric() || "_./-".contains(*c))
                    .collect::<String>()
            })
            .find(|v| !v.is_empty())
            .unwrap_or_else(|| padrao.to_string())
    }

    fn w(&self, rel: &str, valor: &str) {
        let f = self.caminho(rel);
        if !f.exists() {
            log(&format!("ausente (ok): {rel}"));
            return;
        }
        if self.dry {
            println!("[dry-run] {rel} <- {valor}");
            return;
        }
        if fs::write(&f, format!("{valor}\n")).is_err() {
            log(&format!("aviso: não aceitou {rel} <- {valor}"));
        }
    }

    /// Roda um comando; em dry-run ou com /sys simulado só mostra.
    fn cmd(&self, args: &[&str]) -> bool {
        if self.dry || self.simulado {
            println!("[cmd] {}", args.join(" "));
            return true;
        }
        Command::new(args[0])
            .args(&args[1..])
            .status()
            .map(|s| s.success())
            .unwrap_or(false)
    }

    fn kernel_novo(&self) -> bool {
        let v = fs::read_to_string(self.caminho("/proc/sys/kernel/osrelease")).unwrap_or_default();
        let mut it = v.trim().split(|c: char| !c.is_ascii_digit());
        let (a, b) = (
            it.next().and_then(|x| x.parse::<u32>().ok()),
            it.next().and_then(|x| x.parse::<u32>().ok()),
        );
        matches!((a, b), (Some(a), Some(b)) if (a, b) >= (5, 8))
    }
}

fn livre_mb(dir: &Path) -> u64 {
    use std::ffi::CString;
    let Ok(c) = CString::new(dir.as_os_str().to_string_lossy().as_bytes()) else {
        return 0;
    };
    let mut st: libc::statvfs = unsafe { std::mem::zeroed() };
    if unsafe { libc::statvfs(c.as_ptr(), &mut st) } != 0 {
        return 0;
    }
    st.f_bavail as u64 * st.f_frsize as u64 / (1024 * 1024)
}

/// Reserva o swapfile sem buracos (swap não aceita arquivo esparso): fallocate, senão zeros.
fn criar_arquivo(f: &Path, mb: u64) -> std::io::Result<()> {
    use std::io::Write;
    use std::os::unix::io::AsRawFd;
    let arq = fs::OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(f)?;
    let tam = (mb * 1024 * 1024) as libc::off_t;
    if unsafe { libc::fallocate(arq.as_raw_fd(), 0, 0, tam) } != 0 {
        let zeros = vec![0u8; 1024 * 1024];
        let mut a = &arq;
        for _ in 0..mb {
            a.write_all(&zeros)?;
        }
    }
    use std::os::unix::fs::PermissionsExt;
    fs::set_permissions(f, fs::Permissions::from_mode(0o600))
}

fn swapfile_up(c: &Ctx, prioridade: &str) {
    let mut mb = c.get("SWAPFILE_MB", "auto");
    let max: u64 = c.get("SWAPFILE_MAX_MB", "8192").parse().unwrap_or(8192);
    let folga: u64 = c.get("SWAPFILE_FOLGA_MB", "5120").parse().unwrap_or(5120);
    let swapfile = c.get("SWAPFILE", "/var/swap/rhos.swap");
    if mb == "0" {
        log("swapfile desligado (SWAPFILE_MB=0)");
        return;
    }
    let f = c.caminho(&swapfile);
    if fs::read_to_string(c.caminho("/proc/swaps"))
        .unwrap_or_default()
        .lines()
        .any(|l| l.starts_with(&format!("{swapfile} ")))
    {
        log("swapfile já ativo");
        return;
    }
    if !f.exists() {
        let dir = f.parent().map(Path::to_path_buf).unwrap_or_default();
        let _ = fs::create_dir_all(&dir);
        let livre = livre_mb(&dir);
        if mb == "auto" {
            let auto = livre.saturating_sub(folga);
            if auto < 512 {
                log(&format!("sem espaço para swapfile ({livre} MiB livres)"));
                return;
            }
            mb = auto.min(max).to_string();
        }
        let Ok(n) = mb.parse::<u64>() else {
            log("SWAPFILE_MB inválido");
            return;
        };
        if livre < n + folga {
            log(&format!(
                "sem espaço para o swapfile ({livre} MiB livres; precisa de {})",
                n + folga
            ));
            return;
        }
        log(&format!("criando swapfile de {n} MiB"));
        if c.dry {
            println!("[dry-run] criaria {swapfile} com {n} MiB");
            return;
        }
        if let Err(e) = criar_arquivo(&f, n) {
            log(&format!("aviso: não criei o swapfile: {e}"));
            return;
        }
        c.cmd(&["mkswap", &f.to_string_lossy()]);
    }
    if !c.cmd(&["swapon", "-p", prioridade, &f.to_string_lossy()]) {
        log("aviso: swapon falhou");
    }
}

fn oom(c: &Ctx) {
    if c.caminho("/proc/pressure/memory").exists() {
        log("PSI presente: systemd-oomd");
        c.cmd(&["systemctl", "disable", "--now", "earlyoom.service"]);
        c.cmd(&["systemctl", "enable", "--now", "systemd-oomd.service"]);
    } else {
        // a imagem da trilha B não traz mais o earlyoom (o linux-nx sempre tem PSI); fica para a trilha A
        log("sem PSI no kernel: earlyoom, se instalado (systemd-oomd exige PSI)");
        c.cmd(&[
            "systemctl",
            "disable",
            "--now",
            "systemd-oomd.service",
            "systemd-oomd.socket",
        ]);
        c.cmd(&["systemctl", "enable", "--now", "earlyoom.service"]);
    }
}

fn apply(c: &Ctx) {
    let novo = c.kernel_novo();
    let mut modo = c.get("MODO", "zram");
    if modo != "zram" && modo != "zswap" {
        log(&format!("MODO inválido '{modo}', usando zram"));
        modo = "zram".into();
    }
    // zram é RAM comprimida, bem mais rápida que o cartão: no kernel novo a swappiness passa de 100 (vm.rst)
    let (def_swp, def_pc) = match (modo.as_str(), novo) {
        ("zram", true) => ("150", "0"),
        ("zram", false) => ("100", "0"),
        _ => ("60", "3"),
    };
    let swappiness = c.get("SWAPPINESS", def_swp);
    let thp = c.get("THP", "madvise");
    let defrag_oferecido =
        fs::read_to_string(c.caminho("/sys/kernel/mm/transparent_hugepage/defrag"))
            .unwrap_or_default();
    let thp_defrag = c.get(
        "THP_DEFRAG",
        if defrag_oferecido.contains("defer+madvise") {
            "defer+madvise"
        } else {
            "madvise"
        },
    );
    log(&format!(
        "modo={modo} swappiness={swappiness} thp={thp} defrag={thp_defrag} kernel={}",
        if novo { "novo" } else { "4.9" }
    ));
    c.w("/proc/sys/vm/swappiness", &swappiness);
    c.w("/proc/sys/vm/page-cluster", &c.get("PAGE_CLUSTER", def_pc));
    c.w(
        "/proc/sys/vm/watermark_scale_factor",
        &c.get("WATERMARK_SCALE_FACTOR", "125"),
    );
    c.w(
        "/proc/sys/vm/dirty_background_bytes",
        &c.get("DIRTY_BACKGROUND_BYTES", "16777216"),
    );
    c.w(
        "/proc/sys/vm/dirty_bytes",
        &c.get("DIRTY_BYTES", "67108864"),
    );
    c.w("/sys/kernel/mm/transparent_hugepage/enabled", &thp);
    c.w("/sys/kernel/mm/transparent_hugepage/defrag", &thp_defrag);
    // MGLRU: 0x0007 = todos os componentes; alguns backports só aceitam "y"
    let lru = c.caminho("/sys/kernel/mm/lru_gen/enabled");
    if lru.exists() {
        if c.dry {
            println!("[dry-run] /sys/kernel/mm/lru_gen/enabled <- 0x0007");
        } else if fs::write(&lru, "0x0007\n").is_err() && fs::write(&lru, "y\n").is_err() {
            log("aviso: MGLRU não aceitou 0x0007 nem y");
        }
    }
    c.w(
        "/sys/kernel/mm/lru_gen/min_ttl_ms",
        &c.get("MGLRU_MIN_TTL_MS", "1000"),
    );
    if thp == "always" {
        let k = "/sys/kernel/mm/transparent_hugepage/khugepaged";
        for (f, v) in [
            ("defrag", "1"),
            ("max_ptes_none", "409"),
            ("pages_to_scan", "2048"),
            ("scan_sleep_millisecs", "8000"),
            ("alloc_sleep_millisecs", "30000"),
        ] {
            c.w(&format!("{k}/{f}"), v);
        }
    }
    let z = "/sys/module/zswap/parameters";
    if modo == "zswap" {
        c.w(&format!("{z}/compressor"), "lz4");
        c.w(
            &format!("{z}/zpool"),
            if novo { "zsmalloc" } else { "zbud" },
        ); // no kernel novo só existe o zsmalloc
        c.w(
            &format!("{z}/max_pool_percent"),
            &c.get("ZSWAP_MAX_POOL_PERCENT", "25"),
        );
        c.w(&format!("{z}/enabled"), "Y");
        let swaps = fs::read_to_string(c.caminho("/proc/swaps")).unwrap_or_default();
        if c.caminho("/sys/block/zram0").exists()
            && swaps.lines().any(|l| l.starts_with("/dev/zram0"))
        {
            c.cmd(&["swapoff", "/dev/zram0"]);
            c.w("/sys/block/zram0/reset", "1");
        }
        swapfile_up(c, "100");
    } else {
        c.w(&format!("{z}/enabled"), "N");
        swapfile_up(c, "10"); // zram (prioridade 100) vem primeiro; swapfile só transborda
    }
    oom(c);
}

fn status(c: &Ctx) {
    println!("modo: {}", c.get("MODO", "zram"));
    for f in [
        "/proc/sys/vm/swappiness",
        "/proc/sys/vm/page-cluster",
        "/proc/sys/vm/watermark_scale_factor",
        "/sys/kernel/mm/transparent_hugepage/enabled",
        "/sys/kernel/mm/transparent_hugepage/defrag",
        "/sys/kernel/mm/lru_gen/enabled",
        "/sys/kernel/mm/lru_gen/min_ttl_ms",
        "/sys/module/zswap/parameters/enabled",
    ] {
        if let Ok(v) = fs::read_to_string(c.caminho(f)) {
            println!("{} = {}", &f[1..], v.trim());
        }
    }
    if let Ok(s) = fs::read_to_string(c.caminho("/proc/swaps")) {
        print!("{s}");
    }
    match fs::read_to_string(c.caminho("/proc/pressure/memory")) {
        Ok(p) => print!("PSI memória:\n{p}"),
        Err(_) => println!("PSI: ausente (earlyoom)"),
    }
}

pub fn rodar(args: &[String]) -> Result<(), String> {
    let mut a: Vec<&str> = args.iter().map(String::as_str).collect();
    let dry = a.first() == Some(&"--dry-run");
    if dry {
        a.remove(0);
    }
    let p = std::env::var("RHOS_SYSFS").unwrap_or_default();
    let etc = std::env::var("RHOS_ETC").unwrap_or_else(|_| "/etc/rhos".into());
    let c = Ctx {
        simulado: !p.is_empty(),
        p,
        dry,
        conf: fs::read_to_string(PathBuf::from(etc).join("memoria.conf")).unwrap_or_default(),
    };
    match a.first().copied().unwrap_or("status") {
        "apply" => apply(&c),
        "status" => status(&c),
        _ => return Err("uso: rhos memoria apply | status | --dry-run apply".into()),
    }
    Ok(())
}

#[cfg(test)]
mod testes {
    use super::*;

    fn ctx(conf: &str) -> Ctx {
        Ctx {
            p: String::new(),
            dry: true,
            simulado: true,
            conf: conf.into(),
        }
    }

    #[test]
    fn get_so_aceita_valores_seguros_e_a_ultima_ocorrencia_vale() {
        let c = ctx("MODO=zswap\nSWAPPINESS=$(reboot)\n  SWAPFILE=/var/x.swap # nota\nMODO=zram\n");
        assert_eq!(c.get("MODO", "?"), "zram");
        assert_eq!(c.get("SWAPPINESS", "100"), "100", "$(...) não passa");
        assert_eq!(c.get("SWAPFILE", "?"), "/var/x.swap");
        assert_eq!(c.get("NADA", "padrão"), "padrão");
        assert_eq!(c.get("MOD", "?"), "?", "chave tem de ser exata");
    }
}
