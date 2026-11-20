//! rhos power: perfis de energia do Switch OLED (porta de system/power/rhos-power; ADR 0003, OC seguro).
//!   economia | nintendo (padrão) | equilibrado | desempenho
//! - nintendo = limites de fábrica (CPU 1020 · GPU 460,8/768 · RAM 1600 MHz)
//! - equilibrado e desempenho usam o teto VALIDADO no aparelho (tools/oc-validate.sh); sem
//!   /etc/rhos/oc-validado.conf, a CPU vai até o boost DE FÁBRICA da Nintendo (1785 MHz, que ela mesma usa
//!   em todo console nas telas de carregamento), limitado ao teto do modo: 1581 no portátil, 1785 no dock.
//!   GPU e RAM sem validação ficam nos de fábrica. (1º teste da v8: CPU presa em 1020 MHz = Steam lenta.)
//! - nada passa do TETO ABSOLUTO, venha de onde vier; o modo overclock do kernel fica sempre em 0.
//! - travas: temperatura alta ou bateria baixa (portátil, sem carregar) -> nintendo.
//!
//! Uso: rhos power [--dry-run] status | apply [perfil] | set <perfil> | guard [--once]
//! Testes: RHOS_SYSFS (prefixo de /sys), RHOS_STATE_DIR, RHOS_ETC, RHOS_RUN, RHOS_NOW (relógio).

use std::fs;
use std::path::{Path, PathBuf};

// fábrica (Nintendo)
const F_CPU: u64 = 1_020_000; // kHz
const F_GPU_P: u64 = 460_800_000; // Hz
const F_GPU_D: u64 = 768_000_000;
const F_EMC: u64 = 1_600_000_000;
/// Boost de fábrica da Nintendo (modo de carregamento, usado em todo console): não é OC.
const F_CPU_BOOST: u64 = 1_785_000;
// teto absoluto do OC seguro (ADR 0003): nenhuma validação passa disto
const A_CPU_P: u64 = 1_581_000;
const A_CPU_D: u64 = 1_963_500; // degrau 1963500 kHz nas tabelas dos dois kernels
const A_GPU_P: u64 = 537_600_000;
const A_GPU_D: u64 = 844_800_000;
const A_EMC: u64 = 2_133_000_000;
// economia
const E_CPU: u64 = 714_000;
const E_GPU_P: u64 = 307_200_000;
const E_GPU_D: u64 = 460_800_000;

pub const PERFIS: [&str; 4] = ["economia", "nintendo", "equilibrado", "desempenho"];

fn log(m: &str) {
    eprintln!("rhos-power: {m}");
}

fn ler(p: &Path) -> Option<String> {
    fs::read_to_string(p).ok().map(|s| s.trim().to_string())
}

fn num(p: &Path) -> Option<u64> {
    ler(p)?.parse().ok()
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Modo {
    Portatil,
    Dock,
}

impl Modo {
    fn nome(self) -> &'static str {
        match self {
            Modo::Portatil => "portatil",
            Modo::Dock => "dock",
        }
    }
}

pub struct Power {
    sysfs: String,
    sys: PathBuf,
    state: PathBuf,
    etc: PathBuf,
    run: PathBuf,
    dry: bool,
    temp_corte: u64,
    temp_volta: u64,
    volta_apos: u64,
    bateria_baixa: u64,
    emc_cap: Option<PathBuf>,
    emc_tab: Option<PathBuf>,
}

/// KEY=valor de um arquivo de configuração (a última ocorrência vale). Valores numéricos, ou caminhos
/// /sys/ para as chaves *_FILE (prefixados com RHOS_SYSFS). Nada é executado.
fn conf_get(arquivo: &Path, chave: &str, sysfs: &str) -> Option<String> {
    let txt = fs::read_to_string(arquivo).ok()?;
    let v = txt
        .lines()
        .rev()
        .filter_map(|l| {
            l.trim_start()
                .strip_prefix(chave)
                .and_then(|r| r.strip_prefix('='))
        })
        .map(|r| {
            r.split(|c: char| c.is_whitespace() || c == '#')
                .next()
                .unwrap_or("")
                .to_string()
        })
        .find(|v| !v.is_empty())?;
    if chave.ends_with("_FILE") {
        v.starts_with("/sys/").then(|| format!("{sysfs}{v}"))
    } else {
        v.chars().all(|c| c.is_ascii_digit()).then_some(v)
    }
}

/// Maior frequência da tabela <= alvo; sem tabela (ou sem nenhuma <= alvo), o próprio alvo.
pub fn snap_down(tabela: Option<&Path>, alvo: u64) -> u64 {
    tabela
        .and_then(|t| fs::read_to_string(t).ok())
        .and_then(|s| {
            s.split_whitespace()
                .filter_map(|x| x.parse::<u64>().ok())
                .filter(|&f| f <= alvo)
                .max()
        })
        .unwrap_or(alvo)
}

fn clamp(v: u64, piso: u64, teto: u64) -> u64 {
    v.max(piso).min(teto)
}

fn agora() -> u64 {
    std::env::var("RHOS_NOW")
        .ok()
        .and_then(|v| v.parse().ok())
        .unwrap_or_else(|| {
            std::time::SystemTime::now()
                .duration_since(std::time::UNIX_EPOCH)
                .map(|d| d.as_secs())
                .unwrap_or(0)
        })
}

fn data_iso() -> String {
    let t = unsafe { libc::time(std::ptr::null_mut()) };
    let mut tm: libc::tm = unsafe { std::mem::zeroed() };
    unsafe { libc::localtime_r(&t, &mut tm) };
    format!(
        "{:04}-{:02}-{:02}T{:02}:{:02}:{:02}",
        tm.tm_year + 1900,
        tm.tm_mon + 1,
        tm.tm_mday,
        tm.tm_hour,
        tm.tm_min,
        tm.tm_sec
    )
}

impl Power {
    pub fn novo(dry: bool) -> Self {
        let sysfs = std::env::var("RHOS_SYSFS").unwrap_or_default();
        let sys = PathBuf::from(format!("{sysfs}/sys"));
        let etc = PathBuf::from(std::env::var("RHOS_ETC").unwrap_or_else(|_| "/etc/rhos".into()));
        let conf = etc.join("power.conf");
        let n = |k: &str, d: u64| {
            conf_get(&conf, k, &sysfs)
                .and_then(|v| v.parse().ok())
                .unwrap_or(d)
        };
        let mut emc_cap = conf_get(&conf, "EMC_CAP_FILE", &sysfs).map(PathBuf::from);
        let mut emc_tab = conf_get(&conf, "EMC_TABLE_FILE", &sysfs).map(PathBuf::from);
        // linux-nx: o tegra210-emc já oferece teto (max_rate) e tabela (available_rates), em Hz
        let debug = sys.join("kernel/debug/emc");
        if emc_cap.is_none() && debug.join("max_rate").exists() {
            emc_cap = Some(debug.join("max_rate"));
            emc_tab = emc_tab.or_else(|| Some(debug.join("available_rates")));
        }
        Self {
            temp_corte: n("TEMP_CORTE_MC", 75_000),
            temp_volta: n("TEMP_VOLTA_MC", 65_000),
            volta_apos: n("VOLTA_APOS_S", 30),
            bateria_baixa: n("BATERIA_BAIXA", 20),
            sysfs,
            sys,
            state: PathBuf::from(
                std::env::var("RHOS_STATE_DIR").unwrap_or_else(|_| "/var/lib/rhos".into()),
            ),
            etc,
            run: PathBuf::from(std::env::var("RHOS_RUN").unwrap_or_else(|_| "/run/rhos".into())),
            dry,
            emc_cap,
            emc_tab,
        }
    }

    fn perfil_arq(&self) -> PathBuf {
        self.state.join("power-profile")
    }
    fn validado_arq(&self) -> PathBuf {
        self.etc.join("oc-validado.conf")
    }
    fn marca(&self) -> PathBuf {
        self.state.join("oc-em-teste")
    }
    fn reprovados(&self) -> PathBuf {
        self.state.join("oc-reprovado.log")
    }
    fn trava_oc(&self) -> PathBuf {
        self.run.join("oc-validate.lock")
    }
    fn guard_quente(&self) -> PathBuf {
        self.run.join("guard-termica")
    }
    fn guard_esfriando(&self) -> PathBuf {
        self.run.join("guard-esfriando-desde")
    }
    fn guard_bateria(&self) -> PathBuf {
        self.run.join("guard-bateria")
    }

    fn escrever(&self, f: &Path, v: u64) -> bool {
        if self.dry {
            println!("[dry-run] {} <- {v}", f.display());
            return true;
        }
        let gravavel = fs::metadata(f)
            .map(|m| !m.permissions().readonly())
            .unwrap_or(false);
        if !gravavel || fs::write(f, format!("{v}\n")).is_err() {
            log(&format!("aviso: não consigo escrever em {}", f.display()));
            return false;
        }
        true
    }

    fn cpus(&self) -> Vec<PathBuf> {
        let mut v: Vec<PathBuf> = fs::read_dir(self.sys.join("devices/system/cpu"))
            .map(|it| {
                it.flatten()
                    .filter(|e| {
                        e.file_name()
                            .to_str()
                            .and_then(|n| n.strip_prefix("cpu"))
                            .is_some_and(|r| !r.is_empty() && r.chars().all(|c| c.is_ascii_digit()))
                    })
                    .map(|e| e.path().join("cpufreq"))
                    .filter(|p| p.is_dir())
                    .collect()
            })
            .unwrap_or_default();
        v.sort();
        v
    }

    /// 4.9 = /sys/devices/gpu.0/devfreq/57000000.gpu · linux-nx = /sys/class/devfreq/*gpu* (nouveau)
    fn gpu_dir(&self) -> Option<PathBuf> {
        let d = self.sys.join("devices/gpu.0/devfreq/57000000.gpu");
        if d.is_dir() {
            return Some(d);
        }
        let mut v: Vec<PathBuf> = fs::read_dir(self.sys.join("class/devfreq"))
            .ok()?
            .flatten()
            .map(|e| e.path())
            .collect();
        v.sort();
        v.into_iter().find(|p| {
            p.file_name()
                .and_then(|n| n.to_str())
                .is_some_and(|n| n.contains("gpu"))
        })
    }

    /// 4.9 = classe switch "dp" · linux-nx = conector DRM DP-* (a tela interna é DSI)
    pub fn no_dock(&self) -> bool {
        if let Some(s) = ler(&self.sys.join("class/switch/dp/state")) {
            return s == "1";
        }
        fs::read_dir(self.sys.join("class/drm"))
            .map(|it| {
                it.flatten().any(|e| {
                    let n = e.file_name().to_string_lossy().into_owned();
                    n.starts_with("card")
                        && n.contains("-DP-")
                        && ler(&e.path().join("status")).as_deref() == Some("connected")
                })
            })
            .unwrap_or(false)
    }

    fn modo(&self) -> Modo {
        if self.no_dock() {
            Modo::Dock
        } else {
            Modo::Portatil
        }
    }

    pub fn perfil_atual(&self) -> String {
        ler(&self.perfil_arq())
            .filter(|p| PERFIS.contains(&p.as_str()))
            .unwrap_or_else(|| "nintendo".into())
    }

    /// Teto validado, sempre entre a fábrica e o teto absoluto.
    fn validado(&self, dom: &str, m: Modo) -> u64 {
        let f = self.validado_arq();
        let v = |k: &str, d: u64| {
            conf_get(&f, k, &self.sysfs)
                .and_then(|x| x.parse().ok())
                .unwrap_or(d)
        };
        match (dom, m) {
            ("cpu", Modo::Portatil) => clamp(v("CPU_PORTATIL_KHZ", F_CPU_BOOST), F_CPU, A_CPU_P),
            ("cpu", Modo::Dock) => clamp(v("CPU_DOCK_KHZ", F_CPU_BOOST), F_CPU, A_CPU_D),
            ("gpu", Modo::Portatil) => clamp(v("GPU_PORTATIL_HZ", F_GPU_P), F_GPU_P, A_GPU_P),
            ("gpu", Modo::Dock) => clamp(v("GPU_DOCK_HZ", F_GPU_D), F_GPU_D, A_GPU_D),
            _ => clamp(v("EMC_HZ", F_EMC), F_EMC, A_EMC),
        }
    }

    fn trava_ativa(&self) -> bool {
        self.guard_quente().exists() || self.guard_bateria().exists()
    }

    /// Alvos (cpu kHz, gpu Hz, emc Hz) para perfil + modo, já com as travas.
    fn alvos(&self, perfil: &str, m: Modo) -> (u64, u64, u64) {
        let fg = if m == Modo::Dock { F_GPU_D } else { F_GPU_P };
        let (vc, vg, ve) = (
            self.validado("cpu", m),
            self.validado("gpu", m),
            self.validado("emc", m),
        );
        let p = if self.trava_ativa() && perfil != "economia" {
            "nintendo"
        } else {
            perfil
        };
        match p {
            "economia" => (
                E_CPU,
                if m == Modo::Dock { E_GPU_D } else { E_GPU_P },
                F_EMC,
            ),
            "equilibrado" => ((F_CPU + vc) / 2, (fg + vg) / 2, (F_EMC + ve) / 2),
            "desempenho" => (vc, vg, ve),
            _ => (F_CPU, fg, F_EMC),
        }
    }

    fn bateria_dir(&self) -> Option<PathBuf> {
        let mut v: Vec<PathBuf> = fs::read_dir(self.sys.join("class/power_supply"))
            .ok()?
            .flatten()
            .map(|e| e.path())
            .collect();
        v.sort();
        v.into_iter()
            .find(|d| ler(&d.join("type")).as_deref() == Some("Battery"))
    }

    /// Bateria baixa, no portátil, descarregando.
    fn bateria_baixa(&self) -> bool {
        if self.no_dock() {
            return false;
        }
        let Some(b) = self.bateria_dir() else {
            return false;
        };
        let Some(cap) = num(&b.join("capacity")) else {
            return false;
        };
        ler(&b.join("status")).as_deref() == Some("Discharging") && cap <= self.bateria_baixa
    }

    /// Maior temperatura (m°C) entre as zonas do SoC; ignora PMIC, ventoinha, bateria e carregador.
    fn temp_max(&self) -> u64 {
        fs::read_dir(self.sys.join("class/thermal"))
            .map(|it| {
                it.flatten()
                    .filter(|e| e.file_name().to_string_lossy().starts_with("thermal_zone"))
                    .filter(|e| {
                        let t = ler(&e.path().join("type")).unwrap_or_default();
                        ![
                            "PMIC", "pmic", "fan", "Fan", "battery", "Battery", "charger",
                        ]
                        .iter()
                        .any(|x| t.contains(x))
                    })
                    .filter_map(|e| num(&e.path().join("temp")))
                    .max()
                    .unwrap_or(0)
            })
            .unwrap_or(0)
    }

    /// Se o aparelho travou durante a validação, o degrau em teste fica reprovado.
    fn recuperar_marca(&self) {
        if !self.marca().exists() || self.trava_oc().exists() {
            return;
        }
        let m = ler(&self.marca()).unwrap_or_default();
        if self.dry {
            println!("[dry-run] registraria degrau travado: {m}");
            return;
        }
        use std::io::Write;
        if let Ok(mut f) = fs::OpenOptions::new()
            .create(true)
            .append(true)
            .open(self.reprovados())
        {
            let _ = writeln!(f, "{} travou: {m}", data_iso());
        }
        let _ = fs::remove_file(self.marca());
        log(&format!(
            "a validação anterior travou; degrau registrado como reprovado em {}",
            self.reprovados().display()
        ));
    }

    /// Aplica o perfil; Ok(false) se alguma escrita falhou (o shell saía com 1).
    pub fn aplicar(&self, perfil: Option<&str>) -> Result<bool, String> {
        let perfil = perfil
            .map(str::to_string)
            .unwrap_or_else(|| self.perfil_atual());
        if !PERFIS.contains(&perfil.as_str()) {
            return Err(format!("perfil desconhecido: {perfil}"));
        }
        self.recuperar_marca();
        if self.trava_oc().exists() {
            log("validação de OC em andamento; perfil não aplicado");
            return Ok(true);
        }
        let m = self.modo();
        let (cpu_abs, gpu_abs) = if m == Modo::Dock {
            (A_CPU_D, A_GPU_D)
        } else {
            (A_CPU_P, A_GPU_P)
        };
        let (c, g, e) = self.alvos(&perfil, m);
        // última barreira: nunca acima do teto absoluto
        let (cpu_t, gpu_t, emc_t) = (c.min(cpu_abs), g.min(gpu_abs), e.min(A_EMC));
        let mut ok = true;

        // 1) modo overclock do kernel sempre desligado
        let oc = self.sys.join("kernel/tegra_cpufreq/overclock");
        if oc.exists() {
            ok &= self.escrever(&oc, 0);
        }
        // 2) CPU
        for d in self.cpus() {
            let f = snap_down(Some(&d.join("scaling_available_frequencies")), cpu_t).min(cpu_t);
            if num(&d.join("scaling_min_freq")).is_some_and(|min| min > f) {
                ok &= self.escrever(&d.join("scaling_min_freq"), f);
            }
            ok &= self.escrever(&d.join("scaling_max_freq"), f);
        }
        // 3) GPU
        match self.gpu_dir() {
            Some(gd) => {
                let f = snap_down(Some(&gd.join("available_frequencies")), gpu_t).min(gpu_t);
                if num(&gd.join("min_freq")).is_some_and(|min| min > f) {
                    ok &= self.escrever(&gd.join("min_freq"), f);
                }
                ok &= self.escrever(&gd.join("max_freq"), f);
            }
            None => {
                log("aviso: devfreq da GPU não encontrado (a confirmar no aparelho)");
                ok = false;
            }
        }
        // 4) EMC (RAM): só com o controle configurado (power.conf) ou o debugfs do tegra210-emc
        match &self.emc_cap {
            Some(cap) if cap.exists() => {
                let f = snap_down(self.emc_tab.as_deref(), emc_t).min(emc_t);
                ok &= self.escrever(cap, f);
            }
            _ if emc_t > F_EMC => {
                log("EMC: controle não configurado (EMC_CAP_FILE); RAM fica no padrão do kernel")
            }
            _ => {}
        }
        if !self.dry {
            let _ = fs::create_dir_all(&self.state);
            let _ = fs::write(self.perfil_arq(), format!("{perfil}\n"));
        }
        log(&format!(
            "perfil={perfil} modo={} trava={} cpu<={cpu_t} kHz gpu<={gpu_t} Hz emc<={emc_t} Hz",
            m.nome(),
            if self.trava_ativa() { "sim" } else { "não" }
        ));
        Ok(ok)
    }

    /// Uma volta das travas térmica e de bateria; reaplica o perfil se alguma mudou.
    pub fn guard_uma_vez(&self) -> Result<bool, String> {
        let t = self.temp_max();
        let _ = fs::create_dir_all(&self.run);
        let mut mudou = false;
        if !self.guard_quente().exists() {
            if t >= self.temp_corte {
                let _ = fs::write(self.guard_quente(), format!("{t}\n"));
                let _ = fs::remove_file(self.guard_esfriando());
                mudou = true;
                log(&format!("trava térmica: {t} m°C"));
            }
        } else if t <= self.temp_volta {
            match num(&self.guard_esfriando()) {
                None => {
                    let _ = fs::write(self.guard_esfriando(), format!("{}\n", agora()));
                }
                Some(desde) if agora().saturating_sub(desde) >= self.volta_apos => {
                    let _ = fs::remove_file(self.guard_quente());
                    let _ = fs::remove_file(self.guard_esfriando());
                    mudou = true;
                    log(&format!("trava térmica liberada: {t} m°C"));
                }
                Some(_) => {}
            }
        } else {
            let _ = fs::remove_file(self.guard_esfriando());
        }
        if self.bateria_baixa() {
            if !self.guard_bateria().exists() {
                let _ = fs::write(self.guard_bateria(), "");
                mudou = true;
                log("trava de bateria ligada");
            }
        } else if self.guard_bateria().exists() {
            let _ = fs::remove_file(self.guard_bateria());
            mudou = true;
            log("trava de bateria liberada");
        }
        if mudou {
            self.aplicar(None)
        } else {
            Ok(true)
        }
    }

    pub fn status(&self) {
        let m = self.modo();
        println!(
            "perfil salvo: {} · modo: {} · trava ativa: {}",
            self.perfil_atual(),
            m.nome(),
            if self.trava_ativa() { "sim" } else { "não" }
        );
        let vf = self.validado_arq();
        println!(
            "validação: {}",
            if vf.exists() {
                vf.display().to_string()
            } else {
                "nenhuma (sem OC)".into()
            }
        );
        println!(
            "teto validado ({}): cpu={} kHz gpu={} Hz emc={} Hz",
            m.nome(),
            self.validado("cpu", m),
            self.validado("gpu", m),
            self.validado("emc", m)
        );
        for d in self.cpus() {
            let n = d
                .parent()
                .and_then(|p| p.file_name())
                .map(|n| n.to_string_lossy().into_owned())
                .unwrap_or_default();
            println!(
                "{n}: max={} cur={} kHz",
                ler(&d.join("scaling_max_freq")).unwrap_or_default(),
                ler(&d.join("scaling_cur_freq")).unwrap_or_default()
            );
        }
        if let Some(gd) = self.gpu_dir() {
            println!(
                "gpu: max={} cur={} Hz",
                ler(&gd.join("max_freq")).unwrap_or_default(),
                ler(&gd.join("cur_freq")).unwrap_or_default()
            );
        }
        println!(
            "temperatura máx. do SoC: {} m°C (corte {}, volta {})",
            self.temp_max(),
            self.temp_corte,
            self.temp_volta
        );
        if let Some(oc) = ler(&self.sys.join("kernel/tegra_cpufreq/overclock")) {
            println!("modo overclock do kernel: {oc} (deve ser 0)");
        }
        if let Some(r) = ler(&self.reprovados()) {
            println!("degraus reprovados:\n{r}");
        }
    }
}

/// Código de saída como o do script: 0 ok, 1 alguma escrita falhou, 2 uso/perfil inválido.
pub fn rodar(args: &[String]) -> Result<(), String> {
    let mut a: Vec<&str> = args.iter().map(String::as_str).collect();
    let dry = a.first() == Some(&"--dry-run");
    if dry {
        a.remove(0);
    }
    let p = Power::novo(dry);
    let r = match a.as_slice() {
        [] | ["status"] => {
            p.status();
            Ok(true)
        }
        ["apply"] => p.aplicar(None),
        ["apply", perfil] => p.aplicar(Some(perfil)),
        ["set", perfil] if PERFIS.contains(perfil) => p.aplicar(Some(perfil)),
        ["set", ..] => Err("uso: rhos power set economia|nintendo|equilibrado|desempenho".into()),
        ["guard", "--once"] => p.guard_uma_vez(),
        ["guard"] => loop {
            if let Err(e) = p.guard_uma_vez() {
                log(&e);
            }
            std::thread::sleep(std::time::Duration::from_secs(2));
        },
        _ => Err(
            "uso: rhos power [--dry-run] status | apply [perfil] | set <perfil> | guard [--once]"
                .into(),
        ),
    };
    match r {
        Ok(true) => Ok(()),
        Ok(false) => std::process::exit(1),
        Err(e) => {
            log(&e);
            std::process::exit(2)
        }
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn snap_down_pega_o_maior_degrau_abaixo() {
        let d = std::env::temp_dir().join(format!("rhos-pw-{}", std::process::id()));
        fs::create_dir_all(&d).unwrap();
        let t = d.join("tab");
        fs::write(&t, "204000 1020000 1224000 1428000 x 1581000\n").unwrap();
        assert_eq!(snap_down(Some(&t), 1402500), 1224000);
        assert_eq!(snap_down(Some(&t), 100), 100, "nada abaixo: o próprio alvo");
        assert_eq!(snap_down(None, 777), 777);
        fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn conf_so_aceita_numero_ou_caminho_do_sys() {
        let d = std::env::temp_dir().join(format!("rhos-pwc-{}", std::process::id()));
        fs::create_dir_all(&d).unwrap();
        let f = d.join("c");
        fs::write(&f, "CPU_DOCK_KHZ=$(reboot)\nGPU_DOCK_HZ=768000000 # nota\nEMC_CAP_FILE=/etc/passwd\nEMC_TABLE_FILE=/sys/x\n").unwrap();
        assert_eq!(conf_get(&f, "CPU_DOCK_KHZ", ""), None);
        assert_eq!(
            conf_get(&f, "GPU_DOCK_HZ", "").as_deref(),
            Some("768000000")
        );
        assert_eq!(
            conf_get(&f, "EMC_CAP_FILE", ""),
            None,
            "fora do /sys: recusado"
        );
        assert_eq!(
            conf_get(&f, "EMC_TABLE_FILE", "/t").as_deref(),
            Some("/t/sys/x")
        );
        fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn teto_absoluto_vence_qualquer_coisa() {
        assert_eq!(clamp(3_000_000, F_CPU, A_CPU_P), A_CPU_P);
        assert_eq!(clamp(10, F_CPU, A_CPU_P), F_CPU);
    }
}
