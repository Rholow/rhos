//! Loja de apps (aba Android): busca no catálogo do F-Droid e instala o APK NATIVO (ATL), sem Android
//! por baixo e sem Play Store (decisão do dono, 20/11/2026). Lógica pura, testada no PC; quem roda o
//! `rhos-loja` é a janela, a partir dos `PedidoLoja` devolvidos aqui.
//!
//! Teclado: A = tecla, X = apagar, + = buscar, B = sair (ou voltar aos resultados). Resultados: A = instalar
//! (ou abrir, se já instalado), Y = nova busca, X = atualizar o catálogo, B = sair da loja. HOME sai sempre
//! (a janela fecha a loja e volta ao Início; 1º teste da v8: o B ia e voltava entre teclado e resultados). Toque: o 1º foca, o 2º faz o A.

use crate::estado::Entrada;
use crate::primeiro::{caixa_tecla, Tecla, Teclado};

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ItemLoja {
    pub nome: String,
    pub id: String,
    pub versao: String,
    pub mb: String,
    pub resumo: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum PedidoLoja {
    /// Baixar o índice do F-Droid e montar o catálogo local (rhos-loja atualizar).
    AtualizarCatalogo,
    Buscar(String),
    Instalar {
        id: String,
        nome: String,
    },
    /// App já instalado: abre (a janela vai para trás, como na aba Android).
    Abrir(String),
    Fechar,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum RespostaLoja {
    Catalogo(Result<String, String>),
    Resultados(Result<Vec<ItemLoja>, String>),
    Instalado(Result<String, String>),
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum FaseLoja {
    Teclado,
    Resultados,
}

#[derive(Debug, Clone)]
pub struct Loja {
    pub fase: FaseLoja,
    pub texto: String,
    pub teclado: Teclado,
    pub resultados: Vec<ItemLoja>,
    /// Último termo buscado (título dos resultados).
    pub buscado: String,
    pub foco: usize,
    /// O que está em andamento (mostrado com o girando), ex.: "Instalando NewPipe...".
    pub ocupado: Option<String>,
    pub mensagem: Option<String>,
    pub erro: bool,
    /// Ids dos apps já instalados (o cache da aba Android), para mostrar "instalado" e abrir.
    pub instalados: Vec<String>,
}

pub const MAX_BUSCA: usize = 40;
pub const VISIVEIS: usize = 5;
pub fn caixa_item(i_visivel: usize) -> (i32, i32, i32, i32) {
    (190, 160 + i_visivel as i32 * 84, 900, 74)
}

fn dentro(x: i32, y: i32, c: (i32, i32, i32, i32)) -> bool {
    x >= c.0 && x < c.0 + c.2 && y >= c.1 && y < c.1 + c.3
}

/// "nome<TAB>id<TAB>versão<TAB>MB<TAB>resumo" (saída do `rhos-loja buscar`).
pub fn ler_resultados(saida: &str) -> Vec<ItemLoja> {
    saida
        .lines()
        .filter_map(|l| {
            let c: Vec<&str> = l.split('\t').collect();
            (c.len() >= 5 && !c[0].trim().is_empty() && !c[1].trim().is_empty()).then(|| ItemLoja {
                nome: c[0].trim().into(),
                id: c[1].trim().into(),
                versao: c[2].trim().into(),
                mb: c[3].trim().into(),
                resumo: c[4].trim().into(),
            })
        })
        .collect()
}

impl Loja {
    /// Abre no teclado; sem catálogo (ou velho) já pede para atualizar enquanto a pessoa digita.
    pub fn abrir(catalogo_ok: bool, instalados: Vec<String>) -> (Self, Vec<PedidoLoja>) {
        let mut l = Self {
            fase: FaseLoja::Teclado,
            texto: String::new(),
            teclado: Teclado::default(),
            resultados: vec![],
            buscado: String::new(),
            foco: 0,
            ocupado: None,
            mensagem: None,
            erro: false,
            instalados,
        };
        if catalogo_ok {
            (l, vec![])
        } else {
            l.ocupado = Some("Baixando o catálogo do F-Droid...".into());
            (l, vec![PedidoLoja::AtualizarCatalogo])
        }
    }

    pub fn rolagem(&self) -> usize {
        self.foco.saturating_sub(VISIVEIS - 1)
    }

    pub fn instalado(&self, id: &str) -> bool {
        self.instalados.iter().any(|i| i == id)
    }

    fn buscar(&mut self) -> Vec<PedidoLoja> {
        let t = self.texto.trim().to_string();
        if t.is_empty() || self.ocupado.is_some() {
            return vec![];
        }
        self.buscado = t.clone();
        self.mensagem = None;
        self.ocupado = Some(format!("Buscando \"{t}\"..."));
        vec![PedidoLoja::Buscar(t)]
    }

    fn acao_do_foco(&mut self) -> Vec<PedidoLoja> {
        let Some(it) = self.resultados.get(self.foco).cloned() else {
            return vec![];
        };
        if self.instalado(&it.id) {
            return vec![PedidoLoja::Abrir(it.id)];
        }
        self.mensagem = None;
        self.ocupado = Some(format!(
            "Baixando e instalando {} ({} MB)...",
            it.nome, it.mb
        ));
        vec![PedidoLoja::Instalar {
            id: it.id,
            nome: it.nome,
        }]
    }

    pub fn entrada(&mut self, e: Entrada) -> Vec<PedidoLoja> {
        match self.fase {
            FaseLoja::Teclado => self.entrada_teclado(e),
            FaseLoja::Resultados => self.entrada_resultados(e),
        }
    }

    fn tecla(&mut self, t: Tecla) -> Vec<PedidoLoja> {
        match t {
            Tecla::Letra(c) if self.texto.chars().count() < MAX_BUSCA => self.texto.push(c),
            Tecla::Espaco if self.texto.chars().count() < MAX_BUSCA => self.texto.push(' '),
            Tecla::Apagar => {
                self.texto.pop();
            }
            Tecla::Maiusculas => self.teclado.maiusculas = !self.teclado.maiusculas,
            Tecla::Simbolos => self.teclado.simbolos = !self.teclado.simbolos,
            // na loja a tecla "ver" (da senha) limpa o campo
            Tecla::Ver => self.texto.clear(),
            Tecla::Ok => return self.buscar(),
            _ => {}
        }
        vec![]
    }

    fn entrada_teclado(&mut self, e: Entrada) -> Vec<PedidoLoja> {
        match e {
            Entrada::Cima | Entrada::Baixo | Entrada::Esquerda | Entrada::Direita => {
                self.teclado.mover(e)
            }
            Entrada::A => {
                let t = self.teclado.tecla();
                return self.tecla(t);
            }
            Entrada::Caractere(c) if !c.is_control() => return self.tecla(Tecla::Letra(c)),
            Entrada::X => return self.tecla(Tecla::Apagar),
            Entrada::Y => return self.tecla(Tecla::Maiusculas),
            Entrada::Mais => return self.buscar(),
            Entrada::B => {
                // com resultados de uma busca anterior, o B volta para eles; senão sai da loja
                if !self.resultados.is_empty() && self.ocupado.is_none() {
                    self.fase = FaseLoja::Resultados;
                } else {
                    return vec![PedidoLoja::Fechar];
                }
            }
            Entrada::Toque(x, y) => {
                let linhas = self.teclado.linhas();
                for (li, linha) in linhas.iter().enumerate() {
                    for (ci, t) in linha.iter().enumerate() {
                        if dentro(x, y, caixa_tecla(li, ci)) {
                            self.teclado.lin = li;
                            self.teclado.col = ci;
                            return self.tecla(*t);
                        }
                    }
                }
            }
            _ => {}
        }
        vec![]
    }

    fn entrada_resultados(&mut self, e: Entrada) -> Vec<PedidoLoja> {
        if self.ocupado.is_some() {
            // instalando: só o B (sai da loja; a instalação segue sozinha)
            return if e == Entrada::B {
                vec![PedidoLoja::Fechar]
            } else {
                vec![]
            };
        }
        let n = self.resultados.len();
        match e {
            Entrada::Cima if self.foco > 0 => self.foco -= 1,
            Entrada::Baixo if self.foco + 1 < n => self.foco += 1,
            Entrada::A => return self.acao_do_foco(),
            Entrada::Y => {
                self.fase = FaseLoja::Teclado;
                self.mensagem = None;
            }
            Entrada::B => return vec![PedidoLoja::Fechar],
            Entrada::X => {
                self.ocupado = Some("Atualizando o catálogo do F-Droid...".into());
                self.mensagem = None;
                return vec![PedidoLoja::AtualizarCatalogo];
            }
            Entrada::Toque(x, y) => {
                for (v, i) in (self.rolagem()..n).take(VISIVEIS).enumerate() {
                    if dentro(x, y, caixa_item(v)) {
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

    pub fn resposta(&mut self, r: RespostaLoja) -> Vec<PedidoLoja> {
        self.ocupado = None;
        let (m, erro) = match r {
            RespostaLoja::Catalogo(res) => match res {
                Ok(m) => (m, false),
                Err(e) => (e, true),
            },
            RespostaLoja::Resultados(res) => match res {
                Ok(v) => {
                    self.foco = 0;
                    self.fase = FaseLoja::Resultados;
                    let m = if v.is_empty() {
                        (
                            format!(
                                "Nada encontrado para \"{}\". Tente outro nome.",
                                self.buscado
                            ),
                            false,
                        )
                    } else {
                        (String::new(), false)
                    };
                    self.resultados = v;
                    if self.resultados.is_empty() {
                        self.fase = FaseLoja::Teclado;
                    }
                    m
                }
                Err(e) => (e, true),
            },
            RespostaLoja::Instalado(res) => {
                match res {
                    Ok(id) => {
                        if !self.instalado(&id) {
                            self.instalados.push(id.clone());
                        }
                        let nome = self
                            .resultados
                            .iter()
                            .find(|i| i.id == id)
                            .map(|i| i.nome.clone())
                            .unwrap_or(id);
                        (format!("{nome} instalado: aperte A para abrir (também fica na aba Android)."), false)
                    }
                    Err(e) => (e, true),
                }
            }
        };
        self.mensagem = (!m.is_empty()).then_some(m);
        self.erro = erro;
        vec![]
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    fn item(nome: &str, id: &str) -> ItemLoja {
        ItemLoja {
            nome: nome.into(),
            id: id.into(),
            versao: "1".into(),
            mb: "16.2".into(),
            resumo: "r".into(),
        }
    }

    #[test]
    fn sem_catalogo_atualiza_e_busca_pelo_teclado() {
        let (mut l, p) = Loja::abrir(false, vec![]);
        assert_eq!(p, vec![PedidoLoja::AtualizarCatalogo]);
        for c in "newpipe".chars() {
            l.entrada(Entrada::Caractere(c));
        }
        assert!(
            l.entrada(Entrada::Mais).is_empty(),
            "ocupado com o catálogo: espera"
        );
        l.resposta(RespostaLoja::Catalogo(Ok("pronto".into())));
        assert_eq!(
            l.entrada(Entrada::Mais),
            vec![PedidoLoja::Buscar("newpipe".into())]
        );
        l.resposta(RespostaLoja::Resultados(Ok(vec![
            item("NewPipe", "org.schabi.newpipe"),
            item("PipePipe", "x.y"),
        ])));
        assert_eq!(l.fase, FaseLoja::Resultados);
        assert_eq!(
            l.entrada(Entrada::A),
            vec![PedidoLoja::Instalar {
                id: "org.schabi.newpipe".into(),
                nome: "NewPipe".into()
            }]
        );
        assert!(
            l.entrada(Entrada::Baixo).is_empty() && l.foco == 0,
            "instalando: ignora"
        );
        l.resposta(RespostaLoja::Instalado(Ok("org.schabi.newpipe".into())));
        assert!(l.instalado("org.schabi.newpipe"));
        assert_eq!(
            l.entrada(Entrada::A),
            vec![PedidoLoja::Abrir("org.schabi.newpipe".into())]
        );
        l.entrada(Entrada::Y);
        assert_eq!(l.fase, FaseLoja::Teclado);
        l.entrada(Entrada::B);
        assert_eq!(
            l.fase,
            FaseLoja::Resultados,
            "B no teclado volta aos resultados"
        );
        assert_eq!(
            l.entrada(Entrada::B),
            vec![PedidoLoja::Fechar],
            "B nos resultados sai da loja"
        );
    }

    #[test]
    fn nada_encontrado_fica_no_teclado_e_b_sai() {
        let (mut l, p) = Loja::abrir(true, vec![]);
        assert!(p.is_empty());
        assert!(l.entrada(Entrada::Mais).is_empty(), "campo vazio não busca");
        l.entrada(Entrada::Caractere('z'));
        l.entrada(Entrada::Mais);
        l.resposta(RespostaLoja::Resultados(Ok(vec![])));
        assert_eq!(l.fase, FaseLoja::Teclado);
        assert!(l.mensagem.as_deref().unwrap().contains("Nada encontrado"));
        assert_eq!(l.entrada(Entrada::B), vec![PedidoLoja::Fechar]);
    }

    #[test]
    fn toque_no_teclado_e_na_lista() {
        let (mut l, _) = Loja::abrir(true, vec!["b.b".into()]);
        let (x, y, w, h) = caixa_tecla(1, 0); // "q"
        l.entrada(Entrada::Toque(x + w / 2, y + h / 2));
        assert_eq!(l.texto, "q");
        l.entrada(Entrada::Mais);
        l.resposta(RespostaLoja::Resultados(Ok(vec![
            item("A", "a.a"),
            item("B", "b.b"),
        ])));
        let (x, y, w, h) = caixa_item(1);
        assert!(
            l.entrada(Entrada::Toque(x + w / 2, y + h / 2)).is_empty(),
            "1º toque foca"
        );
        assert_eq!(
            l.entrada(Entrada::Toque(x + w / 2, y + h / 2)),
            vec![PedidoLoja::Abrir("b.b".into())]
        );
    }

    #[test]
    fn saida_do_rhos_loja() {
        let v = ler_resultados("NewPipe\torg.schabi.newpipe\t0.29.3\t16.2\tFront-end leve\nlixo\n\tsem.nome\t1\t1\tx\n");
        assert_eq!(
            v,
            vec![ItemLoja {
                nome: "NewPipe".into(),
                id: "org.schabi.newpipe".into(),
                versao: "0.29.3".into(),
                mb: "16.2".into(),
                resumo: "Front-end leve".into()
            }]
        );
    }
}
