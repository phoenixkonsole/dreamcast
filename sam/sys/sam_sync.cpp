// The engine runs in one thread here, so its locks have nothing to do.
#include "Engine/StdH.h"
#include <Engine/Base/Synchronization.h>

CTCriticalSection::CTCriticalSection(void) : cs_pvObject(NULL), cs_iIndex(-2) {}
CTCriticalSection::~CTCriticalSection(void) {}
INDEX CTCriticalSection::Lock(void)      { return 1; }
INDEX CTCriticalSection::TryToLock(void) { return 1; }
INDEX CTCriticalSection::Unlock(void)    { return 0; }

CTSingleLock::CTSingleLock( CTCriticalSection *pcs, BOOL bLock) : sl_cs(*pcs), sl_bLocked(bLock), sl_iLastLockedIndex(-2) {}
CTSingleLock::~CTSingleLock(void) {}
void CTSingleLock::Lock(void)      { sl_bLocked = TRUE; }
BOOL CTSingleLock::TryToLock(void) { sl_bLocked = TRUE; return TRUE; }
BOOL CTSingleLock::IsLocked(void)  { return sl_bLocked; }
void CTSingleLock::Unlock(void)    { sl_bLocked = FALSE; }
