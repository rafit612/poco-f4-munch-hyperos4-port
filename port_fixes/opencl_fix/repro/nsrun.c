// nsrun SRC:DST [SRC:DST ...] -- cmd args...
// New private mount namespace; bind SRC over DST only inside it; run cmd. Nothing leaks to the global namespace.
#define _GNU_SOURCE
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/mount.h>

int main(int argc, char **argv) {
    if (unshare(CLONE_NEWNS)) { perror("unshare"); return 1; }
    if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL)) { perror("make-rprivate"); return 1; }
    // verify /vendor is no longer shared in this namespace
    FILE *f = fopen("/proc/self/mountinfo", "r"); char l[1024]; int bad = 0;
    while (f && fgets(l, sizeof l, f)) if (strstr(l, " /vendor ") && strstr(l, "shared:")) bad = 1;
    if (f) fclose(f);
    if (bad) { fprintf(stderr, "/vendor still shared, refusing to bind\n"); return 1; }
    int i = 1;
    for (; i < argc && strcmp(argv[i], "--"); i++) {
        char *c = strchr(argv[i], ':'); if (!c) return 2; *c = 0;
        if (mount(argv[i], c + 1, NULL, MS_BIND, NULL)) { perror(c + 1); return 1; }
    }
    if (i >= argc - 1) return 2;
    execvp(argv[i + 1], argv + i + 1); perror("exec"); return 1;
}
