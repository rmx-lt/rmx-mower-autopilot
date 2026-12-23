#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { MOWER_MODE_IDLE, MOWER_MODE_MANUAL, MOWER_MODE_FAULT } mower_mode_kind_t;

typedef enum {
    MOWER_MODE_STOP,
    MOWER_MODE_MANUAL_START,
    MOWER_MODE_MANUAL_STOP,
    MOWER_MODE_BLADE_ON,
    MOWER_MODE_BLADE_OFF,
    MOWER_MODE_CLEAR_FAULT
} mower_mode_command_t;

typedef enum {
    MOWER_MODE_DONE,
    MOWER_MODE_WRONG_MODE,
    MOWER_MODE_NOT_IN_CONTROL,
    MOWER_MODE_TEST_RUNS,
    MOWER_MODE_NO_SETPOINTS /* the blade runs only while setpoints arrive */
} mower_mode_result_t;

typedef enum { MOWER_MODE_NO_TEST, MOWER_MODE_TEST, MOWER_MODE_TEST_STOPPED } mower_mode_test_t;

/* Start with all zero. Side 0 is nobody. */
typedef struct {
    mower_mode_kind_t mode;
    mower_mode_test_t test; /* over USB */
    int control;            /* the side that drives */
    bool blade;
    bool moving;            /* setpoints arrive */
    float forward, turn;
    bool counting;          /* seq is the last applied one */
    double seq;
    int64_t setpoint_us;
} mower_mode_t;

/* DONE, NOT_IN_CONTROL or WRONG_MODE. modes: a bit for each mode that is good.
 * without_control: the side does not matter */
mower_mode_result_t mower_mode_allows(const mower_mode_t *m, int side, unsigned modes, bool without_control);

/* The caller checks first that the mode allows the command, and that the cause of a fault is gone. */
mower_mode_result_t mower_mode_obey(mower_mode_t *m, int side, mower_mode_command_t command);

/* Call mower_mode_expire first. False if the setpoint is dropped. */
bool mower_mode_steer(mower_mode_t *m, int side, double seq, float forward, float turn, int64_t now_us);

/* True once when the setpoints stopped. */
bool mower_mode_expire(mower_mode_t *m, int64_t now_us);

void mower_mode_fail(mower_mode_t *m);

/* The connection of this side ended. True if it was in control. keep: it still is, and only the movement ends */
bool mower_mode_lose(mower_mode_t *m, int side, bool keep);

bool mower_mode_lend(mower_mode_t *m);

#ifdef __cplusplus
}
#endif
