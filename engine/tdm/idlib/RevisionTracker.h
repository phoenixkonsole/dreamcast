/*****************************************************************************
                    The Dark Mod GPL Source Code
 
 This file is part of the The Dark Mod Source Code, originally based 
 on the Doom 3 GPL Source Code as published in 2011.
 
 The Dark Mod Source Code is free software: you can redistribute it 
 and/or modify it under the terms of the GNU General Public License as 
 published by the Free Software Foundation, either version 3 of the License, 
 or (at your option) any later version. For details, see LICENSE.TXT.
 
 Project: The Dark Mod (http://www.thedarkmod.com/)
 
 $Revision$ (Revision of last commit) 
 $Date$ (Date of last commit)
 $Author$ (Author of last commit)
 
******************************************************************************/
#ifndef __TDM_REVISION_TRACKER_H__
#define __TDM_REVISION_TRACKER_H__

// The original collects the newest revision of its files, with a static object
// in each of the 240 of them, to tell savegames of different builds apart.
// This is the number of the 2.00 release.
#define TDM_CODE_REVISION	5777

class RevisionTracker {
public:
	int							GetHighestRevision( void ) const { return TDM_CODE_REVISION; }
	static RevisionTracker &	Instance( void ) { static RevisionTracker r; return r; }
};

#define RegisterVersionedFile( id )		true

#endif /* !__TDM_REVISION_TRACKER_H__ */
