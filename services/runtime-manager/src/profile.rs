//! Perfil por jogo: rota de execução, Proton, DXVK, VKD3D, energia e variáveis extras.
//!
//! Arquivos: /etc/rhos/jogos/padrao.toml (padrões) e /etc/rhos/jogos/<id>.toml (por jogo).
//! A resolução aplica travas da plataforma (docs/pesquisa/dx12.md):
//! - Vulkan >= 1.3 (trilha B: NVK expõe 1.3 no GM20B): DXVK e VKD3D do próprio Proton, que são
//!   ARM64X (nativos no A57) e pedem Vulkan 1.3 (DXVK 2.7/3.1: `DxvkVulkanApiVersion = 1.3`).
//! - Vulkan < 1.3 (trilha A: driver NVIDIA 1.2.131): DXVK-Sarek e VKD3D-Proton 2.3.1.

use serde::Deserialize;
use std::collections::BTreeMap;
use std::fs;
use std::path::Path;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Plataforma {
    LinuxArm64,
    LinuxX86,
    Windows,
}

impl Plataforma {
    pub fn parse(s: &str) -> Option<Self> {
        match s {
            "linux-arm64" => Some(Self::LinuxArm64),
            "linux-x86" | "linux-x86_64" => Some(Self::LinuxX86),
            "windows" => Some(Self::Windows),
            _ => None,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Rota {
    Nativo,
    Box64,
    Proton,
}

/// O que a plataforma (kernel + driver) oferece.
#[derive(Debug, Clone)]
pub struct Capacidades {
    /// Versão do Vulkan como (maior, menor). Trilha principal: (1, 2).
    pub vulkan: (u32, u32),
    /// Kernel com ntsync (trilha B).
    pub ntsync: bool,
    /// Kernel com futex_waitv (fsync): L4S 4.9 e linux-nx.
    pub fsync: bool,
}

impl Default for Capacidades {
    fn default() -> Self {
        Self {
            vulkan: (1, 2),
            ntsync: false,
            fsync: true,
        }
    }
}

#[derive(Debug, Default, Clone, Deserialize)]
#[serde(default, deny_unknown_fields)]
pub struct Perfil {
    pub nome: Option<String>,
    /// auto | nativo | box64 | proton
    pub rota: Option<String>,
    /// arm64-a57 | ge | experimental
    pub proton: Option<String>,
    /// sarek | dxvk
    pub dxvk: Option<String>,
    /// 2.3.1 | atual | nenhum
    pub vkd3d: Option<String>,
    /// economia | nintendo | equilibrado | desempenho
    pub perfil_energia: Option<String>,
    /// Liga o LSE-Emu só neste processo (cliente/jogo ARM64 compilado com LSE).
    pub lse_emu: Option<bool>,
    /// Modo patch do LSE-Emu (mais rápido). DESLIGADO por padrão: no Cortex-A57 emulado ele
    /// quebrou em 10 de 20 execuções com 4 threads (o modo trap passou 20/20). Ligar só depois
    /// de validar no aparelho com tools/tests/lse-emu (docs/testes/0002).
    pub lse_emu_patch: Option<bool>,
    pub env: BTreeMap<String, String>,
}

impl Perfil {
    pub fn carregar(path: &Path) -> Result<Self, String> {
        let txt = fs::read_to_string(path).map_err(|e| format!("{}: {e}", path.display()))?;
        toml::from_str(&txt).map_err(|e| format!("{}: {e}", path.display()))
    }

    /// Campos de `outro` sobrescrevem os deste; `env` é mesclado.
    pub fn sobre(mut self, outro: &Perfil) -> Perfil {
        macro_rules! o {
            ($f:ident) => {
                if outro.$f.is_some() {
                    self.$f = outro.$f.clone();
                }
            };
        }
        o!(nome);
        o!(rota);
        o!(proton);
        o!(dxvk);
        o!(vkd3d);
        o!(perfil_energia);
        o!(lse_emu);
        o!(lse_emu_patch);
        for (k, v) in &outro.env {
            self.env.insert(k.clone(), v.clone());
        }
        self
    }
}

#[derive(Debug)]
pub struct Plano {
    pub rota: Rota,
    pub proton: Option<String>,
    pub perfil_energia: String,
    pub env: Vec<(String, String)>,
    pub avisos: Vec<String>,
}

const PERFIS_ENERGIA: [&str; 4] = ["economia", "nintendo", "equilibrado", "desempenho"];

/// Lê um arquivo KEY=VALOR (como services/steam-runtime/rhos-steam.env). Ignora comentários.
pub fn ler_env(txt: &str) -> Vec<(String, String)> {
    let mut out = Vec::new();
    for linha in txt.lines() {
        let l = linha.trim();
        if l.is_empty() || l.starts_with('#') {
            continue;
        }
        if let Some((k, v)) = l.split_once('=') {
            let k = k.trim();
            let valido = k
                .chars()
                .next()
                .is_some_and(|c| c.is_ascii_alphabetic() || c == '_')
                && k.chars().all(|c| c.is_ascii_alphanumeric() || c == '_');
            if !valido {
                continue;
            }
            // valor até o comentário (fora de aspas), sem aspas externas
            let mut v = v.trim();
            if !v.starts_with('"') {
                if let Some(i) = v.find(" #") {
                    v = v[..i].trim();
                }
            }
            let v = v.trim_matches('"');
            out.push((k.to_string(), v.to_string()));
        }
    }
    out
}

fn set(env: &mut Vec<(String, String)>, k: &str, v: &str) {
    if let Some(e) = env.iter_mut().find(|(ek, _)| ek == k) {
        e.1 = v.to_string();
    } else {
        env.push((k.to_string(), v.to_string()));
    }
}

pub fn resolver(
    perfil: &Perfil,
    plat: Plataforma,
    cap: &Capacidades,
    base_env: &[(String, String)],
) -> Plano {
    let mut avisos = Vec::new();
    let mut env: Vec<(String, String)> = base_env.to_vec();

    // 1) rota: nativo ARM64 -> Linux x86 via Box64 -> Windows via Proton
    let auto = match plat {
        Plataforma::LinuxArm64 => Rota::Nativo,
        Plataforma::LinuxX86 => Rota::Box64,
        Plataforma::Windows => Rota::Proton,
    };
    let rota = match perfil.rota.as_deref().unwrap_or("auto") {
        "nativo" if plat == Plataforma::LinuxArm64 => Rota::Nativo,
        "box64" if plat != Plataforma::Windows => Rota::Box64,
        "proton" => Rota::Proton,
        "auto" => auto,
        outra => {
            avisos.push(format!(
                "rota '{outra}' não serve para {plat:?}; usando {auto:?}"
            ));
            auto
        }
    };

    // 2) Proton / DXVK / VKD3D (só para a rota Proton)
    let mut proton = None;
    if rota == Rota::Proton {
        let p = match perfil.proton.as_deref().unwrap_or("arm64-a57") {
            p @ ("arm64-a57" | "ge" | "experimental") => p,
            outro => {
                avisos.push(format!("proton '{outro}' desconhecido; usando arm64-a57"));
                "arm64-a57"
            }
        };
        proton = Some(p.to_string());

        let vk13 = cap.vulkan >= (1, 3);
        let mut dxvk =
            perfil
                .dxvk
                .clone()
                .unwrap_or_else(|| if vk13 { "dxvk".into() } else { "sarek".into() });
        if dxvk != "dxvk" && dxvk != "sarek" {
            avisos.push(format!(
                "dxvk '{dxvk}' desconhecido; usando o padrão da plataforma"
            ));
            dxvk = if vk13 { "dxvk".into() } else { "sarek".into() };
        }
        if dxvk == "dxvk" && !vk13 {
            avisos.push("DXVK do Proton exige Vulkan 1.3; usando DXVK-Sarek".into());
            dxvk = "sarek".into();
        }
        set(
            &mut env,
            "PROTON_DXVK_SAREK",
            if dxvk == "sarek" { "1" } else { "0" },
        );

        let mut vkd3d =
            perfil
                .vkd3d
                .clone()
                .unwrap_or_else(|| if vk13 { "atual".into() } else { "2.3.1".into() });
        if vkd3d == "atual" && !vk13 {
            avisos.push("VKD3D-Proton atual exige Vulkan 1.3; usando 2.3.1".into());
            vkd3d = "2.3.1".into();
        }
        match vkd3d.as_str() {
            "nenhum" => set(&mut env, "PROTON_NO_D3D12", "1"),
            v => set(&mut env, "RHOS_VKD3D_VERSAO", v),
        }

        // sincronização: ntsync > fsync > nada (esync derruba o DXVK no Switch)
        set(
            &mut env,
            "PROTON_NO_NTSYNC",
            if cap.ntsync { "0" } else { "1" },
        );
        set(
            &mut env,
            "PROTON_NO_FSYNC",
            if cap.fsync { "0" } else { "1" },
        );
        set(&mut env, "PROTON_NO_ESYNC", "1");
    }

    // 3) LSE-Emu só neste processo
    if perfil.lse_emu.unwrap_or(false) {
        set(&mut env, "LSE_EMU", "1");
        set(
            &mut env,
            "LSE_EMU_PATCH",
            if perfil.lse_emu_patch.unwrap_or(false) {
                "1"
            } else {
                "0"
            },
        );
        set(&mut env, "LD_PRELOAD", "/usr/lib64/rhos/liblse_emu.so");
    }

    // 4) energia
    let mut energia = perfil
        .perfil_energia
        .clone()
        .unwrap_or_else(|| "desempenho".into());
    if !PERFIS_ENERGIA.contains(&energia.as_str()) {
        avisos.push(format!(
            "perfil de energia '{energia}' inválido; usando nintendo"
        ));
        energia = "nintendo".into();
    }

    // 5) variáveis do perfil por último (o dono do jogo manda)
    for (k, v) in &perfil.env {
        set(&mut env, k, v);
    }

    Plano {
        rota,
        proton,
        perfil_energia: energia,
        env,
        avisos,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn get<'a>(p: &'a Plano, k: &str) -> Option<&'a str> {
        p.env
            .iter()
            .find(|(ek, _)| ek == k)
            .map(|(_, v)| v.as_str())
    }

    #[test]
    fn rota_automatica_segue_a_ordem_arm64_box64_proton() {
        let cap = Capacidades::default();
        let p = Perfil::default();
        assert_eq!(
            resolver(&p, Plataforma::LinuxArm64, &cap, &[]).rota,
            Rota::Nativo
        );
        assert_eq!(
            resolver(&p, Plataforma::LinuxX86, &cap, &[]).rota,
            Rota::Box64
        );
        assert_eq!(
            resolver(&p, Plataforma::Windows, &cap, &[]).rota,
            Rota::Proton
        );
    }

    #[test]
    fn vulkan_1_2_forca_vkd3d_2_3_1_e_sarek() {
        let cap = Capacidades::default(); // Vulkan 1.2 (NVIDIA)
        let p = Perfil {
            vkd3d: Some("atual".into()),
            dxvk: Some("dxvk".into()),
            ..Default::default()
        };
        let plano = resolver(&p, Plataforma::Windows, &cap, &[]);
        assert_eq!(get(&plano, "RHOS_VKD3D_VERSAO"), Some("2.3.1"));
        assert_eq!(get(&plano, "PROTON_DXVK_SAREK"), Some("1"));
        assert_eq!(plano.avisos.len(), 2);
    }

    #[test]
    fn trilha_b_com_vulkan_1_3_usa_dxvk_e_vkd3d_do_proton_e_ntsync() {
        // NVK no GM20B (Maxwell B): Vulkan 1.3; perfil sem escolha explícita
        let cap = Capacidades {
            vulkan: (1, 3),
            ntsync: true,
            fsync: true,
        };
        let p = Perfil::default();
        let plano = resolver(&p, Plataforma::Windows, &cap, &[]);
        assert_eq!(get(&plano, "RHOS_VKD3D_VERSAO"), Some("atual"));
        assert_eq!(get(&plano, "PROTON_DXVK_SAREK"), Some("0"));
        assert_eq!(get(&plano, "PROTON_NO_NTSYNC"), Some("0"));
        assert!(plano.avisos.is_empty());
    }

    #[test]
    fn sarek_continua_escolhivel_por_jogo_na_trilha_b() {
        let cap = Capacidades {
            vulkan: (1, 3),
            ntsync: true,
            fsync: true,
        };
        let p = Perfil {
            dxvk: Some("sarek".into()),
            ..Default::default()
        };
        let plano = resolver(&p, Plataforma::Windows, &cap, &[]);
        assert_eq!(get(&plano, "PROTON_DXVK_SAREK"), Some("1"));
        assert!(plano.avisos.is_empty());
    }

    #[test]
    fn dxvk_desconhecido_cai_no_padrao_com_aviso() {
        let p = Perfil {
            dxvk: Some("turbo".into()),
            ..Default::default()
        };
        let b = resolver(
            &p,
            Plataforma::Windows,
            &Capacidades {
                vulkan: (1, 3),
                ntsync: true,
                fsync: true,
            },
            &[],
        );
        assert_eq!(get(&b, "PROTON_DXVK_SAREK"), Some("0"));
        let a = resolver(&p, Plataforma::Windows, &Capacidades::default(), &[]);
        assert_eq!(get(&a, "PROTON_DXVK_SAREK"), Some("1"));
        assert_eq!(b.avisos.len(), 1);
    }

    #[test]
    fn rota_impossivel_cai_na_automatica_com_aviso() {
        let p = Perfil {
            rota: Some("nativo".into()),
            ..Default::default()
        };
        let plano = resolver(&p, Plataforma::Windows, &Capacidades::default(), &[]);
        assert_eq!(plano.rota, Rota::Proton);
        assert_eq!(plano.avisos.len(), 1);
    }

    #[test]
    fn lse_emu_e_env_do_perfil() {
        let mut env = BTreeMap::new();
        env.insert("DXVK_HUD".to_string(), "fps".to_string());
        env.insert("BOX64_PROFILE".to_string(), "safe".to_string());
        let p = Perfil {
            lse_emu: Some(true),
            env,
            ..Default::default()
        };
        let so_trap = resolver(&p, Plataforma::LinuxX86, &Capacidades::default(), &[]);
        assert_eq!(
            get(&so_trap, "LSE_EMU_PATCH"),
            Some("0"),
            "modo patch desligado por padrão"
        );
        let p = Perfil {
            lse_emu_patch: Some(true),
            ..p
        };
        let base = vec![("BOX64_PROFILE".to_string(), "default".to_string())];
        let plano = resolver(&p, Plataforma::LinuxX86, &Capacidades::default(), &base);
        assert_eq!(get(&plano, "LSE_EMU_PATCH"), Some("1"));
        assert_eq!(get(&plano, "DXVK_HUD"), Some("fps"));
        assert_eq!(
            get(&plano, "BOX64_PROFILE"),
            Some("safe"),
            "o perfil do jogo vence o padrão"
        );
    }

    #[test]
    fn perfil_de_energia_invalido_vira_nintendo() {
        let p = Perfil {
            perfil_energia: Some("turbo".into()),
            ..Default::default()
        };
        assert_eq!(
            resolver(&p, Plataforma::Windows, &Capacidades::default(), &[]).perfil_energia,
            "nintendo"
        );
    }

    #[test]
    fn toml_de_perfil_e_mescla() {
        let base: Perfil =
            toml::from_str("proton = \"arm64-a57\"\nperfil_energia = \"equilibrado\"\n").unwrap();
        let jogo: Perfil =
            toml::from_str("nome = \"Teste\"\nvkd3d = \"nenhum\"\n[env]\nX = \"1\"\n").unwrap();
        let m = base.sobre(&jogo);
        assert_eq!(m.proton.as_deref(), Some("arm64-a57"));
        assert_eq!(m.vkd3d.as_deref(), Some("nenhum"));
        assert_eq!(m.perfil_energia.as_deref(), Some("equilibrado"));
        assert_eq!(m.env.get("X").map(String::as_str), Some("1"));
        assert!(
            toml::from_str::<Perfil>("campo_errado = 1").is_err(),
            "campos desconhecidos são recusados"
        );
    }

    #[test]
    fn le_o_env_do_steam_runtime() {
        let txt = "# comentário\nPROTON_USE_WOW64=1          # wow64\nRHOS_STEAM_FLAGS=\"-gamepadui -720p\"\nmal formado\n9X=1\n";
        let e = ler_env(txt);
        assert_eq!(e[0], ("PROTON_USE_WOW64".into(), "1".into()));
        assert_eq!(e[1], ("RHOS_STEAM_FLAGS".into(), "-gamepadui -720p".into()));
        assert_eq!(
            e.len(),
            2,
            "linha sem = e nome começando com dígito são ignorados"
        );
    }
}
