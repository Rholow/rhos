//! Orquestração: Android (Waydroid) e Steam sob demanda, freezer e modo jogo.

use crate::cgroup::Cgroups;
use crate::exec::Runner;
use crate::profile::{Plano, Rota};
use std::fs;
use std::io;
use std::path::PathBuf;

pub const SLICE_ANDROID: &str = "rhos-android.slice";
/// Congelamento pelo próprio Waydroid (D-Bus do container manager, que chama lxc-freeze).
/// A política do Waydroid (id.waydro.Container.conf) libera o envio para qualquer usuário.
/// Cache dos apps Android que a interface lê (RHOS_APPS_CACHE troca, nos testes).
pub fn cache_apps() -> std::path::PathBuf {
    std::env::var_os("RHOS_APPS_CACHE")
        .map(std::path::PathBuf::from)
        .unwrap_or_else(|| {
            std::path::PathBuf::from(
                std::env::var("HOME").unwrap_or_else(|_| "/var/home/rhos".into()),
            )
            .join(".cache/rhos/android-apps.tsv")
        })
}

/// Lê o `waydroid app list` (blocos "Name: / packageName: / categories:") e devolve (nome, pacote) dos
/// apps de launcher, em ordem alfabética.
pub fn ler_apps_waydroid(saida: &str) -> Vec<(String, String)> {
    let mut v = Vec::new();
    let (mut nome, mut pacote, mut launcher) = (String::new(), String::new(), false);
    let fechar = |n: &mut String, p: &mut String, l: &mut bool, v: &mut Vec<(String, String)>| {
        if *l && !n.is_empty() && !p.is_empty() {
            v.push((n.clone(), p.clone()));
        }
        n.clear();
        p.clear();
        *l = false;
    };
    for l in saida.lines() {
        let t = l.trim();
        if let Some(n) = t.strip_prefix("Name:") {
            fechar(&mut nome, &mut pacote, &mut launcher, &mut v);
            nome = n.trim().to_string();
        } else if let Some(p) = t.strip_prefix("packageName:") {
            pacote = p.trim().to_string();
        } else if t == "android.intent.category.LAUNCHER" {
            launcher = true;
        }
    }
    fechar(&mut nome, &mut pacote, &mut launcher, &mut v);
    v.sort_by_key(|(n, _)| n.to_lowercase());
    v.dedup_by(|a, b| a.1 == b.1);
    v
}

/// Espera o Android TERMINAR de bootar (até 5 min): a sessão RUNNING vem antes do boot acabar, e um
/// "app launch" nessa hora se perde (6º boot: a Play Store não abria, só o Android ligava). Pronto =
/// o "waydroid app list" já responde com apps (o gerenciador de pacotes do Android está de pé).
const ESPERA_SESSAO: &str = "i=0; while [ $i -lt 150 ]; do waydroid status 2>/dev/null | grep -q 'Session:.*RUNNING' && waydroid app list 2>/dev/null | grep -q packageName && exit 0; i=$((i+1)); sleep 2; done; exit 1";
const WAYDROID_DBUS: [&str; 5] = [
    "call",
    "--system",
    "id.waydro.Container",
    "/ContainerManager",
    "id.waydro.ContainerManager",
];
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
    /// Onde a imagem Android pode estar (a 1ª com system.img + vendor.img serve). ADR 0005.
    pub waydroid_imagens: Vec<PathBuf>,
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
            waydroid_imagens: vec![
                "/etc/waydroid-extra/images".into(),
                "/usr/share/waydroid-extra/images".into(),
                "/var/lib/waydroid/images".into(),
            ],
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

    // ---------------- Android ----------------

    /// Deixa o Android pronto: contêiner e sessão do Waydroid na slice do Android, esperando a sessão
    /// responder. Se já estava rodando (ou congelado), só descongela (instantâneo).
    /// O ajuste de GPU/modo console (rhos-waydroid-gpu) roda como root no ExecStartPre do
    /// waydroid-container (drop-in 10-rhos.conf): daqui, como usuário, ele não grava /var/lib/waydroid.
    fn android_subir(&self) -> io::Result<()> {
        if self.cg.android_populado() {
            return self.android_descongelar();
        }
        let tem_imagem = self
            .cfg
            .waydroid_imagens
            .iter()
            .any(|d| d.join("system.img").exists() && d.join("vendor.img").exists());
        if !tem_imagem {
            return Err(io::Error::other("Android ainda não instalado: rode 'rhos-waydroid-imagem instalar' (precisa de rede)"));
        }
        self.ok("systemctl", &["start", "waydroid-container.service"])?;
        // transitório e não bloqueante, já na slice certa (CPU/E/S baixos, freezer, OOM primeiro).
        // Tocar em Android de novo enquanto ele inicia: a unidade já existe e o systemd-run falha; se ela
        // estiver ativa, é a mesma sessão subindo (4º boot no Switch: o 2º toque dava erro na tela).
        let iniciou = self.run.run(
            "systemd-run",
            &[
                "--user",
                "--unit=rhos-android-sessao",
                &format!("--slice={SLICE_ANDROID}"),
                "--collect",
                "waydroid",
                "session",
                "start",
            ],
            &[],
        )?;
        if !iniciou
            && !self.run.run(
                "systemctl",
                &[
                    "--user",
                    "is-active",
                    "--quiet",
                    "rhos-android-sessao.service",
                ],
                &[],
            )?
        {
            return Err(erro(
                "não consegui iniciar a sessão do Android (systemd-run)",
            ));
        }
        // a 1ª vez o Android leva alguns minutos para bootar no Switch: espera a sessão responder (até 5 min)
        self.ok("sh", &["-c", ESPERA_SESSAO])
            .map_err(|_| io::Error::other("o Android não terminou de iniciar em 5 minutos"))
    }

    /// Liga o Android ESCONDIDO (pedido do dono: "não quero ter que abrir o Android"). Nada aparece na
    /// tela: só os apps, quando abertos (android abrir / a rhos-loja por intent). 6º boot: este comando
    /// chamava "waydroid show-full-ui" e a busca da Play Store mostrava o Android inteiro.
    pub fn android_iniciar(&self) -> io::Result<()> {
        self.android_subir()
    }

    /// Abre um app direto em tela cheia (sem o launcher do Android aparecer).
    pub fn android_abrir(&self, pacote: &str) -> io::Result<()> {
        if !pacote
            .chars()
            .all(|c| c.is_ascii_alphanumeric() || c == '.' || c == '_')
        {
            return Err(erro(format!("nome de pacote inválido: {pacote}")));
        }
        self.android_subir()?;
        // o modo console (multi_windows=true: o app sozinho em tela cheia) já vem do rhos-waydroid-gpu
        self.ok("waydroid", &["app", "launch", pacote])
    }

    /// Apps Android instalados (só os que aparecem no launcher), com o Android ligado escondido se
    /// preciso. Grava o cache que a interface lê (aba Android): ~/.cache/rhos/android-apps.tsv.
    pub fn android_apps(&self) -> io::Result<Vec<(String, String)>> {
        self.android_subir()?;
        let o = std::process::Command::new("waydroid")
            .args(["app", "list"])
            .output()?;
        let apps = ler_apps_waydroid(&String::from_utf8_lossy(&o.stdout));
        let cache = cache_apps();
        if let Some(d) = cache.parent() {
            std::fs::create_dir_all(d)?;
        }
        let txt: String = apps.iter().map(|(n, p)| format!("{n}\t{p}\n")).collect();
        let tmp = cache.with_extension("tmp");
        std::fs::write(&tmp, txt)?;
        std::fs::rename(&tmp, &cache)?;
        Ok(apps)
    }

    /// Instala um APK (o Android liga escondido se precisar; nada do Android aparece na tela).
    pub fn android_instalar(&self, apk: &str) -> io::Result<()> {
        if !apk.to_ascii_lowercase().ends_with(".apk") || !std::path::Path::new(apk).is_file() {
            return Err(erro(format!("não é um arquivo .apk: {apk}")));
        }
        self.android_subir()?;
        self.ok("waydroid", &["app", "install", apk])
    }

    /// Instala os APKs que o rhos apks-cartao trouxe de rhos/apks no microSD (/var/lib/rhos/apks/novos).
    /// Cada um instalado sai da pasta; no fim a lista de apps é atualizada.
    pub fn android_instalar_novos(&self) -> io::Result<()> {
        let d = std::path::PathBuf::from(
            std::env::var("RHOS_APKS_NOVOS").unwrap_or_else(|_| "/var/lib/rhos/apks/novos".into()),
        );
        let mut apks: Vec<std::path::PathBuf> = std::fs::read_dir(&d)
            .map(|r| {
                r.flatten()
                    .map(|e| e.path())
                    .filter(|p| p.extension().is_some_and(|x| x.eq_ignore_ascii_case("apk")))
                    .collect()
            })
            .unwrap_or_default();
        apks.sort();
        if apks.is_empty() {
            return Ok(());
        }
        let mut falhas = Vec::new();
        for a in &apks {
            let s = a.to_string_lossy().into_owned();
            match self.android_instalar(&s) {
                Ok(()) => {
                    eprintln!("rhos-runtime: instalado {}", a.display());
                    let _ = std::fs::remove_file(a);
                }
                Err(e) => falhas.push(format!(
                    "{}: {e}",
                    a.file_name()
                        .map(|n| n.to_string_lossy().into_owned())
                        .unwrap_or_default()
                )),
            }
        }
        let _ = self.android_apps();
        if falhas.is_empty() {
            Ok(())
        } else {
            Err(erro(format!("não instalei {}", falhas.join("; "))))
        }
    }

    fn waydroid_dbus(&self, metodo: &str) -> io::Result<()> {
        let mut a = WAYDROID_DBUS.to_vec();
        a.push(metodo);
        self.ok("busctl", &a)
    }

    pub fn android_congelar(&self) -> io::Result<()> {
        if !self.cg.android_populado() || self.cg.android_congelado() {
            return Ok(()); // parado ou já congelado: nada a fazer
        }
        self.waydroid_dbus("Freeze")
    }

    pub fn android_descongelar(&self) -> io::Result<()> {
        if !self.cg.android_congelado() {
            return Ok(());
        }
        self.waydroid_dbus("Unfreeze")
    }

    /// Encerra de vez (libera toda a RAM do Android).
    pub fn android_parar(&self) -> io::Result<()> {
        let _ = self.android_descongelar(); // um cgroup congelado não termina
        self.ok("waydroid", &["session", "stop"])?;
        self.ok("systemctl", &["stop", "waydroid-container.service"])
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

    /// HOME segurado na interface: fecha a Steam e a sessão do Android, para a interface voltar à frente.
    /// Cada um é tentado mesmo se o outro falhar (ou não estiver aberto).
    pub fn fechar_apps(&self) -> io::Result<()> {
        let _ = self
            .run
            .run("systemctl", &["--user", "stop", "rhos-steam.service"], &[]);
        // apps Android nativos (ATL): uma unidade por app, rhos-apk-<id>
        let _ = self
            .run
            .run("systemctl", &["--user", "stop", "rhos-apk-*"], &[]);
        if self.cg.android_populado() {
            let _ = self.android_descongelar();
            let _ = self.run.run("waydroid", &["session", "stop"], &[]);
        }
        Ok(())
    }

    pub fn steam_parar(&self) -> io::Result<()> {
        self.ok("systemctl", &["--user", "stop", "rhos-steam.service"])
    }

    /// Estado para a aba Sistema: "parado", "rodando" ou "congelado".
    pub fn android_estado(&self) -> &'static str {
        if !self.cg.android_populado() {
            "parado"
        } else if self.cg.android_congelado() {
            "congelado"
        } else {
            "rodando"
        }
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

    /// Contêiner Android rodando, onde o LXC o cria (lxc.payload.waydroid).
    fn slice(root: &Path, populada: bool) {
        conteiner(root, populada, false)
    }
    fn conteiner(root: &Path, populado: bool, congelado: bool) {
        let d = root.join("lxc.payload.waydroid");
        fs::create_dir_all(&d).unwrap();
        fs::write(
            d.join("cgroup.events"),
            format!("populated {}\nfrozen {}\n", populado as u8, congelado as u8),
        )
        .unwrap();
    }

    fn rt<'a>(r: &'a FakeRunner, root: &Path) -> Runtime<'a, FakeRunner> {
        let img = root.join("imagens");
        std::fs::create_dir_all(&img).unwrap();
        std::fs::write(img.join("system.img"), "").unwrap();
        std::fs::write(img.join("vendor.img"), "").unwrap();
        let steam = root.join("steam");
        std::fs::write(&steam, "").unwrap();
        let cfg = Config {
            power_state: root.join("power-profile"),
            waydroid_imagens: vec![img],
            steam_bin: steam.to_string_lossy().into_owned(),
            ..Default::default()
        };
        Runtime {
            run: r,
            cg: Cgroups::new(root),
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
    fn sem_imagem_android_nao_mexe_em_nada_e_explica() {
        let d = tmp("a0");
        let r = FakeRunner::default();
        let mut runtime = rt(&r, &d);
        runtime.cfg.waydroid_imagens = vec![d.join("nao-existe")];
        let e = runtime.android_iniciar().unwrap_err();
        assert!(e.to_string().contains("rhos-waydroid-imagem instalar"));
        assert!(!r.has("waydroid-container"), "não tenta subir o contêiner");
        assert!(!r.has("rhos-waydroid-gpu"), "não mexe na configuração");
    }

    #[test]
    fn android_sob_demanda_na_slice_certa() {
        let d = tmp("a1");
        let r = FakeRunner::default();
        rt(&r, &d).android_abrir("org.fdroid.fdroid").unwrap();
        assert!(r.has("systemctl start waydroid-container.service"));
        assert!(
            !r.has("rhos-waydroid-gpu"),
            "o ajuste de GPU é do ExecStartPre (root), não do usuário"
        );
        assert!(r.has("--slice=rhos-android.slice"));
        assert!(
            r.index_of("waydroid app launch org.fdroid.fdroid")
                > r.index_of("waydroid session start")
        );
        assert!(
            r.index_of("waydroid status") > r.index_of("waydroid session start"),
            "espera a sessão antes de abrir o app"
        );
        assert!(
            !r.has("show-full-ui"),
            "abrir um app não mostra o launcher antes"
        );
    }

    #[test]
    fn android_segundo_toque_enquanto_inicia_nao_e_erro() {
        let d = tmp("a6");
        let r = FakeRunner {
            fail: vec!["systemd-run --user --unit=rhos-android-sessao".into()],
            ..Default::default()
        };
        rt(&r, &d).android_iniciar().unwrap();
        assert!(r.has("systemctl --user is-active --quiet rhos-android-sessao.service"));
        assert!(!r.has("show-full-ui"));
    }

    #[test]
    fn lista_de_apps_do_waydroid_so_launcher() {
        let saida = "Name: Configurações\npackageName: com.android.settings\ncategories:\n\tandroid.intent.category.LAUNCHER\n\nName: Serviço\npackageName: com.android.servico\ncategories:\n\tandroid.intent.category.DEFAULT\nName: VLC\npackageName: org.videolan.vlc\ncategories:\n\tandroid.intent.category.LAUNCHER\n";
        let a = ler_apps_waydroid(saida);
        assert_eq!(
            a,
            vec![
                ("Configurações".into(), "com.android.settings".into()),
                ("VLC".into(), "org.videolan.vlc".into())
            ]
        );
    }

    #[test]
    fn instalar_recusa_o_que_nao_e_apk() {
        let d = tmp("a7");
        let r = FakeRunner::default();
        assert!(rt(&r, &d).android_instalar("/etc/passwd").is_err());
        assert!(!r.has("waydroid app install"));
    }

    #[test]
    fn android_iniciar_fica_escondido() {
        let d = tmp("a5");
        let r = FakeRunner::default();
        rt(&r, &d).android_iniciar().unwrap();
        assert!(r.has("waydroid status"), "espera a sessão responder");
        assert!(
            !r.has("show-full-ui"),
            "o Android nunca aparece inteiro na tela"
        );
        assert!(
            !r.has("multi_windows false"),
            "nunca o Android inteiro numa janela só"
        );
    }

    #[test]
    fn android_ja_rodando_so_descongela() {
        let d = tmp("a2");
        conteiner(&d, true, true);
        let r = FakeRunner::default();
        rt(&r, &d).android_iniciar().unwrap();
        assert!(!r.has("waydroid session start"));
        assert!(!r.has("rhos-waydroid-gpu"), "descongelar não reconfigura");
        assert!(!r.has("show-full-ui"), "nunca a tela inteira do Android");
        assert!(r.has("busctl call --system id.waydro.Container /ContainerManager id.waydro.ContainerManager Unfreeze"));
    }

    #[test]
    fn congelar_pede_ao_waydroid_e_so_se_estiver_rodando() {
        let d = tmp("a4");
        let r = FakeRunner::default();
        let runtime = rt(&r, &d);
        runtime.android_congelar().unwrap();
        assert!(!r.has("Freeze"), "parado: nada a congelar");
        assert_eq!(runtime.android_estado(), "parado");
        conteiner(&d, true, false);
        assert_eq!(runtime.android_estado(), "rodando");
        runtime.android_congelar().unwrap();
        assert!(r.has("id.waydro.ContainerManager Freeze"));
        conteiner(&d, true, true);
        assert_eq!(runtime.android_estado(), "congelado");
        runtime.android_congelar().unwrap();
        assert_eq!(
            r.calls
                .borrow()
                .iter()
                .filter(|c| c.ends_with(" Freeze"))
                .count(),
            1,
            "já congelado: não pede de novo"
        );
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
        assert!(
            r.index_of("ContainerManager Freeze").unwrap() < i_jogo,
            "Android congelado antes do jogo"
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
