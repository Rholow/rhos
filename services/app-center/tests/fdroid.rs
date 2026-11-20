use rhos_loja::fdroid;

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
fn respeita_o_sdk_do_atl() {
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
