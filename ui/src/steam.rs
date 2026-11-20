//! Biblioteca Steam NATIVA na aba Steam (pedido do dono, 20/11/2026): a interface lê os jogos instalados
//! direto dos arquivos da Steam (libraryfolders.vdf + appmanifest_*.acf) e as capas do cache da própria
//! Steam (appcache/librarycache), sem abrir o Big Picture. "Jogar" pede à Steam (motor escondido) o
//! steam://rungameid/<id>; a nuvem da Steam continua com o cliente, como sempre.

use std::fs;
use std::path::{Path, PathBuf};

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Jogo {
    pub appid: u32,
    pub nome: String,
    /// Imagem do cache da Steam (header.jpg de 460x215 de preferência: combina com o cartão deitado).
    pub capa: Option<PathBuf>,
    pub tamanho: u64,
    /// Falso = está na conta mas não neste console (A pede à Steam para instalar).
    pub instalado: bool,
}

/// Biblioteca da aba Steam: a conta (se já entrou) e os jogos.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct Biblioteca {
    /// Nome de quem entrou por último (config/loginusers.vdf); None = ninguém entrou ainda.
    pub conta: Option<String>,
    pub jogos: Vec<Jogo>,
}

/// Raiz da Steam (a mesma do rhos-steam-abrir).
pub fn raiz() -> PathBuf {
    std::env::var_os("RHOS_STEAM_ROOT")
        .map(PathBuf::from)
        .unwrap_or_else(|| {
            std::env::var_os("HOME")
                .map(PathBuf::from)
                .unwrap_or_else(|| "/var/home/rhos".into())
                .join(".local/share/Steam")
        })
}

/// Textos entre aspas de um VDF/ACF, na ordem (o formato é "chave" "valor" e chaves de bloco com {}).
fn fichas(vdf: &str) -> Vec<String> {
    let mut v = vec![];
    let mut it = vdf.chars();
    while let Some(c) = it.next() {
        if c != '"' {
            continue;
        }
        let mut s = String::new();
        while let Some(c) = it.next() {
            match c {
                '\\' => {
                    if let Some(n) = it.next() {
                        s.push(n)
                    }
                }
                '"' => break,
                o => s.push(o),
            }
        }
        v.push(s);
    }
    v
}

/// Valor da 1ª ocorrência de `chave` (sem diferença de maiúsculas, como a Steam).
fn valor(f: &[String], chave: &str) -> Option<String> {
    f.windows(2)
        .find(|w| w[0].eq_ignore_ascii_case(chave))
        .map(|w| w[1].clone())
}

/// Pastas de biblioteca do libraryfolders.vdf (a própria raiz sempre entra).
pub fn bibliotecas(raiz: &Path) -> Vec<PathBuf> {
    let mut v = vec![raiz.to_path_buf()];
    let t = fs::read_to_string(raiz.join("steamapps/libraryfolders.vdf")).unwrap_or_default();
    let f = fichas(&t);
    for w in f.windows(2) {
        if w[0].eq_ignore_ascii_case("path") {
            let p = PathBuf::from(&w[1]);
            if !v.contains(&p) {
                v.push(p);
            }
        }
    }
    v
}

/// Ferramentas que a Steam instala como "apps" e que não são jogos (Proton, runtimes, redistribuíveis).
fn ferramenta(appid: u32, nome: &str) -> bool {
    const IDS: [u32; 6] = [228980, 1070560, 1391110, 1628350, 1493710, 4185400];
    IDS.contains(&appid)
        || nome.starts_with("Proton")
        || nome.starts_with("Steam Linux Runtime")
        || nome.starts_with("Steamworks Common")
        || nome.starts_with("SteamVR")
}

/// Um appmanifest_<id>.acf → jogo, se estiver instalado por inteiro (StateFlags com o bit 4).
pub fn ler_manifesto(acf: &str) -> Option<(u32, String, u64)> {
    let f = fichas(acf);
    let appid: u32 = valor(&f, "appid")?.parse().ok()?;
    let nome = valor(&f, "name").filter(|n| !n.trim().is_empty())?;
    let estado: u32 = valor(&f, "StateFlags")
        .and_then(|s| s.parse().ok())
        .unwrap_or(0);
    if estado & 4 == 0 || ferramenta(appid, &nome) {
        return None;
    }
    let tamanho = valor(&f, "SizeOnDisk")
        .and_then(|s| s.parse().ok())
        .unwrap_or(0);
    Some((appid, nome, tamanho))
}

/// Capa do jogo no cache da Steam. Formatos conhecidos: librarycache/<id>_header.jpg (antigo) e
/// librarycache/<id>/header.jpg, às vezes numa subpasta com hash (cliente de 2024 em diante).
pub fn capa(raiz: &Path, appid: u32) -> Option<PathBuf> {
    let cache = raiz.join("appcache/librarycache");
    let nomes = [
        "header.jpg",
        "library_header.jpg",
        "library_hero.jpg",
        "library_600x900.jpg",
    ];
    for n in nomes {
        let antigo = cache.join(format!("{appid}_{n}"));
        if antigo.is_file() {
            return Some(antigo);
        }
        let pasta = cache.join(appid.to_string());
        if pasta.join(n).is_file() {
            return Some(pasta.join(n));
        }
        if let Ok(r) = fs::read_dir(&pasta) {
            for e in r.flatten() {
                let p = e.path().join(n);
                if p.is_file() {
                    return Some(p);
                }
            }
        }
    }
    None
}

/// Jogos instalados em todas as bibliotecas, em ordem alfabética.
pub fn jogos(raiz: &Path) -> Vec<Jogo> {
    let mut v: Vec<Jogo> = vec![];
    for b in bibliotecas(raiz) {
        let Ok(r) = fs::read_dir(b.join("steamapps")) else {
            continue;
        };
        for e in r.flatten() {
            let n = e.file_name().to_string_lossy().into_owned();
            if !(n.starts_with("appmanifest_") && n.ends_with(".acf")) {
                continue;
            }
            let Some((appid, nome, tamanho)) = fs::read_to_string(e.path())
                .ok()
                .as_deref()
                .and_then(ler_manifesto)
            else {
                continue;
            };
            if v.iter().any(|j| j.appid == appid) {
                continue;
            }
            v.push(Jogo {
                appid,
                nome,
                capa: capa(raiz, appid),
                tamanho,
                instalado: true,
            });
        }
    }
    v.sort_by_key(|j| j.nome.to_lowercase());
    v
}

/// Quem entrou na Steam neste console (o mais recente do config/loginusers.vdf).
pub fn conta(raiz: &Path) -> Option<String> {
    let t = fs::read_to_string(raiz.join("config/loginusers.vdf")).ok()?;
    let f = fichas(&t);
    // blocos "<steamid64>" { "AccountName" .. "PersonaName" .. "MostRecent" "1" }
    let mut nomes: Vec<(String, bool)> = vec![];
    let mut atual: Option<(String, bool)> = None;
    for w in f.windows(2) {
        if w[0].len() == 17 && w[0].chars().all(|c| c.is_ascii_digit()) {
            if let Some(a) = atual.take() {
                nomes.push(a);
            }
            atual = Some((String::new(), false));
        } else if let Some(a) = atual.as_mut() {
            if w[0].eq_ignore_ascii_case("PersonaName")
                || (a.0.is_empty() && w[0].eq_ignore_ascii_case("AccountName"))
            {
                a.0 = w[1].clone();
            } else if w[0].eq_ignore_ascii_case("MostRecent") && w[1] == "1" {
                a.1 = true;
            }
        }
    }
    nomes.extend(atual);
    nomes.retain(|(n, _)| !n.is_empty());
    nomes
        .iter()
        .find(|(_, r)| *r)
        .or(nomes.first())
        .map(|(n, _)| n.clone())
}

/// Apps da conta que a Steam já conhece: cada um tem a pasta das capas em appcache/librarycache/<appid>
/// (a Steam baixa as capas de toda a biblioteca depois do login).
fn apps_do_cache(raiz: &Path) -> Vec<u32> {
    fs::read_dir(raiz.join("appcache/librarycache"))
        .map(|r| {
            r.flatten()
                .filter_map(|e| {
                    let n = e.file_name().to_string_lossy().into_owned();
                    // pasta nova (<id>/) ou arquivo antigo (<id>_header.jpg)
                    n.split(['_', '.'])
                        .next()
                        .and_then(|i| i.parse::<u32>().ok())
                })
                .collect::<std::collections::BTreeSet<u32>>()
                .into_iter()
                .collect()
        })
        .unwrap_or_default()
}

/// Biblioteca completa: instalados (manifestos) + jogos da conta ainda não instalados (cache de capas +
/// nome e tipo do appinfo.vdf; só o que for "game"). Instalados primeiro, cada grupo em ordem alfabética.
/// Cache do RhOS para a Steam: biblioteca.tsv (jogos da conta, do rhos-steam) e capas/<appid>.jpg.
pub fn cache_rhos() -> PathBuf {
    std::env::var_os("HOME")
        .map(PathBuf::from)
        .unwrap_or_else(|| "/var/home/rhos".into())
        .join(".cache/rhos/steam")
}

/// Sessão do rhos-steam (login pelo QR da interface): ~/.local/share/rhos/steam/sessao.json.
pub fn arquivo_sessao() -> PathBuf {
    std::env::var_os("HOME")
        .map(PathBuf::from)
        .unwrap_or_else(|| "/var/home/rhos".into())
        .join(".local/share/rhos/steam/sessao.json")
}

/// Conta da sessão do rhos-steam (campo "Conta" do sessao.json; o token nunca é lido aqui).
pub fn conta_da_sessao(arquivo: &Path) -> Option<String> {
    let t = fs::read_to_string(arquivo).ok()?;
    let v: serde_json::Value = serde_json::from_str(&t).ok()?;
    v.get("Conta")?
        .as_str()
        .filter(|c| !c.is_empty())
        .map(String::from)
}

/// Jogos da conta guardados pelo rhos-steam biblioteca ("appid<TAB>nome").
pub fn ler_cache_biblioteca(cache: &Path) -> Vec<(u32, String)> {
    fs::read_to_string(cache.join("biblioteca.tsv"))
        .unwrap_or_default()
        .lines()
        .filter_map(|l| {
            let (id, nome) = l.split_once('\t')?;
            Some((id.trim().parse().ok()?, nome.trim().to_string())).filter(|(_, n)| !n.is_empty())
        })
        .collect()
}

pub fn biblioteca(raiz: &Path) -> Biblioteca {
    biblioteca_com(raiz, &cache_rhos(), &arquivo_sessao())
}

/// Biblioteca: instalados (manifestos da Steam) + jogos da conta (rhos-steam, login pelo QR da interface) +
/// os que a Steam oficial já conhece (cache de capas + appinfo.vdf). Capas do cache da Steam ou baixadas do
/// CDN para cache/capas. Instalados primeiro; o resto em ordem alfabética.
pub fn biblioteca_com(raiz: &Path, cache: &Path, sessao: &Path) -> Biblioteca {
    let mut jogos = jogos(raiz);
    let mut fora: Vec<Jogo> = ler_cache_biblioteca(cache)
        .into_iter()
        .filter(|(id, nome)| !jogos.iter().any(|j| j.appid == *id) && !ferramenta(*id, nome))
        .map(|(appid, nome)| Jogo {
            appid,
            nome,
            capa: capa(raiz, appid),
            tamanho: 0,
            instalado: false,
        })
        .collect();
    let candidatos: std::collections::HashSet<u32> = apps_do_cache(raiz)
        .into_iter()
        .filter(|id| !jogos.iter().any(|j| j.appid == *id) && !fora.iter().any(|j| j.appid == *id))
        .collect();
    if !candidatos.is_empty() {
        if let Ok(f) = fs::File::open(raiz.join("appcache/appinfo.vdf")) {
            let info = crate::appinfo::ler(&mut std::io::BufReader::new(f), &candidatos);
            fora.extend(
                info.into_iter()
                    .filter(|(id, i)| i.tipo == "game" && !ferramenta(*id, &i.nome))
                    .map(|(appid, i)| Jogo {
                        appid,
                        nome: i.nome,
                        capa: capa(raiz, appid),
                        tamanho: 0,
                        instalado: false,
                    }),
            );
        }
    }
    fora.sort_by_key(|j| j.nome.to_lowercase());
    jogos.extend(fora);
    for j in jogos.iter_mut().filter(|j| j.capa.is_none()) {
        let baixada = cache.join(format!("capas/{}.jpg", j.appid));
        if baixada.is_file() {
            j.capa = Some(baixada);
        }
    }
    Biblioteca {
        conta: conta_da_sessao(sessao).or_else(|| conta(raiz)),
        jogos,
    }
}

/// "Assinatura" barata das bibliotecas (datas das pastas steamapps e do cache de capas): a janela só relê
/// os manifestos quando ela muda (a Steam regrava o .acf com rename, o que muda a data da pasta).
pub fn assinatura(raiz: &Path) -> Vec<Option<std::time::SystemTime>> {
    let mut v: Vec<Option<std::time::SystemTime>> = bibliotecas(raiz)
        .iter()
        .map(|b| {
            fs::metadata(b.join("steamapps"))
                .and_then(|m| m.modified())
                .ok()
        })
        .collect();
    for f in [
        raiz.join("appcache/librarycache"),
        raiz.join("appcache/appinfo.vdf"),
        raiz.join("config/loginusers.vdf"),
        cache_rhos().join("biblioteca.tsv"),
        cache_rhos().join("capas"),
        arquivo_sessao(),
    ] {
        v.push(fs::metadata(f).and_then(|m| m.modified()).ok());
    }
    v
}

#[cfg(test)]
mod testes {
    use super::*;

    const ACF: &str = r#""AppState"
{
	"appid"		"620"
	"universe"		"1"
	"name"		"Portal 2"
	"StateFlags"		"4"
	"installdir"		"Portal 2"
	"SizeOnDisk"		"12884901888"
}"#;

    #[test]
    fn le_manifestos_e_pula_ferramentas_e_incompletos() {
        assert_eq!(
            ler_manifesto(ACF),
            Some((620, "Portal 2".into(), 12884901888))
        );
        assert_eq!(
            ler_manifesto(&ACF.replace("\"4\"", "\"1026\"")),
            None,
            "baixando: StateFlags sem o bit 4"
        );
        assert_eq!(
            ler_manifesto(&ACF.replace("\"4\"", "\"6\"")).map(|j| j.0),
            Some(620),
            "4|2 = instalado"
        );
        assert_eq!(ler_manifesto(&ACF.replace("620", "228980")), None);
        assert_eq!(
            ler_manifesto(&ACF.replace("Portal 2\"\n", "Proton 9.0\"\n")),
            None
        );
        assert_eq!(fichas(r#""a" "b \"c\"""#), vec!["a", "b \"c\""]);
    }

    #[test]
    fn bibliotecas_jogos_e_capas() {
        let d = std::env::temp_dir().join(format!("rhos-steam-ui-{}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        let raiz = d.join("Steam");
        let outra = d.join("cartao");
        fs::create_dir_all(raiz.join("steamapps")).unwrap();
        fs::create_dir_all(outra.join("steamapps")).unwrap();
        fs::write(
            raiz.join("steamapps/libraryfolders.vdf"),
            format!(
                "\"libraryfolders\"\n{{\n\t\"0\"\n\t{{\n\t\t\"path\"\t\t\"{}\"\n\t}}\n\t\"1\"\n\t{{\n\t\t\"path\"\t\t\"{}\"\n\t}}\n}}\n",
                raiz.display(),
                outra.display()
            ),
        )
        .unwrap();
        fs::write(raiz.join("steamapps/appmanifest_620.acf"), ACF).unwrap();
        fs::write(
            outra.join("steamapps/appmanifest_400.acf"),
            ACF.replace("620", "400").replace("Portal 2", "Portal"),
        )
        .unwrap();
        fs::write(outra.join("steamapps/appmanifest_x.acf"), "lixo").unwrap();
        let lc = raiz.join("appcache/librarycache");
        fs::create_dir_all(lc.join("620/abc123")).unwrap();
        fs::write(lc.join("620/abc123/header.jpg"), b"x").unwrap();
        fs::write(lc.join("400_header.jpg"), b"x").unwrap();
        assert_eq!(bibliotecas(&raiz).len(), 2, "a raiz não se repete");
        let j = jogos(&raiz);
        assert_eq!(
            j.iter().map(|j| j.nome.as_str()).collect::<Vec<_>>(),
            ["Portal", "Portal 2"]
        );
        assert_eq!(
            j[0].capa.as_deref(),
            Some(lc.join("400_header.jpg").as_path())
        );
        assert_eq!(
            j[1].capa.as_deref(),
            Some(lc.join("620/abc123/header.jpg").as_path())
        );
        assert_eq!(capa(&raiz, 999), None);
        // biblioteca: sem login nem appinfo, só os instalados
        let b = biblioteca(&raiz);
        assert_eq!(b.conta, None);
        assert_eq!(b.jogos.len(), 2);
        // com login e um jogo da conta (capa no cache + appinfo) que não está instalado
        fs::create_dir_all(raiz.join("config")).unwrap();
        fs::write(
            raiz.join("config/loginusers.vdf"),
            "\"users\"\n{\n\t\"76561198000000001\"\n\t{\n\t\t\"AccountName\"\t\t\"conta1\"\n\t\t\"PersonaName\"\t\t\"Rho\"\n\t\t\"MostRecent\"\t\t\"1\"\n\t}\n}\n",
        )
        .unwrap();
        fs::create_dir_all(lc.join("70")).unwrap();
        fs::create_dir_all(lc.join("1070560")).unwrap();
        fs::write(
            raiz.join("appcache/appinfo.vdf"),
            crate::appinfo::testes::appinfo_29(&[
                (70, "Half-Life", "game"),
                (1070560, "Steam Linux Runtime", "tool"),
            ]),
        )
        .unwrap();
        let b = biblioteca(&raiz);
        assert_eq!(b.conta.as_deref(), Some("Rho"));
        assert_eq!(
            b.jogos
                .iter()
                .map(|j| (j.nome.as_str(), j.instalado))
                .collect::<Vec<_>>(),
            [("Portal", true), ("Portal 2", true), ("Half-Life", false)],
            "instalados primeiro; ferramenta fora"
        );
        fs::remove_dir_all(&d).unwrap();
    }

    #[cfg(test)]
    mod testes_conta {
        use super::*;

        #[test]
        fn biblioteca_da_conta_pelo_rhos_steam() {
            let d = std::env::temp_dir().join(format!("rhos-steam-conta-{}", std::process::id()));
            let _ = fs::remove_dir_all(&d);
            let (raiz, cache) = (d.join("Steam"), d.join("cache"));
            fs::create_dir_all(raiz.join("steamapps")).unwrap();
            fs::create_dir_all(cache.join("capas")).unwrap();
            let sessao = d.join("sessao.json");
            assert_eq!(biblioteca_com(&raiz, &cache, &sessao).conta, None);
            fs::write(
                &sessao,
                r#"{"Conta":"rho","RefreshToken":"x","SalvoEm":"2026-11-20T00:00:00+00:00"}"#,
            )
            .unwrap();
            fs::write(cache.join("biblioteca.tsv"), "70\tHalf-Life\n228980\tSteamworks Common Redistributables\nlixo\n20\tTeam Fortress Classic\n").unwrap();
            fs::write(cache.join("capas/70.jpg"), b"x").unwrap();
            let b = biblioteca_com(&raiz, &cache, &sessao);
            assert_eq!(b.conta.as_deref(), Some("rho"));
            assert_eq!(
                b.jogos
                    .iter()
                    .map(|j| (j.appid, j.instalado))
                    .collect::<Vec<_>>(),
                [(70, false), (20, false)],
                "ferramenta fora, ordem alfabética"
            );
            assert_eq!(
                b.jogos[0].capa.as_deref(),
                Some(cache.join("capas/70.jpg").as_path())
            );
            assert_eq!(b.jogos[1].capa, None);
            fs::remove_dir_all(&d).unwrap();
        }
    }
}
