//! rhos: ferramentas do sistema RhOS num binário só (docs/rust/plano.md).
//!
//!   rhos plataforma [--stdout]    (= rhos-plataforma)       detecta trilha, Vulkan e ntsync no boot
//!   rhos io <disco>               (= rhos-io-escalonador)   escalonador de E/S do microSD
//!   rhos memoria apply|status     (= rhos-memory)           zram/zswap, swapfile, THP, MGLRU, OOM
//!   rhos android-gpu [...]        (= rhos-waydroid-gpu)     GPU do Android (Waydroid) e modo console
//!   rhos steam-cliente ...        (= rhos-steam-cliente)    cliente Steam ARM64 fixado (1776387948)
//!   rhos waydroid-imagem ...      (= rhos-waydroid-imagem)  imagem Android LineageOS 20 (ADR 0005)
//!   rhos proton ...               (= rhos-proton-camadas)   camadas DXVK/VKD3D e correção de vértices
//!   rhos power ...                (= rhos-power)            perfis de energia e OC seguro (ADR 0003)
//!   rhos preparar                                           baixa Steam, Proton e Android na 1ª vez com rede
//!   rhos wifi-cartao                                        importa rhos/wifi.conf da FAT para o NetworkManager
//!   rhos cage                     (= rhos-cage)             abre o cage com a sessão (2 quedas → software)
//!   rhos sessao                   (= rhos-sessao)           dentro do cage: gira o painel e abre a rhos-ui
//!   rhos crescer                  (= rhos-crescer)          1º boot: a raiz ocupa o cartão inteiro
//!   rhos steam-abrir [opções]     (= rhos-steam-abrir)      abre o cliente Steam ARM64 (reabre no código 42)
//!   rhos coleta [áreas]           (= rhos-collect-logs)     coleta de diagnóstico, só leitura
//!   rhos coleta-cartao            (= rhos-coleta-cartao)    coleta direto em rhos/logs na FAT do cartão
//!   rhos oc-validar cpu|gpu|emc   (= rhos-oc-validar)       validação de OC seguro degrau por degrau (ADR 0003)
//!   rhos apk instalar|instalar-novos|listar|abrir|remover   apps Android nativos (ATL, sem Android por baixo)
//!   rhos apks-cartao                                        traz os .apk de rhos/apks no cartão para instalar
//!   rhos relogio boot|salvar|status                         hora pelo RTC + diferença salva (sem gravar no RTC)
//!
//! Também responde pelo nome com que é chamado (links rhos-plataforma, rhos-io-escalonador), para
//! substituir os scripts sem mudar units, regras udev nem os testes de tools/tests.

mod android;
mod apk;
mod apks;
mod coleta;
mod io;
mod memoria;
mod oc;
mod plataforma;
mod power;
mod pre;
mod preparar;
mod progresso;
mod proton;
mod relogio;
mod sessao;
mod steam_abrir;
mod steam_cliente;
mod waydroid_imagem;
mod wifi;

use std::process::ExitCode;

/// Testes que criam programas falsos e os executam não podem correr juntos: outra thread que faz fork
/// herda o arquivo ainda aberto para escrita e o exec falha ("text file busy"), o que deixava o teste do
/// Wi-Fi intermitente.
#[cfg(test)]
pub static TRAVA_PROGRAMAS_FALSOS: std::sync::Mutex<()> = std::sync::Mutex::new(());

fn main() -> ExitCode {
    let mut args: Vec<String> = std::env::args().collect();
    let nome = std::path::Path::new(&args[0])
        .file_name()
        .and_then(|n| n.to_str())
        .unwrap_or("rhos")
        .to_string();
    // chamado por link: o nome é o subcomando
    let sub = match nome.as_str() {
        "rhos-plataforma" => "plataforma".to_string(),
        "rhos-io-escalonador" => "io".to_string(),
        "rhos-memory" => "memoria".to_string(),
        "rhos-power" => "power".to_string(),
        "rhos-waydroid-gpu" => "android-gpu".to_string(),
        "rhos-steam-cliente" => "steam-cliente".to_string(),
        "rhos-waydroid-imagem" => "waydroid-imagem".to_string(),
        "rhos-proton-camadas" => "proton".to_string(),
        "rhos-cage" => "cage".to_string(),
        "rhos-sessao" => "sessao".to_string(),
        "rhos-crescer" => "crescer".to_string(),
        "rhos-steam-abrir" => "steam-abrir".to_string(),
        "rhos-collect-logs" => "coleta".to_string(),
        "rhos-coleta-cartao" => "coleta-cartao".to_string(),
        "rhos-oc-validar" => "oc-validar".to_string(),
        _ if args.len() > 1 => args.remove(1),
        _ => String::new(),
    };
    let resto: Vec<String> = args.into_iter().skip(1).collect();
    let r = match sub.as_str() {
        "plataforma" => plataforma::rodar(&resto),
        "io" => io::rodar(&resto),
        "memoria" => memoria::rodar(&resto),
        "wifi-cartao" => wifi::rodar(&resto),
        "preparar" => preparar::rodar(&resto),
        "power" => power::rodar(&resto),
        "android-gpu" => android::rodar(&resto),
        "steam-cliente" => steam_cliente::rodar(&resto),
        "waydroid-imagem" => waydroid_imagem::rodar(&resto),
        "proton" => proton::rodar(&resto),
        "cage" => sessao::cage(&resto),
        "sessao" => sessao::sessao(&resto),
        "crescer" => sessao::crescer(&resto),
        "relogio" => relogio::rodar(&resto),
        "steam-abrir" => steam_abrir::rodar(&resto),
        "coleta" => coleta::rodar(&resto),
        "coleta-cartao" => coleta::cartao(&resto),
        "oc-validar" => oc::rodar(&resto),
        "apks-cartao" => apks::rodar(&resto),
        "apk" => apk::rodar(&resto),
        _ => {
            eprintln!("uso: rhos plataforma [--stdout] | rhos io <disco> | rhos memoria [--dry-run] apply|status | rhos power ... | rhos android-gpu | rhos steam-cliente ... | rhos waydroid-imagem ... | rhos proton ... | rhos wifi-cartao | rhos preparar | rhos cage | rhos sessao | rhos crescer | rhos relogio boot|salvar|status | rhos steam-abrir | rhos coleta [áreas] | rhos coleta-cartao | rhos oc-validar cpu|gpu|emc");
            return ExitCode::from(2);
        }
    };
    match r {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("rhos: {e}");
            ExitCode::FAILURE
        }
    }
}
