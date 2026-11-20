//! rhos steam-cliente instalar|estado|conferir: cliente Steam ARM64 FIXADO na build 1776387948 (a última que
//! roda no Cortex-A57; as seguintes usam LSE e dão SIGILL). Porta de services/steam-runtime/rhos-steam-cliente.
//! - 35 pacotes do CDN oficial, cada um conferido por SHA-256 e tamanho (lista do manifesto assinado da Valve)
//!   ANTES de qualquer escrita na pasta da Steam;
//! - zips da Valve: separador "\" misturado com "/" e modo 0666 (MS-DOS): normalizados; ELF/#! = 0755,
//!   o resto 0644; nada sai da pasta da Steam;
//! - atualização bloqueada (steam.cfg BootStrapperInhibitAll) e canal publicbeta fixo.
//!
//! O download usa o curl do sistema (sem TLS embutido no binário).
//! Testes: RHOS_STEAM_CDN (aceita file://), RHOS_STEAM_ROOT, RHOS_CACHE, RHOS_STEAM_LISTA.

use sha2::{Digest, Sha256};
use std::fs;
use std::io::Read;
use std::os::unix::fs::PermissionsExt;
use std::path::{Component, Path, PathBuf};
use std::process::Command;

const BUILD: &str = "1776387948";

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Pacote {
    pub nome: String,
    pub arquivo: String,
    pub sha256: String,
    pub tamanho: u64,
}

pub fn ler_lista(txt: &str) -> Result<Vec<Pacote>, String> {
    let mut v = Vec::new();
    for l in txt
        .lines()
        .map(str::trim)
        .filter(|l| !l.is_empty() && !l.starts_with('#'))
    {
        let c: Vec<&str> = l.split('|').map(str::trim).collect();
        let [nome, arq, sha, tam] = c.as_slice() else {
            return Err(format!("linha inválida na lista: {l}"));
        };
        if sha.len() != 64
            || !sha
                .chars()
                .all(|x| x.is_ascii_hexdigit() && !x.is_ascii_uppercase())
            || !tam.chars().all(|x| x.is_ascii_digit())
            || tam.is_empty()
        {
            return Err(format!("linha inválida na lista: {nome}"));
        }
        if arq.contains('/') || arq.contains("..") {
            return Err(format!("nome de arquivo inválido na lista: {arq}"));
        }
        v.push(Pacote {
            nome: nome.to_string(),
            arquivo: arq.to_string(),
            sha256: sha.to_string(),
            tamanho: tam.parse().map_err(|_| "tamanho inválido")?,
        });
    }
    if v.is_empty() {
        return Err("lista vazia".into());
    }
    Ok(v)
}

fn sha256(p: &Path) -> std::io::Result<String> {
    let mut f = fs::File::open(p)?;
    let mut h = Sha256::new();
    let mut buf = vec![0u8; 1 << 20];
    loop {
        let n = f.read(&mut buf)?;
        if n == 0 {
            break;
        }
        h.update(&buf[..n]);
    }
    Ok(h.finalize().iter().map(|b| format!("{b:02x}")).collect())
}

fn confere(p: &Path, pk: &Pacote) -> bool {
    fs::metadata(p)
        .map(|m| m.len() == pk.tamanho)
        .unwrap_or(false)
        && sha256(p).map(|s| s == pk.sha256).unwrap_or(false)
}

struct Ctx {
    cdn: String,
    teste: bool,
    root: PathBuf,
    cache: PathBuf,
    lista: PathBuf,
}

impl Ctx {
    fn novo() -> Self {
        let home = PathBuf::from(std::env::var("HOME").unwrap_or_else(|_| "/root".into()));
        Self {
            teste: std::env::var_os("RHOS_STEAM_CDN").is_some(),
            cdn: std::env::var("RHOS_STEAM_CDN")
                .unwrap_or_else(|_| "https://client-update.steamstatic.com".into()),
            root: std::env::var_os("RHOS_STEAM_ROOT")
                .map(PathBuf::from)
                .unwrap_or_else(|| home.join(".local/share/Steam")),
            cache: std::env::var_os("RHOS_CACHE")
                .map(PathBuf::from)
                .unwrap_or_else(|| home.join(".cache/rhos/steam-cliente")),
            lista: std::env::var_os("RHOS_STEAM_LISTA")
                .map(PathBuf::from)
                .unwrap_or_else(|| {
                    PathBuf::from(format!("/usr/share/rhos/cliente-steam-{BUILD}.lista"))
                }),
        }
    }

    fn pacotes(&self) -> Result<Vec<Pacote>, String> {
        ler_lista(
            &fs::read_to_string(&self.lista)
                .map_err(|e| format!("{}: {e}", self.lista.display()))?,
        )
    }

    fn baixar(&self, pk: &Pacote) -> Result<PathBuf, String> {
        // já dentro da imagem (/usr/share/rhos/pre/steam): sem internet, conferido do mesmo jeito
        if let Some(p) = crate::pre::arquivo("steam", &pk.arquivo) {
            if confere(&p, pk) {
                return Ok(p);
            }
            eprintln!(
                "rhos-steam-cliente: {} da imagem não confere; baixando",
                pk.arquivo
            );
        }
        let destino = self.cache.join(&pk.arquivo);
        if confere(&destino, pk) {
            return Ok(destino); // já no cache e íntegro
        }
        let url = format!("{}/{}", self.cdn, pk.arquivo);
        if !(url.starts_with("https://") || (self.teste && url.starts_with("file://"))) {
            return Err(format!("URL recusada (só https): {url}"));
        }
        fs::create_dir_all(&self.cache).map_err(|e| e.to_string())?;
        let tmp = destino.with_extension("parcial");
        let protos = if self.teste { "=https,file" } else { "=https" };
        let ok = Command::new("curl")
            .args([
                "-fsSL",
                "--proto",
                protos,
                "--retry",
                "3",
                "--connect-timeout",
                "30",
                "-o",
            ])
            .arg(&tmp)
            .arg(&url)
            .status()
            .map(|s| s.success())
            .unwrap_or(false);
        if !ok || !confere(&tmp, pk) {
            let _ = fs::remove_file(&tmp);
            return Err(format!(
                "download falhou ou SHA-256/tamanho NÃO CONFERE: {}",
                pk.arquivo
            ));
        }
        fs::rename(&tmp, &destino).map_err(|e| e.to_string())?;
        Ok(destino)
    }
}

/// Caminho seguro dentro de `raiz` para um nome de zip da Valve ("\" vira "/"; nada de "..", ":" nem absoluto).
pub fn caminho_seguro(raiz: &Path, nome: &str) -> Result<(PathBuf, bool), String> {
    let n = nome.replace('\\', "/");
    if n.starts_with('/') || n.contains(':') {
        return Err(format!("caminho perigoso: {nome}"));
    }
    let pasta = n.ends_with('/');
    let mut p = raiz.to_path_buf();
    for c in Path::new(&n).components() {
        match c {
            Component::Normal(x) => p.push(x),
            Component::CurDir => {}
            _ => return Err(format!("caminho perigoso: {nome}")),
        }
    }
    Ok((p, pasta))
}

/// Executável = ELF ou script; o modo do zip (0666 de um sistema MS-DOS) não serve.
pub fn modo_para(conteudo: &[u8]) -> u32 {
    if conteudo.starts_with(b"\x7fELF") || conteudo.starts_with(b"#!") {
        0o755
    } else {
        0o644
    }
}

fn extrair(zip_path: &Path, raiz: &Path) -> Result<(), String> {
    let f = fs::File::open(zip_path).map_err(|e| e.to_string())?;
    let mut z = zip::ZipArchive::new(f).map_err(|e| format!("{}: {e}", zip_path.display()))?;
    // confere TODOS os nomes antes de escrever qualquer coisa
    let mut itens = Vec::new();
    for i in 0..z.len() {
        let nome = z
            .by_index_raw(i)
            .map_err(|e| e.to_string())?
            .name()
            .to_string();
        let (p, pasta) =
            caminho_seguro(raiz, &nome).map_err(|e| format!("{} em {}", e, zip_path.display()))?;
        itens.push((i, p, pasta));
    }
    for (i, p, pasta) in itens {
        if pasta {
            fs::create_dir_all(&p).map_err(|e| e.to_string())?;
            continue;
        }
        if let Some(d) = p.parent() {
            fs::create_dir_all(d).map_err(|e| e.to_string())?;
        }
        let mut dados = Vec::new();
        z.by_index(i)
            .map_err(|e| e.to_string())?
            .read_to_end(&mut dados)
            .map_err(|e| e.to_string())?;
        let tmp = p.with_extension("rhos-tmp");
        fs::write(&tmp, &dados).map_err(|e| e.to_string())?;
        fs::set_permissions(&tmp, fs::Permissions::from_mode(modo_para(&dados)))
            .map_err(|e| e.to_string())?;
        fs::rename(&tmp, &p).map_err(|e| e.to_string())?;
    }
    Ok(())
}

fn bloquear_atualizacao(root: &Path) -> Result<(), String> {
    let pk = root.join("package");
    fs::create_dir_all(&pk).map_err(|e| e.to_string())?;
    fs::write(root.join("steam.cfg"), "# RhOS: build 1776387948 fixada (as seguintes dão SIGILL no Cortex-A57)\nBootStrapperInhibitAll=enable\n").map_err(|e| e.to_string())?;
    let beta = pk.join("beta");
    if beta.exists() {
        let _ = fs::set_permissions(&beta, fs::Permissions::from_mode(0o644));
    }
    fs::write(&beta, "publicbeta\n").map_err(|e| e.to_string())?;
    fs::set_permissions(&beta, fs::Permissions::from_mode(0o444)).map_err(|e| e.to_string())?;
    fs::write(pk.join("rhos-build"), format!("{BUILD}\n")).map_err(|e| e.to_string())
}

fn instalar(c: &Ctx) -> Result<(), String> {
    let lista = c.pacotes()?;
    let prog = crate::progresso::Progresso::da_etapa();
    let n = lista.len() as u64;
    // 1) baixa e confere TUDO antes de escrever na pasta da Steam (0..50% na tela)
    let mut zips = Vec::new();
    for (i, p) in lista.iter().enumerate() {
        zips.push(c.baixar(p)?);
        prog.faixa(0, 50, i as u64 + 1, n);
    }
    fs::create_dir_all(&c.root).map_err(|e| e.to_string())?;
    // 2) extrai (50..100%)
    for (i, z) in zips.iter().enumerate() {
        extrair(z, &c.root)?;
        prog.faixa(50, 100, i as u64 + 1, n);
    }
    let entrada = c.root.join("steamrtarm64/steam");
    let exec = fs::metadata(&entrada)
        .map(|m| m.is_file() && m.permissions().mode() & 0o111 != 0)
        .unwrap_or(false);
    if !exec {
        return Err(format!(
            "instalação incompleta: {} não existe ou não é executável",
            entrada.display()
        ));
    }
    bloquear_atualizacao(&c.root)?;
    eprintln!("rhos-steam-cliente: cliente Steam {BUILD} instalado em {} ({} pacotes conferidos); atualização bloqueada", c.root.display(), lista.len());
    Ok(())
}

pub fn rodar(args: &[String]) -> Result<(), String> {
    let c = Ctx::novo();
    match args.first().map(String::as_str) {
        Some("instalar") => instalar(&c),
        // só baixa e confere no cache (RHOS_CACHE): o image/build.sh usa no PC para pôr na imagem
        Some("baixar") => {
            let lista = c.pacotes()?;
            for p in &lista {
                c.baixar(p)?;
            }
            println!(
                "rhos-steam-cliente: {} pacotes conferidos em {}",
                lista.len(),
                c.cache.display()
            );
            Ok(())
        }
        Some("estado") => {
            let b = fs::read_to_string(c.root.join("package/rhos-build"))
                .map(|s| s.trim().to_string())
                .unwrap_or_else(|_| "não instalada pelo RhOS".into());
            println!("build: {b}");
            let bloq = fs::read_to_string(c.root.join("steam.cfg"))
                .map(|s| s.contains("BootStrapperInhibitAll=enable"))
                .unwrap_or(false);
            println!(
                "atualização bloqueada: {}",
                if bloq {
                    "sim"
                } else {
                    "NÃO (o cliente pode pular para uma build que dá SIGILL)"
                }
            );
            if bloq {
                Ok(())
            } else {
                Err("atualização não bloqueada".into())
            }
        }
        Some("conferir") => {
            let ruins = c
                .pacotes()?
                .iter()
                .filter(|p| !confere(&c.cache.join(&p.arquivo), p))
                .inspect(|p| println!("falta ou difere: {}", p.arquivo))
                .count();
            println!(
                "{}: cache em {}",
                if ruins == 0 { "ok" } else { "incompleto" },
                c.cache.display()
            );
            if ruins == 0 {
                Ok(())
            } else {
                Err(format!("{ruins} pacote(s) faltando"))
            }
        }
        _ => Err("uso: rhos steam-cliente instalar | baixar | estado | conferir".into()),
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn caminho_seguro_normaliza_e_recusa() {
        let r = Path::new("/s");
        assert_eq!(
            caminho_seguro(r, "steamrtarm64\\libs\\libcurl.so").unwrap(),
            (PathBuf::from("/s/steamrtarm64/libs/libcurl.so"), false)
        );
        assert_eq!(
            caminho_seguro(r, "steamrtarm64\\libs/").unwrap(),
            (PathBuf::from("/s/steamrtarm64/libs"), true)
        );
        for mau in [
            "../fora",
            "a/../../b",
            "/etc/passwd",
            "c:\\x",
            "a\\..\\..\\b",
        ] {
            assert!(caminho_seguro(r, mau).is_err(), "{mau}");
        }
    }

    #[test]
    fn modo_pelo_conteudo() {
        assert_eq!(modo_para(b"\x7fELF...."), 0o755);
        assert_eq!(modo_para(b"#!/bin/sh"), 0o755);
        assert_eq!(modo_para(b"2026"), 0o644);
    }

    #[test]
    fn lista_valida_e_invalida() {
        let ok = format!(
            "# x\nsteam | steam_linuxarm64.zip.aaa | {} | 3\n",
            "a".repeat(64)
        );
        assert_eq!(ler_lista(&ok).unwrap().len(), 1);
        assert!(ler_lista(&format!("s | ../x | {} | 3\n", "a".repeat(64))).is_err());
        assert!(ler_lista("s | x | curto | 3\n").is_err());
        assert!(ler_lista("# só comentário\n").is_err());
    }
}
