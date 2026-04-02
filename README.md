# Multi-threaded Web Scraper

This C program is web scraper that achives concurrency utilizing **pthreads** and **libcurl**. It fetches a list of URLs and saves the HTML content it retreived to local files.

## Dependencies
- **libcurl**: `brew install curl` (macOS) or `apt install libcurl4-openssl-dev` (Linux)
- **pthreads**: Included in most POSIX systems such as macOS and Linux.

## Build and Run

1.  **Build**:
    ```bash
    make
    ```
2.  **Run**:
    ```bash
    ./scraper urls.txt
    ```

## Project Structure
- `main.c`: Thread management and UI(in the terminal).
- `scraper.c`: Core logic of HTTP transfers and file writing.
- `urls.txt`: the default list of URLs to fetch from.
- `output/`: Directory where the fetched HTML content is saved.
