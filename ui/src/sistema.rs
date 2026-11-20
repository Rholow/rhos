//! Leituras do sistema para a barra (relógio e bateria) e execução das ações.

use crate::estado::Acao;
use crate::tela::Status;
use std::path::Path;
use std::process::{Command, Stdio};
use std::sync::Mutex;
use std::time::{Duration, Instant};

/// Último aviso de ação que falhou (a mensagem do próprio comando) e quando chegou.
static AVISO: Mutex<Option<(String, Instant)>> = Mutex::new(None);
const AVISO_DURA: Duration = Duration::from_secs(8);

pub fn avisar(m: String) {
    if let Ok(mut a) = AVISO.lock() {
        *a = Some((m, Instant::now()));
    }
}

/// Aviso ainda visível (some depois de 8 s).
pub fn aviso() -> Option<String> {
    let a = AVISO.lock().ok()?;
    a.as_ref()
        .filter(|(_, t)| t.elapsed() < AVISO_DURA)
        .map(|(m, _)| m.clone())
}

/// Andamento do preparo da 1ª vez (rhos preparar: Steam, Proton, Android), se houver.
pub fn preparo(arquivo: &Path) -> Option<String> {
    std::fs::read_to_string(arquivo)
        .ok()
        .map(|s| s.trim().to_string())
        .filter(|s| !s.is_empty())
}

/// HH:MM local. Relógio antes de 2024 = não acertado (a 2.x mostrava "--:--" e a Steam falhava no TLS).
pub fn hora() -> String {
    let agora = unsafe { libc::time(std::ptr::null_mut()) };
    let mut tm: libc::tm = unsafe { std::mem::zeroed() };
    if unsafe { libc::localtime_r(&agora, &mut tm) }.is_null() || tm.tm_year + 1900 < 2024 {
        return "--:--".into();
    }
    format!("{:02}:{:02}", tm.tm_hour, tm.tm_min)
}

/// Primeira bateria em /sys/class/power_supply (no PC sem bateria: None).
/// Bateria do CONSOLE em % e se está carregando. No Switch o power_supply tem também as baterias dos
/// Joy-Con (scope=Device, "nintendo_switch_controller_battery_*", sem capacity): 3º boot, a interface pegava
/// a de um Joy-Con e não mostrava nada. O max170xx diz status "Unknown" na tomada: carregando = status
/// Charging/Full OU um carregador (USB/Mains) com online=1.
pub fn bateria(raiz: &Path) -> Option<(u8, bool)> {
    let mut itens: Vec<_> = std::fs::read_dir(raiz.join("class/power_supply"))
        .ok()?
        .flatten()
        .map(|e| e.path())
        .collect();
    itens.sort();
    let ler = |p: &Path, n: &str| {
        std::fs::read_to_string(p.join(n))
            .map(|s| s.trim().to_string())
            .unwrap_or_default()
    };
    let tomada = itens
        .iter()
        .any(|p| matches!(ler(p, "type").as_str(), "USB" | "Mains") && ler(p, "online") == "1");
    itens.iter().find_map(|p| {
        let nome = p.file_name()?.to_string_lossy().into_owned();
        if ler(p, "type") != "Battery" || ler(p, "scope") == "Device" || nome.contains("controller")
        {
            return None;
        }
        let cap = ler(p, "capacity").parse::<u8>().ok()?.min(100);
        let st = ler(p, "status");
        Some((cap, st == "Charging" || st == "Full" || tomada))
    })
}

pub fn status() -> Status {
    Status {
        hora: hora(),
        bateria: bateria(Path::new("/sys")),
        aviso: aviso().or_else(|| preparo(Path::new("/run/rhos/preparo"))),
    }
}

/// Comando de cada ação. O perfil de energia passa pelo systemd (rhos-power-perfil@.service +
/// regra do polkit da imagem): a interface roda como usuário e o sysfs exige root.
pub fn comando(a: &Acao) -> Option<Vec<String>> {
    let v = |s: &[&str]| Some(s.iter().map(|x| x.to_string()).collect());
    match a {
        Acao::AbrirSteam => v(&["rhos-runtime", "steam", "iniciar"]),
        Acao::Jogar(id) => Some(vec![
            "rhos-runtime".into(),
            "steam".into(),
            "jogar".into(),
            id.to_string(),
        ]),
        Acao::InstalarJogo(id) => Some(vec![
            "rhos-runtime".into(),
            "steam".into(),
            "instalar".into(),
            id.to_string(),
        ]),
        Acao::FecharApps => v(&["rhos-runtime", "fechar"]),
        Acao::ValidarOcCpu => v(&[
            "systemctl",
            "start",
            "--no-block",
            "rhos-oc-validar@cpu.service",
        ]),
        // cada app nativo numa unidade própria do systemd do usuário (o HOME segurado para todas)
        Acao::AbrirApp(id) => Some(vec![
            "systemd-run".into(),
            "--user".into(),
            format!("--unit=rhos-apk-{}", unidade_de(id)),
            "--collect".into(),
            "--slice=rhos-android.slice".into(),
            "/usr/libexec/rhos/rhos".into(),
            "apk".into(),
            "abrir".into(),
            id.clone(),
        ]),
        Acao::InstalarApks => v(&["/usr/libexec/rhos/rhos", "apk", "instalar-novos"]),
        Acao::AtualizarApps => v(&["/usr/libexec/rhos/rhos", "apk", "listar"]),
        Acao::IrAba(_) => None,
        // telas da própria interface (a janela abre): nada a executar
        Acao::AbrirWifi | Acao::AbrirBluetooth | Acao::AbrirLoja | Acao::LoginSteam => None,
        Acao::Suspender => v(&["systemctl", "suspend"]),
        Acao::Desligar => v(&["systemctl", "poweroff"]),
        Acao::Reiniciar => v(&["systemctl", "reboot"]),
        Acao::PerfilEnergia(p) => Some(vec![
            "systemctl".into(),
            "start".into(),
            format!("rhos-power-perfil@{p}.service"),
        ]),
    }
}

/// Roda sem travar a interface (o filho é recolhido numa thread). RHOS_UI_SECO=1 só registra.
pub fn executar(a: &Acao) {
    let Some(cmd) = comando(a) else { return };
    eprintln!("rhos-ui: {}", cmd.join(" "));
    match a {
        Acao::AbrirApp(_) => avisar("Abrindo o app...".into()),
        Acao::InstalarApks => avisar("Instalando os APKs do cartão em segundo plano...".into()),
        Acao::AtualizarApps => avisar("Atualizando a lista de apps...".into()),
        Acao::ValidarOcCpu => {
            avisar("Validando a CPU: deixe no carregador e sem usar (~15 min)".into())
        }
        Acao::AbrirSteam => avisar("Abrindo a Steam...".into()),
        Acao::Jogar(_) => avisar("Abrindo o jogo pela Steam...".into()),
        Acao::InstalarJogo(_) => avisar("Abrindo a instalação na Steam...".into()),
        _ => {}
    }
    if std::env::var_os("RHOS_UI_SECO").is_some() {
        return;
    }
    match Command::new(&cmd[0])
        .args(&cmd[1..])
        .stderr(Stdio::piped())
        .spawn()
    {
        Ok(filho) => {
            std::thread::spawn(move || {
                if let Ok(saida) = filho.wait_with_output() {
                    if !saida.status.success() {
                        eprintln!("rhos-ui: {} terminou com {}", cmd.join(" "), saida.status);
                        // a última linha do erro do próprio comando vai para a tela (ex.: "rode rhos-steam-cliente instalar")
                        let txt = String::from_utf8_lossy(&saida.stderr);
                        let linha = txt
                            .lines()
                            .rev()
                            .find(|l| !l.trim().is_empty())
                            .unwrap_or("falhou")
                            .trim();
                        eprintln!("rhos-ui: erro: {linha}");
                        avisar(
                            linha
                                .split_once(": ")
                                .map(|(_, r)| r)
                                .unwrap_or(linha)
                                .to_string(),
                        );
                    }
                }
            });
        }
        Err(e) => avisar(format!("não consegui abrir {}: {e}", cmd[0])),
    }
}

/// Contador que muda a cada segundo (animação das rodas "girando").
pub fn quadro() -> u64 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0)
}

// --- primeira inicialização: Wi-Fi (NetworkManager) e preparo ------------------------------------------
// O usuário rhos pode mexer no Wi-Fi e iniciar o rhos-preparar pelo polkit (image/.../50-rhos.rules).

fn nmcli() -> String {
    std::env::var("RHOS_NMCLI").unwrap_or_else(|_| "nmcli".into())
}

/// Procura redes (o --rescan yes espera a varredura terminar, ~3 s).
pub fn procurar_redes() -> Result<Vec<crate::primeiro::RedeVista>, String> {
    let s = Command::new(nmcli())
        .args([
            "-t",
            "-f",
            "IN-USE,SSID,SIGNAL,SECURITY",
            "device",
            "wifi",
            "list",
            "--rescan",
            "yes",
        ])
        .output()
        .map_err(|e| format!("não consegui rodar o nmcli: {e}"))?;
    if !s.status.success() {
        let err = String::from_utf8_lossy(&s.stderr);
        return Err(if err.contains("NetworkManager is not running") {
            "O NetworkManager não está rodando".into()
        } else if err.contains("No Wi-Fi device") || err.contains("not available") {
            "Wi-Fi do console indisponível (o chip não subiu)".into()
        } else {
            crate::primeiro::erro_conexao(&err)
        });
    }
    Ok(crate::primeiro::ler_redes(&String::from_utf8_lossy(
        &s.stdout,
    )))
}

/// Conecta (cria ou troca o perfil da rede). Senha errada vira "Senha incorreta".
pub fn conectar(ssid: &str, senha: Option<&str>) -> Result<(), String> {
    // perfil antigo com a mesma rede (ex.: senha errada de antes ou do rhos/wifi.conf): sai antes
    if senha.is_some() {
        let _ = Command::new(nmcli())
            .args(["connection", "delete", "id", ssid])
            .stdout(Stdio::null())
            .stderr(Stdio::null())
            .status();
    }
    let mut a: Vec<&str> = vec!["--wait", "45", "device", "wifi", "connect", ssid];
    if let Some(p) = senha {
        a.extend(["password", p]);
    }
    let s = Command::new(nmcli())
        .args(&a)
        .stdout(Stdio::null())
        .stderr(Stdio::piped())
        .output()
        .map_err(|e| format!("não consegui rodar o nmcli: {e}"))?;
    if s.status.success() {
        // grava o perfil já (desligamento à força no 1º boot deixou o .nmconnection com 0 bytes)
        let _ = Command::new("sync").status();
        Ok(())
    } else {
        Err(crate::primeiro::erro_conexao(&String::from_utf8_lossy(
            &s.stderr,
        )))
    }
}

/// Volume do sistema pelos botões do console: 5% por toque, até 100% (wpctl, sessão PipeWire do
/// usuário). Devolve o volume novo em %, ou None se não houver saída de som.
pub fn mudar_volume(subir: bool) -> Option<u8> {
    if std::env::var_os("RHOS_UI_SECO").is_some() {
        return Some(50);
    }
    let passo = if subir { "5%+" } else { "5%-" };
    let _ = Command::new("wpctl")
        .args(["set-volume", "-l", "1.0", "@DEFAULT_AUDIO_SINK@", passo])
        .stderr(Stdio::null())
        .status();
    let o = Command::new("wpctl")
        .args(["get-volume", "@DEFAULT_AUDIO_SINK@"])
        .stderr(Stdio::null())
        .output()
        .ok()?;
    volume_do_wpctl(&String::from_utf8_lossy(&o.stdout))
}

/// "Volume: 0.45" (ou "Volume: 0.45 [MUTED]") → 45.
pub fn volume_do_wpctl(s: &str) -> Option<u8> {
    let v: f32 = s
        .trim()
        .strip_prefix("Volume:")?
        .split_whitespace()
        .next()?
        .parse()
        .ok()?;
    Some((v * 100.0).round().clamp(0.0, 100.0) as u8)
}

// --- Bluetooth (bluetoothctl) -----------------------------------------------------------------------

fn btctl(args: &[&str]) -> (bool, String) {
    let prog = std::env::var("RHOS_BLUETOOTHCTL").unwrap_or_else(|_| "bluetoothctl".into());
    match Command::new(prog).args(args).stdin(Stdio::null()).output() {
        Ok(o) => (
            o.status.success(),
            format!(
                "{}{}",
                String::from_utf8_lossy(&o.stdout),
                String::from_utf8_lossy(&o.stderr)
            ),
        ),
        Err(e) => (false, format!("bluetoothctl: {e}")),
    }
}

fn bt_info(mac: &str) -> (bool, bool) {
    crate::bt::ler_info(&btctl(&["info", mac]).1)
}

/// Lista os aparelhos (com `scan`, procura alguns segundos antes).
pub fn bt_listar(scan: bool) -> Result<Vec<crate::bt::Dispositivo>, String> {
    let (ok, saida) = btctl(&["power", "on"]);
    if !ok && saida.contains("No default controller") {
        return Err("Bluetooth do console indisponível (o chip não subiu)".into());
    }
    if scan {
        let _ = btctl(&["--timeout", "8", "scan", "on"]);
    }
    let (_, saida) = btctl(&["devices"]);
    let mut v: Vec<crate::bt::Dispositivo> = crate::bt::ler_devices(&saida)
        .into_iter()
        .map(|(mac, nome)| {
            let (pareado, conectado) = bt_info(&mac);
            crate::bt::Dispositivo {
                mac,
                nome,
                pareado,
                conectado,
            }
        })
        .collect();
    crate::bt::ordenar(&mut v);
    Ok(v)
}

/// Pareia (se preciso, sem PIN), confia e conecta. Controles: segure o botão de sincronização antes.
pub fn bt_conectar(mac: &str) -> Result<String, String> {
    let _ = btctl(&["pairable", "on"]);
    let (pareado, _) = bt_info(mac);
    if !pareado {
        let _ = btctl(&["--agent", "NoInputNoOutput", "--timeout", "25", "pair", mac]);
        if !bt_info(mac).0 {
            return Err(
                "Não pareou: deixe o aparelho em modo de pareamento e tente de novo".into(),
            );
        }
    }
    let _ = btctl(&["trust", mac]);
    let _ = btctl(&["--timeout", "15", "connect", mac]);
    if bt_info(mac).1 {
        Ok("Conectado".into())
    } else {
        Err("Pareado, mas não conectou: ligue o aparelho e aperte A de novo".into())
    }
}

pub fn bt_desconectar(mac: &str) -> Result<String, String> {
    let _ = btctl(&["disconnect", mac]);
    if bt_info(mac).1 {
        Err("Não desconectou".into())
    } else {
        Ok("Desconectado".into())
    }
}

pub fn bt_esquecer(mac: &str) -> Result<String, String> {
    let (ok, _) = btctl(&["remove", mac]);
    if ok {
        Ok("Esquecido".into())
    } else {
        Err("Não consegui esquecer".into())
    }
}

/// Biblioteca da conta pelo rhos-steam (SteamKit2, sem o cliente da Valve): grava cache/biblioteca.tsv e
/// baixa as capas que faltam do CDN público da Steam (header.jpg) para cache/capas. Roda numa thread.
pub fn steam_atualizar_biblioteca() -> Result<usize, String> {
    let o = Command::new("rhos-steam")
        .arg("biblioteca")
        .output()
        .map_err(|e| format!("rhos-steam: {e}"))?;
    if !o.status.success() {
        let e = String::from_utf8_lossy(&o.stderr);
        return Err(e.lines().last().unwrap_or("falhou").to_string());
    }
    let mut jogos: Vec<(u32, String)> = vec![];
    for l in String::from_utf8_lossy(&o.stdout).lines() {
        let Ok(v) = serde_json::from_str::<serde_json::Value>(l) else {
            continue;
        };
        let (Some(id), Some(nome)) = (v["appid"].as_u64(), v["nome"].as_str()) else {
            continue;
        };
        let nome = nome.replace(['\t', '\n', '\r'], " ");
        jogos.push((id as u32, nome));
    }
    let cache = crate::steam::cache_rhos();
    std::fs::create_dir_all(cache.join("capas")).map_err(|e| e.to_string())?;
    let t: String = jogos.iter().map(|(id, n)| format!("{id}\t{n}\n")).collect();
    let tmp = cache.join("biblioteca.tsv.tmp");
    std::fs::write(&tmp, t).map_err(|e| e.to_string())?;
    std::fs::rename(&tmp, cache.join("biblioteca.tsv")).map_err(|e| e.to_string())?;
    // capas: só as que nem a Steam oficial nem o cache têm (no máximo 300 por vez, uma de cada vez)
    let raiz = crate::steam::raiz();
    for (id, _) in jogos.iter().take(300) {
        let destino = cache.join(format!("capas/{id}.jpg"));
        if destino.is_file() || crate::steam::capa(&raiz, *id).is_some() {
            continue;
        }
        let parcial = cache.join(format!("capas/{id}.jpg.part"));
        let url = format!("https://cdn.cloudflare.steamstatic.com/steam/apps/{id}/header.jpg");
        let ok = Command::new("curl")
            .args(["-fsSL", "--proto", "=https", "--max-time", "20", "-o"])
            .arg(&parcial)
            .arg(&url)
            .status()
            .is_ok_and(|s| s.success());
        if ok {
            let _ = std::fs::rename(&parcial, &destino);
        } else {
            let _ = std::fs::remove_file(&parcial);
        }
    }
    Ok(jogos.len())
}

/// Roda o `rhos-loja` (loja de apps) e devolve o stdout, ou a última linha do erro.
fn loja(args: &[&str]) -> Result<String, String> {
    let o = Command::new("rhos-loja")
        .args(args)
        .output()
        .map_err(|e| format!("rhos-loja: {e}"))?;
    if o.status.success() {
        Ok(String::from_utf8_lossy(&o.stdout).into_owned())
    } else {
        let e = String::from_utf8_lossy(&o.stderr);
        let l = e
            .lines()
            .rev()
            .find(|l| !l.trim().is_empty())
            .unwrap_or("falhou");
        Err(l.trim().trim_start_matches("rhos-loja: ").to_string())
    }
}

pub fn loja_atualizar() -> Result<String, String> {
    loja(&["atualizar"]).map(|s| {
        let n = s
            .lines()
            .last()
            .unwrap_or("")
            .trim_start_matches("pronto: ")
            .to_string();
        format!("Catálogo atualizado: {n}.")
    })
}

pub fn loja_buscar(termo: &str) -> Result<Vec<crate::loja::ItemLoja>, String> {
    loja(&["buscar", termo]).map(|s| crate::loja::ler_resultados(&s))
}

pub fn loja_instalar(id: &str, nome: &str) -> Result<String, String> {
    loja(&["instalar", id])
        .map(|_| id.to_string())
        .map_err(|e| format!("Não deu para instalar {nome}: {e}"))
}

/// O catálogo local da loja existe e tem menos de 7 dias (senão a loja atualiza ao abrir).
pub fn loja_catalogo_ok() -> bool {
    let f = std::env::var_os("HOME")
        .map(std::path::PathBuf::from)
        .unwrap_or_else(|| "/var/home/rhos".into())
        .join(".cache/rhos/loja/catalogo.tsv");
    std::fs::metadata(f)
        .and_then(|m| m.modified())
        .ok()
        .and_then(|t| t.elapsed().ok())
        .is_some_and(|d| d < std::time::Duration::from_secs(7 * 24 * 3600))
}

/// Motivo de um app Android ter fechado sozinho, tirado do log dele (a linha que explica a queda).
pub fn motivo_da_queda(log: &str) -> Option<String> {
    const SINAIS: [&str; 7] = [
        "bwrap:",
        "what():",
        "JNI DETECTED ERROR",
        "Fatal signal",
        "error:",
        "Exception",
        "não está",
    ];
    let linha = log
        .lines()
        .rev()
        .map(str::trim)
        .find(|l| SINAIS.iter().any(|s| l.contains(s)))?;
    let mut m: String = linha.chars().take(110).collect();
    if linha.chars().count() > 110 {
        m.push('…');
    }
    Some(format!("O app fechou: {m}"))
}

/// Log dos apps Android dos últimos minutos (unidades rhos-apk-*) e o motivo da queda, se houver.
pub fn motivo_do_app_que_fechou() -> Option<String> {
    let o = Command::new("journalctl")
        .args([
            "--user",
            "-u",
            "rhos-apk-*",
            "--since=-3min",
            "-o",
            "cat",
            "-n",
            "80",
            "--no-pager",
        ])
        .output()
        .ok()?;
    motivo_da_queda(&String::from_utf8_lossy(&o.stdout))
}

/// Nome de unidade do systemd a partir do id do app (só letras, números e "-").
pub fn unidade_de(id: &str) -> String {
    id.chars()
        .map(|c| if c.is_ascii_alphanumeric() { c } else { '-' })
        .collect()
}

/// Apps Android instalados, do cache que o `rhos-runtime android apps` grava (uma linha "nome\tpacote").
pub fn ler_apps() -> Vec<crate::estado::AppAndroid> {
    let f = std::env::var_os("RHOS_APPS_CACHE")
        .map(std::path::PathBuf::from)
        .unwrap_or_else(|| {
            let casa = std::env::var_os("HOME")
                .map(std::path::PathBuf::from)
                .unwrap_or_else(|| "/var/home/rhos".into());
            casa.join(".cache/rhos/android-apps.tsv")
        });
    std::fs::read_to_string(f)
        .map(|t| {
            t.lines()
                .filter_map(|l| l.split_once('\t'))
                .filter(|(n, p)| !n.trim().is_empty() && !p.trim().is_empty())
                .map(|(n, p)| (n.trim().to_string(), p.trim().to_string()))
                .collect()
        })
        .unwrap_or_default()
}

/// APKs do cartão esperando instalação (o rhos apks-cartao copia para /var/lib/rhos/apks/novos no boot).
pub fn apks_pendentes() -> usize {
    let d = std::env::var("RHOS_APKS_NOVOS").unwrap_or_else(|_| "/var/lib/rhos/apks/novos".into());
    std::fs::read_dir(d)
        .map(|r| {
            r.flatten()
                .filter(|e| e.path().extension().is_some_and(|x| x == "apk"))
                .count()
        })
        .unwrap_or(0)
}

/// Começa (ou retoma já, sem esperar os 2 min do Restart) o rhos-preparar.
pub fn iniciar_preparo() {
    if std::env::var_os("RHOS_UI_SECO").is_some() {
        eprintln!("rhos-ui: systemctl start --no-block rhos-preparar.service");
        return;
    }
    let _ = Command::new("systemctl")
        .args(["start", "--no-block", "rhos-preparar.service"])
        .stderr(Stdio::null())
        .status();
}

/// Andamento do preparo (marcas em /var/lib/rhos/preparado e a linha em /run/rhos/preparo).
pub fn ler_preparo() -> crate::primeiro::Preparo {
    let marcas =
        std::env::var("RHOS_PREPARO_DIR").unwrap_or_else(|_| "/var/lib/rhos/preparado".into());
    let run = std::env::var("RHOS_RUN").unwrap_or_else(|_| "/run/rhos".into());
    crate::primeiro::Preparo::ler(Path::new(&marcas), &Path::new(&run).join("preparo"))
}

/// A primeira inicialização ainda não foi feita (sem a marca na pasta do usuário).
pub fn primeiro_pendente() -> bool {
    std::env::var_os("RHOS_UI_PULAR_PRIMEIRO").is_none() && !crate::primeiro::marca_feita().exists()
}

pub fn marcar_primeiro_feito() {
    let m = crate::primeiro::marca_feita();
    if let Some(d) = m.parent() {
        let _ = std::fs::create_dir_all(d);
    }
    if let Err(e) = std::fs::write(&m, "") {
        eprintln!("rhos-ui: não gravei {}: {e}", m.display());
    }
}

#[cfg(test)]
mod testes_queda {
    #[test]
    fn motivo_da_queda_pega_a_linha_certa() {
        let log = "rhos-apk: abrindo x\nbwrap: Can't mkdir parents for /sys/dev/char: Read-only file system\n";
        assert_eq!(
            super::motivo_da_queda(log).as_deref(),
            Some(
                "O app fechou: bwrap: Can't mkdir parents for /sys/dev/char: Read-only file system"
            )
        );
        let log = "I/x: ok\nFatal signal 11 (SIGSEGV), code 1\nRegisters:\n x0: 0\n";
        assert!(super::motivo_da_queda(log).unwrap().contains("SIGSEGV"));
        assert_eq!(super::motivo_da_queda("tudo certo\n"), None);
        assert!(
            super::motivo_da_queda(&format!("error: {}", "a".repeat(300)))
                .unwrap()
                .ends_with('…')
        );
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn volume_lido_do_wpctl() {
        assert_eq!(volume_do_wpctl("Volume: 0.45\n"), Some(45));
        assert_eq!(volume_do_wpctl("Volume: 1.00 [MUTED]"), Some(100));
        assert_eq!(volume_do_wpctl(""), None);
    }

    #[test]
    fn bateria_do_sysfs() {
        let d = std::env::temp_dir().join(format!("rhos-ui-bat-{}", std::process::id()));
        let b = d.join("class/power_supply/battery");
        std::fs::create_dir_all(&b).unwrap();
        std::fs::create_dir_all(d.join("class/power_supply/usb")).unwrap();
        std::fs::write(d.join("class/power_supply/usb/type"), "USB\n").unwrap();
        assert_eq!(bateria(&d), None, "sem bateria");
        std::fs::write(b.join("type"), "Battery\n").unwrap();
        std::fs::write(b.join("capacity"), "57\n").unwrap();
        std::fs::write(b.join("status"), "Charging\n").unwrap();
        assert_eq!(bateria(&d), Some((57, true)));
        // Switch: Joy-Con antes na ordem, sem capacity; o console com status Unknown e o carregador online
        let j = d.join("class/power_supply/a_nintendo_switch_controller_battery_serial0-0");
        std::fs::create_dir_all(&j).unwrap();
        std::fs::write(j.join("type"), "Battery\n").unwrap();
        std::fs::write(j.join("scope"), "Device\n").unwrap();
        std::fs::write(b.join("status"), "Unknown\n").unwrap();
        assert_eq!(bateria(&d), Some((57, false)), "ignora o Joy-Con");
        std::fs::write(d.join("class/power_supply/usb/online"), "1\n").unwrap();
        assert_eq!(
            bateria(&d),
            Some((57, true)),
            "carregador online = carregando"
        );
        std::fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn preparo_le_o_andamento_e_ignora_vazio() {
        let d = std::env::temp_dir().join(format!("rhos-ui-prep-{}", std::process::id()));
        std::fs::create_dir_all(&d).unwrap();
        assert_eq!(preparo(&d.join("preparo")), None);
        std::fs::write(d.join("preparo"), "Baixando a Steam (1/4)\n").unwrap();
        assert_eq!(
            preparo(&d.join("preparo")).as_deref(),
            Some("Baixando a Steam (1/4)")
        );
        std::fs::write(d.join("preparo"), "\n").unwrap();
        assert_eq!(preparo(&d.join("preparo")), None);
        std::fs::remove_dir_all(&d).unwrap();
    }

    #[test]
    fn perfil_de_energia_passa_pelo_systemd() {
        assert_eq!(
            comando(&Acao::PerfilEnergia("economia")).unwrap(),
            ["systemctl", "start", "rhos-power-perfil@economia.service"]
        );
        assert_eq!(
            comando(&Acao::AbrirSteam).unwrap(),
            ["rhos-runtime", "steam", "iniciar"]
        );
    }

    #[test]
    fn nmcli_falso_lista_e_conecta() {
        // nmcli de mentira: lista duas redes; conecta só com a senha certa
        let d = std::env::temp_dir().join(format!("rhos-ui-nmcli-{}", std::process::id()));
        std::fs::create_dir_all(&d).unwrap();
        let f = d.join("nmcli");
        std::fs::write(
            &f,
            "#!/bin/sh\ncase \"$*\" in\n*list*) printf '*:Casa:70:WPA2\\n :Cafe:20:--\\n' ;;\n*'password certa'*) exit 0 ;;\n*connect*) echo 'Error: Connection activation failed: Secrets were required, but not provided.' >&2; exit 4 ;;\nesac\n",
        )
        .unwrap();
        use std::os::unix::fs::PermissionsExt;
        std::fs::set_permissions(&f, std::fs::Permissions::from_mode(0o755)).unwrap();
        std::env::set_var("RHOS_NMCLI", &f);
        let r = procurar_redes().unwrap();
        assert_eq!(r.len(), 2);
        assert!(r[0].em_uso);
        assert_eq!(
            conectar("Casa", Some("errada1234")),
            Err("Senha incorreta".into())
        );
        assert_eq!(conectar("Casa", Some("certa")), Ok(()));
        std::env::remove_var("RHOS_NMCLI");
        std::fs::remove_dir_all(&d).unwrap();
    }
}
