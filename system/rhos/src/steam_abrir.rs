//! rhos steam-abrir [opções da Steam] (= rhos-steam-abrir): abre o cliente Steam ARM64 fixado do jeito
//! que ele espera ser aberto pelo próprio steam.sh: links em ~/.steam, bibliotecas do steamrtarm64 (e do
//! pv-runtime, se a Steam o baixar) no LD_LIBRARY_PATH, e reabre quando a Steam pede (código 42).
//! Chamado pelo rhos-runtime ("steam iniciar"), já na slice de jogo e com o ambiente do rhos-steam.env.
//! Saída 3 = cliente ainda não instalado. Mesmos casos de tools/tests/test-steam-abrir.sh que o script.
//! Testes: RHOS_STEAM_ROOT e RHOS_STEAM_HOME.

use std::fs;
use std::os::unix::fs::{symlink, PermissionsExt};
use std::os::unix::process::ExitStatusExt;
use std::path::{Path, PathBuf};
use std::process::Command;

/// ln -sfn alvo link (só se o alvo existir; um diretório de verdade no lugar do link fica como está).
fn ligar(alvo: &Path, link: &Path) {
    if !alvo.exists() {
        return;
    }
    if let Ok(m) = link.symlink_metadata() {
        if m.is_dir() {
            return;
        }
        let _ = fs::remove_file(link);
    }
    let _ = symlink(alvo, link);
}

/// Primeira pasta (em ordem alfabética, como o ls) `base/steamrt*_platform_*/files`.
fn plataforma(base: &Path) -> Option<PathBuf> {
    let mut v: Vec<PathBuf> = fs::read_dir(base)
        .ok()?
        .flatten()
        .filter(|e| {
            let n = e.file_name().to_string_lossy().into_owned();
            n.starts_with("steamrt") && n.contains("_platform_")
        })
        .map(|e| e.path().join("files"))
        .filter(|p| p.is_dir())
        .collect();
    v.sort();
    v.into_iter().next()
}

pub fn bibliotecas(root: &Path) -> String {
    let mut l = vec![root.join("steamrtarm64").display().to_string()];
    if let Some(a) = plataforma(&root.join("steamrtarm64/pv-runtime/steam-runtime-steamrt-arm64")) {
        l.push(a.join("lib/aarch64-linux-gnu").display().to_string());
        l.push(a.join("lib").display().to_string());
    }
    l.push(root.join("steamrt64").display().to_string());
    if let Some(x) = plataforma(&root.join("steamrt64/pv-runtime/steam-runtime-steamrt")) {
        l.push(x.join("lib/x86_64-linux-gnu").display().to_string());
        l.push(x.join("lib").display().to_string());
    }
    l.join(":")
}

/// Ferramenta de compatibilidade padrão dos jogos de Windows: o Proton ARM64 do A57 que o preparo instala
/// (nome interno do compatibilitytool.vdf). 5º boot: o jogo de Windows não abriu.
pub const PROTON_PADRAO: &str = "Proton11-ARM64-A57-v80";

fn bloco_mapa(tab: &str) -> String {
    format!(
        "{tab}\"0\"\n{tab}{{\n{tab}\t\"name\"\t\t\"{PROTON_PADRAO}\"\n{tab}\t\"config\"\t\t\"\"\n{tab}\t\"priority\"\t\t\"75\"\n{tab}}}\n"
    )
}

/// Põe o nosso Proton como padrão ("0") no CompatToolMapping do config.vdf, se ainda não houver padrão.
/// Devolve o texto novo, ou None se não precisa mudar (o dono já escolheu outro, ou já é o nosso).
pub fn com_proton_padrao(vdf: Option<&str>) -> Option<String> {
    let Some(t) = vdf else {
        return Some(format!(
            "\"InstallConfigStore\"\n{{\n\t\"Software\"\n\t{{\n\t\t\"Valve\"\n\t\t{{\n\t\t\t\"Steam\"\n\t\t\t{{\n\t\t\t\t\"CompatToolMapping\"\n\t\t\t\t{{\n{}\t\t\t\t}}\n\t\t\t}}\n\t\t}}\n\t}}\n}}\n",
            bloco_mapa("\t\t\t\t\t")
        ));
    };
    let linhas: Vec<&str> = t.lines().collect();
    let abre = |i: usize| linhas.get(i + 1).map(|l| l.trim()) == Some("{");
    if let Some(i) = linhas
        .iter()
        .position(|l| l.trim() == "\"CompatToolMapping\"")
    {
        if !abre(i) {
            return None;
        }
        // já tem um padrão "0" dentro do mapa? então o dono (ou nós) já escolheu
        let mut nivel = 0;
        for l in &linhas[i + 1..] {
            match l.trim() {
                "{" => nivel += 1,
                "}" => {
                    nivel -= 1;
                    if nivel == 0 {
                        break;
                    }
                }
                "\"0\"" if nivel == 1 => return None,
                _ => {}
            }
        }
        let tab = format!(
            "{}\t",
            &linhas[i][..linhas[i].len() - linhas[i].trim_start().len()]
        );
        let mut v: Vec<String> = linhas.iter().map(|l| l.to_string()).collect();
        v.insert(i + 2, bloco_mapa(&tab).trim_end_matches('\n').to_string());
        return Some(v.join("\n") + "\n");
    }
    // sem CompatToolMapping: entra logo depois da chave "Steam" (Software/Valve/Steam)
    let i = linhas.iter().position(|l| l.trim() == "\"Steam\"")?;
    if !abre(i) {
        return None;
    }
    let ind = &linhas[i][..linhas[i].len() - linhas[i].trim_start().len()];
    let tab = format!("{ind}\t");
    let bloco = format!(
        "{tab}\"CompatToolMapping\"\n{tab}{{\n{}{tab}}}",
        bloco_mapa(&format!("{tab}\t"))
    );
    let mut v: Vec<String> = linhas.iter().map(|l| l.to_string()).collect();
    v.insert(i + 2, bloco);
    Some(v.join("\n") + "\n")
}

/// Tira do toolmanifest.vdf a exigência de um runtime da Valve ("require_tool_appid"). O Proton A57
/// "standalone" pede o 4185400 (contêiner ARM64), que o cliente Steam fixado (build de abril, a última que
/// roda no A57) nem conhece: "Tool 4185400 is unknown ... dependent tool cmdline wrap failed" e nenhum jogo
/// abria (6º boot). Sem a exigência, a Steam chama o Proton direto, com as bibliotecas do sistema (Wine,
/// DXVK/VKD3D e o FEX já vêm dentro dele).
pub fn sem_runtime_obrigatorio(manifesto: &str) -> Option<String> {
    if !manifesto.contains("require_tool_appid") {
        return None;
    }
    let v: Vec<&str> = manifesto
        .lines()
        .filter(|l| !l.contains("require_tool_appid"))
        .collect();
    Some(v.join("\n") + "\n")
}

fn ajustar_manifesto(root: &Path) {
    let f = root
        .join("compatibilitytools.d")
        .join(PROTON_PADRAO)
        .join("toolmanifest.vdf");
    if let Some(novo) = fs::read_to_string(&f)
        .ok()
        .and_then(|t| sem_runtime_obrigatorio(&t))
    {
        let tmp = f.with_extension("vdf.rhos");
        if fs::write(&tmp, novo).is_ok() && fs::rename(&tmp, &f).is_ok() {
            eprintln!("rhos-steam-abrir: {PROTON_PADRAO} sem o runtime 4185400 (o cliente fixado não o conhece)");
        }
    }
}

fn garantir_proton_padrao(root: &Path) {
    if !root
        .join("compatibilitytools.d")
        .join(PROTON_PADRAO)
        .is_dir()
    {
        return; // o Proton ainda não foi instalado: nada a apontar
    }
    let f = root.join("config/config.vdf");
    let atual = fs::read_to_string(&f).ok();
    if let Some(novo) = com_proton_padrao(atual.as_deref()) {
        let _ = fs::create_dir_all(root.join("config"));
        let tmp = f.with_extension("vdf.rhos");
        if fs::write(&tmp, novo).is_ok() && fs::rename(&tmp, &f).is_ok() {
            eprintln!(
                "rhos-steam-abrir: {PROTON_PADRAO} como ferramenta padrão dos jogos de Windows"
            );
        }
    }
}

pub fn rodar(args: &[String]) -> Result<(), String> {
    let home = PathBuf::from(std::env::var("HOME").unwrap_or_else(|_| "/root".into()));
    let root = std::env::var_os("RHOS_STEAM_ROOT")
        .map(PathBuf::from)
        .unwrap_or_else(|| home.join(".local/share/Steam"));
    let sh = std::env::var_os("RHOS_STEAM_HOME")
        .map(PathBuf::from)
        .unwrap_or_else(|| home.join(".steam"));
    let bin = root.join("steamrtarm64/steam");
    let exec = fs::metadata(&bin)
        .map(|m| m.is_file() && m.permissions().mode() & 0o111 != 0)
        .unwrap_or(false);
    if !exec {
        eprintln!("rhos-steam-abrir: a Steam ainda está sendo instalada: aguarde o aviso sumir");
        std::process::exit(3);
    }
    // links que o cliente procura (os mesmos que o bootstrap da Valve cria)
    fs::create_dir_all(&sh).map_err(|e| format!("{}: {e}", sh.display()))?;
    for (de, para) in [
        ("", "steam"),
        ("", "root"),
        ("linux32", "sdk32"),
        ("linux64", "sdk64"),
        ("linuxarm64", "sdkarm64"),
        ("ubuntu12_32", "bin32"),
        ("ubuntu12_64", "bin64"),
    ] {
        let alvo = if de.is_empty() {
            root.clone()
        } else {
            root.join(de)
        };
        ligar(&alvo, &sh.join(para));
    }
    ligar(&sh.join("bin32"), &sh.join("bin"));
    if !root.join("steamrtarm32").exists() {
        ligar(&root.join("steamrtarm64"), &root.join("steamrtarm32"));
    }
    ajustar_manifesto(&root);
    garantir_proton_padrao(&root);
    let mut libs = bibliotecas(&root);
    if let Ok(v) = std::env::var("LD_LIBRARY_PATH") {
        if !v.is_empty() {
            libs = format!("{libs}:{v}");
        }
    }
    let preferir =
        std::env::var("STEAM_RUNTIME_PREFER_HOST_LIBRARIES").unwrap_or_else(|_| "0".into());
    // 42 = a Steam pediu para ser reaberta (ex.: depois de trocar de conta ou de idioma)
    loop {
        let s = Command::new(&bin)
            .args(args)
            .env("LD_LIBRARY_PATH", &libs)
            .env("STEAM_RUNTIME_PREFER_HOST_LIBRARIES", &preferir)
            .status()
            .map_err(|e| format!("{}: {e}", bin.display()))?;
        let rc = s.code().unwrap_or_else(|| 128 + s.signal().unwrap_or(0));
        if rc != 42 {
            std::process::exit(rc);
        }
        eprintln!("rhos-steam-abrir: a Steam pediu para reabrir");
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn manifesto_sem_o_runtime_obrigatorio() {
        let m = "\"manifest\"\n{\n  \"version\" \"2\"\n  \"commandline\" \"/proton %verb%\"\n  \"require_tool_appid\" \"4185400\"\n  \"use_sessions\" \"1\"\n}\n";
        let n = sem_runtime_obrigatorio(m).unwrap();
        assert!(
            !n.contains("require_tool_appid")
                && n.contains("/proton %verb%")
                && n.contains("use_sessions")
        );
        assert!(
            sem_runtime_obrigatorio(&n).is_none(),
            "já ajustado: não mexe"
        );
    }

    #[test]
    fn proton_padrao_sem_arquivo_com_arquivo_e_sem_trocar_escolha() {
        let novo = com_proton_padrao(None).unwrap();
        assert!(novo.contains("\"CompatToolMapping\"") && novo.contains(PROTON_PADRAO));
        assert!(com_proton_padrao(Some(&novo)).is_none(), "não duplica");

        let steam = "\"InstallConfigStore\"\n{\n\t\"Software\"\n\t{\n\t\t\"Valve\"\n\t\t{\n\t\t\t\"Steam\"\n\t\t\t{\n\t\t\t\t\"AutoUpdateWindowEnabled\"\t\t\"0\"\n\t\t\t}\n\t\t}\n\t}\n}\n";
        let com = com_proton_padrao(Some(steam)).unwrap();
        assert!(com.contains(PROTON_PADRAO) && com.contains("AutoUpdateWindowEnabled"));
        assert_eq!(
            com.matches('{').count(),
            com.matches('}').count(),
            "chaves equilibradas"
        );

        let outro = "\"InstallConfigStore\"\n{\n\t\"Software\"\n\t{\n\t\t\"Valve\"\n\t\t{\n\t\t\t\"Steam\"\n\t\t\t{\n\t\t\t\t\"CompatToolMapping\"\n\t\t\t\t{\n\t\t\t\t\t\"0\"\n\t\t\t\t\t{\n\t\t\t\t\t\t\"name\"\t\t\"proton_experimental\"\n\t\t\t\t\t}\n\t\t\t\t}\n\t\t\t}\n\t\t}\n\t}\n}\n";
        assert!(
            com_proton_padrao(Some(outro)).is_none(),
            "o dono já escolheu: não troca"
        );

        let mapa_sem_padrao = outro.replace("\"0\"", "\"570\"");
        let c = com_proton_padrao(Some(&mapa_sem_padrao)).unwrap();
        assert!(c.contains("\"570\"") && c.contains(PROTON_PADRAO));
        assert_eq!(c.matches('{').count(), c.matches('}').count());
    }
}
