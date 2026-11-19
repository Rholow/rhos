# RhOS Steam Services (`rhos-steam`)

Serviço .NET 8 com **SteamKit2 3.5.0** (LGPL-2.1), sem o cliente Steam da Valve:

- **Login por QR code:** `rhos-steam login-qr` imprime `QR <url>`; a interface desenha o QR e o usuário escaneia com o app Steam do celular. Nada de senha no console.
- **Sessão só no aparelho (regra nº 3):** salva apenas o *refresh token* em `~/.local/share/rhos/steam/sessao.json`, criado já com permissão 0600. Se alguém afrouxar a permissão, o arquivo é descartado.
- **Biblioteca:** licenças → pacotes → apps (PICS), com as **plataformas** de cada jogo (`linux-arm64`, `linux-x86`, `windows`). É isso que o `rhos-runtime` usa para escolher a rota (nativo → Box64 → Proton). 🟡 A marcação de depots ARM64 por `osarch = arm64` é hipótese, a confirmar com uma conta real.
- **Steam Cloud** (`rhos-steam cloud sincronizar <appid> <pasta> [--permitir-envio]`), pelo serviço unificado `Cloud` do SteamKit2 3.5.0 (`GetAppFileChangelist`, `ClientFileDownload`, `BeginAppUploadBatch`, `ClientBeginFileUpload`, `ClientCommitFileUpload`, `CompleteAppUploadBatchBlocking`; nomes conferidos por reflexão no pacote):
  - `CloudSync.Decidir` compara local × nuvem × última sincronização;
  - **download**: confere o SHA-1 da Steam, abre ZIP quando o arquivo vem compactado, grava em arquivo temporário e troca, e faz **backup antes** de sobrescrever;
  - **envio**: só com `--permitir-envio`; sem ele, fica como pendente;
  - **conflitos e exclusões**: nunca automáticos; só reportados (código de saída 4 se houver conflito);
  - nomes vindos da nuvem com `..` ou caminho absoluto são **recusados antes de qualquer escrita**;
  - arquivos criptografados no Cloud: não suportados (erro claro);
  - **raízes do Cloud nas pastas reais do jogo** (`--proton <compatdata/appid>`, `RaizesCloud`):
    - `%WinAppDataLocal%`, `%WinAppDataLocalLow%`, `%WinAppDataRoaming%`, `%WinMyDocuments%` e `%WinSavedGames%` vão para `pfx/drive_c/users/steamuser/...`;
    - `%GameInstall%` vai para `--instalacao`; as raízes `Linux*` vão para a home;
    - sem raiz, o arquivo fica na pasta `remote`;
    - **raiz desconhecida é recusada** antes de qualquer escrita;
    - o backup é feito por arquivo, mantendo a raiz no caminho;
    - 🟡 nomes das raízes conforme o Steam Auto-Cloud; conferir com um jogo real (pendência 3.8).
  - 🟡 Com o **cliente Steam oficial** aberto, ele mesmo sincroniza o Cloud. O `rhos-steam cloud` é para backup e conferência antes de abrir o jogo; não rodar os dois ao mesmo tempo no mesmo jogo.

```bash
dotnet test -c Release                                               # 31 testes (token, Cloud com nuvem simulada, raízes do Cloud, plataformas)
dotnet publish src/RhOS.SteamServices.Cli -c Release -r linux-arm64  # ReadyToRun, usa dotnet-runtime-8.0 do Fedora
```

**Por que não NativeAOT:** foi testado. O compilador AOT avisa (IL2104/IL3053) que o SteamKit2 e o protobuf-net usam reflexão que pode quebrar em tempo de execução. O ReadyToRun pré-compila para ARM64 sem esse risco.

Testado aqui: 18 testes unitários; o binário arm64 *self-contained* roda no qemu `-cpu cortex-a57` (`uso`, `sair` e `biblioteca` sem sessão). **Login e biblioteca reais não foram testados**: exigem conta Steam e acesso aos servidores da Steam, o que não existe nesta sessão.
