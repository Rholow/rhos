//! rhos-ui: interface console do RhOS (regra 7: abas, painel rápido no Y, LR/A/B e toque).
//!
//!   rhos-ui                     janela Wayland em tela cheia (sob o cage, pela rhos-sessao)
//!   rhos-ui --captura <pasta>   desenha cada aba (e o painel) em PNG, sem Wayland: conferência no PC
//!
//! RHOS_UI_SECO=1 não executa as ações (só registra); RHOS_UI_FONTE troca a fonte.

// chunks_exact(4) com tamanho constante: mais claro que as_chunks para pixels e vale no Rust 1.85
#![allow(clippy::chunks_exact_to_as_chunks)]

mod appinfo;
mod bt;
mod capas;
mod estado;
mod janela;
mod login_steam;
mod loja;
mod pad;
mod primeiro;
mod sistema;
mod som;
mod steam;
mod tela;
mod tela_primeiro;

use std::process::ExitCode;

fn captura(pasta: &str) -> Result<(), String> {
    std::fs::create_dir_all(pasta).map_err(|e| format!("{pasta}: {e}"))?;
    let mut t = tela::Tela::nova()?;
    let st = tela::Status {
        hora: "12:34".into(),
        bateria: Some((76, false)),
        aviso: Some("Baixando a Steam (1/4)".into()),
    };
    for (i, nome) in estado::ABAS.iter().enumerate() {
        let mut e = estado::Estado {
            aba: i,
            ..Default::default()
        };
        t.desenhar(&mut e, &st);
        let arq = format!(
            "{pasta}/{i}-{}.png",
            nome.to_lowercase()
                .replace('ç', "c")
                .replace('õ', "o")
                .replace('í', "i")
        );
        t.pix.save_png(&arq).map_err(|e| format!("{arq}: {e}"))?;
    }
    let mut e = estado::Estado {
        painel: true,
        ..Default::default()
    };
    t.desenhar(&mut e, &st);
    t.pix
        .save_png(format!("{pasta}/painel.png"))
        .map_err(|e| e.to_string())?;
    let mut e = estado::Estado::default();
    t.desenhar(&mut e, &st);
    t.indicador_volume(Some(45));
    t.pix
        .save_png(format!("{pasta}/volume.png"))
        .map_err(|e| e.to_string())?;
    let mut e = estado::Estado {
        aba: estado::ABA_ANDROID,
        apps: vec![
            ("VLC".into(), "org.videolan.vlc".into()),
            ("Spotify".into(), "com.spotify.music".into()),
            ("YouTube".into(), "com.google.android.youtube".into()),
        ],
        ..Default::default()
    };
    t.desenhar(&mut e, &st);
    t.pix
        .save_png(format!("{pasta}/android-com-apps.png"))
        .map_err(|e| e.to_string())?;
    let b = bt::Bt {
        dispositivos: vec![
            bt::Dispositivo {
                mac: "98:B6:E9:00:00:01".into(),
                nome: "Joy-Con (R)".into(),
                pareado: true,
                conectado: true,
            },
            bt::Dispositivo {
                mac: "98:B6:E9:00:00:02".into(),
                nome: "Pro Controller".into(),
                pareado: true,
                conectado: false,
            },
            bt::Dispositivo {
                mac: "11:22:33:44:55:66".into(),
                nome: "Fone JBL".into(),
                pareado: false,
                conectado: false,
            },
        ],
        mensagem: Some("Conectado".into()),
        ..Default::default()
    };
    t.desenhar_bt(&b, &st);
    t.pix
        .save_png(format!("{pasta}/bluetooth.png"))
        .map_err(|e| e.to_string())?;
    captura_primeiro(&mut t, pasta)?;
    println!("rhos-ui: capturas em {pasta}");
    Ok(())
}

/// Telas da primeira inicialização, na ordem em que aparecem (dados de exemplo).
fn captura_primeiro(t: &mut tela::Tela, pasta: &str) -> Result<(), String> {
    use estado::Entrada as E;
    use primeiro::{Preparo, Primeiro, RedeVista, Resposta};
    let st = tela::Status {
        hora: "12:34".into(),
        bateria: None,
        aviso: None,
    };
    let salvar = |t: &mut tela::Tela, p: &Primeiro, nome: &str| {
        t.desenhar_primeiro(p, &st);
        let arq = format!("{pasta}/primeiro-{nome}.png");
        t.pix.save_png(&arq).map_err(|e| format!("{arq}: {e}"))
    };
    let mut p = Primeiro::default();
    salvar(t, &p, "1-boas-vindas")?;
    p.entrada(E::A);
    salvar(t, &p, "2-procurando")?;
    let r = |s: &str, sinal, segura| RedeVista {
        ssid: s.into(),
        sinal,
        segura,
        em_uso: false,
    };
    p.resposta(Resposta::Redes(Ok(vec![
        r("Minha casa", 86, true),
        r("Minha casa 5G", 64, true),
        r("Vizinho", 41, true),
        r("Cafe aberto", 22, false),
    ])));
    p.entrada(E::Baixo);
    salvar(t, &p, "3-redes")?;
    p.entrada(E::Cima);
    p.entrada(E::A);
    for c in "minhasenha".chars() {
        p.entrada(E::Caractere(c));
    }
    p.entrada(E::Baixo);
    p.entrada(E::Baixo);
    p.entrada(E::Direita);
    salvar(t, &p, "4-senha")?;
    p.entrada(E::Mais);
    salvar(t, &p, "5-conectando")?;
    p.resposta(Resposta::Conexao(Err("Senha incorreta".into())));
    salvar(t, &p, "6-erro")?;
    p.entrada(E::A);
    for c in "senhacerta".chars() {
        p.entrada(E::Caractere(c));
    }
    p.entrada(E::Mais);
    p.resposta(Resposta::Conexao(Ok(())));
    p.preparo = Preparo {
        feitas: vec![true, false, false],
        linha: Some("Baixando o Proton (jogos de Windows) (2/4)".into()),
        tudo: false,
        progresso: vec![None, Some(37), None],
    };
    salvar(t, &p, "7-atualizando")?;
    p.preparo = Preparo {
        feitas: vec![true, true, false],
        linha: Some("Sem internet para terminar: camadas (tenta de novo sozinho)".into()),
        tudo: false,
        progresso: vec![],
    };
    salvar(t, &p, "8-atualizando-falhou")?;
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
