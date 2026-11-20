//! rhos apk: apps Android NATIVOS, sem Android por baixo (decisão do dono, 20/11/2026: "só nativo").
//! Cada APK roda como um programa Linux pelo Android Translation Layer (ATL), que vem numa caixa só com ele
//! e as bibliotecas dele (/usr/lib/rhos/atl, image/atl.sh), isolada pelo bubblewrap: a tela (Wayland), o
//! som (PipeWire/Pulse), a GPU, a rede e uma pasta de dados própria por app. Nada mais do sistema.
//!
//!   rhos apk instalar <arquivo.apk> [nome]   guarda o APK em ~/.local/share/rhos/apks (id = nome do arquivo)
//!   rhos apk instalar-novos                 instala os que o rhos apks-cartao trouxe do cartão
//!   rhos apk listar                         "nome<TAB>id" (e o cache da aba Android)
//!   rhos apk abrir <id>                     roda o app em tela cheia
//!   rhos apk remover <id>                   apaga o app e os dados dele
//! Testes: RHOS_APKS (pasta dos apps), RHOS_APKS_NOVOS, RHOS_ATL (raiz da caixa), RHOS_APPS_CACHE, RHOS_BWRAP.

use std::fs;
use std::os::unix::process::CommandExt;
use std::path::{Path, PathBuf};
use std::process::Command;

fn casa() -> PathBuf {
    PathBuf::from(std::env::var("HOME").unwrap_or_else(|_| "/var/home/rhos".into()))
}

fn pasta_apps() -> PathBuf {
    std::env::var_os("RHOS_APKS")
        .map(PathBuf::from)
        .unwrap_or_else(|| casa().join(".local/share/rhos/apks"))
}

fn pasta_dados(id: &str) -> PathBuf {
    casa().join(".local/share/rhos/apps").join(id)
}

fn cache_ui() -> PathBuf {
    std::env::var_os("RHOS_APPS_CACHE")
        .map(PathBuf::from)
        .unwrap_or_else(|| casa().join(".cache/rhos/android-apps.tsv"))
}

/// Id de um app a partir do nome do arquivo: só letras, números, ".", "-" e "_" (vira nome de pasta).
pub fn id_de(arquivo: &str) -> Option<String> {
    let base = Path::new(arquivo)
        .file_name()?
        .to_string_lossy()
        .into_owned();
    let sem = base
        .strip_suffix(".apk")
        .or_else(|| base.strip_suffix(".APK"))?;
    let id: String = sem
        .chars()
        .map(|c| {
            if c.is_ascii_alphanumeric() || ".-_".contains(c) {
                c
            } else {
                '_'
            }
        })
        .collect();
    let id = id.trim_matches(|c| c == '.' || c == '_').to_string();
    (!id.is_empty()).then_some(id)
}

/// Nome mostrado a partir do id ("org.videolan.vlc_3.6" → "Vlc 3.6"; "NewPipe" → "NewPipe").
pub fn nome_de(id: &str) -> String {
    let base = id
        .rsplit('.')
        .find(|p| !p.is_empty() && !p.chars().all(|c| c.is_ascii_digit() || c == '_'))
        .unwrap_or(id);
    let t = base.replace('_', " ");
    let mut c = t.chars();
    match c.next() {
        Some(p) => p.to_uppercase().collect::<String>() + c.as_str(),
        None => id.to_string(),
    }
}

fn instalar(arquivo: &Path, nome: Option<&str>) -> Result<String, String> {
    let id = id_de(&arquivo.to_string_lossy())
        .ok_or_else(|| format!("não é um .apk: {}", arquivo.display()))?;
    let dir = pasta_apps();
    fs::create_dir_all(&dir).map_err(|e| format!("{}: {e}", dir.display()))?;
    // um APK é um zip: confere a assinatura do arquivo antes de guardar
    let mut cab = [0u8; 4];
    use std::io::Read;
    fs::File::open(arquivo)
        .and_then(|mut f| f.read_exact(&mut cab))
        .map_err(|e| format!("{}: {e}", arquivo.display()))?;
    if &cab != b"PK\x03\x04" {
        return Err(format!(
            "{} não é um APK válido (não é zip)",
            arquivo.display()
        ));
    }
    let tmp = dir.join(format!(".{id}.parcial"));
    fs::copy(arquivo, &tmp).map_err(|e| e.to_string())?;
    fs::rename(&tmp, dir.join(format!("{id}.apk"))).map_err(|e| e.to_string())?;
    let nome = nome.map(str::to_string).unwrap_or_else(|| nome_de(&id));
    fs::write(dir.join(format!("{id}.nome")), format!("{nome}\n")).map_err(|e| e.to_string())?;
    eprintln!("rhos-apk: {nome} instalado ({id})");
    Ok(id)
}

/// (nome, id) dos apps instalados, em ordem alfabética.
pub fn listar() -> Vec<(String, String)> {
    let dir = pasta_apps();
    let mut v: Vec<(String, String)> = fs::read_dir(&dir)
        .into_iter()
        .flatten()
        .flatten()
        .filter_map(|e| {
            let n = e.file_name().to_string_lossy().into_owned();
            let id = n.strip_suffix(".apk")?.to_string();
            if id.starts_with('.') {
                return None;
            }
            let nome = fs::read_to_string(dir.join(format!("{id}.nome")))
                .map(|t| t.trim().to_string())
                .ok()
                .filter(|t| !t.is_empty())
                .unwrap_or_else(|| nome_de(&id));
            Some((nome, id))
        })
        .collect();
    v.sort_by_key(|(n, _)| n.to_lowercase());
    v
}

fn gravar_cache(apps: &[(String, String)]) {
    let f = cache_ui();
    if let Some(d) = f.parent() {
        let _ = fs::create_dir_all(d);
    }
    let txt: String = apps.iter().map(|(n, id)| format!("{n}\t{id}\n")).collect();
    let tmp = f.with_extension("tmp");
    if fs::write(&tmp, txt).is_ok() {
        let _ = fs::rename(&tmp, &f);
    }
}

/// Linha de comando do bubblewrap que roda o APK na caixa do ATL.
pub fn comando_bwrap(
    atl: &Path,
    apk: &Path,
    dados: &Path,
    runtime: &str,
    wayland: &str,
) -> Vec<String> {
    let s = |x: &str| x.to_string();
    let p = |x: &Path| x.display().to_string();
    vec![
        s("--ro-bind"),
        p(atl),
        s("/"),
        s("--dev"),
        s("/dev"),
        s("--dev-bind-try"),
        s("/dev/dri"),
        s("/dev/dri"),
        s("--proc"),
        s("/proc"),
        s("--ro-bind-try"),
        s("/sys/dev/char"),
        s("/sys/dev/char"),
        s("--ro-bind-try"),
        s("/sys/devices"),
        s("/sys/devices"),
        s("--tmpfs"),
        s("/tmp"),
        s("--bind"),
        s(runtime),
        s(runtime),
        s("--ro-bind-try"),
        s("/etc/resolv.conf"),
        s("/etc/resolv.conf"),
        s("--ro-bind-try"),
        s("/run/systemd/resolve"),
        s("/run/systemd/resolve"),
        s("--ro-bind-try"),
        s("/etc/localtime"),
        s("/etc/localtime"),
        s("--bind"),
        p(dados),
        s("/home/app"),
        s("--ro-bind"),
        p(apk),
        s("/app.apk"),
        s("--setenv"),
        s("HOME"),
        s("/home/app"),
        s("--setenv"),
        s("XDG_RUNTIME_DIR"),
        s(runtime),
        s("--setenv"),
        s("WAYLAND_DISPLAY"),
        s(wayland),
        s("--setenv"),
        s("GDK_BACKEND"),
        s("wayland"),
        s("--unshare-pid"),
        s("--unshare-ipc"),
        s("--die-with-parent"),
        s("--new-session"),
        s("/usr/bin/android-translation-layer"),
        s("-w"),
        s("1280"),
        s("-h"),
        s("720"),
        s("/app.apk"),
    ]
}

fn abrir(id: &str) -> Result<(), String> {
    if id_de(&format!("{id}.apk")).as_deref() != Some(id) {
        return Err(format!("id inválido: {id}"));
    }
    let apk = pasta_apps().join(format!("{id}.apk"));
    if !apk.is_file() {
        return Err(format!("app não instalado: {id}"));
    }
    let atl =
        PathBuf::from(std::env::var("RHOS_ATL").unwrap_or_else(|_| "/usr/lib/rhos/atl".into()));
    if !atl.join("usr/bin/android-translation-layer").exists() {
        return Err(format!("o ATL não está na imagem ({})", atl.display()));
    }
    let dados = pasta_dados(id);
    fs::create_dir_all(&dados).map_err(|e| e.to_string())?;
    let runtime = std::env::var("XDG_RUNTIME_DIR").unwrap_or_else(|_| "/run/user/1000".into());
    let wayland = std::env::var("WAYLAND_DISPLAY").unwrap_or_else(|_| "wayland-0".into());
    let args = comando_bwrap(&atl, &apk, &dados, &runtime, &wayland);
    let bwrap = std::env::var("RHOS_BWRAP").unwrap_or_else(|_| "bwrap".into());
    eprintln!("rhos-apk: abrindo {id}");
    let e = Command::new(bwrap).args(&args).exec();
    Err(format!("bwrap: {e}"))
}

fn instalar_novos() -> Result<(), String> {
    let d = PathBuf::from(
        std::env::var("RHOS_APKS_NOVOS").unwrap_or_else(|_| "/var/lib/rhos/apks/novos".into()),
    );
    let mut falhas = Vec::new();
    let mut apks: Vec<PathBuf> = fs::read_dir(&d)
        .into_iter()
        .flatten()
        .flatten()
        .map(|e| e.path())
        .filter(|p| p.extension().is_some_and(|x| x.eq_ignore_ascii_case("apk")))
        .collect();
    apks.sort();
    for a in &apks {
        match instalar(a, None) {
            Ok(_) => {
                let _ = fs::remove_file(a);
            }
            Err(e) => falhas.push(e),
        }
    }
    gravar_cache(&listar());
    if falhas.is_empty() {
        Ok(())
    } else {
        Err(falhas.join("; "))
    }
}

pub fn rodar(args: &[String]) -> Result<(), String> {
    let a: Vec<&str> = args.iter().map(String::as_str).collect();
    match a.as_slice() {
        ["instalar", arq] => instalar(Path::new(arq), None).map(|_| gravar_cache(&listar())),
        ["instalar", arq, nome] => instalar(Path::new(arq), Some(nome)).map(|_| gravar_cache(&listar())),
        ["instalar-novos"] => instalar_novos(),
        ["listar"] => {
            let v = listar();
            gravar_cache(&v);
            for (n, id) in v {
                println!("{n}\t{id}");
            }
            Ok(())
        }
        ["abrir", id] => abrir(id),
        ["remover", id] => {
            if id_de(&format!("{id}.apk")).as_deref() != Some(*id) {
                return Err(format!("id inválido: {id}"));
            }
            let _ = fs::remove_file(pasta_apps().join(format!("{id}.apk")));
            let _ = fs::remove_file(pasta_apps().join(format!("{id}.nome")));
            let _ = fs::remove_dir_all(pasta_dados(id));
            gravar_cache(&listar());
            Ok(())
        }
        _ => Err("uso: rhos apk instalar <arquivo.apk> [nome] | instalar-novos | listar | abrir <id> | remover <id>".into()),
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn id_e_nome_a_partir_do_arquivo() {
        assert_eq!(
            id_de("/x/NewPipe 0.27.apk").as_deref(),
            Some("NewPipe_0.27")
        );
        assert_eq!(
            id_de("org.videolan.vlc.apk").as_deref(),
            Some("org.videolan.vlc")
        );
        assert!(id_de("leia.txt").is_none());
        assert!(id_de("../.apk").is_none());
        assert_eq!(nome_de("org.videolan.vlc"), "Vlc");
        assert_eq!(nome_de("NewPipe"), "NewPipe");
    }

    #[test]
    fn instala_lista_e_recusa_o_que_nao_e_apk() {
        let d = std::env::temp_dir().join(format!("rhos-apk-{}", std::process::id()));
        fs::create_dir_all(&d).unwrap();
        std::env::set_var("RHOS_APKS", d.join("apps"));
        std::env::set_var("RHOS_APPS_CACHE", d.join("cache.tsv"));
        fs::write(d.join("Meu App.apk"), b"PK\x03\x04resto").unwrap();
        fs::write(d.join("falso.apk"), b"nada").unwrap();
        assert_eq!(instalar(&d.join("Meu App.apk"), None).unwrap(), "Meu_App");
        assert!(instalar(&d.join("falso.apk"), None).is_err());
        let v = listar();
        assert_eq!(v, vec![("Meu App".to_string(), "Meu_App".to_string())]);
        gravar_cache(&v);
        assert_eq!(
            fs::read_to_string(d.join("cache.tsv")).unwrap(),
            "Meu App\tMeu_App\n"
        );
        fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn bwrap_isola_e_so_passa_o_necessario() {
        let c = comando_bwrap(
            Path::new("/usr/lib/rhos/atl"),
            Path::new("/a/x.apk"),
            Path::new("/d/x"),
            "/run/user/1000",
            "wayland-0",
        )
        .join(" ");
        assert!(c.starts_with("--ro-bind /usr/lib/rhos/atl /"));
        assert!(c.contains("--bind /d/x /home/app") && c.contains("--ro-bind /a/x.apk /app.apk"));
        assert!(c.contains("--unshare-pid") && c.contains("--die-with-parent"));
        assert!(c.ends_with("android-translation-layer -w 1280 -h 720 /app.apk"));
        assert!(
            !c.contains("/var/home"),
            "a casa do usuário não entra na caixa"
        );
    }
}
