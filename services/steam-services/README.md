# RhOS Steam Services (`rhos-steam`)

Serviço .NET 8 com **SteamKit2 3.5.0** (LGPL-2.1), sem o cliente Steam da Valve:

- **Login por QR code:** `rhos-steam login-qr` imprime `QR <url>`; a interface desenha o QR e o usuário escaneia com o app Steam do celular. Nada de senha no console.
- **Sessão só no aparelho (regra nº 3):** salva apenas o *refresh token* em `~/.local/share/rhos/steam/sessao.json`, criado já com permissão 0600. Se alguém afrouxar a permissão, o arquivo é descartado.
- **Biblioteca:** licenças → pacotes → apps (PICS), com as **plataformas** de cada jogo (`linux-arm64`, `linux-x86`, `windows`). É isso que o `rhos-runtime` usa para escolher a rota (nativo → Box64 → Proton). 🟡 A marcação de depots ARM64 por `osarch = arm64` é hipótese, a confirmar com uma conta real.
- **Steam Cloud:** `CloudSync.Decidir` compara local × nuvem × última sincronização e só devolve `Enviar`/`Baixar` quando um lado mudou. **Os dois mudaram → `Conflito`**, que o usuário resolve na interface. Qualquer ação que mexa no save local pede **backup antes** (`CloudSync.Backup`). O envio e o download pela rede ainda são pendentes.

```bash
dotnet test -c Release                                               # 10 testes
dotnet publish src/RhOS.SteamServices.Cli -c Release -r linux-arm64  # ReadyToRun, usa dotnet-runtime-8.0 do Fedora
```

**Por que não NativeAOT:** foi testado. O compilador AOT avisa (IL2104/IL3053) que o SteamKit2 e o protobuf-net usam reflexão que pode quebrar em tempo de execução. O ReadyToRun pré-compila para ARM64 sem esse risco.

Testado aqui: 10 testes unitários; o binário arm64 *self-contained* roda no qemu `-cpu cortex-a57` (`uso`, `sair` e `biblioteca` sem sessão). **Login e biblioteca reais não foram testados**: exigem conta Steam e acesso aos servidores da Steam, o que não existe nesta sessão.
