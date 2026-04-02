# Multi-threaded Web Scraper

A concurrent web scraper written in **C (C11/POSIX)** that uses **POSIX threads (pthreads)** to fetch multiple web pages in parallel and save each page's HTML to a separate output file.

---

## Project Structure

```
Multi_threaded_Web_Scraper/
├── main.c        — Entry point: argument parsing, thread creation, join & summary
├── scraper.c     — Core logic: curl download, file writing, URL loader, helpers
├── scraper.h     — Shared types (ThreadArgs, ResponseBuffer) and prototypes
├── Makefile      — Build system with dependency check, clean, and run targets
├── urls.txt      — Sample list of URLs to scrape (one per line)
└── output/       — Created at runtime; one .txt file per successfully scraped URL
```

---

## Design

### Thread Model

One **pthread** is spawned per URL.  Because every thread owns its own `CURL *` easy handle, there is **no shared mutable state** between threads — no mutexes or semaphores are required.

```
main thread
 ├── Thread 1 → fetch URL[0] → write output/thread_01_….txt
 ├── Thread 2 → fetch URL[1] → write output/thread_02_….txt
 ├── Thread 3 → fetch URL[2] → write output/thread_03_….txt
 └── … (one thread per URL, up to MAX_URLS = 64)
```

After spawning all threads, the main thread calls `pthread_join()` on each, then prints a colour-coded summary.

### Dynamic Response Buffer

Data is accumulated in a heap-grown `ResponseBuffer`.  libcurl calls the `write_callback` function for each chunk it receives; the buffer is `realloc`-ed incrementally, so arbitrarily large pages are handled without truncation.

### Error Handling

| Scenario | Handling |
|---|---|
| `curl_easy_init()` fails | Thread sets `ERR_CURL_INIT`, prints error, exits cleanly |
| Network unreachable / DNS failure | libcurl returns `CURLE_COULDNT_RESOLVE_HOST` etc.; thread logs the curl error string |
| HTTP 4xx / 5xx response | Detected via `CURLINFO_RESPONSE_CODE`; thread logs the status and sets `ERR_HTTP_STATUS` |
| Output file cannot be opened | Thread logs `strerror(errno)` and sets `ERR_FILE_OPEN` |
| Incomplete file write | Detected by comparing `fwrite` return with buffer size; sets `ERR_FILE_WRITE` |
| `pthread_create()` fails | Main marks that thread as failed without crashing |

---

## Dependencies

| Library | Purpose | Install |
|---|---|---|
| **libcurl** | HTTP/HTTPS downloads | `brew install curl` (macOS) / `apt install libcurl4-openssl-dev` (Debian/Ubuntu) |
| **pthreads** | POSIX threading | Included with macOS; `-lpthread` on Linux |

---

## Building

```bash
# Check dependencies and compile
make

# Or build + run immediately
make run
```

The binary is produced as `./scraper`.

---

## Usage

```bash
# Use the default url list (urls.txt)
./scraper

# Specify a custom URL file
./scraper my_urls.txt

# Help
./scraper --help
```

### URL file format

```
# Lines starting with '#' are comments — they are ignored.
# Blank lines are also ignored.

https://example.com
https://httpbin.org/html
https://www.iana.org
```

---

## Output

Each thread creates one file in the `output/` directory:

```
output/thread_01_example.com_.txt
output/thread_02_httpbin.org_html.txt
…
```

Every file begins with a metadata header:

```
=== Multi-threaded Web Scraper ===
Thread ID   : 1
URL         : https://example.com
HTTP Status : 200
Fetched At  : Tue Mar 31 18:00:00 2026
Bytes       : 1256
==================================

<!doctype html>
<html>
...
```

---

## Sample Run

```
╔══════════════════════════════════════════════╗
║        Multi-threaded Web Scraper            ║
║        pthreads + libcurl  —  C11/POSIX      ║
╚══════════════════════════════════════════════╝

[Loader] 7 URL(s) loaded from 'urls.txt'
[Setup]  Created output directory: output
[Main]   Spawning 7 thread(s)…

[Thread 1] Starting → https://example.com
[Thread 2] Starting → https://httpbin.org/html
…
[Thread 1] OK — 1256 bytes saved → output/thread_01_example.com_.txt
[Thread 6] WARNING: HTTP 404 for https://httpbin.org/status/404
[Thread 7] ERROR: curl_easy_perform() → Could not resolve host

╔══════════════════════════════════════════════════════════╗
║               SCRAPING SESSION SUMMARY                  ║
╚══════════════════════════════════════════════════════════╝

  Thread    Result  URL
  --------  ------  --------------------------------------------
  Thread 01   OK      https://example.com
  Thread 02   OK      https://httpbin.org/html
  Thread 03   OK      https://httpbin.org/get
  Thread 04   OK      https://www.iana.org/domains/reserved
  Thread 05   OK      https://httpbin.org/status/200
  Thread 06   EHTTP   https://httpbin.org/status/404
  Thread 07   EFETCH  https://this-url-does-not-exist-at-all-xyz…

  Total: 7  |  Success: 5  |  Failed: 2
```

---

## Extending the Scraper

- **Rate limiting**: Add `sleep()` before `curl_easy_perform()` to slow threads.
- **Thread pooling**: Use a semaphore to cap the number of concurrent threads for very large URL lists.
- **JSON/CSV output**: Modify `scrape_url()` to parse and extract specific fields.
- **Proxy support**: Add `CURLOPT_PROXY` to the curl configuration block.
