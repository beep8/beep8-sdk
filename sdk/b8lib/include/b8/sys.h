/**
 * @file sys.h
 * @brief System utility functions for the BEEP-8 system.
 * 
 * This file provides various system utility functions and macros for the BEEP-8 system.
 * It includes functions for system halt, reset, outputting strings and numbers, 
 * and handling interrupts.
 * 
 * Functions provided:
 * - `b8SysHalt`: Halt the system
 * - `b8SysReset`: Reset the system
 * - `b8SysPuts`: Output a string
 * - `b8SysPutHex`: Output a hexadecimal number
 * - `b8SysPutNum`: Output a decimal number
 * - `b8SysPutCR`: Output a carriage return
 * - `b8SysGetCpuClock`: Get the CPU clock speed
 * - `b8SysSetupIrqWait`: Set up an IRQ wait handler
 * - `b8SysIrqWait`: Wait for an IRQ
 * 
 * These functions are intended for use under special conditions, such as in the bootloader,
 * operating system, or for handling exceptional halts. They should not be used in regular 
 * application code.
 * 
 */
#pragma once

#ifdef  __cplusplus
extern  "C" {
#endif

#include <b8/type.h>

/**
 * @brief Halt the system.
 * 
 * This function outputs a halt message and then halts the system.
 */
extern void b8SysHalt(void);

/**
 * @brief Reset the system.
 * 
 * This function resets the system by calling the `b8rst` function.
 */
extern void b8SysReset(void);

/**
 * @brief Output a string.
 * 
 * This function outputs the given string to the system console.
 * 
 * @param str The string to output.
 */
extern void b8SysPuts(const char* str);

/**
 * @brief Output a hexadecimal number.
 * 
 * This function outputs the given 32-bit hexadecimal number to the system console.
 * 
 * @param data The hexadecimal number to output.
 */
extern void b8SysPutHex(u32 data);

/**
 * @brief Output a decimal number.
 * 
 * This function outputs the given 32-bit decimal number to the system console.
 * 
 * @param data The decimal number to output.
 */
extern void b8SysPutNum(s32 data);

/**
 * @brief Output a carriage return.
 * 
 * This function outputs a newline character to the system console.
 */
extern void b8SysPutCR(void);

/**
 * @brief Get the CPU clock speed.
 * 
 * This function returns the current CPU clock speed.
 * 
 * @return The CPU clock speed.
 */
extern u32 b8SysGetCpuClock(void);

/**
 * @brief Set up an IRQ wait handler.
 * 
 * This function sets up an IRQ wait handler for the specified IRQ.
 * Each IRQ set up takes one thread slot, a 2 KB stack and one semaphore.
 *
 * B8_IRQ_UNDF and B8_IRQ_DABT cannot be waited on (EINVAL): they are fault
 * exceptions that report and halt the system before anything is dispatched.
 * 
 * @param irq The IRQ number to set up.
 * @return 0 on success; -1 on failure (errno is set, see b8/errno.h).
 */
extern int b8SysSetupIrqWait(u32 irq);

/**
 * @brief Wait for an IRQ.
 *
 * This function waits for the specified IRQ to occur. It does not clear any
 * pending IRQ events that occurred before this call. If you need to discard
 * pending events before waiting, see @see b8SysIrqClearAndWait.
 *
 * Each IRQ occurrence is posted to a per-IRQ semaphore by a helper thread.
 * An occurrence that arrives while that helper is still busy with the
 * previous one is not dropped: the kernel marks it pending and the helper
 * posts it as soon as it gets back to waiting. Occurrences that pile up in
 * that window coalesce into one.
 *
 * @param irq The IRQ number to wait for.
 * @return 0 on success; -1 on failure (errno is set accordingly).
 * @see b8SysIrqClearAndWait
 */
extern int b8SysIrqWait(u32 irq);

/**
 * @brief Clear pending IRQ events and wait for the next occurrence.
 *
 * This function discards every occurrence of the IRQ that has already
 * happened -- the helper thread's sem_post backlog and an occurrence the
 * kernel is still holding as pending for that thread (see b8SysIrqWait()) --
 * in one step, then waits for the next IRQ event. Use this API when you want
 * to ensure that only the next interrupt will cause the wait to return
 * (b8PpuVsyncWait() uses it, so a frame that overran 16.7 ms waits for the
 * next VBLANK instead of returning on the one it missed).
 *
 * An occurrence the helper thread has been woken for but not posted yet (it
 * was preempted in between) is discarded too: the kernel drops that one post.
 *
 * @param irq The IRQ number to clear and wait for.
 * @return 0 on success; -1 on failure (errno is set to EINVAL if irq is invalid).
 * @see b8SysIrqWait
 */
extern int b8SysIrqClearAndWait(u32 irq);

/**
 * @brief Assert macro for system checks.
 * 
 * This macro checks the given expression and if it evaluates to false,
 * it outputs an assertion message and halts the system.
 * 
 * @param expr_ The expression to evaluate.
 * @param comment_ A custom comment to include in the assertion message.
 */
#define B8_SYS_ASSERT(expr_, comment_) \
    do { \
        if (!(expr_)) { \
          b8SysPuts( "[B8_SYS_ASSERT]" );\
          b8SysPuts( comment_ );\
          b8SysPutCR();\
          asm("hlt");\
        } \
    } while(0)

#ifdef  __cplusplus
}
#endif
