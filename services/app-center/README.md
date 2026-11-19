# rhos-loja (App Center, aba Loja)

Binário Rust pequeno para a aba Loja, no estilo console:

- **Busca unificada** (`rhos-loja buscar <termo> --fdroid index-v2.json [--play cache] [--aurora cache]`): junta as fontes, ordena por relevância e mostra **de onde vem cada app** (Play > F-Droid > Aurora). Busca sem acento.
- **Índice F-Droid v2** em cache: busca sem rede e sem abrir o Android; descarta apps só x86/x86_64 e acima do SDK do contêiner; só gera link de download por **https**.
- **Ponte com o Android (Waydroid)**, sem APK próprio:
  - `rhos-loja instalar <pacote> --fdroid index-v2.json`: baixa, **confere o SHA-256 do índice** (APK adulterado é apagado e não instala), liga o Android (`rhos-runtime android iniciar`) e instala (`waydroid app install`);
  - `rhos-loja abrir <pacote> play|aurora`: abre a página do app na loja certa (intent com `-p com.android.vending` / `com.aurora.store`);
  - `rhos-loja buscar-na-loja <termo> play|aurora`: abre a busca da própria loja, porque a Play **não tem API aberta de busca** e os resultados dela não entram na lista unificada;
  - `rhos-loja instalados`: `pm list packages -3`.

```bash
cargo test --release      # 15 testes (fixtures oficiais do cliente F-Droid em tests/fixtures)
cargo build --release --target aarch64-unknown-linux-gnu
```

Testado aqui: testes unitários e o binário aarch64 no qemu `-cpu cortex-a57`. **Não testado com o Waydroid real.**
