//! Tela de Bluetooth das Configurações (pedido do dono, 20/11/2026): procurar, parear, conectar,
//! desconectar e esquecer controles, fones e teclados. Lógica pura (testada no PC); quem fala com o
//! BlueZ (bluetoothctl) é a janela, a partir dos `PedidoBt` devolvidos aqui.
//!
//! Botões: A = conectar (pareia e confia antes, se preciso) ou desconectar; X = procurar de novo;
//! Y = esquecer; B = voltar. Toque: o 1º foca, o 2º faz o A.

use crate::estado::Entrada;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Dispositivo {
    pub mac: String,
    pub nome: String,
    pub pareado: bool,
    pub conectado: bool,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum PedidoBt {
    /// Procurar (scan de alguns segundos) e listar.
    Procurar,
    /// Só relistar (depois de conectar/esquecer), sem scan.
    Listar,
    Conectar(String),
    Desconectar(String),
    Esquecer(String),
    Fechar,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum RespostaBt {
    Lista(Result<Vec<Dispositivo>, String>),
    /// Fim de uma ação: Ok(mensagem) ou Err(motivo).
    Feito(Result<String, String>),
}

#[derive(Debug, Clone, Default)]
pub struct Bt {
    pub dispositivos: Vec<Dispositivo>,
    pub procurando: bool,
    /// Ação em andamento (texto mostrado), ex.: "Conectando Joy-Con (R)...".
    pub ocupado: Option<String>,
    pub mensagem: Option<String>,
    pub erro: bool,
    pub foco: usize,
}

pub const VISIVEIS: usize = 6;
pub fn caixa_item(i_visivel: usize) -> (i32, i32, i32, i32) {
    (240, 170 + i_visivel as i32 * 72, 800, 62)
}

impl Bt {
    pub fn abrir() -> (Self, Vec<PedidoBt>) {
        (
            Self {
                procurando: true,
                ..Default::default()
            },
            vec![PedidoBt::Procurar],
        )
    }

    pub fn rolagem(&self) -> usize {
        self.foco.saturating_sub(VISIVEIS - 1)
    }

    fn acao_do_foco(&mut self) -> Vec<PedidoBt> {
        let Some(d) = self.dispositivos.get(self.foco).cloned() else {
            return vec![];
        };
        if d.conectado {
            self.ocupado = Some(format!("Desconectando {}...", d.nome));
            vec![PedidoBt::Desconectar(d.mac)]
        } else {
            self.ocupado = Some(format!("Conectando {}...", d.nome));
            vec![PedidoBt::Conectar(d.mac)]
        }
    }

    pub fn entrada(&mut self, e: Entrada) -> Vec<PedidoBt> {
        if self.ocupado.is_some() {
            return if e == Entrada::B {
                vec![PedidoBt::Fechar]
            } else {
                vec![]
            };
        }
        let n = self.dispositivos.len();
        match e {
            Entrada::Cima if self.foco > 0 => self.foco -= 1,
            Entrada::Baixo if self.foco + 1 < n => self.foco += 1,
            Entrada::A => return self.acao_do_foco(),
            Entrada::X if !self.procurando => {
                self.procurando = true;
                self.mensagem = None;
                return vec![PedidoBt::Procurar];
            }
            Entrada::Y => {
                if let Some(d) = self.dispositivos.get(self.foco).cloned() {
                    if d.pareado {
                        self.ocupado = Some(format!("Esquecendo {}...", d.nome));
                        return vec![PedidoBt::Esquecer(d.mac)];
                    }
                }
            }
            Entrada::B => return vec![PedidoBt::Fechar],
            Entrada::Toque(x, y) => {
                for (v, i) in (self.rolagem()..n).take(VISIVEIS).enumerate() {
                    let (cx, cy, cw, ch) = caixa_item(v);
                    if x >= cx && x < cx + cw && y >= cy && y < cy + ch {
                        if self.foco == i {
                            return self.acao_do_foco();
                        }
                        self.foco = i;
                    }
                }
            }
            _ => {}
        }
        vec![]
    }

    pub fn resposta(&mut self, r: RespostaBt) -> Vec<PedidoBt> {
        match r {
            RespostaBt::Lista(res) => {
                self.procurando = false;
                match res {
                    Ok(v) => self.dispositivos = v,
                    Err(e) => {
                        self.mensagem = Some(e);
                        self.erro = true;
                    }
                }
                self.foco = self.foco.min(self.dispositivos.len().saturating_sub(1));
                vec![]
            }
            RespostaBt::Feito(res) => {
                self.ocupado = None;
                match res {
                    Ok(m) => {
                        self.mensagem = Some(m);
                        self.erro = false;
                    }
                    Err(e) => {
                        self.mensagem = Some(e);
                        self.erro = true;
                    }
                }
                vec![PedidoBt::Listar]
            }
        }
    }
}

// --- bluetoothctl ---------------------------------------------------------------------------------

/// "Device AA:BB:CC:DD:EE:FF Nome do aparelho" (saída do `bluetoothctl devices`) → (mac, nome).
pub fn ler_devices(saida: &str) -> Vec<(String, String)> {
    saida
        .lines()
        .filter_map(|l| l.trim().strip_prefix("Device "))
        .filter_map(|r| {
            r.split_once(' ')
                .map(|(m, n)| (m.to_string(), n.trim().to_string()))
        })
        .filter(|(m, _)| m.len() == 17 && m.chars().filter(|c| *c == ':').count() == 5)
        .collect()
}

/// "Paired: yes" / "Connected: yes" do `bluetoothctl info <mac>`.
pub fn ler_info(saida: &str) -> (bool, bool) {
    let sim = |k: &str| saida.lines().any(|l| l.trim() == format!("{k}: yes"));
    (sim("Paired"), sim("Connected"))
}

/// Ordem da lista: conectados, pareados, o resto; aparelhos sem nome (só o MAC) por último.
pub fn ordenar(v: &mut [Dispositivo]) {
    let sem_nome = |d: &Dispositivo| d.nome.replace('-', ":") == d.mac;
    v.sort_by_key(|d| (!d.conectado, !d.pareado, sem_nome(d), d.nome.to_lowercase()));
}

#[cfg(test)]
mod testes {
    use super::*;

    fn d(nome: &str, pareado: bool, conectado: bool) -> Dispositivo {
        Dispositivo {
            mac: format!("AA:BB:CC:DD:EE:{:02X}", nome.len()),
            nome: nome.into(),
            pareado,
            conectado,
        }
    }

    #[test]
    fn a_conecta_ou_desconecta_e_y_esquece_so_pareado() {
        let (mut b, p) = Bt::abrir();
        assert_eq!(p, vec![PedidoBt::Procurar]);
        b.resposta(RespostaBt::Lista(Ok(vec![
            d("Joy-Con (R)", true, true),
            d("Fone", false, false),
        ])));
        assert!(matches!(
            b.entrada(Entrada::A).as_slice(),
            [PedidoBt::Desconectar(_)]
        ));
        assert!(
            b.entrada(Entrada::A).is_empty(),
            "ocupado: ignora até terminar"
        );
        assert_eq!(
            b.resposta(RespostaBt::Feito(Ok("ok".into()))),
            vec![PedidoBt::Listar]
        );
        b.entrada(Entrada::Baixo);
        assert!(
            b.entrada(Entrada::Y).is_empty(),
            "não pareado: nada a esquecer"
        );
        assert!(matches!(
            b.entrada(Entrada::A).as_slice(),
            [PedidoBt::Conectar(_)]
        ));
        b.resposta(RespostaBt::Feito(Err("falhou".into())));
        assert!(b.erro);
        assert_eq!(b.entrada(Entrada::B), vec![PedidoBt::Fechar]);
    }

    #[test]
    fn saida_do_bluetoothctl() {
        let devs = ler_devices("Device 98:B6:E9:12:34:56 Joy-Con (R)\nDevice 11:22:33:44:55:66 11-22-33-44-55-66\nlixo\n");
        assert_eq!(devs.len(), 2);
        assert_eq!(devs[0], ("98:B6:E9:12:34:56".into(), "Joy-Con (R)".into()));
        assert_eq!(
            ler_info("\tPaired: yes\n\tBonded: yes\n\tConnected: no\n"),
            (true, false)
        );
        let mut v = vec![
            d("Zeta", false, false),
            d("Alfa", true, false),
            d("Fone", true, true),
        ];
        ordenar(&mut v);
        assert_eq!(
            v.iter().map(|d| d.nome.as_str()).collect::<Vec<_>>(),
            ["Fone", "Alfa", "Zeta"]
        );
    }
}
