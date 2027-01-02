#include "ee_desmonta.hpp"

#include <cstdio>

#include "ee.hpp"

namespace rhemu::ee {
const char* const kNomesRegs[32] = {"zero", "at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2", "t3", "t4", "t5", "t6", "t7",
                                    "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "t8", "t9", "k0", "k1", "gp", "sp", "s8", "ra"};
namespace {
const char* const kCop0[32] = {"Index", "Random", "EntryLo0", "EntryLo1", "Context", "PageMask", "Wired", "$7", "BadVAddr", "Count", "EntryHi", "Compare", "Status", "Cause", "EPC", "PRId",
                               "Config", "$17", "$18", "$19", "$20", "$21", "$22", "BadPAddr", "Debug", "Perf", "$26", "$27", "TagLo", "TagHi", "ErrorEPC", "$31"};
// "nome" e o formato dos operandos: d/s/t = registradores, h = deslocamento, i = imediato, m = imediato(base), b = alvo do desvio.
struct Nome { const char* n; const char* f; };
const Nome kEspecial[64] = {
    {"sll", "dth"}, {}, {"srl", "dth"}, {"sra", "dth"}, {"sllv", "dts"}, {}, {"srlv", "dts"}, {"srav", "dts"},
    {"jr", "s"}, {"jalr", "ds"}, {"movz", "dst"}, {"movn", "dst"}, {"syscall", "c"}, {"break", "c"}, {}, {"sync", ""},
    {"mfhi", "d"}, {"mthi", "s"}, {"mflo", "d"}, {"mtlo", "s"}, {"dsllv", "dts"}, {}, {"dsrlv", "dts"}, {"dsrav", "dts"},
    {"mult", "dst"}, {"multu", "dst"}, {"div", "st"}, {"divu", "st"}, {}, {}, {}, {},
    {"add", "dst"}, {"addu", "dst"}, {"sub", "dst"}, {"subu", "dst"}, {"and", "dst"}, {"or", "dst"}, {"xor", "dst"}, {"nor", "dst"},
    {"mfsa", "d"}, {"mtsa", "s"}, {"slt", "dst"}, {"sltu", "dst"}, {"dadd", "dst"}, {"daddu", "dst"}, {"dsub", "dst"}, {"dsubu", "dst"},
    {"tge", "st"}, {"tgeu", "st"}, {"tlt", "st"}, {"tltu", "st"}, {"teq", "st"}, {}, {"tne", "st"}, {},
    {"dsll", "dth"}, {}, {"dsrl", "dth"}, {"dsra", "dth"}, {"dsll32", "dth"}, {}, {"dsrl32", "dth"}, {"dsra32", "dth"}};
const Nome kOp[64] = {
    {}, {}, {}, {}, {"beq", "stb"}, {"bne", "stb"}, {"blez", "sb"}, {"bgtz", "sb"},
    {"addi", "tsi"}, {"addiu", "tsi"}, {"slti", "tsi"}, {"sltiu", "tsi"}, {"andi", "tsu"}, {"ori", "tsu"}, {"xori", "tsu"}, {"lui", "tu"},
    {}, {}, {}, {}, {"beql", "stb"}, {"bnel", "stb"}, {"blezl", "sb"}, {"bgtzl", "sb"},
    {"daddi", "tsi"}, {"daddiu", "tsi"}, {"ldl", "tm"}, {"ldr", "tm"}, {}, {}, {"lq", "tm"}, {"sq", "tm"},
    {"lb", "tm"}, {"lh", "tm"}, {"lwl", "tm"}, {"lw", "tm"}, {"lbu", "tm"}, {"lhu", "tm"}, {"lwr", "tm"}, {"lwu", "tm"},
    {"sb", "tm"}, {"sh", "tm"}, {"swl", "tm"}, {"sw", "tm"}, {"sdl", "tm"}, {"sdr", "tm"}, {"swr", "tm"}, {"cache", "km"},
    {}, {"lwc1", "fm"}, {}, {"pref", "km"}, {}, {}, {"lqc2", "vm"}, {"ld", "tm"},
    {}, {"swc1", "fm"}, {}, {}, {}, {}, {"sqc2", "vm"}, {"sd", "tm"}};
const Nome kRegimm[32] = {{"bltz", "sb"}, {"bgez", "sb"}, {"bltzl", "sb"}, {"bgezl", "sb"}, {}, {}, {}, {}, {"tgei", "si"}, {"tgeiu", "si"}, {"tlti", "si"}, {"tltiu", "si"}, {"teqi", "si"}, {}, {"tnei", "si"}, {},
                          {"bltzal", "sb"}, {"bgezal", "sb"}, {"bltzall", "sb"}, {"bgezall", "sb"}, {}, {}, {}, {}, {"mtsab", "si"}, {"mtsah", "si"}, {}, {}, {}, {}, {}, {}};
}  // namespace

std::string desmontar(uint32_t pc, uint32_t i) {
    const uint32_t op = op_de(i), rs = rs_de(i), rt = rt_de(i), rd = rd_de(i), sa = sa_de(i), fn = fn_de(i);
    char b[64];
    const auto por = [&](const char* fmt, auto... a) { std::snprintf(b, sizeof b, fmt, a...); return std::string(b); };
    if (!i) return "nop";
    Nome n{};
    switch (op) {
        case 0: n = kEspecial[fn]; break;
        case 1: n = kRegimm[rt]; break;
        case 2: case 3: return por("%s %08x", op == 2 ? "j" : "jal", ((pc + 4) & 0xF0000000u) | (i & 0x3FFFFFF) << 2);
        case 0x10:
            if (rs == 0 || rs == 4) return por("%s %s,%s", rs ? "mtc0" : "mfc0", kNomesRegs[rt], kCop0[rd]);
            if (rs == 8) return por("bc0%c%s %08x", rt & 1 ? 't' : 'f', rt & 2 ? "l" : "", pc + 4 + ((uint32_t)(int32_t)(int16_t)i << 2));
            if (rs == 16) return fn == 0x18 ? "eret" : fn == 0x38 ? "ei" : fn == 0x39 ? "di" : por("tlb/cop0 %02x", fn);
            return por(".word %08x", i);
        case 0x11: {
            if (rs == 0 || rs == 2 || rs == 4 || rs == 6) return por("%s %s,f%u", rs == 0 ? "mfc1" : rs == 2 ? "cfc1" : rs == 4 ? "mtc1" : "ctc1", kNomesRegs[rt], rd);
            if (rs == 8) return por("bc1%c%s %08x", rt & 1 ? 't' : 'f', rt & 2 ? "l" : "", pc + 4 + ((uint32_t)(int32_t)(int16_t)i << 2));
            static const char* const f[8] = {"add.s", "sub.s", "mul.s", "div.s", "sqrt.s", "abs.s", "mov.s", "neg.s"};
            return fn < 8 && rs == 16 ? por("%s f%u,f%u,f%u", f[fn], sa, rd, rt) : por("fpu.%02x f%u,f%u,f%u", fn, sa, rd, rt);
        }
        case 0x12:
            if (rs == 1 || rs == 2 || rs == 5 || rs == 6) return por("%s %s,vf/vi%u", rs == 1 ? "qmfc2" : rs == 2 ? "cfc2" : rs == 5 ? "qmtc2" : "ctc2", kNomesRegs[rt], rd);
            return por("cop2 %07x", i & 0x1FFFFFF);
        case 0x1C:
            if (fn == 0x10 || fn == 0x12) return por("%s %s", fn == 0x10 ? "mfhi1" : "mflo1", kNomesRegs[rd]);
            if (fn == 0x18) return por("mult1 %s,%s,%s", kNomesRegs[rd], kNomesRegs[rs], kNomesRegs[rt]);
            return por("mmi.%02x.%02x %s,%s,%s", fn, sa, kNomesRegs[rd], kNomesRegs[rs], kNomesRegs[rt]);
        default: n = kOp[op];
    }
    if (!n.n) return por(".word %08x", i);
    // As formas que todo mundo lê com outro nome.
    if (op == 0 && (fn == 0x2D || fn == 0x21 || fn == 0x25) && !rt) return por("move %s,%s", kNomesRegs[rd], kNomesRegs[rs]);
    if (op == 9 && !rs) return por("li %s,%d", kNomesRegs[rt], (int)(int16_t)i);
    if (op == 4 && !rs && !rt) return por("b %08x", pc + 4 + ((uint32_t)(int32_t)(int16_t)i << 2));
    std::string s = n.n;
    const int imm = (int16_t)i;
    char sep = ' ';
    for (const char* f = n.f; *f; f++, sep = ',') {
        s += sep;
        switch (*f) {
            case 'd': s += kNomesRegs[rd]; break;
            case 's': s += kNomesRegs[rs]; break;
            case 't': s += kNomesRegs[rt]; break;
            case 'h': s += std::to_string(sa); break;
            case 'c': s += std::to_string(i >> 6 & 0xFFFFF); break;
            case 'i': s += imm < 0 ? por("-0x%x", -imm) : por("0x%x", imm); break;
            case 'u': s += por("0x%x", i & 0xFFFF); break;
            case 'm': s += (imm < 0 ? por("-0x%x", -imm) : por("0x%x", imm)) + "(" + kNomesRegs[rs] + ")"; break;
            case 'b': s += por("%08x", pc + 4 + ((uint32_t)imm << 2)); break;
            case 'f': s += "f" + std::to_string(rt); break;
            case 'v': s += "vf" + std::to_string(rt); break;
            case 'k': s += std::to_string(rt); break;
        }
    }
    return s;
}
}  // namespace rhemu::ee
