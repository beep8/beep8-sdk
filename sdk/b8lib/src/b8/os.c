#include <beep8.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/errno.h>

#define CONFIG_N_MAX_THREAD_POW2      (5)
#define CONFIG_BYTESIZE_OF_HEAP       (8*1024)
#define CONFIG_N_MAX_SEMAPHORE_POW2   (6)
#define CONFIG_BYTESIZE_OF_STACK_IDLE_THREAD  (0x100)
#define CONFIG_BYTESIZE_OF_STACK_MAIN_THREAD  (0x2000)

#define N_MAX_THREAD    (1<<CONFIG_N_MAX_THREAD_POW2)
#define N_MAX_SEMAPHORE (1<<CONFIG_N_MAX_SEMAPHORE_POW2)

// pid layout: 8-bit TCB slot index | 24-bit generation (see _b8OsAllocTcb).
#define PID_SLOT_BITS   (8)
#define PID_SLOT_MASK   ((1u<<PID_SLOT_BITS)-1)
#define PID_GEN_MASK    (0xffffffffu>>PID_SLOT_BITS)
#if N_MAX_THREAD > (1<<PID_SLOT_BITS)
#error N_MAX_THREAD does not fit in the pid slot field.
#endif
// sid layout: 14-bit semaphore slot index | 18-bit generation (see _b8OsAllocSemaphore).
#define SID_SLOT_BITS   (14)
#define SID_SLOT_MASK   ((1u<<SID_SLOT_BITS)-1)
#define SID_GEN_MASK    (0xffffffffu>>SID_SLOT_BITS)
#if N_MAX_SEMAPHORE > (1<<SID_SLOT_BITS)
#error N_MAX_SEMAPHORE does not fit in the sid slot field.
#endif

#define B8_OS_BRIDGE_USR2SVC_SIGNATURE  (0xbeafface)

// arm mode
#define USR_MODE  (0x10)
#define IRQ_MODE  (0x12)
#define SVC_MODE  (0x13)

// arm register label
#define REG_0 (0)
#define REG_13SP (13)
#define REG_15PC (15)
#define REG_PSR (16)
#define REG_MAX (17)

typedef u64 b8OsUsec;         // usec

extern  void  _b8OsSvc2Usr(void);
extern  void  _b8OsIrq2Usr(void);
extern  u32   _b8OsGetCPSR(void);
extern  int   _crt_main(void);
static  void _b8OsGiveBridgeToUsrByPid( b8OsPid pid );

#define KPANIC(expr_, comment_) \
  do { \
    if (!(expr_)) { \
      b8SysPuts( "b8os panic:" );\
      b8SysPuts( __FILE__ );\
      b8SysPuts( " (");\
      b8SysPutNum( __LINE__ );\
      b8SysPuts( ") ");\
      b8SysPuts( __func__ );\
      b8SysPuts( "() ");\
      b8SysPuts( comment_ );\
      b8SysPutCR();\
      asm("hlt");\
    } \
  } while(0)

#define KWATCH(x) \
  do { \
    b8SysPuts( "b8os watch:");\
    b8SysPuts( __FILE__ );\
    b8SysPuts( " (");\
    b8SysPutNum( __LINE__ );\
    b8SysPuts( ") ");\
    b8SysPuts( __func__ );\
    b8SysPuts( "() 0x");\
    b8SysPutHex((x)); \
    b8SysPuts( " =" #x); \
    b8SysPutCR(); \
  } while(0)

// USR_MODE or IRQ_MODE or SVC_MODE
static  u32   _b8OsGetCPSRMode(void){
  return  _b8OsGetCPSR()&31;
}

typedef unsigned int  irqstate_t;
static inline irqstate_t _b8OsIrqEnable(void) {
  KPANIC( _b8OsGetCPSRMode() == USR_MODE , "not usr mode" );
  unsigned int flags;
  unsigned int temp;
  __asm__ __volatile__
    (
     "\tmrs    %0, cpsr\n"
     "\tbic    %1, %0, #128\n"
     "\tmsr    cpsr_c, %1"
     : "=r" (flags), "=r" (temp)
     :
     : "memory");
  return flags;
}

static  int _b8OsIrqUnexpectedIsr(int irq, void* arg){
  (void)arg;

  b8SysPuts( "unexpected irq=0x" );
  b8SysPutHex( irq );
  b8SysPutCR();
  b8SysHalt();
  // It won't get here
  return B8_OS_OK;
}

typedef struct _Cast {
  union {
    s32     _s32;
    u32     _u32;
    void*   _p32;
  }data;
} Cast;

static  u32   _b8OsCastPtr(void* ptr ){
  Cast cast;
  cast.data._p32 = ptr;
  return cast.data._u32;
}

static  void* _b8OsCastU32(u32 uptr ){
  Cast cast;
  cast.data._u32 = uptr;
  return cast.data._p32;
}

typedef struct _Node        Node;
typedef struct _List        List;
typedef struct _Tcb         Tcb;
typedef struct _Semaphore   Semaphore;
typedef struct _ReqSchedule ReqSchedule;

typedef enum {
  TS_NOT_YET_INIT,
  TS_READY,
} TcbStatus;

typedef enum {
  TWF_NOTHING,
  TWF_SEMAPHORE,
  TWF_YIELD,      // not a wait: an IRQ thread queued on the READY list whose
                  // turn delivers its pending IRQ (see _b8OsPickNextReady)
  TWF_TIMER,
  TWF_IRQ
} TcbWaitingFor;

struct _Tcb {
  u32       reg[ REG_MAX ];
  b8OsPid   pid;
  void*     (*start_routine)(void*);
  void*     arg;
  void*     stack_addr;
  size_t    stack_size;
  b8OsSid   sid_wait;
  TcbStatus status;
  TcbWaitingFor waiting_for;
  u8        mode_when_saved;  // MODE_SVC or MODE_IRQ
  u8        scheduling_policy;
  u16       irq;
  u8        irq_pending_streak; // IRQ thread: pending IRQs consumed back-to-back (see REQ_SCHEDULE_YIELD)
  u8        irq_delivering;     // IRQ thread: woken for an IRQ, not back in pthread_yield() yet
  u8        turn_interrupted;   // its turn was interrupted (TURN_*); it resumes with turn_used (TODO 140/141)
  u32       turn_used;          // cycles of that turn already used when it was interrupted
  u64       turn_interrupted_at;// _CycCnt then (TURN_SHARED charges the time since to the turn)
  b8OsSid   irq_cancel_sid;     // IRQ thread: swallow its next post to this sid (B8_OS_SYSCALL_IRQ_CLEAR)
  u64       wake_up_cycle;  // TWF_TIMER / sem_timedwait: due when _CycCnt >= this
  void*     stack_pool_top;   // top of the block taken from the stack pool, NULL for a caller-supplied stack
  size_t    stack_pool_bytes; // size of that block (given back to _FreeStacks when the thread exits)
};

struct _Semaphore {
  b8OsSid sid;
  int     semcount;
};

typedef int (*b8IrqHandler)(int irq, void* arg);

typedef struct _b8OsIrqInfo {
  b8IrqHandler  handler;  // Address of the interrupt handler
  void* arg;              // The argument provided to the interrupt handler
} b8OsIrqInfo;

#define REQ_SCHEDULE_NONE                               (0)
#define REQ_SCHEDULE_REGULAR                            (1<<1)
#define REQ_SCHEDULE_SEMAPHORE_WAIT                     (1<<2)
#define REQ_SCHEDULE_AWAKE_THREAD_WAITING_FOR_SEMAPHORE (1<<3)
#define REQ_SCHEDULE_AWAKE_THREAD_WAITING_FOR_IRQ       (1<<4)
#define REQ_SCHEDULE_YIELD                              (1<<5)
#define REQ_SCHEDULE_YIELD_TIME                         (1<<6)
#define REQ_SCHEDULE_EXIT_THREAD                        (1<<7)

struct _ReqSchedule{
  u16       req; // REQ_SCHEDULE_*
  b8OsSid   sid;
  b8OsPid   pid;
  u16       irq;
  b8OsUsec  sleep_time;
};
static  void  ReqScheduleClear(ReqSchedule* rs){
  memset( rs , 0 , sizeof(ReqSchedule));
  rs->req = REQ_SCHEDULE_NONE;
  rs->sid = B8_OS_INVALID_SID;
  rs->pid = B8_OS_INVALID_PID;
  rs->irq = B8_OS_NOT_USING_IRQ;
  rs->sleep_time = 0;
}

static  Tcb*  _b8OsGetCurrentTcb(void);
static  Tcb*  _b8OsGetTcb( b8OsPid pid );
static  int   _b8OsIrqDispatch(int irq, void* arg);
static  void  _b8OsProcessScheduler(ReqSchedule* rs);
static  b8OsBridgeUsr2Svc*  TcbGetBridge( b8OsPid pid );
static  int   _b8OsIrqAttach(int irq,b8IrqHandler isr,void* arg);
static  int   _b8OsIrqAvailableForThread( u32 irq );
static  void  _b8OsGiveBridgeToUsr(void);

static  b8OsIrqInfo _IrqInfo[ B8_IRQ_NUM_OF_INTERRUPTS ];
static  b8OsPid     _IdlePid;
static  b8OsPid     _CurrentPid;
static  uint32_t    _AccThread;
static  uint32_t    _AccSemaphore;
static  Tcb         _TaskControlBlocks[ N_MAX_THREAD ];
static  Semaphore   _Semaphores[ N_MAX_SEMAPHORE ];
static  u8          _MemoryPool[ CONFIG_BYTESIZE_OF_HEAP ];
static  u32         _UpMemoryPool;
static  List*       _ReadyTasksList;
static  List*       _WaitingTasksList;
static  b8OsConfig  _Config;
static  size_t      _UpStackPool;
/*
  Stacks of exited threads. The pool itself is a bump allocator that never
  moves back, so a block a thread gave back is kept on this list (the list
  node lives in the block's own top 8 bytes) and handed out again, best fit
  first, before the bump pointer is advanced.
*/
typedef struct _FreeStack FreeStack;
struct _FreeStack {
  FreeStack*  next;
  size_t      bytes;
};
_Static_assert( sizeof(FreeStack) <= 8 , "FreeStack must fit in the 8-byte stack alignment unit" );
static  FreeStack*  _FreeStacks;
static  u16         _IrqTimer;
static  u16         _IrqDispatched;
// Bit n is set when IRQ n arrived while no thread was blocked waiting for it
// (its IRQ thread was still busy handing the previous one on). The next
// pthread_yield() of that IRQ thread consumes the bit and returns instead of
// blocking, so the interrupt is delivered late rather than lost. Repeated
// arrivals while pending coalesce into one. b8SysIrqClearAndWait() drops the
// bit (B8_OS_SYSCALL_IRQ_CLEAR) so a stale IRQ can't end that wait at once.
static  u32         _IrqPending;
/*
  Turns (TODO 140). The timer tick ends the running thread's turn only once
  that turn has lasted _TurnMinCycles (half a tick period): a thread that got
  the CPU just before the tick keeps it until the next one, so being given a
  turn always means getting to run for a while, not for a few cycles until a
  tick that happened to be due. _TurnStart is when the running thread's turn
  began (set in _b8OsSwitchPidAndBackToUsr() / _b8OsNewTurnForSelf()). A
  thread interrupted by an IRQ thread or by a sleeper woken on a tick that
  does not end its turn keeps, in its own Tcb (turn_interrupted /
  turn_used), how much of the turn it had used, and carries on with the rest
  of it: the time the interrupting thread ran is not charged to it, and
  nested interruptions each keep their own record.
*/
#define OS_TICK_HZ          (100)
// Tcb.turn_interrupted
#define TURN_RUNNING        (0)   // not interrupted
#define TURN_OWN            (1)   // by an IRQ thread / a sleeper: their time is not charged
#define TURN_SHARED         (2)   // by the thread its sem_post() woke: charged (TODO 141)
static  u64         _TurnStart;
static  u32         _TurnMinCycles;
/*
  Time base. There is exactly one clock: _CycCnt, the CPU cycles elapsed
  since boot (accumulated from B8_DWT_CYCCNT at every scheduling event).
  B8_DWT_CYCCNT is free-running and never cleared after boot: each event adds
  the 32-bit wrap-aware delta (u32)(now - _CycLast) and moves _CycLast to
  now, so no cycle is lost however often the scheduler runs (TODO 134; the
  old read-then-zero dropped the cycles between the read and the write at
  every event). The delta between two events must stay below 2^32 cycles
  (~18 min at 4 MHz); the periodic timer tick guarantees that.
    CLOCK_MONOTONIC = _CycCnt + (u32)(B8_DWT_CYCCNT - _CycLast)
    CLOCK_REALTIME  = _UnixEpochTimeMicroseconds + CLOCK_MONOTONIC
  Every deadline (usleep/sleep, sem_timedwait) is converted once, when the
  thread starts waiting, into an absolute _CycCnt value, so the scheduler
  tick only compares integers and clock_gettime(CLOCK_REALTIME) agrees with
  sem_timedwait() to the microsecond.
*/
static  u64         _CycCnt;
static  u32         _CycLast;     // B8_DWT_CYCCNT at the last scheduling event
static  b8OsUsec    _UnixEpochTimeMicroseconds;   // wall-clock time at boot
static  u32         _ClockResolutionNs;
static  u8          _IsRunning = 0;

u32 b8OsUsrContext   [ REG_MAX ];
u32 b8OsSysCallArgs  [ 1+6 ];

static  void  _b8OsSwitchBackToUsr(void){
  switch( _b8OsGetCPSRMode() ){
    case  IRQ_MODE:{
      B8_PIC_EOIR = _IrqDispatched;
      _IrqDispatched = 1023;
      _b8OsIrq2Usr();
    }break;
    case  SVC_MODE:{
      _b8OsSvc2Usr();
    }break;
    default:  KPANIC(0,"unknown mode"); break;
  }
  // It won't get here
}

static  void*   _b8OsKernelMalloc( size_t byte_ ){
  byte_ += 3;
  byte_ -= byte_ & 3;

  u32 up = _UpMemoryPool;
  _UpMemoryPool += byte_;
  KPANIC( _UpMemoryPool <= CONFIG_BYTESIZE_OF_HEAP  , "out of memory" );
  return &_MemoryPool[ up ];
}

// Microseconds -> CPU cycles, split so the multiply can't overflow u64.
static  u64   _b8OsUsecToCycles( b8OsUsec us ){
  const u64 f = _Config.CpuCyclesPerSec;
  return (us / 1000000) * f + ((us % 1000000) * f) / 1000000;
}

/*
  Take a stack from the pool. Returns its TOP (one past the highest byte) and
  the real size of the block in *pbytes (a recycled block can be larger than
  asked for), or NULL when the pool is exhausted.
*/
static  void*   _b8OsStackAlloc( size_t byte_ , size_t* pbytes ){
  byte_ += 7;
  byte_ -= byte_ & 7;

  // Recycle the smallest freed block that is large enough.
  FreeStack** best = NULL;
  for( FreeStack** pp = &_FreeStacks ; *pp ; pp = &(*pp)->next ){
    if( (*pp)->bytes < byte_ ) continue;
    if( best == NULL || (*pp)->bytes < (*best)->bytes ) best = pp;
    if( (*best)->bytes == byte_ ) break;
  }
  if( best ){
    FreeStack* blk = *best;
    *best = blk->next;
    *pbytes = blk->bytes;
    return (u8*)blk + sizeof(FreeStack);
  }

  if( _UpStackPool + byte_ > _Config.StackSize )  return NULL;

  _UpStackPool += byte_;
  *pbytes = byte_;
  return _Config.StackTop + _UpStackPool;
}

// Give a block from _b8OsStackAlloc() back. `top` is what it returned.
static  void    _b8OsStackFree( void* top , size_t bytes ){
  FreeStack* blk = (FreeStack*)((u8*)top - sizeof(FreeStack));
  blk->bytes = bytes;
  blk->next  = _FreeStacks;
  _FreeStacks = blk;
}

struct _Node {
  Node*   _next;
  Node*   _prev;
  b8OsPid pid;
};
static  void  NodeClear(Node* node){
  node->_next = node->_prev = NULL;
  node->pid = B8_OS_INVALID_PID;
}

struct _List {
  u16   _size;
  u16   _maxnum;
  Node* _node_array;
};

static  Node*   ListHead(List* list);
static  Node*   ListEnd(List* list);
static  Node*   ListBegin(List* list);
static  Node*   ListAllocNode(List* list);
static  void    ListPushBack(List* list,uint32_t x_ );
static  Node*   ListErase(List* list,uint32_t x_ );
static  Node*   ListFind(List* list,uint32_t x_ );
static  void    ListUnlink(List* list,Node* node );
static  void    ListLinkBefore(List* list,Node* pos,Node* node );
static  Node*   ListBack(List* list);
static  size_t  ListSize(List* list);
static  List*   NewList( size_t maxnum_ );

/*
  [head]->[begin]->[]->...[]->[end]
*/
static  Node* ListHead(List* list){
  return  &(list->_node_array[0]);
}

static  Node* ListEnd(List* list){
  return  &(list->_node_array[ list->_maxnum+2-1 ]);
}

static  Node* ListBegin(List* list){
  return  ListHead(list)->_next;
}

static  Node* ListAllocNode(List* list){
  for( u16 nn=0 ; nn<= list->_maxnum ; ++nn ){
    Node* node = &(list->_node_array[ nn+1 ]);
    if( node->_next ) continue;
    if( node->_prev ) continue;
    return node;
  }
  return NULL;
}

static  void  ListPushBack(List* list,uint32_t x_ ){
  Node* node = ListAllocNode(list);
  KPANIC(node,"failed alloc node");
  KPANIC( ListSize(list) < list->_maxnum , "too many container" );
  list->_size++;

  Node* end  = ListEnd(list);
  Node* back = ListBack(list);
  back->_next = node;
  end->_prev  = node;
  node->_prev = back;
  node->_next = end;

  node->pid = x_;
}

static  Node* ListErase(List* list,uint32_t x_ ){
  Node* it = ListFind( list , x_ );
  if( it == ListEnd( list ) ) return it;
  Node* next = it->_next;
  ListUnlink( list , it );
  NodeClear( it );
  return next;
}

// The node holding x_, or ListEnd().
static  Node* ListFind(List* list,uint32_t x_ ){
  Node* it;
  for(
    it =  ListBegin( list ) ;
    it != ListEnd( list ) ;
    it = it->_next
  ){
    if( it->pid == x_ ) break;
  }
  return it;
}

/*
  ListUnlink() + ListLinkBefore() move a node inside the list in O(1): the
  node keeps its slot (no NodeClear(), no ListAllocNode() scan), so the
  scheduler can reorder _ReadyTasksList without an erase + push back.
*/
static  void  ListUnlink(List* list,Node* node ){
  node->_prev->_next = node->_next;
  node->_next->_prev = node->_prev;
  list->_size--;
}

static  void  ListLinkBefore(List* list,Node* pos,Node* node ){
  node->_prev = pos->_prev;
  node->_next = pos;
  pos->_prev->_next = node;
  pos->_prev = node;
  list->_size++;
}

static  Node*  ListBack(List* list){
  return  ListEnd(list)->_prev;
}

static  size_t  ListSize(List* list){
  return  (size_t)list->_size;
}

static  List* NewList( size_t maxnum_ ){
  List* list = _b8OsKernelMalloc( sizeof( List ) );
  list->_size = 0;
  list->_maxnum = maxnum_;
  const u16 array_num = list->_maxnum+2;
  list->_node_array = _b8OsKernelMalloc( array_num * sizeof( Node ));
  for( uint16_t ii=0 ; ii < array_num ; ++ii ){
    NodeClear( &(list->_node_array[ ii ]) );
  }

  Node* head = ListHead( list );
  Node* end = ListEnd( list );

  head->_next = end;
  head->_prev = NULL;

  end->_next = NULL;
  end->_prev = head;

  return list;
}

extern  int usleep(useconds_t useconds);
static  void* _b8IdleThread( void* arg ){
  (void)arg;
  while(1){}
  return NULL;
}

static  void* _b8MainThread( void* arg ){
  (void)arg;
  int ret = sem_init(_Config.sem_heap, 0, 1);
  KPANIC( ret >= 0 , "sem_init()" );

  FILE* fpo = fopen("stdout","w");
  KPANIC( fpo  , "failed open stdout" );

  FILE* fpi = fopen("stdin","r");
  KPANIC( fpi  , "failed open stdin" );

  FILE* fpe = fopen("stderr","r");
  KPANIC( fpe  , "failed open stderr" );

  setvbuf(stdout, (char *)NULL, _IONBF, 0);

  _crt_main();
  return NULL;
}

static  void* _b8OsCommonEntryPoint( void* arg ){
  Tcb* tcb_cur = _b8OsGetCurrentTcb();
  tcb_cur->start_routine( arg );
  b8OsSysCall( B8_OS_SYSCALL_EXIT, 0, 0, 0, 0, 0,0);
  KPANIC(0, "Unexpected return from b8OsSysCall");
  return NULL;
}

// The bridge sits at the top of each thread's stack and the thread's SP
// starts right below it, so its size must keep that SP 8-byte aligned.
_Static_assert( (sizeof(b8OsBridgeUsr2Svc) & 7) == 0 , "b8OsBridgeUsr2Svc must be a multiple of 8 bytes" );

/*
  Record the outcome of the syscall `pid` is currently in.
    errcode == 0 : success. Only the per-call result is touched; the sticky
                   errno keeps whatever the last error was (POSIX: a
                   successful call never clears errno).
    errcode <  0 : failure (-errno). Sets the per-call result and overwrites
                   the sticky errno, so errno always holds the latest error.
  Returns errcode.
*/
static  int _b8OsSetErrorInBridge( s32 errcode, b8OsPid pid ){
  b8OsBridgeUsr2Svc* bridge = TcbGetBridge( pid );
  bridge->result = errcode;
  if( errcode != B8_OS_OK ){
    bridge->errcode = errcode;
  }
  return errcode;
}

/*
  `report` prints "errcode=-N" to the debug terminal. The expected outcomes
  of a poll -- sem_trywait()'s EAGAIN, an already expired sem_timedwait()'s
  ETIMEDOUT -- pass 0, so a loop that polls every frame doesn't flood it.
*/
static  int _b8OsSetErrorEx( s32 errcode , u8 report ){
  KPANIC( _b8OsGetCPSRMode() == SVC_MODE , "it must be svc mode" );
  KPANIC( errcode <= 0 , "errcode must be negative or zero" );

  if( report && errcode != B8_OS_OK ){
    b8SysPuts( "errcode=" );
    b8SysPutNum( errcode );
    b8SysPutCR();
  }

  _b8OsSetErrorInBridge( errcode , _CurrentPid );
  _b8OsGiveBridgeToUsr();
  return errcode;
}

static  int _b8OsSetError( s32 errcode ){
  return _b8OsSetErrorEx( errcode , 1 );
}

static  void  TcbClear( Tcb* tcb ){
  memset( tcb , 0 , sizeof(Tcb) );
  tcb->stack_size = 0x100;
  tcb->status = TS_NOT_YET_INIT;
  tcb->sid_wait = B8_OS_INVALID_SID;
  tcb->mode_when_saved = 0x00;
  tcb->irq = B8_OS_NOT_USING_IRQ;
  tcb->waiting_for = TWF_NOTHING;
  tcb->wake_up_cycle = 0;
  tcb->stack_pool_top = NULL;
  tcb->stack_pool_bytes = 0;
  tcb->irq_cancel_sid = B8_OS_INVALID_SID;
}

static  b8OsBridgeUsr2Svc*  TcbGetBridgeAddr( Tcb* tcb ){
  b8OsBridgeUsr2Svc* bridge = tcb->stack_addr;
  return  bridge;
}

static  b8OsBridgeUsr2Svc*  TcbGetBridge( b8OsPid pid ){
  Tcb* tcb =_b8OsGetTcb( pid );
  KPANIC( tcb , "invalid tcb" );
  b8OsBridgeUsr2Svc* bridge = TcbGetBridgeAddr( tcb );
  KPANIC( bridge->signature == B8_OS_BRIDGE_USR2SVC_SIGNATURE , "invalid bridge" );
  return bridge;
}

static  void  TcbInit( Tcb* tcb ){
  KPANIC( tcb->status == TS_NOT_YET_INIT , "already initialized" );
  tcb->reg[ REG_0    ] = _b8OsCastPtr( tcb->arg );
  tcb->reg[ REG_13SP ] = _b8OsCastPtr( tcb->stack_addr );

  Cast cast;
  cast.data._p32 = _b8OsCommonEntryPoint;
  tcb->reg[ REG_15PC ] = cast.data._u32 + 4;
  tcb->mode_when_saved = IRQ_MODE;
  tcb->reg[ REG_PSR  ] = USR_MODE;
  tcb->status = TS_READY;
}

static  void  UsrContext2Tcb( Tcb* tcb ){
  tcb->mode_when_saved = _b8OsGetCPSRMode();
  for( u8 reg=REG_0 ; reg < REG_MAX ; ++reg ){
    tcb->reg[ reg ] = b8OsUsrContext[ reg ];
  }
}

static  void  Tcb2UsrContext( Tcb* tcb ){
  for( u8 reg=REG_0 ; reg < REG_MAX ; ++reg ){
    if( reg == REG_15PC ){
      const u32 cpsr_mode =_b8OsGetCPSRMode();
      if( cpsr_mode != tcb->mode_when_saved ){
        if(
          tcb->mode_when_saved == SVC_MODE &&
          cpsr_mode == IRQ_MODE
        ){
          b8OsUsrContext[ reg ] = tcb->reg[ reg ] + 4;
        } else if (
          tcb->mode_when_saved == IRQ_MODE &&
          cpsr_mode == SVC_MODE
        ){
          b8OsUsrContext[ reg ] = tcb->reg[ reg ] - 4;
        } else {
          KPANIC(0,"unknown cpsr_mode");
        }
      } else {
        b8OsUsrContext[ reg ] = tcb->reg[ reg ];
      }
    } else {
      b8OsUsrContext[ reg ] = tcb->reg[ reg ];
    }
  }
}

static  b8OsPid _b8OsAllocTcb(void){
  for( size_t nn=0 ; nn<N_MAX_THREAD ; ++nn ){
    if( _TaskControlBlocks[ nn ].pid != B8_OS_INVALID_PID )  continue;

    // pid = (generation << PID_SLOT_BITS) | slot. Slots are reused, so the
    // 24-bit generation keeps a stale pthread_t from matching the new thread
    // until 2^24 more creations (TODO 135; it was 16 bits, ~18 min at one
    // thread per frame). Never 0, so a pid is never B8_OS_INVALID_PID.
    _AccThread &= PID_GEN_MASK;
    if( _AccThread == 0 ) _AccThread = 1;
    TcbClear( &_TaskControlBlocks[ nn ] );
    _TaskControlBlocks[ nn ].pid = (_AccThread<<PID_SLOT_BITS) | (u32)nn;
    ++_AccThread;
    return  _TaskControlBlocks[ nn ].pid;
  }
  return  B8_OS_INVALID_PID;
}

// Give a TCB slot (and its stack, if it came from the pool) back.
static  void  _b8OsReleaseTcb( Tcb* tcb ){
  if( tcb->stack_pool_top ){
    _b8OsStackFree( tcb->stack_pool_top , tcb->stack_pool_bytes );
  }
  TcbClear( tcb );
  tcb->pid = B8_OS_INVALID_PID;
}

static  void  SemaphoreClear( Semaphore* sem ){
  memset( sem , 0 , sizeof(Semaphore) );
  sem->sid = B8_OS_INVALID_SID;
}

static  Semaphore*  _b8OsGetSemaphore( b8OsSid sid ){
  if( sid == B8_OS_INVALID_SID ) return NULL;
  const u32 idx = sid & SID_SLOT_MASK;
  if( idx >= N_MAX_SEMAPHORE ) return NULL;   // forged / garbage sem_t
  if( _Semaphores[ idx ].sid != sid ) return NULL;
  return &_Semaphores[ idx ];
}

static  b8OsSid _b8OsAllocSemaphore(int value){
  for( size_t nn=0 ; nn<N_MAX_SEMAPHORE ; ++nn ){
    if( _Semaphores[ nn ].sid != B8_OS_INVALID_SID )  continue;

    Semaphore* sem = &_Semaphores[ nn ];
    SemaphoreClear( sem );
    sem->semcount = value;
    // Slots are reused after sem_destroy(), so the generation in the upper
    // bits keeps a stale sem_t from matching. Never let the sid wrap to 0.
    // sid = (generation << SID_SLOT_BITS) | slot. The 18-bit generation is
    // left as is (TODO 135): 2^18 sem_init()s before a generation repeats,
    // and only a use-after-destroy
    // bug can hold a stale sem_t -- unlike a pthread_t, which an app keeps
    // legitimately while it can't know the (detached) thread has finished.
    _AccSemaphore &= SID_GEN_MASK;
    if( _AccSemaphore == 0 ) _AccSemaphore = 1;
    sem->sid = (_AccSemaphore<<SID_SLOT_BITS) | (u32)nn;
    ++_AccSemaphore;
    return sem->sid;
  }
  _b8OsSetError(-ENOSPC);   // all N_MAX_SEMAPHORE slots in use
  return  B8_OS_INVALID_SID;
}

static  void  _b8OsSemaphoreGetValue( b8OsSid sid , int* value ){
  Semaphore* sem = _b8OsGetSemaphore( sid );
  if( NULL == sem ){
    _b8OsSetError(-EINVAL);
    return;
  }
  *value = sem->semcount;
}

// CLOCK_MONOTONIC in cycles: _CycCnt plus the cycles since the last event.
static  u64   _b8OsNowCycles( void ){
  u32 cyccnt;
  _Config.ArchDriverGetCycle( &cyccnt );
  return _CycCnt + (u64)(u32)( cyccnt - _CycLast );
}

static  void  _b8OsSemaphoreWait( b8OsSid sid , u8 wait_type , u64 wake_up_cycle ){
  Semaphore* sem = _b8OsGetSemaphore( sid );
  if( NULL == sem ){
    _b8OsSetError(-EINVAL);
    return;
  }

  Tcb* tcb_cur = _b8OsGetCurrentTcb();
  tcb_cur->wake_up_cycle = wake_up_cycle;
  if( sem->semcount > 0 ){
    sem->semcount--;
    tcb_cur->sid_wait = B8_OS_INVALID_SID;
    _b8OsSetError( 0 );
    return;
  } else {
    if( wait_type == B8_OS_SEM_TRYWAIT ){
      _b8OsSetErrorEx(-EAGAIN , 0);
      return;
    }
    if( wait_type == B8_OS_SEM_TIMEDWAIT && wake_up_cycle <= _b8OsNowCycles() ){
      // POSIX: an abstime that has already passed fails at once instead of
      // blocking until the next timer tick (up to 10 ms).
      _b8OsSetErrorEx(-ETIMEDOUT , 0);
      return;
    }

    sem->semcount--;
    tcb_cur->sid_wait = sid;
    _b8OsSetError( 0 );

    // block thread to wait for semaphore
    ReqSchedule rs;
    ReqScheduleClear( &rs );
    rs.req = REQ_SCHEDULE_SEMAPHORE_WAIT;
    _b8OsProcessScheduler( &rs );
    _b8OsSwitchBackToUsr();
    // It won't get here
  }
}

static  void  _b8OsSemaphorePost( b8OsSid sid ){
  Semaphore* sem = _b8OsGetSemaphore( sid );
  if( NULL == sem ){
    _b8OsSetError(-EINVAL);
    return;
  }

  // An IRQ thread handing on an IRQ that b8SysIrqClearAndWait() has since
  // discarded (B8_OS_SYSCALL_IRQ_CLEAR): drop this one post, report success.
  Tcb* tcb_cur = _b8OsGetCurrentTcb();
  if( tcb_cur->irq_cancel_sid != B8_OS_INVALID_SID && tcb_cur->irq_cancel_sid == sid ){
    tcb_cur->irq_cancel_sid = B8_OS_INVALID_SID;
    tcb_cur->irq_delivering = 0;
    return;
  }

  if (sem->semcount >= SEM_VALUE_MAX){
    _b8OsSetError(-EOVERFLOW);
    return;
  }

  sem->semcount++;
  // There must be some task waiting for the semaphore.
  if(sem->semcount <= 0){
    ReqSchedule rs;
    ReqScheduleClear( &rs );
    rs.sid = sid;
    rs.req = REQ_SCHEDULE_AWAKE_THREAD_WAITING_FOR_SEMAPHORE;
    _b8OsProcessScheduler( &rs );
    _b8OsSwitchBackToUsr();
  }
}

static  Tcb*  _b8OsGetTcb( b8OsPid pid ){
  if( pid == B8_OS_INVALID_PID ) return NULL;
  const u32 idx = pid & PID_SLOT_MASK;
  if( idx >= N_MAX_THREAD ) return NULL;       // forged / garbage pthread_t
  if( _TaskControlBlocks[ idx ].pid != pid ) return NULL;
  return &_TaskControlBlocks[ idx ];
}

static  int  _b8OsThreadCreate(
  b8OsPid*  ppid ,
  void*     StackAddr,
  size_t    StackSize,
  void*     (*StartRoutine)(void*),
  void*     Arg,
  u32       SchedulingPolicy,
  u32       IrqNo
){
  // Check the IRQ first but attach it only once nothing else can fail, so a
  // failed creation never leaves the IRQ claimed.
  if( IrqNo != B8_OS_NOT_USING_IRQ ){
    if( !_b8OsIrqAvailableForThread( IrqNo ) ) return _b8OsSetError( -EINVAL );
  }

  *ppid = _b8OsAllocTcb();
  Tcb* tcb = _b8OsGetTcb( *ppid );
  if( NULL == tcb ){
    return  _b8OsSetError(-EAGAIN);
  }
  tcb->start_routine = StartRoutine;
  tcb->arg = Arg;
  if( NULL == StackAddr){
    // _b8OsStackAlloc() returns the TOP (one past the highest byte).
    StackAddr = _b8OsStackAlloc( StackSize , &tcb->stack_pool_bytes );
    tcb->stack_pool_top = StackAddr;
    if( NULL == StackAddr ){
      // Give the TCB slot back: it was never linked into any list.
      TcbClear( tcb );
      tcb->pid = B8_OS_INVALID_PID;
      *ppid = B8_OS_INVALID_PID;
      return  _b8OsSetError(-ENOMEM);
    }
  } else {
    // pthread_attr_setstack() follows POSIX: StackAddr is the LOWEST address
    // of a StackSize-byte buffer. The stack grows down from its top, which
    // is rounded down to 8 bytes (AAPCS stack alignment).
    Cast cast;
    cast.data._p32 = StackAddr;
    cast.data._u32 += (u32)StackSize;
    cast.data._u32 &= ~(u32)7;
    StackAddr = cast.data._p32;
  }
  // The bridge occupies the top of the stack; SP starts right below it.
  StackAddr -= sizeof( b8OsBridgeUsr2Svc );
  tcb->stack_addr = StackAddr;
  tcb->stack_size = StackSize;
  tcb->scheduling_policy = SchedulingPolicy;
  tcb->irq = IrqNo;

  if( IrqNo != B8_OS_NOT_USING_IRQ ){
    // Checked above. An IRQ left by an exited thread is still routed to
    // _b8OsIrqDispatch (detaching it while enabled would halt on the next
    // one); drop whatever it left pending so the new thread starts clean.
    _IrqInfo[ IrqNo ].handler = _b8OsIrqDispatch;
    _IrqInfo[ IrqNo ].arg     = NULL;
    _IrqPending &= ~( 1u << IrqNo );
  }

  ListPushBack( _ReadyTasksList , *ppid );

  b8OsBridgeUsr2Svc* bridge = TcbGetBridgeAddr( tcb );
  bridge->signature = B8_OS_BRIDGE_USR2SVC_SIGNATURE;
  bridge->pid = *ppid;
  bridge->errcode = B8_OS_OK;
  bridge->result  = B8_OS_OK;
  bridge->ret_pid = B8_OS_INVALID_PID;
  bridge->ret_sid = B8_OS_INVALID_SID;
  bridge->ret_semcount = 0;

  return B8_OS_OK;
}

/*
  Can a new SCHED_IRQ thread take `irq`? Yes if nobody has it, or if it is
  routed to _b8OsIrqDispatch but no live thread waits on it any more (its
  thread exited). The scheduler's own timer IRQ is never available.
*/
static  int   _b8OsIrqAvailableForThread( u32 irq ){
  if( irq >= B8_IRQ_NUM_OF_INTERRUPTS ) return 0;
  if( irq == _IrqTimer )                return 0;
  if( _IrqInfo[ irq ].handler == _b8OsIrqUnexpectedIsr ) return 1;
  if( _IrqInfo[ irq ].handler != _b8OsIrqDispatch )      return 0;
  for( size_t nn=0 ; nn<N_MAX_THREAD ; ++nn ){
    const Tcb* tcb = &_TaskControlBlocks[ nn ];
    if( tcb->pid == B8_OS_INVALID_PID ) continue;
    if( tcb->irq == irq ) return 0;
  }
  return 1;
}

static  Tcb*  _b8OsGetCurrentTcb(void){
  Tcb* tcb_cur = _b8OsGetTcb( _CurrentPid );
  KPANIC( tcb_cur , "no current tcb" );
  return tcb_cur;
}

int  b8OsReset( b8OsConfig* cfg_ ){
  if( cfg_->StackSize < CONFIG_BYTESIZE_OF_STACK_IDLE_THREAD + CONFIG_BYTESIZE_OF_STACK_MAIN_THREAD + 0x400 ){
    return -ENOMEM;
  }

  if( NULL == cfg_->sem_heap )                    return -EINVAL;
  if( NULL == cfg_->ArchDriverGetTimerIrq )       return -EINVAL;
  if( NULL == cfg_->ArchDriverOnStartTimer)       return -EINVAL;
  if( NULL == cfg_->ArchDriverOnStartCycleCnt )   return -EINVAL;
  if( NULL == cfg_->ArchDriverGetCycle )          return -EINVAL;
  if( NULL == cfg_->ArchDriverPicDistributor )    return -EINVAL;
  if( NULL == cfg_->ArchDriverGetClockTime )      return -EINVAL;

  _CycCnt = 0;
  _CycLast = 0;     // ArchDriverOnStartCycleCnt() starts the counter at 0

  int ret = cfg_->ArchDriverGetTimerIrq( &_IrqTimer );
  if( ret < 0 ) return ret;

  b8SysPuts( "\nb8Os Build:" __DATE__ " Time:" __TIME__ "\n" );
  b8SysPuts( "CPU:" );
  b8SysPutNum( cfg_->CpuCyclesPerSec );
  b8SysPuts( " Hz\n" );

  _ClockResolutionNs = (u32)((u64)1000000000 / cfg_->CpuCyclesPerSec);
  KPANIC( _ClockResolutionNs >= 1 , "Not support 1GHz" );

  for( int nn=0 ; nn< B8_IRQ_NUM_OF_INTERRUPTS ; ++nn ){
    _IrqInfo[ nn ].handler = _b8OsIrqUnexpectedIsr;
    _IrqInfo[ nn ].arg = NULL;
  }
  _b8OsIrqEnable();

  memset( b8OsUsrContext , 0 , sizeof(b8OsUsrContext ) );
  _Config = *cfg_;

  u64 epoch_ms = 0;
  _Config.ArchDriverGetClockTime( &epoch_ms );    // host wall clock, ms
  _UnixEpochTimeMicroseconds = epoch_ms * 1000;   // keeps the sub-second part

  Cast cast;
  cast.data._p32 = _Config.StackTop;
  if( cast.data._u32 & 7 ){
    _Config.StackSize -= 4;
  }
  cast.data._u32 += 7;
  cast.data._u32 -= (cast.data._u32 & 7);
  _Config.StackTop = cast.data._p32;

  _UpStackPool = 0;
  _FreeStacks = NULL;

  _AccThread = 1;
  _UpMemoryPool = 0;
  for( size_t nn=0 ; nn<N_MAX_THREAD ; ++nn ){
    _TaskControlBlocks[ nn ].pid = B8_OS_INVALID_PID;
  }

  _AccSemaphore = 1;
  for( size_t nn=0 ; nn<N_MAX_SEMAPHORE ; ++nn ){
    _Semaphores[ nn ].sid = B8_OS_INVALID_SID;
  }

  _ReadyTasksList = NewList( N_MAX_THREAD );
  _WaitingTasksList = NewList( N_MAX_THREAD );

  _IrqPending = 0;
  ret = cfg_->ArchDriverOnStartCycleCnt();
  if( ret < 0 ) return ret;

  ret = _b8OsThreadCreate( &_IdlePid,NULL,CONFIG_BYTESIZE_OF_STACK_IDLE_THREAD, _b8IdleThread , NULL, B8_OS_SCHED_RR , B8_OS_NOT_USING_IRQ );
  if( ret < 0 ) return ret;

  _CurrentPid = _IdlePid;

  b8OsPid main_th;
  ret = _b8OsThreadCreate( &main_th,NULL,CONFIG_BYTESIZE_OF_STACK_MAIN_THREAD, _b8MainThread , NULL, B8_OS_SCHED_RR , B8_OS_NOT_USING_IRQ );
  if( ret < 0 ) return ret;

  ret = _b8OsIrqAttach(_IrqTimer,_b8OsIrqDispatch,NULL);
  if( ret < 0 ) return ret;

  _TurnStart = 0;
  _TurnMinCycles = cfg_->CpuCyclesPerSec / ( 2 * OS_TICK_HZ );
  ret = cfg_->ArchDriverOnStartTimer( OS_TICK_HZ );
  if( ret < 0 ) return ret;

  cfg_->ArchDriverPicDistributor(1);
  _IsRunning = 1;

  while(1){}
  // It won't get here
}

static  void _b8OsGiveBridgeToUsrByPid( b8OsPid pid ){
  b8OsBridgeUsr2Svc* bridge = TcbGetBridge( pid );
  KPANIC( bridge->signature == B8_OS_BRIDGE_USR2SVC_SIGNATURE, "invalid bridge" );
  b8OsUsrContext[ REG_0 ] = _b8OsCastPtr( bridge );
}

static  void _b8OsGiveBridgeToUsr(void){
  _b8OsGiveBridgeToUsrByPid( _CurrentPid );
}

static  void _B8_OS_SYSCALL_NULL(void){
  _b8OsGiveBridgeToUsr();
  _b8OsSwitchBackToUsr();
  // It won't get here
}

static  void _B8_OS_SYSCALL_GET_BRIDGE(void){
  _b8OsGiveBridgeToUsr();
  _b8OsSwitchBackToUsr();
  // It won't get here
}

static  void _B8_OS_SYSCALL_SCHED_YIELD(void){
  // block thread to wait for nothing
  ReqSchedule rs;
  ReqScheduleClear( &rs );
  rs.req = REQ_SCHEDULE_YIELD;
  _b8OsProcessScheduler( &rs );
  _b8OsSwitchBackToUsr();
  // It won't get here
}

static  void  _B8_OS_SYSCALL_SCHED_SLEEP(void){
  ReqSchedule rs;
  ReqScheduleClear( &rs );
  rs.req = REQ_SCHEDULE_YIELD_TIME;
  const u64 hi = b8OsSysCallArgs[1];
  const u64 lo = b8OsSysCallArgs[2];
  const u64 sleep_time = (hi<<32) | lo;
  rs.sleep_time = sleep_time;
  _b8OsProcessScheduler( &rs );
  _b8OsSwitchBackToUsr();
  // It won't get here
}

static  void _B8_OS_SYSCALL_THREAD_CREATE(void){
  // Never hand back a pid left over from an earlier pthread_create().
  TcbGetBridge( _CurrentPid )->ret_pid = B8_OS_INVALID_PID;

  const size_t StackSize = (size_t)b8OsSysCallArgs[2];
  if( StackSize < 0x200 ){
    _b8OsSetError(-EINVAL);
    _b8OsGiveBridgeToUsr();
    return;
  }

  b8OsPid pid = B8_OS_INVALID_PID;
  const int ret = _b8OsThreadCreate(
    &pid,
    _b8OsCastU32( b8OsSysCallArgs[1] ), // void*  StackAddr
    (size_t)b8OsSysCallArgs[2],         // size_t StackSize
    _b8OsCastU32( b8OsSysCallArgs[3] ), // void*  StartRoutine
    _b8OsCastU32( b8OsSysCallArgs[4] ), // void*  arg
    b8OsSysCallArgs[5],                 // u32    SchedulingPolicy
    b8OsSysCallArgs[6]                  // u32    IrqNo
  );

  // On failure _b8OsThreadCreate() has already recorded the error.
  b8OsBridgeUsr2Svc* bridge = TcbGetBridge( _CurrentPid );
  bridge->ret_pid = ( ret == B8_OS_OK ) ? pid : B8_OS_INVALID_PID;
  _b8OsGiveBridgeToUsr();
}

// pthread_exit(), or the start routine returned (_b8OsCommonEntryPoint).
// The scheduler frees the TCB and the stack and never comes back here.
static  void _B8_OS_SYSCALL_EXIT(void){
  ReqSchedule rs;
  ReqScheduleClear( &rs );
  rs.req = REQ_SCHEDULE_EXIT_THREAD;
  rs.pid = _CurrentPid;
  _b8OsProcessScheduler( &rs );
}

static  void _B8_OS_SYSCALL_SET_ERRNO(void){
  // The one place that writes the sticky errno directly (so 0 clears it).
  const s32 errcode = (s32)b8OsSysCallArgs[1];   // -errno, or 0
  KPANIC( errcode <= 0 , "errcode must be negative or zero" );
  TcbGetBridge( _CurrentPid )->errcode = errcode;
  _b8OsGiveBridgeToUsr();
  _b8OsSwitchBackToUsr();
}

static  void _B8_OS_SYSCALL_GET_ERRNO(void){
  _b8OsGiveBridgeToUsr();
  _b8OsSwitchBackToUsr();
}

static  void _B8_OS_SYSCALL_SEM_INIT(void){
  if( b8OsSysCallArgs[2] > SEM_VALUE_MAX ){
    TcbGetBridge( _CurrentPid )->ret_sid = B8_OS_INVALID_SID;
    _b8OsSetError(-EINVAL);
    return;
  }
  const b8OsSid sid = _b8OsAllocSemaphore( b8OsSysCallArgs[2] );
  b8OsBridgeUsr2Svc* bridge = TcbGetBridge( _CurrentPid );
  bridge->ret_sid = sid;
  _b8OsGiveBridgeToUsr();
}

static  void _B8_OS_SYSCALL_SEM_POST(void){
  const b8OsSid sid = b8OsSysCallArgs[1];
  _b8OsSemaphorePost( sid );
  _b8OsGiveBridgeToUsr();
}

static  void _B8_OS_SYSCALL_SEM_WAIT(void){
  u64 wake_up_cycle = 0xffffffffffffffff;   // plain wait: never times out
  const b8OsSid sid = b8OsSysCallArgs[1];
  const u32 wait_type = b8OsSysCallArgs[2];
  if( wait_type == B8_OS_SEM_TIMEDWAIT ){
    const u32 nsec = b8OsSysCallArgs[4];
    if( nsec >= 1000000000 ){
      _b8OsSetError(-EINVAL);
      _b8OsGiveBridgeToUsr();
      _b8OsSwitchBackToUsr();
    }

    // Absolute CLOCK_REALTIME deadline -> absolute _CycCnt.
    const u64 sec = (u64)b8OsSysCallArgs[3];
    const b8OsUsec deadline_us = sec*1000000 + nsec/1000;
    wake_up_cycle =
      ( deadline_us <= _UnixEpochTimeMicroseconds ) ? 0 :
      _b8OsUsecToCycles( deadline_us - _UnixEpochTimeMicroseconds );
  }
  _b8OsSemaphoreWait( sid , wait_type , wake_up_cycle );
  _b8OsGiveBridgeToUsr();
  _b8OsSwitchBackToUsr();
}

static  void _B8_OS_SYSCALL_SEM_DESTROY(void){
  const b8OsSid sid = b8OsSysCallArgs[1];
  Semaphore* sem = _b8OsGetSemaphore( sid );
  if( NULL == sem ){
    _b8OsSetError(-EINVAL);
    return;
  }
  // semcount < 0 means -semcount threads are blocked on it.
  if( sem->semcount < 0 ){
    _b8OsSetError(-EBUSY);
    return;
  }
  SemaphoreClear( sem );   // the slot is free for the next sem_init()
  _b8OsGiveBridgeToUsr();
}

/*
  b8SysIrqClearAndWait(): forget IRQ `irq` occurrences that have already
  happened -- the kernel's pending bit and, if `sid` is given, the count its
  IRQ thread has posted to that semaphore -- in one step, so the wait that
  follows only ends on an IRQ arriving after this call.
*/
static  void _B8_OS_SYSCALL_IRQ_CLEAR(void){
  const u32     irq = b8OsSysCallArgs[1];
  const b8OsSid sid = b8OsSysCallArgs[2];
  if( irq >= B8_IRQ_NUM_OF_INTERRUPTS ){
    _b8OsSetError(-EINVAL);
    return;
  }
  Semaphore* sem = NULL;
  if( sid != B8_OS_INVALID_SID ){
    sem = _b8OsGetSemaphore( sid );
    if( NULL == sem ){
      _b8OsSetError(-EINVAL);
      return;
    }
  }
  _IrqPending &= ~( 1u << irq );
  if( sem && sem->semcount > 0 ) sem->semcount = 0;
  // Its IRQ thread may have been woken for an IRQ from before this call and
  // not have posted it yet (e.g. the timer tick preempted it right after the
  // wake-up). Have the kernel swallow that one post to `sid`.
  if( sem ){
    for( size_t nn=0 ; nn<N_MAX_THREAD ; ++nn ){
      Tcb* tcb = &_TaskControlBlocks[ nn ];
      if( tcb->pid == B8_OS_INVALID_PID ) continue;
      if( tcb->irq != irq || !tcb->irq_delivering ) continue;
      tcb->irq_cancel_sid = sid;
    }
  }
  _b8OsGiveBridgeToUsr();
}

static  void _B8_OS_SYSCALL_SEM_GETVALUE(void){
  const b8OsSid sid = b8OsSysCallArgs[1];
  int value = 0;
  _b8OsSemaphoreGetValue( sid , &value );
  b8OsBridgeUsr2Svc* bridge = TcbGetBridge( _CurrentPid );
  bridge->ret_semcount = value;
  _b8OsGiveBridgeToUsr();
}

static  void  _b8OsChkClockId(void){
  const u32 clkid = b8OsSysCallArgs[1];
  if( clkid == B8_OS_CLOCKID_PROCESS_CPUTIME_ID ||
      clkid == B8_OS_CLOCKID_THREAD_CPUTIME_ID
  ){
    _b8OsSetError(-EOPNOTSUPP); 
    _b8OsGiveBridgeToUsr();
    _b8OsSwitchBackToUsr();
    // It won't get here
  }
}

static  void  _B8_OS_SYSCALL_CLOCK_GETRES(void){
  _b8OsChkClockId();
  b8OsBridgeUsr2Svc* bridge = TcbGetBridge( _CurrentPid );
  bridge->tv_sec  = 0;
  bridge->tv_nsec = _ClockResolutionNs;
  _b8OsGiveBridgeToUsr();
}

static  void  _B8_OS_SYSCALL_CLOCK_GETTIME(void){
  _b8OsChkClockId();

  const u32 clkid = b8OsSysCallArgs[1];
  static  const u64 ns = 1000000000UL;
  const u64 f = _Config.CpuCyclesPerSec;
  const u64 cyc = _b8OsNowCycles();               // CLOCK_MONOTONIC
  u64 sec  = cyc / f;
  u64 nsec = ((cyc % f) * ns) / f;
  if( clkid == B8_OS_CLOCKID_REALTIME ){
    // REALTIME = boot epoch + MONOTONIC (same base as sem_timedwait).
    sec  += _UnixEpochTimeMicroseconds / 1000000;
    nsec += (_UnixEpochTimeMicroseconds % 1000000) * 1000;
    if( nsec >= ns ){
      nsec -= ns;
      sec++;
    }
  }
  b8OsBridgeUsr2Svc* bridge = TcbGetBridge( _CurrentPid );
  bridge->tv_sec  = sec;
  bridge->tv_nsec = (u32)nsec;

  _b8OsGiveBridgeToUsr();
}

static  void  _B8_OS_SYSCALL_CLOCK_SETTIME(void){
  _b8OsSetError(-EPERM);
  _b8OsSwitchBackToUsr();
}

typedef void  (*B8_OS_SYSCALL_FUNC)(void);
static  const B8_OS_SYSCALL_FUNC  _b8OsSysCallTbl[ B8_OS_SYSCALL_MAX ] = {
  _B8_OS_SYSCALL_NULL,
  _B8_OS_SYSCALL_GET_BRIDGE,
  _B8_OS_SYSCALL_SCHED_YIELD,
  _B8_OS_SYSCALL_SCHED_SLEEP,
  _B8_OS_SYSCALL_THREAD_CREATE,
  _B8_OS_SYSCALL_EXIT,
  _B8_OS_SYSCALL_SET_ERRNO,
  _B8_OS_SYSCALL_GET_ERRNO,
  _B8_OS_SYSCALL_SEM_INIT,
  _B8_OS_SYSCALL_SEM_POST,
  _B8_OS_SYSCALL_SEM_WAIT,
  _B8_OS_SYSCALL_SEM_GETVALUE,
  _B8_OS_SYSCALL_CLOCK_GETRES,
  _B8_OS_SYSCALL_CLOCK_GETTIME,
  _B8_OS_SYSCALL_CLOCK_SETTIME,
  _B8_OS_SYSCALL_SEM_DESTROY,
  _B8_OS_SYSCALL_IRQ_CLEAR,
};
_Static_assert( sizeof(_b8OsSysCallTbl)/sizeof(_b8OsSysCallTbl[0]) == B8_OS_SYSCALL_MAX , "syscall table out of sync with b8OsSysCallNum" );

// Called only from bootloader.s / __svc_dispatch:
void  _b8OsSvcDispatch(void){
  // Each syscall starts with a clean per-call result; the sticky errno
  // (bridge->errcode) is left alone.
  TcbGetBridge( _CurrentPid )->result = B8_OS_OK;
  _b8OsGiveBridgeToUsrByPid( _CurrentPid );
  const b8OsSysCallNum syscall = b8OsSysCallArgs[ 0 ];
  if( syscall >= B8_OS_SYSCALL_MAX ){
    _b8OsSetError(-EINVAL);
    _b8OsSwitchBackToUsr();
    // It won't get here
  }
  _b8OsSysCallTbl[ syscall ]();
  _b8OsSwitchBackToUsr();
  // It won't get here
}

static  int   _b8OsIrqDispatch(int irq, void* arg){
  _IrqDispatched = irq;
  (void)arg;
  ReqSchedule rs;
  ReqScheduleClear( &rs );
  if( irq == _IrqTimer ){
    rs.req |= REQ_SCHEDULE_REGULAR;
  } else {
    rs.req |= REQ_SCHEDULE_AWAKE_THREAD_WAITING_FOR_IRQ;
  }

  _b8OsProcessScheduler( &rs );
  _b8OsSwitchBackToUsr();
  // It won't get here
  return B8_OS_OK;
}

static  b8OsPid _b8OsPickupThreadWaitingForSemaphore( b8OsSid sid ){
  Node* it;
  for(
    it =  ListBegin( _WaitingTasksList ) ;
    it != ListEnd( _WaitingTasksList )   ;
    it =  it->_next
  ){
    Tcb* tcb = _b8OsGetTcb( it->pid );
    KPANIC(tcb,"not found");
    if( tcb->waiting_for != TWF_SEMAPHORE ) continue;
    if( tcb->sid_wait != sid )  continue;
    tcb->sid_wait = B8_OS_INVALID_SID;
    return it->pid;
  }
  return  B8_OS_INVALID_PID;
}

static  b8OsPid _b8OsPickThreadWaitingForIrq(void){
  Node* it;
  for(
    it =  ListBegin( _WaitingTasksList ) ;
    it != ListEnd( _WaitingTasksList )   ;
    it =  it->_next
  ){
    Tcb* tcb = _b8OsGetTcb( it->pid );
    KPANIC(tcb,"not found");
    if( tcb->waiting_for != TWF_IRQ ) continue;
    if(tcb->irq != _IrqDispatched)    continue;
    return it->pid;
  }
  return  B8_OS_INVALID_PID;
}

static  Tcb*  _b8OsWaitCurrentPid( TcbWaitingFor waiting_for ){
  ListErase( _ReadyTasksList , _CurrentPid );
  ListPushBack( _WaitingTasksList , _CurrentPid );
  Tcb* tcb = _b8OsGetTcb( _CurrentPid );
  KPANIC( tcb , "not found current tcb" );
  tcb->waiting_for = waiting_for;
  return tcb;
}

static  void  _b8OsSwitchPidAndBackToUsr( b8OsPid pid_pickup ){
  KPANIC( pid_pickup != B8_OS_INVALID_PID , "no tcb" );
  Tcb* tcb_cur = _b8OsGetTcb( pid_pickup );
  KPANIC(tcb_cur,"invalid _CurrentPid" );
  if( pid_pickup != _CurrentPid ){
    // A new turn, unless it was interrupted and is now resuming the rest of
    // it (TODO 140).
    if( tcb_cur->turn_interrupted != TURN_RUNNING ){
      u64 used = tcb_cur->turn_used;
      if( tcb_cur->turn_interrupted == TURN_SHARED ){
        used += _CycCnt - tcb_cur->turn_interrupted_at;
        if( used > _TurnMinCycles ) used = _TurnMinCycles;
      }
      _TurnStart = _CycCnt - used;
      tcb_cur->turn_interrupted = TURN_RUNNING;
    } else {
      _TurnStart = _CycCnt;
    }
  }
  _CurrentPid = pid_pickup;
  if( tcb_cur->status == TS_NOT_YET_INIT ){
    TcbInit( tcb_cur );
  }
  Tcb2UsrContext( tcb_cur );
  _b8OsSwitchBackToUsr();
  // It won't get here
}

// Move `pid` from the waiting list to the back of the ready list.
static  void  _b8OsMakeReady( b8OsPid pid ){
  Tcb* tcb_wakeup = _b8OsGetTcb( pid );
  KPANIC( tcb_wakeup , "invalid tcb_wakeup" );
  tcb_wakeup->waiting_for = TWF_NOTHING;

  ListErase( _WaitingTasksList , pid );
  ListErase( _ReadyTasksList   , pid );

  ListPushBack( _ReadyTasksList , pid );
}

static  void  _b8OsAwakePid( b8OsPid pid ){
  _b8OsMakeReady( pid );
  _b8OsSwitchPidAndBackToUsr( pid );
  // It won't get here.
}

/*
  Round robin (TODO 137). _ReadyTasksList holds every runnable thread:
  [idle, t1, t2, ...]. The idle thread stays at index 0 and runs only when
  nothing else is ready. The others are kept in the order they last got the
  CPU: a thread goes to the back whenever it is given the CPU (here, or by
  _b8OsMakeReady() when it is woken), so index 1 is always the thread that
  has waited longest -- a newly created thread, a woken one, one preempted
  by the timer tick or one that called pthread_yield() alike.

  One exception keeps a turn from being lost (TODO 140): a thread
  interrupted by an IRQ is not at the end of its turn. If the IRQ wakes its
  IRQ thread, the interrupted thread goes back to index 1 so it resumes as
  soon as the IRQ thread is done (_b8OsInterruptTurn()); if nobody is
  waiting on the IRQ, it simply carries on. Only the timer tick ends a turn,
  and only one that has lasted _TurnMinCycles; a sleeper woken by a tick
  that does not end the turn interrupts it the same way, and so does a
  waiter woken by the running thread's sem_post() (TODO 141; that one is
  charged to the poster's turn, see _b8OsInterruptTurn()). Before TODO 140 a
  thread given the CPU just before a VBLANK or a tick lost its turn after a
  few cycles: a new thread created and yielded to by main often had main
  run again before its first line (osreclaim T9: late 27..28 of 1000).

  Before TODO 137 a pthread_yield()ing thread was parked on the waiting list
  and those parked threads were resumed ahead of every ready thread, so two
  threads looping on pthread_yield() kept the CPU between themselves; a new
  or woken thread (e.g. the IRQ thread behind b8PpuVsyncWait() on its way
  back to pthread_yield()) only got a turn when the timer tick happened to
  pick it.

  Moving a thread that is already on the ready list (to the back on a new
  turn, to index 1 on an interruption) relinks its node in O(1)
  (ListUnlink/ListLinkBefore) instead of ListErase() + ListPushBack(); only
  finding the node may scan, and the running thread is usually the back one.
  Moving a thread between the waiting and ready lists (_b8OsMakeReady(),
  _b8OsWaitCurrentPid()) still erases and pushes.
*/

// pid's node on the ready list. The running thread is usually the back one.
static  Node* _b8OsReadyNode( b8OsPid pid ){
  Node* node = ListBack( _ReadyTasksList );
  if( node->pid != pid ) node = ListFind( _ReadyTasksList , pid );
  KPANIC( node != ListEnd( _ReadyTasksList ) , "not on the ready list" );
  return node;
}

static  void  _b8OsMoveNodeToBackOfReady( Node* node ){
  Node* const end = ListEnd( _ReadyTasksList );
  if( node->_next == end ) return;
  ListUnlink( _ReadyTasksList , node );
  ListLinkBefore( _ReadyTasksList , end , node );
}

static  void  _b8OsMoveToBackOfReady( b8OsPid pid ){
  if( pid == _IdlePid ) return;
  _b8OsMoveNodeToBackOfReady( _b8OsReadyNode( pid ) );
}

// To index 1, right behind idle: `pid` runs next (see above).
static  void  _b8OsMoveToFrontOfReady( b8OsPid pid ){
  if( pid == _IdlePid ) return;
  Node* const node  = _b8OsReadyNode( pid );
  Node* const first = ListBegin( _ReadyTasksList )->_next;   // index 1
  if( node == first ) return;
  ListUnlink( _ReadyTasksList , node );
  ListLinkBefore( _ReadyTasksList , first , node );
}

/*
  The running thread is interrupted, not done: it resumes its turn next,
  with the cycles it had used so far counted against it (capped at
  _TurnMinCycles -- past that the turn is over at the next tick anyway, and
  the cap keeps it in a u32).

  `how`: TURN_OWN (an IRQ thread's wake-up, a sleeper woken on a tick) does
  not charge it for the time the interrupting thread runs; those come at a
  hardware-bounded rate. TURN_SHARED (the thread its own sem_post() woke,
  TODO 141) does: a post is software and can be repeated at will, so the
  poster and the thread it woke share ONE turn -- otherwise a thread that
  only posts and a waiter that does the work could keep the CPU from every
  other thread for as long as they liked.
*/
static  void  _b8OsInterruptTurn( u8 how ){
  if( _CurrentPid == _IdlePid ) return;
  _b8OsMoveToFrontOfReady( _CurrentPid );
  Tcb* tcb = _b8OsGetTcb( _CurrentPid );
  KPANIC( tcb , "invalid _CurrentPid" );
  const u64 used = _CycCnt - _TurnStart;
  tcb->turn_used = used < _TurnMinCycles ? (u32)used : _TurnMinCycles;
  tcb->turn_interrupted = how;
  tcb->turn_interrupted_at = _CycCnt;
}

// The running thread gets a fresh turn without a switch (a yield nobody else
// is ready for, or an IRQ thread going straight back to a pending IRQ).
static  void  _b8OsNewTurnForSelf( void ){
  _TurnStart = _CycCnt;
}

/*
  The ready thread that has waited longest (from index 1 on, passing over
  `skip`), or NULL when there is none (the caller runs idle, or `skip`).
  An IRQ thread queued with TWF_YIELD (REQ_SCHEDULE_YIELD) returns from
  pthread_yield() to deliver its pending IRQ, so the bit is consumed only
  here, when it really gets the CPU -- unless b8SysIrqClearAndWait() has
  cleared it meanwhile: then there is nothing to deliver and it goes back to
  waiting for a fresh IRQ.
*/
static  Node* _b8OsPickNextReady( b8OsPid skip ){
  Node* it = ListBegin( _ReadyTasksList );
  KPANIC( it != ListEnd( _ReadyTasksList ) && it->pid == _IdlePid , "invalid idle pid" );
  it = it->_next;
  while( it != ListEnd( _ReadyTasksList ) ){
    Node* const next = it->_next;   // NodeClear() clears `it`
    const b8OsPid pid = it->pid;
    if( pid == skip ){
      it = next;
      continue;
    }
    Tcb* tcb = _b8OsGetTcb( pid );
    KPANIC( tcb , "not found" );
    if( tcb->waiting_for == TWF_YIELD && tcb->irq == B8_OS_NOT_USING_IRQ ){
      tcb->waiting_for = TWF_NOTHING;   // only IRQ threads queue as TWF_YIELD; be safe
    } else if( tcb->waiting_for == TWF_YIELD ){
      const u32 bit = 1u << tcb->irq;
      if( !( _IrqPending & bit ) ){
        ListUnlink( _ReadyTasksList , it );
        NodeClear( it );
        ListPushBack( _WaitingTasksList , pid );
        tcb->waiting_for = TWF_IRQ;
        it = next;
        continue;
      }
      _IrqPending &= ~bit;
      tcb->waiting_for = TWF_NOTHING;
      tcb->irq_delivering = 1;
    }
    return it;
  }
  return NULL;
}

// Give the CPU to the next thread in round-robin order.
static  void  _b8OsRunNextReady( void ){
  Node* const node = _b8OsPickNextReady( B8_OS_INVALID_PID );
  if( node == NULL ){
    _b8OsSwitchPidAndBackToUsr( _IdlePid );
    // It won't get here.
  }
  const b8OsPid pid = node->pid;
  _b8OsMoveNodeToBackOfReady( node );
  _b8OsSwitchPidAndBackToUsr( pid );
  // It won't get here.
}

/*
  pthread_yield() of a thread that does not use an IRQ: its turn is over, so
  it goes behind every other ready thread and the longest waiting one runs
  (it gets the CPU straight back only when nothing else is ready). Same
  order as _b8OsMoveToBackOfReady( _CurrentPid ) + _b8OsRunNextReady(), but
  the thread is moved once, and in the common case (it is already the back
  one and the next thread is index 1) neither step scans the list.
*/
static  void  _b8OsYieldToNextReady( void ){
  Node* const self = _b8OsReadyNode( _CurrentPid );
  Node* const node = _b8OsPickNextReady( _CurrentPid );
  _b8OsMoveNodeToBackOfReady( self );
  if( node == NULL ){
    _b8OsNewTurnForSelf();
    _b8OsSwitchPidAndBackToUsr( _CurrentPid );
    // It won't get here.
  }
  const b8OsPid pid = node->pid;
  _b8OsMoveNodeToBackOfReady( node );
  _b8OsSwitchPidAndBackToUsr( pid );
  // It won't get here.
}

/*
  Timer tick: make ready EVERY thread whose usleep()/sleep() or
  sem_timedwait() deadline has passed -- not just the first one found, so
  threads due at the same tick all wake on that tick. Returns the first
  thread woken (the caller switches to it), or B8_OS_INVALID_PID.
*/
static  b8OsPid _b8OsWakeUpExpiredThreads( void ){
  b8OsPid pid_first = B8_OS_INVALID_PID;
  Node* it = ListBegin( _WaitingTasksList );
  while( it != ListEnd( _WaitingTasksList ) ){
    Node* const next = it->_next;   // _b8OsMakeReady() unlinks `it`
    const b8OsPid pid = it->pid;
    it = next;
    Tcb* tcb = _b8OsGetTcb( pid );
    KPANIC(tcb,"not found");

    u8 expired = 0;
    if( tcb->waiting_for == TWF_SEMAPHORE ){
      if( _CycCnt >= tcb->wake_up_cycle ){
        // sem_timedwait() timed out: give back the count it reserved.
        Semaphore* sem = _b8OsGetSemaphore( tcb->sid_wait );
        KPANIC( sem , "invalid sid_wait" );
        sem->semcount++;
        tcb->sid_wait = B8_OS_INVALID_SID;
        _b8OsSetErrorInBridge( -ETIMEDOUT , pid );
        expired = 1;
      }
    } else if( tcb->waiting_for == TWF_TIMER ){
      if( _CycCnt >= tcb->wake_up_cycle ) expired = 1;
    }

    if( expired ){
      _b8OsMakeReady( pid );
      if( pid_first == B8_OS_INVALID_PID ) pid_first = pid;
    }
  }
  return pid_first;
}

static  void  _b8OsProcessScheduler(ReqSchedule* rs){
  if( rs->req == REQ_SCHEDULE_NONE ) return;

  u32 cyccnt;
  _Config.ArchDriverGetCycle( &cyccnt );
  _CycCnt += (u64)(u32)( cyccnt - _CycLast );   // wrap-aware, lossless
  _CycLast = cyccnt;

  Tcb* tcb_cur = _b8OsGetCurrentTcb();
  KPANIC(tcb_cur ,"invalid tcb_cur" );
  if(tcb_cur->status == TS_READY ){
    UsrContext2Tcb( tcb_cur );
  }

  // Check if there is any pid waiting for irq.
  if( rs->req & REQ_SCHEDULE_AWAKE_THREAD_WAITING_FOR_IRQ){
    b8OsPid pid_pickup = _b8OsPickThreadWaitingForIrq();
    if( pid_pickup != B8_OS_INVALID_PID ){
      _b8OsGetTcb( pid_pickup )->irq_delivering = 1;
      // The interrupted thread's turn is not over: it runs next, as soon as
      // the IRQ thread blocks or yields (TODO 140).
      _b8OsInterruptTurn( TURN_OWN );
      _b8OsAwakePid( pid_pickup );
      // It won't get here
    }
    // Nobody is blocked on it right now (its IRQ thread has not got back to
    // pthread_yield() yet). Remember it instead of dropping it; the IRQ
    // thread picks it up on its own turn, so the interrupted thread just
    // carries on (TODO 140) -- unless that is idle, which must not keep the
    // CPU from a thread made ready meanwhile. Trade-off: an IRQ thread that
    // is ready but not waiting (preempted mid-handler, or queued TWF_YIELD)
    // no longer gets the CPU at this IRQ; it waits for the tick that ends
    // the current turn (at most about one tick later than before).
    if( _IrqDispatched < B8_IRQ_NUM_OF_INTERRUPTS ){
      _IrqPending |= ( 1u << _IrqDispatched );
    }
    if( _CurrentPid != _IdlePid ){
      _b8OsSwitchPidAndBackToUsr( _CurrentPid );
      // It won't get here
    }
  }

  if( rs->req & REQ_SCHEDULE_REGULAR ){
    // Too short a turn to end here (see _TurnMinCycles): the running thread
    // keeps it, after any sleeper woken now has run (TODO 140).
    const u8 keep_turn =
      _CurrentPid != _IdlePid && ( _CycCnt - _TurnStart ) < _TurnMinCycles;
    const b8OsPid pid_pickup = _b8OsWakeUpExpiredThreads();
    if( pid_pickup != B8_OS_INVALID_PID ){
      if( keep_turn ) _b8OsInterruptTurn( TURN_OWN );
      // It gets its turn now, so it goes behind the other sleepers woken on
      // this same tick -- keeps index 1 = longest waiting (TODO 137).
      _b8OsMoveToBackOfReady( pid_pickup );
      _b8OsSwitchPidAndBackToUsr( pid_pickup );
      // It won't get here
    }
    if( keep_turn ){
      _b8OsSwitchPidAndBackToUsr( _CurrentPid );
      // It won't get here
    }
  }

  if( rs->req & REQ_SCHEDULE_SEMAPHORE_WAIT  ){
    _b8OsWaitCurrentPid( TWF_SEMAPHORE );

  // yield
  } else if( rs->req & REQ_SCHEDULE_YIELD ){
    if( tcb_cur->irq == B8_OS_NOT_USING_IRQ ){
      // Behind every other ready thread (TODO 137); it gets the CPU straight
      // back only when nothing else is ready.
      _b8OsYieldToNextReady();
      // It won't get here
    } else {
      /*
        IRQ thread. If its IRQ already arrived while it was busy, consume
        that rather than waiting for the next one -- but go straight back to
        it only once in a row.

        Owner decision (TODO 130): when the IRQ is pending again at the very
        next pthread_yield() (handling it takes longer than the IRQ period),
        the thread takes a normal yield instead: it goes to the back of the
        ready list (marked TWF_YIELD), every other ready thread runs first,
        and it returns from pthread_yield() -- delivering the pending IRQ --
        when its turn comes. Returning to itself every time let a busy
        SCHED_IRQ thread keep the CPU, so threads in pthread_yield() slept
        until the next timer tick. Nothing is lost: the bit stays set while
        it waits its turn (a further IRQ coalesces into it), and
        _b8OsPickNextReady() consumes it only when it lets the thread run --
        so b8SysIrqClearAndWait() clearing it meanwhile still cancels that
        stale delivery.
      */
      // Back in pthread_yield(): whatever it was delivering is done.
      tcb_cur->irq_delivering = 0;
      tcb_cur->irq_cancel_sid = B8_OS_INVALID_SID;
      const u32 bit = 1u << tcb_cur->irq;   // irq < 32: checked by _b8OsIrqAvailableForThread
      if( _IrqPending & bit ){
        if( tcb_cur->irq_pending_streak == 0 ){
          _IrqPending &= ~bit;
          tcb_cur->irq_pending_streak = 1;
          tcb_cur->irq_delivering = 1;
          _b8OsMoveToBackOfReady( _CurrentPid );   // this is a turn too (TODO 137)
          _b8OsNewTurnForSelf();                   // ... and a fresh one (TODO 140)
          _b8OsSwitchPidAndBackToUsr( _CurrentPid );
          // It won't get here
        }
        tcb_cur->irq_pending_streak = 0;
        _b8OsMoveToBackOfReady( _CurrentPid );
        tcb_cur->waiting_for = TWF_YIELD;   // see _b8OsPickNextReady()
      } else {
        tcb_cur->irq_pending_streak = 0;
        _b8OsWaitCurrentPid( TWF_IRQ );
      }
    }

  } else if( rs->req & REQ_SCHEDULE_YIELD_TIME ){
    Tcb* tcb_yield = _b8OsWaitCurrentPid( TWF_TIMER );
    tcb_yield->wake_up_cycle = _CycCnt + _b8OsUsecToCycles( rs->sleep_time );

  // wake up a task that is waiting for semaphore.
  } else if( rs->req & REQ_SCHEDULE_AWAKE_THREAD_WAITING_FOR_SEMAPHORE ){
    // The woken thread runs at once; the poster's turn is not over -- it
    // carries on as soon as that thread blocks or yields, the two sharing
    // the poster's turn (TODO 141; before, the poster lost its turn).
    _b8OsInterruptTurn( TURN_SHARED );
    _b8OsAwakePid( _b8OsPickupThreadWaitingForSemaphore( rs->sid ) );
    // It won't get here

  // exit
  } else if( rs->req & REQ_SCHEDULE_EXIT_THREAD ){
    /*
      Reclaim the thread right here: its TCB slot and (if it came from the
      pool) its stack. Safe because everything below only touches other
      threads -- nothing reads the exiting thread's bridge (TcbGetBridge(),
      which lives on that stack) or calls _b8OsGetCurrentTcb() before
      _b8OsSwitchPidAndBackToUsr() replaces _CurrentPid; the SVC handler is
      running on the SVC stack, not on the one being freed.
    */
    Tcb* tcb_exit = _b8OsGetTcb( rs->pid );
    KPANIC( tcb_exit , "invalid exiting tcb" );
    KPANIC( rs->pid != _IdlePid , "idle thread must not exit" );
    ListErase( _ReadyTasksList , rs->pid );
    ListErase( _WaitingTasksList , rs->pid );
    _b8OsReleaseTcb( tcb_exit );
  }

  // Round robin over the ready threads (the timer tick preempts the current
  // thread the same way), else idle.
  _b8OsRunNextReady();
  // It won't get here
}

b8OsBridgeUsr2Svc* b8OsGetBridge(void){
  KPANIC( _b8OsGetCPSRMode() == USR_MODE , "it must be usr mode" );
  return  b8OsSysCall(B8_OS_SYSCALL_GET_BRIDGE,0,0,0,0,0,0);
}

static  int _b8OsIrqAttach(int irq,b8IrqHandler isr,void* arg){
  if( irq >= B8_IRQ_NUM_OF_INTERRUPTS ){
    return  _b8OsSetError( -EINVAL );
  }

  if(isr == NULL ){
    isr = _b8OsIrqUnexpectedIsr;
    arg = NULL;
  }

  if( _IrqInfo[ irq ].handler != _b8OsIrqUnexpectedIsr ){
    return  _b8OsSetError( -EINVAL );
  }

  _IrqInfo[ irq ].handler = isr;
  _IrqInfo[ irq ].arg     = arg;

  return B8_OS_OK;
}

#define B8_MIF_ADDR             (0xffffd000)
#define B8_MIF_DATAABORT_ADDR   _B8_REG(B8_MIF_ADDR + 0x00)

void  b8OsIrqDispatchEntry(void){
  const u32 irq = B8_PIC_IAR;
  B8_SYS_ASSERT( irq != 0 , "irq == 0" );
  if( irq == B8_IRQ_DABT ){
    b8SysPuts( "DATA ABORT" );
    b8SysPutCR();

    b8SysPuts( "MIF_STATUS=" );
    b8SysPutHex( B8_MIF_DATAABORT_ADDR );
    b8SysPutCR();

    b8SysHalt();
    return;

  } else if( irq == B8_IRQ_UNDF ){
    b8SysPuts( "UNDEFINED INSTRUCTION" );
    b8SysPutCR();
    b8SysHalt();
    return;

  } else if( irq >= B8_IRQ_NUM_OF_INTERRUPTS ){
    b8SysPuts( "invalid irq=0x" );
    b8SysPutHex( irq );
    b8SysPutCR();
    b8SysHalt();
    return;
  }
  b8IrqHandler isr = _IrqInfo[ irq ].handler;
  isr( irq , _IrqInfo[ irq ].arg );
}

int  b8OsIsRunning(void){
  return  _IsRunning;
}