//! rhos oc-validar <cpu|gpu|emc> (= rhos-oc-validar): validação de OC seguro, degrau por degrau, NO
//! PRÓPRIO APARELHO (ADR 0003), no lugar do tools/oc-validate.sh (mesmos casos de
//! tools/tests/test-oc-validate.sh). Agora vem na imagem (/usr/libexec/rhos/rhos-oc-validar).
//!
//!   sudo rhos oc-validar cpu            # valida a CPU no modo atual (portátil ou dock)
//!   sudo rhos oc-validar gpu
//!   sudo rhos oc-validar emc            # RAM: EMC_CAP_FILE em /etc/rhos/power.conf ou debugfs do tegra210-emc
//!   DURACAO=600 sudo rhos oc-validar cpu
//!
//! 1. Para cada frequência da tabela do kernel acima da fábrica e até o teto absoluto, em ordem
//!    crescente, fixa min=max nessa frequência e roda o estresse.
//! 2. ANTES de cada degrau grava "dominio modo freq" em /var/lib/rhos/oc-em-teste + sync: se o aparelho
//!    travar, no próximo boot o rhos-power registra esse degrau como reprovado.
//! 3. Para no primeiro erro: estresse falhou, temperatura >= TEMP_ABORTA ou erro NOVO no dmesg.
//! 4. Teto gravado em /etc/rhos/oc-validado.conf = último degrau aprovado MENOS UM degrau.
//! 5. Ao sair (normal, erro ou Ctrl+C), volta ao perfil salvo pelo rhos-power.
//!
//! No portátil exige carregador. Rollback: apagar /etc/rhos/oc-validado.conf desliga todo OC.
//! Variáveis (testes e ajuste): RHOS_SYSFS, RHOS_STATE_DIR, RHOS_ETC, RHOS_RUN, RHOS_POWER, RHOS_DMESG,
//! RHOS_POLL, DURACAO, TEMP_ABORTA, CPU_STRESS, GPU_STRESS, EMC_STRESS, RHOS_IGNORA_CARREGADOR.

use std::fs;
use std::io::Write;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::Duration;

// Mesmos números do rhos-power (ADR 0003)
const F_CPU: u64 = 1_020_000;
const F_GPU_P: u64 = 460_800_000;
const F_GPU_D: u64 = 768_000_000;
const F_EMC: u64 = 1_600_000_000;
const A_CPU_P: u64 = 1_581_000;
const A_CPU_D: u64 = 1_963_500;
const A_GPU_P: u64 = 537_600_000;
const A_GPU_D: u64 = 844_800_000;
const A_EMC: u64 = 2_133_000_000;

static PARAR: AtomicBool = AtomicBool::new(false);

extern "C" fn ao_sinal(_: libc::c_int) {
    PARAR.store(true, Ordering::SeqCst);
}

fn var(n: &str, p: &str) -> String {
    std::env::var(n)
        .ok()
        .filter(|v| !v.is_empty())
        .unwrap_or_else(|| p.to_string())
}

fn ler(p: &Path) -> String {
    fs::read_to_string(p)
        .map(|s| s.trim().to_string())
        .unwrap_or_default()
}

fn sync() {
    unsafe { libc::sync() };
}

/// Números da tabela, em ordem, acima do piso e até o teto, abaixo do limite reprovado.
pub fn degraus(tabela: &str, piso: u64, teto: u64, limite: Option<u64>) -> Vec<u64> {
    let mut v: Vec<u64> = tabela
        .split_whitespace()
        .filter_map(|x| x.parse().ok())
        .filter(|&f| f > piso && f <= teto)
        .collect();
    v.sort_unstable();
    if let Some(l) = limite {
        v.retain(|&f| f < l);
    }
    v
}

/// Menor degrau já reprovado (ou que travou) deste domínio e modo no log.
pub fn limite_reprovado(log: &str, dom: &str, modo: &str) -> Option<u64> {
    let mut m: Option<u64> = None;
    for pref in [
        format!("travou: {dom} {modo} "),
        format!("reprovado: {dom} {modo} "),
    ] {
        for (i, _) in log.match_indices(&pref) {
            let n: String = log[i + pref.len()..]
                .chars()
                .take_while(|c| c.is_ascii_digit())
                .collect();
            if let Ok(f) = n.parse::<u64>() {
                m = Some(m.map_or(f, |x| x.min(f)));
            }
        }
    }
    m
}

/// Teto com margem de um degrau: o penúltimo aprovado; com menos de dois, a fábrica.
pub fn teto_com_margem(aprovados: &[u64], piso: u64) -> u64 {
    if aprovados.len() >= 2 {
        aprovados[aprovados.len() - 2]
    } else {
        piso
    }
}

struct Val {
    sys: PathBuf,
    sysfs: String,
    rel: PathBuf,
}

impl Val {
    fn say(&self, m: &str) {
        eprintln!("oc-validate: {m}");
        if let Ok(mut f) = fs::OpenOptions::new()
            .create(true)
            .append(true)
            .open(&self.rel)
        {
            let _ = writeln!(f, "oc-validate: {m}");
        }
    }

    fn docked(&self) -> bool {
        let sw = self.sys.join("class/switch/dp/state");
        if sw.exists() {
            return ler(&sw) == "1";
        }
        fs::read_dir(self.sys.join("class/drm"))
            .into_iter()
            .flatten()
            .flatten()
            .any(|e| {
                let n = e.file_name().to_string_lossy().into_owned();
                n.starts_with("card")
                    && n.contains("-DP-")
                    && ler(&e.path().join("status")) == "connected"
            })
    }

    fn carregando(&self) -> bool {
        fs::read_dir(self.sys.join("class/power_supply"))
            .into_iter()
            .flatten()
            .flatten()
            .any(|e| {
                ler(&e.path().join("type")) == "Battery"
                    && matches!(ler(&e.path().join("status")).as_str(), "Charging" | "Full")
            })
    }

    fn temp_max(&self) -> u64 {
        let mut b = 0;
        for e in fs::read_dir(self.sys.join("class/thermal"))
            .into_iter()
            .flatten()
            .flatten()
        {
            if !e.file_name().to_string_lossy().starts_with("thermal_zone") {
                continue;
            }
            let ty = ler(&e.path().join("type"));
            if [
                "PMIC", "pmic", "fan", "Fan", "battery", "Battery", "charger",
            ]
            .iter()
            .any(|x| ty.contains(x))
            {
                continue;
            }
            if let Ok(t) = ler(&e.path().join("temp")).parse::<u64>() {
                b = b.max(t);
            }
        }
        b
    }

    fn cpus(&self) -> Vec<PathBuf> {
        let mut v: Vec<PathBuf> = fs::read_dir(self.sys.join("devices/system/cpu"))
            .into_iter()
            .flatten()
            .flatten()
            .filter(|e| {
                let n = e.file_name().to_string_lossy().into_owned();
                n.len() > 3 && n.starts_with("cpu") && n[3..].chars().all(|c| c.is_ascii_digit())
            })
            .map(|e| e.path().join("cpufreq"))
            .filter(|p| p.is_dir())
            .collect();
        v.sort();
        v
    }
}

fn dmesg_linhas(cmd: &str) -> Vec<String> {
    Command::new(cmd)
        .stderr(Stdio::null())
        .output()
        .map(|o| {
            String::from_utf8_lossy(&o.stdout)
                .lines()
                .map(str::to_string)
                .collect()
        })
        .unwrap_or_default()
}

fn erro_no_dmesg(linhas: &[String]) -> bool {
    let r = regex_lite::Regex::new(r"(?i)nvgpu.*(error|timeout|fault)|nouveau.*(error|timeout|fault)|mmu fault|kernel bug|oops").unwrap();
    linhas.iter().any(|l| r.is_match(l))
}

fn conf_path(etc: &Path, chave: &str) -> Option<String> {
    let t = fs::read_to_string(etc.join("power.conf")).ok()?;
    t.lines()
        .filter_map(|l| l.strip_prefix(&format!("{chave}=")))
        .filter_map(|v| v.split_whitespace().next())
        .rfind(|v| v.starts_with("/sys/"))
        .map(str::to_string)
}

fn agora() -> String {
    Command::new("date")
        .arg("-Iseconds")
        .output()
        .map(|o| String::from_utf8_lossy(&o.stdout).trim().to_string())
        .unwrap_or_default()
}

pub fn rodar(args: &[String]) -> Result<(), String> {
    let dom = args.first().map(String::as_str).unwrap_or("");
    if !matches!(dom, "cpu" | "gpu" | "emc") {
        eprintln!("uso: rhos oc-validar cpu|gpu|emc   (DURACAO=segundos por degrau; ADR 0003)");
        std::process::exit(2);
    }
    let sysfs = std::env::var("RHOS_SYSFS").unwrap_or_default();
    let sys = PathBuf::from(format!("{sysfs}/sys"));
    let state = PathBuf::from(var("RHOS_STATE_DIR", "/var/lib/rhos"));
    let etc = PathBuf::from(var("RHOS_ETC", "/etc/rhos"));
    let run = PathBuf::from(var("RHOS_RUN", "/run/rhos"));
    let duracao: u64 = var("DURACAO", "300").parse().unwrap_or(300);
    let aborta: u64 = var("TEMP_ABORTA", "85000").parse().unwrap_or(85_000);
    let poll: f64 = var("RHOS_POLL", "2").parse().unwrap_or(2.0);
    let dmesg = var("RHOS_DMESG", "dmesg");
    let power = var("RHOS_POWER", "/usr/libexec/rhos/rhos-power");
    let (marca, falhas) = (state.join("oc-em-teste"), state.join("oc-reprovado.log"));
    let (lock, valid) = (run.join("oc-validate.lock"), etc.join("oc-validado.conf"));
    let outdir = state.join("oc-validacao");
    for d in [&outdir, &run, &etc] {
        fs::create_dir_all(d).map_err(|e| format!("{}: {e}", d.display()))?;
    }
    let ts = Command::new("date")
        .arg("+%Y%m%d-%H%M%S")
        .output()
        .map(|o| String::from_utf8_lossy(&o.stdout).trim().to_string())
        .unwrap_or_default();
    let v = Val {
        sys: sys.clone(),
        sysfs: sysfs.clone(),
        rel: outdir.join(format!("{ts}-{dom}.log")),
    };
    if lock.exists() {
        v.say(&format!(
            "outra validação já está rodando ({})",
            lock.display()
        ));
        std::process::exit(1);
    }
    let modo = if v.docked() { "dock" } else { "portatil" };
    if modo == "portatil" && !v.carregando() && std::env::var_os("RHOS_IGNORA_CARREGADOR").is_none()
    {
        v.say("conecte o carregador para validar no modo portátil");
        std::process::exit(1);
    }
    let mut gpu_dir = sys.join("devices/gpu.0/devfreq/57000000.gpu"); // 4.9 (nvgpu)
    if !gpu_dir.is_dir() {
        gpu_dir = sys.join("class/devfreq/57000000.gpu"); // linux-nx (nouveau)
    }
    let mut emc_cap = conf_path(&etc, "EMC_CAP_FILE");
    let mut emc_tab = conf_path(&etc, "EMC_TABLE_FILE");
    if emc_cap.is_none() && sys.join("kernel/debug/emc/max_rate").exists() {
        emc_cap = Some("/sys/kernel/debug/emc/max_rate".into()); // linux-nx: tegra210-emc
        emc_tab = emc_tab.or(Some("/sys/kernel/debug/emc/available_rates".into()));
    }
    let tab_cpu = sys.join("devices/system/cpu/cpu0/cpufreq/scaling_available_frequencies");
    let est = |n: &str, p: &str| var(n, p);
    let (tab, piso, teto, chave, estresse) = match (dom, modo) {
        ("cpu", "portatil") => (
            tab_cpu,
            F_CPU,
            A_CPU_P,
            "CPU_PORTATIL_KHZ",
            est(
                "CPU_STRESS",
                &format!("stress-ng --cpu 4 --cpu-method matrixprod --verify --timeout {duracao}s"),
            ),
        ),
        ("cpu", _) => (
            tab_cpu,
            F_CPU,
            A_CPU_D,
            "CPU_DOCK_KHZ",
            est(
                "CPU_STRESS",
                &format!("stress-ng --cpu 4 --cpu-method matrixprod --verify --timeout {duracao}s"),
            ),
        ),
        ("gpu", "portatil") => (
            gpu_dir.join("available_frequencies"),
            F_GPU_P,
            A_GPU_P,
            "GPU_PORTATIL_HZ",
            est("GPU_STRESS", "glmark2-es2 --run-forever"),
        ),
        ("gpu", _) => (
            gpu_dir.join("available_frequencies"),
            F_GPU_D,
            A_GPU_D,
            "GPU_DOCK_HZ",
            est("GPU_STRESS", "glmark2-es2 --run-forever"),
        ),
        _ => {
            let Some(_) = emc_cap else {
                v.say(&format!(
                    "EMC_CAP_FILE não configurado em {}/power.conf: OC de RAM ainda não é possível",
                    etc.display()
                ));
                std::process::exit(1);
            };
            (
                PathBuf::from(format!("{sysfs}{}", emc_tab.clone().unwrap_or_default())),
                F_EMC,
                A_EMC,
                "EMC_HZ",
                est("EMC_STRESS", "memtester 1024M 1"),
            )
        }
    };
    let Ok(tabela) = fs::read_to_string(&tab) else {
        v.say(&format!(
            "tabela de frequências não encontrada: {}",
            tab.display()
        ));
        std::process::exit(1);
    };
    let fixar = |f: u64| {
        let s = f.to_string();
        match dom {
            "cpu" => {
                for d in v.cpus() {
                    let _ = fs::write(d.join("scaling_max_freq"), &s);
                    let _ = fs::write(d.join("scaling_min_freq"), &s);
                }
            }
            "gpu" => {
                let _ = fs::write(gpu_dir.join("max_freq"), &s);
                let _ = fs::write(gpu_dir.join("min_freq"), &s);
            }
            _ => {
                let _ = fs::write(
                    format!("{}{}", v.sysfs, emc_cap.clone().unwrap_or_default()),
                    &s,
                );
            }
        }
    };
    let soltar = || match dom {
        "cpu" => {
            for d in v.cpus() {
                if let Some(min) = ler(&d.join("scaling_available_frequencies"))
                    .split_whitespace()
                    .next()
                {
                    let _ = fs::write(d.join("scaling_min_freq"), min);
                }
            }
        }
        "gpu" => {
            let _ = fs::write(gpu_dir.join("min_freq"), "0");
        }
        _ => {}
    };
    let limite = limite_reprovado(&fs::read_to_string(&falhas).unwrap_or_default(), dom, modo);
    let lista = degraus(&tabela, piso, teto, limite);
    if lista.is_empty() {
        v.say(&format!(
            "nenhum degrau acima da fábrica para testar (teto {teto}, reprovado em {})",
            limite.map_or("nenhum".into(), |l| l.to_string())
        ));
        return Ok(());
    }
    let _ = fs::write(&lock, "");
    // qualquer saída daqui em diante (inclusive erro) tira o lock e volta ao perfil salvo, como o trap do script
    let _guarda = Guarda {
        lock: lock.clone(),
        power: power.clone(),
    };
    unsafe {
        libc::signal(libc::SIGINT, ao_sinal as *const () as libc::sighandler_t);
        libc::signal(libc::SIGTERM, ao_sinal as *const () as libc::sighandler_t);
    }
    let txt: Vec<String> = lista.iter().map(u64::to_string).collect();
    v.say(&format!(
        "domínio={dom} modo={modo} degraus={} duração={duracao}s aborta>={aborta} m°C",
        txt.join(" ")
    ));
    let mut aprovados: Vec<u64> = Vec::new();
    for &f in &lista {
        if PARAR.load(Ordering::SeqCst) {
            break;
        }
        // só as mensagens do kernel geradas DURANTE este degrau contam
        let antes = dmesg_linhas(&dmesg).len();
        let _ = fs::write(&marca, format!("{dom} {modo} {f}\n"));
        sync();
        fixar(f);
        v.say(&format!("testando {f} ..."));
        let rel = fs::OpenOptions::new()
            .create(true)
            .append(true)
            .open(&v.rel)
            .map_err(|e| e.to_string())?;
        let rel2 = rel.try_clone().map_err(|e| e.to_string())?;
        let mut filho = Command::new("sh")
            .arg("-c")
            .arg(format!("timeout {duracao} {estresse}"))
            .stdout(rel)
            .stderr(rel2)
            .spawn()
            .map_err(|e| format!("estresse: {e}"))?;
        let (mut quente, mut pico) = (false, 0u64);
        let rc = loop {
            if let Ok(Some(s)) = filho.try_wait() {
                break s.code().unwrap_or(128);
            }
            let t = v.temp_max();
            pico = pico.max(t);
            if t >= aborta || PARAR.load(Ordering::SeqCst) {
                quente = t >= aborta;
                let _ = filho.kill();
                let s = filho.wait().map_err(|e| e.to_string())?;
                break s.code().unwrap_or(128);
            }
            std::thread::sleep(Duration::from_secs_f64(poll));
        };
        // timeout devolve 124 quando o estresse "para sempre" chega ao fim: isso é sucesso
        let mut motivo = if quente {
            format!("temperatura {pico} m°C")
        } else if rc == 0 || rc == 124 {
            String::new()
        } else if PARAR.load(Ordering::SeqCst) {
            "interrompido".into()
        } else {
            format!("estresse falhou (rc={rc})")
        };
        let depois = dmesg_linhas(&dmesg);
        if erro_no_dmesg(&depois[antes.min(depois.len())..]) {
            motivo = if motivo.is_empty() {
                "erro no dmesg".into()
            } else {
                format!("{motivo}; erro no dmesg")
            };
        }
        let _ = fs::remove_file(&marca);
        sync();
        if !motivo.is_empty() {
            if motivo != "interrompido" {
                if let Ok(mut l) = fs::OpenOptions::new()
                    .create(true)
                    .append(true)
                    .open(&falhas)
                {
                    let _ = writeln!(l, "{} reprovado: {dom} {modo} {f} ({motivo})", agora());
                }
            }
            v.say(&format!("REPROVADO em {f}: {motivo} (pico {pico} m°C)"));
            break;
        }
        v.say(&format!("aprovado {f} (pico {pico} m°C)"));
        aprovados.push(f);
    }
    let teto_v = teto_com_margem(&aprovados, piso);
    // grava/atualiza só a chave deste domínio+modo
    let mut linhas: Vec<String> = fs::read_to_string(&valid)
        .unwrap_or_default()
        .lines()
        .filter(|l| !l.starts_with(&format!("{chave}=")))
        .map(str::to_string)
        .collect();
    linhas.push(format!("{chave}={teto_v}"));
    let tmp = valid.with_extension("conf.tmp");
    fs::write(&tmp, linhas.join("\n") + "\n").map_err(|e| e.to_string())?;
    fs::rename(&tmp, &valid).map_err(|e| e.to_string())?;
    let ap: Vec<String> = aprovados.iter().map(u64::to_string).collect();
    v.say(&format!(
        "resultado: {chave}={teto_v} (aprovados: {}; margem de 1 degrau)",
        if ap.is_empty() {
            "nenhum".into()
        } else {
            ap.join(" ")
        }
    ));
    v.say(&format!("relatório: {}", v.rel.display()));
    // limpeza (como o trap do script): solta o piso, tira o lock e volta ao perfil salvo
    soltar();
    Ok(())
}

struct Guarda {
    lock: PathBuf,
    power: String,
}

impl Drop for Guarda {
    fn drop(&mut self) {
        let _ = fs::remove_file(&self.lock);
        let _ = Command::new(&self.power)
            .arg("apply")
            .stdout(Stdio::null())
            .stderr(Stdio::null())
            .status();
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn degraus_teto_e_limite() {
        let t = "204000 1020000 1224000 1428000 1581000 1785000 1963500 2091000";
        assert_eq!(
            degraus(t, F_CPU, A_CPU_D, None),
            vec![1224000, 1428000, 1581000, 1785000, 1963500]
        );
        assert_eq!(degraus(t, F_CPU, A_CPU_P, Some(1428000)), vec![1224000]);
    }

    #[test]
    fn reprovado_pega_o_menor() {
        let l = "x reprovado: cpu dock 1785000 (a)\ny travou: cpu dock 1581000\nz reprovado: cpu portatil 1224000 (b)\n";
        assert_eq!(limite_reprovado(l, "cpu", "dock"), Some(1581000));
        assert_eq!(limite_reprovado(l, "gpu", "dock"), None);
    }

    #[test]
    fn margem_de_um_degrau() {
        assert_eq!(
            teto_com_margem(&[1224000, 1428000, 1581000], F_CPU),
            1428000
        );
        assert_eq!(teto_com_margem(&[1224000], F_CPU), F_CPU);
        assert_eq!(teto_com_margem(&[], F_CPU), F_CPU);
    }
}
