//! Leitor do appcache/appinfo.vdf da Steam (binário), só para tirar nome e tipo dos apps da conta.
//! O arquivo pode passar de 100 MB: lê o cabeçalho, a tabela de textos (formato 29) e pula, pelo tamanho de
//! cada registro, todo app que não foi pedido. Formatos aceitos: 28 (chaves no próprio registro) e 29
//! (chaves na tabela de textos do fim do arquivo). Qualquer coisa fora do esperado: para e devolve o que leu.
//!
//! Registro: appid u32, tamanho u32 (do resto), estado u32, atualizado u32, token u64, sha1[20], mudança u32,
//! sha1 binário[20] e então o KeyValues binário (0x00 mapa, 0x01 texto, 0x02 int32, 0x08 fim do mapa...).

use std::collections::{HashMap, HashSet};
use std::io::{Read, Seek, SeekFrom};

const MAGICO_28: u32 = 0x0756_4428;
const MAGICO_29: u32 = 0x0756_4429;
/// Bytes fixos do registro depois do campo tamanho, antes do KeyValues.
const FIXO: usize = 4 + 4 + 8 + 20 + 4 + 20;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct InfoApp {
    pub nome: String,
    /// "game", "application", "tool", "dlc", "demo"... (em minúsculas)
    pub tipo: String,
}

fn u32_de<R: Read>(r: &mut R) -> Option<u32> {
    let mut b = [0u8; 4];
    r.read_exact(&mut b).ok()?;
    Some(u32::from_le_bytes(b))
}

/// Nome e tipo dos `pedidos` que estiverem no appinfo.vdf.
pub fn ler<R: Read + Seek>(r: &mut R, pedidos: &HashSet<u32>) -> HashMap<u32, InfoApp> {
    let mut saida = HashMap::new();
    let Some(magico) = u32_de(r) else {
        return saida;
    };
    if magico != MAGICO_28 && magico != MAGICO_29 {
        return saida;
    }
    let _universo = u32_de(r);
    let mut textos: Vec<String> = vec![];
    if magico == MAGICO_29 {
        let mut b = [0u8; 8];
        if r.read_exact(&mut b).is_err() {
            return saida;
        }
        let pos_textos = i64::from_le_bytes(b);
        let Ok(volta) = r.stream_position() else {
            return saida;
        };
        if pos_textos <= 0 || r.seek(SeekFrom::Start(pos_textos as u64)).is_err() {
            return saida;
        }
        let Some(n) = u32_de(r) else { return saida };
        let mut resto = vec![];
        if r.read_to_end(&mut resto).is_err() {
            return saida;
        }
        textos = resto
            .split(|&c| c == 0)
            .take(n as usize)
            .map(|t| String::from_utf8_lossy(t).into_owned())
            .collect();
        if r.seek(SeekFrom::Start(volta)).is_err() {
            return saida;
        }
    }
    while saida.len() < pedidos.len() {
        let Some(appid) = u32_de(r) else { break };
        if appid == 0 {
            break;
        }
        let Some(tam) = u32_de(r) else { break };
        let tam = tam as usize;
        if tam < FIXO {
            break;
        }
        if !pedidos.contains(&appid) {
            if r.seek(SeekFrom::Current(tam as i64)).is_err() {
                break;
            }
            continue;
        }
        let mut reg = vec![0u8; tam];
        if r.read_exact(&mut reg).is_err() {
            break;
        }
        let mut kv = Kv {
            b: &reg[FIXO..],
            i: 0,
            textos: &textos,
            v29: magico == MAGICO_29,
        };
        if let Some(info) = kv.info_comum() {
            saida.insert(appid, info);
        }
    }
    saida
}

/// Cursor sobre o KeyValues binário de um registro.
struct Kv<'a> {
    b: &'a [u8],
    i: usize,
    textos: &'a [String],
    v29: bool,
}

impl Kv<'_> {
    fn byte(&mut self) -> Option<u8> {
        let c = *self.b.get(self.i)?;
        self.i += 1;
        Some(c)
    }

    fn pular(&mut self, n: usize) -> Option<()> {
        (self.i + n <= self.b.len()).then(|| self.i += n)
    }

    fn texto(&mut self) -> Option<String> {
        let fim = self.b[self.i..].iter().position(|&c| c == 0)?;
        let t = String::from_utf8_lossy(&self.b[self.i..self.i + fim]).into_owned();
        self.i += fim + 1;
        Some(t)
    }

    fn chave(&mut self) -> Option<String> {
        if self.v29 {
            let b = self.b.get(self.i..self.i + 4)?;
            self.i += 4;
            self.textos
                .get(u32::from_le_bytes(b.try_into().ok()?) as usize)
                .cloned()
        } else {
            self.texto()
        }
    }

    /// Percorre o mapa atual; `caminho` é onde está (ex.: ["appinfo", "common"]). Guarda name/type de common.
    fn mapa(
        &mut self,
        caminho: &mut Vec<String>,
        nome: &mut Option<String>,
        tipo: &mut Option<String>,
    ) -> Option<()> {
        loop {
            let t = self.byte()?;
            if t == 0x08 {
                return Some(());
            }
            let k = self.chave()?;
            match t {
                0x00 => {
                    caminho.push(k);
                    self.mapa(caminho, nome, tipo)?;
                    caminho.pop();
                }
                0x01 => {
                    let v = self.texto()?;
                    if caminho.last().map(String::as_str) == Some("common") {
                        if k.eq_ignore_ascii_case("name") {
                            *nome = Some(v);
                        } else if k.eq_ignore_ascii_case("type") {
                            *tipo = Some(v.to_lowercase());
                        }
                    }
                }
                0x02 | 0x03 | 0x04 | 0x06 => self.pular(4)?,
                0x07 | 0x0A => self.pular(8)?,
                0x05 => {
                    // texto largo (UTF-16) terminado em 0x0000: não aparece em "common"
                    while self.b.get(self.i..self.i + 2)? != [0, 0] {
                        self.i += 2;
                    }
                    self.i += 2;
                }
                _ => return None,
            }
        }
    }

    fn info_comum(&mut self) -> Option<InfoApp> {
        let (mut nome, mut tipo) = (None, None);
        // o registro é um mapa raiz ("appinfo") sem o 0x08 final às vezes: lê o que der
        let _ = self.mapa(&mut vec![], &mut nome, &mut tipo);
        Some(InfoApp {
            nome: nome.filter(|n| !n.trim().is_empty())?,
            tipo: tipo.unwrap_or_default(),
        })
    }
}

#[cfg(test)]
pub mod testes {
    use super::*;
    use std::io::Cursor;

    /// Monta um appinfo.vdf de mentira no formato 29 (como o da Steam de 2024 em diante).
    pub fn appinfo_29(apps: &[(u32, &str, &str)]) -> Vec<u8> {
        let mut textos: Vec<String> = vec![];
        let id = |s: &str, textos: &mut Vec<String>| -> u32 {
            if let Some(i) = textos.iter().position(|t| t == s) {
                return i as u32;
            }
            textos.push(s.into());
            (textos.len() - 1) as u32
        };
        let mut corpo = vec![];
        for (appid, nome, tipo) in apps {
            let mut kv = vec![];
            kv.push(0x00);
            kv.extend(id("appinfo", &mut textos).to_le_bytes());
            kv.push(0x02);
            kv.extend(id("appid", &mut textos).to_le_bytes());
            kv.extend(appid.to_le_bytes());
            kv.push(0x00);
            kv.extend(id("common", &mut textos).to_le_bytes());
            for (k, v) in [("name", *nome), ("type", *tipo)] {
                kv.push(0x01);
                kv.extend(id(k, &mut textos).to_le_bytes());
                kv.extend(v.as_bytes());
                kv.push(0);
            }
            kv.push(0x07);
            kv.extend(id("size", &mut textos).to_le_bytes());
            kv.extend(9u64.to_le_bytes());
            kv.push(0x08); // fim de common
            kv.push(0x00);
            kv.extend(id("extended", &mut textos).to_le_bytes());
            kv.push(0x01);
            kv.extend(id("name", &mut textos).to_le_bytes());
            kv.extend(b"nao-e-o-nome\0");
            kv.push(0x08);
            kv.push(0x08); // fim de appinfo
            kv.push(0x08); // fim da raiz
            corpo.extend(appid.to_le_bytes());
            corpo.extend(((FIXO + kv.len()) as u32).to_le_bytes());
            corpo.extend(vec![0u8; FIXO]);
            corpo.extend(kv);
        }
        corpo.extend(0u32.to_le_bytes());
        let mut f = vec![];
        f.extend(MAGICO_29.to_le_bytes());
        f.extend(1u32.to_le_bytes());
        let pos_textos = (16 + corpo.len()) as i64;
        f.extend(pos_textos.to_le_bytes());
        f.extend(corpo);
        f.extend((textos.len() as u32).to_le_bytes());
        for t in textos {
            f.extend(t.as_bytes());
            f.push(0);
        }
        f
    }

    #[test]
    fn le_so_os_pedidos_e_pula_o_resto() {
        let f = appinfo_29(&[
            (620, "Portal 2", "Game"),
            (1070560, "Steam Linux Runtime", "Tool"),
            (400, "Portal", "game"),
        ]);
        let pedidos: HashSet<u32> = [620, 1070560, 999].into();
        let m = ler(&mut Cursor::new(&f), &pedidos);
        assert_eq!(m.len(), 2);
        assert_eq!(
            m[&620],
            InfoApp {
                nome: "Portal 2".into(),
                tipo: "game".into()
            }
        );
        assert_eq!(m[&1070560].tipo, "tool");
        assert!(!m.contains_key(&400), "não pedido: pulado");
    }

    #[test]
    fn arquivo_estranho_nao_quebra() {
        let pedidos: HashSet<u32> = [1].into();
        assert!(ler(&mut Cursor::new(b"lixo"), &pedidos).is_empty());
        assert!(ler(&mut Cursor::new(Vec::<u8>::new()), &pedidos).is_empty());
        let mut f = appinfo_29(&[(1, "A", "game")]);
        f.truncate(40); // cortado no meio
        assert!(ler(&mut Cursor::new(&f), &pedidos).is_empty());
    }
}
