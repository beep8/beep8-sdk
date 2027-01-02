#include <stdio.h>
#include <beep8.h>
#include <list>
#include <cobj.h>
#include <handle.h>

using namespace std;

static  u32 id_cobj = 1;

#define N_MAX_PRIORITY  (3)
static  list< HObj >  _list_hobjs[ N_MAX_PRIORITY ];

#define N_COBJ_LIST (1<<5)
static  list< CObj* > _list_all_cobj[ N_COBJ_LIST ];

static s32 _cnt_pause = 0;

// True while CObjHolder_Step() is iterating _list_hobjs.
static bool _in_step = false;

// Objects discarded by a CObjHolder_Reset() during Step(), deleted at its end.
static list< CObj* > _list_doomed;

void  CObj::Step(){
  this->vOnStep();
}
void  CObj::Draw( b8PpuCmd* cmd_ ){
  this->vOnDraw( cmd_ );
}
void  CObj::Touch(){
  this->vOnTouch();
}

CObj::CObj(){
  _id_cobj = id_cobj++;
  _list_all_cobj[ _id_cobj & (N_COBJ_LIST-1) ].push_back( this );
}

CObj::~CObj(){
  // Safe for a direct `delete` too: unregister so CObjHolder_Reset() never
  // double-deletes, and release the handle if it is still alive.
  _list_all_cobj[ _id_cobj & (N_COBJ_LIST-1) ].remove( this );
  _list_doomed.remove( this );
  if( _hObj != HANDLE_NULL && Handle_IsAlive( _hObj ) ){
    Handle_Remove( _hObj );
  }
  _hObj = HANDLE_NULL;
}

void  CObjHolder_Reset(){
  u32 ii;
  id_cobj = 1;
  _cnt_pause = 0;

  if( _in_step ){
    // The caller may be one of these objects and Step() is iterating
    // _list_hobjs, so only release the handles now (which skips them for the
    // rest of this Step) and delete later. Objects created from here on stay.
    for( ii=0 ; ii < N_COBJ_LIST ; ++ii ){
      for( CObj* obj : _list_all_cobj[ ii ] ){
        if( Handle_IsAlive( obj->GetHandle() ) ) Handle_Remove( obj->GetHandle() );
        obj->SetHandle( HANDLE_NULL );
      }
      _list_doomed.splice( _list_doomed.end(), _list_all_cobj[ ii ] );
    }
    // Blank the entries in place (iterators stay valid; gc erases them), so
    // that a following Handle_Reset() cannot make them alias new handles.
    for( ii=0 ; ii < N_MAX_PRIORITY ; ++ii ){
      for( HObj& h : _list_hobjs[ ii ] ) h = HANDLE_NULL;
    }
    return;
  }

  for( ii=0 ; ii < N_MAX_PRIORITY ; ++ii){
    _list_hobjs[ ii ].clear();
  }

  for( ii=0 ; ii < N_COBJ_LIST ; ++ii ){
    // ~CObj() unlinks itself from the list, so always take the front.
    while( !_list_all_cobj[ ii ].empty() ){
      delete _list_all_cobj[ ii ].front();
    }
  }
}

HObj CObjHolder_Entry( CObj* obj , u32 priority ){
  _ASSERT( priority < N_MAX_PRIORITY , "invalid priority" );
  _ASSERT( obj , "obj is nullptr" );
  _ASSERT( obj->GetHandle() == 0 , "already entried" );

  HObj hObj = Handle_Entry( obj );
  _list_hobjs[ priority ].push_back( hObj );
  obj->SetPriority( priority );
  obj->SetHandle( hObj );
  return  hObj;
}

void  CObjHolder_Remove( HObj hObj ){
  if( !Handle_IsAlive( hObj ) ) return;

  CObj* obj = static_cast< CObj* >( Handle_GetPointer( hObj ) );
  // Erasing here would invalidate CObjHolder_Step()'s iterator. Releasing the
  // handle below is enough: Step() skips dead handles and erases them in its gc.
  if( !_in_step ) _list_hobjs[ obj->GetPriority() ].remove( hObj );

  // Unregister only: the caller still owns the object and must delete it.
  // Release the handle and the global registration here so neither leaks.
  Handle_Remove( hObj );
  obj->SetHandle( HANDLE_NULL );
  _list_all_cobj[ obj->GetId() & (N_COBJ_LIST-1) ].remove( obj );
}

void  CObjHolder_Enum( std::vector< HObj >& dest_ , u32 prio_ , u32 type_id_ ){
  dest_.clear();
  list< HObj >::iterator it;
  list< HObj >& lst = _list_hobjs[ prio_ ];
  for( it = lst.begin() ; it != lst.end() ; ++it){
    CObj* obj = static_cast< CObj* >( Handle_GetPointer( *it ) );
    if( !obj ) continue;
    if( false ==  obj->IsTypeOf( type_id_ ) ) continue;
    dest_.push_back( *it );
  }
}

void  CObjHolder_Step( b8PpuCmd* cmd_ ){
  list< HObj >::iterator it;
  _in_step = true;
  if( _cnt_pause <= 0 ){
    // step
    for( u32 prio=0 ; prio < N_MAX_PRIORITY ; ++prio){
      list< HObj >& lst = _list_hobjs[ prio ];
      for( it = lst.begin() ; it != lst.end() ; ++it){
        CObj* obj = static_cast< CObj* >( Handle_GetPointer( *it ) );
        if( !obj )  continue;
        // Count first: vOnStep() may remove and delete obj.
        obj->_cnt_step_called++;
        obj->Step();
      }
    }

    // touch
    for( u32 prio=0 ; prio < N_MAX_PRIORITY ; ++prio){
      list< HObj >& lst = _list_hobjs[ prio ];
      for( it = lst.begin() ; it != lst.end() ; ++it ){
        CObj* obj = static_cast< CObj* >( Handle_GetPointer( *it ) );
        if( !obj )  continue;
        if( 0 == obj->_cnt_step_called ) continue;
        obj->Touch();
      }
    }
  }
  --_cnt_pause;

  // draw
  for( u32 prio=0 ; prio < N_MAX_PRIORITY ; ++prio){
    list< HObj >& lst = _list_hobjs[ prio ];
    for( it = lst.begin() ; it != lst.end() ; ++it ){
      CObj* obj = static_cast< CObj* >( Handle_GetPointer( *it ) );
      if( !obj )  continue;
      if( 0 == obj->_cnt_step_called ) continue;
      obj->Draw( cmd_ );
    }
  }

  // gc
  for( u32 prio=0 ; prio < N_MAX_PRIORITY ; ++prio){
    list< HObj >& lst = _list_hobjs[ prio ];
    it = lst.begin();
    while( it != lst.end() ){
      CObj* obj = static_cast< CObj* >( Handle_GetPointer( *it ) );
      if( !obj ){                 // already deleted directly by the user
        it = lst.erase( it );
      } else if( obj->IsReqKill() ){
        delete obj;               // ~CObj() releases the handle + global entry
        it = lst.erase( it );
      } else {
        ++it;
      }
    }
  }

  // Deferred CObjHolder_Reset(). ~CObj() unlinks itself, so take the front.
  // Still _in_step: a destructor calling Reset() again only queues more.
  while( !_list_doomed.empty() ){
    delete _list_doomed.front();
  }
  _in_step = false;
}

void  CObjHolder_Pause( s32 cnt_pause_ ){
  _cnt_pause = cnt_pause_;
}

CObj* cobj( HObj hObj ){
  if( !Handle_IsAlive( hObj ) ) return nullptr;
  return  static_cast< CObj* >( Handle_GetPointer( hObj ) );
}