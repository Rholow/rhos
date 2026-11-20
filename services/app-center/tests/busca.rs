use rhos_loja::busca::{buscar, normalizar, FDroidLocal, Fonte, Provedor};
use rhos_loja::{fdroid, ProvedorCache};

fn fx(nome: &str) -> String {
    std::fs::read_to_string(format!(
        "{}/tests/fixtures/{nome}",
        env!("CARGO_MANIFEST_DIR")
    ))
    .unwrap()
}

#[test]
fn le_o_indice_oficial_do_fdroid() {
    let apps = fdroid::ler(&fx("index-mid-v2.json"), 33).unwrap();
    let f = apps
        .iter()
        .find(|a| a.id == "org.fdroid.fdroid")
        .expect("F-Droid no índice");
    assert_eq!(f.nome, "F-Droid");
    assert_eq!(
        f.versao_codigo, 1014050,
        "pega a versão mais nova compatível"
    );
    assert!(apps.iter().any(|a| a.id == "org.fdroid.min1"));
}

#[test]
fn descarta_apps_so_x86_e_abis_estranhas() {
    let apps = fdroid::ler(&fx("index-max-v2.json"), 33).unwrap();
    assert!(
        !apps.iter().any(|a| a.nome == "App3"),
        "App3 só tem x86/x86_64: não roda no Tegra X1"
    );
    let mid = fdroid::ler(&fx("index-mid-v2.json"), 33).unwrap();
    let f = mid.iter().find(|a| a.id == "org.fdroid.fdroid").unwrap();
    assert_ne!(
        f.versao_codigo, 1014005,
        "a versão com 'fakeNativeCode' nunca é escolhida"
    );
}

#[test]
fn respeita_o_sdk_do_android_do_conteiner() {
    let apps = fdroid::ler(&fx("index-mid-v2.json"), 21).unwrap();
    assert!(
        apps.iter().any(|a| a.id == "org.fdroid.min1"),
        "minSdk 21 cabe no SDK 21"
    );
    assert!(
        !apps.iter().any(|a| a.id == "org.fdroid.fdroid"),
        "minSdk 22 não cabe no SDK 21"
    );
}

#[test]
fn indice_vazio_e_invalido() {
    assert!(fdroid::ler(&fx("index-empty-v2.json"), 33)
        .unwrap()
        .is_empty());
    assert!(fdroid::ler("{ não é json", 33).is_err());
}

#[test]
fn busca_unificada_mostra_todas_as_fontes_e_prefere_a_play() {
    let fd = FDroidLocal {
        apps: fdroid::ler(&fx("index-mid-v2.json"), 33).unwrap(),
    };
    let play = ProvedorCache::de_json(Fonte::Play, r#"[{"id":"org.fdroid.fdroid","nome":"F-Droid","resumo":"loja"},{"id":"com.exemplo.jogo","nome":"Jogo Câmera"}]"#).unwrap();
    let aurora = ProvedorCache::de_json(
        Fonte::Aurora,
        r#"[{"id":"org.fdroid.fdroid","nome":"F-Droid"}]"#,
    )
    .unwrap();
    let provs: [&dyn Provedor; 3] = [&aurora, &fd, &play];
    let r = buscar(&provs, "f-droid");
    let f = r.iter().find(|x| x.app.id == "org.fdroid.fdroid").unwrap();
    assert_eq!(
        f.fontes,
        vec![Fonte::Play, Fonte::FDroid, Fonte::Aurora],
        "todas as origens, Play primeiro"
    );
    assert_eq!(
        r.iter().filter(|x| x.app.id == "org.fdroid.fdroid").count(),
        1,
        "sem duplicata"
    );
}

#[test]
fn busca_sem_acento_e_ordenada_por_relevancia() {
    assert_eq!(normalizar("Câmera Ação"), "camera acao");
    let play = ProvedorCache::de_json(
        Fonte::Play,
        r#"[{"id":"a.b","nome":"Editor de Câmera"},{"id":"c.d","nome":"Câmera"},{"id":"e.f","nome":"Outro","resumo":"usa a camera"}]"#,
    )
    .unwrap();
    let provs: [&dyn Provedor; 1] = [&play];
    let r = buscar(&provs, "camera");
    let ids: Vec<&str> = r.iter().map(|x| x.app.id.as_str()).collect();
    assert_eq!(
        ids,
        vec!["c.d", "a.b", "e.f"],
        "exato > contém no nome > resumo"
    );
}

#[test]
fn cache_com_id_malicioso_e_ignorado() {
    let p = ProvedorCache::de_json(
        Fonte::Aurora,
        r#"[{"id":"x; rm -rf /","nome":"Mau"},{"id":"ok.app","nome":"Bom"}]"#,
    )
    .unwrap();
    assert_eq!(p.apps.len(), 1);
    assert_eq!(p.buscar("bom").len(), 1);
}

#[test]
fn indice_traz_url_e_hash_do_apk() {
    let apps = fdroid::ler(&fx("index-mid-v2.json"), 33).unwrap();
    let f = apps.iter().find(|a| a.id == "org.fdroid.fdroid").unwrap();
    let apk = f.apk.as_ref().expect("APK com URL e hash");
    assert_eq!(
        apk.url,
        "https://mid-v1.org/repo/org.fdroid.fdroid_1014050.apk"
    );
    assert_eq!(
        apk.sha256,
        "8c89ce2f42f4a89af8ca6e1ea220f9dfdee220724d8a9cc067d510ac6f3e0d06"
    );
}

#[test]
fn repo_sem_https_nao_gera_apk() {
    let json =
        fx("index-mid-v2.json").replace("https://mid-v1.org/repo", "http://inseguro.org/repo");
    let apps = fdroid::ler(&json, 33).unwrap();
    assert!(
        apps.iter().all(|a| a.apk.is_none()),
        "download só por https"
    );
}
