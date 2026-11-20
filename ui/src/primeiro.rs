//! Primeira inicialização (pedido do dono, 20/11/2026), nesta ordem:
//!   1. boas-vindas;
//!   2. escolher uma rede Wi-Fi (lista do NetworkManager + senha pelo teclado na tela, no controle e no toque);
//!   3. "Atualizando o sistema" enquanto o `rhos preparar` baixa Steam, Proton e Android, com andamento;
//!
//! E só depois a interface normal (abas). Lógica pura, sem Wayland nem desenho: testada no PC.
//! Quem fala com o sistema (nmcli, systemctl) é a janela, a partir dos `Pedido`s devolvidos aqui.

use crate::estado::Entrada;
use std::path::{Path, PathBuf};

/// Uma rede vista no último "procurar".
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RedeVista {
    pub ssid: String,
    /// 0..=100
    pub sinal: u8,
    pub segura: bool,
    pub em_uso: bool,
}

/// O que a interface pede ao sistema (executado fora daqui, em segundo plano).
/// O Debug é escrito à mão: a janela registra os pedidos no journal, e a senha do Wi-Fi não pode ir
/// para lá (a coleta copia o journal para rhos/logs na FAT do cartão).
#[derive(Clone, PartialEq, Eq)]
pub enum Pedido {
    /// Procurar redes (nmcli device wifi list --rescan yes).
    Procurar,
    Conectar {
        ssid: String,
        senha: Option<String>,
    },
    /// Rede pronta: pedir ao systemd para começar (ou retomar já) o rhos-preparar.
    IniciarPreparo,
    /// Tudo pronto: gravar a marca de "primeira vez feita" e ir para as abas.
    Concluir,
    /// Sair da tela de Wi-Fi das Configurações (volta para as abas).
    Fechar,
}

impl std::fmt::Debug for Pedido {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            Pedido::Procurar => f.write_str("Procurar"),
            Pedido::Conectar { ssid, senha } => {
                let s = if senha.is_some() {
                    "<oculta>"
                } else {
                    "nenhuma (rede aberta)"
                };
                write!(f, "Conectar {{ ssid: {ssid:?}, senha: {s} }}")
            }
            Pedido::IniciarPreparo => f.write_str("IniciarPreparo"),
            Pedido::Concluir => f.write_str("Concluir"),
            Pedido::Fechar => f.write_str("Fechar"),
        }
    }
}

/// Resposta do sistema a um `Pedido`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Resposta {
    Redes(Result<Vec<RedeVista>, String>),
    Conexao(Result<(), String>),
}

/// Andamento do preparo, lido de /run/rhos/preparo e das marcas em /var/lib/rhos/preparado.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct Preparo {
    /// Etapas já feitas (marca gravada), na ordem de `ETAPAS`.
    pub feitas: Vec<bool>,
    /// Linha atual do rhos preparar ("Baixando a Steam (1/4)").
    pub linha: Option<String>,
    /// Tudo pronto (marca "tudo").
    pub tudo: bool,
    /// Porcentagem de cada etapa (/run/rhos/progresso/<etapa>), quando a etapa informa.
    pub progresso: Vec<Option<u8>>,
}

/// Etapas do `rhos preparar` (system/rhos/src/preparar.rs), na mesma ordem, com o nome mostrado.
pub const ETAPAS: [(&str, &str); 4] = [
    ("steam-cliente", "Steam"),
    ("proton", "Proton (jogos de Windows)"),
    ("camadas", "Camadas de DirectX (DXVK e VKD3D)"),
    ("android", "Android (apps e Play Store)"),
];

impl Preparo {
    pub fn ler(marcas: &Path, status: &Path) -> Self {
        let linha = std::fs::read_to_string(status)
            .ok()
            .map(|s| s.trim().to_string())
            .filter(|s| !s.is_empty());
        Self {
            feitas: ETAPAS
                .iter()
                .map(|(n, _)| marcas.join(n).exists())
                .collect(),
            linha,
            tudo: marcas.join("tudo").exists(),
            progresso: ETAPAS
                .iter()
                .map(|(n, _)| {
                    let d = status
                        .parent()
                        .unwrap_or(Path::new("/run/rhos"))
                        .join("progresso");
                    std::fs::read_to_string(d.join(n))
                        .ok()
                        .and_then(|t| t.trim().parse::<u8>().ok())
                        .map(|p| p.min(100))
                })
                .collect(),
        }
    }

    pub fn quantas_feitas(&self) -> usize {
        self.feitas.iter().filter(|f| **f).count()
    }

    /// Andamento geral 0.0..1.0: etapas feitas + a fração da etapa em andamento.
    pub fn fracao(&self) -> f32 {
        if self.tudo {
            return 1.0;
        }
        let n = ETAPAS.len() as f32;
        let parcial = self
            .atual()
            .and_then(|i| self.progresso.get(i).copied().flatten())
            .map(|p| p as f32 / 100.0)
            .unwrap_or(0.0);
        ((self.quantas_feitas() as f32 + parcial) / n).min(1.0)
    }

    /// O rhos preparar escreve "Sem internet para terminar: ..." quando uma etapa falha.
    pub fn falhou(&self) -> bool {
        self.linha
            .as_deref()
            .is_some_and(|l| l.starts_with("Sem internet"))
    }

    /// Índice da etapa em andamento: a 1ª ainda não feita.
    pub fn atual(&self) -> Option<usize> {
        if self.tudo {
            return None;
        }
        self.feitas.iter().position(|f| !f)
    }
}

/// Tecla do teclado na tela.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Tecla {
    Letra(char),
    Maiusculas,
    Simbolos,
    Espaco,
    Apagar,
    Ver,
    Ok,
}

const LETRAS: [&str; 4] = ["1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm_.@"];
// Senha WPA só tem ASCII visível (32 a 126): nada de acentos nem €, que o roteador nunca aceitaria.
const SIMBOLOS: [&str; 4] = ["1234567890", "!@#$%&*()?", "+=/\\:;'\"~^", "<>[]{},|`-"];
const ESPECIAIS: [Tecla; 6] = [
    Tecla::Maiusculas,
    Tecla::Simbolos,
    Tecla::Espaco,
    Tecla::Apagar,
    Tecla::Ver,
    Tecla::Ok,
];

/// Teclado na tela: 4 linhas de caracteres + uma linha de teclas especiais.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct Teclado {
    pub lin: usize,
    pub col: usize,
    pub maiusculas: bool,
    pub simbolos: bool,
}

impl Teclado {
    pub fn linhas(&self) -> Vec<Vec<Tecla>> {
        let base = if self.simbolos { SIMBOLOS } else { LETRAS };
        let mut v: Vec<Vec<Tecla>> = base
            .iter()
            .map(|l| {
                l.chars()
                    .map(|c| {
                        Tecla::Letra(if self.maiusculas && !self.simbolos {
                            c.to_ascii_uppercase()
                        } else {
                            c
                        })
                    })
                    .collect()
            })
            .collect();
        v.push(ESPECIAIS.to_vec());
        v
    }

    pub fn tecla(&self) -> Tecla {
        let l = self.linhas();
        l[self.lin][self.col.min(l[self.lin].len() - 1)]
    }

    pub fn mover(&mut self, e: Entrada) {
        let l = self.linhas();
        let n = l.len();
        match e {
            Entrada::Cima => self.lin = (self.lin + n - 1) % n,
            Entrada::Baixo => self.lin = (self.lin + 1) % n,
            Entrada::Esquerda => {
                let m = l[self.lin].len();
                self.col = (self.col.min(m - 1) + m - 1) % m
            }
            Entrada::Direita => {
                let m = l[self.lin].len();
                self.col = (self.col.min(m - 1) + 1) % m
            }
            _ => {}
        }
        // a linha especial é mais curta: mantém a coluna dentro dela
        self.col = self.col.min(self.linhas()[self.lin].len() - 1);
    }
}

/// Geometria do teclado na tela lógica 1280x720: (x, y, largura, altura) da tecla.
pub fn caixa_tecla(lin: usize, col: usize) -> (i32, i32, i32, i32) {
    let (x0, y0, w, h, gap) = (190, 300, 82, 58, 8);
    if lin < 4 {
        (
            x0 + col as i32 * (w + gap),
            y0 + lin as i32 * (h + gap),
            w,
            h,
        )
    } else {
        // especiais: ⇧ e &123 de 1,5 tecla; espaço de 3; apagar, ver e Conectar de 1,5
        let larguras = [128, 128, 260, 128, 128, 116];
        let x = x0 + larguras[..col].iter().sum::<i32>() + col as i32 * gap;
        (x, y0 + 4 * (h + gap), larguras[col], h)
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum FaseWifi {
    /// Lista (ou procurando, se `procurando`).
    Lista,
    Senha {
        ssid: String,
        texto: String,
        ver: bool,
        teclado: Teclado,
    },
    Conectando {
        ssid: String,
    },
    Erro {
        ssid: String,
        msg: String,
    },
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Fase {
    BoasVindas,
    Wifi,
    Atualizando,
}

/// Estado da primeira inicialização.
#[derive(Debug, Clone)]
pub struct Primeiro {
    pub fase: Fase,
    pub wifi: FaseWifi,
    pub redes: Vec<RedeVista>,
    pub procurando: bool,
    pub erro_lista: Option<String>,
    /// Rede em uso (nmcli), se houver: vira o item "Continuar" no topo da lista.
    pub conectado: Option<String>,
    pub foco: usize,
    pub preparo: Preparo,
    /// Pular a espera (só aparece depois de uma falha do preparo): o preparo segue em segundo plano.
    pub pulou: bool,
    /// Tela de Wi-Fi das Configurações (não o 1º boot): B sai, e depois de conectar volta para a lista.
    pub modo_config: bool,
}

pub const MAX_SENHA: usize = 63;

impl Default for Primeiro {
    fn default() -> Self {
        Self {
            fase: Fase::BoasVindas,
            wifi: FaseWifi::Lista,
            redes: Vec::new(),
            procurando: false,
            erro_lista: None,
            conectado: None,
            foco: 0,
            preparo: Preparo::default(),
            pulou: false,
            modo_config: false,
        }
    }
}

impl Primeiro {
    /// Tela de Wi-Fi das Configurações (já procurando redes).
    pub fn config_wifi() -> (Self, Vec<Pedido>) {
        let p = Self {
            fase: Fase::Wifi,
            procurando: true,
            modo_config: true,
            ..Default::default()
        };
        (p, vec![Pedido::Procurar])
    }
}

/// Itens da lista de redes: "Continuar" (se já conectado) e depois as redes.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum ItemLista {
    Continuar(String),
    Rede(usize),
}

/// Retângulo do item `i` da lista de redes (x, y, w, h) na tela lógica; até `VISIVEIS` por página.
pub const VISIVEIS: usize = 6;
pub fn caixa_item(i_visivel: usize) -> (i32, i32, i32, i32) {
    (240, 170 + i_visivel as i32 * 72, 800, 62)
}

/// Caixa do botão principal das telas de boas-vindas e de erro.
pub const BOTAO: (i32, i32, i32, i32) = (490, 520, 300, 64);

fn dentro(x: i32, y: i32, c: (i32, i32, i32, i32)) -> bool {
    x >= c.0 && x < c.0 + c.2 && y >= c.1 && y < c.1 + c.3
}

impl Primeiro {
    pub fn itens(&self) -> Vec<ItemLista> {
        let mut v = Vec::new();
        if let Some(s) = &self.conectado {
            v.push(ItemLista::Continuar(s.clone()));
        }
        v.extend((0..self.redes.len()).map(ItemLista::Rede));
        v
    }

    /// Primeira linha visível da lista (rolagem que segue o foco).
    pub fn rolagem(&self) -> usize {
        self.foco.saturating_sub(VISIVEIS - 1)
    }

    fn ir_wifi(&mut self) -> Vec<Pedido> {
        self.fase = Fase::Wifi;
        self.wifi = FaseWifi::Lista;
        self.foco = 0;
        self.procurando = true;
        vec![Pedido::Procurar]
    }

    fn ir_atualizando(&mut self) -> Vec<Pedido> {
        self.fase = Fase::Atualizando;
        let mut p = vec![Pedido::IniciarPreparo];
        if self.preparo.tudo {
            p.push(Pedido::Concluir);
        }
        p
    }

    fn escolher(&mut self, item: ItemLista) -> Vec<Pedido> {
        match item {
            ItemLista::Continuar(_) => self.ir_atualizando(),
            ItemLista::Rede(i) => {
                let r = self.redes[i].clone();
                if r.segura {
                    self.wifi = FaseWifi::Senha {
                        ssid: r.ssid,
                        texto: String::new(),
                        ver: false,
                        teclado: Teclado::default(),
                    };
                    vec![]
                } else {
                    self.wifi = FaseWifi::Conectando {
                        ssid: r.ssid.clone(),
                    };
                    vec![Pedido::Conectar {
                        ssid: r.ssid,
                        senha: None,
                    }]
                }
            }
        }
    }

    /// Aplica uma entrada; devolve o que pedir ao sistema.
    pub fn entrada(&mut self, e: Entrada) -> Vec<Pedido> {
        match self.fase {
            Fase::BoasVindas => match e {
                Entrada::A | Entrada::Mais => self.ir_wifi(),
                Entrada::Toque(x, y) if dentro(x, y, BOTAO) => self.ir_wifi(),
                _ => vec![],
            },
            Fase::Wifi => self.entrada_wifi(e),
            Fase::Atualizando => match e {
                // falhou (sem internet, servidor fora): voltar ao Wi-Fi ou seguir e deixar terminar depois
                Entrada::A if self.preparo.falhou() => self.ir_wifi(),
                Entrada::Toque(x, y) if self.preparo.falhou() && dentro(x, y, BOTAO) => {
                    self.ir_wifi()
                }
                Entrada::Y if self.preparo.falhou() => {
                    self.pulou = true;
                    vec![Pedido::Concluir]
                }
                _ => vec![],
            },
        }
    }

    fn entrada_wifi(&mut self, e: Entrada) -> Vec<Pedido> {
        let wifi = std::mem::replace(&mut self.wifi, FaseWifi::Lista);
        match wifi {
            FaseWifi::Lista => {
                let itens = self.itens();
                match e {
                    Entrada::Cima if self.foco > 0 => self.foco -= 1,
                    Entrada::Baixo if self.foco + 1 < itens.len() => self.foco += 1,
                    Entrada::A if !itens.is_empty() => {
                        return self.escolher(itens[self.foco.min(itens.len() - 1)].clone())
                    }
                    Entrada::X if !self.procurando => {
                        self.procurando = true;
                        return vec![Pedido::Procurar];
                    }
                    Entrada::B if self.modo_config => return vec![Pedido::Fechar],
                    Entrada::B => self.fase = Fase::BoasVindas,
                    // sem rede: segue (Steam, Proton e Android já vêm na imagem; a rede fica para depois)
                    Entrada::Y if !self.modo_config => return self.ir_atualizando(),
                    Entrada::Toque(x, y) => {
                        for (v, i) in (self.rolagem()..itens.len()).take(VISIVEIS).enumerate() {
                            if dentro(x, y, caixa_item(v)) {
                                // como nas abas: o 1º toque foca, o 2º escolhe
                                if self.foco == i {
                                    return self.escolher(itens[i].clone());
                                }
                                self.foco = i;
                            }
                        }
                    }
                    _ => {}
                }
                vec![]
            }
            FaseWifi::Senha {
                ssid,
                mut texto,
                mut ver,
                mut teclado,
            } => {
                let mut pedidos = vec![];
                let tecla =
                    |t: Tecla, texto: &mut String, ver: &mut bool, teclado: &mut Teclado| -> bool {
                        match t {
                            Tecla::Letra(c) => {
                                if texto.chars().count() < MAX_SENHA {
                                    texto.push(c);
                                }
                            }
                            Tecla::Espaco if texto.chars().count() < MAX_SENHA => texto.push(' '),
                            Tecla::Espaco => {}
                            Tecla::Apagar => {
                                texto.pop();
                            }
                            Tecla::Maiusculas => teclado.maiusculas = !teclado.maiusculas,
                            Tecla::Simbolos => teclado.simbolos = !teclado.simbolos,
                            Tecla::Ver => *ver = !*ver,
                            Tecla::Ok => return true,
                        }
                        false
                    };
                let confirmar = match e {
                    Entrada::Cima | Entrada::Baixo | Entrada::Esquerda | Entrada::Direita => {
                        teclado.mover(e);
                        false
                    }
                    Entrada::A => {
                        let t = teclado.tecla();
                        tecla(t, &mut texto, &mut ver, &mut teclado)
                    }
                    // teclado de verdade: só o que cabe numa senha WPA (ASCII visível)
                    Entrada::Caractere(c) if c.is_ascii() && !c.is_ascii_control() => {
                        tecla(Tecla::Letra(c), &mut texto, &mut ver, &mut teclado)
                    }
                    // botões como no teclado da tela da 2.x: X apaga, Y maiúsculas, + conecta, B volta
                    Entrada::X => tecla(Tecla::Apagar, &mut texto, &mut ver, &mut teclado),
                    Entrada::Y => tecla(Tecla::Maiusculas, &mut texto, &mut ver, &mut teclado),
                    Entrada::Mais => true,
                    Entrada::B => {
                        self.wifi = FaseWifi::Lista;
                        return vec![];
                    }
                    Entrada::Toque(x, y) => {
                        let mut ok = false;
                        for (li, linha) in teclado.linhas().iter().enumerate() {
                            for (ci, t) in linha.iter().enumerate() {
                                if dentro(x, y, caixa_tecla(li, ci)) {
                                    teclado.lin = li;
                                    teclado.col = ci;
                                    ok = tecla(*t, &mut texto, &mut ver, &mut teclado);
                                }
                            }
                        }
                        ok
                    }
                    _ => false,
                };
                // WPA2 exige de 8 a 63 caracteres: antes disso o "Conectar" não faz nada
                if confirmar && texto.chars().count() >= 8 {
                    self.wifi = FaseWifi::Conectando { ssid: ssid.clone() };
                    pedidos.push(Pedido::Conectar {
                        ssid,
                        senha: Some(texto),
                    });
                } else {
                    self.wifi = FaseWifi::Senha {
                        ssid,
                        texto,
                        ver,
                        teclado,
                    };
                }
                pedidos
            }
            FaseWifi::Conectando { ssid } => {
                self.wifi = FaseWifi::Conectando { ssid };
                vec![]
            }
            FaseWifi::Erro { ssid, msg } => {
                // o botão da tela de erro faz o mesmo que o A (rede aberta tenta de novo direto)
                let e = match e {
                    Entrada::Toque(x, y) if dentro(x, y, BOTAO) => Entrada::A,
                    o => o,
                };
                match e {
                    // tentar de novo com outra senha
                    Entrada::A => {
                        let segura = self
                            .redes
                            .iter()
                            .find(|r| r.ssid == ssid)
                            .is_none_or(|r| r.segura);
                        if segura {
                            self.wifi = FaseWifi::Senha {
                                ssid,
                                texto: String::new(),
                                ver: false,
                                teclado: Teclado::default(),
                            };
                        } else {
                            self.wifi = FaseWifi::Conectando { ssid: ssid.clone() };
                            return vec![Pedido::Conectar { ssid, senha: None }];
                        }
                    }
                    Entrada::B => {
                        self.procurando = true;
                        return vec![Pedido::Procurar];
                    }
                    _ => self.wifi = FaseWifi::Erro { ssid, msg },
                }
                vec![]
            }
        }
    }

    /// Resposta do sistema a um pedido.
    pub fn resposta(&mut self, r: Resposta) -> Vec<Pedido> {
        match r {
            Resposta::Redes(res) => {
                self.procurando = false;
                match res {
                    Ok(v) => {
                        self.conectado = v.iter().find(|r| r.em_uso).map(|r| r.ssid.clone());
                        self.redes = v;
                        self.erro_lista = None;
                    }
                    Err(e) => self.erro_lista = Some(e),
                }
                self.foco = self.foco.min(self.itens().len().saturating_sub(1));
                vec![]
            }
            Resposta::Conexao(Ok(())) => {
                if let FaseWifi::Conectando { ssid } = &self.wifi {
                    self.conectado = Some(ssid.clone());
                }
                self.wifi = FaseWifi::Lista;
                if self.modo_config {
                    // Configurações: fica na lista, já mostrando a rede conectada
                    self.procurando = true;
                    return vec![Pedido::Procurar];
                }
                self.ir_atualizando()
            }
            Resposta::Conexao(Err(msg)) => {
                let ssid = match &self.wifi {
                    FaseWifi::Conectando { ssid } => ssid.clone(),
                    _ => String::new(),
                };
                self.wifi = FaseWifi::Erro { ssid, msg };
                vec![]
            }
        }
    }

    /// Novo andamento do preparo (lido a cada segundo pela janela). Tudo pronto: conclui.
    pub fn atualizar_preparo(&mut self, p: Preparo) -> Vec<Pedido> {
        let terminou = p.tudo && !self.preparo.tudo;
        self.preparo = p;
        if self.fase == Fase::Atualizando && (terminou || self.preparo.tudo) {
            return vec![Pedido::Concluir];
        }
        vec![]
    }
}

// --- NetworkManager (nmcli) -------------------------------------------------------------------------

/// Separa uma linha do `nmcli -t` (campos com ':' e '\' escapados por '\').
pub fn campos_nmcli(linha: &str) -> Vec<String> {
    let mut v = vec![String::new()];
    let mut esc = false;
    for c in linha.chars() {
        if esc {
            v.last_mut().unwrap().push(c);
            esc = false;
        } else if c == '\\' {
            esc = true;
        } else if c == ':' {
            v.push(String::new());
        } else {
            v.last_mut().unwrap().push(c);
        }
    }
    v
}

/// Lê `nmcli -t -f IN-USE,SSID,SIGNAL,SECURITY device wifi list`: tira redes ocultas e repetidas
/// (fica a de sinal mais forte) e ordena: em uso primeiro, depois pelo sinal.
pub fn ler_redes(saida: &str) -> Vec<RedeVista> {
    let mut v: Vec<RedeVista> = Vec::new();
    for l in saida.lines() {
        let c = campos_nmcli(l);
        if c.len() < 4 || c[1].trim().is_empty() {
            continue;
        }
        let r = RedeVista {
            ssid: c[1].clone(),
            sinal: c[2].trim().parse::<u8>().unwrap_or(0).min(100),
            segura: !matches!(c[3].trim(), "" | "--"),
            em_uso: c[0].trim() == "*",
        };
        match v.iter_mut().find(|x| x.ssid == r.ssid) {
            Some(x) => {
                x.em_uso |= r.em_uso;
                if r.sinal > x.sinal {
                    x.sinal = r.sinal;
                    x.segura = r.segura;
                }
            }
            None => v.push(r),
        }
    }
    v.sort_by(|a, b| {
        b.em_uso
            .cmp(&a.em_uso)
            .then(b.sinal.cmp(&a.sinal))
            .then(a.ssid.cmp(&b.ssid))
    });
    v
}

/// Mensagem curta para a tela a partir do erro do nmcli.
pub fn erro_conexao(stderr: &str) -> String {
    let t = stderr.trim();
    if t.contains("Secrets were required")
        || t.contains("802-11-wireless-security.psk")
        || t.contains("psk: property is invalid")
    {
        return "Senha incorreta".into();
    }
    if t.contains("No network with SSID") {
        return "A rede sumiu: chegue mais perto do roteador e procure de novo".into();
    }
    if t.contains("Not authorized") || t.contains("not authorized") {
        return "Sem permissão para mudar a rede (polkit)".into();
    }
    if t.contains("Timeout") || t.contains("timed out") {
        return "O roteador não respondeu a tempo".into();
    }
    let l = t
        .lines()
        .rev()
        .find(|l| !l.trim().is_empty())
        .unwrap_or("falhou")
        .trim();
    l.strip_prefix("Error: ").unwrap_or(l).to_string()
}

/// Marca de "primeira vez feita" (na pasta do usuário: a interface roda como rhos).
pub fn marca_feita() -> PathBuf {
    if let Some(d) = std::env::var_os("RHOS_UI_ESTADO") {
        return PathBuf::from(d).join("primeiro-boot-feito");
    }
    let casa = std::env::var_os("HOME")
        .map(PathBuf::from)
        .unwrap_or_else(|| PathBuf::from("/var/home/rhos"));
    casa.join(".local/state/rhos/primeiro-boot-feito")
}

#[cfg(test)]
mod testes {
    use super::*;

    fn rede(ssid: &str, sinal: u8, segura: bool) -> RedeVista {
        RedeVista {
            ssid: ssid.into(),
            sinal,
            segura,
            em_uso: false,
        }
    }

    fn na_lista() -> Primeiro {
        let mut p = Primeiro::default();
        assert_eq!(
            p.entrada(Entrada::A),
            vec![Pedido::Procurar],
            "A nas boas-vindas vai para o Wi-Fi e procura"
        );
        assert_eq!(p.fase, Fase::Wifi);
        p.resposta(Resposta::Redes(Ok(vec![
            rede("Casa", 80, true),
            rede("Aberta", 40, false),
        ])));
        p
    }

    #[test]
    fn ordem_boas_vindas_wifi_atualizando() {
        let mut p = na_lista();
        assert!(!p.procurando);
        // Casa é segura: abre o teclado
        assert!(p.entrada(Entrada::A).is_empty());
        assert!(matches!(p.wifi, FaseWifi::Senha { .. }));
        for c in "segredo1".chars() {
            p.entrada(Entrada::Caractere(c));
        }
        assert_eq!(
            p.entrada(Entrada::Mais),
            vec![Pedido::Conectar {
                ssid: "Casa".into(),
                senha: Some("segredo1".into())
            }]
        );
        assert!(matches!(p.wifi, FaseWifi::Conectando { .. }));
        assert_eq!(
            p.resposta(Resposta::Conexao(Ok(()))),
            vec![Pedido::IniciarPreparo]
        );
        assert_eq!(p.fase, Fase::Atualizando);
        assert_eq!(p.conectado.as_deref(), Some("Casa"));
        let feito = Preparo {
            feitas: vec![true; 4],
            linha: None,
            tudo: true,
            progresso: vec![],
        };
        assert_eq!(
            p.atualizar_preparo(feito),
            vec![Pedido::Concluir],
            "só termina quando o preparo acaba"
        );
    }

    #[test]
    fn senha_curta_nao_conecta_x_apaga_e_b_volta() {
        let mut p = na_lista();
        p.entrada(Entrada::A);
        p.entrada(Entrada::Caractere('a'));
        assert!(
            p.entrada(Entrada::Mais).is_empty(),
            "WPA2 pede 8 caracteres"
        );
        p.entrada(Entrada::X);
        let FaseWifi::Senha { texto, .. } = &p.wifi else {
            panic!()
        };
        assert!(texto.is_empty(), "X apaga (como na 2.x)");
        p.entrada(Entrada::B);
        assert_eq!(p.wifi, FaseWifi::Lista, "B volta à lista");
    }

    #[test]
    fn rede_aberta_conecta_direto_e_erro_volta_a_procurar() {
        let mut p = na_lista();
        p.entrada(Entrada::Baixo);
        assert_eq!(
            p.entrada(Entrada::A),
            vec![Pedido::Conectar {
                ssid: "Aberta".into(),
                senha: None
            }]
        );
        p.resposta(Resposta::Conexao(Err(
            "O roteador não respondeu a tempo".into()
        )));
        assert!(matches!(p.wifi, FaseWifi::Erro { .. }));
        assert_eq!(p.entrada(Entrada::B), vec![Pedido::Procurar]);
        assert_eq!(p.wifi, FaseWifi::Lista);
    }

    #[test]
    fn ja_conectado_mostra_continuar_no_topo() {
        let mut p = Primeiro::default();
        p.entrada(Entrada::A);
        let mut casa = rede("Casa", 70, true);
        casa.em_uso = true;
        p.resposta(Resposta::Redes(Ok(vec![casa])));
        assert_eq!(p.itens()[0], ItemLista::Continuar("Casa".into()));
        assert_eq!(p.entrada(Entrada::A), vec![Pedido::IniciarPreparo]);
        assert_eq!(p.fase, Fase::Atualizando);
    }

    #[test]
    fn teclado_pelo_controle_digita_maiuscula_e_conecta() {
        let mut p = na_lista();
        p.entrada(Entrada::A);
        // linha 1 = qwerty...; Y liga as maiúsculas (como na 2.x)
        p.entrada(Entrada::Baixo);
        p.entrada(Entrada::Y);
        p.entrada(Entrada::A);
        let FaseWifi::Senha { texto, teclado, .. } = &p.wifi else {
            panic!()
        };
        assert_eq!(texto, "Q");
        assert!(teclado.maiusculas);
        // vai até a tecla Conectar (última da linha especial) e confirma com menos de 8: nada
        for _ in 0..3 {
            p.entrada(Entrada::Baixo);
        }
        p.entrada(Entrada::Esquerda); // dá a volta para a última tecla
        let FaseWifi::Senha { teclado, .. } = &p.wifi else {
            panic!()
        };
        assert_eq!(teclado.tecla(), Tecla::Ok);
        assert!(p.entrada(Entrada::A).is_empty());
    }

    #[test]
    fn toque_no_teclado_digita() {
        let mut p = na_lista();
        p.entrada(Entrada::A);
        let (x, y, w, h) = caixa_tecla(1, 0); // 'q'
        p.entrada(Entrada::Toque(x + w / 2, y + h / 2));
        let (x, y, w, h) = caixa_tecla(4, 3); // apagar
        p.entrada(Entrada::Toque(x + w / 2, y + h / 2));
        p.entrada(Entrada::Toque(
            caixa_tecla(0, 1).0 + 5,
            caixa_tecla(0, 1).1 + 5,
        )); // '2'
        let FaseWifi::Senha { texto, .. } = &p.wifi else {
            panic!()
        };
        assert_eq!(texto, "2");
    }

    #[test]
    fn teclas_nao_se_sobrepoem_e_cabem_na_tela() {
        let t = Teclado::default();
        let mut caixas = vec![];
        for (li, l) in t.linhas().iter().enumerate() {
            for ci in 0..l.len() {
                let c = caixa_tecla(li, ci);
                assert!(
                    c.0 >= 0
                        && c.0 + c.2 <= crate::estado::LARGURA
                        && c.1 + c.3 <= crate::estado::ALTURA - 50
                );
                caixas.push(c);
            }
        }
        for (i, a) in caixas.iter().enumerate() {
            for b in &caixas[i + 1..] {
                let sobrepoe =
                    a.0 < b.0 + b.2 && b.0 < a.0 + a.2 && a.1 < b.1 + b.3 && b.1 < a.1 + a.3;
                assert!(!sobrepoe, "{a:?} x {b:?}");
            }
        }
    }

    #[test]
    fn falha_do_preparo_deixa_voltar_ao_wifi_ou_seguir() {
        let mut p = Primeiro {
            fase: Fase::Atualizando,
            ..Default::default()
        };
        assert!(p.entrada(Entrada::Y).is_empty(), "sem falha não pula");
        p.atualizar_preparo(Preparo {
            feitas: vec![true, false, false, false],
            linha: Some("Sem internet para terminar: proton".into()),
            tudo: false,
            progresso: vec![],
        });
        assert!(p.preparo.falhou());
        assert_eq!(p.preparo.atual(), Some(1));
        assert_eq!(p.entrada(Entrada::Y), vec![Pedido::Concluir]);
        assert!(p.pulou);
        let mut q = Primeiro {
            fase: Fase::Atualizando,
            ..Default::default()
        };
        q.preparo.linha = Some("Sem internet para terminar: steam-cliente".into());
        assert_eq!(q.entrada(Entrada::A), vec![Pedido::Procurar]);
        assert_eq!(q.fase, Fase::Wifi);
    }

    #[test]
    fn preparo_le_marcas_e_linha() {
        let d = std::env::temp_dir().join(format!("rhos-ui-primeiro-{}", std::process::id()));
        let m = d.join("preparado");
        std::fs::create_dir_all(&m).unwrap();
        std::fs::write(m.join("steam-cliente"), "").unwrap();
        std::fs::write(
            d.join("preparo"),
            "Baixando o Proton (jogos de Windows) (2/4)\n",
        )
        .unwrap();
        let p = Preparo::ler(&m, &d.join("preparo"));
        assert_eq!(p.feitas, vec![true, false, false, false]);
        assert_eq!(p.quantas_feitas(), 1);
        assert_eq!(p.atual(), Some(1));
        assert!(!p.tudo && !p.falhou());
        std::fs::write(m.join("tudo"), "").unwrap();
        assert!(Preparo::ler(&m, &d.join("nada")).tudo);
        std::fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn nmcli_com_escape_repetidas_e_ocultas() {
        let saida = "*:Casa\\:5G:72:WPA2\n :Casa\\:5G:40:WPA2\n :Vizinho:90:WPA1 WPA2\n ::55:WPA2\n :Cafe:30:--\n :Barra\\\\X:10:\n";
        let r = ler_redes(saida);
        assert_eq!(
            r.iter().map(|x| x.ssid.as_str()).collect::<Vec<_>>(),
            ["Casa:5G", "Vizinho", "Cafe", "Barra\\X"]
        );
        assert!(r[0].em_uso && r[0].sinal == 72 && r[0].segura);
        assert!(!r[2].segura && !r[3].segura, "-- e vazio = aberta");
    }

    #[test]
    fn y_pula_o_wifi_e_vai_para_a_atualizacao() {
        let mut p = na_lista();
        assert_eq!(p.entrada(Entrada::Y), vec![Pedido::IniciarPreparo]);
        assert_eq!(p.fase, Fase::Atualizando);
    }

    #[test]
    fn wifi_das_configuracoes_b_sai_e_conectar_volta_para_a_lista() {
        let (mut p, ped) = Primeiro::config_wifi();
        assert_eq!(ped, vec![Pedido::Procurar]);
        p.resposta(Resposta::Redes(Ok(vec![rede("Aberta", 40, false)])));
        assert_eq!(
            p.entrada(Entrada::A),
            vec![Pedido::Conectar {
                ssid: "Aberta".into(),
                senha: None
            }]
        );
        assert_eq!(
            p.resposta(Resposta::Conexao(Ok(()))),
            vec![Pedido::Procurar],
            "não vai para a atualização"
        );
        assert_eq!(p.fase, Fase::Wifi);
        assert!(
            p.entrada(Entrada::Y).is_empty(),
            "sem o Pular das boas-vindas"
        );
        assert_eq!(p.entrada(Entrada::B), vec![Pedido::Fechar]);
    }

    #[test]
    fn senha_nao_aparece_no_log_dos_pedidos() {
        let p = Pedido::Conectar {
            ssid: "Casa".into(),
            senha: Some("segredo123".into()),
        };
        let log = format!("{p:?}");
        assert!(!log.contains("segredo123"), "{log}");
        assert!(log.contains("Casa") && log.contains("oculta"));
    }

    #[test]
    fn teclado_so_tem_ascii_de_senha_wpa() {
        for simbolos in [false, true] {
            for maiusculas in [false, true] {
                let t = Teclado {
                    simbolos,
                    maiusculas,
                    ..Default::default()
                };
                for l in t.linhas() {
                    for k in l {
                        if let Tecla::Letra(c) = k {
                            assert!((32..=126).contains(&(c as u32)), "{c:?}");
                        }
                    }
                }
            }
        }
        let mut p = na_lista();
        p.entrada(Entrada::A);
        p.entrada(Entrada::Caractere('ç'));
        p.entrada(Entrada::Caractere('a'));
        assert!(matches!(&p.wifi, FaseWifi::Senha { texto, .. } if texto == "a"));
    }

    #[test]
    fn erros_do_nmcli_em_portugues() {
        assert_eq!(
            erro_conexao(
                "Error: Connection activation failed: Secrets were required, but not provided.\n"
            ),
            "Senha incorreta"
        );
        assert_eq!(
            erro_conexao("Error: No network with SSID 'X' found."),
            "A rede sumiu: chegue mais perto do roteador e procure de novo"
        );
        assert_eq!(erro_conexao("Error: algo novo"), "algo novo");
    }
}
