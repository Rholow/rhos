// RH-Emu — códigos de erro do sistema do PSP usados pelo HLE (S5).
#pragma once
#include <cstdint>

namespace rhemu::psp {

enum Erro : uint32_t {
    ErrGeral = 0x80020001, ErrContexto = 0x80020064, ErrIntr = 0x80020065, ErrCpuDi = 0x80020066, ErrJaTemTratador = 0x80020067,
    ErrSemTratador = 0x80020068, ErrEndIlegal = 0x8002006A,
    ErrUidDesconhecido = 0x800200CB, ErrPermissao = 0x800200D1, ErrArgumento = 0x800200D2, ErrEndereco = 0x800200D3, ErrParticao = 0x800200D6,
    ErrTipoBloco = 0x800200D8, ErrSemBloco = 0x800200D9, ErrBloco = 0x800200DE, ErrAlinhamento = 0x800200E4, ErrDevkit = 0x800200E5,
    ErrModulo = 0x8002012E, ErrSemArquivo = 0x8002012F, ErrArquivo = 0x80020130, ErrJaIniciado = 0x80020133, ErrNaoIniciado = 0x80020134,
    ErrJaParado = 0x80020135, ErrNaoParado = 0x80020137, ErrTipoPrx = 0x80020148, ErrModoCall = 0x80020149,
    ErrMemoria = 0x80020190, ErrAtributo = 0x80020191, ErrEntrada = 0x80020192, ErrPrioridade = 0x80020193, ErrTamPilha = 0x80020194,
    ErrModo = 0x80020195, ErrMascara = 0x80020196, ErrThid = 0x80020197, ErrSemThid = 0x80020198, ErrSemSema = 0x80020199,
    ErrSemEvf = 0x8002019A, ErrSemMbx = 0x8002019B, ErrSemVpl = 0x8002019C, ErrSemFpl = 0x8002019D, ErrSemMpp = 0x8002019E,
    ErrSemAlarme = 0x8002019F, ErrSemTeh = 0x800201A0, ErrSemCb = 0x800201A1, ErrDormente = 0x800201A2, ErrSuspensa = 0x800201A3,
    ErrNaoDormente = 0x800201A4, ErrNaoSuspensa = 0x800201A5, ErrNaoEspera = 0x800201A6, ErrNaoPodeEsperar = 0x800201A7,
    ErrTempo = 0x800201A8, ErrCancelada = 0x800201A9, ErrSolta = 0x800201AA, ErrTerminada = 0x800201AC, ErrSemaZero = 0x800201AD,
    ErrSemaCheia = 0x800201AE, ErrEvfCond = 0x800201AF, ErrEvfMulti = 0x800201B0, ErrEvfPadrao = 0x800201B1, ErrMbxVazia = 0x800201B2,
    ErrMppCheio = 0x800201B3, ErrMppVazio = 0x800201B4, ErrApagada = 0x800201B5, ErrBlocoMem = 0x800201B6, ErrTamMem = 0x800201B7,
    ErrTipo = 0x800201BB, ErrTamanho = 0x800201BC, ErrConta = 0x800201BD, ErrSemVt = 0x800201BE, ErrVtIlegal = 0x800201BF,
    ErrTlsCheio = 0x800201C1, ErrSemMutex = 0x800201C3, ErrMutexPreso = 0x800201C4, ErrMutexSolto = 0x800201C5, ErrMutexSobe = 0x800201C6,
    ErrMutexDesce = 0x800201C7, ErrMutexRecursivo = 0x800201C8, ErrMbxRepetida = 0x800201C9, ErrSemLw = 0x800201CA, ErrLwPreso = 0x800201CB,
    ErrLwSolto = 0x800201CC, ErrLwSobe = 0x800201CD, ErrLwDesce = 0x800201CE, ErrLwRecursivo = 0x800201CF, ErrSemTls = 0x800201D0,
    ErrTlsMuitos = 0x800201D1, ErrTlsEmUso = 0x800201D2,
    ErrMFile = 0x80020320, ErrSemDisp = 0x80020321, ErrXDev = 0x80020322, ErrBadf = 0x80020323, ErrInval = 0x80020324, ErrUnsup = 0x80020325,
    ErrAsyncOcupado = 0x80020329, ErrSemAsync = 0x8002032A, ErrSemCwd = 0x8002032C, ErrNomeLongo = 0x8002032D,
    ErrNoEnt = 0x80010002, ErrExiste = 0x80010011, ErrSoLeitura = 0x8001001E, ErrInvalido = 0x80010016, ErrPermArq = 0x8001000D,
    ErrMalMem = 0x80010009, ErrNaoVazio = 0x8001005A,
    ErrPonteiro = 0x80000103, ErrTamanhoG = 0x80000104, ErrModoG = 0x80000107, ErrValor = 0x800001FE, ErrArgG = 0x800001FF, ErrId = 0x80000100,
    ErrOcupado = 0x80000021, ErrJa = 0x80000020, ErrSemMem = 0x80000022, ErrFormato = 0x80000108,
};

}  // namespace rhemu::psp
