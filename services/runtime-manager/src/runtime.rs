//! Orquestração: Steam sob demanda (Big Picture ou motor escondido), apps Android nativos congelados
//! durante o jogo (freezer do cgroup), modo jogo e vídeo.

use crate::cgroup::Cgroups;
use crate::exec::Runner;
use crate::profile::{Plano, Rota};
use std::fs;
use std::io;
use std::path::PathBuf;

pub const SLICE_JOGO: &str = "rhos-jogo.slice";

pub struct Config {
    /// Arquivo onde o rhos-power guarda o perfil atual.
    pub power_state: PathBuf,
    pub rhos_power: String,
    pub steam_bin: String,
    /// Flags do cliente (RHOS_STEAM_FLAGS do rhos-steam.env).
    pub steam_flags: Vec<String>,
    /// Aplicador de camadas (VKD3D 2.3.1 / DXVK-Sarek) no Proton.
    pub proton_camadas: String,
    /// Pasta das ferramentas de compatibilidade do Steam (compatibilitytools.d).
    pub compat_dir: PathBuf,
    /// Raiz do /sys (testes trocam): usada para saber se está no dock.
    pub sysfs: PathBuf,
    /// Pasta de configuração do mpv do RhOS (system/video/mpv.conf).
    pub mpv_config: String,
    /// Perfil de energia durante vídeo (nunca passa do teto validado: quem garante é o rhos-power).
    pub perfil_video: String,
}

/// Pasta de cada Proton conhecido pelo RhOS dentro de compatibilitytools.d.
pub fn pasta_proton(nome: &str) -> Option<&'static str> {
    match nome {
        "arm64-a57" => Some("Proton11-ARM64-A57-v80"),
        "ge" => Some("GE-Proton11-12-x86_64"), // pasta de dentro do pacote oficial
        _ => None,                             // "experimental" é gerenciado pelo próprio Steam
    }
}

impl Default for Config {
    fn default() -> Self {
        Self {
            power_state: "/var/lib/rhos/power-profile".into(),
            rhos_power: "/usr/libexec/rhos/rhos-power".into(),
            // lançador do RhOS: prepara links e bibliotecas do cliente fixado (rhos-steam-cliente,
            // build 1776387948) e o reabre quando a Steam pede; sai com 3 se o cliente ainda não chegou
            steam_bin: "/usr/libexec/rhos/rhos-steam-abrir".into(),
            steam_flags: vec!["-gamepadui".into(), "-720p".into()],
            proton_camadas: "/usr/libexec/rhos/rhos-proton-camadas".into(),
            sysfs: "/sys".into(),
            mpv_config: "/usr/share/rhos/mpv".into(),
            perfil_video: "equilibrado".into(),
            compat_dir: std::env::var_os("HOME")
                .map(PathBuf::from)
                .unwrap_or_else(|| "/root".into())
                .join(".local/share/Steam/compatibilitytools.d"),
        }
    }
}

/// Flags da Steam como motor escondido: sem o Big Picture (-gamepadui) e com -silent.
pub fn flags_motor(flags: &[String]) -> Vec<String> {
    let mut v: Vec<String> = flags
        .iter()
        .filter(|f| *f != "-gamepadui")
        .cloned()
        .collect();
    if !v.iter().any(|f| f == "-silent") {
        v.insert(0, "-silent".into());
    }
    v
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
        if self.run.run(prog, args, &[])? {
            Ok(())
        } else {
            Err(erro(format!("falhou: {prog} {}", args.join(" "))))
        }
    }

    // ---------------- Apps Android nativos ----------------

    /// Congela os apps nativos abertos (para o jogo ter a CPU e a RAM). Parado ou já congelado: nada.
    pub fn android_congelar(&self) -> io::Result<()> {
        if !self.cg.android_populado() || self.cg.android_congelado() {
            return Ok(());
        }
        self.cg.android_congelar(true)
    }

    /// Solta os apps (sempre escreve 0 se a slice existir: idempotente, e um pedido de congelar ainda em
    /// andamento também é desfeito).
    pub fn android_descongelar(&self) -> io::Result<()> {
        if !self.cg.apps_android().join("cgroup.freeze").exists() && !self.cg.android_populado() {
            return Ok(());
        }
        self.cg.android_congelar(false)
    }

    // ---------------- Steam ----------------

    /// Cliente Steam só quando necessário, em modo console, na slice de jogo.
    fn steam_aberta(&self) -> bool {
        self.run
            .run(
                "systemctl",
                &["--user", "is-active", "--quiet", "rhos-steam.service"],
                &[],
            )
            .unwrap_or(false)
    }

    /// "Abrir a Steam" (loja, amigos, configurações): o Big Picture. Com o motor já rodando escondido, só
    /// pede a ele para mostrar o Big Picture (uma 2ª unidade rhos-steam nem subiria).
    pub fn steam_iniciar(&self, env: &[(String, String)]) -> io::Result<()> {
        if self.steam_aberta() {
            let bin = self.cfg.steam_bin.clone();
            return self.ok(&bin, &["steam://open/bigpicture"]);
        }
        let flags = self.cfg.steam_flags.clone();
        self.steam_iniciar_com(env, &flags, &[])
    }

    /// Biblioteca nativa da interface (steam://rungameid/<id>, steam://install/<id>): com a Steam aberta, o
    /// próprio cliente repassa a URL para a instância que já roda (pipe do ~/.steam); fechada, ela sobe
    /// ESCONDIDA (motor: -silent, sem Big Picture) já com a URL. Pedido do dono (1º teste da v8): a versão
    /// integrada não deve mostrar a Steam.
    pub fn steam_url(&self, env: &[(String, String)], url: &str) -> io::Result<()> {
        if self.steam_aberta() {
            let bin = self.cfg.steam_bin.clone();
            return self.ok(&bin, &[url]);
        }
        let flags = flags_motor(&self.cfg.steam_flags);
        self.steam_iniciar_com(env, &flags, &[url.to_string()])
    }

    fn steam_iniciar_com(
        &self,
        env: &[(String, String)],
        flags: &[String],
        extra: &[String],
    ) -> io::Result<()> {
        if !std::path::Path::new(&self.cfg.steam_bin).exists() {
            return Err(io::Error::other(
                "cliente Steam ainda não instalado: rode 'rhos-steam-cliente instalar' (precisa de rede)",
            ));
        }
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
        args.extend(flags.iter().cloned());
        args.extend(extra.iter().cloned());
        let a: Vec<&str> = args.iter().map(String::as_str).collect();
        self.ok("systemd-run", &a)
    }

    /// HOME segurado na interface: fecha a Steam e os apps Android, para a interface voltar à frente.
    /// Cada um é tentado mesmo se o outro falhar (ou não estiver aberto).
    pub fn fechar_apps(&self) -> io::Result<()> {
        let _ = self
            .run
            .run("systemctl", &["--user", "stop", "rhos-steam.service"], &[]);
        // apps Android nativos (ATL): uma unidade por app, rhos-apk-<id>; congelados não terminam
        let _ = self.android_descongelar();
        let _ = self
            .run
            .run("systemctl", &["--user", "stop", "rhos-apk-*"], &[]);
        Ok(())
    }

    pub fn steam_parar(&self) -> io::Result<()> {
        self.ok("systemctl", &["--user", "stop", "rhos-steam.service"])
    }

    /// Aplica no Proton escolhido a combinação de DXVK/VKD3D resolvida no plano (idempotente,
    /// com backup dos originais feito pelo rhos-proton-camadas).
    fn aplicar_camadas(&self, plano: &Plano) -> io::Result<()> {
        let Some(nome) = plano.proton.as_deref().and_then(pasta_proton) else {
            return Ok(());
        };
        let var = |k: &str| {
            plano
                .env
                .iter()
                .find(|(ek, _)| ek == k)
                .map(|(_, v)| v.as_str())
        };
        let vkd3d = if var("RHOS_VKD3D_VERSAO") == Some("2.3.1") {
            "2.3.1"
        } else {
            "original"
        };
        let dxvk = if var("PROTON_DXVK_SAREK") == Some("1") {
            "sarek"
        } else {
            "original"
        };
        let dir = self.cfg.compat_dir.join(nome);
        let dir = dir.to_string_lossy().into_owned();
        let mut a = vec!["aplicar", dir.as_str(), "--vkd3d", vkd3d, "--dxvk", dxvk];
        if var("RHOS_CORRECAO_VERTICES") != Some("0") {
            a.push("--correcao-vertices");
        }
        self.ok(&self.cfg.proton_camadas, &a)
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
    /// No dock? Trilha B: conector DRM DP conectado; trilha A: classe switch "dp" = 1.
    pub fn no_dock(&self) -> bool {
        if let Ok(v) = std::fs::read_to_string(self.cfg.sysfs.join("class/switch/dp/state")) {
            return v.trim() == "1";
        }
        std::fs::read_dir(self.cfg.sysfs.join("class/drm"))
            .map(|it| {
                it.flatten().any(|e| {
                    let n = e.file_name().to_string_lossy().to_string();
                    n.contains("-DP-")
                        && std::fs::read_to_string(e.path().join("status"))
                            .map(|s| s.trim() == "connected")
                            .unwrap_or(false)
                })
            })
            .unwrap_or(false)
    }

    /// Vídeo (YouTube e afins) em modo jogo: Android congelado, perfil de vídeo, mpv em tela cheia.
    pub fn video(&self, endereco: &str) -> io::Result<bool> {
        let ok_url = endereco.starts_with("https://") || endereco.starts_with("http://");
        let ok_arquivo = endereco.starts_with('/') && std::path::Path::new(endereco).is_file();
        if !(ok_url || ok_arquivo) || endereco.chars().any(char::is_control) {
            return Err(erro(format!(
                "endereço de vídeo inválido (use https://... ou um arquivo): {endereco}"
            )));
        }
        let mut cmd = vec![
            "mpv".to_string(),
            format!("--config-dir={}", self.cfg.mpv_config),
        ];
        if self.no_dock() {
            cmd.push("--profile=rhos-dock".into());
        }
        cmd.push("--".into()); // o endereço nunca vira opção do mpv
        cmd.push(endereco.into());
        let plano = Plano {
            rota: Rota::Nativo,
            proton: None,
            perfil_energia: self.cfg.perfil_video.clone(),
            env: vec![],
            avisos: vec![],
        };
        self.jogar(&plano, &cmd)
    }

    pub fn jogar(&self, plano: &Plano, comando: &[String]) -> io::Result<bool> {
        if comando.is_empty() {
            return Err(erro("comando do jogo vazio"));
        }
        // camadas primeiro: se falharem, nada (Android, energia) foi alterado ainda
        if plano.rota == Rota::Proton {
            self.aplicar_camadas(plano)?;
        }
        let anterior = self.perfil_energia_atual();
        let android_estava_rodando = self.cg.android_populado() && !self.cg.android_congelado();
        if android_estava_rodando {
            self.android_congelar()?;
        }
        let _ = self.ok(&self.cfg.rhos_power, &["set", &plano.perfil_energia]);

        let mut args: Vec<String> = vec![
            "--user".into(),
            "--scope".into(),
            format!("--slice={SLICE_JOGO}"),
            "--collect".into(),
        ];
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

    /// Apps Android nativos abertos (slice do usuário 1000).
    fn slice(root: &Path, populada: bool) {
        conteiner(root, populada, false)
    }
    fn conteiner(root: &Path, populado: bool, congelado: bool) {
        let d =
            root.join("user.slice/user-1000.slice/user@1000.service/rhos.slice/rhos-android.slice");
        fs::create_dir_all(&d).unwrap();
        fs::write(
            d.join("cgroup.events"),
            format!("populated {}\nfrozen {}\n", populado as u8, congelado as u8),
        )
        .unwrap();
    }

    fn rt<'a>(r: &'a FakeRunner, root: &Path) -> Runtime<'a, FakeRunner> {
        let steam = root.join("steam");
        std::fs::write(&steam, "").unwrap();
        let cfg = Config {
            power_state: root.join("power-profile"),
            steam_bin: steam.to_string_lossy().into_owned(),
            ..Default::default()
        };
        Runtime {
            run: r,
            cg: Cgroups::com_uid(root, 1000),
            cfg,
        }
    }

    #[test]
    fn video_em_modo_jogo_sem_av1_e_com_perfil_de_video() {
        let d = tmp("v1");
        let r = FakeRunner::default();
        let mut runtime = rt(&r, &d);
        runtime.cfg.sysfs = d.join("sys");
        runtime.video("https://www.youtube.com/watch?v=x").unwrap();
        assert!(r.has("--slice=rhos-jogo.slice"));
        assert!(r.has("mpv --config-dir=/usr/share/rhos/mpv -- https://www.youtube.com/watch?v=x"));
        assert!(r.has("rhos-power set equilibrado"));
        assert!(
            !r.has("--profile=rhos-dock"),
            "portátil: perfil padrão (720p)"
        );
    }

    #[test]
    fn video_no_dock_usa_1080p() {
        let d = tmp("v2");
        let dp = d.join("sys/class/drm/card0-DP-1");
        std::fs::create_dir_all(&dp).unwrap();
        std::fs::write(dp.join("status"), "connected\n").unwrap();
        let r = FakeRunner::default();
        let mut runtime = rt(&r, &d);
        runtime.cfg.sysfs = d.join("sys");
        runtime.video("https://exemplo.com/v.mp4").unwrap();
        assert!(r.has("--profile=rhos-dock"));
    }

    #[test]
    fn video_recusa_endereco_que_viraria_opcao() {
        let d = tmp("v3");
        let r = FakeRunner::default();
        let runtime = rt(&r, &d);
        for e in [
            "--script=/tmp/x.lua",
            "ftp://x",
            "relativo.mp4",
            "https://x\nmal",
        ] {
            assert!(runtime.video(e).is_err(), "{e}");
        }
        assert!(!r.has("mpv"), "nada executado");
        assert!(!r.has("rhos-power"), "energia intocada");
    }

    #[test]
    fn sem_cliente_steam_explica_o_que_fazer() {
        let d = tmp("s0");
        // Steam fechada (systemctl is-active falha)
        let r = FakeRunner {
            fail: vec!["is-active".into()],
            ..Default::default()
        };
        let mut runtime = rt(&r, &d);
        runtime.cfg.steam_bin = d.join("nao-existe").to_string_lossy().into_owned();
        let e = runtime.steam_iniciar(&[]).unwrap_err();
        assert!(e.to_string().contains("rhos-steam-cliente instalar"));
        assert!(!r.has("systemd-run"));
    }

    #[test]
    fn modo_jogo_congela_android_aplica_energia_e_restaura() {
        let d = tmp("j1");
        slice(&d, true);
        fs::write(d.join("power-profile"), "nintendo\n").unwrap();
        let r = FakeRunner::default();
        let plano = resolver(
            &Perfil::default(),
            Plataforma::Windows,
            &Capacidades::default(),
            &[],
        );
        let ok = rt(&r, &d)
            .jogar(&plano, &["proton".into(), "run".into(), "jogo.exe".into()])
            .unwrap();
        assert!(ok);
        let i_set = r.index_of("rhos-power set desempenho").unwrap();
        let i_jogo = r
            .index_of("--slice=rhos-jogo.slice --collect proton run jogo.exe")
            .unwrap();
        let i_rest = r.index_of("rhos-power set nintendo").unwrap();
        assert!(
            i_set < i_jogo && i_jogo < i_rest,
            "energia -> jogo -> restauração"
        );
        assert!(
            r.has("RHOS_VKD3D_VERSAO=2.3.1"),
            "ambiente resolvido vai para o jogo"
        );
        let freeze = d.join("user.slice/user-1000.slice/user@1000.service/rhos.slice/rhos-android.slice/cgroup.freeze");
        assert_eq!(
            fs::read_to_string(freeze).unwrap(),
            "0",
            "apps congelados no jogo e soltos depois"
        );
    }

    #[test]
    fn proton_recebe_as_camadas_do_plano() {
        let d = tmp("c1");
        let r = FakeRunner::default();
        let plano = resolver(
            &Perfil::default(),
            Plataforma::Windows,
            &Capacidades::default(),
            &[],
        );
        let mut runtime = rt(&r, &d);
        runtime.cfg.compat_dir = "/c".into();
        runtime
            .jogar(&plano, &["proton".into(), "run".into(), "x.exe".into()])
            .unwrap();
        assert!(r.has("rhos-proton-camadas aplicar /c/Proton11-ARM64-A57-v80 --vkd3d 2.3.1 --dxvk sarek --correcao-vertices"));
        assert!(
            r.index_of("rhos-proton-camadas") < r.index_of("x.exe"),
            "camadas antes do jogo"
        );
    }

    #[test]
    fn trilha_b_usa_as_camadas_originais_do_proton() {
        let d = tmp("c2");
        let r = FakeRunner::default();
        let cap = Capacidades {
            vulkan: (1, 3),
            ntsync: true,
            fsync: true,
        };
        let p = Perfil {
            env: [("RHOS_CORRECAO_VERTICES".to_string(), "0".to_string())].into(),
            ..Default::default()
        };
        let plano = resolver(&p, Plataforma::Windows, &cap, &[]);
        let mut runtime = rt(&r, &d);
        runtime.cfg.compat_dir = "/c".into();
        runtime
            .jogar(&plano, &["proton".into(), "run".into(), "x.exe".into()])
            .unwrap();
        assert!(r.has("aplicar /c/Proton11-ARM64-A57-v80 --vkd3d original --dxvk original"));
        assert!(!r.has("--correcao-vertices"));
    }

    #[test]
    fn camadas_falhando_nao_abrem_o_jogo_nem_mexem_em_nada() {
        let d = tmp("c3");
        fs::write(d.join("power-profile"), "nintendo\n").unwrap();
        let r = FakeRunner {
            fail: vec!["rhos-proton-camadas".into()],
            ..Default::default()
        };
        let plano = resolver(
            &Perfil::default(),
            Plataforma::Windows,
            &Capacidades::default(),
            &[],
        );
        slice(&d, true);
        assert!(rt(&r, &d)
            .jogar(&plano, &["proton".into(), "x.exe".into()])
            .is_err());
        assert!(!r.has("x.exe"), "o jogo não abre");
        assert!(!r.has("rhos-power set"), "a energia não foi mexida");
        assert!(!r.has("Freeze"), "o Android não foi congelado");
    }

    #[test]
    fn restaura_mesmo_se_o_jogo_falhar() {
        let d = tmp("j2");
        fs::write(d.join("power-profile"), "economia\n").unwrap();
        let r = FakeRunner {
            fail: vec!["jogo-quebrado".into()],
            ..Default::default()
        };
        let plano = resolver(
            &Perfil::default(),
            Plataforma::LinuxArm64,
            &Capacidades::default(),
            &[],
        );
        let ok = rt(&r, &d)
            .jogar(&plano, &["./jogo-quebrado".into()])
            .unwrap();
        assert!(!ok);
        assert!(r.has("rhos-power set economia"));
    }

    #[test]
    fn rota_box64_prefixa_o_comando() {
        let d = tmp("j3");
        let r = FakeRunner::default();
        let plano = resolver(
            &Perfil::default(),
            Plataforma::LinuxX86,
            &Capacidades::default(),
            &[],
        );
        rt(&r, &d).jogar(&plano, &["./jogo.x86_64".into()]).unwrap();
        assert!(r.has("--slice=rhos-jogo.slice --collect box64 ./jogo.x86_64"));
    }

    #[test]
    fn steam_motor_escondido_e_big_picture_so_quando_pedido() {
        let d = tmp("s2");
        // fechada: jogar sobe a Steam escondida com a URL
        let r = FakeRunner {
            fail: vec!["is-active".into()],
            ..Default::default()
        };
        let mut runtime = rt(&r, &d);
        runtime.cfg.steam_bin = "/bin/sh".into();
        runtime.steam_url(&[], "steam://rungameid/620").unwrap();
        assert!(
            r.has("/bin/sh -silent -720p steam://rungameid/620"),
            "{:?}",
            r.calls.borrow()
        );
        assert!(!r.has("-gamepadui"));
        // aberta: só repassa (sem 2ª unidade), e "Abrir a Steam" pede o Big Picture
        let r = FakeRunner::default();
        let mut runtime = rt(&r, &d);
        runtime.cfg.steam_bin = "/bin/sh".into();
        runtime.steam_url(&[], "steam://install/70").unwrap();
        runtime.steam_iniciar(&[]).unwrap();
        assert!(r.has("/bin/sh steam://install/70") && r.has("/bin/sh steam://open/bigpicture"));
        assert!(!r.has("systemd-run"));
    }

    #[test]
    fn steam_em_modo_console_na_slice_de_jogo() {
        let d = tmp("s1");
        let r = FakeRunner {
            fail: vec!["is-active".into()],
            ..Default::default()
        };
        let env = vec![
            ("PROTON_USE_WOW64".to_string(), "1".to_string()),
            ("RHOS_STEAM_FLAGS".to_string(), "x".to_string()),
        ];
        rt(&r, &d).steam_iniciar(&env).unwrap();
        assert!(r.has("--slice=rhos-jogo.slice --collect --setenv=PROTON_USE_WOW64=1 "));
        assert!(r.has("/steam -gamepadui -720p"));
        assert_eq!(
            Config::default().steam_bin,
            "/usr/libexec/rhos/rhos-steam-abrir",
            "lançador do cliente fixado"
        );
        assert!(!r.has("RHOS_STEAM_FLAGS"));
    }

    #[cfg(test)]
    mod testes_motor {
        #[test]
        fn motor_tira_o_big_picture_e_fica_escondido() {
            let f: Vec<String> = ["-gamepadui", "-720p", "-noverifyfiles"]
                .iter()
                .map(|s| s.to_string())
                .collect();
            assert_eq!(
                super::flags_motor(&f),
                ["-silent", "-720p", "-noverifyfiles"]
            );
            assert_eq!(
                super::flags_motor(&super::flags_motor(&f)),
                ["-silent", "-720p", "-noverifyfiles"]
            );
        }
    }
}
