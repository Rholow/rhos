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
/// XDG_RUNTIME_DIR dentro da caixa do ATL.
pub const RUNTIME_CAIXA: &str = "/run/user/1000";

pub fn comando_bwrap(
    atl: &Path,
    apk: &Path,
    dados: &Path,
    runtime: &str,
    wayland: &str,
    cache_art: &Path,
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
        // /sys inteiro, só leitura: a Mesa (libdrm) acha a GPU por /sys/dev/char -> /sys/devices/...
        s("--ro-bind"),
        s("/sys"),
        s("/sys"),
        s("--tmpfs"),
        s("/tmp"),
        // a sessão do usuário (Wayland, PipeWire) sempre no mesmo lugar dentro da caixa: o ponto de montagem
        // já existe nela (preparar-caixa), seja qual for o XDG_RUNTIME_DIR de fora
        s("--bind"),
        s(runtime),
        s(RUNTIME_CAIXA),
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
        // cache do ART (a base do Android compilada na 1ª abertura, ~1 min no Switch) dividido entre os apps
        s("--bind"),
        p(cache_art),
        s("/home/app/.cache/art"),
        s("--ro-bind"),
        // a pasta dos APKs em /data/app, como no Android: com um caminho curto (/app.apk, 8 letras) o ATL
        // caía num std::out_of_range ao comparar o fim do caminho (teste no PC, 20/11/2026)
        p(apk.parent().unwrap_or(Path::new("/"))),
        s("/data/app"),
        s("--setenv"),
        s("HOME"),
        s("/home/app"),
        s("--setenv"),
        s("XDG_RUNTIME_DIR"),
        s(RUNTIME_CAIXA),
        s("--setenv"),
        s("WAYLAND_DISPLAY"),
        s(wayland),
        s("--setenv"),
        s("GDK_BACKEND"),
        s("wayland"),
        // dados do app para o ATL (sem isto ele tenta criar ~/.local/share/... sem os pais e desiste)
        // console: app em tela cheia e sem barra de janela (opções do próprio ATL)
        s("--setenv"),
        s("ATL_FORCE_FULLSCREEN"),
        s("1"),
        s("--setenv"),
        s("ATL_DISABLE_WINDOW_DECORATIONS"),
        s("1"),
        s("--setenv"),
        s("ANDROID_APP_DATA_DIR"),
        s("/home/app/android"),
        s("--unshare-pid"),
        s("--unshare-ipc"),
        s("--die-with-parent"),
        s("--new-session"),
        s("/usr/bin/android-translation-layer"),
        s("-w"),
        s("1280"),
        s("-h"),
        s("720"),
        format!(
            "/data/app/{}",
            apk.file_name()
                .map(|n| n.to_string_lossy().into_owned())
                .unwrap_or_default()
        ),
    ]
}

/// Pontos de montagem que o bwrap cria dentro da caixa: (destino, é arquivo). Saem do próprio
/// `comando_bwrap`, então a lista nunca se desencontra dele.
pub fn pontos_de_montagem() -> Vec<(String, bool)> {
    let a = comando_bwrap(
        Path::new("/caixa"),
        Path::new("/apks/app.apk"),
        Path::new("/dados"),
        "/run/user/1000",
        "wayland-0",
        Path::new("/cache-art"),
    );
    let mut v: Vec<(String, bool)> = vec![];
    let mut i = 0;
    while i < a.len() {
        let (destino, pula) = match a[i].as_str() {
            "--ro-bind" | "--bind" | "--dev-bind" | "--ro-bind-try" | "--bind-try"
            | "--dev-bind-try" => (a.get(i + 2).cloned(), 3),
            "--dev" | "--proc" | "--tmpfs" => (a.get(i + 1).cloned(), 2),
            "--setenv" => (None, 3),
            _ => (None, 1),
        };
        if let Some(d) = destino.filter(|d| d != "/") {
            // arquivos ligados um a um: o APK e os de /etc (resolv.conf, localtime)
            let arquivo = d.ends_with(".apk") || d.starts_with("/etc/");
            if !v.iter().any(|(x, _)| *x == d) {
                v.push((d, arquivo));
            }
        }
        i += pula;
    }
    v
}

/// rhos apk preparar-caixa <raiz>: cria na caixa do ATL os pontos de montagem do bwrap. No aparelho a caixa
/// é só leitura (ostree): sem isto o bwrap não consegue criar /sys/dev/char e o app nem abre (1º teste da
/// v8: "Can't mkdir parents for /sys/dev/char: Read-only file system"). Roda no build da imagem.
pub fn preparar_caixa(raiz: &Path) -> Result<usize, String> {
    if !raiz.join("usr/bin/android-translation-layer").exists() {
        return Err(format!("{} não é a caixa do ATL", raiz.display()));
    }
    let pontos = pontos_de_montagem();
    for (d, arquivo) in &pontos {
        let p = raiz.join(d.trim_start_matches('/'));
        // link (ex.: /etc/localtime do Alpine) no lugar do ponto: o bind seguiria o link para fora
        if p.symlink_metadata()
            .is_ok_and(|m| m.file_type().is_symlink())
        {
            fs::remove_file(&p).map_err(|e| format!("{}: {e}", p.display()))?;
        }
        if *arquivo {
            if let Some(pai) = p.parent() {
                fs::create_dir_all(pai).map_err(|e| format!("{}: {e}", pai.display()))?;
            }
            if !p.exists() {
                fs::write(&p, b"").map_err(|e| format!("{}: {e}", p.display()))?;
            }
        } else {
            fs::create_dir_all(&p).map_err(|e| format!("{}: {e}", p.display()))?;
        }
    }
    // o usuário do console (uid 1000) dentro da caixa: sem ele o ART cai no getpwuid ao iniciar o System
    for (arq, linha) in [
        ("etc/passwd", "app:x:1000:1000:app:/home/app:/bin/sh"),
        ("etc/group", "app:x:1000:"),
    ] {
        let p = raiz.join(arq);
        let atual = fs::read_to_string(&p).unwrap_or_default();
        if !atual.lines().any(|l| l.split(':').nth(2) == Some("1000")) {
            let mut novo = atual;
            if !novo.is_empty() && !novo.ends_with('\n') {
                novo.push('\n');
            }
            novo.push_str(linha);
            novo.push('\n');
            fs::write(&p, novo).map_err(|e| format!("{}: {e}", p.display()))?;
        }
    }
    Ok(pontos.len())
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
    fs::create_dir_all(dados.join("android")).map_err(|e| e.to_string())?;
    let runtime = std::env::var("XDG_RUNTIME_DIR").unwrap_or_else(|_| "/run/user/1000".into());
    let wayland = std::env::var("WAYLAND_DISPLAY").unwrap_or_else(|_| "wayland-0".into());
    let cache_art = casa().join(".cache/rhos/art");
    fs::create_dir_all(&cache_art).map_err(|e| e.to_string())?;
    let args = comando_bwrap(&atl, &apk, &dados, &runtime, &wayland, &cache_art);
    // padrão: a caixa em Rust (rhos caixa). Se ela não montar (o app nem começou), cai sozinha no
    // bubblewrap, que vem na imagem; RHOS_CAIXA=bwrap usa o bubblewrap direto.
    if std::env::var("RHOS_CAIXA").as_deref() != Ok("bwrap") {
        eprintln!("rhos-apk: abrindo {id}");
        let caixa = crate::caixa::ler(&args)?;
        match crate::caixa::executar(&caixa) {
            Ok(nunca) => match nunca {},
            Err(e) => eprintln!("rhos-apk: a caixa em Rust não montou ({e}); usando o bubblewrap"),
        }
    }
    let bwrap = std::env::var("RHOS_BWRAP").unwrap_or_else(|_| "bwrap".into());
    eprintln!("rhos-apk: abrindo {id} (bubblewrap)");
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
        ["preparar-caixa", raiz] => preparar_caixa(Path::new(raiz)).map(|n| {
            println!("rhos-apk: caixa pronta ({n} pontos de montagem)");
        }),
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
        _ => Err("uso: rhos apk instalar <arquivo.apk> [nome] | instalar-novos | listar | abrir <id> | remover <id> | preparar-caixa <raiz>".into()),
    }
}

#[cfg(test)]
mod testes_caixa {
    use super::*;

    #[test]
    fn caixa_tem_todos_os_pontos_de_montagem() {
        let d = std::env::temp_dir().join(format!("rhos-caixa-{}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        assert!(preparar_caixa(&d).is_err(), "pasta sem o ATL não é caixa");
        fs::create_dir_all(d.join("usr/bin")).unwrap();
        fs::write(d.join("usr/bin/android-translation-layer"), b"").unwrap();
        fs::create_dir_all(d.join("etc")).unwrap();
        std::os::unix::fs::symlink("/usr/share/zoneinfo/UTC", d.join("etc/localtime")).unwrap();
        let n = preparar_caixa(&d).unwrap();
        let pontos = pontos_de_montagem();
        assert_eq!(n, pontos.len());
        for alvo in [
            "/sys",
            "/dev",
            "/proc",
            "/tmp",
            "/run/user/1000",
            "/home/app",
            "/data/app",
            "/etc/resolv.conf",
        ] {
            assert!(pontos.iter().any(|(p, _)| p == alvo), "{alvo} na lista");
        }
        for (p, arquivo) in &pontos {
            let m = fs::symlink_metadata(d.join(p.trim_start_matches('/'))).unwrap();
            assert_eq!(m.is_file(), *arquivo, "{p}");
            assert!(!m.file_type().is_symlink(), "{p}");
        }
        assert!(fs::read_to_string(d.join("etc/passwd"))
            .unwrap()
            .contains(":1000:1000:"));
        assert!(preparar_caixa(&d).is_ok(), "rodar de novo não quebra");
        assert_eq!(
            fs::read_to_string(d.join("etc/passwd"))
                .unwrap()
                .matches(":1000:")
                .count(),
            1,
            "não repete o usuário"
        );
        fs::remove_dir_all(&d).unwrap();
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
            Path::new("/c/art"),
        )
        .join(" ");
        assert!(c.contains("--bind /c/art /home/app/.cache/art"));
        assert!(c.contains("ATL_FORCE_FULLSCREEN 1"));
        assert!(c.starts_with("--ro-bind /usr/lib/rhos/atl /"));
        assert!(c.contains("--bind /d/x /home/app") && c.contains("--ro-bind /a /data/app"));
        assert!(c.contains("--unshare-pid") && c.contains("--die-with-parent"));
        assert!(c.ends_with("android-translation-layer -w 1280 -h 720 /data/app/x.apk"));
        assert!(
            !c.contains("/var/home"),
            "a casa do usuário não entra na caixa"
        );
    }
}
