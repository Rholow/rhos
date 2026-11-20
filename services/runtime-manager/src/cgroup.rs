//! Estado do contêiner Android pelo cgroup v2 (`cgroup.events`: populated/frozen). O kernel
//! L4S 4.9 tem o backport "cgroup: backport the v2 freezer"; o linux-nx 7.4 tem o original.
//!
//! As slices do RhOS (system/memory/oomd/) ficam em /sys/fs/cgroup/rhos.slice/<slice>/:
//! no systemd, o traço do nome é hierarquia ("rhos-android.slice" é filha de "rhos.slice").
//!
//! O Android NÃO fica na slice: o LXC do Waydroid cria o cgroup do contêiner como
//! "lxc.payload.waydroid" (por padrão relativo à raiz, fora do waydroid-container.service).
//! Por isso o estado do Android é lido em `CONTAINER_ANDROID` e o congelamento é pedido ao
//! próprio Waydroid (lxc-freeze, pelo D-Bus), não escrito na slice.

use std::fs;
use std::path::{Path, PathBuf};

pub struct Cgroups {
    root: PathBuf,
}

/// Onde o cgroup do contêiner Android pode estar, em ordem (o 1º que existir vale): o padrão do
/// LXC (raiz) e, com lxc.cgroup.relative=1, dentro da unidade (na slice do RhOS ou na do sistema).
pub const CONTAINER_ANDROID: [&str; 3] = [
    "lxc.payload.waydroid",
    "rhos.slice/rhos-android.slice/waydroid-container.service/lxc.payload.waydroid",
    "system.slice/waydroid-container.service/lxc.payload.waydroid",
];

fn evento(dir: &Path, chave: &str) -> bool {
    fs::read_to_string(dir.join("cgroup.events"))
        .map(|ev| ev.lines().any(|l| l.trim() == format!("{chave} 1")))
        .unwrap_or(false)
}

impl Cgroups {
    /// Caminho do cgroup do contêiner Android, se ele existir agora.
    pub fn container_android(&self) -> Option<PathBuf> {
        CONTAINER_ANDROID
            .iter()
            .map(|c| self.root.join(c))
            .find(|p| p.join("cgroup.events").exists())
    }

    /// Há processos no contêiner Android?
    pub fn android_populado(&self) -> bool {
        self.container_android()
            .is_some_and(|p| evento(&p, "populated"))
    }

    /// O contêiner Android está congelado (estado efetivo do kernel, não só o pedido)?
    pub fn android_congelado(&self) -> bool {
        self.container_android()
            .is_some_and(|p| evento(&p, "frozen"))
    }

    pub fn new(root: impl Into<PathBuf>) -> Self {
        Self { root: root.into() }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn acha_o_conteiner_android_onde_o_lxc_o_criou() {
        let d = std::env::temp_dir().join(format!("rhos-cg-{}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        let c = Cgroups::new(&d);
        assert!(c.container_android().is_none());
        assert!(!c.android_populado());
        let p = d.join("lxc.payload.waydroid");
        fs::create_dir_all(&p).unwrap();
        fs::write(p.join("cgroup.events"), "populated 1\nfrozen 1\n").unwrap();
        assert_eq!(c.container_android(), Some(p));
        assert!(c.android_populado() && c.android_congelado());
        fs::remove_dir_all(&d).unwrap();
    }
}
