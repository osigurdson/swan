#include "paths.h"
#include "swan-system.h"
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/times.h>
#include <unistd.h>

static int sys_by_pid(const void *a, const void *b) {
    const struct swansys_process *x = a, *y = b;
    return strcmp(x->pid, y->pid);
}

static bool sys_read_stat(struct swansys_process *p, long page_kib) {
    char path[512], buf[1024];
    snprintf(path, sizeof path, SWAN_PROC_ROOT "/%s/stat", p->pid);
    FILE *f = fopen(path, "r");
    if (!f)
        return false;
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    // The command in field 2 can itself contain spaces, newlines and ')'.
    char *begin = strchr(buf, '('), *end = strrchr(buf, ')');
    if (!begin || !end || end <= begin + 1)
        return false;
    // Preserve the escaping used by /proc/PID/status and saved comparisons.
    size_t len = 0;
    for (char *c = begin + 1; c < end && len + 2 < sizeof p->name; c++) {
        if (*c == '\n' || *c == '\\')
            p->name[len++] = '\\';
        p->name[len++] = *c == '\n' ? 'n' : *c;
    }
    p->name[len] = 0;
    unsigned long long user, system;
    long long pages;
    if (sscanf(end + 1,
               "%*s %*s %*s %*s %*s %*s %*s %*s %*s %*s %*s "
               "%llu %llu %*s %*s %*s %*s %*s %*s %llu %*s %lld",
               &user, &system, &p->start, &pages) != 4)
        return false;
    p->rss_kib = pages > 0 ? (unsigned long long)pages * page_kib : 0;
    p->ticks = user + system;
    return true;
}

bool swansys_read_processes(struct swansys_processes *s) {
    DIR *dir = opendir(SWAN_PROC_ROOT);
    // times() and /proc process counters use the same clock tick unit.
    struct tms unused;
    clock_t now = times(&unused);
    double elapsed =
        now == -1 || s->sampled == -1 ? 0 : (double)now - s->sampled;
    s->sampled = now;
    size_t count = s->count;
    struct swansys_process *previous = s->items;
    if (count)
        qsort(previous, count, sizeof *previous, sys_by_pid);
    s->items = s->spare;
    s->spare = previous;
    size_t capacity = s->capacity;
    s->capacity = s->spare_capacity;
    s->spare_capacity = capacity;
    s->count = 0;
    long page_kib = sysconf(_SC_PAGESIZE) / 1024;
    if (!dir)
        return false;
    bool complete = page_kib > 0;
    while (complete) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            complete = errno == 0;
            break;
        }
        if (entry->d_name[0] < '0' || entry->d_name[0] > '9')
            continue;
        struct swansys_process p = { 0 };
        if (strlen(entry->d_name) >= sizeof p.pid)
            continue;
        strcpy(p.pid, entry->d_name);
        if (!sys_read_stat(&p, page_kib))
            continue;
        p.pss_age = UINT_MAX;
        p.cpu = -1;
        const struct swansys_process *old =
            count ? bsearch(&p, previous, count, sizeof p, sys_by_pid) : NULL;
        if (old && old->start == p.start) {
            if (p.ticks >= old->ticks && elapsed > 0)
                p.cpu = 100.0 * (p.ticks - old->ticks) / elapsed;
            p.has_pss = old->has_pss;
            p.pss_kib = old->pss_kib;
            if (old->pss_age < UINT_MAX)
                p.pss_age = old->pss_age + 1;
        }
        if (s->count == s->capacity) {
            size_t cap = s->capacity ? 2 * s->capacity : 128;
            struct swansys_process *next = realloc(s->items, cap * sizeof p);
            if (!next) {
                complete = false;
                break;
            }
            s->items = next;
            s->capacity = cap;
        }
        s->items[s->count++] = p;
    }
    closedir(dir);
    return complete;
}
