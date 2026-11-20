//! Progresso de cada etapa do preparo da 1ª vez, para a tela "Atualizando o sistema" mostrar a
//! porcentagem real (pedido do dono, 20/11/2026: "mostrar o progresso de cada coisinha").
//!
//! O `rhos preparar` passa RHOS_ETAPA=<nome> para cada etapa; quem trabalha (steam-cliente, proton,
//! waydroid-imagem) grava a porcentagem em /run/rhos/progresso/<nome> (uma linha, 0..100). A pasta é
//! 0775 root:rhos (tmpfiles), porque Steam e Proton instalam como o usuário rhos.
//! Sem RHOS_ETAPA (rodando à mão) nada é gravado. Testes: RHOS_PROGRESSO troca a pasta.

use std::cell::Cell;
use std::fs;
use std::path::PathBuf;

pub fn pasta() -> PathBuf {
    PathBuf::from(std::env::var("RHOS_PROGRESSO").unwrap_or_else(|_| "/run/rhos/progresso".into()))
}

pub struct Progresso {
    arq: Option<PathBuf>,
    ultimo: Cell<i32>,
}

impl Progresso {
    /// Progresso da etapa em andamento (RHOS_ETAPA), se houver.
    pub fn da_etapa() -> Self {
        let arq = std::env::var("RHOS_ETAPA")
            .ok()
            .filter(|e| !e.is_empty() && e.chars().all(|c| c.is_ascii_alphanumeric() || c == '-'))
            .map(|e| pasta().join(e));
        Self {
            arq,
            ultimo: Cell::new(-1),
        }
    }

    /// Grava a porcentagem (só quando muda; gravação atômica, erros ignorados: é só a tela).
    pub fn pct(&self, p: u32) {
        let p = p.min(100) as i32;
        let Some(a) = &self.arq else { return };
        if p == self.ultimo.get() {
            return;
        }
        self.ultimo.set(p);
        let tmp = a.with_extension("tmp");
        if fs::write(&tmp, format!("{p}\n")).is_ok() {
            let _ = fs::rename(&tmp, a);
        }
    }

    /// Porcentagem de `feito` em `total` dentro da faixa [de, ate] (ex.: conferir = 0..50, extrair = 50..100).
    pub fn faixa(&self, de: u32, ate: u32, feito: u64, total: u64) {
        let f = if total == 0 {
            1.0
        } else {
            feito as f64 / total as f64
        };
        self.pct(de + ((ate - de) as f64 * f.min(1.0)) as u32);
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn grava_so_com_etapa_e_quando_muda() {
        let d = std::env::temp_dir().join(format!("rhos-prog-{}", std::process::id()));
        fs::create_dir_all(&d).unwrap();
        let p = Progresso {
            arq: Some(d.join("steam-cliente")),
            ultimo: Cell::new(-1),
        };
        p.faixa(50, 100, 1, 2);
        assert_eq!(fs::read_to_string(d.join("steam-cliente")).unwrap(), "75\n");
        p.pct(250);
        assert_eq!(
            fs::read_to_string(d.join("steam-cliente")).unwrap(),
            "100\n"
        );
        let sem = Progresso {
            arq: None,
            ultimo: Cell::new(-1),
        };
        sem.pct(10); // nada a gravar, sem erro
        fs::remove_dir_all(&d).unwrap();
    }
}
