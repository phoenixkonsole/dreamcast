/*
===============================================================================

	Dreamcast port: The Dark Mod includes everything through this one header.
	Here it leads to the headers of the engine in engine/neo.

===============================================================================
*/
#ifndef __TDM_PRECOMPILED_H__
#define __TDM_PRECOMPILED_H__

#include "sys/platform.h"

#include <climits>
#include <cassert>
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "idlib/Lib.h"
#include "idlib/Heap.h"
#include "idlib/Str.h"
#include "idlib/Token.h"
#include "idlib/Lexer.h"
#include "idlib/Parser.h"
#include "idlib/Base64.h"
#include "idlib/CmdArgs.h"
#include "idlib/BitMsg.h"
#include "idlib/Dict.h"
#include "idlib/LangDict.h"
#include "idlib/MapFile.h"
#include "idlib/Timer.h"
#include "idlib/containers/BinSearch.h"
#include "idlib/containers/BTree.h"
#include "idlib/containers/HashIndex.h"
#include "idlib/containers/HashTable.h"
#include "idlib/containers/Hierarchy.h"
#include "idlib/containers/LinkList.h"
#include "idlib/containers/List.h"
#include "idlib/containers/PlaneSet.h"
#include "idlib/containers/Queue.h"
#include "idlib/containers/Stack.h"
#include "idlib/containers/StaticList.h"
#include "idlib/containers/StrList.h"
#include "idlib/containers/StrPool.h"
#include "idlib/containers/VectorSet.h"
#include "idlib/math/Math.h"
#include "idlib/math/Random.h"
#include "idlib/math/Vector.h"
#include "idlib/math/Matrix.h"
#include "idlib/math/Angles.h"
#include "idlib/math/Quat.h"
#include "idlib/math/Rotation.h"
#include "idlib/math/Plane.h"
#include "idlib/math/Pluecker.h"
#include "idlib/math/Polynomial.h"
#include "idlib/math/Extrapolate.h"
#include "idlib/math/Interpolate.h"
#include "idlib/math/Curve.h"
#include "idlib/math/Ode.h"
#include "idlib/math/Lcp.h"
#include "idlib/math/Simd.h"
#include "idlib/bv/Sphere.h"
#include "idlib/bv/Bounds.h"
#include "idlib/bv/Box.h"
#include "idlib/bv/Frustum.h"
#include "idlib/geometry/DrawVert.h"
#include "idlib/geometry/JointTransform.h"
#include "idlib/geometry/Winding.h"
#include "idlib/geometry/Winding2D.h"
#include "idlib/geometry/Surface.h"
#include "idlib/geometry/Surface_Patch.h"
#include "idlib/geometry/TraceModel.h"
#include "idlib/hashing/CRC32.h"
#include "idlib/hashing/MD4.h"
#include "idlib/hashing/MD5.h"

#include "framework/BuildDefines.h"
#include "framework/Licensee.h"
#include "framework/CmdSystem.h"
#include "framework/CVarSystem.h"
#include "framework/Common.h"
#include "framework/File.h"
#include "framework/FileSystem.h"
#include "framework/UsercmdGen.h"
#include "framework/Session.h"
#include "framework/KeyInput.h"
#include "framework/DeclManager.h"
#include "framework/DeclTable.h"
#include "framework/DeclSkin.h"
#include "framework/DeclEntityDef.h"
#include "framework/DeclFX.h"
#include "framework/DeclParticle.h"
#include "framework/DeclAF.h"

#include "renderer/Cinematic.h"
#include "renderer/Material.h"
#include "renderer/Model.h"
#include "renderer/ModelManager.h"
#include "renderer/RenderSystem.h"
#include "renderer/RenderWorld.h"
#include "sound/sound.h"
#include "framework/async/NetworkSystem.h"
#include "ui/ListGUI.h"
#include "ui/UserInterface.h"
#include "cm/CollisionModel.h"
#include "tools/compilers/aas/AASFile.h"
#include "tools/compilers/aas/AASFileManager.h"

#include "tdm_engine.h"
#include "Image.h"
#include "game/Game.h"
#include "game/Game_local.h"

#endif
