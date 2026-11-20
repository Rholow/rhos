//! rhos-ui: interface console do RhOS (regra 7: abas, painel rápido no Y, LR/A/B e toque).
//!
//!   rhos-ui                     janela Wayland em tela cheia (sob o cage, pela rhos-sessao)
//!   rhos-ui --captura <pasta>   desenha cada aba (e o painel) em PNG, sem Wayland: conferência no PC
//!
//! RHOS_UI_SECO=1 não executa as ações (só registra); RHOS_UI_FONTE troca a fonte.

// chunks_exact(4) com tamanho constante: mais claro que as_chunks para pixels e vale no Rust 1.85
#![allow(clippy::chunks_exact_to_as_chunks)]

mod estado;
mod janela;
mod pad;
mod sistema;
mod tela;

use std::process::ExitCode;

fn captura(pasta: &str) -> Result<(), String> {
    std::fs::create_dir_all(pasta).map_err(|e| format!("{pasta}: {e}"))?;
    let mut t = tela::Tela::nova()?;
    let st = tela::Status { hora: "12:34".into(), bateria: Some((76, false)), aviso: Some("Baixando a Steam (1/4)".into()) };
    for (i, nome) in estado::ABAS.iter().enumerate() {
        let mut e = estado::Estado { aba: i, ..Default::default() };
        t.desenhar(&mut e, &st);
        let arq = format!("{pasta}/{i}-{}.png", nome.to_lowercase().replace('ç', "c").replace('õ', "o").replace('í', "i"));
        t.pix.save_png(&arq).map_err(|e| format!("{arq}: {e}"))?;
    }
    let mut e = estado::Estado { painel: true, ..Default::default() };
    t.desenhar(&mut e, &st);
    t.pix.save_png(format!("{pasta}/painel.png")).map_err(|e| e.to_string())?;
    println!("rhos-ui: capturas em {pasta}");
    Ok(())
}

fn main() -> ExitCode {
    let a: Vec<String> = std::env::args().skip(1).collect();
    let r = match a.iter().map(String::as_str).collect::<Vec<_>>().as_slice() {
        ["--captura", pasta] => captura(pasta),
        [] => janela::rodar(),
        _ => {
            eprintln!("uso: rhos-ui [--captura <pasta>]");
            return ExitCode::from(2);
        }
    };
    match r {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("rhos-ui: {e}");
            ExitCode::FAILURE
        }
    }
}
