//! rhos android-gpu [--dry-run|--status|--restaurar]: GPU do Android (Waydroid) e modo console antes de
//! subir o contêiner (porta de android/waydroid/rhos-waydroid-gpu).
//! Trilha B (nouveau): drm_device fixado no render node do NOUVEAU (o Waydroid pegaria o 1º "não nvidia",
//! que pode ser o do tegra-drm), gralloc minigbm_gbm_mesa, EGL mesa, Vulkan NVK se o overlay existir
//! (senão lavapipe). Trilha A (driver NVIDIA): SwiftShader explícito.
//! O Waydroid só aplica [properties] no init/upgrade: quando o cfg muda, roda "waydroid upgrade --offline".
//! Testes: RHOS_SYSFS (/sys e /dev), RHOS_WAYDROID (/var/lib/waydroid), RHOS_WAYDROID_CMD.

use std::fs;
use std::path::PathBuf;
use std::process::{Command, Stdio};

/// INI no formato do configparser do Python (o que o Waydroid lê e escreve): seções e chaves em ordem.
#[derive(Default, Debug, Clone, PartialEq)]
pub struct Ini {
    secoes: Vec<(String, Vec<(String, String)>)>,
}

impl Ini {
    /// Lê; seção ou chave repetida é erro (o configparser recusa, e o Waydroid também).
    pub fn ler(txt: &str) -> Result<Self, String> {
        let mut ini = Ini::default();
        for (n, linha) in txt.lines().enumerate() {
            let l = linha.trim();
            if l.is_empty() || l.starts_with('#') || l.starts_with(';') {
                continue;
            }
            if let Some(nome) = l.strip_prefix('[').and_then(|r| r.strip_suffix(']')) {
                if ini.secoes.iter().any(|(s, _)| s == nome) {
                    return Err(format!("linha {}: seção [{nome}] repetida", n + 1));
                }
                ini.secoes.push((nome.to_string(), Vec::new()));
                continue;
            }
            let Some((k, v)) = l.split_once('=').or_else(|| l.split_once(':')) else {
                return Err(format!("linha {}: sem '='", n + 1));
            };
            let Some((_, chaves)) = ini.secoes.last_mut() else {
                return Err(format!("linha {}: chave fora de seção", n + 1));
            };
            let k = k.trim().to_string();
            if chaves.iter().any(|(ck, _)| *ck == k) {
                return Err(format!("linha {}: chave {k} repetida", n + 1));
            }
            chaves.push((k, v.trim().to_string()));
        }
        Ok(ini)
    }

    #[cfg(test)]
    pub fn get(&self, s: &str, k: &str) -> Option<&str> {
        self.secoes
            .iter()
            .find(|(n, _)| n == s)?
            .1
            .iter()
            .find(|(ck, _)| ck == k)
            .map(|(_, v)| v.as_str())
    }

    pub fn set(&mut self, s: &str, k: &str, v: &str) {
        if !self.secoes.iter().any(|(n, _)| n == s) {
            self.secoes.push((s.to_string(), Vec::new()));
        }
        let sec = &mut self
            .secoes
            .iter_mut()
            .find(|(n, _)| n == s)
            .expect("seção criada acima")
            .1;
        match sec.iter_mut().find(|(ck, _)| ck == k) {
            Some(e) => e.1 = v.to_string(),
            None => sec.push((k.to_string(), v.to_string())),
        }
    }

    pub fn remover(&mut self, s: &str, k: &str) {
        if let Some((_, sec)) = self.secoes.iter_mut().find(|(n, _)| n == s) {
            sec.retain(|(ck, _)| ck != k);
        }
    }

    /// Mesmo formato do configparser.write: "chave = valor" e uma linha em branco depois de cada seção.
    pub fn escrever(&self) -> String {
        let mut o = String::new();
        for (s, chaves) in &self.secoes {
            o.push_str(&format!("[{s}]\n"));
            for (k, v) in chaves {
                o.push_str(&format!("{k} = {v}\n"));
            }
            o.push('\n');
        }
        o
    }
}

struct Ctx {
    p: String,
    wd: PathBuf,
    cmd: String,
}

impl Ctx {
    fn novo() -> Self {
        Self {
            p: std::env::var("RHOS_SYSFS").unwrap_or_default(),
            wd: PathBuf::from(
                std::env::var("RHOS_WAYDROID").unwrap_or_else(|_| "/var/lib/waydroid".into()),
            ),
            cmd: std::env::var("RHOS_WAYDROID_CMD").unwrap_or_else(|_| "waydroid".into()),
        }
    }
    fn cfg(&self) -> PathBuf {
        self.wd.join("waydroid.cfg")
    }
    fn original(&self) -> PathBuf {
        self.wd.join("waydroid.cfg.rhos-original")
    }

    fn render_nouveau(&self) -> Option<String> {
        let mut nos: Vec<String> = fs::read_dir(format!("{}/dev/dri", self.p))
            .ok()?
            .flatten()
            .map(|e| e.file_name().to_string_lossy().into_owned())
            .filter(|n| n.starts_with("renderD"))
            .collect();
        nos.sort();
        nos.into_iter()
            .find(|n| {
                fs::read_to_string(format!("{}/sys/class/drm/{n}/device/uevent", self.p))
                    .map(|t| t.lines().any(|l| l.trim() == "DRIVER=nouveau"))
                    .unwrap_or(false)
            })
            .map(|n| format!("/dev/dri/{n}"))
    }

    fn nvk_overlay(&self) -> bool {
        self.wd
            .join("overlay/vendor/lib64/hw/vulkan.nouveau.so")
            .exists()
    }
}

/// (trilha, chaves de [waydroid], chaves de [properties])
type Plano = (
    &'static str,
    Vec<(&'static str, String)>,
    Vec<(&'static str, String)>,
);

fn plano(c: &Ctx) -> Plano {
    // modo console: cada app em tela cheia, sem o Android inteiro (multi_windows=true)
    let console = ("persist.waydroid.multi_windows", "true".to_string());
    // sem a animação de boot do Android ("lineage" na tela): o Android liga escondido, só os apps aparecem
    let sem_animacao = ("debug.sf.nobootanimation", "1".to_string());
    match c.render_nouveau() {
        Some(rn) => (
            "B (nouveau)",
            vec![
                ("drm_device", rn.clone()),
                ("mount_overlays", "True".into()),
            ],
            vec![
                ("ro.hardware.gralloc", "minigbm_gbm_mesa".into()),
                ("ro.hardware.egl", "mesa".into()),
                (
                    "ro.hardware.vulkan",
                    if c.nvk_overlay() { "nouveau" } else { "lvp" }.into(),
                ),
                ("gralloc.gbm.device", rn),
                console,
                sem_animacao,
            ],
        ),
        None => (
            "principal (NVIDIA proprietário: Android em software)",
            vec![("mount_overlays", "True".into())],
            vec![
                ("ro.hardware.gralloc", "default".into()),
                ("ro.hardware.egl", "swiftshader".into()),
                ("ro.hardware.vulkan", String::new()),
                console,
                sem_animacao,
            ],
        ),
    }
}

/// Aplica as [properties] novas no Android (regera o waydroid_base.prop, sem rede).
fn regerar(c: &Ctx) -> Result<(), String> {
    match Command::new(&c.cmd)
        .args(["upgrade", "--offline"])
        .stdout(Stdio::null())
        .status()
    {
        Ok(s) if s.success() => Ok(()),
        Ok(_) => {
            Err("'waydroid upgrade --offline' falhou: as propriedades novas ainda não valem".into())
        }
        Err(e) => Err(format!(
            "não consegui rodar 'waydroid upgrade --offline': {e}"
        )),
    }
}

fn aplicar(c: &Ctx, dry: bool) -> Result<(), String> {
    let (trilha, wd, props) = plano(c);
    let antes = fs::read_to_string(c.cfg()).ok();
    let mut ini = match &antes {
        Some(t) => Ini::ler(t)
            .map_err(|e| format!("{} inválido, nada foi alterado: {e}", c.cfg().display()))?,
        None => Ini::default(),
    };
    for (k, v) in &wd {
        ini.set("waydroid", k, v);
    }
    for (k, v) in &props {
        ini.set("properties", k, v);
    }
    // drm_device antigo apontando para outro nó não pode ficar na trilha principal
    if !wd.iter().any(|(k, _)| *k == "drm_device") {
        ini.remover("waydroid", "drm_device");
    }
    eprintln!("rhos-waydroid-gpu: trilha {trilha}");
    for (secao, k, v) in wd
        .iter()
        .map(|(k, v)| ("waydroid", k, v))
        .chain(props.iter().map(|(k, v)| ("properties", k, v)))
    {
        eprintln!("  [{secao}] {k} = {v}");
    }
    if dry {
        return Ok(());
    }
    fs::create_dir_all(&c.wd).map_err(|e| e.to_string())?;
    if antes.is_some() && !c.original().exists() {
        fs::copy(c.cfg(), c.original()).map_err(|e| e.to_string())?;
    }
    let novo = ini.escrever();
    let tmp = c.cfg().with_extension("cfg.tmp");
    fs::write(&tmp, &novo).map_err(|e| e.to_string())?;
    fs::rename(&tmp, c.cfg()).map_err(|e| e.to_string())?;
    if antes.as_deref() == Some(novo.as_str()) {
        return Ok(()); // sem mudança: nada a regerar (o boot do Android fica rápido)
    }
    regerar(c)
}

pub fn rodar(args: &[String]) -> Result<(), String> {
    let c = Ctx::novo();
    let a: Vec<&str> = args.iter().map(String::as_str).collect();
    if a.contains(&"--restaurar") {
        if c.original().exists() {
            fs::rename(c.original(), c.cfg()).map_err(|e| e.to_string())?;
            eprintln!("rhos-waydroid-gpu: waydroid.cfg restaurado");
            return regerar(&c);
        }
        return Ok(());
    }
    if a.contains(&"--status") {
        let (trilha, wd, props) = plano(&c);
        let vk = props
            .iter()
            .find(|(k, _)| *k == "ro.hardware.vulkan")
            .map(|(_, v)| v.as_str())
            .filter(|v| !v.is_empty())
            .unwrap_or("-");
        let drm = wd
            .iter()
            .find(|(k, _)| *k == "drm_device")
            .map(|(_, v)| v.as_str())
            .unwrap_or("-");
        println!("trilha={trilha} vulkan={vk} drm={drm}");
        return Ok(());
    }
    aplicar(&c, a.contains(&"--dry-run"))
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn ini_le_escreve_e_recusa_repeticao() {
        let i = Ini::ler("[waydroid]\narch = arm64\n\n[properties]\npersist.x=1\n").unwrap();
        assert_eq!(i.get("waydroid", "arch"), Some("arm64"));
        assert_eq!(i.get("properties", "persist.x"), Some("1"));
        assert_eq!(
            i.escrever(),
            "[waydroid]\narch = arm64\n\n[properties]\npersist.x = 1\n\n"
        );
        assert!(
            Ini::ler("[waydroid]\na=1\n[waydroid]\nb=2\n").is_err(),
            "seção repetida"
        );
        assert!(Ini::ler("[w]\na=1\na=2\n").is_err(), "chave repetida");
        assert!(Ini::ler("a=1\n").is_err(), "chave fora de seção");
    }

    #[test]
    fn set_mantem_a_ordem_e_remover_tira_so_a_chave() {
        let mut i =
            Ini::ler("[waydroid]\narch = arm64\ndrm_device = /dev/dri/renderD128\n").unwrap();
        i.set("waydroid", "arch", "arm64");
        i.set("properties", "a", "b");
        i.remover("waydroid", "drm_device");
        assert_eq!(
            i.escrever(),
            "[waydroid]\narch = arm64\n\n[properties]\na = b\n\n"
        );
    }
}
