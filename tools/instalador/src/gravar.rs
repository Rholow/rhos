//! Gravação do microSD (a mesma lógica do image/gravar-cartao.ps1, já conferida em 6 gravações):
//!   p1 FAT32 "RHOS" (2 GB): Hekate + bootloader\ini\RhOS-B.ini + switchroot\rhos-b\ + rhos\logs e rhos\apks
//!   p2 Linux (0x83, o resto): raiz.ext4 (o sistema), gravada direto e conferida por SHA-256 lendo de volta
//! Travas: só disco USB/SD/MMC, de 8 GB a 2 TB, que não seja o disco do Windows (boot/sistema); o disco é
//! conferido de novo logo antes de apagar.

use sha2::{Digest, Sha256};
use std::fs;
use std::io::{Read, Seek, SeekFrom, Write};
use std::path::{Path, PathBuf};
use std::process::Command;
use std::sync::mpsc::Sender;

#[derive(Debug, Clone, PartialEq)]
pub struct Disco {
    pub numero: u32,
    pub nome: String,
    pub tamanho: u64,
    pub bus: String,
}

impl Disco {
    pub fn gb(&self) -> f64 {
        self.tamanho as f64 / 1e9
    }
}

/// Pasta "dados" ao lado do .exe (o image/pacote.sh monta assim).
#[derive(Debug, Clone)]
pub struct Pacote {
    pub raiz: PathBuf,
    pub sha256: String,
    pub fat: PathBuf,
    pub hekate: PathBuf,
    pub versao: String,
}

pub enum Msg {
    Etapa(String),
    Log(String),
    Progresso(f32),
    Fim(Result<String, String>),
}

const GB: u64 = 1 << 30;

#[cfg(windows)]
fn sem_janela(c: &mut Command) -> &mut Command {
    use std::os::windows::process::CommandExt;
    c.creation_flags(0x0800_0000) // CREATE_NO_WINDOW: nada de console piscando
}
#[cfg(not(windows))]
fn sem_janela(c: &mut Command) -> &mut Command {
    c
}

fn powershell(script: &str) -> Result<String, String> {
    let o = sem_janela(Command::new("powershell.exe").args(["-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", script]))
        .output()
        .map_err(|e| format!("powershell: {e}"))?;
    if !o.status.success() {
        return Err(String::from_utf8_lossy(&o.stderr).trim().to_string());
    }
    Ok(String::from_utf8_lossy(&o.stdout).into_owned())
}

/// O JSON do ConvertTo-Json: um objeto (1 item) ou uma lista.
fn lista_json(t: &str) -> Vec<serde_json::Value> {
    match serde_json::from_str::<serde_json::Value>(t.trim()) {
        Ok(serde_json::Value::Array(v)) => v,
        Ok(o @ serde_json::Value::Object(_)) => vec![o],
        _ => vec![],
    }
}

/// Discos que podem ser o microSD (USB/SD/MMC, 8 GB a 2 TB, nunca o do Windows).
pub fn filtrar(v: &[serde_json::Value]) -> Vec<Disco> {
    v.iter()
        .filter(|d| !d["IsBoot"].as_bool().unwrap_or(true) && !d["IsSystem"].as_bool().unwrap_or(true))
        .filter_map(|d| {
            let bus = d["BusType"].as_str().map(str::to_string).or_else(|| d["BusType"].as_u64().map(|n| n.to_string()))?;
            Some(Disco {
                numero: d["Number"].as_u64()? as u32,
                nome: d["FriendlyName"].as_str().unwrap_or("?").trim().to_string(),
                tamanho: d["Size"].as_u64()?,
                bus,
            })
        })
        .filter(|d| matches!(d.bus.as_str(), "USB" | "SD" | "MMC" | "7" | "12" | "13"))
        .filter(|d| d.tamanho >= 8 * GB && d.tamanho <= 2048 * GB)
        .collect()
}

const CONSULTA_DISCOS: &str = "Get-Disk | Select-Object Number,FriendlyName,Size,@{n='BusType';e={[string]$_.BusType}},IsBoot,IsSystem | ConvertTo-Json -Compress";

pub fn listar() -> Result<Vec<Disco>, String> {
    Ok(filtrar(&lista_json(&powershell(CONSULTA_DISCOS)?)))
}

pub fn achar_pacote() -> Result<Pacote, String> {
    let exe = std::env::current_exe().map_err(|e| e.to_string())?;
    let base = exe.parent().ok_or("pasta do instalador")?.join("dados");
    let raiz = base.join("raiz.ext4");
    let fat = base.join("fat");
    let hekate = base.join("hekate");
    let sha256 = fs::read_to_string(base.join("raiz.ext4.sha256"))
        .ok()
        .and_then(|t| t.split_whitespace().next().map(|s| s.to_lowercase()))
        .filter(|s| s.len() == 64)
        .ok_or("faltam os dados do RhOS (pasta \"dados\" ao lado do instalador, com raiz.ext4.sha256)")?;
    if !raiz.is_file() || !fat.join("switchroot/rhos-b/bl33.bin").is_file() || !hekate.join("bootloader/sys/l4t").exists() {
        return Err("pasta \"dados\" incompleta (raiz.ext4, fat\\ e hekate\\): baixe o pacote do RhOS de novo".into());
    }
    let versao = fs::read_to_string(base.join("VERSAO")).map(|v| v.trim().to_string()).unwrap_or_else(|_| "?".into());
    Ok(Pacote { raiz, sha256, fat, hekate, versao })
}

fn copiar_dir(de: &Path, para: &Path) -> Result<(), String> {
    fs::create_dir_all(para).map_err(|e| format!("{}: {e}", para.display()))?;
    for e in fs::read_dir(de).map_err(|e| format!("{}: {e}", de.display()))?.flatten() {
        let alvo = para.join(e.file_name());
        if e.path().is_dir() {
            copiar_dir(&e.path(), &alvo)?;
        } else {
            fs::copy(e.path(), &alvo).map_err(|x| format!("{}: {x}", e.path().display()))?;
        }
    }
    Ok(())
}

fn letra_livre() -> Option<char> {
    ('R'..='Z').find(|l| !Path::new(&format!("{l}:\\")).exists())
}

fn conferir_disco(n: u32) -> Result<Disco, String> {
    let t = powershell(&format!(
        "Get-Disk -Number {n} | Select-Object Number,FriendlyName,Size,@{{n='BusType';e={{[string]$_.BusType}}}},IsBoot,IsSystem | ConvertTo-Json -Compress"
    ))?;
    filtrar(&lista_json(&t)).into_iter().next().ok_or_else(|| format!("o disco {n} não passa nas travas (não é um cartão USB/SD ou é o disco do Windows)"))
}

fn particao2(n: u32) -> Result<(u64, u64), String> {
    let t = powershell(&format!("Get-Partition -DiskNumber {n} -PartitionNumber 2 | Select-Object Offset,Size | ConvertTo-Json -Compress"))?;
    let v = lista_json(&t);
    let p = v.first().ok_or("não achei a partição 2")?;
    Ok((p["Offset"].as_u64().ok_or("Offset")?, p["Size"].as_u64().ok_or("Size")?))
}

#[cfg(windows)]
fn abrir_disco(n: u32, escrever: bool) -> std::io::Result<fs::File> {
    use std::os::windows::fs::OpenOptionsExt;
    let mut o = fs::OpenOptions::new();
    o.read(true).share_mode(3); // FILE_SHARE_READ | FILE_SHARE_WRITE
    if escrever {
        o.write(true).custom_flags(0x8000_0000); // FILE_FLAG_WRITE_THROUGH
    }
    o.open(format!(r"\\.\PhysicalDrive{n}"))
}
#[cfg(not(windows))]
fn abrir_disco(_n: u32, _escrever: bool) -> std::io::Result<fs::File> {
    Err(std::io::Error::other("só no Windows"))
}

const BLOCO: usize = 4 << 20;

pub fn instalar(p: Pacote, escolhido: Disco, tx: Sender<Msg>) {
    let r = (|| -> Result<String, String> {
        let etapa = |s: &str| {
            let _ = tx.send(Msg::Etapa(s.to_string()));
            let _ = tx.send(Msg::Log(s.to_string()));
        };
        let log = |s: String| {
            let _ = tx.send(Msg::Log(s));
        };
        let prog = |f: f32| {
            let _ = tx.send(Msg::Progresso(f));
        };

        etapa("1/5  Conferindo o cartão...");
        let d = conferir_disco(escolhido.numero)?;
        if d.tamanho != escolhido.tamanho {
            return Err("o disco mudou desde a escolha: feche e abra o instalador de novo".into());
        }
        let tam_raiz = fs::metadata(&p.raiz).map_err(|e| e.to_string())?.len();
        log(format!("Disco {}: {} ({:.1} GB, {})", d.numero, d.nome, d.gb(), d.bus));
        prog(0.01);

        etapa("2/5  Apagando e particionando (FAT32 \"RHOS\" + sistema)...");
        let letra = letra_livre().ok_or("sem letra de unidade livre de R: a Z:")?;
        let script = format!(
            "select disk {}\nclean\ncreate partition primary size=2048\nformat fs=fat32 quick label=RHOS\nactive\nassign letter={letra}\ncreate partition primary\nset id=83 override\n",
            d.numero
        );
        let tmp = std::env::temp_dir().join("rhos-diskpart.txt");
        fs::write(&tmp, script).map_err(|e| e.to_string())?;
        let o = sem_janela(Command::new("diskpart.exe").arg("/s").arg(&tmp)).output().map_err(|e| format!("diskpart: {e}"))?;
        let _ = fs::remove_file(&tmp);
        if !o.status.success() {
            return Err(format!("o diskpart falhou: {}", String::from_utf8_lossy(&o.stdout).lines().last().unwrap_or("")));
        }
        let fatp = PathBuf::from(format!("{letra}:\\"));
        for _ in 0..30 {
            if fatp.exists() {
                break;
            }
            std::thread::sleep(std::time::Duration::from_millis(500));
        }
        if !fatp.exists() {
            return Err(format!("a FAT32 não apareceu em {letra}:"));
        }
        prog(0.04);

        etapa("3/5  Copiando o Hekate e o boot do RhOS...");
        copiar_dir(&p.hekate.join("bootloader"), &fatp.join("bootloader"))?;
        let _ = fs::remove_file(fatp.join("bootloader/ini/RhOS.ini")); // entrada da 2.x
        let mut hek_bin = None;
        for e in fs::read_dir(&p.hekate).map_err(|e| e.to_string())?.flatten() {
            let n = e.file_name().to_string_lossy().into_owned();
            if e.path().is_file() && (n.starts_with("hekate_ctcaer_") && n.ends_with(".bin") || n == "payload.bin") {
                fs::copy(e.path(), fatp.join(&n)).map_err(|x| format!("{n}: {x}"))?;
                if n.starts_with("hekate_ctcaer_") {
                    hek_bin = Some(n);
                }
            }
        }
        let hek_bin = hek_bin.ok_or("o pacote não tem hekate_ctcaer_*.bin")?;
        fs::create_dir_all(fatp.join("bootloader/ini")).map_err(|e| e.to_string())?;
        fs::copy(p.fat.join("bootloader/ini/RhOS-B.ini"), fatp.join("bootloader/ini/RhOS-B.ini")).map_err(|e| e.to_string())?;
        copiar_dir(&p.fat.join("switchroot"), &fatp.join("switchroot"))?;
        fs::create_dir_all(fatp.join("rhos/logs")).map_err(|e| e.to_string())?;
        fs::create_dir_all(fatp.join("rhos/apks")).map_err(|e| e.to_string())?;
        let _ = fs::write(
            fatp.join("rhos/apks/LEIA-ME.txt"),
            "Copie aqui os arquivos .apk dos apps Android que quer instalar.\r\nNo proximo boot o RhOS instala sozinho, em segundo plano, e o app aparece na aba Android.\r\nOs arquivos ja trazidos vao para a pasta copiados (pode apagar depois).\r\n",
        );
        for f in ["bootloader/ini/RhOS-B.ini", "bootloader/sys/l4t", "switchroot/rhos-b/bl31.bin", "switchroot/rhos-b/bl33.bin", "switchroot/rhos-b/boot.scr", "switchroot/rhos-b/oled.dtb", hek_bin.as_str()] {
            if !fatp.join(f).exists() {
                return Err(format!("faltou na FAT32: {f}"));
            }
        }
        log(format!("FAT32 pronta em {letra}:"));
        prog(0.06);

        etapa("4/5  Gravando o sistema no cartão...");
        let (off, tam_p2) = particao2(d.numero)?;
        if tam_raiz > tam_p2 {
            return Err(format!("o sistema ({tam_raiz} bytes) não cabe na partição 2 ({tam_p2})"));
        }
        let mut ent = fs::File::open(&p.raiz).map_err(|e| e.to_string())?;
        let mut sai = abrir_disco(d.numero, true).map_err(|e| format!("abrir o cartão para gravar: {e}"))?;
        sai.seek(SeekFrom::Start(off)).map_err(|e| e.to_string())?;
        let mut buf = vec![0u8; BLOCO];
        let (mut feito, t0) = (0u64, std::time::Instant::now());
        loop {
            let mut n = 0;
            while n < BLOCO {
                let k = ent.read(&mut buf[n..]).map_err(|e| e.to_string())?;
                if k == 0 {
                    break;
                }
                n += k;
            }
            if n == 0 {
                break;
            }
            let n512 = n.div_ceil(512) * 512; // setor inteiro
            buf[n..n512].fill(0);
            sai.write_all(&buf[..n512]).map_err(|e| format!("gravando no cartão: {e}"))?;
            feito += n as u64;
            prog(0.06 + 0.64 * feito as f32 / tam_raiz as f32);
            if feito % (512 << 20) == 0 {
                let mbs = feito as f64 / 1e6 / t0.elapsed().as_secs_f64().max(0.1);
                let _ = tx.send(Msg::Etapa(format!("4/5  Gravando o sistema: {:.1} de {:.1} GB ({mbs:.0} MB/s)", feito as f64 / 1e9, tam_raiz as f64 / 1e9)));
            }
        }
        sai.flush().map_err(|e| e.to_string())?;
        drop(sai);

        etapa("5/5  Conferindo o que foi gravado (SHA-256)...");
        let mut leit = abrir_disco(d.numero, false).map_err(|e| format!("abrir o cartão para conferir: {e}"))?;
        leit.seek(SeekFrom::Start(off)).map_err(|e| e.to_string())?;
        let mut h = Sha256::new();
        let mut resto = tam_raiz;
        while resto > 0 {
            let pedir = (BLOCO as u64).min(resto) as usize;
            let pedir_al = pedir.div_ceil(512) * 512;
            let n = leit.read(&mut buf[..pedir_al]).map_err(|e| e.to_string())?;
            if n == 0 {
                break;
            }
            let usar = n.min(pedir);
            h.update(&buf[..usar]);
            resto -= usar as u64;
            prog(0.70 + 0.30 * (tam_raiz - resto) as f32 / tam_raiz as f32);
        }
        if resto != 0 {
            return Err(format!("a partição 2 terminou antes do esperado (faltaram {resto} bytes)"));
        }
        let obtido: String = h.finalize().iter().map(|b| format!("{b:02x}")).collect();
        if obtido != p.sha256 {
            return Err(format!("o que foi gravado não confere (SHA-256 esperado {}, lido {obtido}): grave de novo ou troque o cartão", p.sha256));
        }
        prog(1.0);
        Ok(format!("RhOS {} instalado e conferido (SHA-256 {}…). Pode ejetar o cartão ({letra}:) e ligar o Switch.", p.versao, &obtido[..16]))
    })();
    let _ = tx.send(Msg::Fim(r));
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn so_cartoes_usb_sd_e_nunca_o_disco_do_windows() {
        let j = r#"[{"Number":0,"FriendlyName":"NVMe","Size":512110190592,"BusType":"NVMe","IsBoot":true,"IsSystem":true},
                    {"Number":1,"FriendlyName":"Generic STORAGE DEVICE","Size":127865454592,"BusType":"USB","IsBoot":false,"IsSystem":false},
                    {"Number":2,"FriendlyName":"Pendrive pequeno","Size":4000000000,"BusType":"USB","IsBoot":false,"IsSystem":false},
                    {"Number":3,"FriendlyName":"HD externo","Size":4000000000000,"BusType":"USB","IsBoot":false,"IsSystem":false}]"#;
        let d = filtrar(&lista_json(j));
        assert_eq!(d.len(), 1);
        assert_eq!(d[0].numero, 1);
        // um disco só: o ConvertTo-Json devolve objeto, não lista
        let um = r#"{"Number":1,"FriendlyName":"SD","Size":64000000000,"BusType":"SD","IsBoot":false,"IsSystem":false}"#;
        assert_eq!(filtrar(&lista_json(um)).len(), 1);
    }
}
