// RH-Emu — tempo de CPU de cada thread do processo, para o medidor por quadro.
//   Linux:   /proc/self/task/<tid>/schedstat (ns) e /proc/self/task/<tid>/comm (nome).
//   Windows: QueryThreadCycleTime (ciclos, convertidos para ns por calibração) e GetThreadDescription.
//   Switch e outros: não suportado (o medidor fica só com o tempo do relógio).
#include "rhemu/medidor.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>

#if defined(__linux__) && !defined(__SWITCH__)
#define RHEMU_THREADS_LINUX 1
#include <dirent.h>
#include <sys/syscall.h>
#include <unistd.h>
#elif defined(_WIN32)
#define RHEMU_THREADS_WINDOWS 1
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace rhemu {

#if RHEMU_THREADS_LINUX

struct AmostradorThreads::Impl {
  std::map<uint64_t, std::string> nomes;
  unsigned chamadas = 0;
};

AmostradorThreads::AmostradorThreads() : impl_(new Impl) {}
AmostradorThreads::~AmostradorThreads() { delete impl_; }
bool AmostradorThreads::suportado() const { return true; }
uint64_t AmostradorThreads::id_thread_atual() { return static_cast<uint64_t>(syscall(SYS_gettid)); }

static bool ler_arquivo_curto(const char* caminho, char* buf, size_t tam) {
  FILE* f = std::fopen(caminho, "rb");
  if (!f) return false;
  size_t n = std::fread(buf, 1, tam - 1, f);
  std::fclose(f);
  buf[n] = 0;
  return n > 0;
}

void AmostradorThreads::amostrar(std::vector<InfoThread>& saida) {
  saida.clear();
  DIR* d = opendir("/proc/self/task");
  if (!d) return;
  // Os nomes mudam pouco (a thread se nomeia logo ao nascer): relidos a cada 30 chamadas.
  bool reler_nomes = (impl_->chamadas++ % 30) == 0;
  while (dirent* e = readdir(d)) {
    if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
    uint64_t tid = std::strtoull(e->d_name, nullptr, 10);
    char caminho[320], buf[256];
    std::snprintf(caminho, sizeof caminho, "/proc/self/task/%s/schedstat", e->d_name);
    if (!ler_arquivo_curto(caminho, buf, sizeof buf)) continue;
    InfoThread t;
    t.id = tid;
    t.cpu_ns = std::strtoull(buf, nullptr, 10);
    auto it = impl_->nomes.find(tid);
    if (it == impl_->nomes.end() || reler_nomes) {
      std::snprintf(caminho, sizeof caminho, "/proc/self/task/%s/comm", e->d_name);
      std::string nome;
      if (ler_arquivo_curto(caminho, buf, sizeof buf)) {
        nome = buf;
        while (!nome.empty() && (nome.back() == '\n' || nome.back() == '\r')) nome.pop_back();
      }
      impl_->nomes[tid] = nome;
      t.nome = nome;
    } else {
      t.nome = it->second;
    }
    saida.push_back(std::move(t));
  }
  closedir(d);
}

#elif RHEMU_THREADS_WINDOWS

struct AmostradorThreads::Impl {
  struct T {
    HANDLE h = nullptr;
    std::string nome;
  };
  std::map<DWORD, T> threads;
  double ns_por_ciclo = 0;
  unsigned chamadas = 0;
  using GetDesc = HRESULT(WINAPI*)(HANDLE, PWSTR*);
  GetDesc get_desc = nullptr;

  Impl() {
    HMODULE k = GetModuleHandleW(L"kernel32.dll");
    if (k) get_desc = reinterpret_cast<GetDesc>(reinterpret_cast<void*>(GetProcAddress(k, "GetThreadDescription")));
    calibrar();
  }
  ~Impl() {
    for (auto& [id, t] : threads)
      if (t.h) CloseHandle(t.h);
  }
  // QueryThreadCycleTime conta ciclos do contador de tempo (TSC); a taxa é medida rodando esta
  // thread por 30 ms e comparando com o relógio.
  void calibrar() {
    ULONG64 c0 = 0, c1 = 0;
    LARGE_INTEGER f, q0, q1;
    QueryPerformanceFrequency(&f);
    QueryThreadCycleTime(GetCurrentThread(), &c0);
    QueryPerformanceCounter(&q0);
    volatile uint64_t x = 0;
    do {
      for (int i = 0; i < 10000; i++) x = x + i;
      QueryPerformanceCounter(&q1);
    } while ((q1.QuadPart - q0.QuadPart) * 1000 < f.QuadPart * 30);
    QueryThreadCycleTime(GetCurrentThread(), &c1);
    double ns = (q1.QuadPart - q0.QuadPart) * 1e9 / static_cast<double>(f.QuadPart);
    ns_por_ciclo = (c1 > c0) ? ns / static_cast<double>(c1 - c0) : 0.0;
  }
  std::string nome_de(HANDLE h) {
    if (!get_desc) return {};
    PWSTR w = nullptr;
    std::string s;
    if (SUCCEEDED(get_desc(h, &w)) && w) {
      int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
      if (n > 1) {
        s.resize(n - 1);
        WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
      }
      LocalFree(w);
    }
    return s;
  }
  void atualizar_lista() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    DWORD pid = GetCurrentProcessId();
    THREADENTRY32 te;
    te.dwSize = sizeof te;
    if (Thread32First(snap, &te)) {
      do {
        if (te.th32OwnerProcessID != pid) continue;
        auto it = threads.find(te.th32ThreadID);
        if (it == threads.end()) {
          HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
          if (h) threads[te.th32ThreadID] = {h, nome_de(h)};
        } else {
          it->second.nome = nome_de(it->second.h);
        }
      } while (Thread32Next(snap, &te));
    }
    CloseHandle(snap);
  }
};

AmostradorThreads::AmostradorThreads() : impl_(new Impl) {}
AmostradorThreads::~AmostradorThreads() { delete impl_; }
bool AmostradorThreads::suportado() const { return impl_->ns_por_ciclo > 0; }
uint64_t AmostradorThreads::id_thread_atual() { return GetCurrentThreadId(); }

void AmostradorThreads::amostrar(std::vector<InfoThread>& saida) {
  saida.clear();
  // A lista do sistema é cara (~1 ms): refeita a cada 30 chamadas. Threads novas aparecem logo no
  // começo do jogo; uma thread que nasce entre duas listas tem o tempo contado desde o nascimento.
  if ((impl_->chamadas++ % 30) == 0) impl_->atualizar_lista();
  for (auto& [id, t] : impl_->threads) {
    ULONG64 ciclos = 0;
    if (!QueryThreadCycleTime(t.h, &ciclos)) continue;
    InfoThread i;
    i.id = id;
    i.nome = t.nome;
    i.cpu_ns = static_cast<uint64_t>(ciclos * impl_->ns_por_ciclo);
    saida.push_back(std::move(i));
  }
}

#else  // Switch e outros

struct AmostradorThreads::Impl {};
AmostradorThreads::AmostradorThreads() : impl_(new Impl) {}
AmostradorThreads::~AmostradorThreads() { delete impl_; }
bool AmostradorThreads::suportado() const { return false; }
uint64_t AmostradorThreads::id_thread_atual() { return 0; }
void AmostradorThreads::amostrar(std::vector<InfoThread>& saida) { saida.clear(); }

#endif

}  // namespace rhemu
