/**
 * @file dwt.h
 * @brief Data Watchpoint and Trace Unit (DWT) definitions.
 * 
 * This file contains definitions for the Data Watchpoint and Trace Unit (DWT) in an ARM architecture.
 * The DWT is a feature of ARM processors that provides watchpoint and trace functionalities for debugging.
 * 
 * For more detailed information, please refer to the BEEP-8 data sheet.
 */
#pragma once
#include <b8/type.h>

#define B8_DWT_ADDR     (0xffff1000)
#define B8_DWT_CTRL     _B8_REG(B8_DWT_ADDR + 0x00)
// Free-running 32-bit CPU cycle counter: zeroed once at boot, then only read.
// b8os builds CLOCK_MONOTONIC from it (wrap-aware deltas), so apps may take
// (u32)(B8_DWT_CYCCNT - start) deltas but must never write it.
#define B8_DWT_CYCCNT   _B8_REG(B8_DWT_ADDR + 0x04)
