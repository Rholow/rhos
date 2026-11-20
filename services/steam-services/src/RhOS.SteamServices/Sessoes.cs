using SteamKit2;

namespace RhOS.SteamServices;

/// A Steam recusou o logon com este resultado.
public sealed class LogonRecusado(EResult resultado) : InvalidOperationException($"logon recusado: {resultado}")
{
    public EResult Resultado { get; } = resultado;
}

/// Falha passageira (servidor ou rede): a sessão salva continua valendo.
public sealed class SteamIndisponivel(string mensagem) : Exception(mensagem);

public static class Sessoes
{
    /// Resultados em que o token salvo não vale mais (expirou, foi revogado no celular ou é inválido).
    /// Qualquer outro (TryAnotherCM, ServiceUnavailable, Busy, Timeout...) é passageiro.
    public static bool TokenInvalido(EResult r) => r is EResult.InvalidPassword or EResult.AccessDenied
        or EResult.Expired or EResult.Revoked or EResult.InvalidSignature or EResult.AccountNotFound
        or EResult.AccountLogonDenied or EResult.InvalidLoginAuthCode;
}
