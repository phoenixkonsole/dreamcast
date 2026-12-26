"""Fetches The Dark Mod 2.0, the version the port is based on. (c) 2026 Pascal Papara. GPL v3.

The Dark Mod is a free game. Its files come unchanged from the servers its
own installer uses (tdm_installer.ini) straight to the computer of the
player; this program does not contain or pass on any of them. The player has
to accept the licence that comes with it. Only game data is fetched, nothing
of it is run.
"""

from __future__ import annotations

import os
import zipfile

from . import demo
from .build import Cancelled, DataError
from .lang import tr

# the main server comes last, as in the installer
SERVERS = ("http://tdm.frydrych.org/mirror/zipsync", "http://darkmod.taaaki.za.net/release/zipsync",
           "http://darkmod-alt02.taaaki.za.net/release/zipsync", "https://update.thedarkmod.com/zipsync")
RELEASE = "/release/release200/"
# contains the licence
SHARED = ("0b8e1270a6a0eb6690910923ccad6a1769e720c7b3b75b1e5fe15df4a9d40e17", 6518413, "tdm_shared_stuff.zip")
FILES = """
73b314e66c57b778119f0bcd0ba050c27002ffd7269aa1c3fceafefbe31feb6f 20424247 fms/saintlucia/saintlucia.pk4
a6d85aeb7bd6a0d62d649ea5335527761cb51ab8a62dc38bb9f991e5e5a57545 20036655 fms/training_mission/training_mission.pk4
2df0a45c948765d2a54db190af667c916a89cf8cd413c69135e49176e558a86b 13901566 tdm_ai_animals01.pk4
6eaece321105ae3d7ddcfe75d5dffb975792956cfb354fbdfcec8731f05551ab 27549 tdm_ai_base01.pk4
d813a66e73f0c72410378359a286e4a0ae004ec499bab1285a30710d9e0277c0 29110031 tdm_ai_humanoid_builders01.pk4
86cad6a0335b229c82c042ac435c14b99f72f6e43bbdb42b505cc3f36d0ffbad 5176596 tdm_ai_humanoid_females01.pk4
246e38ba2b3c210ac0dd56d4b6dd311f5829f62503d7325b63a7531c07ce82f1 42596638 tdm_ai_humanoid_guards01.pk4
ca6b42efb26e4f9b8601ffd96009f9c767f28406a8680720898eca297224a247 11254445 tdm_ai_humanoid_heads01.pk4
92309d3be1cd3f208507ae14217211298443e23054bbee74c69f9c2a866baf1e 5486370 tdm_ai_humanoid_mages01.pk4
bd4987f37ccb412bbad2e46aef31b4f10081d100e43798ae832b553142e5f7ea 9558336 tdm_ai_humanoid_nobles01.pk4
d03bf9e924fbc6ed32e54bef9ac13c1b7a3f703b504cc8994991477eb2c4dc0a 3410123 tdm_ai_humanoid_pagans01.pk4
024a4dea00f2890cabc398da35ef6b4dfceab9c47ca30ac66c62bb1f53ea851e 40071123 tdm_ai_humanoid_townsfolk01.pk4
51a27cf3c8c3c2d3ad071432cc9c143d5e1731e1e551d8986685e000ec7d4e7a 15341182 tdm_ai_humanoid_undead01.pk4
f307bc4fb251faa60833d1fbd559e6fe8a0a75b720901d7a4fb3bba285d15387 4174299 tdm_ai_monsters_spiders01.pk4
eceddc0ee171770b1e419576e73ffb5872327ecd4fe364e8b203ecd8833527c3 1834916 tdm_ai_steambots01.pk4
cc8f14906c080db8475f042fb3bc1a64e218a85039cf4da304236d29f4b2aaf6 765571 tdm_base01.pk4
be51020747b29b0f4dcec565ad45f59bb8f83859e8f64a60d5f401d57ec5b09a 283696 tdm_defs01.pk4
4d4c207b5cfbe86ff6e00babf991b8a87f3cb4441adcb455f8dfef07bec0944c 40549185 tdm_env01.pk4
0f1cfee809d15eee322bb22da2db9898e68ea3aa45cbebf3ef043f1691fb8ad5 6760646 tdm_fonts01.pk4
054eaf13f7a711536d695371f9e36f0485561cf22163f0d469265ca6c5bd1431 2522435 tdm_game01.pk4
51eabc249a4d296c6fefe168b7ae9b7d525b05f13f40265652c433e01fa1fc55 3587329 tdm_game02.pk4
63fa16313c3ff3c5c8251bfe598c7d5dc131e70d0f8d68b136b1dd5bd4b912eb 23939294 tdm_gui01.pk4
8a03d9a06d99b7f6c194630c9f3b9032ca0a0af800d924cc55681b726b060cee 47401381 tdm_gui_credits01.pk4
8d2175de1caf3b174d7a3f9c3219b5050565ccb5d87a2500c6ebead93a6f98a0 43006356 tdm_models01.pk4
9ae182f4bc5cd517715e7ab2a21b3db9e8a22eb45c3dc3252c1ae52bd98abf69 289447602 tdm_models02.pk4
fe2794b896ff393326d3990e35cadd575f44e979f594c851dfc0a090bef1eb9b 125207 tdm_models_decls01.pk4
92b1475b021c3130d2742d8977f38acce53965915275271700dc7dab1b290be6 5689119 tdm_player01.pk4
5a23d0f29616cc5118c618ae8f83fee5a3707effa463d41e09d17f19ad4d4309 2137006 tdm_prefabs01.pk4
3ac62fac9ed97bbbcc4a6cf1036ed3262a710b9a7fbd71d19d33a4482b847274 45287300 tdm_sound_ambient01.pk4
9d98ab826e0ebba228a1404340d2b625a83c7576a9845038f23ca133b1c31cfb 168710429 tdm_sound_ambient02.pk4
87276102cb51f5a12bdc5f2697a0a91f105c2ab6275b35de27620f0de61fff3f 32317944 tdm_sound_ambient03.pk4
5e3c9b32c6e3d1f3e84e0bdbb67ae80a6584650f1b301925be017770997ba5c3 8978 tdm_sound_ambient_decls01.pk4
92dfbaba96c966c54e905f71c683ead118dc7062cf940fe4216f68e93baf4aa6 20639318 tdm_sound_sfx01.pk4
25e738e2de89a3feabea7d7111be43db80366172e751600a6ea651fdbd5faacd 9576724 tdm_sound_sfx02.pk4
e45eadd91975189c071aa3c735908f70200a4e0571df9cb08bd2de70d5f28751 3753496 tdm_sound_vocals01.pk4
46957c93355f12ba750368249da916f1967414ad2f047c478004a0b685e288e9 69821518 tdm_sound_vocals02.pk4
3662b26e67857b280b1f254507e6771a1d17641ea158fc362622d28ec08a6627 33646117 tdm_sound_vocals03.pk4
d3d5039388c47ea6138ffa4c7e7fecf227a41d8bd80fc41ce22ba9b718bbd8e2 104866566 tdm_sound_vocals04.pk4
21d987751152ee6f800eda74f5e6b22422dd5318edb5e01fc67de363d1dfae7d 9438689 tdm_sound_vocals05.pk4
c7f5e6445cc6f9dca1fa17b305078b0009b3cc14050034c33fe127858e84ac00 33537818 tdm_sound_vocals06.pk4
0ae25ddee21da8ae07e7f5b7818f60aff93bf7d15b35bdd923059eefa4775a24 65721299 tdm_sound_vocals07.pk4
d65aab387fbcc52774a952da36c4908adafc63e26c84fc4b50695c6118793f04 55561 tdm_sound_vocals_decls01.pk4
7f319ac55f3e4e41975639844ad839c2371b3352379fddd5fc4e72eae2669ee2 2189739 tdm_standalone.pk4
0609ec4eb2be128ea90afeb7b50df3a06c35ccd2b572dae2dd3eca4ee7dc6927 7998832 tdm_textures_base01.pk4
9914f11f92a2054b37c9bbf7e508091a6ab6a86c2d593122d8ede7cd9da43f7a 12938314 tdm_textures_carpet01.pk4
c731ecbf32d0a815f380378d25ffd35d6f6d58dde90d7e1a577f56e1c44106a6 42522288 tdm_textures_decals01.pk4
9e8bdbf900702870a904e912079f704e1f2fbf47d071029dbe943aee892b2c9e 35034150 tdm_textures_door01.pk4
b199c22ec197ceba7eb24f5b0c93e083b05cff4cfd38d58c5ed7197d46636cdc 10613534 tdm_textures_fabric01.pk4
346291cf9212e3e98d0ff06a415eee5f4bf0e885978b6a405941fa60e759a6be 9152278 tdm_textures_glass01.pk4
4826c38943d3f772118d8a8fb28230560bc01865bd1a224e4019b7844c549a81 109048167 tdm_textures_metal01.pk4
73de46731ef31055b8132828a27f714e2f2093799a1db703dae046259d25b51f 92905757 tdm_textures_nature01.pk4
c2811b8da2560a6e1011312ed85750cf66507fd32e4c8351fa362da4fcf86449 7756885 tdm_textures_paint_paper01.pk4
d8554f3e886a6cb1f23e8c36a4fea459e4dedb0f4566e8da2be7cf3f34eb10f7 48923817 tdm_textures_plaster01.pk4
5379ef75b1137eb0df1bac8f3783009c5b23a4f9d359637986da1d8c23b668f8 35490286 tdm_textures_roof01.pk4
9a8a1407111a12a42014d6d67983396b5f483dd74ad292f49e1806a2e1d71919 2451955 tdm_textures_sfx01.pk4
bca9d18181fc1a5bf55dbde2b57f4712f433c5d83bf0c8d8aa62e61015323505 222628090 tdm_textures_stone_brick01.pk4
c05904623581bddfbd44906d438292f3b3e2403951a67408257d073d3255f444 101461450 tdm_textures_stone_cobblestones01.pk4
c7bc90a8ed4256971742962dd7a6ec73d18db3b7ee8b39a4b9007bef8a5e4ab7 79436544 tdm_textures_stone_flat01.pk4
231e22a584ef81298df3c49c6d024d76310fa74d3abae354a038ed5281fa49dc 66058953 tdm_textures_stone_natural01.pk4
57f75cda4fbf5ab41e0836efe53ec410072dd07765becb13f3562704c34981ee 111839332 tdm_textures_stone_sculpted01.pk4
461eb312395500fc67459ad61795662e3764be1a8c2696abed90bd1f614e0579 33917543 tdm_textures_window01.pk4
8b1db1aed3b7b1ebb2b8a78aba8a88c04626c7d6928fc632471b922ee02d86e8 85102010 tdm_textures_wood01.pk4
"""


def _files():
    rows = [row.split() for row in FILES.split("\n") if row]
    return [(sha256, int(size), name) for sha256, size, name in rows]


def _fetch(folder, entry, report, line, cancelled):
    sha256, size, name = entry
    path = os.path.join(folder, *name.split("/"))
    if os.path.isfile(path) and os.path.getsize(path) == size:     # complete: they get their name at the end
        return path
    os.makedirs(os.path.dirname(path), exist_ok=True)
    said = []
    try:
        demo._download(path, lambda part, text: report(part / .95), said.append, cancelled,
                       [server + RELEASE + name for server in SERVERS], size, sha256)
    except DataError:
        for text in said:
            line(text)
        raise DataError(tr("The Dark Mod could not be downloaded: {}", said[-1] if said else name)) from None
    return path


def fetch(folder, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The folder with The Dark Mod; what is there already stays. accept( licence text ) asks the player."""
    if not os.path.isfile(os.path.join(folder, "LICENSE.txt")):
        progress(0, tr("Downloading The Dark Mod"))
        shared = _fetch(folder, SHARED, lambda part: None, line, cancelled)
        with zipfile.ZipFile(shared) as z:
            text = z.read("LICENSE.txt")
        if not accept(text.decode("utf-8", "replace").replace("\r\n", "\n")):
            raise Cancelled()
        with open(os.path.join(folder, "LICENSE.txt"), "wb") as f:
            f.write(text)
        os.remove(shared)
    files = _files()
    total, done = sum(size for _, size, _ in files), 0
    for entry in files:
        size = entry[1]
        line(f"{entry[2]}  {size / 1e6:.1f} MB")
        _fetch(folder, entry, lambda part: progress((done + part * size) / total, tr("Downloading The Dark Mod")), line, cancelled)
        done += size
    progress(1, tr("Done"))
    return folder
