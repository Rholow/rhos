//! rhos wifi-cartao: importa redes Wi-Fi de rhos/wifi.conf na FAT do cartão (label RHOS) para o
//! NetworkManager, e APAGA o arquivo (a senha não fica em texto puro no cartão).
//! Enquanto a interface não tem a tela de Wi-Fi, é assim que o 1º boot ganha rede.
//! Formatos aceitos:
//!   - o da 2.x (wpa_supplicant):  network={ ssid="Casa" psk="segredo" }   (key_mgmt=NONE = aberta)
//!   - simples:                    SSID=Casa / SENHA=segredo   (um par por rede, em ordem)
//!
//! Testes: RHOS_WIFI_ARQUIVO lê um arquivo direto (sem montar nada) e RHOS_NMCLI troca o nmcli.

use std::fs;
use std::path::{Path, PathBuf};
use std::process::Command;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Rede {
    pub ssid: String,
    /// None = rede aberta.
    pub senha: Option<String>,
}

fn sem_aspas(v: &str) -> String {
    let v = v.trim();
    v.strip_prefix('"')
        .and_then(|x| x.strip_suffix('"'))
        .unwrap_or(v)
        .to_string()
}

/// Lê os dois formatos. Redes sem SSID ou com senha WPA fora de 8..=63 caracteres são ignoradas.
pub fn ler(txt: &str) -> Vec<Rede> {
    let mut redes = Vec::new();
    let mut atual: Option<(String, Option<String>, bool)> = None; // (ssid, psk, aberta)
    let mut simples: Option<String> = None;
    for l in txt
        .lines()
        .map(str::trim)
        .filter(|l| !l.is_empty() && !l.starts_with('#'))
    {
        if l.starts_with("network={") || l == "network={" {
            atual = Some((String::new(), None, false));
            continue;
        }
        if l == "}" {
            if let Some((s, p, aberta)) = atual.take() {
                redes.push(Rede {
                    ssid: s,
                    senha: if aberta { None } else { p },
                });
            }
            continue;
        }
        let Some((k, v)) = l.split_once('=') else {
            continue;
        };
        let (k, v) = (k.trim(), sem_aspas(v));
        if let Some(a) = atual.as_mut() {
            match k {
                "ssid" => a.0 = v,
                "psk" => a.1 = Some(v),
                "key_mgmt" if v == "NONE" => a.2 = true,
                _ => {}
            }
        } else {
            match k {
                "SSID" => {
                    if let Some(s) = simples.take() {
                        redes.push(Rede {
                            ssid: s,
                            senha: None,
                        });
                    }
                    simples = Some(v);
                }
                "SENHA" => {
                    if let Some(s) = simples.take() {
                        redes.push(Rede {
                            ssid: s,
                            senha: Some(v).filter(|x| !x.is_empty()),
                        });
                    }
                }
                _ => {}
            }
        }
    }
    if let Some(s) = simples {
        redes.push(Rede {
            ssid: s,
            senha: None,
        });
    }
    redes.retain(|r| {
        !r.ssid.is_empty()
            && r.ssid.len() <= 32
            && r.senha.as_ref().is_none_or(|p| (8..=63).contains(&p.len()))
    });
    redes
}

fn nmcli() -> String {
    std::env::var("RHOS_NMCLI").unwrap_or_else(|_| "nmcli".into())
}

fn importar(redes: &[Rede]) -> usize {
    let existentes = Command::new(nmcli())
        .args(["-t", "-f", "NAME", "connection", "show"])
        .output()
        .map(|o| {
            String::from_utf8_lossy(&o.stdout)
                .lines()
                .map(str::to_string)
                .collect::<Vec<_>>()
        })
        .unwrap_or_default();
    let mut ok = 0;
    for r in redes {
        if existentes.iter().any(|e| e == &r.ssid) {
            eprintln!("rhos-wifi: \"{}\" já existe no NetworkManager", r.ssid);
            ok += 1;
            continue;
        }
        let mut a: Vec<String> = [
            "connection",
            "add",
            "type",
            "wifi",
            "con-name",
            &r.ssid,
            "ssid",
            &r.ssid,
            "connection.autoconnect",
            "yes",
        ]
        .iter()
        .map(|s| s.to_string())
        .collect();
        if let Some(p) = &r.senha {
            a.extend(
                ["wifi-sec.key-mgmt", "wpa-psk", "wifi-sec.psk", p]
                    .iter()
                    .map(|s| s.to_string()),
            );
        }
        match Command::new(nmcli()).args(&a).status() {
            Ok(s) if s.success() => {
                eprintln!("rhos-wifi: rede \"{}\" importada", r.ssid);
                ok += 1;
            }
            _ => eprintln!("rhos-wifi: não consegui importar \"{}\"", r.ssid),
        }
    }
    ok
}

/// Lê e importa; só apaga o arquivo se todas as redes entraram (senão, tenta de novo no próximo boot).
fn processar(arquivo: &Path) -> Result<(), String> {
    let Ok(txt) = fs::read_to_string(arquivo) else {
        return Ok(());
    };
    let redes = ler(&txt);
    if redes.is_empty() {
        eprintln!(
            "rhos-wifi: {} sem rede válida (formato: SSID=... e SENHA=...)",
            arquivo.display()
        );
        return Ok(());
    }
    if importar(&redes) == redes.len() {
        // grava as conexões no disco ANTES de apagar o arquivo: no 1º boot no Switch o aparelho foi
        // desligado à força e o .nmconnection ficou com 0 bytes (a senha se perdeu nos dois lugares)
        let _ = Command::new("sync").status();
        fs::remove_file(arquivo).map_err(|e| format!("não apaguei {}: {e}", arquivo.display()))?;
        eprintln!(
            "rhos-wifi: {} apagado (a senha não fica no cartão)",
            arquivo.display()
        );
    }
    Ok(())
}

pub fn rodar(_args: &[String]) -> Result<(), String> {
    if let Ok(f) = std::env::var("RHOS_WIFI_ARQUIVO") {
        return processar(Path::new(&f));
    }
    let dev = Path::new("/dev/disk/by-label/RHOS");
    if !dev.exists() {
        return Ok(()); // sem a FAT do RhOS (ex.: rodando fora do cartão)
    }
    let ponto = PathBuf::from("/run/rhos/fat");
    fs::create_dir_all(&ponto).map_err(|e| e.to_string())?;
    let montou = Command::new("mount")
        .args(["-t", "vfat", "-o", "rw,nosuid,nodev,noexec,umask=077"])
        .arg(dev)
        .arg(&ponto)
        .status()
        .map(|s| s.success())
        .unwrap_or(false);
    if !montou {
        return Err("não montei a FAT do cartão (LABEL=RHOS)".into());
    }
    let r = processar(&ponto.join("rhos/wifi.conf"));
    let _ = Command::new("umount").arg(&ponto).status();
    r
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn formato_da_2x_wpa_supplicant() {
        let t = "ctrl_interface=/run/wpa_supplicant\nnetwork={\n  ssid=\"Casa 5G\"\n  psk=\"segredo123\"\n}\nnetwork={\n ssid=\"Cafe\"\n key_mgmt=NONE\n}\n";
        assert_eq!(
            ler(t),
            vec![
                Rede {
                    ssid: "Casa 5G".into(),
                    senha: Some("segredo123".into())
                },
                Rede {
                    ssid: "Cafe".into(),
                    senha: None
                }
            ]
        );
    }

    #[test]
    fn formato_simples() {
        let t = "# minha rede\nSSID=Casa\nSENHA=segredo123\nSSID=Aberta\n";
        assert_eq!(
            ler(t),
            vec![
                Rede {
                    ssid: "Casa".into(),
                    senha: Some("segredo123".into())
                },
                Rede {
                    ssid: "Aberta".into(),
                    senha: None
                }
            ]
        );
    }

    #[test]
    fn senha_wpa_invalida_e_ssid_vazio_sao_ignorados() {
        assert!(
            ler("SSID=Casa\nSENHA=curta\n").is_empty(),
            "WPA exige 8 a 63 caracteres"
        );
        assert!(ler("network={\npsk=\"segredo123\"\n}\n").is_empty());
    }

    #[test]
    fn importa_e_apaga_o_arquivo() {
        let _trava = crate::TRAVA_PROGRAMAS_FALSOS
            .lock()
            .unwrap_or_else(|e| e.into_inner());
        let d = std::env::temp_dir().join(format!("rhos-wifi-{}", std::process::id()));
        fs::create_dir_all(&d).unwrap();
        let log = d.join("chamadas");
        let nm = d.join("nmcli");
        fs::write(
            &nm,
            format!("#!/bin/sh\necho \"$*\" >> {}\n", log.display()),
        )
        .unwrap();
        use std::os::unix::fs::PermissionsExt;
        fs::set_permissions(&nm, fs::Permissions::from_mode(0o755)).unwrap();
        std::env::set_var("RHOS_NMCLI", &nm);
        let arq = d.join("wifi.conf");
        fs::write(&arq, "SSID=Casa\nSENHA=segredo123\n").unwrap();
        processar(&arq).unwrap();
        let chamadas = fs::read_to_string(&log).unwrap();
        assert!(chamadas.contains("connection add type wifi con-name Casa ssid Casa connection.autoconnect yes wifi-sec.key-mgmt wpa-psk wifi-sec.psk segredo123"));
        assert!(!arq.exists(), "o arquivo com a senha é apagado");
        fs::remove_dir_all(&d).unwrap();
    }
}
