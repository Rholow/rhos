//! rhos relogio: hora certa desde o boot, sem gravar no RTC do Switch.
//!
//! O RTC do PMIC (max77620, rtc0) é um contador cru que o Horizon também usa: ele guarda na NAND a
//! diferença entre esse contador e a hora real (no aparelho do dono o contador marca o ano 2000, logs
//! de 20/11/2026). Gravar a hora certa nele mudaria o relógio do Horizon (CLAUDE.md: não mexer no
//! Horizon). Então o RhOS faz como o Horizon: guarda a SUA diferença em /var/lib/rhos/relogio e, no boot,
//! hora = contador + diferença. O chrony (sem rtcsync: o kernel não grava o rtc0) acerta pela internet, e
//! "salvar" atualiza a diferença depois de cada sincronização.
//!
//!   rhos relogio boot     no boot, antes do sysinit: acerta a hora pelo RTC + diferença salva
//!   rhos relogio salvar   com o chrony sincronizado, grava a diferença (timer a cada 15 min)
//!   rhos relogio status   mostra contador, diferença e hora calculada
//!
//! Testes: RHOS_RTC (arquivo com os segundos do contador), RHOS_RELOGIO (arquivo da diferença),
//! RHOS_CHRONYC (programa) e RHOS_RELOGIO_SECO=1 (não muda a hora do sistema, só mostra).

use std::fs;
use std::path::PathBuf;
use std::process::Command;

/// 01/01/2025: hora calculada antes disso é lixo (contador zerado, diferença corrompida).
const MINIMO: i64 = 1_735_689_600;
/// 01/01/2100.
const MAXIMO: i64 = 4_102_444_800;

fn var(nome: &str, padrao: &str) -> String {
    std::env::var(nome)
        .ok()
        .filter(|v| !v.is_empty())
        .unwrap_or_else(|| padrao.to_string())
}

fn arquivo_rtc() -> PathBuf {
    PathBuf::from(var("RHOS_RTC", "/sys/class/rtc/rtc0/since_epoch"))
}

fn arquivo_diferenca() -> PathBuf {
    PathBuf::from(var("RHOS_RELOGIO", "/var/lib/rhos/relogio"))
}

fn ler_i64(p: &PathBuf) -> Option<i64> {
    fs::read_to_string(p)
        .ok()?
        .split_whitespace()
        .next()?
        .parse()
        .ok()
}

fn agora() -> i64 {
    unsafe { libc::time(std::ptr::null_mut()) as i64 }
}

/// Hora calculada pelo contador e pela diferença, se fizer sentido.
pub fn calcular(contador: i64, diferenca: i64) -> Option<i64> {
    let h = contador.checked_add(diferenca)?;
    (MINIMO..MAXIMO).contains(&h).then_some(h)
}

/// O chrony já sincronizou? ("Leap status : Normal" no `chronyc -n tracking`; sem fonte é
/// "Not synchronised").
pub fn sincronizado(tracking: &str) -> bool {
    tracking.lines().any(|l| {
        let mut p = l.splitn(2, ':');
        p.next().map(str::trim) == Some("Leap status") && p.next().map(str::trim) == Some("Normal")
    })
}

fn acertar(alvo: i64) -> Result<(), String> {
    if std::env::var_os("RHOS_RELOGIO_SECO").is_some() {
        println!("rhos-relogio: (seco) acertaria para {alvo}");
        return Ok(());
    }
    let ts = libc::timespec {
        tv_sec: alvo as libc::time_t,
        tv_nsec: 0,
    };
    if unsafe { libc::clock_settime(libc::CLOCK_REALTIME, &ts) } != 0 {
        return Err(format!(
            "clock_settime: {}",
            std::io::Error::last_os_error()
        ));
    }
    Ok(())
}

fn boot() -> Result<(), String> {
    let Some(contador) = ler_i64(&arquivo_rtc()) else {
        eprintln!(
            "rhos-relogio: sem o RTC ({}); fica a hora do systemd",
            arquivo_rtc().display()
        );
        return Ok(());
    };
    let Some(dif) = ler_i64(&arquivo_diferenca()) else {
        eprintln!(
            "rhos-relogio: ainda sem diferença salva (1º boot): o chrony acerta quando houver rede"
        );
        return Ok(());
    };
    let Some(alvo) = calcular(contador, dif) else {
        eprintln!("rhos-relogio: hora calculada fora do intervalo (contador {contador}, diferença {dif}); ignorada");
        return Ok(());
    };
    let antes = agora();
    if (alvo - antes).abs() <= 2 {
        return Ok(());
    }
    acertar(alvo)?;
    println!("rhos-relogio: hora acertada pelo RTC (+{}s)", alvo - antes);
    Ok(())
}

fn salvar() -> Result<(), String> {
    let o = Command::new(var("RHOS_CHRONYC", "chronyc"))
        .args(["-n", "tracking"])
        .output()
        .map_err(|e| format!("chronyc: {e}"))?;
    if !sincronizado(&String::from_utf8_lossy(&o.stdout)) {
        println!("rhos-relogio: chrony ainda não sincronizou; nada salvo");
        return Ok(());
    }
    let contador = ler_i64(&arquivo_rtc())
        .ok_or_else(|| format!("sem o RTC ({})", arquivo_rtc().display()))?;
    let dif = agora() - contador;
    let destino = arquivo_diferenca();
    let anterior = ler_i64(&destino);
    if anterior == Some(dif) {
        return Ok(());
    }
    if let Some(d) = destino.parent() {
        fs::create_dir_all(d).map_err(|e| format!("{}: {e}", d.display()))?;
    }
    // gravação atômica: um desligamento no meio não deixa o arquivo pela metade
    let tmp = destino.with_extension("tmp");
    fs::write(&tmp, format!("{dif}\n")).map_err(|e| format!("{}: {e}", tmp.display()))?;
    fs::rename(&tmp, &destino).map_err(|e| format!("{}: {e}", destino.display()))?;
    println!("rhos-relogio: diferença do RTC salva ({dif}s; antes {anterior:?})");
    Ok(())
}

fn status() -> Result<(), String> {
    let c = ler_i64(&arquivo_rtc());
    let d = ler_i64(&arquivo_diferenca());
    println!("contador do RTC: {c:?}");
    println!("diferença salva: {d:?}");
    println!("hora do sistema: {}", agora());
    if let (Some(c), Some(d)) = (c, d) {
        println!("hora pelo RTC:   {:?}", calcular(c, d));
    }
    Ok(())
}

pub fn rodar(args: &[String]) -> Result<(), String> {
    match args.first().map(String::as_str) {
        Some("boot") => boot(),
        Some("salvar") => salvar(),
        Some("status") | None => status(),
        Some(o) => Err(format!(
            "relogio: comando desconhecido {o:?} (boot | salvar | status)"
        )),
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn hora_pelo_contador_e_pela_diferenca() {
        // contador do aparelho do dono (2000-03-09) + diferença de ~26 anos = 20/11/2026
        let contador = 952_627_644;
        let dif = 1_795_179_945 - contador;
        assert_eq!(calcular(contador, dif), Some(1_795_179_945));
        assert_eq!(
            calcular(contador, 0),
            None,
            "sem diferença o ano 2000 não vale"
        );
        assert_eq!(calcular(i64::MAX, 1), None);
    }

    #[test]
    fn chrony_sincronizado_so_com_leap_normal() {
        let ok = "Reference ID    : C8A0074A (a.st1.ntp.br)\nStratum         : 2\nLeap status     : Normal\n";
        let nao = "Reference ID    : 00000000 ()\nStratum         : 0\nLeap status     : Not synchronised\n";
        assert!(sincronizado(ok));
        assert!(!sincronizado(nao));
        assert!(!sincronizado(""));
    }

    #[test]
    fn salvar_e_boot_com_arquivos_falsos() {
        let _trava = crate::TRAVA_PROGRAMAS_FALSOS
            .lock()
            .unwrap_or_else(|e| e.into_inner());
        let d = std::env::temp_dir().join(format!("rhos-relogio-{}", std::process::id()));
        fs::create_dir_all(&d).unwrap();
        let rtc = d.join("rtc");
        fs::write(&rtc, "952627644\n").unwrap();
        let ch = d.join("chronyc");
        fs::write(&ch, "#!/bin/sh\necho 'Leap status     : Normal'\n").unwrap();
        use std::os::unix::fs::PermissionsExt;
        fs::set_permissions(&ch, fs::Permissions::from_mode(0o755)).unwrap();
        std::env::set_var("RHOS_RTC", &rtc);
        std::env::set_var("RHOS_RELOGIO", d.join("var/relogio"));
        std::env::set_var("RHOS_CHRONYC", &ch);
        std::env::set_var("RHOS_RELOGIO_SECO", "1");
        salvar().unwrap();
        let dif: i64 = fs::read_to_string(d.join("var/relogio"))
            .unwrap()
            .trim()
            .parse()
            .unwrap();
        assert!((agora() - 952_627_644 - dif).abs() <= 1);
        boot().unwrap();
        fs::remove_dir_all(&d).unwrap();
    }
}
