/* Sparks, smoke, blood: k_client.c draws them. The game calls it at once, as both are one program. */
void KF_Muzzle (const vec3_t at, int own);
void KF_Hit (const vec3_t at, const vec3_t normal, int how);        /* 0 wall, 1 metal, 2 wood */
void KF_Blood (const vec3_t at, const vec3_t dir, int amount);
void KF_Smoke (const vec3_t at, float size, float time);
void KF_Explosion (const vec3_t at, float size);
void KF_Flame (const vec3_t at, const vec3_t dir);
void KF_Sparks (const vec3_t at, const vec3_t dir, int count);
