//! Leituras do sistema para a barra (relógio e bateria) e execução das ações.

use crate::estado::Acao;
use crate::tela::Status;
use std::path::Path;
use std::process::Command;

/// HH:MM local. Relógio antes de 2024 = não acertado (a 2.x mostrava "--:--" e a Steam falhava no TLS).
pub fn hora() -> String {
    let agora = unsafe { libc::time(std::ptr::null_mut()) };
    let mut tm: libc::tm = unsafe { std::mem::zeroed() };
    if unsafe { libc::localtime_r(&agora, &mut tm) }.is_null() || tm.tm_year + 1900 < 2024 {
        return "--:--".into();
    }
    format!("{:02}:{:02}", tm.tm_hour, tm.tm_min)
}

/// Primeira bateria em /sys/class/power_supply (no PC sem bateria: None).
pub fn bateria(raiz: &Path) -> Option<(u8, bool)> {
    for e in std::fs::read_dir(raiz.join("class/power_supply")).ok()?.flatten() {
        let ler = |n: &str| std::fs::read_to_string(e.path().join(n)).map(|s| s.trim().to_string()).unwrap_or_default();
        if ler("type") == "Battery" {
            let cap = ler("capacity").parse::<u8>().ok()?.min(100);
            return Some((cap, ler("status") == "Charging" || ler("status") == "Full"));
        }
    }
    None
}

pub fn status() -> Status {
    Status { hora: hora(), bateria: bateria(Path::new("/sys")) }
}

/// Comando de cada ação. O perfil de energia passa pelo systemd (rhos-power-perfil@.service +
/// regra do polkit da imagem): a interface roda como usuário e o sysfs exige root.
pub fn comando(a: &Acao) -> Option<Vec<String>> {
    let v = |s: &[&str]| Some(s.iter().map(|x| x.to_string()).collect());
    match a {
        Acao::AbrirSteam => v(&["rhos-runtime", "steam", "iniciar"]),
        Acao::AbrirAndroid => v(&["rhos-runtime", "android", "iniciar"]),
        Acao::BuscarNaLoja(t) => Some(vec!["rhos-loja".into(), "buscar-na-loja".into(), t.clone(), "play".into()]),
        Acao::Suspender => v(&["systemctl", "suspend"]),
        Acao::Desligar => v(&["systemctl", "poweroff"]),
        Acao::Reiniciar => v(&["systemctl", "reboot"]),
        Acao::PerfilEnergia(p) => Some(vec!["systemctl".into(), "start".into(), format!("rhos-power-perfil@{p}.service")]),
        Acao::Sair => None,
    }
}

/// Roda sem travar a interface (o filho é recolhido numa thread). RHOS_UI_SECO=1 só registra.
pub fn executar(a: &Acao) {
    let Some(cmd) = comando(a) else { return };
    eprintln!("rhos-ui: {}", cmd.join(" "));
    if std::env::var_os("RHOS_UI_SECO").is_some() {
        return;
    }
    match Command::new(&cmd[0]).args(&cmd[1..]).spawn() {
        Ok(mut filho) => {
            std::thread::spawn(move || {
                if let Ok(st) = filho.wait() {
                    if !st.success() {
                        eprintln!("rhos-ui: {} terminou com {st}", cmd.join(" "));
                    }
                }
            });
        }
        Err(e) => eprintln!("rhos-ui: não consegui rodar {}: {e}", cmd[0]),
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn bateria_do_sysfs() {
        let d = std::env::temp_dir().join(format!("rhos-ui-bat-{}", std::process::id()));
        let b = d.join("class/power_supply/battery");
        std::fs::create_dir_all(&b).unwrap();
        std::fs::create_dir_all(d.join("class/power_supply/usb")).unwrap();
        std::fs::write(d.join("class/power_supply/usb/type"), "USB\n").unwrap();
        assert_eq!(bateria(&d), None, "sem bateria");
        std::fs::write(b.join("type"), "Battery\n").unwrap();
        std::fs::write(b.join("capacity"), "57\n").unwrap();
        std::fs::write(b.join("status"), "Charging\n").unwrap();
        assert_eq!(bateria(&d), Some((57, true)));
        std::fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn perfil_de_energia_passa_pelo_systemd() {
        assert_eq!(
            comando(&Acao::PerfilEnergia("economia")).unwrap(),
            ["systemctl", "start", "rhos-power-perfil@economia.service"]
        );
        assert_eq!(comando(&Acao::AbrirSteam).unwrap(), ["rhos-runtime", "steam", "iniciar"]);
        assert!(comando(&Acao::Sair).is_none());
    }
}
