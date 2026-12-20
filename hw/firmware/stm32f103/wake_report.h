#pragma once
enum { WAKE_NONE, WAKE_ON, WAKE_SWITCH, WAKE_USB };
static struct {
    uint16_t rejected, last_reject;
    uint8_t source, pending;
} wake_report;
