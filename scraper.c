/**
 * scraper.c
 * ---------
 * Core implementation of the multi-threaded web scraper.
 *
 * Each thread independently:
 *   1. Initialises its own libcurl easy handle (no shared state → no locks).
 *   2. Downloads the full HTTP response into a heap-grown ResponseBuffer.
 *   3. Writes the buffer to  output/thread_<id>_<sanitised-url>.txt
 *   4. Reports its exit status back through ThreadArgs.result.
 *
 * Design note:
 *   libcurl easy handles are NOT thread-safe when shared; by creating one
 *   handle per thread we avoid all data races without any mutex.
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
#include <sys/stat.h>   /* mkdir */
#include <errno.h>
#include <time.h>

/* ─── ANSI colour helpers (terminal only) ───────────────────────────────── */
#define COL_RESET   "\033[0m"
#define COL_GREEN   "\033[32m"
#define COL_RED     "\033[31m"
#define COL_YELLOW  "\033[33m"
#define COL_CYAN    "\033[36m"
#define COL_BOLD    "\033[1m"

/* ─── libcurl write callback ────────────────────────────────────────────── */

/**
 * @brief Called by libcurl whenever a chunk of response data arrives.
 *
 * Grows the ResponseBuffer dynamically.  If realloc() fails we return 0,
 * which makes libcurl abort the transfer with CURLE_WRITE_ERROR.
 *
 * @param ptr      Pointer to incoming data chunk (NOT null-terminated).
 * @param size     Always 1 (libcurl convention).
 * @param nmemb    Number of bytes in this chunk.
 * @param userdata Pointer to the ResponseBuffer for this thread.
 * @return Number of bytes handled; returning < nmemb signals an error.
 */
static size_t write_callback(void *ptr, size_t size, size_t nmemb,
                              void *userdata)
{
    size_t incoming  = size * nmemb;
    ResponseBuffer *buf = (ResponseBuffer *)userdata;

    /* Grow buffer to fit the new chunk plus a null terminator */
    char *tmp = realloc(buf->data, buf->size + incoming + 1);
    if (!tmp) {
        fprintf(stderr, "[ERROR] write_callback: realloc failed\n");
        return 0;   /* Signal error to libcurl */
    }

    buf->data = tmp;
    memcpy(buf->data + buf->size, ptr, incoming);
    buf->size              += incoming;
    buf->data[buf->size]    = '\0';   /* Keep buffer null-terminated */

    return incoming;
}

/* ─── URL → filename sanitisation ──────────────────────────────────────── */

/**
 * @brief Convert a URL into a filesystem-safe string (max 64 chars).
 *
 * Replaces every character that is not alphanumeric, '-', or '_' with '_',
 * then truncates to avoid overly long filenames.
 *
 * @param url  Source URL string.
 * @param out  Output buffer (caller-allocated, at least 65 bytes).
 */
static void sanitise_url(const char *url, char *out)
{
    /* Skip the scheme (http:// or https://) if present */
    const char *src = strstr(url, "://");
    src = src ? src + 3 : url;

    size_t i = 0;
    while (*src && i < 64) {
        char c = *src++;
        out[i++] = (c >= 'a' && c <= 'z') ||
                   (c >= 'A' && c <= 'Z') ||
                   (c >= '0' && c <= '9') ||
                   c == '-' || c == '_'   ? c : '_';
    }
    out[i] = '\0';
}

/* ─── Thread entry point ────────────────────────────────────────────────── */

/**
 * @brief Fetch one URL and write its HTML to an output file.
 *
 * This function is the entry point for every worker thread.  It receives a
 * ThreadArgs pointer, initialises its own curl handle, performs the HTTP GET,
 * writes results, and stores an error code (or 0) in args->result.
 *
 * @param arg  Pointer to ThreadArgs (cast required by pthreads API).
 * @return NULL always.
 */
void *scrape_url(void *arg)
{
    ThreadArgs     *args = (ThreadArgs *)arg;
    ResponseBuffer  buf  = { NULL, 0 };
    args->result         = 0;   /* Assume success until proven otherwise */

    printf(COL_CYAN "[Thread %d]" COL_RESET " Starting → %s\n",
           args->thread_id, args->url);

    /* ── 1. Initialise a thread-local curl handle ── */
    CURL *curl = curl_easy_init();
    if (!curl) {
        fprintf(stderr,
                COL_RED "[Thread %d] ERROR:" COL_RESET
                " curl_easy_init() failed\n", args->thread_id);
        args->result = ERR_CURL_INIT;
        return NULL;
    }

    /* ── 2. Configure the request ── */
    curl_easy_setopt(curl, CURLOPT_URL,           args->url);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA,     &buf);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);   /* Follow redirects  */
    curl_easy_setopt(curl, CURLOPT_TIMEOUT,        30L);  /* Hard 30-s timeout */
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);  /* Connection limit  */
    /* Identify ourselves politely */
    curl_easy_setopt(curl, CURLOPT_USERAGENT,
                     "MultiThreadedScraper/1.0 (pthreads+libcurl)");

    /* ── 3. Perform the HTTP GET ── */
    CURLcode res = curl_easy_perform(curl);
    if (res != CURLE_OK) {
        fprintf(stderr,
                COL_RED "[Thread %d] ERROR:" COL_RESET
                " curl_easy_perform() → %s\n",
                args->thread_id, curl_easy_strerror(res));
        curl_easy_cleanup(curl);
        free(buf.data);
        args->result = ERR_CURL_FETCH;
        return NULL;
    }

    /* ── 4. Check the HTTP status code ── */
    long http_status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_status);
    curl_easy_cleanup(curl);

    if (http_status >= 400) {
        fprintf(stderr,
                COL_YELLOW "[Thread %d] WARNING:" COL_RESET
                " HTTP %ld for %s\n",
                args->thread_id, http_status, args->url);
        free(buf.data);
        args->result = ERR_HTTP_STATUS;
        return NULL;
    }

    /* ── 5. Build the output filename ── */
    char safe_name[65];
    sanitise_url(args->url, safe_name);

    char filepath[512];
    snprintf(filepath, sizeof(filepath),
             "%s/thread_%02d_%s.txt",
             OUTPUT_DIR, args->thread_id, safe_name);

    /* ── 6. Write the content to file ── */
    FILE *fp = fopen(filepath, "w");
    if (!fp) {
        fprintf(stderr,
                COL_RED "[Thread %d] ERROR:" COL_RESET
                " Cannot open output file '%s': %s\n",
                args->thread_id, filepath, strerror(errno));
        free(buf.data);
        args->result = ERR_FILE_OPEN;
        return NULL;
    }

    /* Write a metadata header first */
    time_t now = time(NULL);
    fprintf(fp, "=== Multi-threaded Web Scraper ===\n");
    fprintf(fp, "Thread ID   : %d\n",   args->thread_id);
    fprintf(fp, "URL         : %s\n",   args->url);
    fprintf(fp, "HTTP Status : %ld\n",  http_status);
    fprintf(fp, "Fetched At  : %s",     ctime(&now));
    fprintf(fp, "Bytes       : %zu\n",  buf.size);
    fprintf(fp, "==================================\n\n");

    size_t written = fwrite(buf.data, 1, buf.size, fp);
    fclose(fp);
    free(buf.data);

    if (written < buf.size) {
        fprintf(stderr,
                COL_RED "[Thread %d] ERROR:" COL_RESET
                " Incomplete write to '%s'\n",
                args->thread_id, filepath);
        args->result = ERR_FILE_WRITE;
        return NULL;
    }

    printf(COL_GREEN "[Thread %d] OK" COL_RESET
           " — %zu bytes saved → %s\n",
           args->thread_id, buf.size, filepath);

    return NULL;
}

/* ─── URL file loader ───────────────────────────────────────────────────── */

/**
 * @brief Read URLs from a plain-text file, one per line.
 *
 * Lines starting with '#' or that are blank are silently skipped.
 * At most MAX_URLS URLs are loaded; extras are logged and discarded.
 *
 * @param filename  Path to the URL list file.
 * @param urls      2-D array [MAX_URLS][MAX_URL_LENGTH] to fill.
 * @param count     Set to the number of URLs loaded.
 * @return 0 on success, -1 if the file cannot be opened.
 */
int load_urls(const char *filename, char urls[][MAX_URL_LENGTH], int *count)
{
    *count = 0;

    FILE *fp = fopen(filename, "r");
    if (!fp) {
        fprintf(stderr,
                COL_RED "ERROR:" COL_RESET
                " Cannot open URL file '%s': %s\n",
                filename, strerror(errno));
        return -1;
    }

    char line[MAX_URL_LENGTH];
    while (fgets(line, sizeof(line), fp)) {
        /* Strip trailing newline / carriage-return */
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';

        /* Skip blank lines and comments */
        if (len == 0 || line[0] == '#') continue;

        if (*count >= MAX_URLS) {
            fprintf(stderr,
                    COL_YELLOW "WARNING:" COL_RESET
                    " URL limit (%d) reached; skipping '%s'\n",
                    MAX_URLS, line);
            continue;
        }

        strncpy(urls[*count], line, MAX_URL_LENGTH - 1);
        urls[*count][MAX_URL_LENGTH - 1] = '\0';
        (*count)++;
    }

    fclose(fp);
    printf("[Loader] %d URL(s) loaded from '%s'\n", *count, filename);
    return 0;
}

/* ─── Output directory helper ───────────────────────────────────────────── */

/**
 * @brief Create the output directory if it does not already exist.
 *
 * Uses mode 0755, which gives the owner full access and others read+execute.
 *
 * @param dir  Path to the directory.
 * @return 0 on success (including "already exists"), -1 on error.
 */
int ensure_output_dir(const char *dir)
{
    struct stat st;
    if (stat(dir, &st) == 0) {
        if (S_ISDIR(st.st_mode)) return 0;   /* Already a directory — fine */
        fprintf(stderr,
                COL_RED "ERROR:" COL_RESET
                " '%s' exists but is not a directory\n", dir);
        return -1;
    }

    /* Directory does not exist — create it */
    if (mkdir(dir, 0755) != 0 && errno != EEXIST) {
        fprintf(stderr,
                COL_RED "ERROR:" COL_RESET
                " mkdir('%s') failed: %s\n", dir, strerror(errno));
        return -1;
    }

    printf("[Setup] Created output directory: %s\n", dir);
    return 0;
}

/* ─── Summary printer ───────────────────────────────────────────────────── */

/**
 * @brief Print a formatted summary table of all thread outcomes.
 *
 * @param args   Array of ThreadArgs structs.
 * @param count  Length of the array.
 */
void print_summary(const ThreadArgs *args, int count)
{
    int successes = 0, failures = 0;

    printf("\n" COL_BOLD
           "╔══════════════════════════════════════════════════════════╗\n"
           "║               SCRAPING SESSION SUMMARY                  ║\n"
           "╚══════════════════════════════════════════════════════════╝"
           COL_RESET "\n\n");

    printf("  %-8s  %-6s  %s\n", "Thread", "Result", "URL");
    printf("  %-8s  %-6s  %s\n",
           "--------", "------", "--------------------------------------------");

    for (int i = 0; i < count; i++) {
        const char *status_str;
        const char *color;

        switch (args[i].result) {
            case 0:              status_str = "OK";      color = COL_GREEN;  successes++; break;
            case ERR_CURL_INIT:  status_str = "EINIT";   color = COL_RED;    failures++;  break;
            case ERR_CURL_FETCH: status_str = "EFETCH";  color = COL_RED;    failures++;  break;
            case ERR_HTTP_STATUS:status_str = "EHTTP";   color = COL_YELLOW; failures++;  break;
            case ERR_FILE_OPEN:  status_str = "EFILE";   color = COL_RED;    failures++;  break;
            case ERR_FILE_WRITE: status_str = "EWRITE";  color = COL_RED;    failures++;  break;
            default:             status_str = "EUNK";    color = COL_RED;    failures++;  break;
        }

        /* Truncate long URLs for display */
        char short_url[50];
        strncpy(short_url, args[i].url, 49);
        short_url[49] = '\0';
        if (strlen(args[i].url) > 49)
            strcpy(short_url + 46, "...");

        printf("  Thread %02d   %s%-6s%s  %s\n",
               args[i].thread_id, color, status_str, COL_RESET, short_url);
    }

    printf("\n  Total: %d  |  " COL_GREEN "Success: %d" COL_RESET
           "  |  " COL_RED "Failed: %d" COL_RESET "\n\n",
           count, successes, failures);
}
