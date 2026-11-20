//! rhos proton baixar|baixar-proton-a57|baixar-ge|aplicar|restaurar|estado: camadas DXVK-Sarek 1.14.1 e
//! VKD3D-Proton 2.3.1 no Proton (trilha A, Vulkan 1.2) e a correção de vértices no win32u.so; na trilha B
//! (NVK, Vulkan 1.3) "original" devolve o DXVK/VKD3D do próprio Proton. Porta de rhos-proton-camadas.
//! Links nas pastas x86_64-windows, i386-windows e (se houver) aarch64-windows; backup único do original
//! em files/.rhos-original (nunca sobrescrito); restaurar volta tudo bit a bit.
//! Download: curl do sistema + SHA-256/512 conferido; extração: tar do sistema.
//! Testes: RHOS_CAMADAS troca /var/lib/rhos/camadas.

use sha2::{Digest, Sha256, Sha512};
use std::fs;
use std::io::Read;
use std::os::unix::fs::symlink;
use std::path::{Path, PathBuf};
use std::process::Command;

const VKD3D: (&str, &str) = (
    "https://github.com/HansKristian-Work/vkd3d-proton/releases/download/v2.3.1/vkd3d-proton-2.3.1.tar.zst",
    "cc16085c2f9a579eb5a6f5caf99837d2f78606fd078dfab487f121bd1d14cc93",
);
const SAREK: (&str, &str) = (
    "https://github.com/pythonlover02/DXVK-Sarek/releases/download/v1.14.1/dxvk-sarek-1.14.1.tar.gz",
    "07a6d5d889e9810ce856511e853cd72d2f547ec12c0dc5d7049b32e4bfa05c25",
);
const PA57: (&str, &str) = (
    "https://github.com/Azkali/proton-arm64-a57/releases/download/11.0-1-beta5-v80-standalone1/Proton11-ARM64-A57-v80.tar.zst",
    "f0bc2ea29f792b25724786c6be27967ea23b82e3a1779245550b43fda0dda9dc",
);
// GE-Proton: SHA-512 publicado pelo próprio projeto (GE-Proton11-12-x86_64.sha512sum)
const GE: (&str, &str) = (
    "https://github.com/GloriousEggroll/proton-ge-custom/releases/download/GE-Proton11-12/GE-Proton11-12-x86_64.tar.gz",
    "2e37447902529c9fc39138dc0b3f24aed3513b59a190b825e6b4a668e49e2033bdf6b8a7998e8686e067bbb3f61f3a6633e2408f0cc96f6dad983bd18e2db31e",
);
const EXT: &[u8] = b"VK_EXT_external_memory_host";
const EXT_OFF: &[u8] = b"VK_EXT_external_memory_Xost"; // mesmo tamanho: a extensão some da lista
const WIN32U: [&str; 3] = [
    "lib/wine/i386-unix/win32u.so",
    "lib/wine/x86_64-unix/win32u.so",
    "lib/wine/aarch64-unix/win32u.so",
];

fn log(m: &str) {
    eprintln!("rhos-proton-camadas: {m}");
}

fn camadas() -> PathBuf {
    PathBuf::from(std::env::var("RHOS_CAMADAS").unwrap_or_else(|_| "/var/lib/rhos/camadas".into()))
}

fn hash(p: &Path, longo: bool) -> std::io::Result<String> {
    let mut f = fs::File::open(p)?;
    let mut buf = vec![0u8; 1 << 20];
    let mut h256 = Sha256::new();
    let mut h512 = Sha512::new();
    loop {
        let n = f.read(&mut buf)?;
        if n == 0 {
            break;
        }
        if longo {
            h512.update(&buf[..n]);
        } else {
            h256.update(&buf[..n]);
        }
    }
    let b: Vec<u8> = if longo {
        h512.finalize().to_vec()
    } else {
        h256.finalize().to_vec()
    };
    Ok(b.iter().map(|x| format!("{x:02x}")).collect())
}

/// Arquivo conferido de `url`: o que veio na imagem (/usr/share/rhos/pre/proton) ou baixado em `destino`.
fn baixar_um(url: &str, sha: &str, destino: &Path) -> Result<PathBuf, String> {
    let longo = match sha.len() {
        64 => false,
        128 => true,
        _ => return Err(format!("hash inválido para {url}")),
    };
    if let Some(p) = crate::pre::arquivo("proton", crate::pre::nome_da_url(url)) {
        if hash(&p, longo).ok().as_deref() == Some(sha) {
            log(&format!(
                "{} já veio na imagem",
                crate::pre::nome_da_url(url)
            ));
            return Ok(p);
        }
        log(&format!(
            "{} da imagem não confere; baixando",
            crate::pre::nome_da_url(url)
        ));
    }
    let ok = Command::new("curl")
        .args(["-fsSL", "--proto", "=https", "--retry", "3", "-o"])
        .arg(destino)
        .arg(url)
        .status()
        .map(|s| s.success())
        .unwrap_or(false);
    if !ok {
        let _ = fs::remove_file(destino);
        return Err(format!("falha ao baixar {url}"));
    }
    if hash(destino, longo).map_err(|e| e.to_string())? != sha {
        let _ = fs::remove_file(destino);
        return Err(format!("hash não confere: {url}"));
    }
    Ok(destino.to_path_buf())
}

/// Baixa e confere no PC tudo o que vai dentro da imagem (image/build.sh), com o nome do fim da URL.
fn pre(dir: &Path) -> Result<(), String> {
    fs::create_dir_all(dir).map_err(|e| e.to_string())?;
    for (url, sha) in [PA57, VKD3D, SAREK] {
        let alvo = dir.join(crate::pre::nome_da_url(url));
        let longo = sha.len() == 128;
        if hash(&alvo, longo).ok().as_deref() == Some(sha) {
            continue;
        }
        let tmp = alvo.with_extension("parcial");
        let veio = baixar_um(url, sha, &tmp)?;
        fs::rename(&veio, &alvo).map_err(|e| e.to_string())?;
    }
    log(&format!(
        "Proton A57, VKD3D e DXVK-Sarek conferidos em {}",
        dir.display()
    ));
    Ok(())
}

fn tar(args: &[&str], arq: &Path, dest: &Path) -> Result<(), String> {
    fs::create_dir_all(dest).map_err(|e| e.to_string())?;
    let ok = Command::new("tar")
        .args(args)
        .arg(arq)
        .arg("-C")
        .arg(dest)
        .status()
        .map(|s| s.success())
        .unwrap_or(false);
    if ok {
        Ok(())
    } else {
        Err(format!("tar falhou em {}", arq.display()))
    }
}

/// tar -x lendo o pacote pelo stdin: a porcentagem dos bytes já passados vai para a tela do preparo.
fn tar_com_progresso(compressao: &str, arq: &Path, dest: &Path) -> Result<(), String> {
    use std::io::{Read, Write};
    fs::create_dir_all(dest).map_err(|e| e.to_string())?;
    let total = fs::metadata(arq).map(|m| m.len()).unwrap_or(0);
    let mut entrada = fs::File::open(arq).map_err(|e| format!("{}: {e}", arq.display()))?;
    let mut filho = Command::new("tar")
        .args([compressao, "-x", "-f", "-", "-C"])
        .arg(dest)
        .stdin(std::process::Stdio::piped())
        .spawn()
        .map_err(|e| format!("tar: {e}"))?;
    let prog = crate::progresso::Progresso::da_etapa();
    let mut buf = vec![0u8; 1 << 20];
    let mut lido = 0u64;
    {
        let mut saida = filho.stdin.take().ok_or("tar sem stdin")?;
        loop {
            let n = entrada.read(&mut buf).map_err(|e| e.to_string())?;
            if n == 0 {
                break;
            }
            if saida.write_all(&buf[..n]).is_err() {
                break; // o tar saiu: o código de saída diz o motivo
            }
            lido += n as u64;
            prog.faixa(0, 99, lido, total);
        }
    }
    let ok = filho.wait().map(|s| s.success()).unwrap_or(false);
    if !ok {
        return Err(format!("tar falhou em {}", arq.display()));
    }
    prog.pct(100);
    Ok(())
}

fn temp() -> Result<PathBuf, String> {
    let d = std::env::temp_dir().join(format!("rhos-proton-{}", std::process::id()));
    fs::create_dir_all(&d).map_err(|e| e.to_string())?;
    Ok(d)
}

fn baixar() -> Result<(), String> {
    let c = camadas();
    let t = temp()?;
    let r = (|| {
        let vk = baixar_um(VKD3D.0, VKD3D.1, &t.join("vkd3d.tar.zst"))?;
        let sk = baixar_um(SAREK.0, SAREK.1, &t.join("sarek.tar.gz"))?;
        let (v, s) = (c.join("vkd3d-2.3.1"), c.join("dxvk-sarek-1.14.1"));
        let _ = fs::remove_dir_all(&v);
        let _ = fs::remove_dir_all(&s);
        tar(&["--zstd", "-x", "--strip-components=1", "-f"], &vk, &v)?;
        crate::progresso::Progresso::da_etapa().pct(50);
        tar(&["-xz", "--strip-components=1", "-f"], &sk, &s)?;
        log(&format!(
            "camadas em {} (VKD3D 2.3.1, DXVK-Sarek 1.14.1)",
            c.display()
        ));
        Ok(())
    })();
    let _ = fs::remove_dir_all(&t);
    r
}

fn destino_padrao(a: Option<&String>) -> PathBuf {
    a.map(PathBuf::from).unwrap_or_else(|| {
        PathBuf::from(std::env::var("HOME").unwrap_or_else(|_| "/root".into()))
            .join(".local/share/Steam/compatibilitytools.d")
    })
}

fn baixar_proton(
    dest: &Path,
    (url, sha): (&str, &str),
    nome: &str,
    pasta_unica: Option<&str>,
) -> Result<(), String> {
    let t = temp()?;
    let arq = t.join(if url.ends_with(".zst") {
        "p.tar.zst"
    } else {
        "p.tar.gz"
    });
    let r = (|| {
        let arq = baixar_um(url, sha, &arq)?;
        let zst = url.ends_with(".zst");
        if let Some(p) = pasta_unica {
            // tudo do pacote tem de estar dentro da pasta esperada (nada espalhado em compatibilitytools.d)
            let o = Command::new("tar")
                .args([if zst { "--zstd" } else { "-z" }, "-tf"])
                .arg(&arq)
                .output()
                .map_err(|e| e.to_string())?;
            if String::from_utf8_lossy(&o.stdout)
                .lines()
                .any(|l| !l.starts_with(&format!("{p}/")))
            {
                return Err(format!("o pacote tem arquivos fora de {p}/"));
            }
        }
        tar_com_progresso(if zst { "--zstd" } else { "-z" }, &arq, dest)?;
        log(&format!("{nome} em {}", dest.display()));
        Ok(())
    })();
    let _ = fs::remove_dir_all(&t);
    r
}

fn files_de(p: &Path) -> Result<PathBuf, String> {
    let f = p.join("files");
    if f.join("lib/wine").is_dir() {
        Ok(f)
    } else {
        Err(format!(
            "não parece um Proton: {} (falta files/lib/wine)",
            p.display()
        ))
    }
}

fn existe(p: &Path) -> bool {
    p.symlink_metadata().is_ok()
}

/// Copia um arquivo ou link como está (link continua link).
fn copiar_como_esta(de: &Path, para: &Path) -> std::io::Result<()> {
    if let Some(d) = para.parent() {
        fs::create_dir_all(d)?;
    }
    let m = de.symlink_metadata()?;
    if m.file_type().is_symlink() {
        symlink(fs::read_link(de)?, para)
    } else {
        fs::copy(de, para).map(|_| ())?;
        fs::set_permissions(para, m.permissions())
    }
}

/// Guarda o original uma única vez (o backup nunca é sobrescrito); arquivo que não existia vira ".ausente".
fn guardar(f: &Path, rel: &str) -> Result<(), String> {
    let orig = f.join(".rhos-original").join(rel);
    let aus = PathBuf::from(format!("{}.ausente", orig.display()));
    if existe(&orig) || existe(&aus) {
        return Ok(());
    }
    if existe(&f.join(rel)) {
        copiar_como_esta(&f.join(rel), &orig).map_err(|e| e.to_string())
    } else {
        if let Some(d) = aus.parent() {
            fs::create_dir_all(d).map_err(|e| e.to_string())?;
        }
        fs::write(&aus, "").map_err(|e| e.to_string())
    }
}

fn ligar(f: &Path, rel: &str, alvo: &Path) -> Result<(), String> {
    guardar(f, rel)?;
    let p = f.join(rel);
    if let Some(d) = p.parent() {
        fs::create_dir_all(d).map_err(|e| e.to_string())?;
    }
    if existe(&p) {
        fs::remove_file(&p).map_err(|e| e.to_string())?;
    }
    symlink(alvo, &p).map_err(|e| e.to_string())
}

fn voltar_arquivo(f: &Path, rel: &str) -> Result<(), String> {
    let o = f.join(".rhos-original").join(rel);
    let aus = PathBuf::from(format!("{}.ausente", o.display()));
    let p = f.join(rel);
    if existe(&aus) {
        let _ = fs::remove_file(&p);
        let _ = fs::remove_file(&aus);
    } else if existe(&o) {
        let _ = fs::remove_file(&p);
        copiar_como_esta(&o, &p).map_err(|e| e.to_string())?;
        let _ = fs::remove_file(&o);
    }
    Ok(())
}

/// Todos os arquivos/links guardados em .rhos-original/<sub>, como caminhos relativos a files/.
fn guardados(f: &Path, sub: &str) -> Vec<String> {
    let base = f.join(".rhos-original");
    let mut v = Vec::new();
    let mut pilha = vec![base.join(sub)];
    while let Some(d) = pilha.pop() {
        let Ok(it) = fs::read_dir(&d) else { continue };
        for e in it.flatten() {
            let p = e.path();
            let ft = match p.symlink_metadata() {
                Ok(m) => m.file_type(),
                Err(_) => continue,
            };
            if ft.is_dir() {
                pilha.push(p);
            } else if let Ok(rel) = p.strip_prefix(&base) {
                let r = rel.to_string_lossy();
                v.push(r.strip_suffix(".ausente").unwrap_or(&r).to_string());
            }
        }
    }
    v
}

fn voltar_dir(f: &Path, sub: &str) -> Result<(), String> {
    for rel in guardados(f, sub) {
        voltar_arquivo(f, &rel)?;
    }
    Ok(())
}

fn trocar_bytes(dados: &mut [u8], de: &[u8], para: &[u8]) -> usize {
    let mut n = 0;
    let mut i = 0;
    while i + de.len() <= dados.len() {
        if &dados[i..i + de.len()] == de {
            dados[i..i + de.len()].copy_from_slice(para);
            n += 1;
            i += de.len();
        } else {
            i += 1;
        }
    }
    n
}

fn contem(dados: &[u8], x: &[u8]) -> bool {
    dados.windows(x.len()).any(|w| w == x)
}

fn aplicar(p: &Path, opts: &[String]) -> Result<(), String> {
    let f = files_de(p)?;
    let (mut vk, mut dx, mut vert) = ("2.3.1".to_string(), "sarek".to_string(), false);
    let mut it = opts.iter();
    while let Some(o) = it.next() {
        match o.as_str() {
            "--vkd3d" => vk = it.next().cloned().unwrap_or_default(),
            "--dxvk" => dx = it.next().cloned().unwrap_or_default(),
            "--correcao-vertices" => vert = true,
            x => return Err(format!("opção desconhecida: {x}")),
        }
    }
    if vk != "2.3.1" && vk != "original" {
        return Err("--vkd3d: use 2.3.1 ou original".into());
    }
    if dx != "sarek" && dx != "original" {
        return Err("--dxvk: use sarek ou original".into());
    }
    let c = camadas();
    if dx == "sarek" {
        let s = c.join("dxvk-sarek-1.14.1/build");
        if !s.join("x64").is_dir() {
            return Err("DXVK-Sarek não baixado (rode: rhos-proton-camadas baixar)".into());
        }
        for (fonte, alvo) in [
            ("x64", "x86_64-windows"),
            ("x64", "aarch64-windows"),
            ("x32", "i386-windows"),
        ] {
            if alvo == "aarch64-windows" && !f.join(format!("lib/wine/dxvk/{alvo}")).is_dir() {
                continue;
            }
            let mut dlls: Vec<PathBuf> = fs::read_dir(s.join(fonte))
                .map_err(|e| e.to_string())?
                .flatten()
                .map(|e| e.path())
                .filter(|p| p.extension().is_some_and(|x| x == "dll"))
                .collect();
            dlls.sort();
            for d in dlls {
                let nome = d
                    .file_name()
                    .map(|n| n.to_string_lossy().into_owned())
                    .unwrap_or_default();
                ligar(&f, &format!("lib/wine/dxvk/{alvo}/{nome}"), &d)?;
            }
        }
        log("DXVK-Sarek 1.14.1 aplicado (x86_64, i386 e, se houver, aarch64-windows)");
    } else {
        voltar_dir(&f, "lib/wine/dxvk")?;
        log("DXVK original");
    }
    if vk == "2.3.1" {
        let v = c.join("vkd3d-2.3.1");
        if !v.join("x64/d3d12.dll").is_file() {
            return Err("VKD3D 2.3.1 não baixado (rode: rhos-proton-camadas baixar)".into());
        }
        let mut pares = vec![("x86_64-windows", "x64"), ("i386-windows", "x86")];
        if f.join("lib/wine/vkd3d-proton/aarch64-windows").is_dir() {
            pares.push(("aarch64-windows", "x64"));
        }
        for (alvo, fonte) in pares {
            for nome in ["d3d12.dll", "d3d12core.dll"] {
                ligar(
                    &f,
                    &format!("lib/wine/vkd3d-proton/{alvo}/{nome}"),
                    &v.join(fonte).join("d3d12.dll"),
                )?;
            }
        }
        log("VKD3D-Proton 2.3.1 aplicado (x86_64, i386 e, se houver, aarch64-windows)");
    } else {
        voltar_dir(&f, "lib/wine/vkd3d-proton")?;
        log("VKD3D original");
    }
    for w in WIN32U {
        let p = f.join(w);
        if !p.is_file() {
            continue;
        }
        if vert {
            let mut dados = fs::read(&p).map_err(|e| e.to_string())?;
            if contem(&dados, EXT) {
                guardar(&f, w)?;
                trocar_bytes(&mut dados, EXT, EXT_OFF);
                // o win32u.so do Proton é somente leitura: grava ao lado e troca (como o sed -i),
                // mantendo as permissões originais
                let modo = fs::metadata(&p).map_err(|e| e.to_string())?.permissions();
                let tmp = p.with_extension("so.rhos-tmp");
                fs::write(&tmp, &dados).map_err(|e| e.to_string())?;
                fs::set_permissions(&tmp, modo).map_err(|e| e.to_string())?;
                fs::rename(&tmp, &p).map_err(|e| e.to_string())?;
                log(&format!("correção de vértices aplicada em {w}"));
            }
        } else if existe(&f.join(".rhos-original").join(w)) {
            // o jogo anterior pediu a correção e este não: volta o original (a escolha é por jogo)
            voltar_arquivo(&f, w)?;
            log(&format!("correção de vértices desfeita em {w}"));
        }
    }
    let _ = fs::create_dir_all(f.join(".rhos-original"));
    Ok(())
}

fn restaurar(p: &Path) -> Result<(), String> {
    let f = files_de(p)?;
    if !f.join(".rhos-original").is_dir() {
        log("nada a restaurar");
        return Ok(());
    }
    voltar_dir(&f, "lib")?;
    fs::remove_dir_all(f.join(".rhos-original")).map_err(|e| e.to_string())?;
    log("Proton restaurado ao original");
    Ok(())
}

fn estado(p: &Path) -> Result<(), String> {
    let f = files_de(p)?;
    for x in [
        "dxvk/x86_64-windows/d3d11.dll",
        "dxvk/aarch64-windows/d3d11.dll",
        "vkd3d-proton/x86_64-windows/d3d12.dll",
        "vkd3d-proton/aarch64-windows/d3d12.dll",
        "vkd3d-proton/x86_64-windows/d3d12core.dll",
    ] {
        let q = f.join("lib/wine").join(x);
        if !existe(&q) {
            continue;
        }
        match fs::read_link(&q) {
            Ok(alvo) => println!("{x} -> {}", alvo.display()),
            Err(_) => println!("{x}: original"),
        }
    }
    for w in ["i386-unix", "x86_64-unix", "aarch64-unix"] {
        if fs::read(f.join(format!("lib/wine/{w}/win32u.so")))
            .map(|d| contem(&d, EXT_OFF))
            .unwrap_or(false)
        {
            println!("{w}/win32u.so: correção de vértices ATIVA");
        }
    }
    Ok(())
}

pub fn rodar(args: &[String]) -> Result<(), String> {
    let a: Vec<&str> = args.iter().map(String::as_str).collect();
    match a.as_slice() {
        ["baixar"] => baixar(),
        ["pre", d] => pre(Path::new(d)),
        ["baixar-proton-a57", ..] => {
            let d = destino_padrao(args.get(1));
            baixar_proton(&d, PA57, "Proton 11 ARM64 (ARMv8.0/A57)", None)
        }
        ["baixar-ge", ..] => {
            let d = destino_padrao(args.get(1));
            baixar_proton(&d, GE, "GE-Proton 11-12 (x86_64; no A57 roda via Box64/FEX)", Some("GE-Proton11-12-x86_64"))
        }
        ["aplicar", p, ..] => aplicar(Path::new(p), &args[2..]),
        ["restaurar", p] => restaurar(Path::new(p)),
        ["estado", p] => estado(Path::new(p)),
        _ => Err("uso: rhos proton baixar | pre <pasta> | baixar-proton-a57 [dest] | baixar-ge [dest] | aplicar <proton> [--vkd3d 2.3.1|original] [--dxvk sarek|original] [--correcao-vertices] | restaurar <proton> | estado <proton>".into()),
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn troca_de_bytes_mantem_o_tamanho() {
        let mut d = b"abc VK_EXT_external_memory_host xyz VK_EXT_external_memory_host\n".to_vec();
        let n = d.len();
        assert_eq!(trocar_bytes(&mut d, EXT, EXT_OFF), 2);
        assert_eq!(d.len(), n);
        assert!(!contem(&d, EXT) && contem(&d, EXT_OFF));
    }
}
