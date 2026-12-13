// mvmz-ps4 JSC trial: JavaScriptCore's dataLog (compile-time and GC reports) into memory.
//
// WTF writes its log unbuffered, one write() per fragment; on the console that stalled the game
// thread for seconds when the reports went to a file. Here the reports, and a marker per frame,
// go into one buffer under WTF's own lock (LockedPrintStream), and jsc_datalog_save() writes it
// out between runs. C interface for jsc_trial.c / jsc_headless.c.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "cmakeconfig.h"   // as WTF's own config.h: the build's choices (system malloc on the PS4)
#include <wtf/Platform.h>
#include <wtf/DataLog.h>
#include <wtf/LockedPrintStream.h>
#include <wtf/PrintStream.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <pthread.h>
#include <unistd.h>

namespace {

class MemStream final : public WTF::PrintStream {
public:
    explicit MemStream(size_t cap)
        : m_buf(static_cast<char*>(malloc(cap)))
        , m_cap(m_buf ? cap : 0)
    {
    }

    void vprintf(const char* format, va_list ap) final
    {
        if (m_len + 1 >= m_cap) {
            m_dropped = true;
            return;
        }
        va_list copy;
        va_copy(copy, ap);
        int n = vsnprintf(m_buf + m_len, m_cap - m_len, format, copy);
        va_end(copy);
        if (n < 0)
            return;
        if (static_cast<size_t>(n) >= m_cap - m_len) {
            m_len = m_cap - 1;   // keep what fitted
            m_dropped = true;
        } else
            m_len += static_cast<size_t>(n);
    }

    // called under the LockedPrintStream lock (see jsc_datalog_save)
    size_t save(FILE* f)
    {
        size_t n = m_len;
        if (n)
            fwrite(m_buf, 1, n, f);
        if (m_dropped)
            fputs("\n== (log buffer full: reports dropped)\n", f);
        m_len = 0;
        m_dropped = false;
        return n;
    }

private:
    char* m_buf;
    size_t m_cap;
    size_t m_len { 0 };
    bool m_dropped { false };
};

MemStream* g_mem;

} // namespace

extern "C" int jsc_datalog_to_memory(size_t cap)
{
    if (g_mem)
        return 1;
    auto mem = std::make_unique<MemStream>(cap);
    g_mem = mem.get();
    WTF::setDataFile(std::make_unique<WTF::LockedPrintStream>(std::move(mem)));
    return 1;
}

extern "C" void jsc_datalog_mark(const char* line)
{
    if (g_mem)
        WTF::dataLog(line);
}

// Appends the buffer to path and empties it; compile threads may still be logging, so under the lock.
extern "C" long jsc_datalog_save(const char* path)
{
    if (!g_mem)
        return -1;
    FILE* f = fopen(path, "ab");
    if (!f)
        return -1;
    size_t n = 0;
    WTF::dataFile().atomically([&](WTF::PrintStream&) {
        n = g_mem->save(f);
    });
    fclose(f);
    return static_cast<long>(n);
}

// libc++abi's guard for function-local statics: threads released together on a static whose
// constructor takes 100 ms. With OpenOrbis' SYS_gettid (getpid) every thread had the same id and
// the second one aborted as "recursive initialization" (console run, study §12.4); with
// patches/libcxxabi-18-ps4-threadid.patch the constructor runs once and the others wait.
// Returns the number of constructions (1 is right), or -1 if a thread could not start.
namespace {
struct SlowInit {
    SlowInit()
    {
        __atomic_add_fetch(&count, 1, __ATOMIC_RELAXED);
        usleep(100 * 1000);
    }
    static int count;
};
int SlowInit::count;
volatile int g_go;

void* guardThread(void*)
{
    while (!__atomic_load_n(&g_go, __ATOMIC_ACQUIRE)) { }
    static SlowInit s;
    (void)s;
    return nullptr;
}
}

extern "C" int jsc_guard_selftest(int threads)
{
    pthread_t t[16];
    int n = 0;
    for (; n < threads && n < 16; n++) {
        if (pthread_create(&t[n], nullptr, guardThread, nullptr))
            break;
    }
    __atomic_store_n(&g_go, 1, __ATOMIC_RELEASE);
    for (int i = 0; i < n; i++)
        pthread_join(t[i], nullptr);
    return n == threads ? SlowInit::count : -1;
}
