//! Entrar na Steam pela própria interface (como no modelo antigo): o `rhos-steam login-qr` (SteamKit2) dá a
//! URL do QR, a interface desenha, e o celular (app Steam) aprova. A sessão fica só no aparelho
//! (~/.local/share/rhos/steam/sessao.json, 0600); senha nunca passa por aqui.
//!
//! Botões: B = voltar (cancela); A = tentar de novo depois de um erro. Lógica pura; a janela roda o processo.

use crate::estado::Entrada;

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum FaseLogin {
    Conectando,
    /// URL do QR (muda a cada ~30 s; o rhos-steam avisa e a tela redesenha).
    Qr(String),
    Pronto(String),
    Erro(String),
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum PedidoLogin {
    Iniciar,
    Cancelar,
    /// Login feito: atualizar a biblioteca e fechar.
    Concluir,
    /// O celular aprovou: trazer a biblioteca já (a tela "Pronto" fica até o A).
    Biblioteca,
}

/// Linhas do `rhos-steam login-qr`: "QR <url>" e "OK conta=<nome>".
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum RespostaLogin {
    Qr(String),
    Ok(String),
    Erro(String),
}

pub fn ler_linha(l: &str) -> Option<RespostaLogin> {
    let l = l.trim();
    if let Some(u) = l.strip_prefix("QR ") {
        return u
            .starts_with("https://")
            .then(|| RespostaLogin::Qr(u.to_string()));
    }
    l.strip_prefix("OK conta=")
        .map(|c| RespostaLogin::Ok(c.to_string()))
}

#[derive(Debug, Clone)]
pub struct LoginSteam {
    pub fase: FaseLogin,
}

impl LoginSteam {
    pub fn abrir() -> (Self, Vec<PedidoLogin>) {
        (
            Self {
                fase: FaseLogin::Conectando,
            },
            vec![PedidoLogin::Iniciar],
        )
    }

    pub fn entrada(&mut self, e: Entrada) -> Vec<PedidoLogin> {
        match (&self.fase, e) {
            (FaseLogin::Pronto(_), Entrada::A | Entrada::B) => vec![PedidoLogin::Concluir],
            (_, Entrada::B) => vec![PedidoLogin::Cancelar],
            (FaseLogin::Erro(_), Entrada::A) => {
                self.fase = FaseLogin::Conectando;
                vec![PedidoLogin::Iniciar]
            }
            _ => vec![],
        }
    }

    pub fn resposta(&mut self, r: RespostaLogin) -> Vec<PedidoLogin> {
        match r {
            RespostaLogin::Qr(u) => self.fase = FaseLogin::Qr(u),
            RespostaLogin::Ok(c) => {
                self.fase = FaseLogin::Pronto(c);
                return vec![PedidoLogin::Biblioteca];
            }
            RespostaLogin::Erro(m) if !matches!(self.fase, FaseLogin::Pronto(_)) => {
                self.fase = FaseLogin::Erro(m)
            }
            RespostaLogin::Erro(_) => {}
        }
        vec![]
    }
}

/// Mensagem para a tela a partir do stderr do rhos-steam login-qr (nada de pilha de exceção na tela).
pub fn motivo_do_erro(stderr: &[String]) -> String {
    let tudo = stderr.join("\n");
    if tudo.contains("AsyncJobFailed") || tudo.contains("Expired") || tudo.contains("expir") {
        return "O QR expirou. Aperte A para gerar outro.".into();
    }
    stderr
        .iter()
        .map(|l| l.trim())
        .rfind(|l| !l.is_empty() && !l.starts_with("at "))
        .map(|l| l.chars().take(100).collect())
        .unwrap_or_else(|| "A Steam não respondeu. Confira a internet e aperte A.".into())
}

/// Módulos do QR (true = escuro) e o lado, para a tela desenhar.
pub fn modulos_qr(url: &str) -> Option<(usize, Vec<bool>)> {
    let q = qrcode::QrCode::with_error_correction_level(url.as_bytes(), qrcode::EcLevel::M).ok()?;
    let lado = q.width();
    let v = q
        .to_colors()
        .into_iter()
        .map(|c| c == qrcode::Color::Dark)
        .collect();
    Some((lado, v))
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn fluxo_do_qr() {
        let (mut l, p) = LoginSteam::abrir();
        assert_eq!(p, vec![PedidoLogin::Iniciar]);
        l.resposta(ler_linha("QR https://s.team/q/1/123").unwrap());
        assert_eq!(l.fase, FaseLogin::Qr("https://s.team/q/1/123".into()));
        assert_eq!(
            l.resposta(ler_linha("OK conta=rho").unwrap()),
            vec![PedidoLogin::Biblioteca],
            "a tela Pronto fica; a biblioteca já começa"
        );
        assert_eq!(l.entrada(Entrada::A), vec![PedidoLogin::Concluir]);
        assert_eq!(l.fase, FaseLogin::Pronto("rho".into()));
        assert_eq!(ler_linha("QR javascript:x"), None, "só https");
        assert_eq!(ler_linha("lixo"), None);
    }

    #[test]
    fn erro_deixa_tentar_de_novo_e_b_cancela() {
        let (mut l, _) = LoginSteam::abrir();
        l.resposta(RespostaLogin::Erro("sem internet".into()));
        assert_eq!(l.entrada(Entrada::A), vec![PedidoLogin::Iniciar]);
        assert_eq!(l.fase, FaseLogin::Conectando);
        assert_eq!(l.entrada(Entrada::B), vec![PedidoLogin::Cancelar]);
    }

    #[test]
    fn qr_tem_os_modulos() {
        let (lado, m) = modulos_qr("https://s.team/q/1/1234567890").unwrap();
        assert!(lado >= 21);
        assert_eq!(m.len(), lado * lado);
        assert!(m[0], "canto do localizador é escuro");
    }

    #[test]
    fn erro_do_rhos_steam_vira_frase() {
        let e = vec![
            "Unhandled exception. SteamKit2.AsyncJobFailedException: Exception of type".to_string(),
            "   at SteamKit2.Authentication.AuthSession.PollAuthSessionStatusAsync()".to_string(),
        ];
        assert!(motivo_do_erro(&e).contains("expirou"));
        assert!(motivo_do_erro(&[]).contains("internet"));
        assert_eq!(
            motivo_do_erro(&["falha x".into(), "   at y".into()]),
            "falha x"
        );
    }
}
