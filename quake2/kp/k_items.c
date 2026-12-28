/* Things to pick up. The list takes the place of the one in g_items.c. GPL-2.0-or-later. */
#include "k_local.h"

qboolean Pickup_Weapon (edict_t *ent, edict_t *other);
void Use_Weapon (edict_t *ent, gitem_t *inv);
void Drop_Weapon (edict_t *ent, gitem_t *inv);
qboolean Pickup_Key (edict_t *ent, edict_t *other);
void Drop_General (edict_t *ent, gitem_t *item);
void Drop_Ammo (edict_t *ent, gitem_t *item);
void K_WeaponThink (edict_t *ent);

static qboolean Again (edict_t *ent)     /* against each other the things come back */
{
	if (deathmatch->value && !(ent->spawnflags & DROPPED_ITEM))
		SetRespawn (ent, 20);
	return true;
}
static qboolean Cash (edict_t *ent, edict_t *other)
{
	int n = ent->kp.cash ? ent->kp.cash : ent->count ? ent->count : 10;
	other->client->pers.kp.cash += n;
	return true;
}
static qboolean Health (edict_t *ent, edict_t *other)
{
	if (other->health >= other->max_health)
		return false;
	other->health += ent->item->quantity;
	if (other->health > other->max_health)
		other->health = other->max_health;
	return Again (ent);
}
static qboolean Ammo (edict_t *ent, edict_t *other) { return Add_Ammo (other, ent->item, ent->count ? ent->count : ent->item->quantity) && Again (ent); }
static qboolean Thing (edict_t *ent, edict_t *other)
{
	other->client->pers.inventory[ITEM_INDEX(ent->item)]++;
	return true;
}
static void Light (edict_t *ent, gitem_t *item)
{
	ent->client->pers.kp.light = !ent->client->pers.kp.light;
	gi.sound (ent, CHAN_ITEM, gi.soundindex ("world/switches/butn2.wav"), 1, ATTN_NORM, 0);
}
#define KEY(n, model, pic) { "key_key" #n, Pickup_Key, NULL, NULL, NULL, "world/pickups/keys.wav", model, EF_ROTATE, NULL, pic, "Key", 2, 0, NULL, IT_KEY, 0, NULL, n, "" }
#define KA "models/pu_icon/key/key_a.md2"
#define KB "models/pu_icon/key/key_b.md2"
#define KC "models/pu_icon/key/key_c.md2"
gitem_t itemlist[] = {
	{ NULL },
	{ "weapon_pipe", Pickup_Weapon, Use_Weapon, NULL, K_WeaponThink, "misc/w_pkup.wav", "models/pu_icon/crowbar/tris.md2", EF_ROTATE,
		"models/weapons/blakjak/blakjak.mdx", "h_cbar", "Pipe", 0, 0, NULL, IT_WEAPON, W_PIPE, NULL, 0, "" },
	{ "weapon_crowbar", Pickup_Weapon, Use_Weapon, NULL, K_WeaponThink, "misc/w_pkup.wav", "models/pu_icon/crowbar/tris.md2", EF_ROTATE,
		"models/weapons/crowbar/crowbar.mdx", "h_cbar", "Crowbar", 0, 0, NULL, IT_WEAPON, W_CROWBAR, NULL, 0, "" },
	{ "weapon_pistol", Pickup_Weapon, Use_Weapon, Drop_Weapon, K_WeaponThink, "misc/w_pkup.wav", "models/weapons/g_pistol/tris.md2", EF_ROTATE,
		"models/weapons/v_colt/pistol.mdx", "h_pistol", "Pistol", 0, 1, "Bullets", IT_WEAPON, W_PISTOL, NULL, 0, "" },
	{ "weapon_silencer", Pickup_Weapon, Use_Weapon, NULL, K_WeaponThink, "misc/w_pkup.wav", "models/pu_icon/silencer/tris.md2", EF_ROTATE,
		"models/weapons/silencer_mdx/pistol.mdx", "h_silencer", "Silencer", 0, 1, "Bullets", IT_WEAPON, W_SILENCED, NULL, 0, "" },
	{ "weapon_shotgun", Pickup_Weapon, Use_Weapon, Drop_Weapon, K_WeaponThink, "misc/w_pkup.wav", "models/weapons/g_shotgun/tris.md2", EF_ROTATE,
		"models/weapons/shotgun/shotgun.mdx", "h_shotgun", "Shotgun", 0, 1, "Shells", IT_WEAPON, W_SHOTGUN, NULL, 0, "" },
	{ "weapon_flamethrower", Pickup_Weapon, Use_Weapon, Drop_Weapon, K_WeaponThink, "misc/w_pkup.wav", "models/weapons/g_flamegun/gun.md2", EF_ROTATE,
		"models/weapons/v_flamegun/flamegun.mdx", "h_flamethrower", "Flamethrower", 0, 1, "Gas", IT_WEAPON, W_FLAME, NULL, 0, "" },
	{ "ammo_bullets", Ammo, NULL, Drop_Ammo, NULL, "world/pickups/ammo.wav", "models/pu_icon/pclip/tris.md2", EF_ROTATE, NULL, "h_bullet", "Bullets", 3, 20, NULL, IT_AMMO, 0, NULL, AMMO_BULLETS, "" },
	{ "ammo_shells", Ammo, NULL, Drop_Ammo, NULL, "world/pickups/shells.wav", "models/pu_icon/shotgun_shell/tris.md2", EF_ROTATE, NULL, "h_shots", "Shells", 3, 10, NULL, IT_AMMO, 0, NULL, AMMO_SHELLS, "" },
	{ "ammo_flametank", Ammo, NULL, Drop_Ammo, NULL, "world/pickups/ammo.wav", "models/pu_icon/flametank/tris.md2", EF_ROTATE, NULL, "h_ftank", "Gas", 3, 50, NULL, IT_AMMO, 0, NULL, AMMO_CELLS, "" },
	{ "item_health_sm", Health, NULL, NULL, NULL, "world/pickups/health.wav", "models/pu_icon/health_s/tris.md2", EF_ROTATE, NULL, "h_smed", "Health", 3, 25, NULL, 0, 0, NULL, 0, "" },
	{ "item_health_lg", Health, NULL, NULL, NULL, "world/pickups/health.wav", "models/pu_icon/health/tris.md2", EF_ROTATE, NULL, "h_lmed", "Health", 3, 50, NULL, 0, 0, NULL, 0, "" },
	{ "item_cashroll", Cash, NULL, NULL, NULL, "world/pickups/cash.wav", "models/pu_icon/money/money_sm.md2", EF_ROTATE, NULL, "h_money", "Cash", 3, 10, NULL, 0, 0, NULL, 0, "" },
	{ "item_cashbagsmall", Cash, NULL, NULL, NULL, "world/pickups/cash.wav", "models/pu_icon/money/money_lg.md2", EF_ROTATE, NULL, "h_money", "Cash", 3, 50, NULL, 0, 0, NULL, 0, "" },
	{ "item_flashlight", Thing, Light, NULL, NULL, "world/pickups/generic.wav", "models/pu_icon/f_light/tris.md2", EF_ROTATE, NULL, "h_flashl", "Flashlight", 0, 0, NULL, 0, 0, NULL, 0, "" },
	{ "item_coil", Thing, NULL, NULL, NULL, "world/pickups/coil.wav", "models/pu_icon/coil/tris.md2", EF_ROTATE, NULL, "h_coil", "Coil", 0, 0, NULL, IT_KEY, 0, NULL, 0, "" },
	{ "item_battery", Thing, NULL, NULL, NULL, "world/pickups/generic.wav", "models/pu_icon/battery/tris.md2", EF_ROTATE, NULL, "h_bat", "Battery", 0, 0, NULL, IT_KEY, 0, NULL, 0, "" },
	{ "item_watch", Thing, NULL, NULL, NULL, "world/pickups/generic.wav", "models/pu_icon/watch/tris.md2", EF_ROTATE, NULL, "h_watch", "Watch", 0, 0, NULL, IT_KEY, 0, NULL, 0, "" },
	KEY(1, KA, "h_key_a"), KEY(2, KB, "h_key_b"), KEY(3, KC, "h_key_c"), KEY(4, KA, "h_key_a"), KEY(5, KB, "h_key_b"), KEY(6, KC, "h_key_c"), KEY(7, KA, "h_key_a"),
	{ NULL }
};
void InitItems (void) { game.num_items = sizeof(itemlist)/sizeof(itemlist[0]) - 1; }
void SetItemNames (void)
{
	int i;
	for (i=1 ; i<game.num_items ; i++)
	{
		gi.configstring (CS_ITEMS+i, itemlist[i].pickup_name);
		gi.imageindex (itemlist[i].icon);
	}
}
