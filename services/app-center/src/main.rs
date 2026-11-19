//! rhos-loja buscar <termo> [--fdroid index-v2.json] [--play cache.json] [--aurora cache.json] [--sdk N]
use rhos_loja::busca::{self, Fonte, FDroidLocal, Provedor};
use rhos_loja::{fdroid, ProvedorCache};
use std::process::ExitCode;

fn main() -> ExitCode {
    let a: Vec<String> = std::env::args().skip(1).collect();
    if a.first().map(String::as_str) != Some("buscar") || a.len() < 2 {
        eprintln!("uso: rhos-loja buscar <termo> [--fdroid index-v2.json] [--play cache.json] [--aurora cache.json] [--sdk 33]");
        return ExitCode::from(2);
    }
    let termo = &a[1];
    let mut sdk = 33u32; // Waydroid atual: Android 13
    let mut provs: Vec<Box<dyn Provedor>> = Vec::new();
    let mut i = 2;
    while i + 1 < a.len() {
        let txt = |p: &str| std::fs::read_to_string(p).map_err(|e| format!("{p}: {e}"));
        let r: Result<(), String> = match a[i].as_str() {
            "--sdk" => a[i + 1].parse().map(|v| sdk = v).map_err(|_| "sdk inválido".into()),
            "--fdroid" => txt(&a[i + 1]).and_then(|j| fdroid::ler(&j, sdk)).map(|apps| provs.push(Box::new(FDroidLocal { apps }))),
            "--play" => txt(&a[i + 1]).and_then(|j| ProvedorCache::de_json(Fonte::Play, &j)).map(|p| provs.push(Box::new(p))),
            "--aurora" => txt(&a[i + 1]).and_then(|j| ProvedorCache::de_json(Fonte::Aurora, &j)).map(|p| provs.push(Box::new(p))),
            outro => Err(format!("opção desconhecida: {outro}")),
        };
        if let Err(e) = r {
            eprintln!("rhos-loja: {e}");
            return ExitCode::FAILURE;
        }
        i += 2;
    }
    let refs: Vec<&dyn Provedor> = provs.iter().map(|b| b.as_ref()).collect();
    for r in busca::buscar(&refs, termo) {
        let fontes: Vec<&str> = r.fontes.iter().map(|f| f.rotulo()).collect();
        println!("{}\t{}\t{}\t[{}]", r.app.nome, r.app.id, r.app.versao.as_deref().unwrap_or("-"), fontes.join(", "));
    }
    ExitCode::SUCCESS
}
