/**
 * @file pthread.h
 * @brief Header file for POSIX thread (pthread) functions.
 *
 * This header file provides the declarations for various POSIX thread (pthread) functions.
 * It includes functions for creating and managing threads, setting and getting thread attributes,
 * and handling thread scheduling and synchronization. The functionality of these functions
 * varies based on the specific OS environment.
 *
 * - The following functions are fully supported and work correctly in this BEEP-8 environment:
 *   - pthread_create
 *   - pthread_yield
 *   - pthread_self
 *   - pthread_attr_init
 *   - pthread_attr_destroy
 *   - pthread_attr_setstacksize
 *   - pthread_attr_getstacksize
 *   - pthread_attr_setstack
 *   - pthread_attr_getstack
 *   - pthread_attr_getdetachstate
 *   - pthread_attr_setdetachstate
 *
 * Return values follow POSIX: every function that returns int returns 0 on success
 * or the (positive) error number itself on failure, e.g. EINVAL or EAGAIN.
 * pthread_* do not report failure through a -1 return. (sem_* in semaphore.h,
 * by contrast, return -1 and set errno -- also as POSIX specifies.)
 *
 * - The following functions are not supported in this OS environment and always return ENOSYS:
 *   - pthread_getschedparam
 *   - pthread_setschedparam
 *   - pthread_detach
 *   - pthread_join
 *   - pthread_cancel
 *   - pthread_setcanceltype
 *   - pthread_testcancel
 *
 * - The following functions can be called and will set attributes, but the actual scheduling
 *   policy or affinity settings are ignored in this BEEP-8 environment, making them effectively unsupported:
 *   - pthread_attr_setschedpolicy
 *   - pthread_attr_getschedpolicy
 *   - pthread_attr_setschedparam
 *   - pthread_attr_getschedparam
 *   - pthread_attr_setinheritsched
 *   - pthread_attr_getinheritsched
 *   - pthread_attr_setaffinity_np
 *   - pthread_attr_getaffinity_np
 *
 * Resource limits:
 *   - At most 32 threads can exist at the same time (TCB slots).
 *     The system itself takes several: the idle thread, the main thread, the
 *     touch-input (HIF) receiver and one helper per IRQ set up with
 *     b8SysSetupIrqWait() (always UNDF and VBLK; APUS when sound.h /
 *     b8ApuReset() is used, one per b8TmrSetup() channel), plus the sound.h
 *     sequencer thread. Expect roughly 25 slots left for the app.
 *   - Thread stacks come from a fixed 64 KB pool (allocated in 8-byte steps):
 *     main thread 8 KB, HIF receiver 4 KB, each IRQ helper 2 KB, and
 *     pthread_attr_init()'s default 1 KB (0x400) per app thread. A stack
 *     passed in with pthread_attr_setstack() does not use the pool.
 *   - A thread that finishes -- its start routine returns, or it calls
 *     pthread_exit() -- is reclaimed at once: its slot is free for the next
 *     pthread_create() and a pool stack goes back to the pool, where the next
 *     thread asking for that size (or less) reuses it. So a short-lived worker
 *     can be started and finished over and over (e.g. one per frame).
 *     pthread_join(), pthread_detach() and pthread_cancel() are not
 *     implemented (ENOSYS): every thread behaves as detached, so hand any
 *     result back through memory + a semaphore, and don't keep using a
 *     pthread_t after its thread has finished.
 *   - A pthread_t is (generation << 8) | slot: an 8-bit TCB slot index and a
 *     24-bit generation that advances on every pthread_create() and is never
 *     0 (so a pthread_t is never 0). A stale pthread_t of a finished thread
 *     therefore can't match the thread that reuses its slot until 2^24
 *     (~16.7 million) further threads have been created -- about 77 hours at
 *     one thread per frame. Still, don't keep a pthread_t past its thread.
 *   - Recycled pool blocks are not merged or split, so mixing many stack
 *     sizes can still exhaust the pool; prefer one or two sizes.
 *   - When a limit is hit pthread_create() returns EAGAIN (no free slot) or
 *     ENOMEM (stack pool exhausted).
 *   The same applies to semaphores: sem_destroy() frees one (see
 *   b8/semaphore.h).
 *
 * Locks held at exit: when a thread finishes (returns or pthread_exit()),
 * nothing it holds is released -- not a semaphore it sem_wait()ed on and
 * never posted, not an app mutex built on one. There is no owner tracking and no detection: every thread that later waits
 * on that semaphore blocks forever, and nothing reports it. So post/unlock
 * everything before the start routine returns or calls pthread_exit(), on
 * every path, including early error returns.
 *
 * Scheduling: one round robin over every runnable thread, whatever the
 * policy/priority attributes say. pthread_yield(), the 100 Hz timer tick and
 * blocking (sem_wait(), usleep(), ...) all hand the CPU to the runnable
 * thread that has gone longest without it -- a thread just created, one just
 * woken and one that yielded take their turn alike (TODO 137; before, a
 * yield only went to other yielding threads, so a new thread or the helper
 * behind b8PpuVsyncWait() could wait until a tick picked it). pthread_yield()
 * returns at once only when no other thread is runnable. Exceptions, for
 * latency: a thread woken by sem_post() or by its IRQ runs immediately
 * (preempting the poster / the interrupted thread), and so does the first
 * thread whose usleep()/timeout expires at a tick.
 *
 * Turns (TODO 140): the tick ends a turn only after it has lasted half a tick
 * period (5 ms), so a thread given the CPU just before a tick keeps it until
 * the next one -- one pthread_yield() to a newly created thread always lets
 * that thread really run. A thread interrupted by its IRQ thread's wake-up
 * (or by a sleeper woken on a tick that does not end its turn) resumes the
 * same turn as soon as that thread blocks or yields; an IRQ nobody is
 * waiting on does not interrupt it at all. A thread whose sem_post() wakes a
 * waiter is interrupted the same way (TODO 141): the waiter runs at once and,
 * when it blocks or yields, the poster carries on -- the two share the
 * poster's turn, so a post/wait pair can't keep the CPU from other threads.
 *
 * SCHED_IRQ threads: `attr.irq_no` must name an IRQ nobody else waits on.
 * The OS tick channel (`B8_TMR_OS_TICK_CH`, currently TMR3 = `B8_IRQ_TMR3`)
 * drives the b8os scheduler, so a SCHED_IRQ thread on its IRQ always gets
 * EINVAL; apps have TMR0..TMR2 (b8/tmr.h).
 */
#pragma once

#ifdef  __cplusplus
extern  "C" {
#endif

#include <b8/os.h>
#include <b8/type.h>
#include <b8/sched.h>

#undef  pthread_attr_t
#define pthread_attr_t b8_pthread_attr_t

typedef b8OsPid pthread_t;

typedef void *pthread_addr_t;

typedef pthread_addr_t (*pthread_startroutine_t)(pthread_addr_t);
typedef pthread_startroutine_t pthread_func_t;

typedef struct _b8_pthread_attr_t {
  void*   stackaddr;    // Address of memory to be used as stack
  size_t  stacksize;    // Size of the stack allocated for the pthread
  u8      policy;
  u8      detachstate;  // Initialize to the detach state
  s16     priority;     // The actual scheduling policy is ignored and thus effectively unsupported.
  u16     irq_no;
} b8_pthread_attr_t;

#define PTHREAD_STACK_MIN             (0x200)

#undef  PTHREAD_CREATE_JOINABLE
#define PTHREAD_CREATE_JOINABLE       0

#undef  PTHREAD_CREATE_DETACHED
#define PTHREAD_CREATE_DETACHED       1

#define pthread_equal(t1,t2) ((t1) == (t2))

/**
 * @brief Creates a new thread.
 *
 * This function is part of the POSIX standard and is used to create a new thread. It initializes a new thread
 * and makes it executable, running the specified start routine with the given argument.
 * This function works correctly in this OS environment.
 *
 * @param thread A pointer to the thread identifier that will be returned.
 * @param attr A pointer to the thread attributes object that specifies attributes for the new thread.
 *             If NULL, default attributes are used (those set by pthread_attr_init(): a 1 KB
 *             stack from the pool, round-robin scheduling, not bound to an IRQ).
 * @param startroutine The routine that the new thread will execute.
 * @param arg The argument passed to the start routine.
 * @return 0 on success, or a positive error number on failure (EINVAL, EAGAIN = no free
 *         thread slot, ENOMEM = stack pool exhausted). `*thread` is written only on success.
 */
extern int pthread_create(
  pthread_t* thread,
  const pthread_attr_t* attr,
  pthread_startroutine_t startroutine,
  pthread_addr_t arg
);

/**
 * @brief Yields the processor to another thread.
 *
 * This function is part of the POSIX standard and is used to yield the processor from the calling thread to another thread,
 * allowing other threads to run. The caller goes behind every other runnable thread (including ones that have
 * never run yet) and continues once each of them has had a turn; with nothing else runnable it returns at once.
 * See "Scheduling" at the top of this file.
 *
 * @return 0 (it cannot fail).
 */
extern int pthread_yield(void);

/**
 * @brief Returns the thread identifier of the calling thread.
 *
 * This function is part of the POSIX standard and is used to obtain the thread identifier of the calling thread.
 * This function works correctly in this OS environment.
 *
 * @return The thread identifier of the calling thread.
 */
extern pthread_t pthread_self(void);

/**
 * @brief Initializes a thread attributes object.
 *
 * This function is part of the POSIX standard and is used to initialize a thread attributes object with default values.
 * This function works correctly in this OS environment.
 *
 * @param attr A pointer to the thread attributes object to be initialized.
 * @return 0 on success, or an error code on failure.
 */
extern int pthread_attr_init(pthread_attr_t* attr);

/**
 * @brief Destroys a thread attributes object.
 *
 * This function is part of the POSIX standard and is used to destroy a thread attributes object,
 * freeing any resources it may hold. This function works correctly in this OS environment.
 *
 * @param attr A pointer to the thread attributes object to be destroyed.
 * @return 0 on success, or an error code on failure.
 */
extern int pthread_attr_destroy(pthread_attr_t *attr);

/**
 * @brief Sets the stack size attribute in the thread attributes object.
 *
 * This function is part of the POSIX standard and is used to set the stack size attribute
 * in a thread attributes object. This function works correctly in this OS environment.
 *
 * @param attr A pointer to the thread attributes object.
 * @param stacksize The stack size to be set.
 * @return 0 on success, or an error code on failure.
 */
extern int pthread_attr_setstacksize(pthread_attr_t *attr, size_t stacksize);

/**
 * @brief Gets the stack size attribute from the thread attributes object.
 *
 * This function is part of the POSIX standard and is used to retrieve the stack size attribute
 * from a thread attributes object. This function works correctly in this OS environment.
 *
 * @param attr A pointer to the thread attributes object.
 * @param stacksize A pointer to a variable where the stack size will be stored.
 * @return 0 on success, or an error code on failure.
 */
extern int pthread_attr_getstacksize(const pthread_attr_t *attr, size_t *stacksize);

/**
 * @brief Sets the stack address and size attributes in the thread attributes object.
 *
 * This function is part of the POSIX standard and is used to set the stack address and size
 * attributes in a thread attributes object. This function works correctly in this OS environment.
 *
 * As in POSIX, `stackaddr` is the LOWEST address of a buffer of `stacksize` bytes
 * (e.g. `static u8 stk[0x800]; pthread_attr_setstack(&attr, stk, sizeof(stk));`).
 * The thread's stack grows down from `stackaddr + stacksize` (rounded down to 8 bytes);
 * the OS keeps a small per-thread block (b8OsBridgeUsr2Svc) at the very top of it.
 * The buffer must stay valid until the thread has finished (the OS never frees it),
 * so use static storage, not a local array. Such a stack does not consume the 64 KB
 * stack pool.
 *
 * @param attr A pointer to the thread attributes object.
 * @param stackaddr Lowest address of the stack buffer.
 * @param stacksize Size of the stack buffer in bytes (at least PTHREAD_STACK_MIN).
 * @return 0 on success, or an error code on failure.
 */
extern int pthread_attr_setstack(pthread_attr_t *attr, void *stackaddr, long stacksize);

/**
 * @brief Gets the stack address and size attributes from the thread attributes object.
 *
 * This function is part of the POSIX standard and is used to retrieve the stack address and size
 * attributes from a thread attributes object. This function works correctly in this OS environment.
 *
 * @param attr A pointer to the thread attributes object.
 * @param stackaddr A pointer to a variable where the stack address will be stored.
 * @param stacksize A pointer to a variable where the stack size will be stored.
 * @return 0 on success, or an error code on failure.
 */
extern int pthread_attr_getstack(const pthread_attr_t *attr, void **stackaddr, long *stacksize);

/**
 * @brief Gets the detach state attribute from the thread attributes object.
 *
 * This function is part of the POSIX standard and is used to retrieve the detach state attribute
 * from a thread attributes object. This function works correctly in this OS environment.
 *
 * @param attr A pointer to the thread attributes object.
 * @param detachstate A pointer to a variable where the detach state will be stored.
 * @return 0 on success, or an error code on failure.
 */
extern int pthread_attr_getdetachstate(const pthread_attr_t *attr, int *detachstate);

/**
 * @brief Sets the detach state attribute in the thread attributes object.
 *
 * This function is part of the POSIX standard and is used to set the detach state attribute
 * in a thread attributes object. This function works correctly in this OS environment.
 *
 * @param attr A pointer to the thread attributes object.
 * @param detachstate The detach state to be set.
 * @return 0 on success, or an error code on failure.
 */
extern int pthread_attr_setdetachstate(pthread_attr_t *attr, int detachstate);

/**
 * @brief Sets the scheduling parameters in the thread attributes object.
 *
 * This function is part of the POSIX standard and allows setting the scheduling parameters
 * in the thread attributes object. However, in this specific OS environment, while the function
 * can be called and the parameters can be set, the actual scheduling policy is ignored, making
 * it effectively unsupported.
 *
 * @param attr A pointer to the thread attributes object.
 * @param param A pointer to a struct sched_param containing the scheduling parameters.
 * @return 0 indicating success, but note that the scheduling policy is ignored.
 */
extern int pthread_attr_setschedparam(pthread_attr_t *attr, const struct sched_param *param);

/**
 * @brief Retrieves the scheduling parameters from the thread attributes object.
 *
 * This function is part of the POSIX standard and allows retrieving the scheduling parameters
 * from the thread attributes object. However, in this specific OS environment, while the function
 * can be called and the parameters can be retrieved, the actual scheduling policy is ignored, making
 * it effectively unsupported.
 *
 * @param attr A pointer to the thread attributes object.
 * @param param A pointer to a struct sched_param where the scheduling parameters will be stored.
 * @return 0 indicating success, but note that the retrieved scheduling policy is ignored.
 */
extern int pthread_attr_getschedparam(const pthread_attr_t *attr, struct sched_param *param);

/**
 * @brief Retrieves the scheduling policy and parameters of the specified thread.
 *
 * This function is part of the POSIX standard. However, in this specific environment,
 * it is not supported and will always return ENOSYS.
 *
 * @param thread The thread whose scheduling parameters are to be retrieved.
 * @param policy A pointer to an integer where the policy will be stored.
 * @param param A pointer to a struct sched_param where the scheduling parameters will be stored.
 * @return ENOSYS as this function is not supported in this environment.
 */
extern int pthread_getschedparam(pthread_t thread, int* policy, struct sched_param* param);

/**
 * @brief Sets the scheduling policy and parameters of the specified thread.
 *
 * This function is part of the POSIX standard. However, in this specific environment,
 * it is not supported and will always return ENOSYS.
 *
 * @param thread The thread whose scheduling parameters are to be set.
 * @param policy The new scheduling policy.
 * @param param A pointer to a struct sched_param containing the new scheduling parameters.
 * @return ENOSYS as this function is not supported in this environment.
 */
extern int pthread_setschedparam(pthread_t thread, int policy, const struct sched_param* param);

/**
 * @brief Sets the scheduling policy attribute in the thread attributes object.
 *
 * This function is part of the POSIX standard. In this specific environment, while the function can be called and 
 * the policy can be set, the actual scheduling policy is ignored and thus effectively unsupported.
 *
 * @param attr A pointer to the thread attributes object.
 * @param policy The new scheduling policy.
 * @return 0 indicating success, but note that the policy is ignored.
 */
extern int pthread_attr_setschedpolicy(pthread_attr_t *attr, int policy);

/**
 * @brief Retrieves the scheduling policy from the thread attributes object.
 *
 * This function is part of the POSIX standard. In this specific environment, while the function can be called and 
 * the policy can be retrieved, the actual scheduling policy is ignored and thus effectively unsupported.
 *
 * @param attr A pointer to the thread attributes object.
 * @param policy A pointer to an integer where the policy will be stored.
 * @return 0 indicating success, but note that the retrieved policy is ignored in practice.
 */
extern int pthread_attr_getschedpolicy(const pthread_attr_t *attr, int *policy);

/**
 * @brief Terminates the calling thread.
 *
 * This function is part of the POSIX standard and terminates the calling thread; it does
 * not return. The thread's slot (one of 32) and its pool stack are freed at once and can be
 * reused by the next pthread_create(). Returning from the start routine does the same.
 * Locks/semaphores the thread holds are NOT released: any thread waiting on one of them
 * blocks forever, and nothing detects it. Release (sem_post / unlock) everything before
 * calling this. See "Resource limits" and "Locks held at exit" at the top of this file.
 *
 * @param value The exit status of the thread (ignored: pthread_join() is not supported).
 */
extern  void pthread_exit(pthread_addr_t value);

/**
 * @brief Detaches the specified thread.
 *
 * This function is part of the POSIX standard and is used to detach a thread, allowing its resources
 * to be automatically reclaimed upon termination. However, in this OS environment, this function is not supported
 * and always returns ENOSYS.
 *
 * @param thread The thread to be detached.
 * @return ENOSYS indicating that this function is not supported.
 */
extern int pthread_detach(pthread_t thread);

/**
 * @brief Waits for the specified thread to terminate.
 *
 * This function is part of the POSIX standard and is used to wait for a thread to terminate and optionally
 * retrieve its exit status. However, in this OS environment, this function is not supported and always returns ENOSYS.
 *
 * @param thread The thread to wait for.
 * @param value A pointer to a location where the exit status of the thread will be stored.
 * @return ENOSYS indicating that this function is not supported.
 */
extern int pthread_join(pthread_t thread, pthread_addr_t *value);

/**
 * @brief Cancels the specified thread.
 *
 * This function is part of the POSIX standard and is used to request the cancellation of a thread. However, in this OS environment,
 * this function is not supported and always returns ENOSYS.
 *
 * @param thread The thread to be canceled.
 * @return ENOSYS indicating that this function is not supported.
 */
extern int pthread_cancel(pthread_t thread);

/**
 * @brief Sets the cancelability type of the calling thread.
 *
 * This function is part of the POSIX standard and is used to set the cancelability type (deferred or asynchronous) of the calling thread.
 * However, in this OS environment, this function is not supported and always returns ENOSYS.
 *
 * @param type The new cancelability type.
 * @param oldtype A pointer to an integer where the previous cancelability type will be stored.
 * @return ENOSYS indicating that this function is not supported.
 */
extern int pthread_setcanceltype(int type, int *oldtype);

/**
 * @brief Creates a cancellation point in the calling thread.
 *
 * This function is part of the POSIX standard and is used to create a cancellation point in the calling thread,
 * allowing it to be canceled if a cancellation request is pending. However, in this OS environment, this function is not supported
 * and does not perform any action.
 */
extern void pthread_testcancel(void);

/*
Note: The following functions are not supported and are not defined in this environment.
- pthread_attr_setinheritsched
- pthread_attr_getinheritsched
- pthread_attr_setaffinity_np
- pthread_attr_getaffinity_np
- pthread_setaffinity_np
- pthread_getaffinity_np
- pthread_setschedprio
- pthread_setcancelstate(int state, int *oldstate);
*/

#ifdef  __cplusplus
}
#endif
