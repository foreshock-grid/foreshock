#include "frequency.h"

#include <cjson/cJSON.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void format_number(double x, char* out, size_t cap) {
    char sci[40];
    int precision = 1;
    for (; precision <= 17; ++precision) {
        snprintf(sci, sizeof sci, "%.*e", precision - 1, x);
        if (strtod(sci, NULL) == x) break;
    }
    char digits[24];
    size_t n = 0;
    const char* p = sci;
    bool negative = false;
    if (*p == '-') {
        negative = true;
        ++p;
    }
    for (; *p != 'e' && *p != '\0'; ++p) {
        if (*p >= '0' && *p <= '9' && n < sizeof digits - 1) digits[n++] = *p;
    }
    digits[n] = '\0';
    long exponent = (*p == 'e') ? strtol(p + 1, NULL, 10) : 0;
    while (n > 1 && digits[n - 1] == '0') digits[--n] = '\0';
    size_t len = 0;
    if (negative && len + 1 < cap) out[len++] = '-';
    if (exponent >= (long)n - 1) {
        for (size_t i = 0; i < n && len + 1 < cap; ++i) out[len++] = digits[i];
        for (long i = 0; i < exponent - ((long)n - 1) && len + 1 < cap; ++i) out[len++] = '0';
    } else if (exponent >= 0) {
        for (size_t i = 0; i < n && len + 1 < cap; ++i) {
            out[len++] = digits[i];
            if ((long)i == exponent && i + 1 < n && len + 1 < cap) out[len++] = '.';
        }
    } else {
        if (len + 2 < cap) {
            out[len++] = '0';
            out[len++] = '.';
        }
        for (long i = 0; i < -exponent - 1 && len + 1 < cap; ++i) out[len++] = '0';
        for (size_t i = 0; i < n && len + 1 < cap; ++i) out[len++] = digits[i];
    }
    out[len] = '\0';
}

static bool read_numbers(const cJSON* array, double** out, size_t* len) {
    *out = NULL;
    *len = 0;
    if (array == NULL || cJSON_IsNull(array)) return true;
    if (!cJSON_IsArray(array)) return false;
    size_t count = (size_t)cJSON_GetArraySize(array);
    if (count == 0) return true;
    double* values = calloc(count, sizeof *values);
    if (values == NULL) return false;
    size_t i = 0;
    const cJSON* item = NULL;
    cJSON_ArrayForEach(item, array) {
        if (!cJSON_IsNumber(item)) {
            free(values);
            return false;
        }
        values[i++] = item->valuedouble;
    }
    *out = values;
    *len = count;
    return true;
}

static bool read_samples(const cJSON* array, sample** out, size_t* len) {
    *out = NULL;
    *len = 0;
    if (array == NULL || cJSON_IsNull(array)) return true;
    if (!cJSON_IsArray(array)) return false;
    size_t count = (size_t)cJSON_GetArraySize(array);
    if (count == 0) return true;
    sample* values = calloc(count, sizeof *values);
    if (values == NULL) return false;
    size_t i = 0;
    const cJSON* item = NULL;
    cJSON_ArrayForEach(item, array) {
        if (cJSON_IsNumber(item)) {
            values[i].value = item->valuedouble;
            values[i].present = true;
        } else if (!cJSON_IsNull(item)) {
            free(values);
            return false;
        }
        ++i;
    }
    *out = values;
    *len = count;
    return true;
}

bool frequency_parse(const char* json, frequency* f) {
    memset(f, 0, sizeof *f);
    cJSON* root = cJSON_Parse(json);
    if (root == NULL || !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return false;
    }
    bool ok = read_numbers(cJSON_GetObjectItemCaseSensitive(root, "unix_seconds"), &f->unix_seconds,
                           &f->seconds_len) &&
              read_samples(cJSON_GetObjectItemCaseSensitive(root, "data"), &f->data, &f->data_len);
    cJSON_Delete(root);
    if (!ok) frequency_free(f);
    return ok;
}

void frequency_free(frequency* f) {
    free(f->unix_seconds);
    free(f->data);
    memset(f, 0, sizeof *f);
}

char* frequency_to_csv(const frequency* f) {
    size_t rows = f->seconds_len < f->data_len ? f->seconds_len : f->data_len;
    size_t cap = rows * 64 + 32;
    char* csv = malloc(cap);
    if (csv == NULL) return NULL;
    size_t len = (size_t)snprintf(csv, cap, "unix_seconds,hz\n");
    char t[40];
    char v[40];
    for (size_t i = 0; i < rows; ++i) {
        format_number(f->unix_seconds[i], t, sizeof t);
        if (f->data[i].present) {
            format_number(f->data[i].value, v, sizeof v);
        } else {
            v[0] = '\0';
        }
        len += (size_t)snprintf(csv + len, cap - len, "%s,%s\n", t, v);
    }
    return csv;
}
