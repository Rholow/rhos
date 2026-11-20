//! Caixa dos apps Android em Rust, no lugar do bubblewrap (pedido do dono, 20/11/2026: "tudo em Rust,
//! mesmo de terceiros, se possível"). Interpreta o MESMO subconjunto de opções que `apk::comando_bwrap`
//! gera (a especificação é uma só; RHOS_CAIXA=bwrap volta ao bubblewrap como reserva):
//!
//!   --ro-bind/--bind/--ro-bind-try/--bind-try/--dev-bind/--dev-bind-try <origem> <destino>
//!   --dev <destino>   --proc <destino>   --tmpfs <destino>   --setenv <nome> <valor>
//!   --unshare-pid   --unshare-ipc   --die-with-parent   --new-session   <comando> [args...]
//!
//! Como o bubblewrap sem setuid: namespaces de usuário (o uid de fora é o mesmo dentro), montagem, PID e
//! IPC; a raiz nova é montada num tmpfs particular, cada bind entra nela e o `pivot_root` troca a raiz.
//! O processo de fora só espera o de dentro (PID 1 da caixa) e devolve o código de saída dele.

use std::ffi::CString;
use std::fs;
use std::os::unix::process::CommandExt;
use std::path::{Path, PathBuf};

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Montagem {
    Bind {
        origem: PathBuf,
        destino: String,
        so_leitura: bool,
        tentar: bool,
        dispositivos: bool,
    },
    Dev(String),
    Proc(String),
    Tmpfs(String),
}

#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct Caixa {
    pub montagens: Vec<Montagem>,
    pub env: Vec<(String, String)>,
    pub pid: bool,
    pub ipc: bool,
    pub morrer_com_o_pai: bool,
    pub nova_sessao: bool,
    pub comando: Vec<String>,
}

/// Lê as opções no formato do bubblewrap (só as que o RhOS usa; qualquer outra é erro, nada passa calado).
pub fn ler(args: &[String]) -> Result<Caixa, String> {
    let mut c = Caixa::default();
    let mut i = 0;
    let arg = |i: usize| {
        args.get(i)
            .cloned()
            .ok_or_else(|| format!("faltou valor depois de {}", args[i - 1]))
    };
    while i < args.len() {
        let a = args[i].as_str();
        match a {
            "--ro-bind" | "--bind" | "--ro-bind-try" | "--bind-try" | "--dev-bind"
            | "--dev-bind-try" => {
                let (o, d) = (arg(i + 1)?, arg(i + 2)?);
                c.montagens.push(Montagem::Bind {
                    origem: PathBuf::from(o),
                    destino: d,
                    so_leitura: a.starts_with("--ro-"),
                    tentar: a.ends_with("-try"),
                    dispositivos: a.starts_with("--dev-"),
                });
                i += 3;
            }
            "--dev" => {
                c.montagens.push(Montagem::Dev(arg(i + 1)?));
                i += 2;
            }
            "--proc" => {
                c.montagens.push(Montagem::Proc(arg(i + 1)?));
                i += 2;
            }
            "--tmpfs" => {
                c.montagens.push(Montagem::Tmpfs(arg(i + 1)?));
                i += 2;
            }
            "--setenv" => {
                c.env.push((arg(i + 1)?, arg(i + 2)?));
                i += 3;
            }
            "--unshare-pid" => (c.pid, i) = (true, i + 1),
            "--unshare-ipc" => (c.ipc, i) = (true, i + 1),
            "--die-with-parent" => (c.morrer_com_o_pai, i) = (true, i + 1),
            "--new-session" => (c.nova_sessao, i) = (true, i + 1),
            o if o.starts_with("--") => return Err(format!("opção da caixa desconhecida: {o}")),
            _ => {
                c.comando = args[i..].to_vec();
                break;
            }
        }
    }
    if c.comando.is_empty() {
        return Err("caixa sem comando".into());
    }
    if !matches!(c.montagens.first(), Some(Montagem::Bind { destino, .. }) if destino == "/") {
        return Err("a 1ª montagem tem de ser a raiz da caixa (--ro-bind <caixa> /)".into());
    }
    Ok(c)
}

fn cs(p: &Path) -> Result<CString, String> {
    CString::new(p.as_os_str().as_encoded_bytes())
        .map_err(|_| format!("caminho inválido: {}", p.display()))
}

fn erro_sis(o_que: &str, p: &Path) -> String {
    format!(
        "{o_que} {}: {}",
        p.display(),
        std::io::Error::last_os_error()
    )
}

fn montar(
    origem: Option<&Path>,
    alvo: &Path,
    tipo: Option<&str>,
    flags: libc::c_ulong,
    dados: Option<&str>,
) -> Result<(), String> {
    let o = origem.map(cs).transpose()?;
    let a = cs(alvo)?;
    let t = tipo.map(|t| CString::new(t).unwrap());
    let d = dados.map(|d| CString::new(d).unwrap());
    let r = unsafe {
        libc::mount(
            o.as_ref().map_or(std::ptr::null(), |x| x.as_ptr()),
            a.as_ptr(),
            t.as_ref().map_or(std::ptr::null(), |x| x.as_ptr()),
            flags,
            d.as_ref()
                .map_or(std::ptr::null(), |x| x.as_ptr() as *const libc::c_void),
        )
    };
    if r != 0 {
        return Err(erro_sis(
            &format!("mount {:?}", tipo.unwrap_or("bind")),
            alvo,
        ));
    }
    Ok(())
}

/// Remonta um bind com flags novas, mantendo as que o kernel trava num namespace de usuário (nosuid,
/// nodev, noexec, atime): sem elas o remount dá EPERM.
fn remontar(alvo: &Path, extra: libc::c_ulong) -> Result<(), String> {
    let a = cs(alvo)?;
    let mut st: libc::statvfs = unsafe { std::mem::zeroed() };
    if unsafe { libc::statvfs(a.as_ptr(), &mut st) } != 0 {
        return Err(erro_sis("statvfs", alvo));
    }
    let mut f = libc::MS_BIND | libc::MS_REMOUNT | extra;
    for (st_flag, ms) in [
        (libc::ST_NOSUID, libc::MS_NOSUID),
        (libc::ST_NODEV, libc::MS_NODEV),
        (libc::ST_NOEXEC, libc::MS_NOEXEC),
        (libc::ST_NOATIME, libc::MS_NOATIME),
        (libc::ST_NODIRATIME, libc::MS_NODIRATIME),
        (libc::ST_RELATIME, libc::MS_RELATIME),
        (libc::ST_RDONLY, libc::MS_RDONLY),
    ] {
        if st.f_flag & st_flag != 0 {
            f |= ms;
        }
    }
    montar(None, alvo, None, f, None)
}

/// Garante o ponto de montagem (pasta, ou arquivo vazio se a origem for arquivo). Na caixa só leitura ele já
/// tem de existir (rhos apk preparar-caixa); dentro de uma pasta gravável (ex.: /home/app) é criado aqui.
fn ponto(alvo: &Path, arquivo: bool) -> Result<(), String> {
    if alvo.symlink_metadata().is_ok() {
        return Ok(());
    }
    if arquivo {
        if let Some(p) = alvo.parent() {
            fs::create_dir_all(p).map_err(|e| format!("{}: {e}", p.display()))?;
        }
        fs::write(alvo, b"").map_err(|e| format!("ponto de montagem {}: {e}", alvo.display()))
    } else {
        fs::create_dir_all(alvo).map_err(|e| format!("ponto de montagem {}: {e}", alvo.display()))
    }
}

fn dentro(raiz: &Path, destino: &str) -> PathBuf {
    raiz.join(destino.trim_start_matches('/'))
}

/// Durante a montagem a raiz de fora fica em /raiz-velha (pivot_root para o tmpfs de trabalho): as origens
/// são lidas de lá, então nada some, nem o que estiver em /tmp.
const VELHA: &str = "/raiz-velha";
const NOVA: &str = "/raiz";

fn de_fora(p: &Path) -> PathBuf {
    dentro(Path::new(VELHA), &p.to_string_lossy())
}

fn pivotar(nova: &str, velha: &str) -> Result<(), String> {
    let (n, v) = (CString::new(nova).unwrap(), CString::new(velha).unwrap());
    if unsafe { libc::syscall(libc::SYS_pivot_root, n.as_ptr(), v.as_ptr()) } != 0 {
        return Err(erro_sis("pivot_root", Path::new(nova)));
    }
    Ok(())
}

/// /dev mínimo: tmpfs com os nós de sempre ligados aos de fora (num namespace de usuário não dá para criar
/// nós; um bind do nó de fora funciona), os links padrão e um /dev/shm próprio.
fn montar_dev(alvo: &Path) -> Result<(), String> {
    montar(
        Some(Path::new("tmpfs")),
        alvo,
        Some("tmpfs"),
        libc::MS_NOSUID,
        Some("mode=0755"),
    )?;
    for n in ["null", "zero", "full", "random", "urandom", "tty"] {
        let fora = de_fora(&Path::new("/dev").join(n));
        if !fora.exists() {
            continue;
        }
        let d = alvo.join(n);
        fs::write(&d, b"").map_err(|e| format!("{}: {e}", d.display()))?;
        montar(Some(&fora), &d, None, libc::MS_BIND, None)?;
    }
    for (nome, para) in [
        ("fd", "/proc/self/fd"),
        ("stdin", "/proc/self/fd/0"),
        ("stdout", "/proc/self/fd/1"),
        ("stderr", "/proc/self/fd/2"),
        ("core", "/proc/kcore"),
    ] {
        let _ = std::os::unix::fs::symlink(para, alvo.join(nome));
    }
    let shm = alvo.join("shm");
    fs::create_dir_all(&shm).map_err(|e| format!("{}: {e}", shm.display()))?;
    montar(
        Some(Path::new("tmpfs")),
        &shm,
        Some("tmpfs"),
        libc::MS_NOSUID | libc::MS_NODEV,
        Some("mode=1777"),
    )
}

/// Monta tudo na raiz nova (`raiz`, um tmpfs particular) e troca a raiz. Roda já dentro dos namespaces.
fn montar_tudo(c: &Caixa, raiz: &Path) -> Result<(), String> {
    for m in &c.montagens {
        match m {
            Montagem::Bind {
                origem,
                destino,
                so_leitura,
                tentar,
                dispositivos,
            } => {
                let origem = &de_fora(origem);
                if !origem.exists() {
                    if *tentar {
                        continue;
                    }
                    return Err(format!("não existe: {}", origem.display()));
                }
                let alvo = if destino == "/" {
                    raiz.to_path_buf()
                } else {
                    dentro(raiz, destino)
                };
                ponto(&alvo, !origem.is_dir())?;
                montar(
                    Some(origem),
                    &alvo,
                    None,
                    libc::MS_BIND | libc::MS_REC,
                    None,
                )?;
                let mut extra = 0;
                if *so_leitura {
                    extra |= libc::MS_RDONLY;
                }
                if !*dispositivos {
                    extra |= libc::MS_NODEV;
                }
                if extra != 0 {
                    remontar(&alvo, extra)?;
                }
            }
            Montagem::Dev(d) => montar_dev(&dentro(raiz, d))?,
            Montagem::Proc(d) => montar(
                Some(Path::new("proc")),
                &dentro(raiz, d),
                Some("proc"),
                libc::MS_NOSUID | libc::MS_NODEV | libc::MS_NOEXEC,
                None,
            )?,
            Montagem::Tmpfs(d) => montar(
                Some(Path::new("tmpfs")),
                &dentro(raiz, d),
                Some("tmpfs"),
                libc::MS_NOSUID | libc::MS_NODEV,
                Some("mode=1777"),
            )?,
        }
    }
    // pivot_root(".", "."): o tmpfs de trabalho (com a raiz de fora dentro) fica empilhado embaixo e sai
    // com um umount preguiçoso (não precisa de pasta para ele dentro da caixa, que é só leitura)
    std::env::set_current_dir(raiz).map_err(|e| format!("cd {}: {e}", raiz.display()))?;
    pivotar(".", ".")?;
    let ponto_atual = CString::new(".").unwrap();
    if unsafe { libc::umount2(ponto_atual.as_ptr(), libc::MNT_DETACH) } != 0 {
        return Err(erro_sis("umount da raiz antiga", raiz));
    }
    std::env::set_current_dir("/").map_err(|e| format!("cd /: {e}"))
}

fn escrever(arq: &str, t: &str) -> Result<(), String> {
    fs::write(arq, t).map_err(|e| format!("{arq}: {e}"))
}

fn esperar(pid: libc::pid_t) -> i32 {
    let mut st = 0;
    loop {
        let r = unsafe { libc::waitpid(pid, &mut st, 0) };
        if r == pid {
            break;
        }
        if r < 0 && std::io::Error::last_os_error().raw_os_error() != Some(libc::EINTR) {
            return 1;
        }
    }
    if libc::WIFEXITED(st) {
        libc::WEXITSTATUS(st)
    } else {
        128 + libc::WTERMSIG(st)
    }
}

/// Avisa o processo de fora que a caixa falhou ANTES de o app começar (ele então usa o bubblewrap) e sai.
fn falhar(aviso: libc::c_int, m: String) -> ! {
    eprintln!("rhos-caixa: {m}");
    let b = m.as_bytes();
    unsafe {
        libc::write(aviso, b.as_ptr() as *const libc::c_void, b.len());
        libc::_exit(1)
    }
}

/// Entra na caixa e roda o comando. Sucesso: não volta (sai com o código do app). Erro: a caixa não montou
/// e o app nem começou; quem chamou pode tentar o bubblewrap.
///
/// Processos: este (fica FORA dos namespaces, só espera) → filho que cria os namespaces → PID 1 da caixa
/// (monta tudo e recolhe os filhos) → o app (PID 2). Um pipe com CLOEXEC diz se deu certo: ele fecha sem
/// nada quando o app faz o exec; qualquer falha antes disso escreve o motivo nele.
pub fn executar(c: &Caixa) -> Result<std::convert::Infallible, String> {
    let mut fds = [0 as libc::c_int; 2];
    if unsafe { libc::pipe2(fds.as_mut_ptr(), libc::O_CLOEXEC) } != 0 {
        return Err(format!("pipe: {}", std::io::Error::last_os_error()));
    }
    let (ler_fd, aviso) = (fds[0], fds[1]);
    let filho = unsafe { libc::fork() };
    if filho < 0 {
        return Err(format!("fork: {}", std::io::Error::last_os_error()));
    }
    if filho > 0 {
        unsafe { libc::close(aviso) };
        let mut motivo = Vec::new();
        let mut buf = [0u8; 512];
        loop {
            let n = unsafe { libc::read(ler_fd, buf.as_mut_ptr() as *mut libc::c_void, buf.len()) };
            if n > 0 {
                motivo.extend_from_slice(&buf[..n as usize]);
            } else if n == 0 || std::io::Error::last_os_error().raw_os_error() != Some(libc::EINTR)
            {
                break;
            }
        }
        unsafe { libc::close(ler_fd) };
        let codigo = esperar(filho);
        if !motivo.is_empty() {
            return Err(String::from_utf8_lossy(&motivo).into_owned());
        }
        std::process::exit(codigo);
    }
    // --- filho: cria os namespaces ---
    unsafe { libc::close(ler_fd) };
    let (uid, gid) = unsafe { (libc::getuid(), libc::getgid()) };
    let mut flags = libc::CLONE_NEWUSER | libc::CLONE_NEWNS;
    if c.pid {
        flags |= libc::CLONE_NEWPID;
    }
    if c.ipc {
        flags |= libc::CLONE_NEWIPC;
    }
    if c.morrer_com_o_pai {
        unsafe { libc::prctl(libc::PR_SET_PDEATHSIG, libc::SIGKILL) };
    }
    if unsafe { libc::unshare(flags) } != 0 {
        falhar(
            aviso,
            format!(
                "unshare (namespaces de usuário liberados?): {}",
                std::io::Error::last_os_error()
            ),
        );
    }
    // o mesmo uid/gid dentro e fora: os arquivos do app continuam do usuário do console
    for (arq, t) in [
        ("/proc/self/setgroups", "deny".to_string()),
        ("/proc/self/uid_map", format!("{uid} {uid} 1")),
        ("/proc/self/gid_map", format!("{gid} {gid} 1")),
    ] {
        if let Err(e) = escrever(arq, &t) {
            falhar(aviso, e);
        }
    }
    // com --unshare-pid só os filhos entram no PID novo: o próximo vira o PID 1 da caixa
    let init = unsafe { libc::fork() };
    if init < 0 {
        falhar(aviso, format!("fork: {}", std::io::Error::last_os_error()));
    }
    if init > 0 {
        unsafe { libc::close(aviso) };
        let codigo = esperar(init);
        unsafe { libc::_exit(codigo) }
    }
    // --- PID 1 da caixa ---
    if c.morrer_com_o_pai {
        unsafe { libc::prctl(libc::PR_SET_PDEATHSIG, libc::SIGKILL) };
    }
    if let Err(e) = montar(
        None,
        Path::new("/"),
        None,
        libc::MS_REC | libc::MS_PRIVATE,
        None,
    ) {
        falhar(aviso, e);
    }
    // tmpfs de trabalho (montado em /tmp só neste namespace) vira a raiz; a de fora fica em /raiz-velha
    let base = Path::new("/tmp");
    if let Err(e) = montar(
        Some(Path::new("tmpfs")),
        base,
        Some("tmpfs"),
        libc::MS_NOSUID | libc::MS_NODEV,
        Some("mode=0755"),
    ) {
        falhar(aviso, e);
    }
    for d in [VELHA, NOVA] {
        if let Err(e) = fs::create_dir_all(dentro(base, d)) {
            falhar(aviso, format!("{d}: {e}"));
        }
    }
    if let Err(e) = std::env::set_current_dir(base) {
        falhar(aviso, format!("cd /tmp: {e}"));
    }
    if let Err(e) = pivotar(".", VELHA.trim_start_matches('/')) {
        falhar(aviso, e);
    }
    if let Err(e) = montar_tudo(c, Path::new(NOVA)) {
        falhar(aviso, e);
    }
    // mini-init (como o do bubblewrap): recolhe os filhos (o ATL abre dex2oat; órfãos sobem para o PID 1) e
    // sai com o código do app. O app não pode ser o PID 1: o kernel ignora os sinais que o PID 1 manda a si
    // mesmo e uma queda dele ficava pendurada (teste no PC).
    let app = unsafe { libc::fork() };
    if app < 0 {
        falhar(
            aviso,
            format!("fork do app: {}", std::io::Error::last_os_error()),
        );
    }
    if app == 0 {
        if c.morrer_com_o_pai {
            unsafe { libc::prctl(libc::PR_SET_PDEATHSIG, libc::SIGKILL) };
        }
        if c.nova_sessao {
            unsafe { libc::setsid() };
        }
        let e = std::process::Command::new(&c.comando[0])
            .args(&c.comando[1..])
            .envs(c.env.iter().map(|(k, v)| (k, v)))
            .exec();
        falhar(aviso, format!("{}: {e}", c.comando[0]));
    }
    unsafe { libc::close(aviso) };
    let mut codigo = 1;
    loop {
        let mut st = 0;
        let r = unsafe { libc::waitpid(-1, &mut st, 0) };
        if r == app {
            codigo = if libc::WIFEXITED(st) {
                libc::WEXITSTATUS(st)
            } else {
                128 + libc::WTERMSIG(st)
            };
            break;
        }
        if r < 0 {
            match std::io::Error::last_os_error().raw_os_error() {
                Some(libc::EINTR) => continue,
                _ => break,
            }
        }
    }
    unsafe { libc::_exit(codigo) }
}

#[cfg(test)]
mod testes {
    use super::*;

    fn v(s: &[&str]) -> Vec<String> {
        s.iter().map(|x| x.to_string()).collect()
    }

    #[test]
    fn le_a_especificacao_do_apk() {
        let a = crate::apk::comando_bwrap(
            Path::new("/usr/lib/rhos/atl"),
            Path::new("/apks/x.apk"),
            Path::new("/d"),
            "/run/user/1000",
            "wayland-0",
            Path::new("/c/art"),
        );
        let c = ler(&a).unwrap();
        assert!(c.pid && c.ipc && c.morrer_com_o_pai && c.nova_sessao);
        assert_eq!(c.comando[0], "/usr/bin/android-translation-layer");
        assert!(c.env.contains(&("ATL_FORCE_FULLSCREEN".into(), "1".into())));
        assert!(c.montagens.contains(&Montagem::Bind {
            origem: "/apks".into(),
            destino: "/data/app".into(),
            so_leitura: true,
            tentar: false,
            dispositivos: false
        }));
        assert!(c.montagens.contains(&Montagem::Bind {
            origem: "/dev/dri".into(),
            destino: "/dev/dri".into(),
            so_leitura: false,
            tentar: true,
            dispositivos: true
        }));
        assert!(c.montagens.contains(&Montagem::Proc("/proc".into())));
    }

    #[test]
    fn recusa_o_que_nao_conhece() {
        assert!(ler(&v(&["--ro-bind", "/x", "/", "--cap-add", "ALL", "sh"])).is_err());
        assert!(ler(&v(&["--ro-bind", "/x", "/"])).is_err(), "sem comando");
        assert!(
            ler(&v(&["--bind", "/x", "/a", "sh"])).is_err(),
            "raiz primeiro"
        );
        assert!(ler(&v(&["--ro-bind", "/x"])).is_err(), "valor faltando");
    }
}
