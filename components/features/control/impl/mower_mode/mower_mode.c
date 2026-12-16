#include "mower_mode.h"

#define SETPOINT_LIFE_US 500000

static void enter(mower_mode_t *m, mower_mode_kind_t mode, int side)
{
    *m = (mower_mode_t){.mode = mode, .control = side, .test = m->test};
}

mower_mode_result_t mower_mode_obey(mower_mode_t *m, int side, mower_mode_command_t command)
{
    if (command == MOWER_MODE_STOP) {
        if (m->test == MOWER_MODE_TEST) m->test = MOWER_MODE_TEST_STOPPED;
        enter(m, m->mode == MOWER_MODE_FAULT ? MOWER_MODE_FAULT : MOWER_MODE_IDLE, 0);
        return MOWER_MODE_DONE;
    }
    if (command == MOWER_MODE_CLEAR_FAULT) {
        if (m->mode != MOWER_MODE_FAULT) return MOWER_MODE_WRONG_MODE;
        enter(m, MOWER_MODE_IDLE, 0);
        return MOWER_MODE_DONE;
    }
    if (m->control && m->control != side) return MOWER_MODE_NOT_IN_CONTROL;
    if (command == MOWER_MODE_MANUAL_START) {
        if (m->mode != MOWER_MODE_IDLE) return MOWER_MODE_WRONG_MODE;
        if (m->test != MOWER_MODE_NO_TEST) return MOWER_MODE_TEST_RUNS;
        enter(m, MOWER_MODE_MANUAL, side);
        return MOWER_MODE_DONE;
    }
    if (m->mode != MOWER_MODE_MANUAL) return MOWER_MODE_WRONG_MODE;
    if (command == MOWER_MODE_MANUAL_STOP) {
        enter(m, MOWER_MODE_IDLE, 0);
    } else {
        if (command == MOWER_MODE_BLADE_ON && !m->moving) return MOWER_MODE_NO_SETPOINTS;
        m->blade = command == MOWER_MODE_BLADE_ON;
    }
    return MOWER_MODE_DONE;
}

bool mower_mode_steer(mower_mode_t *m, int side, double seq, float forward, float turn, int64_t now_us)
{
    if (m->mode != MOWER_MODE_MANUAL || m->control != side) return false;
    if (m->counting && seq <= m->seq) return false;
    m->counting = m->moving = true;
    m->seq = seq;
    m->forward = forward;
    m->turn = turn;
    m->setpoint_us = now_us;
    return true;
}

bool mower_mode_expire(mower_mode_t *m, int64_t now_us)
{
    if (!m->moving || now_us - m->setpoint_us < SETPOINT_LIFE_US) return false;
    enter(m, m->mode, m->control);
    return true;
}

void mower_mode_fail(mower_mode_t *m) { enter(m, MOWER_MODE_FAULT, 0); }

bool mower_mode_lose(mower_mode_t *m, int side)
{
    if (m->control != side) return false;
    enter(m, MOWER_MODE_IDLE, 0);
    return true;
}

bool mower_mode_lend(mower_mode_t *m)
{
    if (m->test != MOWER_MODE_NO_TEST || m->mode == MOWER_MODE_MANUAL) return false;
    m->test = MOWER_MODE_TEST;
    return true;
}
