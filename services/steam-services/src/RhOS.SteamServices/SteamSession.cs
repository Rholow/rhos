// RhOS Steam Services: sessão Steam com SteamKit2 (LGPL-2.1), sem o cliente da Valve.
// - login por QR code (escaneado no app Steam do celular: nada de senha no console)
// - logon seguinte com o refresh token salvo no aparelho (TokenStore)
// - biblioteca: licenças -> pacotes (PICS) -> apps (PICS) com nome e plataformas
using SteamKit2;
using SteamKit2.Authentication;

namespace RhOS.SteamServices;

public sealed record JogoDaBiblioteca(uint AppId, string Nome, IReadOnlyList<string> Plataformas, string Tipo);

public sealed class SteamSession : IDisposable
{
    private readonly SteamClient _client = new();
    private readonly CallbackManager _cb;
    private readonly SteamUser _user;
    private readonly SteamApps _apps;
    private readonly TokenStore _tokens;
    private readonly CancellationTokenSource _pump = new();
    private TaskCompletionSource<bool> _conectado = new(TaskCreationOptions.RunContinuationsAsynchronously);
    private TaskCompletionSource<EResult> _logon = new(TaskCreationOptions.RunContinuationsAsynchronously);
    /// Pacote -> token de acesso da licença (sem o token, o PICS não devolve a maioria dos pacotes).
    private TaskCompletionSource<IReadOnlyDictionary<uint, ulong>> _licencas = new(TaskCreationOptions.RunContinuationsAsynchronously);

    /// Itens por pedido PICS. Um pedido único com ~2000 licenças estoura o tempo (visto na 2.0.3:
    /// em lotes, 1069 jogos em 38 s).
    public const int LotePics = 200;

    /// Serviços unificados (ex.: Cloud) da sessão logada.
    public SteamUnifiedMessages Mensagens => _client.GetHandler<SteamUnifiedMessages>()!;

    public SteamSession(TokenStore tokens)
    {
        _tokens = tokens;
        _cb = new CallbackManager(_client);
        _user = _client.GetHandler<SteamUser>()!;
        _apps = _client.GetHandler<SteamApps>()!;
        _cb.Subscribe<SteamClient.ConnectedCallback>(_ => _conectado.TrySetResult(true));
        _cb.Subscribe<SteamClient.DisconnectedCallback>(_ => _conectado.TrySetResult(false));
        _cb.Subscribe<SteamUser.LoggedOnCallback>(c => _logon.TrySetResult(c.Result));
        _cb.Subscribe<SteamApps.LicenseListCallback>(c =>
            _licencas.TrySetResult(Licencas.Tokens(c.LicenseList.Select(l => (l.PackageID, l.AccessToken)))));
        Task.Run(() =>
        {
            while (!_pump.IsCancellationRequested) _cb.RunWaitCallbacks(TimeSpan.FromMilliseconds(250));
        });
    }

    private async Task Conectar(TimeSpan timeout)
    {
        _conectado = new(TaskCreationOptions.RunContinuationsAsynchronously);
        _client.Connect();
        var t = await Task.WhenAny(_conectado.Task, Task.Delay(timeout));
        if (t != _conectado.Task || !_conectado.Task.Result) throw new InvalidOperationException("não conectou aos servidores da Steam");
    }

    /// Login por QR code. `mostrarQr` recebe a URL a ser desenhada como QR na interface
    /// (é chamada de novo se a URL mudar). Salva só o refresh token.
    public async Task<string> LoginQr(Action<string> mostrarQr, CancellationToken ct = default)
    {
        await Conectar(TimeSpan.FromSeconds(30));
        var sessao = await _client.Authentication.BeginAuthSessionViaQRAsync(new AuthSessionDetails
        {
            DeviceFriendlyName = "RhOS (Nintendo Switch)",
        });
        sessao.ChallengeURLChanged = () => mostrarQr(sessao.ChallengeURL);
        mostrarQr(sessao.ChallengeURL);
        var r = await sessao.PollingWaitForResultAsync(ct);
        _tokens.Salvar(new SessaoSalva(r.AccountName, r.RefreshToken, DateTimeOffset.UtcNow));
        await Logon(r.AccountName, r.RefreshToken);
        return r.AccountName;
    }

    /// Logon com a sessão salva (sem QR). Falso se não houver sessão ou se a Steam disse que ela não vale
    /// mais (só então a sessão é apagada). Falha passageira (servidor, rede) lança SteamIndisponivel e
    /// MANTÉM a sessão: apagar um token válido por um erro de servidor obrigaria a refazer o QR.
    public async Task<bool> LogonSalvo()
    {
        var s = _tokens.Carregar();
        if (s is null) return false;
        await Conectar(TimeSpan.FromSeconds(30));
        try { await Logon(s.Conta, s.RefreshToken); return true; }
        catch (LogonRecusado e) when (Sessoes.TokenInvalido(e.Resultado)) { _tokens.Apagar(); return false; }
        catch (LogonRecusado e) { throw new SteamIndisponivel($"a Steam recusou o logon agora ({e.Resultado}); tente de novo"); }
        catch (TimeoutException) { throw new SteamIndisponivel("a Steam não respondeu ao logon em 30 s; tente de novo"); }
    }

    private async Task Logon(string conta, string refreshToken)
    {
        _logon = new(TaskCreationOptions.RunContinuationsAsynchronously);
        _user.LogOn(new SteamUser.LogOnDetails { Username = conta, AccessToken = refreshToken, ShouldRememberPassword = true });
        var r = await _logon.Task.WaitAsync(TimeSpan.FromSeconds(30));
        if (r != EResult.OK) throw new LogonRecusado(r);
    }

    /// Biblioteca do usuário com as plataformas de cada jogo (para o rhos-runtime escolher a rota).
    public async Task<IReadOnlyList<JogoDaBiblioteca>> Biblioteca()
    {
        var pacotes = await _licencas.Task.WaitAsync(TimeSpan.FromSeconds(60));
        var appIds = new HashSet<uint>();
        foreach (var lote in pacotes.Chunk(LotePics))
        {
            var infoPac = await _apps.PICSGetProductInfo(Enumerable.Empty<SteamApps.PICSRequest>(),
                lote.Select(p => new SteamApps.PICSRequest(p.Key, p.Value)));
            foreach (var res in infoPac.Results ?? Enumerable.Empty<SteamApps.PICSProductInfoCallback>())
                foreach (var p in res.Packages.Values)
                    foreach (var a in p.KeyValues["appids"].Children)
                        if (uint.TryParse(a.Value, out var id)) appIds.Add(id);
        }

        var jogos = new List<JogoDaBiblioteca>();
        foreach (var lote in appIds.Chunk(LotePics))
        {
            var tokens = await _apps.PICSGetAccessTokens(lote, Enumerable.Empty<uint>());
            var pedidos = lote.Select(id => new SteamApps.PICSRequest(id, tokens.AppTokens.GetValueOrDefault(id)));
            var infoApps = await _apps.PICSGetProductInfo(pedidos, Enumerable.Empty<SteamApps.PICSRequest>());
            foreach (var res in infoApps.Results ?? Enumerable.Empty<SteamApps.PICSProductInfoCallback>())
            foreach (var app in res.Apps.Values)
            {
                var kv = app.KeyValues;
                var tipo = kv["common"]["type"].Value ?? "";
                if (!tipo.Equals("game", StringComparison.OrdinalIgnoreCase)) continue;
                var depots = kv["depots"].Children
                    .Where(d => uint.TryParse(d.Name, out _))
                    .Select(d => new Plataformas.Depot(d["config"]["oslist"].Value, d["config"]["osarch"].Value));
                jogos.Add(new JogoDaBiblioteca(app.ID, kv["common"]["name"].Value ?? app.ID.ToString(),
                    Plataformas.Disponiveis(kv["common"]["oslist"].Value, depots), tipo));
            }
        }
        return jogos.OrderBy(j => j.Nome, StringComparer.CurrentCultureIgnoreCase).ToList();
    }

    public void Dispose()
    {
        _pump.Cancel();
        try { _user.LogOff(); _client.Disconnect(); } catch { /* já desconectado */ }
        _pump.Dispose();
    }
}
