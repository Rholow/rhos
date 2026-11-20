//! Instalar RhOS: grava o microSD do Nintendo Switch OLED no Windows, sem precisar de mais nada
//! (pedido do dono, 20/11/2026: "fazer o instalador em exe igual no modelo antigo").
//! Ao lado do .exe vem a pasta "dados" (image/pacote.sh): raiz.ext4 (+ .sha256), fat\, hekate\, VERSAO.
//! Só oferece cartões USB/SD/MMC de 8 GB a 2 TB que não sejam o disco do Windows; pede duas
//! confirmações; confere o que gravou lendo o cartão de volta (SHA-256). Nunca mexe na NAND do console.
#![cfg_attr(windows, windows_subsystem = "windows")]

mod gravar;

use eframe::egui;
use gravar::{Disco, Msg, Pacote};
use std::sync::mpsc::{channel, Receiver};

const TURQUESA: egui::Color32 = egui::Color32::from_rgb(0x19, 0xD3, 0xC5);
const RUIM: egui::Color32 = egui::Color32::from_rgb(0xFF, 0x64, 0x64);
const BOM: egui::Color32 = egui::Color32::from_rgb(0x53, 0xE3, 0x9B);

struct App {
    pacote: Result<Pacote, String>,
    discos: Result<Vec<Disco>, String>,
    escolhido: Option<usize>,
    entendi: bool,
    confirmar: bool,
    rodando: Option<Receiver<Msg>>,
    etapa: String,
    progresso: f32,
    log: Vec<String>,
    fim: Option<Result<String, String>>,
}

impl App {
    fn novo() -> Self {
        Self {
            pacote: gravar::achar_pacote(),
            discos: gravar::listar(),
            escolhido: None,
            entendi: false,
            confirmar: false,
            rodando: None,
            etapa: String::new(),
            progresso: 0.0,
            log: Vec::new(),
            fim: None,
        }
    }

    fn atualizar_discos(&mut self) {
        self.discos = gravar::listar();
        self.escolhido = None;
    }

    fn comecar(&mut self) {
        let (Ok(p), Ok(v), Some(i)) = (&self.pacote, &self.discos, self.escolhido) else { return };
        let (p, d) = (p.clone(), v[i].clone());
        let (tx, rx) = channel();
        std::thread::spawn(move || gravar::instalar(p, d, tx));
        self.rodando = Some(rx);
        self.log.clear();
        self.fim = None;
        self.progresso = 0.0;
    }
}

impl eframe::App for App {
    fn update(&mut self, ctx: &egui::Context, _: &mut eframe::Frame) {
        if let Some(rx) = &self.rodando {
            while let Ok(m) = rx.try_recv() {
                match m {
                    Msg::Etapa(s) => self.etapa = s,
                    Msg::Log(s) => self.log.push(s),
                    Msg::Progresso(f) => self.progresso = f,
                    Msg::Fim(r) => {
                        self.log.push(match &r {
                            Ok(s) => s.clone(),
                            Err(e) => format!("ERRO: {e}"),
                        });
                        self.fim = Some(r);
                    }
                }
            }
            if self.fim.is_some() {
                self.rodando = None;
            }
            ctx.request_repaint_after(std::time::Duration::from_millis(200));
        }
        let ocupado = self.rodando.is_some();

        egui::CentralPanel::default().show(ctx, |ui| {
            ui.add_space(6.0);
            let versao = self.pacote.as_ref().map(|p| p.versao.clone()).unwrap_or_default();
            ui.heading(egui::RichText::new(format!("RhOS {versao}")).color(TURQUESA).size(28.0));
            ui.label("Instala o RhOS (trilha B) no microSD do Nintendo Switch OLED.");
            ui.add_space(8.0);

            if let Err(e) = &self.pacote {
                ui.colored_label(RUIM, e);
                return;
            }

            ui.horizontal(|ui| {
                ui.strong("Escolha o microSD:");
                if ui.add_enabled(!ocupado, egui::Button::new("Procurar de novo")).clicked() {
                    self.atualizar_discos();
                }
            });
            match &self.discos {
                Err(e) => {
                    ui.colored_label(RUIM, format!("Não consegui listar os discos: {e}"));
                }
                Ok(v) if v.is_empty() => {
                    ui.colored_label(RUIM, "Nenhum cartão encontrado. Conecte o microSD (leitor USB/SD) e clique em Procurar de novo.");
                }
                Ok(v) => {
                    for (i, d) in v.iter().enumerate() {
                        let txt = format!("Disco {}  ·  {}  ·  {:.1} GB  ·  {}", d.numero, d.nome, d.gb(), d.bus);
                        ui.add_enabled_ui(!ocupado, |ui| {
                            if ui.radio(self.escolhido == Some(i), txt).clicked() {
                                self.escolhido = Some(i);
                            }
                        });
                    }
                }
            }
            ui.add_space(8.0);
            ui.colored_label(RUIM, "Atenção: TUDO no cartão escolhido será apagado (o Hekate vem junto e é instalado de novo).");
            ui.add_enabled_ui(!ocupado, |ui| {
                ui.checkbox(&mut self.entendi, "Entendi: pode apagar o cartão escolhido");
            });
            ui.add_space(6.0);
            let pode = !ocupado && self.entendi && self.escolhido.is_some();
            if ui.add_enabled(pode, egui::Button::new(egui::RichText::new("Instalar o RhOS").size(18.0))).clicked() {
                self.confirmar = true;
            }

            if ocupado || self.fim.is_some() || !self.log.is_empty() {
                ui.add_space(10.0);
                ui.label(&self.etapa);
                ui.add(egui::ProgressBar::new(self.progresso).show_percentage());
                match &self.fim {
                    Some(Ok(s)) => {
                        ui.colored_label(BOM, s);
                    }
                    Some(Err(e)) => {
                        ui.colored_label(RUIM, format!("Não terminou: {e}"));
                    }
                    None => {}
                }
                ui.add_space(6.0);
                egui::ScrollArea::vertical().max_height(150.0).stick_to_bottom(true).show(ui, |ui| {
                    for l in &self.log {
                        ui.monospace(l);
                    }
                });
            }
        });

        if self.confirmar {
            let d = match (&self.discos, self.escolhido) {
                (Ok(v), Some(i)) => v.get(i).cloned(),
                _ => None,
            };
            let mut aberto = true;
            egui::Window::new("Confirmar").collapsible(false).resizable(false).anchor(egui::Align2::CENTER_CENTER, [0.0, 0.0]).open(&mut aberto).show(ctx, |ui| {
                if let Some(d) = &d {
                    ui.label(format!("Apagar o Disco {} ({}, {:.1} GB) e instalar o RhOS?", d.numero, d.nome, d.gb()));
                    ui.label("Leva uns 20 a 40 minutos (gravação + conferência).");
                }
                ui.horizontal(|ui| {
                    if ui.button(egui::RichText::new("Sim, apagar e instalar").color(RUIM)).clicked() {
                        self.confirmar = false;
                        self.comecar();
                    }
                    if ui.button("Cancelar").clicked() {
                        self.confirmar = false;
                    }
                });
            });
            if !aberto {
                self.confirmar = false;
            }
        }
    }
}

fn main() -> eframe::Result {
    // modo de verificação (sem janela, sem gravar nada): lista o que o instalador veria num arquivo
    let args: Vec<String> = std::env::args().collect();
    if args.len() == 3 && args[1] == "--conferir" {
        let pacote = match gravar::achar_pacote() {
            Ok(p) => format!("pacote: RhOS {} (sha256 {})", p.versao, p.sha256),
            Err(e) => format!("pacote: ERRO {e}"),
        };
        let discos = match gravar::listar() {
            Ok(v) => v.iter().map(|d| format!("disco {} | {} | {:.1} GB | {}", d.numero, d.nome, d.gb(), d.bus)).collect::<Vec<_>>().join("\n"),
            Err(e) => format!("discos: ERRO {e}"),
        };
        let _ = std::fs::write(&args[2], format!("{pacote}\n{discos}\n"));
        return Ok(());
    }
    let opcoes = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default().with_inner_size([620.0, 520.0]).with_title("Instalar RhOS"),
        ..Default::default()
    };
    eframe::run_native("Instalar RhOS", opcoes, Box::new(|_| Ok(Box::new(App::novo()))))
}
