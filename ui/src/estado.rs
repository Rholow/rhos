//! Estado da interface console: abas, foco, painel rápido e o que cada botão faz.
//! Lógica pura (sem Wayland nem desenho), para ser testada no PC.

/// Abas do RhOS, na ordem da barra (regra 7 do CLAUDE.md).
pub const ABAS: [&str; 7] = [
    "Início",
    "Biblioteca",
    "Loja",
    "Steam",
    "Sistema",
    "Configurações",
    "Energia",
];

/// Entrada já traduzida (controle, teclado ou toque).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Entrada {
    Esquerda,
    Direita,
    Cima,
    Baixo,
    A,
    B,
    /// Painel rápido (botão Y).
    Y,
    /// Aba anterior / próxima (L / R).
    L,
    R,
    Home,
    /// X (maiúsculas no teclado da tela; procurar redes de novo na lista do Wi-Fi).
    X,
    /// + (confirmar: "Conectar" no teclado da tela).
    Mais,
    /// HOME segurado (1,5 s): fecha a Steam/o app Android da frente e volta ao RhOS, em qualquer tela.
    HomeLongo,
    /// Botões de volume do console (gpio-keys): o volume do sistema, em qualquer tela.
    VolumeMais,
    VolumeMenos,
    /// Caractere digitado num teclado de verdade (USB/BT, ou no PC).
    Caractere(char),
    /// Toque ou clique na tela, em coordenadas da tela lógica (1280x720).
    Toque(i32, i32),
}

/// Ação que a interface pede ao sistema (executada fora daqui: `acoes.rs`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Acao {
    AbrirSteam,
    AbrirAndroid,
    BuscarNaLoja(String),
    Suspender,
    Desligar,
    Reiniciar,
    PerfilEnergia(&'static str),
    /// Fecha a Steam e os apps Android abertos (HOME segurado com outro app na frente).
    FecharApps,
    Sair,
}

/// Um cartão (item focável) de uma aba.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Cartao {
    pub titulo: &'static str,
    pub detalhe: &'static str,
    pub acao: Option<Acao>,
}

/// Cartões de cada aba (a 1ª versão: atalhos; a biblioteca real vem do rhos-steam/rhos-loja).
pub fn cartoes(aba: usize) -> Vec<Cartao> {
    let c = |titulo, detalhe, acao| Cartao {
        titulo,
        detalhe,
        acao,
    };
    match aba {
        0 => vec![
            c(
                "Steam",
                "Big Picture: jogos, conquistas e nuvem",
                Some(Acao::AbrirSteam),
            ),
            c("Android", "apps em tela cheia", Some(Acao::AbrirAndroid)),
            c("Loja", "Play Store, F-Droid e Aurora", None),
        ],
        1 => vec![c(
            "Biblioteca",
            "seus jogos aparecem aqui depois do login na Steam",
            None,
        )],
        2 => vec![
            c(
                "Buscar na Play Store",
                "abre a busca da própria loja",
                Some(Acao::BuscarNaLoja(String::new())),
            ),
            c("Android", "abrir o Android", Some(Acao::AbrirAndroid)),
        ],
        3 => vec![c(
            "Abrir a Steam",
            "login por QR na primeira vez",
            Some(Acao::AbrirSteam),
        )],
        4 => vec![c("Sistema", "RhOS trilha B (linux-nx 7.4, NVK)", None)],
        5 => vec![
            c(
                "Energia: Nintendo",
                "limites de fábrica (padrão)",
                Some(Acao::PerfilEnergia("nintendo")),
            ),
            c(
                "Energia: Economia",
                "menos consumo",
                Some(Acao::PerfilEnergia("economia")),
            ),
            c(
                "Energia: Desempenho",
                "só com OC validado no aparelho",
                Some(Acao::PerfilEnergia("desempenho")),
            ),
        ],
        6 => vec![
            c("Suspender", "como no Switch", Some(Acao::Suspender)),
            c("Reiniciar", "", Some(Acao::Reiniciar)),
            c("Desligar", "", Some(Acao::Desligar)),
        ],
        _ => vec![],
    }
}

/// Geometria da tela lógica (a mesma da 2.x: 1280x720, margem 48).
pub const LARGURA: i32 = 1280;
pub const ALTURA: i32 = 720;
pub const MARGEM: i32 = 48;
/// Área clicável de cada aba na barra (x, largura), calculada pelo desenho e guardada aqui.
pub type Faixas = Vec<(i32, i32)>;

#[derive(Default)]
pub struct Estado {
    pub aba: usize,
    pub foco: usize,
    pub painel: bool,
    /// Faixas das abas na barra (preenchidas pelo desenho, usadas pelo toque).
    pub faixas_abas: Faixas,
}

/// Retângulo do cartão `i` (x, y, largura, altura): grade de 3 colunas abaixo da barra.
pub fn caixa_cartao(i: usize) -> (i32, i32, i32, i32) {
    let colunas = 3;
    let gap = 24;
    let w = (LARGURA - 2 * MARGEM - gap * (colunas - 1)) / colunas;
    let h = 200;
    let (lin, col) = ((i as i32) / colunas, (i as i32) % colunas);
    (MARGEM + col * (w + gap), 130 + lin * (h + gap), w, h)
}

impl Estado {
    fn mudar_aba(&mut self, nova: usize) {
        if nova != self.aba {
            self.aba = nova;
            self.foco = 0;
        }
    }

    /// Aplica uma entrada; devolve a ação pedida (se houver).
    pub fn entrada(&mut self, e: Entrada) -> Option<Acao> {
        let n = cartoes(self.aba).len();
        if self.painel {
            // painel rápido: B ou Y fecham; Home também
            if matches!(e, Entrada::B | Entrada::Y | Entrada::Home) {
                self.painel = false;
            }
            return None;
        }
        match e {
            Entrada::L => self.mudar_aba((self.aba + ABAS.len() - 1) % ABAS.len()),
            Entrada::R => self.mudar_aba((self.aba + 1) % ABAS.len()),
            Entrada::Esquerda if self.foco > 0 => self.foco -= 1,
            Entrada::Direita if self.foco + 1 < n => self.foco += 1,
            Entrada::Cima if self.foco >= 3 => self.foco -= 3,
            Entrada::Baixo if self.foco + 3 < n => self.foco += 3,
            Entrada::A => {
                return cartoes(self.aba)
                    .get(self.foco)
                    .and_then(|c| c.acao.clone())
            }
            Entrada::B | Entrada::Home => self.mudar_aba(0),
            Entrada::Y => self.painel = true,
            Entrada::Toque(x, y) => return self.toque(x, y),
            _ => {}
        }
        None
    }

    fn toque(&mut self, x: i32, y: i32) -> Option<Acao> {
        if y < 90 {
            if let Some(i) = self
                .faixas_abas
                .iter()
                .position(|&(fx, fw)| x >= fx - 10 && x < fx + fw + 10)
            {
                self.mudar_aba(i);
            }
            return None;
        }
        let lista = cartoes(self.aba);
        for (i, c) in lista.iter().enumerate() {
            let (cx, cy, cw, ch) = caixa_cartao(i);
            if x >= cx && x < cx + cw && y >= cy && y < cy + ch {
                // toque no cartão já focado executa; no outro, só foca (como no controle)
                if self.foco == i {
                    return c.acao.clone();
                }
                self.foco = i;
                return None;
            }
        }
        None
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn l_e_r_giram_as_abas_e_zeram_o_foco() {
        let mut e = Estado::default();
        e.entrada(Entrada::Direita);
        assert_eq!(e.foco, 1);
        e.entrada(Entrada::R);
        assert_eq!((e.aba, e.foco), (1, 0));
        e.entrada(Entrada::L);
        e.entrada(Entrada::L);
        assert_eq!(e.aba, ABAS.len() - 1, "L na primeira aba vai para a última");
    }

    #[test]
    fn foco_nao_sai_da_lista() {
        let mut e = Estado::default();
        for _ in 0..10 {
            e.entrada(Entrada::Direita);
        }
        assert_eq!(e.foco, cartoes(0).len() - 1);
        e.entrada(Entrada::Baixo);
        assert_eq!(e.foco, cartoes(0).len() - 1, "sem linha abaixo: fica");
    }

    #[test]
    fn a_executa_o_cartao_focado() {
        let mut e = Estado::default();
        assert_eq!(e.entrada(Entrada::A), Some(Acao::AbrirSteam));
        e.entrada(Entrada::Direita);
        assert_eq!(e.entrada(Entrada::A), Some(Acao::AbrirAndroid));
    }

    #[test]
    fn y_abre_o_painel_e_b_fecha_sem_mexer_na_aba() {
        let mut e = Estado {
            aba: 3,
            ..Default::default()
        };
        e.entrada(Entrada::Y);
        assert!(e.painel);
        assert_eq!(
            e.entrada(Entrada::A),
            None,
            "com o painel aberto, A não abre cartão por baixo"
        );
        e.entrada(Entrada::B);
        assert!(!e.painel);
        assert_eq!(e.aba, 3);
    }

    #[test]
    fn toque_foca_e_o_segundo_toque_executa() {
        let mut e = Estado::default();
        let (x, y, w, h) = caixa_cartao(1);
        assert_eq!(e.entrada(Entrada::Toque(x + w / 2, y + h / 2)), None);
        assert_eq!(e.foco, 1);
        assert_eq!(
            e.entrada(Entrada::Toque(x + w / 2, y + h / 2)),
            Some(Acao::AbrirAndroid)
        );
    }

    #[test]
    fn toque_na_barra_troca_de_aba() {
        let mut e = Estado {
            faixas_abas: (0..7).map(|i| (100 + i * 150, 100)).collect(),
            ..Default::default()
        };
        e.entrada(Entrada::Toque(100 + 4 * 150 + 20, 40));
        assert_eq!(e.aba, 4);
    }

    #[test]
    fn energia_tem_desligar_e_configuracoes_os_perfis() {
        assert!(cartoes(6).iter().any(|c| c.acao == Some(Acao::Desligar)));
        assert!(cartoes(5)
            .iter()
            .any(|c| c.acao == Some(Acao::PerfilEnergia("nintendo"))));
        assert!(cartoes(7).is_empty());
    }
}
