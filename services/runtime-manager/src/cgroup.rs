//! Estado dos apps Android NATIVOS (ATL, rhos apk) pelo cgroup v2 (`cgroup.events`: populated/frozen).
//! Cada app roda numa unidade do systemd do usuário (rhos-apk-<id>) na slice rhos-android.slice, que no
//! cgroup fica em user.slice/user-<uid>.slice/user@<uid>.service/rhos.slice/rhos-android.slice (o traço do
//! nome é hierarquia). O usuário é dono dessa árvore (delegada pelo systemd), então congelar é só escrever
//! "1" em cgroup.freeze: sem LXC, sem D-Bus (o Waydroid saiu da imagem).

use std::fs;
use std::path::{Path, PathBuf};

pub struct Cgroups {
    root: PathBuf,
    uid: u32,
}

fn evento(dir: &Path, chave: &str) -> bool {
    fs::read_to_string(dir.join("cgroup.events"))
        .map(|ev| ev.lines().any(|l| l.trim() == format!("{chave} 1")))
        .unwrap_or(false)
}

/// uid deste processo (linha Uid: do /proc/self/status).
fn uid_atual() -> u32 {
    fs::read_to_string("/proc/self/status")
        .ok()
        .and_then(|t| {
            t.lines()
                .find_map(|l| l.strip_prefix("Uid:"))
                .and_then(|r| r.split_whitespace().next()?.parse().ok())
        })
        .unwrap_or(1000)
}

impl Cgroups {
    pub fn new(root: impl Into<PathBuf>) -> Self {
        Self::com_uid(root, uid_atual())
    }

    pub fn com_uid(root: impl Into<PathBuf>, uid: u32) -> Self {
        Self {
            root: root.into(),
            uid,
        }
    }

    /// Cgroup da slice dos apps Android nativos.
    pub fn apps_android(&self) -> PathBuf {
        self.root.join(format!(
            "user.slice/user-{0}.slice/user@{0}.service/rhos.slice/rhos-android.slice",
            self.uid
        ))
    }

    /// Algum app Android nativo aberto?
    pub fn android_populado(&self) -> bool {
        evento(&self.apps_android(), "populated")
    }

    /// Os apps estão congelados (estado efetivo do kernel, não só o pedido)?
    pub fn android_congelado(&self) -> bool {
        evento(&self.apps_android(), "frozen")
    }

    /// Congela (true) ou descongela (false) os apps nativos.
    pub fn android_congelar(&self, sim: bool) -> std::io::Result<()> {
        fs::write(
            self.apps_android().join("cgroup.freeze"),
            if sim { "1" } else { "0" },
        )
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn slice_dos_apps_nativos_do_usuario() {
        let d = std::env::temp_dir().join(format!("rhos-cg-{}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        let c = Cgroups::com_uid(&d, 1000);
        assert!(!c.android_populado());
        let p =
            d.join("user.slice/user-1000.slice/user@1000.service/rhos.slice/rhos-android.slice");
        assert_eq!(c.apps_android(), p);
        fs::create_dir_all(&p).unwrap();
        fs::write(p.join("cgroup.events"), "populated 1\nfrozen 0\n").unwrap();
        assert!(c.android_populado() && !c.android_congelado());
        c.android_congelar(true).unwrap();
        assert_eq!(fs::read_to_string(p.join("cgroup.freeze")).unwrap(), "1");
        fs::remove_dir_all(&d).unwrap();
    }
}
