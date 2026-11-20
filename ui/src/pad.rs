//! Controle lido direto do evdev (Joy-Con nos trilhos pelo joycon-serdev, controles BT, pads USB).
//! Lido direto do kernel, sem passar pelo compositor: funciona mesmo com outro app em primeiro plano.
//! Mapeamento conferido no drivers/input/joystick/joycon-serdev.c do linux-nx 7.4:
//!   A = BTN_EAST, B = BTN_SOUTH, X = BTN_NORTH, Y = BTN_WEST, L = BTN_TL, R = BTN_TR, + = BTN_START, HOME = BTN_MODE,
//!   direcional = BTN_DPAD_*, analógicos = ABS_X/ABS_Y (esquerdo) e ABS_RX/ABS_RY (direito).

use crate::estado::Entrada;
use evdev::{AbsoluteAxisType, Device, InputEventKind, Key};
use std::collections::HashSet;
use std::path::PathBuf;
use std::time::Duration;

pub fn traduzir_tecla(k: Key) -> Option<Entrada> {
    Some(match k {
        Key::BTN_EAST => Entrada::A,
        Key::BTN_SOUTH => Entrada::B,
        Key::BTN_WEST => Entrada::Y,
        Key::BTN_TL => Entrada::L,
        Key::BTN_TR => Entrada::R,
        Key::BTN_MODE => Entrada::Home,
        Key::BTN_NORTH => Entrada::X,
        Key::BTN_START => Entrada::Mais,
        Key::BTN_DPAD_UP => Entrada::Cima,
        Key::BTN_DPAD_DOWN => Entrada::Baixo,
        Key::BTN_DPAD_LEFT => Entrada::Esquerda,
        Key::BTN_DPAD_RIGHT => Entrada::Direita,
        // botões de volume do console (gpio-keys), como na 2.x
        Key::KEY_VOLUMEUP => Entrada::VolumeMais,
        Key::KEY_VOLUMEDOWN => Entrada::VolumeMenos,
        _ => return None,
    })
}

/// Analógico vira direção só ao cruzar o limiar (uma entrada por empurrão, não por evento).
#[derive(Default)]
pub struct Eixo {
    pub min: i32,
    pub max: i32,
    lado: i8,
}

impl Eixo {
    pub fn novo(min: i32, max: i32) -> Self {
        Self { min, max, lado: 0 }
    }
    /// Devolve -1/+1 quando o eixo passa de 45% do curso para um lado (uma vez por empurrão).
    pub fn valor(&mut self, v: i32) -> Option<i8> {
        let centro = (self.min + self.max) / 2;
        let meio = ((self.max - self.min) / 2).max(1);
        let lado = if (v - centro) * 100 / meio > 45 {
            1
        } else if (v - centro) * 100 / meio < -45 {
            -1
        } else {
            0
        };
        let mudou = lado != self.lado;
        self.lado = lado;
        if mudou && lado != 0 {
            Some(lado)
        } else {
            None
        }
    }
}

fn e_controle(d: &Device) -> bool {
    d.supported_keys().is_some_and(|k| {
        k.contains(Key::BTN_SOUTH)
            || k.contains(Key::BTN_DPAD_UP)
            || k.contains(Key::BTN_MODE)
            || k.contains(Key::KEY_VOLUMEUP)
    })
}

fn ler<F: Fn(Entrada) -> bool>(mut d: Device, envio: F) {
    let abs = d.get_abs_state().ok();
    let eixo = |t: AbsoluteAxisType| {
        abs.map(|a| Eixo::novo(a[t.0 as usize].minimum, a[t.0 as usize].maximum))
            .unwrap_or_default()
    };
    let (mut ex, mut ey, mut erx, mut ery) = (
        eixo(AbsoluteAxisType::ABS_X),
        eixo(AbsoluteAxisType::ABS_Y),
        eixo(AbsoluteAxisType::ABS_RX),
        eixo(AbsoluteAxisType::ABS_RY),
    );
    let mut home_desde: Option<std::time::Instant> = None;
    loop {
        let Ok(eventos) = d.fetch_events() else {
            return;
        }; // desconectado: a varredura reabre se voltar
        for ev in eventos {
            let saida = match ev.kind() {
                // HOME: o toque vale na hora (Home); segurado 1,5 s, ao soltar vira HomeLongo
                InputEventKind::Key(Key::BTN_MODE) if ev.value() == 1 => {
                    home_desde = Some(std::time::Instant::now());
                    Some(Entrada::Home)
                }
                InputEventKind::Key(Key::BTN_MODE) if ev.value() == 0 => home_desde
                    .take()
                    .filter(|t| t.elapsed() >= Duration::from_millis(1500))
                    .map(|_| Entrada::HomeLongo),
                InputEventKind::Key(k) if ev.value() == 1 => traduzir_tecla(k),
                InputEventKind::AbsAxis(t) => {
                    let (e, neg, pos) = match t {
                        AbsoluteAxisType::ABS_X => (&mut ex, Entrada::Esquerda, Entrada::Direita),
                        AbsoluteAxisType::ABS_Y => (&mut ey, Entrada::Cima, Entrada::Baixo),
                        AbsoluteAxisType::ABS_RX => (&mut erx, Entrada::Esquerda, Entrada::Direita),
                        AbsoluteAxisType::ABS_RY => (&mut ery, Entrada::Cima, Entrada::Baixo),
                        _ => continue,
                    };
                    if e.max <= e.min {
                        continue;
                    }
                    e.valor(ev.value()).map(|l| if l < 0 { neg } else { pos })
                }
                _ => None,
            };
            if let Some(s) = saida {
                if !envio(s) {
                    return;
                }
            }
        }
    }
}

/// Procura controles a cada 2 s (Joy-Con encaixado depois, controle BT novo) e lê cada um numa thread.
pub fn iniciar<F: Fn(Entrada) -> bool + Send + Clone + 'static>(envio: F) {
    std::thread::spawn(move || {
        let mut abertos: HashSet<PathBuf> = HashSet::new();
        loop {
            for (caminho, d) in evdev::enumerate() {
                if abertos.contains(&caminho) || !e_controle(&d) {
                    continue;
                }
                eprintln!(
                    "rhos-ui: controle {} ({})",
                    d.name().unwrap_or("?"),
                    caminho.display()
                );
                abertos.insert(caminho.clone());
                let tx = envio.clone();
                std::thread::spawn(move || ler(d, tx));
            }
            // tira da lista o que sumiu, para reabrir quando voltar
            abertos.retain(|p| p.exists());
            std::thread::sleep(Duration::from_secs(2));
        }
    });
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn botoes_na_posicao_do_switch() {
        assert_eq!(
            traduzir_tecla(Key::BTN_EAST),
            Some(Entrada::A),
            "A fica à direita (BTN_EAST)"
        );
        assert_eq!(traduzir_tecla(Key::BTN_SOUTH), Some(Entrada::B));
        assert_eq!(traduzir_tecla(Key::BTN_WEST), Some(Entrada::Y));
        assert_eq!(traduzir_tecla(Key::BTN_MODE), Some(Entrada::Home));
        assert_eq!(traduzir_tecla(Key::BTN_NORTH), Some(Entrada::X));
        assert_eq!(
            traduzir_tecla(Key::BTN_START),
            Some(Entrada::Mais),
            "+ = BTN_START no joycon-serdev"
        );
        assert_eq!(traduzir_tecla(Key::BTN_SELECT), None);
    }

    #[test]
    fn analogico_da_uma_entrada_por_empurrao() {
        let mut e = Eixo::novo(-32767, 32767);
        assert_eq!(e.valor(0), None);
        assert_eq!(e.valor(30000), Some(1));
        assert_eq!(e.valor(31000), None, "segurando não repete");
        assert_eq!(e.valor(100), None);
        assert_eq!(e.valor(-30000), Some(-1));
    }

    #[test]
    fn eixo_com_faixa_positiva() {
        let mut e = Eixo::novo(0, 4095);
        assert_eq!(e.valor(2048), None);
        assert_eq!(e.valor(4000), Some(1));
    }
}
