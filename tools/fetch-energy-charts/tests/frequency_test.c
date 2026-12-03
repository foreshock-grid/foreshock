#include "frequency.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;

static void expect_str(const char* got, const char* want, const char* name) {
    if (got == NULL || strcmp(got, want) != 0) {
        fprintf(stderr, "FAIL %s: got [%s] want [%s]\n", name, got ? got : "(null)", want);
        ++failures;
    }
}

static void csv_keeps_gaps_as_empty_values(void) {
    frequency f;
    if (!frequency_parse("{\"unix_seconds\":[1.0,2.0],\"data\":[50.01,null]}", &f)) {
        fprintf(stderr, "FAIL parse\n");
        ++failures;
        return;
    }
    char* csv = frequency_to_csv(&f);
    expect_str(csv, "unix_seconds,hz\n1,50.01\n2,\n", "csv_keeps_gaps_as_empty_values");
    free(csv);
    frequency_free(&f);
}

static void numbers_use_shortest_round_trip(void) {
    struct {
        double x;
        const char* want;
    } cases[] = {{1745834400.0, "1745834400"},
                 {50.01, "50.01"},
                 {49.999, "49.999"},
                 {0.1, "0.1"},
                 {-0.0015, "-0.0015"},
                 {1e21, "1000000000000000000000"},
                 {0.30000000000000004, "0.30000000000000004"}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        char out[48];
        format_number(cases[i].x, out, sizeof out);
        expect_str(out, cases[i].want, "numbers_use_shortest_round_trip");
    }
}

static void rejects_malformed_input(void) {
    frequency f;
    const char* bad[] = {"", "[]", "{\"unix_seconds\":\"x\"}", "{\"data\":[\"50\"]}", "{"};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        if (frequency_parse(bad[i], &f)) {
            fprintf(stderr, "FAIL rejects_malformed_input: accepted [%s]\n", bad[i]);
            frequency_free(&f);
            ++failures;
        }
    }
}

int main(void) {
    csv_keeps_gaps_as_empty_values();
    numbers_use_shortest_round_trip();
    rejects_malformed_input();
    return failures == 0 ? 0 : 1;
}
