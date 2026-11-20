//! rhos plataforma [--stdout]: detecta no boot o que a plataforma oferece e grava /run/rhos/plataforma.toml
//! (porta de system/platform/rhos-plataforma; o rhos-runtime lê para escolher DXVK/VKD3D e a sincronização).
//!   trilha : B se houver render node do nouveau, A se houver o nvgpu (driver NVIDIA), senão "?"
//!   vulkan : maior apiVersion entre as GPUs reais do vulkaninfo (CPU/llvmpipe/lavapipe não contam)
//!   ntsync : /dev/ntsync existe
//! Na trilha B o NVK recusa o Tegra sem NVK_I_WANT_A_BROKEN_VULKAN_DRIVER=1: ligado só nesta consulta.
//! Testes: RHOS_SYSFS troca /sys e /dev; RHOS_RUN troca /run/rhos; RHOS_VULKANINFO troca o comando.

use std::fs;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::time::{Duration, Instant};

fn driver_de(p: &Path, no: &str) -> String {
    fs::read_to_string(p.join(format!("sys/class/drm/{no}/device/uevent")))
        .ok()
        .and_then(|t| {
            t.lines()
                .find_map(|l| l.strip_prefix("DRIVER=").map(str::to_string))
        })
        .unwrap_or_default()
}

pub fn trilha(p: &Path) -> &'static str {
    let nos = fs::read_dir(p.join("dev/dri"))
        .map(|it| {
            it.flatten()
                .map(|e| e.file_name().to_string_lossy().into_owned())
                .collect::<Vec<_>>()
        })
        .unwrap_or_default();
    if nos
        .iter()
        .filter(|n| n.starts_with("renderD"))
        .any(|n| driver_de(p, n) == "nouveau")
    {
        "B"
    } else if p.join("dev/nvhost-ctrl-gpu").exists() || p.join("sys/devices/gpu.0").is_dir() {
        "A"
    } else {
        "?"
    }
}

/// (versão maior.menor, driver) da GPU real com o Vulkan mais novo no `vulkaninfo --summary`.
/// Aceita "apiVersion = 1.3.335" e o formato antigo "apiVersion = 4202627 (1.2.131)".
pub fn melhor_vulkan(saida: &str) -> Option<(String, String)> {
    let mut gpus: Vec<(u32, u32, String, bool)> = Vec::new(); // (maior, menor, driver, é CPU)
    let mut atual: Option<(u32, u32, String, bool)> = None;
    let fechar = |a: &mut Option<(u32, u32, String, bool)>,
                  g: &mut Vec<(u32, u32, String, bool)>| {
        if let Some(x) = a.take() {
            g.push(x);
        }
    };
    for l in saida.lines() {
        let t = l.trim();
        if t.starts_with("GPU")
            && t.ends_with(':')
            && t[3..t.len() - 1].chars().all(|c| c.is_ascii_digit())
        {
            fechar(&mut atual, &mut gpus);
            atual = Some((0, 0, String::new(), false));
            continue;
        }
        let Some(a) = atual.as_mut() else { continue };
        if let Some(v) = t.strip_prefix("apiVersion") {
            // a última sequência a.b.c da linha (no formato antigo ela vem entre parênteses)
            if let Some(ver) = v
                .split(|c: char| !(c.is_ascii_digit() || c == '.'))
                .rev()
                .find(|s| s.matches('.').count() == 2)
            {
                let mut it = ver.split('.');
                a.0 = it.next().and_then(|x| x.parse().ok()).unwrap_or(0);
                a.1 = it.next().and_then(|x| x.parse().ok()).unwrap_or(0);
            }
        } else if t.starts_with("deviceType") {
            a.3 = t.contains("TYPE_CPU");
        } else if let Some(d) = t.strip_prefix("driverName") {
            a.2 = d.trim_start_matches([' ', '=']).trim().to_string();
        }
    }
    fechar(&mut atual, &mut gpus);
    gpus.into_iter()
        .filter(|g| !g.3 && (g.0, g.1) > (0, 0))
        .max_by_key(|g| (g.0, g.1))
        .map(|g| (format!("{}.{}", g.0, g.1), g.2))
}

/// vulkaninfo --summary com o NVK liberado e limite de 20 s (o boot não pode travar aqui).
fn rodar_vulkaninfo() -> Option<String> {
    let cmd = std::env::var("RHOS_VULKANINFO").unwrap_or_else(|_| "vulkaninfo".into());
    let mut filho = Command::new(cmd)
        .arg("--summary")
        .env("NVK_I_WANT_A_BROKEN_VULKAN_DRIVER", "1")
        .stdout(Stdio::piped())
        .stderr(Stdio::null())
        .spawn()
        .ok()?;
    let inicio = Instant::now();
    loop {
        match filho.try_wait() {
            Ok(Some(st)) => {
                if !st.success() {
                    return None;
                }
                let mut s = String::new();
                use std::io::Read;
                filho.stdout.take()?.read_to_string(&mut s).ok()?;
                return Some(s);
            }
            Ok(None) if inicio.elapsed() < Duration::from_secs(20) => {
                std::thread::sleep(Duration::from_millis(50))
            }
            _ => {
                let _ = filho.kill();
                return None;
            }
        }
    }
}

pub fn conteudo(p: &Path, vulkaninfo: Option<&str>) -> String {
    let t = trilha(p);
    let ntsync = p.join("dev/ntsync").exists();
    let mut s = format!("# gerado pelo rhos-plataforma no boot; ajuste manual: /etc/rhos/plataforma.toml\ntrilha = \"{t}\"\nntsync = {ntsync}\nfsync = true");
    match vulkaninfo.and_then(melhor_vulkan) {
        Some((v, d)) => s.push_str(&format!("\nvulkan = \"{v}\"\nvulkan_driver = \"{}\"", if d.is_empty() { "?" } else { &d })),
        None => eprintln!("rhos-plataforma: nenhuma GPU Vulkan encontrada: o rhos-runtime fica no mínimo (Vulkan 1.2, Sarek e VKD3D 2.3.1)"),
    }
    s
}

pub fn rodar(args: &[String]) -> Result<(), String> {
    let p = PathBuf::from(std::env::var("RHOS_SYSFS").unwrap_or_default() + "/");
    let vi = rodar_vulkaninfo();
    let c = conteudo(&p, vi.as_deref());
    if args.first().map(String::as_str) == Some("--stdout") {
        println!("{c}");
        return Ok(());
    }
    let run = PathBuf::from(std::env::var("RHOS_RUN").unwrap_or_else(|_| "/run/rhos".into()));
    fs::create_dir_all(&run).map_err(|e| format!("{}: {e}", run.display()))?;
    let tmp = run.join("plataforma.toml.tmp");
    fs::write(&tmp, format!("{c}\n")).map_err(|e| e.to_string())?;
    fs::rename(&tmp, run.join("plataforma.toml")).map_err(|e| e.to_string())?;
    eprintln!(
        "rhos-plataforma: {}",
        c.lines().skip(1).collect::<Vec<_>>().join(" ")
    );
    Ok(())
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn nvk_vence_o_llvmpipe() {
        let s = "GPU0:\n\tapiVersion = 1.3.335\n\tdeviceType = PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU\n\tdriverName = NVK\nGPU1:\n\tapiVersion = 1.4.335\n\tdeviceType = PHYSICAL_DEVICE_TYPE_CPU\n\tdriverName = llvmpipe\n";
        assert_eq!(melhor_vulkan(s), Some(("1.3".into(), "NVK".into())));
    }

    #[test]
    fn formato_antigo_do_driver_nvidia() {
        let s = "GPU0:\n\tapiVersion = 4202627 (1.2.131)\n\tdeviceType = PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU\n\tdriverName = NVIDIA\n";
        assert_eq!(melhor_vulkan(s), Some(("1.2".into(), "NVIDIA".into())));
    }

    #[test]
    fn so_cpu_nao_conta() {
        let s = "GPU0:\n\tapiVersion = 1.4.335\n\tdeviceType = PHYSICAL_DEVICE_TYPE_CPU\n\tdriverName = llvmpipe\n";
        assert_eq!(melhor_vulkan(s), None);
        assert_eq!(melhor_vulkan(""), None);
    }
}
