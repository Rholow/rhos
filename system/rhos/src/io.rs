//! rhos io <disco>: escalonador de E/S do microSD (porta de system/perf/rhos-io-escalonador).
//!   kernel novo (trilha B, blk-mq): BFQ, que prioriza quem está interagindo (o jogo carregando) sobre
//!   E/S de fundo (swap, gravação, atualização). Kernel 4.9 (trilha A): deadline.
//! Preferência: RHOS_IO_ESCALONADOR (ou ESCALONADOR= em /etc/rhos/io.conf) > bfq > mq-deadline > deadline.
//! Testes: RHOS_SYSFS troca /sys; RHOS_ETC troca /etc/rhos.

use std::fs;
use std::path::PathBuf;

/// Só mmcblkN (o microSD): nunca partições (mmcblk0p1) nem outros discos.
pub fn e_microsd(d: &str) -> bool {
    d.strip_prefix("mmcblk")
        .is_some_and(|n| !n.is_empty() && n.len() <= 2 && n.chars().all(|c| c.is_ascii_digit()))
}

/// Escalonadores oferecidos ("[mq-deadline] kyber bfq none" -> mq-deadline, kyber, bfq, none).
pub fn oferecidos(linha: &str) -> Vec<String> {
    linha
        .split_whitespace()
        .map(|s| s.trim_matches(|c| c == '[' || c == ']').to_string())
        .collect()
}

/// O primeiro da ordem de preferência que o kernel oferece.
pub fn escolher(oferta: &[String], preferido: Option<&str>) -> Option<String> {
    preferido
        .into_iter()
        .chain(["bfq", "mq-deadline", "deadline"])
        .find(|p| oferta.iter().any(|o| o == p))
        .map(String::from)
}

fn preferencia() -> Option<String> {
    if let Some(p) = std::env::var("RHOS_IO_ESCALONADOR")
        .ok()
        .filter(|s| !s.is_empty())
    {
        return Some(p);
    }
    let etc = std::env::var("RHOS_ETC").unwrap_or_else(|_| "/etc/rhos".into());
    let txt = fs::read_to_string(PathBuf::from(etc).join("io.conf")).ok()?;
    txt.lines()
        .rev()
        .filter_map(|l| l.strip_prefix("ESCALONADOR="))
        .map(|v| {
            v.chars()
                .take_while(|c| c.is_ascii_lowercase() || *c == '-')
                .collect::<String>()
        })
        .find(|v| !v.is_empty())
}

pub fn rodar(args: &[String]) -> Result<(), String> {
    let d = args.first().ok_or("uso: rhos io <disco>")?;
    if !e_microsd(d) {
        return Ok(());
    }
    let q = PathBuf::from(format!(
        "{}/sys/block/{d}/queue",
        std::env::var("RHOS_SYSFS").unwrap_or_default()
    ));
    let Ok(linha) = fs::read_to_string(q.join("scheduler")) else {
        return Ok(());
    };
    if let Some(e) = escolher(&oferecidos(&linha), preferencia().as_deref()) {
        fs::write(q.join("scheduler"), format!("{e}\n")).map_err(|x| format!("scheduler: {x}"))?;
    }
    // BFQ: baixa latência ligada (padrão do kernel; garante caso alguém tenha mudado)
    let ll = q.join("iosched/low_latency");
    if ll.exists() {
        let _ = fs::write(ll, "1\n");
    }
    fs::write(q.join("read_ahead_kb"), "512\n").map_err(|x| format!("read_ahead_kb: {x}"))
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn so_o_microsd() {
        assert!(e_microsd("mmcblk0") && e_microsd("mmcblk12"));
        assert!(
            !e_microsd("mmcblk0p1")
                && !e_microsd("sda")
                && !e_microsd("mmcblk")
                && !e_microsd("mmcblk123")
        );
    }

    #[test]
    fn ordem_de_preferencia() {
        let o = oferecidos("[mq-deadline] kyber bfq none");
        assert_eq!(escolher(&o, None).as_deref(), Some("bfq"));
        assert_eq!(escolher(&o, Some("kyber")).as_deref(), Some("kyber"));
        assert_eq!(escolher(&o, Some("inexistente")).as_deref(), Some("bfq"));
        assert_eq!(
            escolher(&oferecidos("noop [cfq] deadline"), None).as_deref(),
            Some("deadline")
        );
        assert_eq!(escolher(&oferecidos("none"), None), None);
    }
}
