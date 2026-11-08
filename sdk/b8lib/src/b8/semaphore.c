#include <b8/semaphore.h>
#include <b8/os.h>
#include <b8/errno.h>
#include <sys/errno.h>

/*
  POSIX convention for every sem_*(): 0 on success, -1 on failure with errno
  set. The kernel has already written errno (bridge->errcode) when the call
  failed, so the shims only translate the per-call result.
*/
static  int _sem_ret( const b8OsBridgeUsr2Svc* bridge ){
  return ( bridge->result < 0 ) ? -1 : 0;
}

static  int _sem_einval(void){
  set_errno( EINVAL );
  return -1;
}

int  sem_init(sem_t* sem,int pshared, unsigned int value){
  if( !sem ) return _sem_einval();
  b8OsBridgeUsr2Svc* bridge = b8OsSysCall(
    B8_OS_SYSCALL_SEM_INIT,
    pshared,
    value,
    0,0,0,0
  );
  sem->sid = ( bridge->result < 0 ) ? B8_OS_INVALID_SID : bridge->ret_sid;
  return _sem_ret( bridge );
}

int  sem_wait(sem_t* sem){
  if( !sem ) return _sem_einval();
  b8OsBridgeUsr2Svc* bridge = b8OsSysCall(
    B8_OS_SYSCALL_SEM_WAIT,
    sem->sid,
    B8_OS_SEM_WAIT,
    0,0,0,0
  );
  return _sem_ret( bridge );
}

int sem_trywait(sem_t* sem){
  if( !sem ) return _sem_einval();
  b8OsBridgeUsr2Svc* bridge = b8OsSysCall(
    B8_OS_SYSCALL_SEM_WAIT,
    sem->sid,
    B8_OS_SEM_TRYWAIT,
    0,0,0,0
  );
  return _sem_ret( bridge );
}

int  sem_timedwait(sem_t* sem, const struct timespec* __abstime){
  if( !sem || !__abstime ) return _sem_einval();
  b8OsBridgeUsr2Svc* bridge = b8OsSysCall(
    B8_OS_SYSCALL_SEM_WAIT,
    sem->sid,
    B8_OS_SEM_TIMEDWAIT,
    __abstime->tv_sec,
    __abstime->tv_nsec,
    0,0
  );
  return _sem_ret( bridge );
}

int  sem_post(sem_t* sem){
  if( !sem ) return _sem_einval();
  b8OsBridgeUsr2Svc* bridge = b8OsSysCall( B8_OS_SYSCALL_SEM_POST, sem->sid, 0,0,0,0,0);
  return _sem_ret( bridge );
}

int sem_getvalue(sem_t* sem, int* sval){
  if( !sem || !sval ) return _sem_einval();
  b8OsBridgeUsr2Svc* bridge = b8OsSysCall( B8_OS_SYSCALL_SEM_GETVALUE, sem->sid,0,0,0,0,0);
  if( bridge->result < 0 ) return -1;
  *sval = bridge->ret_semcount;
  return 0;
}

// Named semaphores are not supported.
sem_t*  sem_open(const char* name, int __oflag, ...){
  (void)name;
  (void)__oflag;
  return  SEM_FAILED;
}

// Frees the semaphore's kernel slot for a later sem_init(). Fails with
// EBUSY (and destroys nothing) while a thread is blocked on it.
int sem_destroy(sem_t* sem){
  if( !sem ) return _sem_einval();
  b8OsBridgeUsr2Svc* bridge = b8OsSysCall( B8_OS_SYSCALL_SEM_DESTROY, sem->sid, 0,0,0,0,0);
  if( bridge->result < 0 ) return -1;
  sem->sid = B8_OS_INVALID_SID;
  return 0;
}

int sem_close (sem_t* sem){
  (void)sem;
  set_errno( ENOSYS );
  return  -1;
}

int sem_unlink(const char *name){
  (void)name;
  set_errno( ENOSYS );
  return  -1;
}
