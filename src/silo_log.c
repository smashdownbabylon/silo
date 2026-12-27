/* SILO's log: short lines about instances, presets and samples into silo.log in the plugin folder (S4 device checks).
 * Any thread may write a line: it goes into a small ring (a busy ring or a full one drops the line, so the audio
 * thread never waits); the worker and the overlay thread write the ring to the file. Copyright (c) 2026 helmz.stu, MIT License. */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "silo.h"

#define LOG_N 64
#define LOG_W 240
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static char g_line[LOG_N][LOG_W];
static int g_head, g_tail;
static char g_file[PATH_N + 16];

void silo_log_dir(const char *dir) {
    pthread_mutex_lock(&g_mu);
    if (!g_file[0] && dir && dir[0]) snprintf(g_file, sizeof g_file, "%s/silo.log", dir);
    pthread_mutex_unlock(&g_mu);
}
void silo_log(const char *fmt, ...) {
    if (pthread_mutex_trylock(&g_mu)) return;
    if ((g_head + 1) % LOG_N != g_tail) {
        struct timespec t; clock_gettime(CLOCK_REALTIME, &t);
        struct tm tm; gmtime_r(&t.tv_sec, &tm);
        char *b = g_line[g_head];
        int o = snprintf(b, LOG_W, "%04d-%02d-%02dT%02d:%02d:%02d.%03ldZ ", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min,
                         tm.tm_sec, t.tv_nsec / 1000000);
        va_list ap; va_start(ap, fmt); vsnprintf(b + o, (size_t)(LOG_W - o), fmt, ap); va_end(ap);
        g_head = (g_head + 1) % LOG_N;
    }
    pthread_mutex_unlock(&g_mu);
}
void silo_log_flush(void) {
    static char out[LOG_N][LOG_W];
    int n = 0;
    char file[sizeof g_file];
    pthread_mutex_lock(&g_mu);
    while (g_tail != g_head) { memcpy(out[n++], g_line[g_tail], LOG_W); g_tail = (g_tail + 1) % LOG_N; }
    memcpy(file, g_file, sizeof file);
    pthread_mutex_unlock(&g_mu);
    if (!n || !file[0]) return;
    FILE *f = fopen(file, "a");
    if (!f) return;
    for (int i = 0; i < n; i++) fprintf(f, "%s\n", out[i]);
    fclose(f);
}
