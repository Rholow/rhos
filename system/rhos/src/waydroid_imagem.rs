//! rhos waydroid-imagem instalar|atualizar|restaurar|estado|android-id: imagem Android do RhOS (ADR 0005),
//! LineageOS 20 GAPPS + vendor MAINLINE dos canais OTA do Waydroid, cada zip conferido pelo SHA-256 que o
//! próprio canal publica. Porta de android/waydroid/rhos-waydroid-imagem.
//! Instala em /var/lib/rhos/waydroid-extra/images (o /etc/waydroid-extra é link para lá: o /etc da imagem
//! bootc é copiado a cada atualização). A escolha fica fixada em /etc/rhos/waydroid-imagem.conf.
//! O download usa o curl do sistema. Testes: RHOS_OTA (aceita file://), RHOS_WD_EXTRA, RHOS_ETC,
//! RHOS_CACHE e RHOS_WAYDROID (o COMANDO waydroid, como no script).

use sha2::{Digest, Sha256};
use std::fs;
use std::io::Read;
use std::path::{Path, PathBuf};
use std::process::Command;

const VERSAO: &str = "20"; // LineageOS 20 = Android 13 (ADR 0005)

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Entrada {
    pub id: String,
    pub url: String,
    pub arquivo: String,
}

struct Ctx {
    ota: String,
    teste: bool,
    extra: PathBuf,
    etc: PathBuf,
    cache: PathBuf,
    waydroid: String,
}

const TIPOS: [(&str, &str, &str); 2] = [
    (
        "system",
        "system/lineage/waydroid_arm64/GAPPS.json",
        "system.img",
    ),
    (
        "vendor",
        "vendor/waydroid_arm64/MAINLINE.json",
        "vendor.img",
    ),
];

impl Ctx {
    fn novo() -> Self {
        Self {
            teste: std::env::var_os("RHOS_OTA").is_some(),
            ota: std::env::var("RHOS_OTA").unwrap_or_else(|_| "https://ota.waydro.id".into()),
            extra: PathBuf::from(
                std::env::var("RHOS_WD_EXTRA")
                    .unwrap_or_else(|_| "/var/lib/rhos/waydroid-extra".into()),
            ),
            etc: PathBuf::from(std::env::var("RHOS_ETC").unwrap_or_else(|_| "/etc/rhos".into())),
            cache: PathBuf::from(
                std::env::var("RHOS_CACHE").unwrap_or_else(|_| "/var/cache/rhos/waydroid".into()),
            ),
            waydroid: std::env::var("RHOS_WAYDROID").unwrap_or_else(|_| "waydroid".into()),
        }
    }
    fn imagens(&self) -> PathBuf {
        self.extra.join("images")
    }
    fn anterior(&self) -> PathBuf {
        self.extra.join("images.anterior")
    }
    fn fixada(&self) -> PathBuf {
        self.etc.join("waydroid-imagem.conf")
    }

    fn url_ok(&self, u: &str) -> bool {
        u.starts_with("https://") || (self.teste && u.starts_with("file://"))
    }

    fn curl(&self, url: &str, saida: Option<&Path>) -> Result<Vec<u8>, String> {
        if !self.url_ok(url) {
            return Err(format!("URL recusada (só https): {url}"));
        }
        let mut c = Command::new("curl");
        c.args([
            "-fsSL",
            "--proto",
            if self.teste { "=https,file" } else { "=https" },
            "--retry",
            "3",
            "--connect-timeout",
            "30",
        ]);
        if let Some(s) = saida {
            c.arg("-o").arg(s);
        }
        let o = c.arg(url).output().map_err(|e| format!("curl: {e}"))?;
        if !o.status.success() {
            return Err(format!("falha ao baixar {url}"));
        }
        Ok(o.stdout)
    }
}

/// A mais nova da versão 20 com sha256 de 64 caracteres e URL aceita.
pub fn escolher(tipo: &str, json: &str, url_ok: impl Fn(&str) -> bool) -> Result<Entrada, String> {
    let v: serde_json::Value =
        serde_json::from_str(json).map_err(|e| format!("canal {tipo}: JSON inválido: {e}"))?;
    let lista = v["response"]
        .as_array()
        .ok_or_else(|| format!("canal {tipo}: sem \"response\""))?;
    let texto = |e: &serde_json::Value, k: &str| match &e[k] {
        serde_json::Value::String(s) => s.clone(),
        serde_json::Value::Number(n) => n.to_string(),
        _ => String::new(),
    };
    lista
        .iter()
        .filter(|e| {
            texto(e, "version").split('.').next() == Some(VERSAO)
                && texto(e, "id").len() == 64
                && url_ok(&texto(e, "url"))
        })
        .max_by_key(|e| texto(e, "datetime").parse::<i64>().unwrap_or(0))
        .map(|e| Entrada {
            id: texto(e, "id"),
            url: texto(e, "url"),
            arquivo: Path::new(&texto(e, "filename"))
                .file_name()
                .map(|n| n.to_string_lossy().into_owned())
                .unwrap_or_default(),
        })
        .ok_or_else(|| {
            format!("o canal {tipo} não tem mais a LineageOS {VERSAO}: atualizar o ADR 0005")
        })
}

fn sha256(p: &Path) -> std::io::Result<String> {
    let mut f = fs::File::open(p)?;
    let mut h = Sha256::new();
    let mut buf = vec![0u8; 1 << 20];
    loop {
        let n = f.read(&mut buf)?;
        if n == 0 {
            break;
        }
        h.update(&buf[..n]);
    }
    Ok(h.finalize().iter().map(|b| format!("{b:02x}")).collect())
}

fn ler_fixada(c: &Ctx) -> Vec<(String, String)> {
    fs::read_to_string(c.fixada())
        .unwrap_or_default()
        .lines()
        .filter(|l| !l.trim_start().starts_with('#'))
        .filter_map(|l| {
            l.split_once('=')
                .map(|(k, v)| (k.trim().to_string(), v.trim().to_string()))
        })
        .collect()
}

fn gravar_fixada(c: &Ctx, sel: &[(String, Entrada)]) -> Result<(), String> {
    fs::create_dir_all(&c.etc).map_err(|e| e.to_string())?;
    let mut t = String::from(
        "# gerado pelo rhos-waydroid-imagem (ADR 0005); apagar = escolher de novo no canal\n",
    );
    for (tipo, e) in sel {
        let up = tipo.to_uppercase();
        t.push_str(&format!(
            "{up}_SHA256={}\n{up}_URL={}\n{up}_ARQUIVO={}\n",
            e.id, e.url, e.arquivo
        ));
    }
    let tmp = c.fixada().with_extension("conf.tmp");
    fs::write(&tmp, t).map_err(|e| e.to_string())?;
    fs::rename(&tmp, c.fixada()).map_err(|e| e.to_string())
}

fn selecao(c: &Ctx, atualizar: bool) -> Result<Vec<(String, Entrada)>, String> {
    let fix = ler_fixada(c);
    let get = |k: &str| {
        fix.iter()
            .rev()
            .find(|(fk, _)| fk == k)
            .map(|(_, v)| v.clone())
    };
    if !atualizar
        && TIPOS
            .iter()
            .all(|(t, _, _)| get(&format!("{}_SHA256", t.to_uppercase())).is_some())
    {
        return Ok(TIPOS
            .iter()
            .map(|(t, _, _)| {
                let up = t.to_uppercase();
                (
                    t.to_string(),
                    Entrada {
                        id: get(&format!("{up}_SHA256")).unwrap_or_default(),
                        url: get(&format!("{up}_URL")).unwrap_or_default(),
                        arquivo: get(&format!("{up}_ARQUIVO"))
                            .unwrap_or_else(|| format!("{t}.zip")),
                    },
                )
            })
            .collect());
    }
    TIPOS
        .iter()
        .map(|(t, canal, _)| {
            let json =
                String::from_utf8_lossy(&c.curl(&format!("{}/{canal}", c.ota), None)?).into_owned();
            Ok((t.to_string(), escolher(t, &json, |u| c.url_ok(u))?))
        })
        .collect()
}

fn baixar(c: &Ctx, e: &Entrada) -> Result<PathBuf, String> {
    if e.arquivo.is_empty() || e.arquivo.contains('/') || e.arquivo.contains("..") {
        return Err(format!("nome de arquivo inválido: {}", e.arquivo));
    }
    let destino = c.cache.join(&e.arquivo);
    if sha256(&destino).ok().as_deref() == Some(e.id.as_str()) {
        return Ok(destino); // já no cache e íntegro
    }
    fs::create_dir_all(&c.cache).map_err(|x| x.to_string())?;
    let tmp = destino.with_extension("parcial");
    c.curl(&e.url, Some(&tmp))?;
    let got = sha256(&tmp).map_err(|x| x.to_string())?;
    if got != e.id {
        let _ = fs::remove_file(&tmp);
        return Err(format!(
            "SHA-256 NÃO CONFERE: {} (esperado {}, veio {got})",
            e.arquivo, e.id
        ));
    }
    fs::rename(&tmp, &destino).map_err(|x| x.to_string())?;
    Ok(destino)
}

/// Extrai só a imagem esperada; qualquer nome perigoso no zip recusa o zip inteiro.
fn extrair(zip_path: &Path, nome_img: &str, pasta: &Path) -> Result<(), String> {
    let f = fs::File::open(zip_path).map_err(|e| e.to_string())?;
    let mut z = zip::ZipArchive::new(f).map_err(|e| format!("{}: {e}", zip_path.display()))?;
    for i in 0..z.len() {
        let n = z
            .by_index_raw(i)
            .map_err(|e| e.to_string())?
            .name()
            .to_string();
        if n.starts_with('/') || n.split('/').any(|p| p == "..") {
            return Err(format!("caminho perigoso dentro do zip: {n}"));
        }
    }
    let mut entrada = z
        .by_name(nome_img)
        .map_err(|_| format!("{} não tem {nome_img}", zip_path.display()))?;
    let mut saida = fs::File::create(pasta.join(nome_img)).map_err(|e| e.to_string())?;
    std::io::copy(&mut entrada, &mut saida).map_err(|e| e.to_string())?;
    Ok(())
}

fn reinit(c: &Ctx) -> Result<(), String> {
    match Command::new(&c.waydroid).args(["init", "-f"]).status() {
        Ok(s) if s.success() => Ok(()),
        Ok(_) => Err("waydroid init -f falhou (rode de novo ou use 'restaurar')".into()),
        Err(_) => {
            eprintln!("rhos-waydroid-imagem: waydroid não instalado: as imagens ficam prontas para o primeiro 'waydroid init'");
            Ok(())
        }
    }
}

fn gravar_info(c: &Ctx, sel: &[(String, Entrada)]) -> Result<(), String> {
    let mut m = serde_json::Map::new();
    for (t, e) in sel {
        m.insert(
            t.clone(),
            serde_json::json!({"sha256": e.id, "url": e.url, "arquivo": e.arquivo}),
        );
    }
    fs::write(
        c.imagens().join("rhos-imagem.json"),
        serde_json::to_string_pretty(&m).unwrap_or_default(),
    )
    .map_err(|e| e.to_string())
}

/// Pasta das imagens que já vêm na imagem do sistema (padrão do Waydroid, depois de /etc/waydroid-extra).
fn pre_imagens() -> PathBuf {
    PathBuf::from(
        std::env::var("RHOS_WD_PRE").unwrap_or_else(|_| "/usr/share/waydroid-extra/images".into()),
    )
}

fn instalar(c: &Ctx, atualizar: bool) -> Result<(), String> {
    // Android já dentro da imagem e nenhuma imagem própria em /var: o Waydroid usa a de /usr/share direto
    // (sem baixar nem copiar 2 GB); "atualizar" continua baixando a mais nova para /var.
    let pre = pre_imagens();
    if !atualizar
        && !c.imagens().is_dir()
        && TIPOS.iter().all(|(_, _, img)| pre.join(img).is_file())
    {
        eprintln!(
            "rhos-waydroid-imagem: Android já vem na imagem do sistema ({}); só inicializando",
            pre.display()
        );
        let prog = crate::progresso::Progresso::da_etapa();
        prog.pct(30);
        let r = reinit(c);
        prog.pct(100);
        return r;
    }
    let sel = selecao(c, atualizar)?;
    fs::create_dir_all(&c.extra).map_err(|e| e.to_string())?;
    let novo = c.extra.join(format!("images.novo.{}", std::process::id()));
    let _ = fs::remove_dir_all(&novo);
    fs::create_dir_all(&novo).map_err(|e| e.to_string())?;
    let feito = (|| -> Result<(), String> {
        for ((tipo, e), (_, _, img)) in sel.iter().zip(TIPOS.iter()) {
            if e.id.len() != 64
                || !e
                    .id
                    .chars()
                    .all(|x| x.is_ascii_hexdigit() && !x.is_ascii_uppercase())
            {
                return Err(format!("hash inválido para {tipo}"));
            }
            let z = baixar(c, e)?;
            extrair(&z, img, &novo)?;
        }
        // troca: atual -> anterior (só uma), novo -> atual; se falhar no meio, desfaz
        let movida = c.imagens().is_dir();
        if movida {
            let _ = fs::remove_dir_all(c.anterior());
            fs::rename(c.imagens(), c.anterior()).map_err(|e| e.to_string())?;
        }
        if let Err(e) = fs::rename(&novo, c.imagens()) {
            if movida {
                let _ = fs::rename(c.anterior(), c.imagens());
            }
            return Err(e.to_string());
        }
        Ok(())
    })();
    if let Err(e) = feito {
        let _ = fs::remove_dir_all(&novo);
        return Err(e);
    }
    gravar_fixada(c, &sel)?;
    gravar_info(c, &sel)?;
    eprintln!(
        "rhos-waydroid-imagem: instalada em {}: LineageOS {VERSAO} GAPPS + vendor MAINLINE",
        c.imagens().display()
    );
    reinit(c)
}

fn restaurar(c: &Ctx) -> Result<(), String> {
    if !c.anterior().is_dir() {
        eprintln!("rhos-waydroid-imagem: não há imagem anterior para restaurar");
        return Ok(());
    }
    if c.imagens().is_dir() {
        let troca = c.extra.join("images.troca");
        fs::rename(c.imagens(), &troca).map_err(|e| e.to_string())?;
        fs::rename(c.anterior(), c.imagens()).map_err(|e| e.to_string())?;
        fs::rename(&troca, c.anterior()).map_err(|e| e.to_string())?;
    } else {
        fs::rename(c.anterior(), c.imagens()).map_err(|e| e.to_string())?;
    }
    // a fixação volta junto, senão o próximo "instalar" traria de novo a imagem desfeita
    let info: Option<serde_json::Value> = fs::read_to_string(c.imagens().join("rhos-imagem.json"))
        .ok()
        .and_then(|t| serde_json::from_str(&t).ok());
    match info {
        Some(v) => {
            let sel: Vec<(String, Entrada)> = TIPOS
                .iter()
                .map(|(t, _, _)| {
                    let s = |k: &str| v[*t][k].as_str().unwrap_or_default().to_string();
                    (t.to_string(), Entrada { id: s("sha256"), url: s("url"), arquivo: s("arquivo") })
                })
                .collect();
            gravar_fixada(c, &sel)?;
        }
        None => eprintln!("rhos-waydroid-imagem: aviso: a imagem restaurada não diz de onde veio; a fixação ficou como estava"),
    }
    eprintln!("rhos-waydroid-imagem: imagem anterior restaurada");
    reinit(c)
}

pub fn rodar(args: &[String]) -> Result<(), String> {
    let c = Ctx::novo();
    match args.first().map(String::as_str).unwrap_or("estado") {
        "instalar" => instalar(&c, false),
        "atualizar" => instalar(&c, true),
        "restaurar" => restaurar(&c),
        "estado" => {
            let fix = ler_fixada(&c);
            let g = |k: &str| {
                fix.iter()
                    .find(|(fk, _)| fk == k)
                    .map(|(_, v)| v.chars().take(16).collect::<String>())
                    .unwrap_or_else(|| "-".into())
            };
            println!(
                "fixada: system={} vendor={}",
                g("SYSTEM_SHA256"),
                g("VENDOR_SHA256")
            );
            println!(
                "anterior para rollback: {}",
                if c.anterior().is_dir() { "sim" } else { "não" }
            );
            Ok(())
        }
        "android-id" => {
            let sql = "select value from main where name = 'android_id';";
            let cmd = format!("ANDROID_RUNTIME_ROOT=/apex/com.android.runtime ANDROID_DATA=/data ANDROID_TZDATA_ROOT=/apex/com.android.tzdata ANDROID_I18N_ROOT=/apex/com.android.i18n sqlite3 /data/data/com.google.android.gsf/databases/gservices.db \"{sql}\"");
            let o = Command::new(&c.waydroid)
                .args(["shell", "--", "sh", "-c", &cmd])
                .output()
                .map_err(|e| e.to_string())?;
            let v = String::from_utf8_lossy(&o.stdout).trim().to_string();
            if !o.status.success() || v.is_empty() || !v.chars().all(|x| x.is_ascii_digit()) {
                return Err("ID ainda não existe: abra a Play Store uma vez com o Android ligado e tente de novo".into());
            }
            println!("{v}");
            Ok(())
        }
        _ => Err(
            "uso: rhos waydroid-imagem instalar | atualizar | restaurar | estado | android-id"
                .into(),
        ),
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn escolhe_a_mais_nova_da_versao_20() {
        let h = |c: char| c.to_string().repeat(64);
        let j = format!(
            r#"{{"response":[{{"datetime":100,"filename":"a.zip","id":"{}","url":"https://x/a.zip","version":"20.0"}},{{"datetime":300,"filename":"c.zip","id":"{}","url":"https://x/c.zip","version":"21.0"}},{{"datetime":200,"filename":"b.zip","id":"{}","url":"https://x/b.zip","version":"20.1"}}]}}"#,
            h('a'),
            h('c'),
            h('b')
        );
        let e = escolher("system", &j, |u| u.starts_with("https://")).unwrap();
        assert_eq!(e.arquivo, "b.zip");
        assert!(
            escolher("system", &j, |_| false).is_err(),
            "nenhuma URL aceita"
        );
    }
}
