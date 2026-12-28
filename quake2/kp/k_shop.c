/* The Pawn-O-Matic. GPL-2.0-or-later. */
#include "k_local.h"

static const struct { const char *name, *item; int count, price, mod; const char *say; int says; } goods[] = {
	{ "Bullets (20)", "ammo_bullets", 20, 10, 0, "ammo_bullets", 2 },
	{ "Shells (10)", "ammo_shells", 10, 20, 0, "ammo_shotgun", 2 },
	{ "Medical kit", NULL, 50, 25, 0, "medkit", 2 },
	{ "Pistol", "weapon_pistol", 1, 50, 0, "weapon", 9 },
	{ "Shotgun", "weapon_shotgun", 1, 150, 0, "weapon", 9 },
	{ "Silencer", "weapon_silencer", 1, 40, 0, "mod_silence", 2 },
	{ "Faster fire", NULL, 0, 75, M_ROF, "mod_rof", 2 },
	{ "Larger clip", NULL, 0, 40, M_RELOAD, "mod_reload", 2 },
	{ "Magnum", NULL, 0, 80, M_MAGNUM, "mod_magnum", 2 },
	{ "Leave", NULL, 0, 0, 0 } };
#define GOODS (int)(sizeof(goods)/sizeof(goods[0]))

static void Sharky (edict_t *p, const char *sound)
{
	int i;
	for (i=maxclients->value+1 ; i<globals.num_edicts ; i++)
		if (g_edicts[i].inuse && KP(&g_edicts[i])->name && !Q_stricmp (KP(&g_edicts[i])->name, "sharky"))
		{
			K_Say (&g_edicts[i], sound, 1);
			KP(&g_edicts[i])->noticed = level.time + 5;
			return;
		}
	K_Say (p, sound, 1);
}
void K_ShopLayout (edict_t *p)
{
	char s[1024];
	int i, n;
	n = Com_sprintf2 (s, sizeof(s), "xv 88 yv 30 string2 \"PAWN-O-MATIC\" xv 88 yv 42 string \"You have $%d\" ", p->client->pers.kp.cash);
	for (i=0 ; i<GOODS ; i++)
	{
		n += Com_sprintf2 (s + n, sizeof(s) - n, "yv %d xv 64 %s \"%c %-13s", 60 + i * 12, i == p->client->kp_shop.at ? "string2" : "string",
			i == p->client->kp_shop.at ? '>' : ' ', goods[i].name);
		n += Com_sprintf2 (s + n, sizeof(s) - n, goods[i].price ? "$%4d\" " : "\" ", goods[i].price);
	}
	gi.WriteByte (svc_layout);
	gi.WriteString (s);
	gi.unicast (p, true);
}
void K_ShopOpen (edict_t *p, edict_t *keeper)
{
	if (p->client->kp_shop.keeper)
		return;
	p->client->kp_shop.keeper = keeper;
	p->client->kp_shop.at = 0;
	p->client->kp_shop.held = 1;
	VectorClear (p->velocity);
	gi.sound (p, CHAN_ITEM, gi.soundindex ("world/pawnomatic/menu.wav"), 1, ATTN_NORM, 0);
	K_ShopLayout (p);
}
static void Close (edict_t *p)
{
	p->client->kp_shop.keeper = NULL;
	Sharky (p, va("world/pawnomatic/leave%d", 1 + (rand () & 1)));
}
static void Buy (edict_t *p)
{
	kpers_t *k = &p->client->pers.kp;
	int i = p->client->kp_shop.at, *inv = p->client->pers.inventory;
	gitem_t *it = goods[i].item ? FindItemByClassname ((char *)goods[i].item) : NULL;
	if (i == GOODS - 1)
	{
		Close (p);
		return;
	}
	if (goods[i].mod ? k->mods & goods[i].mod : it && it->flags & IT_WEAPON && inv[ITEM_INDEX(it)])
	{
		Sharky (p, va("world/pawnomatic/alreadyhave%d", 1 + (rand () & 1)));
		return;
	}
	if ((goods[i].mod || i == 5) && !inv[ITEM_INDEX(FindItem ("Pistol"))])
	{
		Sharky (p, va("world/pawnomatic/mod_nowork%d", 1 + (rand () & 1)));
		return;
	}
	if (k->cash < goods[i].price)
	{
		Sharky (p, va("world/pawnomatic/stock_cash%d", 1 + (rand () & 1)));
		return;
	}
	if (goods[i].mod)
		k->mods |= goods[i].mod;
	else if (!it)
	{
		if (p->health >= p->max_health)
		{
			Sharky (p, va("world/pawnomatic/fullup%d", 1 + (rand () & 3)));
			return;
		}
		p->health = p->health + goods[i].count > p->max_health ? p->max_health : p->health + goods[i].count;
	}
	else if (it->flags & IT_AMMO)
	{
		if (!Add_Ammo (p, it, goods[i].count))
		{
			Sharky (p, va("world/pawnomatic/maxed%d", 1 + (rand () & 1)));
			return;
		}
	}
	else
	{
		inv[ITEM_INDEX(it)] = 1;
		if (i == 5)
			k->silencer = 30;
		else if (it->ammo)
			Add_Ammo (p, FindItem (it->ammo), i == 3 ? 10 : 5);
	}
	k->cash -= goods[i].price;
	gi.sound (p, CHAN_ITEM, gi.soundindex ("world/pawnomatic/register.wav"), 1, ATTN_NORM, 0);
	Sharky (p, va("world/pawnomatic/%s%d", goods[i].say, 1 + rand () % goods[i].says));
	K_ShopLayout (p);
}
/* with each command of the player while the shop is open; key: 1 up, 2 down, 3 buy, 4 leave */
qboolean K_ShopKey (edict_t *p, int key)
{
	kshop_t *s = &p->client->kp_shop;
	if (!s->keeper)
		return false;
	if (!key)
		s->held = 0;
	if (!key || s->held == key)
		return true;
	if (s->held && key == 3)
		return true;
	s->held = key;
	switch (key)
	{
	case 1: s->at = (s->at + GOODS - 1) % GOODS; break;
	case 2: s->at = (s->at + 1) % GOODS; break;
	case 3: Buy (p); return true;
	case 4: Close (p); return true;
	}
	gi.sound (p, CHAN_ITEM, gi.soundindex ("misc/menu2.wav"), 1, ATTN_NORM, 0);
	K_ShopLayout (p);
	return true;
}
