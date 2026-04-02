/**
 * scraper.h
 * ---------
 * Header file for the multi-threaded web scraper.
 * Defines shared data structures, constants, and function prototypes.
 *
 * Author: Multi-threaded Web Scraper Project
 * Standard: C11 / POSIX
 */

#ifndef SCRAPER_H
#define SCRAPER_H

#include <stddef.h>   /* size_t */

/* ─── Constants ──────────────────────────────────────────────────────────── */

#define MAX_URL_LENGTH    2048  /* Maximum length of a single URL string      */
#define MAX_URLS          64    /* Maximum number of URLs that can be scraped  */
#define OUTPUT_DIR        "output" /* Directory where scraped files are saved  */

/* ─── Data Structures ────────────────────────────────────────────────────── */

/**
 * @brief Dynamic buffer used by libcurl to accumulate downloaded data.
 *
 * libcurl writes chunks of data at a time; this struct is grown on demand
 * so we never truncate a response regardless of its size.
 */
typedef struct {
    char  *data;    /* Heap-allocated buffer for response bytes  */
    size_t size;    /* Number of bytes currently stored          */
} ResponseBuffer;

/**
 * @brief Arguments passed to each scraper thread.
 *
 * One instance is created per URL.  The thread uses `thread_id` to name
 * its output file and stores its exit status in `result`.
 */
typedef struct {
    int    thread_id;               /* 1-based index (used for naming files)  */
    char   url[MAX_URL_LENGTH];     /* The URL this thread must fetch          */
    int    result;                  /* 0 = success, non-zero = error code      */
} ThreadArgs;

/* ─── Error Codes (returned via ThreadArgs.result) ──────────────────────── */

#define ERR_CURL_INIT   1   /* curl_easy_init() returned NULL               */
#define ERR_CURL_FETCH  2   /* curl_easy_perform() failed                   */
#define ERR_HTTP_STATUS 3   /* HTTP status code >= 400                      */
#define ERR_FILE_OPEN   4   /* Output file could not be opened              */
#define ERR_FILE_WRITE  5   /* fwrite() wrote fewer bytes than expected     */

/* ─── Function Prototypes ────────────────────────────────────────────────── */

/**
 * @brief Thread entry point — fetches one URL and writes output to a file.
 * @param arg  Pointer to a ThreadArgs struct.
 * @return NULL always (result stored inside ThreadArgs.result).
 */
void *scrape_url(void *arg);

/**
 * @brief Load URLs from a plain-text file (one URL per line).
 * @param filename  Path to the file.
 * @param urls      Caller-provided 2-D array to fill [MAX_URLS][MAX_URL_LENGTH].
 * @param count     Output: number of URLs successfully read.
 * @return 0 on success, -1 on I/O error.
 */
int load_urls(const char *filename, char urls[][MAX_URL_LENGTH], int *count);

/**
 * @brief Ensure the output directory exists; create it when absent.
 * @param dir  Directory path.
 * @return 0 on success, -1 on failure.
 */
int ensure_output_dir(const char *dir);

/**
 * @brief Print a coloured summary of all thread results.
 * @param args   Array of ThreadArgs.
 * @param count  Number of elements in args.
 */
void print_summary(const ThreadArgs *args, int count);

#endif /* SCRAPER_H */
