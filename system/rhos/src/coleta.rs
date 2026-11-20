//! rhos coleta [áreas...] (= rhos-collect-logs): coleta de diagnóstico, SÓ LEITURA, no lugar do
//! tools/collect-logs.sh (mesmas áreas, mesmos arquivos de saída). O dmesg é lido uma vez e filtrado aqui
//! (o script abria um grep por área) e o filtro de senhas é o mesmo.
//!   rhos coleta                    tudo: base gpu bt wifi steam android power audio relogio
//!   rhos coleta gpu bt             só algumas áreas
//!   LOGDIR=/caminho rhos coleta    pasta de saída (padrão: a 1ª "rhos/logs" montada, senão /var/log/rhos)
//! Saída: <LOGDIR>/coleta-AAAAMMDD-HHMMSS/ + um .tar.gz ao lado.
//!
//!   rhos coleta-cartao (= rhos-coleta-cartao): monta a FAT do cartão (LABEL=RHOS), coleta em rhos/logs,
//!   guarda as 9 mais novas e desmonta (rhos-coleta.timer aos 45 s, 3 e 10 min; OnFailure da sessão).
//!
//! Privacidade: nada de credenciais (config.vdf, loginusers, ssfn, .nmconnection, chaves) e toda saída
//! passa pelo filtro que mascara psk/senha/token.

use regex_lite::Regex;
use std::fs;
use std::io::Write;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};

const TODAS: &str = "base gpu bt wifi steam android power audio relogio";

/// Mascara "psk=...", "senha: ...", "token=..." (mesmo filtro do script).
pub fn mascarar(t: &str) -> String {
    thread_local! {
        static RE: Regex = Regex::new(r"(?i)((psk|password|passwd|senha|secret|token|key)\s*[=:]\s*)\S+").unwrap();
        static ARG: Regex = Regex::new(r"(password|psk|passwd-file)( )\S+").unwrap();
    }
    let a = RE.with(|r| r.replace_all(t, "${1}<mascarado>").into_owned());
    ARG.with(|r| r.replace_all(&a, "${1}${2}<oculta>").into_owned())
}

/// Expande {a,b} e * (por componente do caminho), como o bash faria; sem correspondência, nada.
pub fn expandir(padrao: &str) -> Vec<PathBuf> {
    if let (Some(i), Some(j)) = (padrao.find('{'), padrao.find('}')) {
        if i < j {
            return padrao[i + 1..j]
                .split(',')
                .flat_map(|alt| expandir(&format!("{}{}{}", &padrao[..i], alt, &padrao[j + 1..])))
                .collect();
        }
    }
    let mut atuais = vec![PathBuf::from("/")];
    for comp in padrao.trim_start_matches('/').split('/') {
        let mut prox = Vec::new();
        for base in &atuais {
            if comp.contains('*') {
                let mut v: Vec<PathBuf> = fs::read_dir(base)
                    .into_iter()
                    .flatten()
                    .flatten()
                    .filter(|e| casa(comp, &e.file_name().to_string_lossy()))
                    .map(|e| e.path())
                    .collect();
                v.sort();
                prox.extend(v);
            } else {
                let p = base.join(comp);
                if p.symlink_metadata().is_ok() {
                    prox.push(p);
                }
            }
        }
        atuais = prox;
    }
    atuais
}

/// Curinga simples: só '*'.
fn casa(padrao: &str, nome: &str) -> bool {
    let partes: Vec<&str> = padrao.split('*').collect();
    if partes.len() == 1 {
        return padrao == nome;
    }
    let mut resto = nome;
    for (i, p) in partes.iter().enumerate() {
        if i == 0 {
            if !resto.starts_with(p) {
                return false;
            }
            resto = &resto[p.len()..];
        } else if i == partes.len() - 1 {
            return resto.ends_with(p);
        } else if let Some(k) = resto.find(p) {
            resto = &resto[k + p.len()..];
        } else {
            return false;
        }
    }
    true
}

fn tem(prog: &str) -> bool {
    std::env::var_os("PATH")
        .map(|p| std::env::split_paths(&p).any(|d| d.join(prog).is_file()))
        .unwrap_or(false)
}

struct Coleta {
    out: PathBuf,
    dmesg: String,
}

impl Coleta {
    fn gravar(&self, arq: &str, conteudo: &str) {
        let f = self.out.join(arq);
        if let Some(d) = f.parent() {
            let _ = fs::create_dir_all(d);
        }
        let _ = fs::write(f, conteudo);
    }

    /// run <arquivo> <comando...>: stdout+stderr com timeout de 20 s, filtrado, sem abortar a coleta.
    fn run(&self, arq: &str, cmd: &[&str]) {
        let o = Command::new("timeout")
            .arg("20")
            .args(cmd)
            .stdin(Stdio::null())
            .output();
        let mut t = format!("$ {}\n", cmd.join(" "));
        match o {
            Ok(o) => {
                t.push_str(&String::from_utf8_lossy(&o.stdout));
                t.push_str(&String::from_utf8_lossy(&o.stderr));
                t.push_str(&format!("[saída: {}]\n", o.status.code().unwrap_or(-1)));
            }
            Err(e) => t.push_str(&format!("{e}\n[saída: 127]\n")),
        }
        self.gravar(arq, &mascarar(&t));
    }

    fn run_se(&self, prog: &str, arq: &str, cmd: &[&str]) {
        if tem(prog) {
            self.run(arq, cmd);
        }
    }

    fn sh(&self, arq: &str, script: &str) {
        self.run(arq, &["sh", "-c", script]);
    }

    /// dump <arquivo> <padrões...>: "caminho = conteúdo" de arquivos pequenos do /sys e /proc.
    fn dump(&self, arq: &str, padroes: &[&str]) {
        let mut t = String::new();
        for p in padroes.iter().flat_map(|p| expandir(p)) {
            if p.is_dir() {
                continue;
            }
            if let Ok(b) = fs::read(&p) {
                let s = String::from_utf8_lossy(&b[..b.len().min(4096)]).replace('\n', " ");
                t.push_str(&format!("{} = {}\n", p.display(), s));
            }
        }
        self.gravar(arq, &mascarar(&t));
    }

    /// Linhas do dmesg que casam com `re` (sem diferença de maiúsculas), menos as que casam com `fora`.
    fn dmesg(&self, arq: &str, re: &str, fora: Option<&str>) {
        let Ok(r) = Regex::new(&format!("(?i){re}")) else {
            return;
        };
        let f = fora.and_then(|x| Regex::new(x).ok());
        let t: String = self
            .dmesg
            .lines()
            .filter(|l| r.is_match(l) && !f.as_ref().is_some_and(|f| f.is_match(l)))
            .map(|l| format!("{l}\n"))
            .collect();
        self.gravar(arq, &t);
    }
}

/// Coleta leve (desligamento): sem o que é pesado e já foi coletado antes. RHOS_COLETA_LEVE=1.
fn leve() -> bool {
    std::env::var("RHOS_COLETA_LEVE").is_ok_and(|v| v == "1")
}

fn pasta_logs() -> PathBuf {
    if let Ok(d) = std::env::var("LOGDIR") {
        if !d.is_empty() {
            return PathBuf::from(d);
        }
    }
    for l in fs::read_to_string("/proc/mounts")
        .unwrap_or_default()
        .lines()
    {
        if let Some(m) = l.split_whitespace().nth(1) {
            let p = Path::new(m).join("rhos/logs");
            if p.is_dir() {
                return p;
            }
        }
    }
    PathBuf::from("/var/log/rhos")
}

fn carimbo() -> String {
    let t = unsafe { libc::time(std::ptr::null_mut()) };
    let mut tm: libc::tm = unsafe { std::mem::zeroed() };
    unsafe { libc::localtime_r(&t, &mut tm) };
    format!(
        "{:04}{:02}{:02}-{:02}{:02}{:02}",
        tm.tm_year + 1900,
        tm.tm_mon + 1,
        tm.tm_mday,
        tm.tm_hour,
        tm.tm_min,
        tm.tm_sec
    )
}

fn area_base(c: &Coleta) {
    c.run("base/uname.txt", &["uname", "-a"]);
    c.dump(
        "base/release.txt",
        &[
            "/etc/os-release",
            "/etc/rhos-release",
            "/proc/cmdline",
            "/proc/version",
        ],
    );
    c.run("base/uptime.txt", &["uptime"]);
    c.run("base/free.txt", &["free", "-m"]);
    c.dump("base/meminfo.txt", &["/proc/meminfo"]);
    c.run("base/swaps.txt", &["cat", "/proc/swaps"]);
    c.run_se("zramctl", "base/zramctl.txt", &["zramctl"]);
    c.dump(
        "base/psi.txt",
        &[
            "/proc/pressure/cpu",
            "/proc/pressure/memory",
            "/proc/pressure/io",
        ],
    );
    c.run("base/df.txt", &["df", "-hT"]);
    c.run(
        "base/lsblk.txt",
        &["lsblk", "-o", "NAME,SIZE,FSTYPE,LABEL,MOUNTPOINT"],
    );
    c.run("base/lsmod.txt", &["cat", "/proc/modules"]);
    c.gravar(
        "base/dmesg.txt",
        &format!("$ dmesg\n{}[saída: 0]\n", c.dmesg),
    );
    if tem("journalctl") {
        c.run(
            "base/journal-boot.txt",
            &["journalctl", "-b", "--no-pager", "-o", "short-monotonic"],
        );
        c.run(
            "base/journal-erros.txt",
            &["journalctl", "-b", "-p", "warning", "--no-pager"],
        );
        // o boot anterior: se a interface caiu e o aparelho reiniciou, o motivo está lá
        c.run(
            "base/journal-boot-anterior.txt",
            &["journalctl", "-b", "-1", "-p", "warning", "--no-pager"],
        );
        c.run(
            "base/journal-sessao.txt",
            &[
                "journalctl",
                "-b",
                "-u",
                "rhos-sessao",
                "-u",
                "rhos-preparar",
                "-u",
                "rhos-wifi-cartao",
                "-u",
                "rhos-relogio",
                "--no-pager",
            ],
        );
        c.run(
            "base/boots.txt",
            &["journalctl", "--list-boots", "--no-pager"],
        );
        c.run(
            "base/journal-sessao-anterior.txt",
            &["journalctl", "-b", "-1", "-u", "rhos-sessao", "--no-pager"],
        );
        // o boot anterior INTEIRO, com a parte do usuário (Steam, Android): no 5º boot a sessão da Steam
        // aconteceu depois da última coleta e só deu para ler copiando o cartão
        c.run(
            "base/journal-usuario.txt",
            &[
                "journalctl",
                "-b",
                "_UID=1000",
                "--no-pager",
                "-o",
                "short-monotonic",
            ],
        );
        // no desligamento fica de fora: é pesado e a coleta do boot anterior já o pegou
        if !leve() {
            c.run(
                "base/journal-anterior-completo.txt",
                &[
                    "journalctl",
                    "-b",
                    "-1",
                    "--no-pager",
                    "-o",
                    "short-monotonic",
                ],
            );
        }
    }
    // pstore (ramoops): registro de pânico/travamento do boot anterior, quando houver
    c.sh(
        "base/pstore.txt",
        r#"ls -la /sys/fs/pstore /var/lib/systemd/pstore 2>&1; for f in /sys/fs/pstore/* /var/lib/systemd/pstore/*/*; do [ -f "$f" ] && { echo "== $f"; tail -c 65536 "$f"; }; done"#,
    );
    c.run_se(
        "systemctl",
        "base/failed-units.txt",
        &["systemctl", "--failed", "--no-pager"],
    );
    c.run_se(
        "systemd-analyze",
        "base/boot-tempo.txt",
        &["systemd-analyze"],
    );
    c.run_se(
        "systemd-analyze",
        "base/boot-blame.txt",
        &["systemd-analyze", "blame"],
    );
    c.run("base/cpuinfo.txt", &["cat", "/proc/cpuinfo"]);
    c.run(
        "base/ps.txt",
        &["ps", "-eo", "pid,ppid,rss,vsz,pcpu,comm", "--sort=-rss"],
    );
    c.dump("base/binfmt.txt", &["/proc/sys/fs/binfmt_misc/*"]);
    if Path::new("/proc/config.gz").exists() {
        if let Ok(o) = Command::new("zcat").arg("/proc/config.gz").output() {
            c.gravar(
                "base/kernel-config.txt",
                &String::from_utf8_lossy(&o.stdout),
            );
        }
    }
    c.run(
        "base/input-devices.txt",
        &["cat", "/proc/bus/input/devices"],
    );
}

fn area_power(c: &Coleta) {
    c.dump(
        "power/cpufreq.txt",
        &["/sys/devices/system/cpu/cpu*/cpufreq/{scaling_governor,scaling_max_freq,scaling_min_freq,scaling_cur_freq,scaling_available_frequencies,cpuinfo_max_freq}"],
    );
    c.dump(
        "power/cpu-online.txt",
        &[
            "/sys/devices/system/cpu/cpu*/online",
            "/sys/kernel/tegra_cpufreq/overclock",
        ],
    );
    c.dump(
        "power/devfreq.txt",
        &["/sys/class/devfreq/*/{name,governor,cur_freq,max_freq,min_freq,available_frequencies}"],
    );
    c.dump("power/gpu0.txt", &["/sys/devices/gpu.0/devfreq/57000000.gpu/{cur_freq,max_freq,min_freq,available_frequencies,governor}"]);
    c.dump(
        "power/emc.txt",
        &[
            "/sys/kernel/debug/clk/emc/{clk_rate,clk_max_rate,clk_min_rate}",
            "/sys/kernel/nvpmodel_emc_cap/*",
        ],
    );
    // trilha B (tegra210-emc): controle da RAM usado pelo rhos-power (EMC_DEBUGFS)
    c.dump(
        "power/emc-b.txt",
        &["/sys/kernel/debug/emc/{min_rate,max_rate,available_rates}"],
    );
    // trilha B: Joy-Con nos trilhos (joycon-serdev; o direito depende do patch 0002 do DT)
    c.dmesg(
        "power/joycon-dmesg.txt",
        "joycon|serdev|70006040|70006200|hid-nintendo|nintendo",
        None,
    );
    c.dump(
        "power/thermal.txt",
        &[
            "/sys/class/thermal/thermal_zone*/{type,temp}",
            "/sys/class/hwmon/hwmon*/{name,pwm1,fan1_input}",
        ],
    );
    c.dump(
        "power/battery.txt",
        &["/sys/class/power_supply/*/{type,status,capacity,current_now,voltage_now,online}"],
    );
    c.dump(
        "power/dock.txt",
        &["/sys/class/switch/*/state", "/sys/class/switch/*/name"],
    );
    c.run_se(
        "nvpmodel",
        "power/nvpmodel.txt",
        &["nvpmodel", "-q", "--verbose"],
    );
    c.run_se(
        "systemctl",
        "power/servicos-energia.txt",
        &[
            "systemctl",
            "status",
            "nvpmodel",
            "rhos-power",
            "--no-pager",
        ],
    );
}

fn area_gpu(c: &Coleta) {
    c.dmesg(
        "gpu-dmesg.txt",
        r"nvgpu|gk20a|gm20b|tegra.?dc|nvdc|host1x|nvmap|drm|nouveau|dsi|hdmi|\bdp\b|panel|fb[0-9]",
        None,
    );
    c.sh(
        "gpu-devnodes.txt",
        "ls -la /dev/dri /dev/nvhost* /dev/nvmap /dev/tegra_dc_* /dev/fb* 2>&1",
    );
    c.dump(
        "gpu-modes.txt",
        &[
            "/sys/class/graphics/fb*/{modes,mode,virtual_size,rotate,name}",
            "/sys/class/drm/*/status",
            "/sys/class/drm/*/modes",
        ],
    );
    c.run_se(
        "vulkaninfo",
        "gpu-vulkaninfo.txt",
        &["vulkaninfo", "--summary"],
    );
    // completo: limites de descritores e features do Vulkan 1.2 decidem o DX12 (docs/pesquisa/dx12.md)
    if !leve() {
        c.run_se("vulkaninfo", "gpu-vulkaninfo-completo.txt", &["vulkaninfo"]);
    }
    c.run_se("eglinfo", "gpu-eglinfo.txt", &["eglinfo", "-B"]);
    c.sh(
        "gpu-icds.txt",
        "ls -la /usr/share/vulkan/icd.d /etc/vulkan/icd.d /usr/share/glvnd/egl_vendor.d 2>&1",
    );
    // senhas que passem por argumento (nmcli ... password X) saem mascaradas (filtro do gravar)
    c.sh(
        "gpu-compositor-processos.txt",
        r#"ps -eo pid,rss,comm,args | grep -i -E "Xorg|weston|kwin|mutter|sway|gamescope|cage|labwc|wayfire|rhos" | grep -v grep"#,
    );
    let env: String = std::env::vars()
        .filter(|(k, _)| {
            let u = k.to_uppercase();
            [
                "XDG_SESSION_TYPE",
                "WAYLAND_DISPLAY",
                "DISPLAY",
                "__GLX",
                "__EGL",
                "VK_",
                "MESA",
                "GBM",
            ]
            .iter()
            .any(|p| u.starts_with(p))
        })
        .map(|(k, v)| format!("{k}={v}\n"))
        .collect();
    c.gravar("gpu-env.txt", &env);
}

fn area_bt(c: &Coleta) {
    c.dmesg(
        "bt-dmesg.txt",
        "bluetooth|hci|btbcm|bcm43|serdev|ttyTHS|uart|brcm",
        None,
    );
    c.run_se("rfkill", "bt-rfkill.txt", &["rfkill", "list"]);
    c.run_se("btmgmt", "bt-btmgmt.txt", &["btmgmt", "info"]);
    c.run_se(
        "bluetoothctl",
        "bt-bluetoothctl.txt",
        &["bluetoothctl", "show"],
    );
    c.run_se(
        "bluetoothctl",
        "bt-dispositivos.txt",
        &["bluetoothctl", "devices"],
    );
    c.run_se(
        "systemctl",
        "bt-servico.txt",
        &["systemctl", "status", "bluetooth", "--no-pager"],
    );
    c.run_se(
        "journalctl",
        "bt-journal.txt",
        &["journalctl", "-b", "-u", "bluetooth", "--no-pager"],
    );
    c.sh(
        "bt-firmware.txt",
        "ls -la /lib/firmware/brcm /usr/lib/firmware/brcm 2>&1",
    );
    c.sh(
        "bt-nos.txt",
        "ls -la /sys/class/bluetooth /dev/ttyTHS* 2>&1",
    );
    let r = Regex::new("(?i)bt|bluetooth|hci|rhos").unwrap();
    let m: String = fs::read_to_string("/proc/modules")
        .unwrap_or_default()
        .lines()
        .filter(|l| r.is_match(l))
        .map(|l| format!("{l}\n"))
        .collect();
    c.gravar("bt-modulos.txt", &m);
    if tem("modinfo") {
        let mut t = String::new();
        for m in ["hci_uart", "btbcm", "bluetooth"] {
            if let Ok(o) = Command::new("modinfo").arg(m).output() {
                t.push_str(&String::from_utf8_lossy(&o.stdout));
                t.push_str(&String::from_utf8_lossy(&o.stderr));
            }
        }
        c.gravar("bt-modinfo.txt", &t);
    }
}

fn area_wifi(c: &Coleta) {
    c.dmesg(
        "wifi-dmesg.txt",
        "brcmfmac|bcmdhd|wlan|cfg80211|pcie|cypress",
        None,
    );
    c.run_se("iw", "wifi-iw.txt", &["iw", "dev"]);
    c.run_se(
        "nmcli",
        "wifi-nmcli.txt",
        &["nmcli", "-f", "GENERAL,CAPABILITIES", "device", "show"],
    );
    c.run_se("rfkill", "wifi-rfkill.txt", &["rfkill", "list"]);
}

fn area_audio(c: &Coleta) {
    c.dmesg(
        "audio-dmesg.txt",
        "snd|sound|asoc|ahub|admaif|i2s|rt5639|rt5640|alc5639|hda|jack",
        Some("Fixed dependency"),
    );
    c.run("audio-placas.txt", &["cat", "/proc/asound/cards"]);
    c.run_se("aplay", "audio-aplay.txt", &["aplay", "-l"]);
    if tem("amixer") {
        for p in expandir("/proc/asound/card*") {
            let n = p
                .file_name()
                .map(|n| n.to_string_lossy().trim_start_matches("card").to_string())
                .unwrap_or_default();
            if !n.is_empty() && n.chars().all(|x| x.is_ascii_digit()) {
                c.run(
                    &format!("audio-mixer-card{n}.txt"),
                    &["amixer", "-c", &n, "contents"],
                );
            }
        }
    }
    c.run_se(
        "alsaucm",
        "audio-ucm.txt",
        &["alsaucm", "-c", "Nintendo Switch", "list", "_verbs"],
    );
    c.run(
        "audio-usuario.txt",
        &[
            "runuser",
            "-u",
            "rhos",
            "--",
            "env",
            "XDG_RUNTIME_DIR=/run/user/1000",
            "sh",
            "-c",
            "wpctl status; echo; wpctl inspect @DEFAULT_AUDIO_SINK@",
        ],
    );
    c.run_se(
        "journalctl",
        "audio-journal.txt",
        &[
            "journalctl",
            "-b",
            "_UID=1000",
            "--no-pager",
            "-t",
            "wireplumber",
            "-t",
            "pipewire",
            "-t",
            "pipewire-pulse",
        ],
    );
}

fn area_relogio(c: &Coleta) {
    c.sh(
        "relogio.txt",
        "date; date -u; echo; timedatectl; echo; chronyc -n tracking; echo; chronyc -n sources; echo; /usr/libexec/rhos/rhos relogio status; echo; cat /sys/class/rtc/rtc0/name /sys/class/rtc/rtc0/since_epoch",
    );
}

fn area_steam(c: &Coleta) {
    let cpu = fs::read_to_string("/proc/cpuinfo").unwrap_or_default();
    let mut t = String::new();
    for f in ["asimd", "atomics", "crc32", "fphp", "lrcpc"] {
        let n = cpu.split_whitespace().filter(|w| *w == f).count();
        if n > 0 {
            t.push_str(&format!("{n:7} {f}\n"));
        }
    }
    t.push_str("(se 'atomics' não aparece, a CPU não tem LSE: esperado no Cortex-A57)\n");
    c.gravar("steam-cpu-flags.txt", &t);
    c.dump("steam-binfmt.txt", &["/proc/sys/fs/binfmt_misc/*"]);
    let bins: String = [
        "box64",
        "FEXInterpreter",
        "FEXBash",
        "wine",
        "proton",
        "steam",
    ]
    .iter()
    .filter(|b| tem(b))
    .map(|b| format!("{b}\n"))
    .collect();
    c.gravar("steam-binarios.txt", &bins);
    c.run_se("box64", "steam-box64.txt", &["box64", "--version"]);
    // Steam: só manifestos de versão e logs; nunca arquivos de login
    let (mut inst, mut versao, mut proton) = (String::new(), String::new(), String::new());
    let mut casas = expandir("/home/*");
    casas.extend(expandir("/var/home/*"));
    casas.push(PathBuf::from("/root"));
    for h in casas {
        for s in [h.join(".steam/steam"), h.join(".local/share/Steam")] {
            if !s.is_dir() {
                continue;
            }
            inst.push_str(&format!("== {}\n", s.display()));
            if let Ok(o) = Command::new("ls").arg("-la").arg(&s).output() {
                inst.push_str(&String::from_utf8_lossy(&o.stdout));
            }
            for f in expandir(&format!("{}/package/*.manifest", s.display()))
                .into_iter()
                .chain(expandir(&format!("{}/package/steam_client_*", s.display())))
            {
                if let Ok(b) = fs::read(&f) {
                    versao.push_str(&format!(
                        "-- {}\n{}",
                        f.display(),
                        String::from_utf8_lossy(&b[..b.len().min(2000)])
                    ));
                }
            }
            for d in ["steamapps/common", "compatibilitytools.d"] {
                for e in fs::read_dir(s.join(d)).into_iter().flatten().flatten() {
                    proton.push_str(&format!("{}\n", e.file_name().to_string_lossy()));
                }
            }
            // todos os logs da Steam (console, webhelper/CEF, conteúdo, compat...), as últimas 400 linhas
            let mut logs: Vec<PathBuf> = fs::read_dir(s.join("logs"))
                .into_iter()
                .flatten()
                .flatten()
                .map(|e| e.path())
                .filter(|p| p.extension().is_some_and(|x| x == "txt"))
                .collect();
            logs.sort();
            for f in logs {
                let nome = f
                    .file_name()
                    .map(|n| n.to_string_lossy().into_owned())
                    .unwrap_or_default();
                if let Ok(t) = fs::read_to_string(&f) {
                    let linhas: Vec<&str> = t.lines().collect();
                    let fim = linhas[linhas.len().saturating_sub(400)..].join("\n");
                    c.gravar(&format!("steam-log-{nome}"), &mascarar(&fim));
                }
            }
        }
    }
    c.gravar("steam-instalacao.txt", &inst);
    c.gravar("steam-versao.txt", &versao);
    c.gravar("steam-proton.txt", &proton);
    c.dmesg(
        "steam-dmesg.txt",
        "sigill|illegal|segfault|steam|box64|fex|wine",
        None,
    );
}

fn area_android(c: &Coleta) {
    c.sh(
        "android-devnodes.txt",
        "ls -la /dev/binder* /dev/binderfs /dev/hwbinder /dev/vndbinder /dev/ashmem 2>&1",
    );
    c.sh(
        "android-fs.txt",
        "grep -E 'binder|ashmem' /proc/filesystems /proc/mounts",
    );
    if tem("waydroid") {
        c.run("android-waydroid-status.txt", &["waydroid", "status"]);
        c.sh(
            "android-waydroid-log.txt",
            "tail -n 400 /var/lib/waydroid/waydroid.log 2>/dev/null || waydroid log",
        );
        c.dump(
            "android-waydroid-cfg.txt",
            &[
                "/var/lib/waydroid/waydroid.cfg",
                "/var/lib/waydroid/waydroid_base.prop",
            ],
        );
        c.run("android-props.txt", &["waydroid", "shell", "--", "getprop"]);
        c.run(
            "android-surfaceflinger.txt",
            &["waydroid", "shell", "--", "dumpsys", "SurfaceFlinger"],
        );
    }
    c.run_se("lxc-ls", "android-lxc.txt", &["lxc-ls", "-f"]);
    // onde o LXC pôs o cgroup do contêiner (o rhos-runtime lê o estado daí; pendência das slices)
    c.sh(
        "android-cgroup.txt",
        r#"find /sys/fs/cgroup -maxdepth 5 -name 'lxc.payload.waydroid' -exec sh -c 'for d; do echo "== $d"; cat "$d/cgroup.events" "$d/memory.current" 2>/dev/null; done' sh {} +"#,
    );
    c.sh(
        "android-servicos.txt",
        r#"systemctl list-units --all --no-pager | grep -i -E "waydroid|lxc|android|anbox|rhos""#,
    );
    c.dmesg(
        "android-dmesg.txt",
        "binder|ashmem|lxc|waydroid|anbox",
        None,
    );
}

/// Apaga qualquer arquivo que, por engano, tenha nome de credencial.
fn limpar_credenciais(d: &Path) {
    let r = Regex::new(
        r"(?i)(config\.vdf|loginusers|ssfn|\.nmconnection|wpa_supplicant|id_rsa|id_ed25519)",
    )
    .unwrap();
    for e in fs::read_dir(d).into_iter().flatten().flatten() {
        let p = e.path();
        if p.is_dir() {
            limpar_credenciais(&p);
        } else if r.is_match(&e.file_name().to_string_lossy()) {
            let _ = fs::remove_file(p);
        }
    }
}

pub fn rodar(args: &[String]) -> Result<(), String> {
    let pedidas = if args.is_empty() {
        TODAS.to_string()
    } else {
        args.join(" ")
    };
    let area = |a: &str| pedidas.split_whitespace().any(|x| x == a);
    let base = pasta_logs();
    let ts = carimbo();
    let nome = format!("coleta-{ts}");
    let out = base.join(&nome);
    fs::create_dir_all(&out).map_err(|e| format!("não consegui criar {}: {e}", out.display()))?;
    println!("RhOS coleta {ts} -> {} (áreas: {pedidas})", out.display());
    let mut leia = format!("areas={pedidas}\ndata={ts}\n");
    if unsafe { libc::geteuid() } != 0 {
        leia.push_str("aviso: sem root, dmesg e debugfs podem faltar\n");
    }
    let _ =
        fs::File::create(out.join("LEIA-ME.txt")).and_then(|mut f| f.write_all(leia.as_bytes()));
    let dmesg = Command::new("dmesg")
        .output()
        .map(|o| String::from_utf8_lossy(&o.stdout).into_owned())
        .unwrap_or_default();
    let c = Coleta {
        out: out.clone(),
        dmesg,
    };
    type Area = (&'static str, fn(&Coleta));
    let areas: [Area; 9] = [
        ("base", area_base),
        ("power", area_power),
        ("gpu", area_gpu),
        ("bt", area_bt),
        ("wifi", area_wifi),
        ("audio", area_audio),
        ("relogio", area_relogio),
        ("steam", area_steam),
        ("android", area_android),
    ];
    for (n, f) in areas {
        if area(n) {
            f(&c);
        }
    }
    limpar_credenciais(&out);
    let ok = Command::new("tar")
        .arg("-C")
        .arg(&base)
        .arg("-czf")
        .arg(base.join(format!("{nome}.tar.gz")))
        .arg(&nome)
        .status()
        .map(|s| s.success())
        .unwrap_or(false);
    if ok {
        println!("pronto: {}", base.join(format!("{nome}.tar.gz")).display());
    }
    Ok(())
}

/// rhos coleta-cartao: coleta direto em rhos/logs na FAT do cartão e guarda as 9 mais novas.
pub fn cartao(args: &[String]) -> Result<(), String> {
    let dev = Path::new("/dev/disk/by-label/RHOS");
    if !dev.exists() {
        eprintln!("rhos-coleta: sem a FAT do RhOS (LABEL=RHOS)");
        return Ok(());
    }
    let ponto = PathBuf::from("/run/rhos/fat-coleta");
    fs::create_dir_all(&ponto).map_err(|e| e.to_string())?;
    let montou = Command::new("mount")
        .args(["-t", "vfat", "-o", "rw,nosuid,nodev,noexec,umask=022"])
        .arg(dev)
        .arg(&ponto)
        .status()
        .map(|s| s.success())
        .unwrap_or(false);
    if !montou {
        return Err("não montei a FAT".into());
    }
    let logs = ponto.join("rhos/logs");
    let _ = fs::create_dir_all(&logs);
    // junta tudo na RAM (/run) e grava UM .tar.gz na FAT: dezenas de arquivos pequenos direto na FAT do
    // cartão estouravam os 60 s do desligamento e saíam com 0 bytes (1º teste da v8)
    let tmp = PathBuf::from("/run/rhos/coleta-tmp");
    let _ = fs::remove_dir_all(&tmp);
    fs::create_dir_all(&tmp).map_err(|e| e.to_string())?;
    std::env::set_var("LOGDIR", &tmp);
    if args.iter().any(|a| a == "desligando") {
        std::env::set_var("RHOS_COLETA_LEVE", "1");
    }
    let r = rodar(&[]);
    for e in fs::read_dir(&tmp).into_iter().flatten().flatten() {
        let n = e.file_name().to_string_lossy().into_owned();
        if n.ends_with(".tar.gz") {
            if let Err(err) = fs::copy(e.path(), logs.join(&n)) {
                eprintln!("rhos-coleta: não copiei {n} para o cartão: {err}");
            }
        }
    }
    let _ = fs::remove_dir_all(&tmp);
    // pastas abertas de coletas antigas ocupam espaço à toa (o .tar.gz tem tudo); mantém os 9 .tar.gz mais novos
    let mut tars = Vec::new();
    for e in fs::read_dir(&logs).into_iter().flatten().flatten() {
        let n = e.file_name().to_string_lossy().into_owned();
        if !n.starts_with("coleta-") {
            continue;
        }
        if e.path().is_dir() {
            let _ = fs::remove_dir_all(e.path());
        } else if n.ends_with(".tar.gz") {
            let m = e.metadata().and_then(|m| m.modified()).ok();
            tars.push((m, e.path()));
        }
    }
    tars.sort_by_key(|t| std::cmp::Reverse(t.0));
    for (_, p) in tars.into_iter().skip(9) {
        let _ = fs::remove_file(p);
    }
    unsafe { libc::sync() };
    let _ = Command::new("umount").arg(&ponto).status();
    r?;
    println!("rhos-coleta: coleta gravada em rhos/logs no cartão");
    Ok(())
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn mascara_senhas_e_argumentos() {
        assert_eq!(mascarar("psk=segredo123 x"), "psk=<mascarado> x");
        assert_eq!(mascarar("Senha: abc"), "Senha: <mascarado>");
        assert!(
            !mascarar("nmcli device wifi connect Casa password segredo123").contains("segredo123")
        );
        assert_eq!(mascarar("nada aqui"), "nada aqui");
    }

    #[test]
    fn curinga_e_chaves() {
        assert!(
            casa("cpu*", "cpu0")
                && casa("thermal_zone*", "thermal_zone12")
                && !casa("cpu*", "xcpu")
        );
        assert!(casa("steamrt*_platform_*", "steamrt3_platform_0.1"));
        let d = std::env::temp_dir().join(format!("rhos-coleta-{}", std::process::id()));
        for c in ["cpu0", "cpu1", "outro"] {
            fs::create_dir_all(d.join(c)).unwrap();
            fs::write(d.join(c).join("a"), "1").unwrap();
            fs::write(d.join(c).join("b"), "2").unwrap();
        }
        let v = expandir(&format!("{}/cpu*/{{a,b}}", d.display()));
        assert_eq!(v.len(), 4);
        fs::remove_dir_all(&d).unwrap();
    }
}
