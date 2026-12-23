/*
 * Doom 3 Dreamcast port - threads, critical sections and events.
 *
 * Replacement for engine/neo/sys/threads.cpp (SDL) using the POSIX threads
 * KallistiOS provides. Semantics are identical to the original: one mutex
 * per critical section, events share CRITICAL_SECTION_SYS, and an event
 * raised while nobody waits stays raised until the next wait.
 *
 * xthreadInfo::threadHandle is an opaque SDL_Thread* in sys_public.h; here
 * it points to a heap-allocated pthread_t.
 *
 * Licensed under the GPL v3 like the engine it belongs to.
 */

#include <pthread.h>
#include <unistd.h>
#ifndef DC_HOST_ANALYSIS
#include <kos/thread.h>
#endif

#include "sys/platform.h"
#include "framework/Common.h"
#include "sys/sys_public.h"

static pthread_mutex_t	mutex[MAX_CRITICAL_SECTIONS];
static pthread_cond_t	cond[MAX_TRIGGER_EVENTS];
static bool				signaled[MAX_TRIGGER_EVENTS];
static bool				waiting[MAX_TRIGGER_EVENTS];

static xthreadInfo		*thread[MAX_THREADS];
static int				thread_count = 0;

static bool				mainThreadIDset = false;
static pthread_t		mainThreadID;

static unsigned long ThreadIdOf( pthread_t t ) {
	return (unsigned long)(uintptr_t)t;
}

void Sys_Sleep( int msec ) {
#ifdef DC_HOST_ANALYSIS
	usleep( msec * 1000 );
#else
	thd_sleep( msec );
#endif
}

void Sys_InitThreads() {
	mainThreadID = pthread_self();
	mainThreadIDset = true;

	for ( int i = 0; i < MAX_CRITICAL_SECTIONS; i++ ) {
		if ( pthread_mutex_init( &mutex[i], NULL ) != 0 ) {
			Sys_Printf( "ERROR: pthread_mutex_init failed\n" );
		}
	}
	for ( int i = 0; i < MAX_TRIGGER_EVENTS; i++ ) {
		if ( pthread_cond_init( &cond[i], NULL ) != 0 ) {
			Sys_Printf( "ERROR: pthread_cond_init failed\n" );
		}
		signaled[i] = false;
		waiting[i] = false;
	}
	for ( int i = 0; i < MAX_THREADS; i++ ) {
		thread[i] = NULL;
	}
	thread_count = 0;
}

void Sys_ShutdownThreads() {
	// threads still running are not killed: KallistiOS has no safe way to do
	// that, and the engine destroys its threads before shutting down
	for ( int i = 0; i < MAX_TRIGGER_EVENTS; i++ ) {
		pthread_cond_destroy( &cond[i] );
		signaled[i] = false;
		waiting[i] = false;
	}
	for ( int i = 0; i < MAX_CRITICAL_SECTIONS; i++ ) {
		pthread_mutex_destroy( &mutex[i] );
	}
}

void Sys_EnterCriticalSection( int index ) {
	assert( index >= 0 && index < MAX_CRITICAL_SECTIONS );
	if ( pthread_mutex_lock( &mutex[index] ) != 0 ) {
		common->Error( "ERROR: pthread_mutex_lock failed\n" );
	}
}

void Sys_LeaveCriticalSection( int index ) {
	assert( index >= 0 && index < MAX_CRITICAL_SECTIONS );
	if ( pthread_mutex_unlock( &mutex[index] ) != 0 ) {
		common->Error( "ERROR: pthread_mutex_unlock failed\n" );
	}
}

void Sys_WaitForEvent( int index ) {
	assert( index >= 0 && index < MAX_TRIGGER_EVENTS );
	Sys_EnterCriticalSection( CRITICAL_SECTION_SYS );
	assert( !waiting[index] );
	if ( signaled[index] ) {
		signaled[index] = false;
	} else {
		waiting[index] = true;
		if ( pthread_cond_wait( &cond[index], &mutex[CRITICAL_SECTION_SYS] ) != 0 ) {
			common->Error( "ERROR: pthread_cond_wait failed\n" );
		}
		waiting[index] = false;
	}
	Sys_LeaveCriticalSection( CRITICAL_SECTION_SYS );
}

void Sys_TriggerEvent( int index ) {
	assert( index >= 0 && index < MAX_TRIGGER_EVENTS );
	Sys_EnterCriticalSection( CRITICAL_SECTION_SYS );
	if ( waiting[index] ) {
		if ( pthread_cond_signal( &cond[index] ) != 0 ) {
			common->Error( "ERROR: pthread_cond_signal failed\n" );
		}
	} else {
		signaled[index] = true;
	}
	Sys_LeaveCriticalSection( CRITICAL_SECTION_SYS );
}

struct dcThreadStart {
	xthread_t	function;
	void		*parms;
};

static void *ThreadTrampoline( void *arg ) {
	dcThreadStart start = *(dcThreadStart *)arg;
	delete (dcThreadStart *)arg;
	return (void *)(intptr_t)start.function( start.parms );
}

void Sys_CreateThread( xthread_t function, void *parms, xthreadInfo &info, const char *name ) {
#ifdef DC_WASM
	return;		// WASI has no threads, the script compiler needs none
#endif
	Sys_EnterCriticalSection();

	pthread_t *t = new pthread_t;
	dcThreadStart *start = new dcThreadStart;
	start->function = function;
	start->parms = parms;
	if ( pthread_create( t, NULL, ThreadTrampoline, start ) != 0 ) {
		delete start;
		delete t;
		Sys_LeaveCriticalSection();
		common->Error( "ERROR: pthread_create for '%s' failed\n", name );
		return;
	}

	info.name = name;
	info.threadHandle = (SDL_Thread *)t;
	info.threadId = ThreadIdOf( *t );

	if ( thread_count < MAX_THREADS ) {
		thread[thread_count++] = &info;
	} else {
		common->DPrintf( "WARNING: MAX_THREADS reached\n" );
	}

	Sys_LeaveCriticalSection();
}

void Sys_DestroyThread( xthreadInfo &info ) {
	assert( info.threadHandle );
	pthread_t *t = (pthread_t *)info.threadHandle;
	pthread_join( *t, NULL );
	delete t;

	info.name = NULL;
	info.threadHandle = NULL;
	info.threadId = 0;

	Sys_EnterCriticalSection();
	for ( int i = 0; i < thread_count; i++ ) {
		if ( &info == thread[i] ) {
			for ( int j = i + 1; j < thread_count; j++ ) {
				thread[j - 1] = thread[j];
			}
			thread[--thread_count] = NULL;
			break;
		}
	}
	Sys_LeaveCriticalSection();
}

const char *Sys_GetThreadName( int *index ) {
	Sys_EnterCriticalSection();
	unsigned long id = ThreadIdOf( pthread_self() );
	for ( int i = 0; i < thread_count; i++ ) {
		if ( id == thread[i]->threadId ) {
			if ( index ) {
				*index = i;
			}
			const char *name = thread[i]->name;
			Sys_LeaveCriticalSection();
			return name;
		}
	}
	if ( index ) {
		*index = -1;
	}
	Sys_LeaveCriticalSection();
	return "main";
}

bool Sys_IsMainThread() {
	if ( mainThreadIDset ) {
		return pthread_equal( pthread_self(), mainThreadID ) != 0;
	}
	return true;
}
