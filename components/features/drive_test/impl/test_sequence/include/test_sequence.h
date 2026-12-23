#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { TEST_STEP_DUTY, TEST_STEP_SPEED } test_step_kind_t;

typedef struct {
    test_step_kind_t kind;
    float a;       /* duty: left %. speed: forward, % of the top speed */
    float b;       /* duty: right %. speed: turn rate, % of the top turn rate */
    float blade;   /* duty: %. speed: RPM */
    uint32_t ms;   /* 0: the setting for the long run */
} test_step_t;

typedef struct {
    const char *name;
    const char *about;
    const test_step_t *steps;
    unsigned count;
} test_sequence_t;

/* NULL after the last one. */
const test_sequence_t *test_sequence_get(unsigned index);

/* mean: speed over the second half of the step, in turns per second. end: speed at its end.
 * target: 0 if the shaft ran by duty. */
bool test_sequence_judge(float duty, float target, float mean, float end);

#ifdef __cplusplus
}
#endif
