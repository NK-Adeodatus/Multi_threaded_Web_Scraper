/**
 * main.c
 * ------
 * Entry point for the multi-threaded web scraper.
 *
 * Usage:
 *   ./scraper [url_file]          (default url_file: urls.txt)
 *   ./scraper --help
 *
 * Behaviour:
 *   - Reads a list of URLs from a plain-text file (one URL per line).
 *   - Spawns one POSIX thread per URL (up to MAX_URLS threads).
 *   - Each thread independently downloads its URL and saves the HTML to
 *     output/thread_<id>_<name>.txt  — no shared state, no locking needed.
 *   - Waits for all threads to complete, then prints a summary.
 *
 * Build:
 *   make          (uses the provided Makefile)
 *
 * Author: Multi-threaded Web Scraper Project
 * Standard: C11 / POSIX
 */

#include "scraper.h"

#include <curl/curl.h>
#include <pthread.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ─── ANSI helpers (duplicated locally so main.c compiles stand-alone) ─── */
#define COL_RESET  "\033[0m"
#define COL_BOLD   "\033[1m"
#define COL_CYAN   "\033[36m"

/* ─── Locally scoped helpers ────────────────────────────────────────────── */

/** Print usage information and exit. */
static void print_usage(const char *prog)
{
    printf(
        "\n"
        COL_BOLD "Multi-threaded Web Scraper" COL_RESET "\n"
        "  Fetches multiple web pages concurrently using POSIX threads.\n\n"
        "Usage:\n"
        "  %s [url_file]     — scrape URLs listed in url_file (default: urls.txt)\n"
        "  %s --help         — show this help message\n\n"
        "URL file format:\n"
        "  One URL per line.  Lines starting with '#' are treated as comments.\n\n"
        "Output:\n"
        "  Each thread writes its result to  output/thread_<id>_<name>.txt\n\n",
        prog, prog);
}

/* ─── main ──────────────────────────────────────────────────────────────── */

int main(int argc, char *argv[])
{
    /* --help flag */
    if (argc >= 2 && strcmp(argv[1], "--help") == 0) {
        print_usage(argv[0]);
        return EXIT_SUCCESS;
    }

    const char *url_file = (argc >= 2) ? argv[1] : "urls.txt";

    /* ── Banner ── */
    printf("\n" COL_BOLD COL_CYAN
           "╔══════════════════════════════════════════════╗\n"
           "║        Multi-threaded Web Scraper            ║\n"
           "║        pthreads + libcurl  —  C11/POSIX      ║\n"
           "╚══════════════════════════════════════════════╝"
           COL_RESET "\n\n");

    /* ── 1. One-time global curl initialisation (must happen before any
     *        threads are created; never call curl_global_init in a thread) ── */
    if (curl_global_init(CURL_GLOBAL_ALL) != CURLE_OK) {
        fprintf(stderr, "ERROR: curl_global_init() failed\n");
        return EXIT_FAILURE;
    }

    /* ── 2. Ensure the output directory exists ── */
    if (ensure_output_dir(OUTPUT_DIR) != 0) {
        curl_global_cleanup();
        return EXIT_FAILURE;
    }

    /* ── 3. Load URLs ── */
    static char urls[MAX_URLS][MAX_URL_LENGTH];
    int url_count = 0;

    if (load_urls(url_file, urls, &url_count) != 0 || url_count == 0) {
        fprintf(stderr,
                "ERROR: No URLs loaded from '%s'.  "
                "Create the file and add one URL per line.\n", url_file);
        curl_global_cleanup();
        return EXIT_FAILURE;
    }

    /* ── 4. Allocate per-thread argument structs ── */
    ThreadArgs *args = calloc((size_t)url_count, sizeof(ThreadArgs));
    if (!args) {
        fprintf(stderr, "ERROR: calloc() failed for ThreadArgs\n");
        curl_global_cleanup();
        return EXIT_FAILURE;
    }

    pthread_t *threads = calloc((size_t)url_count, sizeof(pthread_t));
    if (!threads) {
        fprintf(stderr, "ERROR: calloc() failed for pthread_t array\n");
        free(args);
        curl_global_cleanup();
        return EXIT_FAILURE;
    }

    /* Populate thread arguments */
    for (int i = 0; i < url_count; i++) {
        args[i].thread_id = i + 1;                           /* 1-based ID   */
        strncpy(args[i].url, urls[i], MAX_URL_LENGTH - 1);
        args[i].url[MAX_URL_LENGTH - 1] = '\0';
        args[i].result = 0;
    }

    /* ── 5. Spawn one thread per URL ── */
    printf("[Main] Spawning %d thread(s)…\n\n", url_count);
    struct timespec t_start, t_end;
    clock_gettime(CLOCK_MONOTONIC, &t_start);

    for (int i = 0; i < url_count; i++) {
        int rc = pthread_create(&threads[i], NULL, scrape_url, &args[i]);
        if (rc != 0) {
            fprintf(stderr,
                    "ERROR: pthread_create() failed for thread %d: %s\n",
                    i + 1, strerror(rc));
            /*
             * Mark any not-yet-created threads so the join loop can
             * distinguish between a valid TID and an uninitialised one.
             * We simply store 0 in threads[i]; pthread_join on 0 is safe
             * on most POSIX systems but we'll guard with args[i].result.
             */
            args[i].result = ERR_CURL_INIT; /* reuse as "thread failed to start" */
            threads[i]     = 0;
        }
    }

    /* ── 6. Wait for all threads to finish ── */
    for (int i = 0; i < url_count; i++) {
        if (threads[i] != 0) {
            pthread_join(threads[i], NULL);
        }
    }

    clock_gettime(CLOCK_MONOTONIC, &t_end);
    double elapsed = (t_end.tv_sec  - t_start.tv_sec) +
                     (t_end.tv_nsec - t_start.tv_nsec) / 1e9;

    printf("[Main] All threads finished in %.2f second(s).\n", elapsed);

    /* ── 7. Print summary ── */
    print_summary(args, url_count);

    /* ── 8. Clean up ── */
    free(threads);
    free(args);
    curl_global_cleanup();

    return EXIT_SUCCESS;
}
