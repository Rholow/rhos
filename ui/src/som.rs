//! Sons da interface (como na 2.x: mover, confirmar, voltar e o "tique" do volume).
//!
//! Os sons são gerados aqui (senoides curtas com ataque e queda suaves, sem arquivo nenhum) e tocados
//! pelo aplay (alsa-utils) no dispositivo padrão, que o pipewire-alsa leva ao PipeWire da sessão: o
//! volume do sistema e a troca alto-falante/fone valem para eles também.
//! Uma thread só: o aplay abre no 1º som e fica aberto 3 s depois do último (sons seguidos saem sem a
//! demora de abrir o dispositivo); parado, nada fica tocando (o PipeWire pode suspender o codec).
//! Sem som: RHOS_UI_SEM_SOM=1 (ou sem aplay, ou o pipewire fora: a interface segue muda, sem erro).

use std::io::Write;
use std::process::{Child, Command, Stdio};
use std::sync::mpsc;
use std::time::Duration;

pub const TAXA: u32 = 48_000;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Som {
    Mover,
    Confirmar,
    Voltar,
    Volume,
}

/// Uma nota: frequência (Hz), duração (ms) e volume (0..1).
fn notas(s: Som) -> &'static [(f32, u32, f32)] {
    match s {
        Som::Mover => &[(1568.0, 18, 0.10)],
        Som::Confirmar => &[(1046.5, 35, 0.16), (1568.0, 55, 0.16)],
        Som::Voltar => &[(1318.5, 35, 0.14), (880.0, 55, 0.14)],
        Som::Volume => &[(1174.7, 30, 0.14)],
    }
}

/// Amostras S16LE estéreo intercaladas do som (ataque de 2 ms e queda exponencial: sem estalo).
pub fn amostras(s: Som) -> Vec<i16> {
    let mut v = Vec::new();
    for &(f, ms, vol) in notas(s) {
        let n = (TAXA * ms / 1000) as usize;
        let ataque = (TAXA / 500) as usize; // 2 ms
        for i in 0..n {
            let t = i as f32 / TAXA as f32;
            let env_a = (i as f32 / ataque as f32).min(1.0);
            let env_q = (-(i as f32) / (n as f32 * 0.35)).exp();
            let fim = ((n - i) as f32 / ataque as f32).min(1.0);
            let x = (2.0 * std::f32::consts::PI * f * t).sin() * vol * env_a * env_q * fim;
            let a = (x * i16::MAX as f32) as i16;
            v.push(a);
            v.push(a);
        }
    }
    v
}

pub struct Sons {
    tx: Option<mpsc::Sender<Som>>,
}

fn abrir() -> Option<Child> {
    Command::new("aplay")
        .args([
            "-q",
            "-t",
            "raw",
            "-f",
            "S16_LE",
            "-r",
            "48000",
            "-c",
            "2",
            "--buffer-time=80000",
            "-",
        ])
        .stdin(Stdio::piped())
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .spawn()
        .ok()
}

fn fechar(p: &mut Option<Child>) {
    if let Some(mut c) = p.take() {
        drop(c.stdin.take());
        let _ = c.wait();
    }
}

impl Sons {
    pub fn iniciar() -> Self {
        if std::env::var_os("RHOS_UI_SEM_SOM").is_some()
            || std::env::var_os("RHOS_UI_SECO").is_some()
        {
            return Self { tx: None };
        }
        let (tx, rx) = mpsc::channel::<Som>();
        std::thread::spawn(move || {
            let mut player: Option<Child> = None;
            loop {
                let s = if player.is_some() {
                    match rx.recv_timeout(Duration::from_secs(3)) {
                        Ok(s) => s,
                        Err(mpsc::RecvTimeoutError::Timeout) => {
                            fechar(&mut player);
                            continue;
                        }
                        Err(mpsc::RecvTimeoutError::Disconnected) => break,
                    }
                } else {
                    match rx.recv() {
                        Ok(s) => s,
                        Err(_) => break,
                    }
                };
                // sons acumulados (direcional segurado): toca só o último
                let s = rx.try_iter().last().unwrap_or(s);
                if player.is_none() {
                    player = abrir();
                }
                let bytes: Vec<u8> = amostras(s).iter().flat_map(|a| a.to_le_bytes()).collect();
                let ok = player
                    .as_mut()
                    .and_then(|p| p.stdin.as_mut())
                    .is_some_and(|i| i.write_all(&bytes).is_ok());
                if !ok {
                    fechar(&mut player); // aplay saiu (sem dispositivo): tenta abrir de novo no próximo som
                }
            }
            fechar(&mut player);
        });
        Self { tx: Some(tx) }
    }

    pub fn tocar(&self, s: Som) {
        if let Some(t) = &self.tx {
            let _ = t.send(s);
        }
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn sons_curtos_estereo_e_sem_estalo() {
        for s in [Som::Mover, Som::Confirmar, Som::Voltar, Som::Volume] {
            let a = amostras(s);
            assert_eq!(a.len() % 2, 0, "estéreo");
            let ms = a.len() / 2 * 1000 / TAXA as usize;
            assert!((10..=120).contains(&ms), "{s:?}: {ms} ms");
            // começa e termina perto do zero (ataque e queda): sem estalo
            assert!(a[0].abs() < 300 && a[a.len() - 1].abs() < 300, "{s:?}");
            assert!(a.iter().any(|x| x.abs() > 2000), "{s:?} audível");
        }
    }
}
