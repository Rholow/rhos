//! Janela Wayland em tela cheia (sob o cage). Desenho em software (wl_shm) e redesenho só quando algo
//! muda: entrada, toque ou o relógio (a cada 1 s). Nada de quadros contínuos: poupa a CPU do A57.

use crate::estado::{Entrada, Estado, ALTURA, LARGURA};
use crate::primeiro::{Fase, FaseWifi, Pedido, Primeiro, Resposta};
use crate::sistema;
use crate::tela::Tela;
use smithay_client_toolkit::reexports::calloop::{channel, timer::Timer, EventLoop, LoopHandle};
use smithay_client_toolkit::reexports::calloop_wayland_source::WaylandSource;
use smithay_client_toolkit::reexports::client::{
    globals::registry_queue_init,
    protocol::{wl_keyboard, wl_output, wl_pointer, wl_seat, wl_shm, wl_surface, wl_touch},
    Connection, QueueHandle,
};
use smithay_client_toolkit::{
    compositor::{CompositorHandler, CompositorState},
    delegate_compositor, delegate_keyboard, delegate_output, delegate_pointer, delegate_registry,
    delegate_seat, delegate_shm, delegate_touch, delegate_xdg_shell, delegate_xdg_window,
    output::{OutputHandler, OutputState},
    registry::{ProvidesRegistryState, RegistryState},
    registry_handlers,
    seat::{
        keyboard::{KeyEvent, KeyboardHandler, Keysym, Modifiers},
        pointer::{PointerEvent, PointerEventKind, PointerHandler},
        touch::TouchHandler,
        Capability, SeatHandler, SeatState,
    },
    shell::{
        xdg::{
            window::{Window, WindowConfigure, WindowDecorations, WindowHandler},
            XdgShell,
        },
        WaylandSurface,
    },
    shm::{slot::SlotPool, Shm, ShmHandler},
};
use std::time::Duration;
use tiny_skia::{FilterQuality, Pixmap, PixmapPaint, Transform};

struct App {
    registro: RegistryState,
    assentos: SeatState,
    saidas: OutputState,
    shm: Shm,
    pool: SlotPool,
    janela: Window,
    largura: u32,
    altura: u32,
    configurada: bool,
    sujo: bool,
    sair: bool,
    teclado: Option<wl_keyboard::WlKeyboard>,
    ponteiro: Option<wl_pointer::WlPointer>,
    toque: Option<wl_touch::WlTouch>,
    estado: Estado,
    /// Primeira inicialização em andamento (boas-vindas, Wi-Fi, atualização); None = abas.
    primeiro: Option<Primeiro>,
    /// Tela de Wi-Fi das Configurações (a mesma lógica do 1º boot, em modo_config).
    wifi_cfg: Option<Primeiro>,
    /// Tela de Bluetooth das Configurações.
    bt: Option<crate::bt::Bt>,
    /// Loja de apps (aba Android).
    loja: Option<crate::loja::Loja>,
    /// Entrar na Steam pelo QR (rhos-steam login-qr) e o processo dele.
    login: Option<crate::login_steam::LoginSteam>,
    login_filho: Option<std::process::Child>,
    respostas_login: channel::Sender<crate::login_steam::RespostaLogin>,
    /// Última atualização da biblioteca da conta (rhos-steam biblioteca) e se há uma em andamento.
    biblioteca_rede: Option<std::time::Instant>,
    biblioteca_rede_rodando: std::sync::Arc<std::sync::atomic::AtomicBool>,
    respostas_loja: channel::Sender<crate::loja::RespostaLoja>,
    respostas: channel::Sender<Resposta>,
    respostas_bt: channel::Sender<crate::bt::RespostaBt>,
    /// Data do cache dos apps Android já lido (recarrega quando o rhos-runtime grava de novo).
    apps_lidos: Option<std::time::SystemTime>,
    /// Assinatura das bibliotecas Steam já lida (relê os jogos quando muda).
    jogos_lidos: Option<Vec<Option<std::time::SystemTime>>>,
    biblioteca_chegando: Option<std::sync::mpsc::Receiver<crate::steam::Biblioteca>>,
    /// Jogo sendo aberto pela Steam escondida (nome, desde): aviso na tela até a janela do jogo aparecer.
    abrindo_jogo: Option<(String, std::time::Instant)>,
    /// Os APKs do cartão já foram conferidos neste boot (instala sozinho uma vez, em segundo plano).
    apks_conferidos: bool,
    tela: Tela,
    ultima_hora: String,
    ultimo_aviso: Option<String>,
    sons: crate::som::Sons,
    /// A janela da interface é a da frente (estado "activated" do compositor). O controle é lido direto
    /// do evdev (funciona com outro app na frente): sem esta trava, navegar na Steam também apertava os
    /// cartões da interface escondida atrás (5º boot: o Android abriu sozinho durante um download).
    ativa: bool,
    /// Desde quando a interface se considera ATRÁS de um app que ela mesma abriu (Steam, app Android).
    /// 6º boot: o cage não avisou a troca de foco e a interface, por baixo da Steam, continuava obedecendo
    /// ao controle e redesenhando (o relógio e "Painel rápido" vazavam pela Steam). Volta à frente quando
    /// chega um toque/clique/teclado na janela dela, o compositor a reativa, o HOME segurado fecha os apps
    /// ou a Steam termina.
    atras_desde: Option<std::time::Instant>,
    /// Qual app a interface abriu por último (para saber quando ele terminou).
    atras_de: Option<&'static str>,
    /// Indicador de volume na tela até este instante (volume em %, None = sem saída de som).
    volume: Option<(std::time::Instant, Option<u8>)>,
    _laco: LoopHandle<'static, App>,
}

impl App {
    /// Converte coordenadas da janela (que pode ser 1920x1080 no dock) para a tela lógica 1280x720.
    fn logico(&self, x: f64, y: f64) -> (i32, i32) {
        let sx = LARGURA as f64 / self.largura.max(1) as f64;
        let sy = ALTURA as f64 / self.altura.max(1) as f64;
        ((x * sx) as i32, (y * sy) as i32)
    }

    fn entrada(&mut self, e: Entrada) {
        use crate::som::Som;
        if matches!(e, Entrada::VolumeMais | Entrada::VolumeMenos) {
            let v = sistema::mudar_volume(e == Entrada::VolumeMais);
            self.volume = Some((std::time::Instant::now() + Duration::from_millis(1500), v));
            self.sons.tocar(Som::Volume);
            self.sujo = true;
            return;
        }
        // HOME segurado: fecha o que estiver na frente (Steam, app Android) e volta ao RhOS. É a saída
        // enquanto o compositor não alterna janelas (o cage mostra sempre a última).
        if e == Entrada::HomeLongo {
            if !self.em_frente() {
                sistema::executar(&crate::estado::Acao::FecharApps);
                self.sons.tocar(Som::Voltar);
                self.voltar_a_frente("HOME segurado");
            }
            return;
        }
        // Steam, Android ou outro app na frente: o controle é dele (só o volume e o HOME segurado valem)
        if !self.em_frente() {
            return;
        }
        match e {
            Entrada::A | Entrada::Mais => self.sons.tocar(Som::Confirmar),
            Entrada::B | Entrada::Home => self.sons.tocar(Som::Voltar),
            Entrada::Cima
            | Entrada::Baixo
            | Entrada::Esquerda
            | Entrada::Direita
            | Entrada::L
            | Entrada::R
            | Entrada::X
            | Entrada::Y
            | Entrada::Caractere(_)
            | Entrada::Toque(..) => self.sons.tocar(Som::Mover),
            _ => {}
        }
        if let Some(p) = self.primeiro.as_mut() {
            let pedidos = p.entrada(e);
            self.executar(pedidos);
            self.sujo = true;
            return;
        }
        // HOME nas telas das Configurações e na loja: fecha a tela e volta ao Início (saída garantida)
        if e == Entrada::Home
            && (self.wifi_cfg.is_some()
                || self.bt.is_some()
                || self.loja.is_some()
                || self.login.is_some())
        {
            self.wifi_cfg = None;
            self.bt = None;
            self.loja = None;
            self.executar_login(vec![crate::login_steam::PedidoLogin::Cancelar]);
            self.estado.entrada(Entrada::Home);
            self.sujo = true;
            return;
        }
        if let Some(w) = self.wifi_cfg.as_mut() {
            let pedidos = w.entrada(e);
            self.executar(pedidos);
            self.sujo = true;
            return;
        }
        if let Some(b) = self.bt.as_mut() {
            let pedidos = b.entrada(e);
            self.executar_bt(pedidos);
            self.sujo = true;
            return;
        }
        if let Some(l) = self.loja.as_mut() {
            let pedidos = l.entrada(e);
            self.executar_loja(pedidos);
            self.sujo = true;
            return;
        }
        if let Some(l) = self.login.as_mut() {
            let pedidos = l.entrada(e);
            self.executar_login(pedidos);
            self.sujo = true;
            return;
        }
        if let Some(a) = self.estado.entrada(e) {
            match a {
                crate::estado::Acao::AbrirWifi => {
                    let (p, pedidos) = Primeiro::config_wifi();
                    self.wifi_cfg = Some(p);
                    self.executar(pedidos);
                }
                crate::estado::Acao::LoginSteam => {
                    let (l, pedidos) = crate::login_steam::LoginSteam::abrir();
                    self.login = Some(l);
                    self.executar_login(pedidos);
                }
                crate::estado::Acao::AbrirLoja => {
                    let instalados = self.estado.apps.iter().map(|(_, id)| id.clone()).collect();
                    let (l, pedidos) =
                        crate::loja::Loja::abrir(sistema::loja_catalogo_ok(), instalados);
                    self.loja = Some(l);
                    self.executar_loja(pedidos);
                }
                crate::estado::Acao::AbrirBluetooth => {
                    let (b, pedidos) = crate::bt::Bt::abrir();
                    self.bt = Some(b);
                    self.executar_bt(pedidos);
                }
                crate::estado::Acao::Jogar(id) => {
                    // a Steam sobe escondida: a interface fica na frente com o aviso até o compositor
                    // mostrar a janela do jogo (a janela daqui perde o foco e fica preta sozinha)
                    sistema::executar(&a);
                    let nome = self
                        .estado
                        .jogos
                        .iter()
                        .find(|j| j.appid == id)
                        .map(|j| j.nome.clone())
                        .unwrap_or_else(|| "o jogo".into());
                    self.abrindo_jogo = Some((nome, std::time::Instant::now()));
                }
                crate::estado::Acao::AbrirSteam | crate::estado::Acao::InstalarJogo(_) => {
                    sistema::executar(&a);
                    self.ir_para_tras("steam");
                }
                crate::estado::Acao::AbrirApp(_) => {
                    sistema::executar(&a);
                    self.ir_para_tras("android");
                }
                _ => sistema::executar(&a),
            }
        }
        self.sujo = true;
    }

    /// A interface está na frente (o compositor diz que sim e ela não abriu um app que ainda está lá).
    fn em_frente(&self) -> bool {
        self.ativa && self.atras_desde.is_none()
    }

    fn ir_para_tras(&mut self, de: &'static str) {
        eprintln!("rhos-ui: {de} na frente; a interface fica atrás (sem controle, tela preta)");
        self.atras_desde = Some(std::time::Instant::now());
        self.atras_de = Some(de);
        self.sujo = true;
    }

    fn voltar_a_frente(&mut self, motivo: &str) {
        if self.atras_desde.take().is_some() {
            eprintln!("rhos-ui: interface de volta à frente ({motivo})");
        }
        self.atras_de = None;
        self.sujo = true;
    }

    /// A cada segundo: o app que a interface abriu ainda está lá? (Steam: a unidade rhos-steam; Android: a
    /// sessão). Se terminou, a interface volta à frente.
    fn conferir_app_na_frente(&mut self) {
        let (Some(desde), Some(de)) = (self.atras_desde, self.atras_de) else {
            return;
        };
        // dá tempo de a unidade aparecer (o systemd-run roda em segundo plano); depois disso, se ela já
        // terminou, volta logo (antes eram 20 s de tela preta quando o app caía na hora)
        if desde.elapsed() < Duration::from_secs(4) {
            return;
        }
        // a Steam é uma unidade só; os apps Android nativos, uma por app (rhos-apk-<id>)
        let unidade = if de == "steam" {
            "rhos-steam.service"
        } else {
            "rhos-apk-*"
        };
        let ativo = std::process::Command::new("systemctl")
            .args([
                "--user",
                "list-units",
                "--state=active",
                "--no-legend",
                unidade,
            ])
            .output()
            .map(|o| !String::from_utf8_lossy(&o.stdout).trim().is_empty())
            .unwrap_or(true);
        if !ativo {
            if de != "steam" {
                if let Some(m) = sistema::motivo_do_app_que_fechou() {
                    eprintln!("rhos-ui: {m}");
                    sistema::avisar(m);
                }
            }
            self.voltar_a_frente(&format!("{unidade} terminou"));
        }
    }

    /// Pedidos da tela de Bluetooth: o bluetoothctl demora (scan, pareamento), então numa thread.
    fn executar_bt(&mut self, pedidos: Vec<crate::bt::PedidoBt>) {
        use crate::bt::{PedidoBt, RespostaBt};
        for p in pedidos {
            eprintln!("rhos-ui: bluetooth: {p:?}");
            let tx = self.respostas_bt.clone();
            match p {
                PedidoBt::Fechar => self.bt = None,
                PedidoBt::Procurar => {
                    std::thread::spawn(move || {
                        let _ = tx.send(RespostaBt::Lista(sistema::bt_listar(true)));
                    });
                }
                PedidoBt::Listar => {
                    std::thread::spawn(move || {
                        let _ = tx.send(RespostaBt::Lista(sistema::bt_listar(false)));
                    });
                }
                PedidoBt::Conectar(m) => {
                    std::thread::spawn(move || {
                        let _ = tx.send(RespostaBt::Feito(sistema::bt_conectar(&m)));
                    });
                }
                PedidoBt::Desconectar(m) => {
                    std::thread::spawn(move || {
                        let _ = tx.send(RespostaBt::Feito(sistema::bt_desconectar(&m)));
                    });
                }
                PedidoBt::Esquecer(m) => {
                    std::thread::spawn(move || {
                        let _ = tx.send(RespostaBt::Feito(sistema::bt_esquecer(&m)));
                    });
                }
            }
        }
        self.sujo = true;
    }

    /// Pedidos da loja: baixar catálogo e APK demora, então numa thread (como o Bluetooth).
    fn executar_loja(&mut self, pedidos: Vec<crate::loja::PedidoLoja>) {
        use crate::loja::{PedidoLoja, RespostaLoja};
        for p in pedidos {
            eprintln!("rhos-ui: loja: {p:?}");
            let tx = self.respostas_loja.clone();
            match p {
                PedidoLoja::Fechar => self.loja = None,
                PedidoLoja::AtualizarCatalogo => {
                    std::thread::spawn(move || {
                        let _ = tx.send(RespostaLoja::Catalogo(sistema::loja_atualizar()));
                    });
                }
                PedidoLoja::Buscar(t) => {
                    std::thread::spawn(move || {
                        let _ = tx.send(RespostaLoja::Resultados(sistema::loja_buscar(&t)));
                    });
                }
                PedidoLoja::Instalar { id, nome } => {
                    std::thread::spawn(move || {
                        let _ =
                            tx.send(RespostaLoja::Instalado(sistema::loja_instalar(&id, &nome)));
                    });
                }
                PedidoLoja::Abrir(id) => {
                    // fecha a loja: ao voltar do app, cai na aba Android
                    self.loja = None;
                    sistema::executar(&crate::estado::Acao::AbrirApp(id));
                    self.ir_para_tras("android");
                }
            }
        }
        self.sujo = true;
    }

    /// Pedidos da tela de login da Steam: o rhos-steam login-qr fica rodando até o celular aprovar; uma
    /// thread lê as linhas dele ("QR <url>", "OK conta=...") e manda para a janela.
    fn executar_login(&mut self, pedidos: Vec<crate::login_steam::PedidoLogin>) {
        use crate::login_steam::{ler_linha, PedidoLogin, RespostaLogin};
        for p in pedidos {
            eprintln!("rhos-ui: login steam: {p:?}");
            match p {
                PedidoLogin::Iniciar => {
                    if let Some(mut c) = self.login_filho.take() {
                        let _ = c.kill();
                        let _ = c.wait();
                    }
                    let tx = self.respostas_login.clone();
                    match std::process::Command::new("rhos-steam")
                        .arg("login-qr")
                        .stdout(std::process::Stdio::piped())
                        .stderr(std::process::Stdio::piped())
                        .spawn()
                    {
                        Ok(mut c) => {
                            let saida = c.stdout.take();
                            let erros = c.stderr.take();
                            std::thread::spawn(move || {
                                use std::io::BufRead;
                                let mut ok = false;
                                if let Some(s) = saida {
                                    for l in
                                        std::io::BufReader::new(s).lines().map_while(Result::ok)
                                    {
                                        if let Some(r) = ler_linha(&l) {
                                            ok |= matches!(r, RespostaLogin::Ok(_));
                                            let _ = tx.send(r);
                                        }
                                    }
                                }
                                if !ok {
                                    let erro: Vec<String> = erros
                                        .map(|e| {
                                            std::io::BufReader::new(e)
                                                .lines()
                                                .map_while(Result::ok)
                                                .collect()
                                        })
                                        .unwrap_or_default();
                                    let motivo = crate::login_steam::motivo_do_erro(&erro);
                                    let _ = tx.send(RespostaLogin::Erro(motivo));
                                }
                            });
                            self.login_filho = Some(c);
                        }
                        Err(e) => {
                            let _ = tx.send(RespostaLogin::Erro(format!("rhos-steam: {e}")));
                        }
                    }
                }
                PedidoLogin::Cancelar => {
                    if let Some(mut c) = self.login_filho.take() {
                        let _ = c.kill();
                        std::thread::spawn(move || {
                            let _ = c.wait();
                        });
                    }
                    self.login = None;
                }
                PedidoLogin::Biblioteca => {
                    // o rhos-steam sai sozinho depois do OK: espera numa thread (sem travar a tela)
                    if let Some(mut c) = self.login_filho.take() {
                        std::thread::spawn(move || {
                            let _ = c.wait();
                        });
                    }
                    self.biblioteca_rede = None; // traz a biblioteca agora
                    self.jogos_lidos = None;
                }
                PedidoLogin::Concluir => {
                    if let Some(mut c) = self.login_filho.take() {
                        std::thread::spawn(move || {
                            let _ = c.wait();
                        });
                    }
                    self.login = None;
                }
            }
        }
        self.sujo = true;
    }

    fn resposta_login(&mut self, r: crate::login_steam::RespostaLogin) {
        if let Some(l) = self.login.as_mut() {
            let pedidos = l.resposta(r);
            self.executar_login(pedidos);
        }
    }

    fn resposta_loja(&mut self, r: crate::loja::RespostaLoja) {
        if let Some(l) = self.loja.as_mut() {
            let pedidos = l.resposta(r);
            self.executar_loja(pedidos);
        }
    }

    fn resposta_bt(&mut self, r: crate::bt::RespostaBt) {
        if let Some(b) = self.bt.as_mut() {
            let pedidos = b.resposta(r);
            self.executar_bt(pedidos);
        }
    }

    /// Executa os pedidos da primeira inicialização; o que demora (nmcli) vai para uma thread e a
    /// resposta volta pelo canal `respostas`.
    fn executar(&mut self, pedidos: Vec<Pedido>) {
        for p in pedidos {
            eprintln!("rhos-ui: wi-fi/1º boot: {p:?}");
            match p {
                Pedido::Procurar => {
                    let tx = self.respostas.clone();
                    std::thread::spawn(move || {
                        let _ = tx.send(Resposta::Redes(sistema::procurar_redes()));
                    });
                }
                Pedido::Conectar { ssid, senha } => {
                    let tx = self.respostas.clone();
                    std::thread::spawn(move || {
                        let _ = tx.send(Resposta::Conexao(sistema::conectar(
                            &ssid,
                            senha.as_deref(),
                        )));
                    });
                }
                Pedido::IniciarPreparo => sistema::iniciar_preparo(),
                Pedido::Concluir => {
                    sistema::marcar_primeiro_feito();
                    self.primeiro = None;
                }
                Pedido::Fechar => self.wifi_cfg = None,
            }
        }
        self.sujo = true;
    }

    fn resposta(&mut self, r: Resposta) {
        if let Some(p) = self.primeiro.as_mut() {
            let pedidos = p.resposta(r);
            self.executar(pedidos);
        } else if let Some(w) = self.wifi_cfg.as_mut() {
            let pedidos = w.resposta(r);
            self.executar(pedidos);
        }
    }

    /// A cada segundo, fora do 1º boot: telas de Wi-Fi/Bluetooth animando, cache dos apps Android
    /// recarregado quando muda, e os APKs do cartão instalados sozinhos uma vez por boot.
    fn tique_config(&mut self) {
        let animando = self
            .wifi_cfg
            .as_ref()
            .is_some_and(|w| w.procurando || matches!(w.wifi, FaseWifi::Conectando { .. }))
            || self
                .bt
                .as_ref()
                .is_some_and(|b| b.procurando || b.ocupado.is_some())
            || self.loja.as_ref().is_some_and(|l| l.ocupado.is_some())
            || self.login.is_some();
        // biblioteca da conta (rhos-steam): ao ligar, depois do login e a cada 6 h, se houver sessão
        let vencida = self
            .biblioteca_rede
            .is_none_or(|t| t.elapsed() > Duration::from_secs(6 * 3600));
        if vencida
            && self.primeiro.is_none()
            && crate::steam::arquivo_sessao().is_file()
            && !self
                .biblioteca_rede_rodando
                .load(std::sync::atomic::Ordering::Relaxed)
        {
            self.biblioteca_rede = Some(std::time::Instant::now());
            let rodando = self.biblioteca_rede_rodando.clone();
            rodando.store(true, std::sync::atomic::Ordering::Relaxed);
            std::thread::spawn(move || {
                match sistema::steam_atualizar_biblioteca() {
                    Ok(n) => eprintln!("rhos-ui: biblioteca da Steam: {n} jogos"),
                    Err(e) => eprintln!("rhos-ui: biblioteca da Steam: {e}"),
                }
                rodando.store(false, std::sync::atomic::Ordering::Relaxed);
            });
        }
        if animando {
            self.sujo = true;
        }
        let f = std::env::var_os("HOME")
            .map(std::path::PathBuf::from)
            .unwrap_or_else(|| "/var/home/rhos".into())
            .join(".cache/rhos/android-apps.tsv");
        let m = std::fs::metadata(&f).and_then(|m| m.modified()).ok();
        if m != self.apps_lidos {
            self.apps_lidos = m;
            self.estado.apps = sistema::ler_apps();
            self.sujo = true;
        }
        // jogos Steam: só relê os manifestos quando a data das pastas muda (um stat por biblioteca)
        if let Some((nome, desde)) = &self.abrindo_jogo {
            if !self.ativa {
                eprintln!("rhos-ui: {nome} na frente");
                self.abrindo_jogo = None;
            } else if desde.elapsed() > Duration::from_secs(180) {
                sistema::avisar(format!(
                    "{nome} não abriu em 3 minutos: veja em Abrir a Steam"
                ));
                self.abrindo_jogo = None;
            } else {
                sistema::avisar(format!(
                    "Abrindo {nome}... a Steam sobe escondida ({} s)",
                    desde.elapsed().as_secs()
                ));
                self.sujo = true;
            }
        }
        // (numa thread: o appinfo.vdf da Steam pode ter mais de 100 MB)
        if let Some(rx) = &self.biblioteca_chegando {
            if let Ok(b) = rx.try_recv() {
                self.estado.jogos = b.jogos;
                self.estado.conta_steam = b.conta;
                self.biblioteca_chegando = None;
                self.sujo = true;
            }
        }
        let raiz = crate::steam::raiz();
        let a = Some(crate::steam::assinatura(&raiz));
        if a != self.jogos_lidos && self.biblioteca_chegando.is_none() {
            self.jogos_lidos = a;
            let (tx, rx) = std::sync::mpsc::channel();
            std::thread::spawn(move || {
                let _ = tx.send(crate::steam::biblioteca(&raiz));
            });
            self.biblioteca_chegando = Some(rx);
        }
        if !self.apks_conferidos && self.primeiro.is_none() {
            self.apks_conferidos = true;
            if sistema::apks_pendentes() > 0 {
                sistema::executar(&crate::estado::Acao::InstalarApks);
            }
        }
    }

    /// A cada segundo: andamento do preparo e animação das telas que esperam algo.
    fn tique_primeiro(&mut self) {
        let Some(p) = self.primeiro.as_mut() else {
            return;
        };
        let animando = p.fase == Fase::Atualizando
            || p.procurando
            || matches!(p.wifi, FaseWifi::Conectando { .. });
        let pedidos = if p.fase == Fase::Atualizando {
            p.atualizar_preparo(sistema::ler_preparo())
        } else {
            vec![]
        };
        if animando {
            self.sujo = true;
        }
        self.executar(pedidos);
    }

    /// No teclado da senha, as letras de um teclado de verdade viram texto (e não L/R/Y).
    fn digitando(&self) -> bool {
        self.primeiro
            .as_ref()
            .or(self.wifi_cfg.as_ref())
            .is_some_and(|p| p.fase == Fase::Wifi && matches!(p.wifi, FaseWifi::Senha { .. }))
            || self
                .loja
                .as_ref()
                .is_some_and(|l| l.fase == crate::loja::FaseLoja::Teclado)
    }

    fn desenhar(&mut self, qh: &QueueHandle<Self>) {
        if !self.configurada {
            return;
        }
        let st = sistema::status();
        self.ultima_hora = st.hora.clone();
        if !self.em_frente() {
            // atrás de um app: tela preta e nada mais (nada vaza pelas partes transparentes da Steam)
            self.tela.limpar_preto();
        } else if let Some(p) = &self.primeiro {
            self.tela.desenhar_primeiro(p, &st);
        } else if let Some(w) = &self.wifi_cfg {
            self.tela.desenhar_primeiro(w, &st);
        } else if let Some(b) = &self.bt {
            self.tela.desenhar_bt(b, &st);
        } else if let Some(l) = &self.loja {
            self.tela.desenhar_loja(l, &st);
        } else if let Some(l) = &self.login {
            self.tela.desenhar_login_steam(l, &st);
        } else {
            self.tela.desenhar(&mut self.estado, &st);
        }
        match self.volume {
            Some((ate, v)) if std::time::Instant::now() < ate && self.em_frente() => {
                self.tela.indicador_volume(v)
            }
            Some(_) => self.volume = None,
            None => {}
        }
        let (w, h) = (self.largura as i32, self.altura as i32);
        let (buffer, canvas) = match self
            .pool
            .create_buffer(w, h, w * 4, wl_shm::Format::Xrgb8888)
        {
            Ok(b) => b,
            Err(e) => {
                eprintln!("rhos-ui: buffer: {e}");
                return;
            }
        };
        if (w, h) == (LARGURA, ALTURA) {
            self.tela.copiar_xrgb(canvas);
        } else if let Some(mut alvo) = Pixmap::new(w as u32, h as u32) {
            // dock ou outra resolução: escala a tela lógica (bilinear)
            let t = Transform::from_scale(w as f32 / LARGURA as f32, h as f32 / ALTURA as f32);
            let paint = PixmapPaint {
                quality: FilterQuality::Bilinear,
                ..Default::default()
            };
            alvo.draw_pixmap(0, 0, self.tela.pix.as_ref(), &paint, t, None);
            for (o, i) in canvas.chunks_exact_mut(4).zip(alvo.data().chunks_exact(4)) {
                o.copy_from_slice(&[i[2], i[1], i[0], 255]);
            }
        }
        let s = self.janela.wl_surface();
        s.damage_buffer(0, 0, w, h);
        if buffer.attach_to(s).is_ok() {
            self.janela.commit();
        }
        let _ = qh;
        self.sujo = false;
    }
}

/// Teclado (para testar no PC): setas, Enter = A, Esc/Backspace = B, Y, Q/E = L/R, Home.
fn tecla(k: Keysym) -> Option<Entrada> {
    Some(match k {
        Keysym::Left => Entrada::Esquerda,
        Keysym::Right => Entrada::Direita,
        Keysym::Up => Entrada::Cima,
        Keysym::Down => Entrada::Baixo,
        Keysym::Return | Keysym::KP_Enter | Keysym::space => Entrada::A,
        Keysym::Escape | Keysym::BackSpace => Entrada::B,
        Keysym::y | Keysym::Y => Entrada::Y,
        Keysym::q | Keysym::Q => Entrada::L,
        Keysym::e | Keysym::E => Entrada::R,
        Keysym::Home => Entrada::Home,
        Keysym::x | Keysym::X => Entrada::X,
        Keysym::plus | Keysym::KP_Add => Entrada::Mais,
        _ => return None,
    })
}

pub fn rodar() -> Result<(), String> {
    let conn = Connection::connect_to_env().map_err(|e| format!("sem Wayland: {e}"))?;
    let (globais, fila) = registry_queue_init(&conn).map_err(|e| e.to_string())?;
    let qh = fila.handle();
    let mut laco: EventLoop<App> = EventLoop::try_new().map_err(|e| e.to_string())?;
    WaylandSource::new(conn.clone(), fila)
        .insert(laco.handle())
        .map_err(|e| e.to_string())?;

    let compositor =
        CompositorState::bind(&globais, &qh).map_err(|e| format!("wl_compositor: {e}"))?;
    let xdg = XdgShell::bind(&globais, &qh).map_err(|e| format!("xdg_shell: {e}"))?;
    let shm = Shm::bind(&globais, &qh).map_err(|e| format!("wl_shm: {e}"))?;
    let janela = xdg.create_window(compositor.create_surface(&qh), WindowDecorations::None, &qh);
    janela.set_title("RhOS");
    janela.set_app_id("rhos.ui");
    janela.set_fullscreen(None);
    janela.commit();
    let pool = SlotPool::new((LARGURA * ALTURA * 4) as usize, &shm).map_err(|e| e.to_string())?;

    // controle (evdev) -> laço principal
    let (envio, recebe) = channel::channel::<Entrada>();
    crate::pad::iniciar(move |e| envio.send(e).is_ok());
    laco.handle()
        .insert_source(recebe, |ev, _, app: &mut App| {
            if let channel::Event::Msg(e) = ev {
                app.entrada(e);
            }
        })
        .map_err(|e| e.to_string())?;
    // respostas do sistema (nmcli) para a primeira inicialização
    let (respostas, recebe_resp) = channel::channel::<Resposta>();
    let (respostas_bt, recebe_bt) = channel::channel::<crate::bt::RespostaBt>();
    let (respostas_loja, recebe_loja) = channel::channel::<crate::loja::RespostaLoja>();
    let (respostas_login, recebe_login) = channel::channel::<crate::login_steam::RespostaLogin>();
    laco.handle()
        .insert_source(recebe_login, |ev, _, app: &mut App| {
            if let channel::Event::Msg(r) = ev {
                app.resposta_login(r);
            }
        })
        .map_err(|e| e.to_string())?;
    laco.handle()
        .insert_source(recebe_loja, |ev, _, app: &mut App| {
            if let channel::Event::Msg(r) = ev {
                app.resposta_loja(r);
            }
        })
        .map_err(|e| e.to_string())?;
    laco.handle()
        .insert_source(recebe_bt, |ev, _, app: &mut App| {
            if let channel::Event::Msg(r) = ev {
                app.resposta_bt(r);
            }
        })
        .map_err(|e| e.to_string())?;
    laco.handle()
        .insert_source(recebe_resp, |ev, _, app: &mut App| {
            if let channel::Event::Msg(r) = ev {
                app.resposta(r);
            }
        })
        .map_err(|e| e.to_string())?;
    // relógio: redesenha quando o minuto muda (confere a cada 1 s)
    laco.handle()
        .insert_source(
            Timer::from_duration(Duration::from_secs(1)),
            |_, _, app: &mut App| {
                app.tique_primeiro();
                app.tique_config();
                app.conferir_app_na_frente();
                if app.volume.is_some() && app.em_frente() {
                    app.sujo = true; // apaga o indicador de volume quando passar o tempo
                }
                let aviso = sistema::status().aviso;
                if app.em_frente()
                    && (sistema::hora() != app.ultima_hora || aviso != app.ultimo_aviso)
                {
                    app.ultimo_aviso = aviso;
                    app.sujo = true;
                }
                smithay_client_toolkit::reexports::calloop::timer::TimeoutAction::ToDuration(
                    Duration::from_secs(1),
                )
            },
        )
        .map_err(|e| e.to_string())?;

    let mut app = App {
        registro: RegistryState::new(&globais),
        assentos: SeatState::new(&globais, &qh),
        saidas: OutputState::new(&globais, &qh),
        shm,
        pool,
        janela,
        largura: LARGURA as u32,
        altura: ALTURA as u32,
        configurada: false,
        sujo: true,
        sair: false,
        teclado: None,
        ponteiro: None,
        toque: None,
        estado: Estado::default(),
        primeiro: sistema::primeiro_pendente().then(|| Primeiro {
            preparo: sistema::ler_preparo(),
            ..Default::default()
        }),
        wifi_cfg: None,
        bt: None,
        loja: None,
        respostas_loja,
        login: None,
        login_filho: None,
        respostas_login,
        biblioteca_rede: None,
        biblioteca_rede_rodando: Default::default(),
        respostas,
        respostas_bt,
        apps_lidos: None,
        jogos_lidos: None,
        biblioteca_chegando: None,
        abrindo_jogo: None,
        apks_conferidos: false,
        tela: Tela::nova()?,
        ultima_hora: String::new(),
        ultimo_aviso: None,
        sons: crate::som::Sons::iniciar(),
        ativa: true,
        atras_desde: None,
        atras_de: None,
        volume: None,
        _laco: laco.handle(),
    };
    while !app.sair {
        laco.dispatch(Duration::from_millis(500), &mut app)
            .map_err(|e| e.to_string())?;
        if app.sujo {
            app.desenhar(&qh);
        }
    }
    Ok(())
}

impl CompositorHandler for App {
    fn scale_factor_changed(
        &mut self,
        _: &Connection,
        _: &QueueHandle<Self>,
        _: &wl_surface::WlSurface,
        _: i32,
    ) {
    }
    fn transform_changed(
        &mut self,
        _: &Connection,
        _: &QueueHandle<Self>,
        _: &wl_surface::WlSurface,
        _: wl_output::Transform,
    ) {
    }
    fn frame(&mut self, _: &Connection, _: &QueueHandle<Self>, _: &wl_surface::WlSurface, _: u32) {}
    fn surface_enter(
        &mut self,
        _: &Connection,
        _: &QueueHandle<Self>,
        _: &wl_surface::WlSurface,
        _: &wl_output::WlOutput,
    ) {
    }
    fn surface_leave(
        &mut self,
        _: &Connection,
        _: &QueueHandle<Self>,
        _: &wl_surface::WlSurface,
        _: &wl_output::WlOutput,
    ) {
    }
}

impl OutputHandler for App {
    fn output_state(&mut self) -> &mut OutputState {
        &mut self.saidas
    }
    fn new_output(&mut self, _: &Connection, _: &QueueHandle<Self>, _: wl_output::WlOutput) {}
    fn update_output(&mut self, _: &Connection, _: &QueueHandle<Self>, _: wl_output::WlOutput) {}
    fn output_destroyed(&mut self, _: &Connection, _: &QueueHandle<Self>, _: wl_output::WlOutput) {}
}

impl WindowHandler for App {
    fn request_close(&mut self, _: &Connection, _: &QueueHandle<Self>, _: &Window) {
        self.sair = true;
    }
    fn configure(
        &mut self,
        _: &Connection,
        _: &QueueHandle<Self>,
        _: &Window,
        c: WindowConfigure,
        _: u32,
    ) {
        self.largura = c.new_size.0.map(|v| v.get()).unwrap_or(LARGURA as u32);
        self.altura = c.new_size.1.map(|v| v.get()).unwrap_or(ALTURA as u32);
        let ativa = c.is_activated();
        if ativa != self.ativa {
            eprintln!(
                "rhos-ui: janela {}",
                if ativa {
                    "na frente"
                } else {
                    "atrás de outro app"
                }
            );
            if ativa {
                self.voltar_a_frente("o compositor reativou a janela");
            }
        }
        self.ativa = ativa;
        self.configurada = true;
        self.sujo = true;
    }
}

impl SeatHandler for App {
    fn seat_state(&mut self) -> &mut SeatState {
        &mut self.assentos
    }
    fn new_seat(&mut self, _: &Connection, _: &QueueHandle<Self>, _: wl_seat::WlSeat) {}
    fn new_capability(
        &mut self,
        _: &Connection,
        qh: &QueueHandle<Self>,
        seat: wl_seat::WlSeat,
        cap: Capability,
    ) {
        match cap {
            Capability::Keyboard if self.teclado.is_none() => {
                self.teclado = self.assentos.get_keyboard(qh, &seat, None).ok()
            }
            Capability::Pointer if self.ponteiro.is_none() => {
                self.ponteiro = self.assentos.get_pointer(qh, &seat).ok()
            }
            Capability::Touch if self.toque.is_none() => {
                self.toque = self.assentos.get_touch(qh, &seat).ok()
            }
            _ => {}
        }
    }
    fn remove_capability(
        &mut self,
        _: &Connection,
        _: &QueueHandle<Self>,
        _: wl_seat::WlSeat,
        cap: Capability,
    ) {
        match cap {
            Capability::Keyboard => {
                if let Some(t) = self.teclado.take() {
                    t.release()
                }
            }
            Capability::Pointer => {
                if let Some(p) = self.ponteiro.take() {
                    p.release()
                }
            }
            Capability::Touch => {
                if let Some(t) = self.toque.take() {
                    t.release()
                }
            }
            _ => {}
        }
    }
    fn remove_seat(&mut self, _: &Connection, _: &QueueHandle<Self>, _: wl_seat::WlSeat) {}
}

impl KeyboardHandler for App {
    fn enter(
        &mut self,
        _: &Connection,
        _: &QueueHandle<Self>,
        _: &wl_keyboard::WlKeyboard,
        _: &wl_surface::WlSurface,
        _: u32,
        _: &[u32],
        _: &[Keysym],
    ) {
    }
    fn leave(
        &mut self,
        _: &Connection,
        _: &QueueHandle<Self>,
        _: &wl_keyboard::WlKeyboard,
        _: &wl_surface::WlSurface,
        _: u32,
    ) {
    }
    fn press_key(
        &mut self,
        _: &Connection,
        _: &QueueHandle<Self>,
        _: &wl_keyboard::WlKeyboard,
        _: u32,
        ev: KeyEvent,
    ) {
        if self.digitando() {
            let c = ev
                .utf8
                .as_deref()
                .and_then(|t| t.chars().next())
                .filter(|c| !c.is_control());
            if let Some(c) = c {
                self.entrada(Entrada::Caractere(c));
                return;
            }
            // Enter de um teclado de verdade conecta (como o +), em vez de apertar a tecla focada
            // do teclado da tela (que juntaria um "1" à senha)
            if matches!(ev.keysym, Keysym::Return | Keysym::KP_Enter) {
                self.entrada(Entrada::Mais);
                return;
            }
        }
        if let Some(e) = tecla(ev.keysym) {
            self.entrada(e);
        }
    }
    fn release_key(
        &mut self,
        _: &Connection,
        _: &QueueHandle<Self>,
        _: &wl_keyboard::WlKeyboard,
        _: u32,
        _: KeyEvent,
    ) {
    }
    fn update_modifiers(
        &mut self,
        _: &Connection,
        _: &QueueHandle<Self>,
        _: &wl_keyboard::WlKeyboard,
        _: u32,
        _: Modifiers,
        _: u32,
    ) {
    }
}

impl PointerHandler for App {
    fn pointer_frame(
        &mut self,
        _: &Connection,
        _: &QueueHandle<Self>,
        _: &wl_pointer::WlPointer,
        eventos: &[PointerEvent],
    ) {
        for ev in eventos {
            if let PointerEventKind::Press { button: 0x110, .. } = ev.kind {
                let (x, y) = self.logico(ev.position.0, ev.position.1);
                self.voltar_a_frente("clique na interface");
                self.entrada(Entrada::Toque(x, y));
            }
        }
    }
}

impl TouchHandler for App {
    #[allow(clippy::too_many_arguments)] // assinatura do sctk
    fn down(
        &mut self,
        _: &Connection,
        _: &QueueHandle<Self>,
        _: &wl_touch::WlTouch,
        _: u32,
        _: u32,
        _: wl_surface::WlSurface,
        _: i32,
        pos: (f64, f64),
    ) {
        let (x, y) = self.logico(pos.0, pos.1);
        self.voltar_a_frente("toque na interface");
        self.entrada(Entrada::Toque(x, y));
    }
    fn up(
        &mut self,
        _: &Connection,
        _: &QueueHandle<Self>,
        _: &wl_touch::WlTouch,
        _: u32,
        _: u32,
        _: i32,
    ) {
    }
    fn motion(
        &mut self,
        _: &Connection,
        _: &QueueHandle<Self>,
        _: &wl_touch::WlTouch,
        _: u32,
        _: i32,
        _: (f64, f64),
    ) {
    }
    fn shape(
        &mut self,
        _: &Connection,
        _: &QueueHandle<Self>,
        _: &wl_touch::WlTouch,
        _: i32,
        _: f64,
        _: f64,
    ) {
    }
    fn orientation(
        &mut self,
        _: &Connection,
        _: &QueueHandle<Self>,
        _: &wl_touch::WlTouch,
        _: i32,
        _: f64,
    ) {
    }
    fn cancel(&mut self, _: &Connection, _: &QueueHandle<Self>, _: &wl_touch::WlTouch) {}
}

impl ShmHandler for App {
    fn shm_state(&mut self) -> &mut Shm {
        &mut self.shm
    }
}

impl ProvidesRegistryState for App {
    fn registry(&mut self) -> &mut RegistryState {
        &mut self.registro
    }
    registry_handlers![OutputState, SeatState];
}

delegate_compositor!(App);
delegate_output!(App);
delegate_shm!(App);
delegate_seat!(App);
delegate_keyboard!(App);
delegate_pointer!(App);
delegate_touch!(App);
delegate_xdg_shell!(App);
delegate_xdg_window!(App);
delegate_registry!(App);
