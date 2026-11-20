//! Estado da interface console: abas, foco, painel rápido e o que cada botão faz.
//! Lógica pura (sem Wayland nem desenho), para ser testada no PC.

/// Abas do RhOS, na ordem da barra (regra 7 do CLAUDE.md). Pedido do dono (20/11/2026): tudo da Steam numa
/// aba só, tudo do Android numa aba só (a lista dos apps, sem nunca mostrar o Android em si) e Wi-Fi e
/// Bluetooth nas Configurações.
pub const ABAS: [&str; 5] = ["Início", "Steam", "Android", "Configurações", "Energia"];
pub const ABA_INICIO: usize = 0;
pub const ABA_STEAM: usize = 1;
pub const ABA_ANDROID: usize = 2;
pub const ABA_CONFIG: usize = 3;
pub const ABA_ENERGIA: usize = 4;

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
    /// Joga um jogo da biblioteca nativa (steam://rungameid/<appid>, a Steam como motor escondido).
    Jogar(u32),
    /// Jogo da conta que não está no console: a Steam abre a instalação (steam://install/<appid>).
    InstalarJogo(u32),
    /// Entrar na Steam pelo QR na própria interface (rhos-steam login-qr).
    LoginSteam,
    /// Abre um app Android NATIVO (ATL, sem Android por baixo) pelo id do rhos apk.
    AbrirApp(String),
    /// Muda para uma aba (atalhos do Início).
    IrAba(usize),
    /// Instala os APKs copiados de rhos/apks no cartão (já trazidos para /var/lib/rhos/apks/novos).
    InstalarApks,
    /// Atualiza a lista dos apps Android (liga o Android escondido se precisar).
    AtualizarApps,
    /// Telas das Configurações.
    AbrirWifi,
    AbrirBluetooth,
    /// Loja de apps (F-Droid, instala nativo).
    AbrirLoja,
    Suspender,
    Desligar,
    Reiniciar,
    PerfilEnergia(&'static str),
    /// Fecha a Steam e os apps Android abertos (HOME segurado com outro app na frente).
    FecharApps,
    /// Validação do OC seguro no próprio aparelho (rhos-oc-validar@cpu.service).
    ValidarOcCpu,
}

/// Um cartão (item focável) de uma aba.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Cartao {
    pub titulo: String,
    pub detalhe: String,
    pub acao: Option<Acao>,
    /// Capa (jogos da Steam): imagem do cache da Steam desenhada no cartão.
    pub capa: Option<std::path::PathBuf>,
}

/// Um app Android instalado (nome mostrado, pacote).
pub type AppAndroid = (String, String);

/// Cartões fixos de cada aba. A aba Android acrescenta os apps instalados (`Estado::cartoes`).
pub fn cartoes(aba: usize) -> Vec<Cartao> {
    let c = |titulo: &str, detalhe: &str, acao| Cartao {
        capa: None,
        titulo: titulo.to_string(),
        detalhe: detalhe.to_string(),
        acao,
    };
    match aba {
        ABA_INICIO => vec![
            c(
                "Steam",
                "Big Picture: jogos, conquistas e nuvem",
                Some(Acao::AbrirSteam),
            ),
            c(
                "Apps Android",
                "rodam nativos, sem Android por baixo",
                Some(Acao::IrAba(ABA_ANDROID)),
            ),
            c("Wi-Fi", "redes e senha", Some(Acao::AbrirWifi)),
        ],
        ABA_STEAM => vec![
            c(
                "Abrir a Steam",
                "loja, amigos, downloads e login",
                Some(Acao::AbrirSteam),
            ),
            c("Para voltar ao RhOS", "segure HOME por 2 segundos", None),
        ],
        ABA_ANDROID => vec![
            c(
                "Loja de apps",
                "buscar e instalar apps do F-Droid",
                Some(Acao::AbrirLoja),
            ),
            c(
                "APKs do cartão",
                "copie .apk para rhos/apks no microSD",
                Some(Acao::InstalarApks),
            ),
            c(
                "Atualizar a lista",
                "mostra os apps instalados",
                Some(Acao::AtualizarApps),
            ),
        ],
        ABA_CONFIG => vec![
            c("Wi-Fi", "procurar redes e conectar", Some(Acao::AbrirWifi)),
            c(
                "Bluetooth",
                "controles, fones e teclados",
                Some(Acao::AbrirBluetooth),
            ),
            c("Sistema", "RhOS trilha B (linux-nx 7.4, NVK)", None),
        ],
        ABA_ENERGIA => vec![
            c("Suspender", "como no Switch", Some(Acao::Suspender)),
            c("Reiniciar", "", Some(Acao::Reiniciar)),
            c("Desligar", "", Some(Acao::Desligar)),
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
            c(
                "Validar OC da CPU",
                "no carregador, ~15 min: libera o Desempenho",
                Some(Acao::ValidarOcCpu),
            ),
        ],
        _ => vec![],
    }
}

/// (Play Store não existe no modo nativo; mantido para os testes antigos não quebrarem.)
pub const PLAY_STORE: &str = "com.android.vending";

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
    /// Apps Android instalados (cache do rhos-runtime android apps), mostrados na aba Android.
    pub apps: Vec<AppAndroid>,
    /// Jogos Steam instalados (lidos dos manifestos da Steam), mostrados com capa na aba Steam.
    pub jogos: Vec<crate::steam::Jogo>,
    /// Quem entrou na Steam (None = ninguém ainda: a aba mostra "Entrar na Steam").
    pub conta_steam: Option<String>,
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

/// Cartão `i` na tela, com a grade rolada `rolagem` linhas para cima (cabem 2 linhas inteiras).
pub fn caixa_cartao_rolada(i: usize, rolagem: usize) -> (i32, i32, i32, i32) {
    let (x, y, w, h) = caixa_cartao(i);
    (x, y - rolagem as i32 * (h + 24), w, h)
}

impl Estado {
    /// Linhas roladas para o foco ficar visível (a aba Android pode ter muitos apps).
    pub fn rolagem(&self) -> usize {
        (self.foco / 3).saturating_sub(1)
    }

    fn mudar_aba(&mut self, nova: usize) {
        if nova != self.aba {
            self.aba = nova;
            self.foco = 0;
        }
    }

    /// Cartões da aba atual: os fixos e, na aba Android, um por app instalado.
    pub fn cartoes(&self) -> Vec<Cartao> {
        let mut v = cartoes(self.aba);
        if self.aba == ABA_STEAM {
            match &self.conta_steam {
                None => v.insert(
                    0,
                    Cartao {
                        titulo: "Entrar na Steam".into(),
                        detalhe: "QR code aqui na tela; seus jogos aparecem com capa".into(),
                        acao: Some(Acao::LoginSteam),
                        capa: None,
                    },
                ),
                Some(c) if self.jogos.is_empty() => v.push(Cartao {
                    titulo: format!("Olá, {c}"),
                    detalhe: "trazendo sua biblioteca (precisa de internet)".into(),
                    acao: None,
                    capa: None,
                }),
                Some(_) => {}
            }
            v.extend(self.jogos.iter().map(|j| Cartao {
                titulo: j.nome.clone(),
                detalhe: if !j.instalado {
                    "na sua conta: A para instalar".into()
                } else if j.tamanho > 0 {
                    format!(
                        "{:.1} GB · A para jogar",
                        j.tamanho as f64 / 1_073_741_824.0
                    )
                } else {
                    "A para jogar".into()
                },
                acao: Some(if j.instalado {
                    Acao::Jogar(j.appid)
                } else {
                    Acao::InstalarJogo(j.appid)
                }),
                capa: j.capa.clone(),
            }));
        }
        if self.aba == ABA_ANDROID {
            v.extend(
                self.apps
                    .iter()
                    .filter(|(_, p)| p != PLAY_STORE)
                    .map(|(nome, pacote)| Cartao {
                        capa: None,
                        titulo: nome.clone(),
                        detalhe: pacote.clone(),
                        acao: Some(Acao::AbrirApp(pacote.clone())),
                    }),
            );
        }
        v
    }

    /// Aplica uma entrada; devolve a ação pedida (se houver).
    pub fn entrada(&mut self, e: Entrada) -> Option<Acao> {
        let n = self.cartoes().len();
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
                let a = self.cartoes().get(self.foco).and_then(|c| c.acao.clone());
                if let Some(Acao::IrAba(n)) = a {
                    self.mudar_aba(n);
                    return None;
                }
                return a;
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
        let lista = self.cartoes();
        for (i, c) in lista.iter().enumerate() {
            let (cx, cy, cw, ch) = caixa_cartao_rolada(i, self.rolagem());
            if cy < 100 {
                continue; // rolado para cima da área dos cartões
            }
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
        assert_eq!(e.entrada(Entrada::A), None, "atalho: muda de aba");
        assert_eq!(e.aba, ABA_ANDROID);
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
            Some(Acao::IrAba(ABA_ANDROID))
        );
    }

    #[test]
    fn toque_na_barra_troca_de_aba() {
        let mut e = Estado {
            faixas_abas: (0..5).map(|i| (100 + i * 150, 100)).collect(),
            ..Default::default()
        };
        e.entrada(Entrada::Toque(100 + 4 * 150 + 20, 40));
        assert_eq!(e.aba, 4);
    }

    #[test]
    fn energia_tem_desligar_e_os_perfis_e_configuracoes_wifi_e_bluetooth() {
        assert!(cartoes(ABA_ENERGIA)
            .iter()
            .any(|c| c.acao == Some(Acao::Desligar)));
        assert!(cartoes(ABA_ENERGIA)
            .iter()
            .any(|c| c.acao == Some(Acao::PerfilEnergia("nintendo"))));
        assert!(cartoes(ABA_CONFIG)
            .iter()
            .any(|c| c.acao == Some(Acao::AbrirWifi)));
        assert!(cartoes(ABA_CONFIG)
            .iter()
            .any(|c| c.acao == Some(Acao::AbrirBluetooth)));
        assert!(cartoes(ABAS.len()).is_empty());
    }

    #[test]
    fn aba_android_lista_os_apps_sem_repetir_a_play_store() {
        let e = Estado {
            aba: ABA_ANDROID,
            apps: vec![
                ("Play Store".into(), PLAY_STORE.into()),
                ("VLC".into(), "org.videolan.vlc".into()),
            ],
            ..Default::default()
        };
        let c = e.cartoes();
        assert_eq!(
            c.iter()
                .filter(|c| c.acao == Some(Acao::AbrirApp(PLAY_STORE.into())))
                .count(),
            0,
            "modo nativo: sem Play Store"
        );
        assert!(c.iter().any(
            |c| c.titulo == "VLC" && c.acao == Some(Acao::AbrirApp("org.videolan.vlc".into()))
        ));
    }
}
