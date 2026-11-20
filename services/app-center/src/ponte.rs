//! Ponte da Loja com o sistema:
//! - F-Droid: baixa o APK do repositório, confere o SHA-256 do índice e instala NATIVO (`rhos apk instalar`,
//!   o ATL roda cada APK como programa, sem Android por baixo: decisão do dono, 20/11/2026)
//! - instalados: `rhos apk listar`

use crate::fdroid::App;
use sha2::{Digest, Sha256};
use std::fs;
use std::io;
use std::path::{Path, PathBuf};

pub trait Executor {
    /// Roda e devolve (sucesso, stdout).
    fn rodar(&self, prog: &str, args: &[&str]) -> io::Result<(bool, String)>;
}

pub struct ExecutorReal;

impl Executor for ExecutorReal {
    fn rodar(&self, prog: &str, args: &[&str]) -> io::Result<(bool, String)> {
        let o = std::process::Command::new(prog).args(args).output()?;
        Ok((
            o.status.success(),
            String::from_utf8_lossy(&o.stdout).into_owned(),
        ))
    }
}

fn erro(m: impl Into<String>) -> io::Error {
    io::Error::other(m.into())
}

fn pacote_valido(id: &str) -> bool {
    !id.is_empty()
        && id.len() <= 255
        && id.contains('.')
        && id
            .chars()
            .all(|c| c.is_ascii_alphanumeric() || c == '.' || c == '_')
}

pub fn sha256_arquivo(p: &Path) -> io::Result<String> {
    let mut h = Sha256::new();
    let mut f = fs::File::open(p)?;
    io::copy(&mut f, &mut h)?;
    Ok(h.finalize().iter().map(|b| format!("{b:02x}")).collect())
}

pub struct Ponte<'a, E: Executor> {
    pub exec: &'a E,
    /// Onde os APKs baixados ficam até a instalação (apagados depois).
    pub cache: PathBuf,
}

/// O binário de sistema do RhOS (rhos apk instala/lista os apps nativos).
const RHOS: &str = "/usr/libexec/rhos/rhos";

impl<'a, E: Executor> Ponte<'a, E> {
    fn ok(&self, prog: &str, args: &[&str]) -> io::Result<String> {
        match self.exec.rodar(prog, args)? {
            (true, saida) => Ok(saida),
            (false, _) => Err(erro(format!("falhou: {prog} {}", args.join(" ")))),
        }
    }

    /// Instala um app do F-Droid: download -> SHA-256 do índice -> rhos apk instalar (nativo, ATL).
    pub fn instalar_fdroid(&self, app: &App) -> io::Result<()> {
        let apk = app
            .apk
            .as_ref()
            .ok_or_else(|| erro(format!("{} não tem APK no índice", app.id)))?;
        if !pacote_valido(&app.id) {
            return Err(erro(format!("pacote inválido: {}", app.id)));
        }
        fs::create_dir_all(&self.cache)?;
        // o nome do arquivo vira o id do app no rhos apk: o próprio pacote (org.exemplo.app)
        let destino = self.cache.join(format!("{}.apk", app.id));
        let destino_s = destino.to_string_lossy().into_owned();
        self.ok(
            "curl",
            &[
                "-fsSL", "--proto", "=https", "--retry", "3", "-o", &destino_s, &apk.url,
            ],
        )?;
        let conferido = sha256_arquivo(&destino)?;
        if conferido != apk.sha256 {
            let _ = fs::remove_file(&destino);
            return Err(erro(format!(
                "SHA-256 não confere para {} (esperado {}, obtido {conferido})",
                app.id, apk.sha256
            )));
        }
        let r = self.ok(RHOS, &["apk", "instalar", &destino_s, &app.nome]);
        let _ = fs::remove_file(&destino);
        r.map(|_| ())
    }

    /// Pacotes instalados pelo usuário (para a Loja mostrar "Instalado").
    pub fn instalados(&self) -> io::Result<Vec<String>> {
        // "nome<TAB>id" do rhos apk listar; o id dos apps vindos do F-Droid é o pacote
        let saida = self.ok(RHOS, &["apk", "listar"])?;
        Ok(saida
            .lines()
            .filter_map(|l| l.split('\t').nth(1))
            .map(str::trim)
            .filter(|p| pacote_valido(p))
            .map(String::from)
            .collect())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::cell::RefCell;

    /// Executor falso: grava as chamadas; "curl" escreve `conteudo` no arquivo -o.
    struct Falso {
        chamadas: RefCell<Vec<String>>,
        conteudo: Vec<u8>,
        saida_pm: String,
    }
    impl Executor for Falso {
        fn rodar(&self, prog: &str, args: &[&str]) -> io::Result<(bool, String)> {
            self.chamadas
                .borrow_mut()
                .push(format!("{prog} {}", args.join(" ")));
            if prog == "curl" {
                let i = args.iter().position(|a| *a == "-o").unwrap();
                fs::write(args[i + 1], &self.conteudo)?;
            }
            Ok((
                true,
                if args.contains(&"pm") || args == ["apk", "listar"] {
                    self.saida_pm.clone()
                } else {
                    String::new()
                },
            ))
        }
    }
    fn falso(conteudo: &[u8]) -> Falso {
        Falso {
            chamadas: RefCell::new(vec![]),
            conteudo: conteudo.to_vec(),
            saida_pm: String::new(),
        }
    }
    fn app(sha: &str) -> App {
        App {
            id: "org.exemplo.app".into(),
            nome: "Ex".into(),
            resumo: String::new(),
            licenca: None,
            categorias: vec![],
            versao: Some("1.0".into()),
            versao_codigo: 7,
            apk: Some(crate::fdroid::Apk {
                url: "https://repo/org.exemplo.app_7.apk".into(),
                sha256: sha.into(),
                tamanho: 3,
            }),
        }
    }
    fn cache(n: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("rhos-loja-{}-{n}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        d
    }
    const SHA_ABC: &str = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";

    #[test]
    fn fdroid_baixa_confere_e_instala() {
        let e = falso(b"abc");
        let p = Ponte {
            exec: &e,
            cache: cache("ok"),
        };
        p.instalar_fdroid(&app(SHA_ABC)).unwrap();
        let c = e.chamadas.borrow();
        assert!(c[0].starts_with("curl -fsSL --proto =https"));
        assert!(
            c[1].starts_with("/usr/libexec/rhos/rhos apk instalar ")
                && c[1].contains("org.exemplo.app.apk"),
            "{}",
            c[1]
        );
        assert!(
            !c.iter().any(|l| l.contains("waydroid")),
            "nativo: nada de Waydroid"
        );
        assert!(
            !p.cache.join("org.exemplo.app.apk").exists(),
            "APK apagado depois de instalar"
        );
    }

    #[test]
    fn apk_adulterado_nao_e_instalado() {
        let e = falso(b"apk-trocado");
        let p = Ponte {
            exec: &e,
            cache: cache("mau"),
        };
        let r = p.instalar_fdroid(&app(SHA_ABC));
        assert!(r.unwrap_err().to_string().contains("SHA-256 não confere"));
        assert!(!e.chamadas.borrow().iter().any(|c| c.contains("install")));
        assert!(
            !p.cache.join("org.exemplo.app.apk").exists(),
            "o arquivo adulterado é apagado"
        );
    }

    #[test]
    fn lista_instalados() {
        let e = Falso {
            saida_pm: "F-Droid\torg.fdroid.fdroid\nExemplo\tcom.exemplo\nlixo\nRuim\tx;y\n".into(),
            ..falso(b"")
        };
        let p = Ponte {
            exec: &e,
            cache: cache("pm"),
        };
        assert_eq!(
            p.instalados().unwrap(),
            vec!["org.fdroid.fdroid", "com.exemplo"]
        );
    }

    #[test]
    fn sha256_conhecido() {
        let d = cache("sha");
        fs::create_dir_all(&d).unwrap();
        fs::write(d.join("a"), b"abc").unwrap();
        assert_eq!(sha256_arquivo(&d.join("a")).unwrap(), SHA_ABC);
    }
}
