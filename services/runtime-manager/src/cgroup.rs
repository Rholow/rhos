//! Freezer do cgroup v2 (`cgroup.freeze`). O kernel L4S 4.9 tem o backport
//! "cgroup: backport the v2 freezer"; o linux-nx 7.4 tem o original.
//!
//! As slices do RhOS (system/memory/oomd/) ficam em /sys/fs/cgroup/rhos.slice/<slice>/:
//! no systemd, o traço do nome é hierarquia ("rhos-android.slice" é filha de "rhos.slice").

use std::fs;
use std::io;
use std::path::PathBuf;

pub struct Cgroups {
    root: PathBuf,
}

impl Cgroups {
    pub fn new(root: impl Into<PathBuf>) -> Self {
        Self { root: root.into() }
    }

    /// Caminho do cgroup de uma slice do systemd (ex.: "rhos-android.slice").
    pub fn slice_path(&self, slice: &str) -> PathBuf {
        let name = slice.trim_end_matches(".slice");
        let mut p = self.root.clone();
        let mut acc = String::new();
        for part in name.split('-') {
            if !acc.is_empty() {
                acc.push('-');
            }
            acc.push_str(part);
            p.push(format!("{acc}.slice"));
        }
        p
    }

    pub fn exists(&self, slice: &str) -> bool {
        self.slice_path(slice).join("cgroup.freeze").exists()
    }

    pub fn set_frozen(&self, slice: &str, frozen: bool) -> io::Result<()> {
        let f = self.slice_path(slice).join("cgroup.freeze");
        fs::write(f, if frozen { "1\n" } else { "0\n" })
    }

    /// Lê "frozen 0|1" de cgroup.events (estado efetivo, não só o pedido).
    pub fn is_frozen(&self, slice: &str) -> io::Result<bool> {
        let ev = fs::read_to_string(self.slice_path(slice).join("cgroup.events"))?;
        Ok(ev.lines().any(|l| l.trim() == "frozen 1"))
    }

    /// Há processos na slice? (cgroup.events: "populated 1")
    pub fn is_populated(&self, slice: &str) -> bool {
        fs::read_to_string(self.slice_path(slice).join("cgroup.events"))
            .map(|ev| ev.lines().any(|l| l.trim() == "populated 1"))
            .unwrap_or(false)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn caminho_da_slice_segue_a_hierarquia_do_systemd() {
        let c = Cgroups::new("/sys/fs/cgroup");
        assert_eq!(
            c.slice_path("rhos-android.slice"),
            PathBuf::from("/sys/fs/cgroup/rhos.slice/rhos-android.slice")
        );
        assert_eq!(c.slice_path("rhos.slice"), PathBuf::from("/sys/fs/cgroup/rhos.slice"));
    }
}
