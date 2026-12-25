# file lists, from the CMakeLists.txt of the portable branch (TFE)

ENTITIES := Acid AirWave AmmoItem AmmoPack AnimationChanger AnimationHub ArmorItem BackgroundViewer BasicEffects \
  Beast BigHead BlendController BloodSpray Boneman Bouncer Bullet Camera CameraMarker CannonBall \
  Catman Copier Counter CrateRider CyborgBike Cyborg Damager Debris DestroyableArchitecture Devil \
  DevilMarker DevilProjectile DoorController Dragonman EffectMarker Effector Elemental EnemyBase \
  EnemyCounter EnemyDive EnemyFly EnemyMarker EnemyRunInto EnemySpawner EnvironmentBase \
  EnvironmentMarker Eruptor Eyeman Fish Fishman Flame FogMarker Gizmo Global GradientMarker \
  GravityMarker GravityRouter HazeMarker Headman HealthItem Huanman Item KeyItem Light Lightning \
  LightStyle Mamut Mamutman Mantaman Marker MessageHolder MessageItem MirrorMarker ModelDestruction \
  ModelHolder2 ModelHolder MovingBrush MovingBrushMarker MusicChanger MusicHolder NavigationMarker \
  ParticlesHolder Pendulum Pipebomb PlayerActionMarker PlayerAnimator Player PlayerMarker PlayerView \
  PlayerWeaponsEffects PlayerWeapons Projectile PyramidSpaceShip PyramidSpaceShipMarker Reminder \
  RobotDriving RobotFixed RobotFlying RollingStone Scorpman Ship ShipMarker SoundHolder \
  StormController Switch Teleport TouchField Trigger Twister VoiceHolder Walker Watcher WatchPlayers \
  Water WeaponItem Werebull Woman WorldBase WorldLink WorldSettingsController

ENGINE_SRC := Engine/Graphics/Gfx_PVR.cpp Engine/Engine.cpp Engine/Base/Anim.cpp Engine/Base/CRC.cpp Engine/Base/CRCTable.cpp \
  Engine/Base/Changeable.cpp Engine/Base/Console.cpp Engine/Base/Directory.cpp \
  Engine/Base/ErrorReporting.cpp Engine/Base/FileName.cpp Engine/Base/Input.cpp Engine/Base/Lists.cpp \
  Engine/Base/Memory.cpp Engine/Base/Profiling.cpp Engine/Base/ProgressHook.cpp \
  Engine/Base/Protection.cpp Engine/Base/Relations.cpp Engine/Base/ReplaceFile.cpp \
  Engine/Base/Serial.cpp Engine/Base/Shell.cpp Engine/Base/ShellTypes.cpp Engine/Base/Statistics.cpp \
  Engine/Base/Stream.cpp Engine/Base/Timer.cpp Engine/Base/Translation.cpp Engine/Base/Unzip.cpp \
  Engine/Base/Updateable.cpp Engine/Base/CTString.cpp Engine/Base/IFeel.cpp Engine/Brushes/Brush.cpp \
  Engine/Brushes/BrushIO.cpp Engine/Brushes/BrushShadows.cpp Engine/Brushes/BrushTriangularize.cpp \
  Engine/Brushes/BrushArchive.cpp Engine/Brushes/BrushImport.cpp Engine/Brushes/BrushMip.cpp \
  Engine/Brushes/BrushPolygon.cpp Engine/Brushes/BrushExport.cpp Engine/Brushes/BrushSector.cpp \
  Engine/Entities/Entity.cpp Engine/Entities/NearestPolygon.cpp Engine/Entities/EntityProperties.cpp \
  Engine/Entities/PlayerCharacter.cpp Engine/Entities/EntityClass.cpp \
  Engine/Entities/FieldBSPTesting.cpp Engine/Entities/EntityCollision.cpp \
  Engine/Entities/EntityCopying.cpp Engine/Entities/LastPositions.cpp \
  Engine/Math/Projection_Isometric.cpp Engine/Math/Object3D.cpp Engine/Math/Projection_Parallel.cpp \
  Engine/Math/Projection_Perspective.cpp Engine/Math/Float.cpp Engine/Math/Object3D_CSG.cpp \
  Engine/Math/Projection_Simple.cpp Engine/Math/Projection_Simple_DOUBLE.cpp Engine/Math/Functions.cpp \
  Engine/Math/ObjectSector.cpp Engine/Math/Placement.cpp Engine/Math/TextureMapping.cpp \
  Engine/Math/Geometry.cpp Engine/Math/Projection.cpp Engine/Math/Geometry_DOUBLE.cpp \
  Engine/Models/Model.cpp Engine/Models/RenderModel_View.cpp Engine/Models/Normals.cpp \
  Engine/Models/VertexGetting.cpp Engine/Models/RenderModel.cpp Engine/Models/MipMaker.cpp \
  Engine/Models/ModelProfile.cpp Engine/Models/RenderModel_Mask.cpp Engine/Light/LayerMaker.cpp \
  Engine/Light/LayerMixer.cpp Engine/Light/LightSource.cpp Engine/Graphics/Adapter.cpp \
  Engine/Graphics/Raster.cpp Engine/Graphics/GfxLibrary.cpp Engine/Graphics/Benchmark.cpp \
  Engine/Graphics/GfxProfile.cpp Engine/Graphics/Color.cpp Engine/Graphics/ShadowMap.cpp \
  Engine/Graphics/DepthCheck.cpp Engine/Graphics/Texture.cpp Engine/Graphics/DisplayMode.cpp \
  Engine/Graphics/TextureEffects.cpp Engine/Graphics/DrawPort.cpp Engine/Graphics/Gfx_wrapper.cpp \
  Engine/Graphics/DrawPort_Particles.cpp Engine/Graphics/Graphics.cpp Engine/Graphics/ViewPort.cpp \
  Engine/Graphics/DrawPort_RenderScene.cpp Engine/Graphics/ImageInfo.cpp Engine/Graphics/Fog.cpp \
  Engine/Graphics/MultiMonitor.cpp Engine/Graphics/Font.cpp Engine/Graphics/Shader.cpp \
  Engine/Graphics/Stereo.cpp Engine/Network/ActionBuffer.cpp Engine/Network/NetworkMessage.cpp \
  Engine/Network/Server.cpp Engine/Network/Buffer.cpp Engine/Network/NetworkProfile.cpp \
  Engine/Network/SessionState.cpp Engine/Network/PlayerBuffer.cpp Engine/Network/MessageDispatcher.cpp \
  Engine/Network/PlayerSource.cpp Engine/Network/Compression.cpp Engine/Network/Network.cpp \
  Engine/Network/PlayerTarget.cpp Engine/Network/CPacket.cpp Engine/Network/ClientInterface.cpp \
  Engine/Network/CommunicationInterface.cpp Engine/Network/Diff.cpp Engine/GameAgent/GameAgent.cpp \
  Engine/Terrain/ArrayHolder.cpp Engine/Terrain/Terrain.cpp Engine/Terrain/TerrainArchive.cpp \
  Engine/Terrain/TerrainEditing.cpp Engine/Terrain/TerrainLayer.cpp Engine/Terrain/TerrainMisc.cpp \
  Engine/Terrain/TerrainRayCasting.cpp Engine/Terrain/TerrainRender.cpp Engine/Terrain/TerrainTile.cpp \
  Engine/Rendering/Render.cpp Engine/Rendering/RenderProfile.cpp Engine/Rendering/SelectOnRender.cpp \
  Engine/Ska/AnimSet.cpp Engine/Ska/RMRender.cpp Engine/Ska/Skeleton.cpp Engine/Ska/ModelInstance.cpp \
  Engine/Ska/StringTable.cpp Engine/Ska/Mesh.cpp Engine/Ska/RMRenderMask.cpp \
  Engine/Sound/SoundDecoder.cpp Engine/Sound/SoundObject.cpp Engine/Sound/SoundLibrary.cpp \
  Engine/Sound/SoundProfile.cpp Engine/Sound/SoundData.cpp Engine/Sound/Wave.cpp \
  Engine/Sound/SoundMixer.cpp Engine/Templates/Stock_CAnimData.cpp Engine/Templates/Stock_CAnimSet.cpp \
  Engine/Templates/Stock_CEntityClass.cpp Engine/Templates/Stock_CMesh.cpp \
  Engine/Templates/Stock_CModelData.cpp Engine/Templates/Stock_CSkeleton.cpp \
  Engine/Templates/Stock_CSoundData.cpp Engine/Templates/Stock_CTextureData.cpp \
  Engine/Templates/Stock_CShader.cpp Engine/Templates/NameTable_CTFileName.cpp \
  Engine/Templates/NameTable_CTranslationPair.cpp Engine/Templates/BSP.cpp Engine/World/WorldCSG.cpp \
  Engine/World/PhysicsProfile.cpp Engine/World/WorldCollision.cpp Engine/World/WorldIO.cpp \
  Engine/World/WorldRayCasting.cpp Engine/World/World.cpp Engine/World/WorldCollisionGrid.cpp \
  Engine/World/WorldEditingProfile.cpp

GAME_SRC := GameMP/Camera.cpp GameMP/CompMessage.cpp GameMP/CompModels.cpp GameMP/Computer.cpp \
  GameMP/Console.cpp GameMP/Controls.cpp GameMP/Game.cpp GameMP/LCDDrawing.cpp GameMP/LoadingHook.cpp \
  GameMP/Map.cpp GameMP/SessionProperties.cpp GameMP/WEDInterface.cpp
