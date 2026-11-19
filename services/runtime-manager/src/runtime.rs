//! Orquestração: Android (Waydroid) e Steam sob demanda, freezer e modo jogo.

use crate::cgroup::Cgroups;
use crate::exec::Runner;
use crate::profile::{Plano, Rota};
use std::fs;
use std::io;
use std::path::PathBuf;

pub const SLICE_ANDROID: &str = "rhos-android.slice";
pub const SLICE_JOGO: &str = "rhos-jogo.slice";

pub struct Config {
    /// Arquivo onde o rhos-power guarda o perfil atual.
    pub power_state: PathBuf,
    pub rhos_power: String,
    pub steam_bin: String,
    /// Flags do cliente (RHOS_STEAM_FLAGS do rhos-steam.env).
    pub steam_flags: Vec<String>,
}

impl Default for Config {
    fn default() -> Self {
        Self {
            power_state: "/var/lib/rhos/power-profile".into(),
            rhos_power: "/usr/libexec/rhos/rhos-power".into(),
            steam_bin: "/usr/lib/rhos/steam/steam".into(),
            steam_flags: vec!["-gamepadui".into(), "-720p".into()],
        }
    }
}

pub struct Runtime<'a, R: Runner> {
    pub run: &'a R,
    pub cg: Cgroups,
    pub cfg: Config,
}

fn erro(msg: impl Into<String>) -> io::Error {
    io::Error::other(msg.into())
}

impl<'a, R: Runner> Runtime<'a, R> {
    fn ok(&self, prog: &str, args: &[&str]) -> io::Result<()> {
        if self.run.run(prog, args, &[])? { Ok(()) } else { Err(erro(format!("falhou: {prog} {}", args.join(" ")))) }
    }

    // ---------------- Android ----------------

    /// Sobe o contêiner e a sessão do Waydroid dentro da slice do Android.
    /// Se estava congelado, só descongela (instantâneo).
    pub fn android_iniciar(&self) -> io::Result<()> {
        if self.cg.exists(SLICE_ANDROID) && self.cg.is_populated(SLICE_ANDROID) {
            return self.android_descongelar();
        }
        self.ok("systemctl", &["start", "waydroid-container.service"])?;
        // transitório e não bloqueante, já na slice certa (CPU/E/S baixos, freezer, OOM primeiro)
        self.ok(
            "systemd-run",
            &["--user", "--unit=rhos-android-sessao", "--slice=rhos-android.slice", "--collect", "waydroid", "session", "start"],
        )
    }

    /// Abre um app direto em tela cheia (sem o launcher do Android aparecer).
    pub fn android_abrir(&self, pacote: &str) -> io::Result<()> {
        if !pacote.chars().all(|c| c.is_ascii_alphanumeric() || c == '.' || c == '_') {
            return Err(erro(format!("nome de pacote inválido: {pacote}")));
        }
        self.android_iniciar()?;
        self.ok("waydroid", &["prop", "set", "persist.waydroid.multi_windows", "false"])?;
        self.ok("waydroid", &["app", "launch", pacote])
    }

    pub fn android_congelar(&self) -> io::Result<()> {
        if !self.cg.exists(SLICE_ANDROID) {
            return Ok(()); // não está rodando: nada a congelar
        }
        self.cg.set_frozen(SLICE_ANDROID, true)
    }

    pub fn android_descongelar(&self) -> io::Result<()> {
        if !self.cg.exists(SLICE_ANDROID) {
            return Ok(());
        }
        self.cg.set_frozen(SLICE_ANDROID, false)
    }

    /// Encerra de vez (libera toda a RAM do Android).
    pub fn android_parar(&self) -> io::Result<()> {
        let _ = self.android_descongelar(); // um cgroup congelado não termina
        self.ok("waydroid", &["session", "stop"])?;
        self.ok("systemctl", &["stop", "waydroid-container.service"])
    }

    // ---------------- Steam ----------------

    /// Cliente Steam só quando necessário, em modo console, na slice de jogo.
    pub fn steam_iniciar(&self, env: &[(String, String)]) -> io::Result<()> {
        let mut args: Vec<String> = vec![
            "--user".into(),
            "--unit=rhos-steam".into(),
            format!("--slice={SLICE_JOGO}"),
            "--collect".into(),
        ];
        for (k, v) in env {
            if k == "RHOS_STEAM_FLAGS" {
                continue;
            }
            args.push(format!("--setenv={k}={v}"));
        }
        args.push(self.cfg.steam_bin.clone());
        args.extend(self.cfg.steam_flags.iter().cloned());
        let a: Vec<&str> = args.iter().map(String::as_str).collect();
        self.ok("systemd-run", &a)
    }

    pub fn steam_parar(&self) -> io::Result<()> {
        self.ok("systemctl", &["--user", "stop", "rhos-steam.service"])
    }

    /// Estado para a aba Sistema: "parado", "rodando" ou "congelado".
    pub fn android_estado(&self) -> &'static str {
        if !self.cg.exists(SLICE_ANDROID) || !self.cg.is_populated(SLICE_ANDROID) {
            "parado"
        } else if self.cg.is_frozen(SLICE_ANDROID).unwrap_or(false) {
            "congelado"
        } else {
            "rodando"
        }
    }

    // ---------------- Modo jogo ----------------

    fn perfil_energia_atual(&self) -> String {
        fs::read_to_string(&self.cfg.power_state)
            .map(|s| s.trim().to_string())
            .ok()
            .filter(|s| ["economia", "nintendo", "equilibrado", "desempenho"].contains(&s.as_str()))
            .unwrap_or_else(|| "nintendo".into())
    }

    /// Roda o jogo em modo jogo e restaura tudo ao sair (mesmo se o jogo falhar):
    /// congela o Android, aplica o perfil de energia do plano (OC só se validado: ADR 0003),
    /// executa na slice de jogo com o ambiente resolvido, depois volta ao perfil anterior.
    pub fn jogar(&self, plano: &Plano, comando: &[String]) -> io::Result<bool> {
        if comando.is_empty() {
            return Err(erro("comando do jogo vazio"));
        }
        let anterior = self.perfil_energia_atual();
        let android_estava_rodando = self.cg.exists(SLICE_ANDROID) && self.cg.is_populated(SLICE_ANDROID);
        if android_estava_rodando {
            self.android_congelar()?;
        }
        let _ = self.ok(&self.cfg.rhos_power, &["set", &plano.perfil_energia]);

        let mut args: Vec<String> = vec!["--user".into(), "--scope".into(), format!("--slice={SLICE_JOGO}"), "--collect".into()];
        let (prog, resto): (String, Vec<String>) = match plano.rota {
            Rota::Box64 => ("box64".into(), comando.to_vec()),
            Rota::Nativo | Rota::Proton => (comando[0].clone(), comando[1..].to_vec()),
        };
        args.push(prog);
        args.extend(resto);
        let a: Vec<&str> = args.iter().map(String::as_str).collect();
        let resultado = self.run.run("systemd-run", &a, &plano.env);

        // restauração sempre acontece
        let _ = self.ok(&self.cfg.rhos_power, &["set", &anterior]);
        if android_estava_rodando {
            let _ = self.android_descongelar();
        }
        resultado
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::exec::FakeRunner;
    use crate::profile::{resolver, Capacidades, Perfil, Plataforma};
    use std::path::Path;

    fn tmp(nome: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("rhos-rt-{}-{nome}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        fs::create_dir_all(&d).unwrap();
        d
    }

    fn slice(root: &Path, populada: bool) {
        let d = root.join("rhos.slice/rhos-android.slice");
        fs::create_dir_all(&d).unwrap();
        fs::write(d.join("cgroup.freeze"), "0\n").unwrap();
        fs::write(d.join("cgroup.events"), format!("populated {}\nfrozen 0\n", populada as u8)).unwrap();
    }

    fn rt<'a>(r: &'a FakeRunner, root: &Path) -> Runtime<'a, FakeRunner> {
        let cfg = Config { power_state: root.join("power-profile"), ..Default::default() };
        Runtime { run: r, cg: Cgroups::new(root), cfg }
    }

    #[test]
    fn android_sob_demanda_na_slice_certa() {
        let d = tmp("a1");
        let r = FakeRunner::default();
        rt(&r, &d).android_abrir("org.fdroid.fdroid").unwrap();
        assert!(r.has("systemctl start waydroid-container.service"));
        assert!(r.has("--slice=rhos-android.slice"));
        assert!(r.index_of("waydroid app launch org.fdroid.fdroid") > r.index_of("waydroid session start"));
    }

    #[test]
    fn android_ja_rodando_so_descongela() {
        let d = tmp("a2");
        slice(&d, true);
        fs::write(d.join("rhos.slice/rhos-android.slice/cgroup.freeze"), "1\n").unwrap();
        let r = FakeRunner::default();
        rt(&r, &d).android_iniciar().unwrap();
        assert!(!r.has("waydroid session start"));
        assert_eq!(fs::read_to_string(d.join("rhos.slice/rhos-android.slice/cgroup.freeze")).unwrap(), "0\n");
    }

    #[test]
    fn pacote_invalido_e_recusado() {
        let d = tmp("a3");
        let r = FakeRunner::default();
        assert!(rt(&r, &d).android_abrir("x; reboot").is_err());
        assert!(r.calls.borrow().is_empty());
    }

    #[test]
    fn modo_jogo_congela_android_aplica_energia_e_restaura() {
        let d = tmp("j1");
        slice(&d, true);
        fs::write(d.join("power-profile"), "nintendo\n").unwrap();
        let r = FakeRunner::default();
        let plano = resolver(&Perfil::default(), Plataforma::Windows, &Capacidades::default(), &[]);
        let ok = rt(&r, &d).jogar(&plano, &["proton".into(), "run".into(), "jogo.exe".into()]).unwrap();
        assert!(ok);
        let i_set = r.index_of("rhos-power set desempenho").unwrap();
        let i_jogo = r.index_of("--slice=rhos-jogo.slice --collect proton run jogo.exe").unwrap();
        let i_rest = r.index_of("rhos-power set nintendo").unwrap();
        assert!(i_set < i_jogo && i_jogo < i_rest, "energia -> jogo -> restauração");
        assert!(r.has("RHOS_VKD3D_VERSAO=2.3.1"), "ambiente resolvido vai para o jogo");
        // terminou descongelado
        assert_eq!(fs::read_to_string(d.join("rhos.slice/rhos-android.slice/cgroup.freeze")).unwrap(), "0\n");
    }

    #[test]
    fn restaura_mesmo_se_o_jogo_falhar() {
        let d = tmp("j2");
        fs::write(d.join("power-profile"), "economia\n").unwrap();
        let r = FakeRunner { fail: vec!["jogo-quebrado".into()], ..Default::default() };
        let plano = resolver(&Perfil::default(), Plataforma::LinuxArm64, &Capacidades::default(), &[]);
        let ok = rt(&r, &d).jogar(&plano, &["./jogo-quebrado".into()]).unwrap();
        assert!(!ok);
        assert!(r.has("rhos-power set economia"));
    }

    #[test]
    fn rota_box64_prefixa_o_comando() {
        let d = tmp("j3");
        let r = FakeRunner::default();
        let plano = resolver(&Perfil::default(), Plataforma::LinuxX86, &Capacidades::default(), &[]);
        rt(&r, &d).jogar(&plano, &["./jogo.x86_64".into()]).unwrap();
        assert!(r.has("--slice=rhos-jogo.slice --collect box64 ./jogo.x86_64"));
    }

    #[test]
    fn steam_em_modo_console_na_slice_de_jogo() {
        let d = tmp("s1");
        let r = FakeRunner::default();
        let env = vec![("PROTON_USE_WOW64".to_string(), "1".to_string()), ("RHOS_STEAM_FLAGS".to_string(), "x".to_string())];
        rt(&r, &d).steam_iniciar(&env).unwrap();
        assert!(r.has("--slice=rhos-jogo.slice --collect --setenv=PROTON_USE_WOW64=1 /usr/lib/rhos/steam/steam -gamepadui -720p"));
        assert!(!r.has("RHOS_STEAM_FLAGS"));
    }
}
