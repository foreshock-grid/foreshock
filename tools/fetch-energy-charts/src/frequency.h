#ifndef FORESHOCK_FREQUENCY_H
#define FORESHOCK_FREQUENCY_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    double value;
    bool present;
} sample;

typedef struct {
    double* unix_seconds;
    sample* data;
    size_t seconds_len;
    size_t data_len;
} frequency;

void format_number(double x, char* out, size_t cap);
bool frequency_parse(const char* json, frequency* f);
void frequency_free(frequency* f);
char* frequency_to_csv(const frequency* f);

#endif
