/*
 * hog - a synthetic runaway process, for demos and testing.
 *
 * Burns one core and (unless --cpu-only) grows its resident set to a
 * target size, then keeps both up until killed. Everything qwatch
 * exists to catch, in one well-behaved little program.
 *
 * usage: hog [--mem MiB] [--cpu-only] [--seconds N]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    long mem_mb = 160;
    long seconds = 0;
    int cpu_only = 0;
    int i;
    char **chunks = NULL;
    long nchunks = 0, c;
    volatile double sink = 0.0;
    time_t start = time(NULL);

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--mem") && i + 1 < argc)
            mem_mb = strtol(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--seconds") && i + 1 < argc)
            seconds = strtol(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--cpu-only"))
            cpu_only = 1;
        else {
            fprintf(stderr, "usage: hog [--mem MiB] [--cpu-only] "
                            "[--seconds N]\n");
            return 2;
        }
    }

    printf("hog: pid %ld, target %ld MiB, burning one core\n",
           (long)getpid(), cpu_only ? 0 : mem_mb);
    fflush(stdout);

    if (!cpu_only && mem_mb > 0) {
        const long chunk_mb = 4;
        nchunks = mem_mb / chunk_mb;
        chunks = calloc((size_t)nchunks, sizeof *chunks);
        if (!chunks)
            return 1;
        for (c = 0; c < nchunks; c++) {
            chunks[c] = malloc(chunk_mb * 1024 * 1024);
            if (!chunks[c]) {
                nchunks = c;
                break;
            }
            /* touch every page so it counts as resident */
            memset(chunks[c], 0x5a, chunk_mb * 1024 * 1024);
        }
    }

    for (;;) {
        long k;
        for (k = 0; k < 1000000; k++)
            sink += k * 1.0000001;
        /* keep the allocation warm so the kernel keeps it resident */
        for (c = 0; c < nchunks; c++)
            chunks[c][0]++;
        if (seconds > 0 && time(NULL) - start >= seconds)
            break;
    }
    (void)sink;
    return 0;
}
