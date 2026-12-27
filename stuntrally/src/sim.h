/* (c) 2026 Pascal Papara, GPL v3 */
#pragma once
#include "cardynamics.h"
void sim_step(CARDYNAMICS &cd, const COLLISION_WORLD &world, float dt);
extern float sim_gravity;
void sim_fluids(CARDYNAMICS &cd, Scene &scene);
bool sim_car(CARDYNAMICS &cd, GAME &game, const std::string &path, SETTINGS &set, Scene &scene, FluidsXml &fluids, COLLISION_WORLD &world, const float at[3], const float rot[4]);
void sim_place(CARDYNAMICS &cd, const float at[3], const float rot[4], const float *vel = nullptr, const float *omega = nullptr);      /* at: the centre of mass; without vel everything stands still */
