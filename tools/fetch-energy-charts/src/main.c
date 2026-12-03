#include <curl/curl.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "frequency.h"

static const char API[] = "https://api.energy-charts.info/frequency";
enum { MAX_BODY = 256 * 1024 * 1024, MAX_PATH_LEN = 4096 };

typedef struct {
    char* data;
    size_t len;
    size_t cap;
} buffer;

static size_t on_body(char* chunk, size_t size, size_t count, void* user) {
    buffer* b = user;
    size_t n = size * count;
    if (n > MAX_BODY - b->len) return 0;
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap == 0 ? 65536 : b->cap;
        while (cap < b->len + n + 1) cap *= 2;
        char* grown = realloc(b->data, cap);
        if (grown == NULL) return 0;
        b->data = grown;
        b->cap = cap;
    }
    memcpy(b->data + b->len, chunk, n);
    b->len += n;
    b->data[b->len] = '\0';
    return n;
}

static int make_dirs(const char* path) {
    char tmp[MAX_PATH_LEN];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof tmp) return -1;
    memcpy(tmp, path, len + 1);
    for (size_t i = 1; i <= len; ++i) {
        if (tmp[i] == '/' || tmp[i] == '\0') {
            char saved = tmp[i];
            tmp[i] = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
            tmp[i] = saved;
        }
    }
    return 0;
}

static int write_file(const char* path, const char* data, size_t len) {
    FILE* f = fopen(path, "wb");
    if (f == NULL) return -1;
    size_t written = fwrite(data, 1, len, f);
    int closed = fclose(f);
    return (written == len && closed == 0) ? 0 : -1;
}

static void usage(FILE* out) {
    fprintf(out,
            "Usage: fetch-energy-charts [--region <REGION>] [--start <START>] [--end <END>] "
            "[--out <OUT>]\n");
}

static int fail(const char* what) {
    fprintf(stderr, "Error: %s\n", what);
    return 1;
}

static int fetch(const char* region, const char* start, const char* end, buffer* body) {
    CURL* curl = curl_easy_init();
    if (curl == NULL) return fail("curl init failed");
    char* r = curl_easy_escape(curl, region, 0);
    char* s = curl_easy_escape(curl, start, 0);
    char* e = curl_easy_escape(curl, end, 0);
    char url[MAX_PATH_LEN];
    int n = (r && s && e) ? snprintf(url, sizeof url, "%s?region=%s&start=%s&end=%s", API, r, s, e)
                          : -1;
    curl_free(r);
    curl_free(s);
    curl_free(e);
    if (n < 0 || (size_t)n >= sizeof url) {
        curl_easy_cleanup(curl);
        return fail("request URL too long");
    }
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 120L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, on_body);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, body);
    CURLcode rc = curl_easy_perform(curl);
    curl_easy_cleanup(curl);
    if (rc != CURLE_OK) {
        fprintf(stderr, "Error: request to Energy-Charts failed: %s\n", curl_easy_strerror(rc));
        return 1;
    }
    if (body->data == NULL) return fail("empty response");
    return 0;
}

int main(int argc, char** argv) {
    const char* region = "DE-Freiburg";
    const char* start = "2025-04-28T10:00Z";
    const char* end = "2025-04-28T10:40Z";
    const char* out = "data/raw/energy-charts";
    for (int i = 1; i < argc; ++i) {
        const char** target = NULL;
        if (strcmp(argv[i], "--region") == 0) target = &region;
        if (strcmp(argv[i], "--start") == 0) target = &start;
        if (strcmp(argv[i], "--end") == 0) target = &end;
        if (strcmp(argv[i], "--out") == 0) target = &out;
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage(stdout);
            return 0;
        }
        if (target == NULL || i + 1 >= argc) {
            usage(stderr);
            return 2;
        }
        *target = argv[++i];
    }

    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return fail("curl init failed");
    buffer body = {0};
    int status = fetch(region, start, end, &body);
    curl_global_cleanup();
    if (status != 0) {
        free(body.data);
        return status;
    }

    frequency freq;
    if (!frequency_parse(body.data, &freq)) {
        free(body.data);
        return fail("unexpected response format");
    }

    char stem[MAX_PATH_LEN];
    int n = snprintf(stem, sizeof stem, "freq_%s_%s_%s", region, start, end);
    char json_path[MAX_PATH_LEN];
    char csv_path[MAX_PATH_LEN];
    char* csv = NULL;
    if (n < 0 || (size_t)n >= sizeof stem) {
        status = fail("output name too long");
        goto done;
    }
    size_t k = 0;
    for (size_t i = 0; stem[i] != '\0'; ++i) {
        if (stem[i] != ':') stem[k++] = stem[i];
    }
    stem[k] = '\0';
    int jn = snprintf(json_path, sizeof json_path, "%s/%s.json", out, stem);
    int cn = snprintf(csv_path, sizeof csv_path, "%s/%s.csv", out, stem);
    if (jn < 0 || cn < 0 || (size_t)jn >= sizeof json_path || (size_t)cn >= sizeof csv_path) {
        status = fail("output path too long");
        goto done;
    }
    csv = frequency_to_csv(&freq);
    if (csv == NULL) {
        status = fail("out of memory");
        goto done;
    }
    if (make_dirs(out) != 0 || write_file(json_path, body.data, body.len) != 0 ||
        write_file(csv_path, csv, strlen(csv)) != 0) {
        fprintf(stderr, "Error: cannot write to %s: %s\n", out, strerror(errno));
        status = 1;
        goto done;
    }

    char step[48] = "None";
    if (freq.seconds_len >= 2) {
        char v[40];
        format_number(freq.unix_seconds[1] - freq.unix_seconds[0], v, sizeof v);
        snprintf(step, sizeof step, "Some(%s%s)", v, strpbrk(v, ".eEni") == NULL ? ".0" : "");
    }
    printf("%zu samples, step %s s -> %s\n", freq.seconds_len, step, csv_path);
    printf("source: %s?region=%s&start=%s&end=%s\n", API, region, start, end);

done:
    free(csv);
    frequency_free(&freq);
    free(body.data);
    return status;
}
