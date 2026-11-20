//! Arquivos que já vêm DENTRO da imagem (pedido do dono, 20/11/2026: "tudo já pronto", sem baixar no
//! 1º boot). O image/build.sh baixa no PC, com os mesmos hashes do código, e põe em /usr/share/rhos/pre:
//!
//!   pre/steam/<pacote>.zip...   os 43 pacotes do cliente Steam ARM64 1776387948 (lista da Valve)
//!   pre/proton/<arquivo>        Proton ARM64 A57, VKD3D-Proton e DXVK-Sarek
//!   /usr/share/waydroid-extra/images/{system,vendor}.img   Android já extraído (pasta padrão do Waydroid)
//!
//! Quem instala (steam-cliente, proton) olha aqui antes de ir à internet e confere o hash do mesmo jeito:
//! arquivo da imagem que não confere é ignorado e o download normal acontece.
//! Testes: RHOS_PRE troca /usr/share/rhos/pre.

use std::path::PathBuf;

pub fn dir() -> PathBuf {
    PathBuf::from(std::env::var("RHOS_PRE").unwrap_or_else(|_| "/usr/share/rhos/pre".into()))
}

/// Caminho do arquivo `nome` do grupo, se existir (nome sem barra nem "..").
pub fn arquivo(grupo: &str, nome: &str) -> Option<PathBuf> {
    if nome.is_empty() || nome.contains('/') || nome.contains("..") {
        return None;
    }
    let p = dir().join(grupo).join(nome);
    p.is_file().then_some(p)
}

/// Nome do arquivo no fim de uma URL ("https://x/y/z.tar.zst" → "z.tar.zst").
pub fn nome_da_url(url: &str) -> &str {
    url.rsplit('/').next().unwrap_or("")
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn so_nomes_simples() {
        assert_eq!(
            nome_da_url("https://github.com/a/b/v1/p.tar.zst"),
            "p.tar.zst"
        );
        assert!(arquivo("steam", "../etc/passwd").is_none());
        assert!(arquivo("steam", "a/b").is_none());
        assert!(arquivo("steam", "").is_none());
    }
}
