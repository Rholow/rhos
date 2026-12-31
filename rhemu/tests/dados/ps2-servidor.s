# Módulo do IOP nosso, no disco do teste da partida (D-567): põe no ar um servidor de RPC (número 0x5248) do jeito dos módulos dos jogos:
# uma thread que o registra na fila dela e fica no laço de pedidos. Só usa endereços relativos: não precisa de relocação.
    .set noreorder
    .set noat
    .text
    .globl _start
_start:
    addiu $sp, $sp, -32
    sw    $ra, 16($sp)
    sw    $s0, 20($sp)
    bal   1f
    nop
1:  addiu $s0, $ra, _start - 1b
    addiu $t0, $s0, fio - _start
    addiu $t1, $s0, par - _start
    sw    $t0, 8($t1)
    bal   CreateThread
    addiu $a0, $s0, par - _start
    move  $a0, $v0
    bal   StartThread
    move  $a1, $zero
    lw    $ra, 16($sp)
    lw    $s0, 20($sp)
    move  $v0, $zero                # fica na memória
    jr    $ra
    addiu $sp, $sp, 32
fio:
    addiu $sp, $sp, -40
    bal   1f
    nop
1:  addiu $s0, $ra, _start - 1b
    bal   sceSifInitRpc
    move  $a0, $zero
    bal   GetThreadId
    nop
    addiu $a0, $s0, fila - _start
    bal   sceSifSetRpcQueue
    move  $a1, $v0
    sw    $zero, 16($sp)
    sw    $zero, 20($sp)
    addiu $t0, $s0, fila - _start
    sw    $t0, 24($sp)
    addiu $a0, $s0, servidor - _start
    li    $a1, 0x5248
    addiu $a2, $s0, atende - _start
    bal   sceSifRegisterRpc
    addiu $a3, $s0, dados - _start
    bal   sceSifRpcLoop
    addiu $a0, $s0, fila - _start
atende:                             # função, dados, tamanho: soma a função ao primeiro número
    lw    $t0, 0($a1)
    nop
    addu  $t0, $t0, $a0
    sw    $t0, 0($a1)
    lui   $t1, 0x50
    ori   $t1, $t1, 0x4952
    sw    $t1, 4($a1)
    jr    $ra
    move  $v0, $a1

    .macro chama nome, n
\nome:
    jr    $ra
    addiu $zero, $zero, \n
    .endm
    .balign 4
    .word 0x41E00000, 0, 0x101
    .ascii "thbase\0\0"
    chama CreateThread, 4
    chama StartThread, 6
    chama GetThreadId, 20
    .word 0, 0
    .word 0x41E00000, 0, 0x101
    .ascii "sifcmd\0\0"
    chama sceSifInitRpc, 14
    chama sceSifRegisterRpc, 17
    chama sceSifSetRpcQueue, 19
    chama sceSifRpcLoop, 22
    .word 0, 0
    .balign 16
par:      .word 0x02000000, 0, 0, 0x1000, 0x20
    .balign 16
fila:     .space 32
servidor: .space 80
dados:    .space 64
