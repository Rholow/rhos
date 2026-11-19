//! Execução de comandos externos (systemctl, waydroid, systemd-run, rhos-power).
//! Tudo passa por `Runner`, para os testes trocarem por um executor falso.

#[cfg(test)]
use std::cell::RefCell;
use std::io;
use std::process::Command;

pub trait Runner {
    /// Roda e espera. Retorna Ok(true) se saiu com código 0.
    fn run(&self, prog: &str, args: &[&str], env: &[(String, String)]) -> io::Result<bool>;
}

/// Executor real.
pub struct SystemRunner;

impl Runner for SystemRunner {
    fn run(&self, prog: &str, args: &[&str], env: &[(String, String)]) -> io::Result<bool> {
        let mut c = Command::new(prog);
        c.args(args);
        for (k, v) in env {
            c.env(k, v);
        }
        Ok(c.status()?.success())
    }
}

/// Executor falso: grava as chamadas e devolve sucesso (ou falha para programas listados).
#[cfg(test)]
#[derive(Default)]
pub struct FakeRunner {
    pub calls: RefCell<Vec<String>>,
    pub fail: Vec<String>,
}

#[cfg(test)]
impl Runner for FakeRunner {
    fn run(&self, prog: &str, args: &[&str], env: &[(String, String)]) -> io::Result<bool> {
        let mut line = String::new();
        for (k, v) in env {
            line.push_str(&format!("{k}={v} "));
        }
        line.push_str(prog);
        for a in args {
            line.push(' ');
            line.push_str(a);
        }
        let ok = !self.fail.iter().any(|f| line.contains(f.as_str()));
        self.calls.borrow_mut().push(line);
        Ok(ok)
    }
}

#[cfg(test)]
impl FakeRunner {
    pub fn has(&self, needle: &str) -> bool {
        self.calls.borrow().iter().any(|c| c.contains(needle))
    }
    pub fn index_of(&self, needle: &str) -> Option<usize> {
        self.calls.borrow().iter().position(|c| c.contains(needle))
    }
}
