#pragma once

#include <pthread.h>
#include "esp_heap_caps.h"

static inline void* _malloc_psram(size_t sz) {
    if (!sz) return NULL;
    void* p = heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p;
}

static inline void* _calloc_psram(size_t n, size_t sz) {
    if (!n || !sz) return NULL;
    void* p = heap_caps_calloc(n, sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p;
}

static inline void* _realloc_psram(void* ptr, size_t sz) {
    void* p = heap_caps_realloc(ptr, sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p;
}

#ifdef CONFIG_SPIRAM
  #define MALLOC(s)      _malloc_psram((s))
  #define CALLOC(n, s)   _calloc_psram((n), (s))
  #define REALLOC(p, s)  _realloc_psram((p), (s))
#else
  #define MALLOC(s)      malloc((s))
  #define CALLOC(n, s)   calloc((n), (s))
  #define REALLOC(p, s)  realloc((p), (s))
#endif

// DMA capable
#define MALLOC_DMA(s)    heap_caps_malloc((s), MALLOC_CAP_DMA | MALLOC_CAP_8BIT)
#define CALLOC_DMA(n, s) heap_caps_calloc((n), (s), MALLOC_CAP_DMA | MALLOC_CAP_8BIT)

#define FREE(p) \
    do { if (p) { heap_caps_free((p)); (p) = NULL; } } while (0)

#ifdef __cplusplus
template <typename T>
static void safe_free(T *&ptr)
{
    if (ptr) {
        free(ptr);
        ptr = nullptr;
    }
}

class PThreadGuard {
public:
    explicit PThreadGuard(pthread_mutex_t &m) : m_mutex(m) {
        pthread_mutex_lock(&m_mutex);
    }
    ~PThreadGuard() {
        pthread_mutex_unlock(&m_mutex);
    }
private:
    pthread_mutex_t &m_mutex;
};

// hcukOS beta4: bounded lock for read-only status paths (web API, LCD): gives up after `ms`
// instead of blocking an HTTP worker / the display update behind a busy mutex.
#include <time.h>
class PThreadTimedGuard {
public:
    PThreadTimedGuard(pthread_mutex_t &m, int ms) : m_mutex(m) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += ms / 1000;
        ts.tv_nsec += (long) (ms % 1000) * 1000000L;
        if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
        m_ok = pthread_mutex_timedlock(&m_mutex, &ts) == 0;
    }
    ~PThreadTimedGuard() {
        if (m_ok) pthread_mutex_unlock(&m_mutex);
    }
    bool ok() const { return m_ok; }
private:
    pthread_mutex_t &m_mutex;
    bool m_ok = false;
};



#endif