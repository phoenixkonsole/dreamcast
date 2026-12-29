// The folder the game writes to, "/save". Small files (pilots, settings) live
// in memory and together in one file on a memory card (VMU). A saved game is
// packed while it is written, 35 to 60 KB of 500, and has a file of its own; it
// is read from the card block by block. Without a card the small files last
// until the console is switched off, and saving a game fails with a message.
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <vector>

#include <kos.h>
#include <dc/maple/vmu.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>

#include "port.h"
#include "savepack.h"

namespace {
constexpr int kSlots = 8, kBlock = VMU_BLOCK_SIZE;
constexpr int kHeader = sizeof(vmu_hdr_t) + 512; // with one icon
const char kApp[] = "DESCENT3DC";
const char kConfig[] = "DESCENT3.CFG";
const char *Error = "";

struct Info { // follows the header of a saved game
  uint32_t size;
  uint32_t patches; // number of them, at the end of the file
};
struct Patch {
  uint32_t at;
  uint8_t n, data[4], pad[3];
};
constexpr int kHead = kHeader + sizeof(Info);

struct Small {
  std::string name;
  std::vector<uint8_t> data;
};
std::vector<Small> Files;
bool Dirty;
int64_t DirtySince;

// ---------------------------------------------------------------- cards

maple_device_t *Card(int i) { return maple_enum_type(i, MAPLE_FUNC_MEMCARD); }

struct Entry {
  bool there;
  int port, unit;
  uint16_t blocks;
};
Entry Slots[kSlots], Config;
unsigned Known = ~0u; // cards at the time the directories were read

unsigned Cards() {
  unsigned mask = 1u << 31;
  for (int i = 0; maple_device_t *d = Card(i); i++)
    mask |= 1u << (d->port * 6 + d->unit);
  return mask;
}

bool ReadRoot(maple_device_t *dev, vmu_root_t *root, std::vector<uint8_t> *dir, std::vector<uint8_t> *fat) {
  if (vmufs_root_read(dev, root) < 0)
    return false;
  if (dir) {
    dir->resize(vmufs_dir_blocks(root));
    if (vmufs_dir_read(dev, root, reinterpret_cast<vmu_dir_t *>(dir->data())) < 0)
      return false;
  }
  if (fat) {
    fat->resize(vmufs_fat_blocks(root));
    if (vmufs_fat_read(dev, root, reinterpret_cast<uint16_t *>(fat->data())) < 0)
      return false;
  }
  return true;
}

void Name(int slot, char *to) { snprintf(to, 13, "DESCENT3.S%02d", slot); }

void Scan() {
  const unsigned now = Cards();
  if (now == Known)
    return;
  Known = now;
  Config = {};
  std::fill_n(Slots, kSlots, Entry{});
  for (int i = 0; maple_device_t *d = Card(i); i++) {
    vmu_root_t root;
    std::vector<uint8_t> raw;
    if (!ReadRoot(d, &root, &raw, nullptr))
      continue;
    const vmu_dir_t *dir = reinterpret_cast<const vmu_dir_t *>(raw.data());
    for (int s = -1; s < kSlots; s++) {
      char name[13];
      Name(s, name);
      Entry &e = s < 0 ? Config : Slots[s];
      const int at = vmufs_dir_find(&root, dir, s < 0 ? kConfig : name);
      if (at >= 0 && !e.there)
        e = {true, d->port, d->unit, dir[at].filesize};
    }
  }
}

// The header with a small ship as icon. data_len counts what follows it.
void Header(uint8_t *to, const char *title, int dataLen) {
  vmu_hdr_t &h = *reinterpret_cast<vmu_hdr_t *>(to);
  std::fill_n(to, kHeader, uint8_t(0));
  std::fill_n(h.desc_short, sizeof(h.desc_short), ' ');
  std::fill_n(h.desc_long, sizeof(h.desc_long), ' ');
  std::copy_n("Descent 3", 9, h.desc_short);
  std::copy_n(title, std::min(strlen(title), sizeof(h.desc_long)), h.desc_long);
  std::copy_n(kApp, sizeof(kApp), h.app_id);
  h.icon_cnt = 1;
  h.data_len = dataLen;
  h.icon_pal[0] = 0xf112;
  h.icon_pal[1] = 0xf9ab;
  h.icon_pal[2] = 0xf456;
  h.icon_pal[3] = 0xfe42;
  uint8_t *icon = to + sizeof(vmu_hdr_t);
  for (int y = 0; y < 32; y++) {
    for (int x = 0; x < 32; x++) {
      const int side = x < 16 ? 15 - x : x - 16;
      int c = 0;
      if (y >= 4 && y < 26 && side <= (y - 4) / 5)
        c = y < 13 && side < 2 ? 3 : 1; // hull and cockpit
      else if (y >= 14 && y < 25 && side < (y - 12) && side >= 4)
        c = 2; // wings
      else if (y >= 25 && y < 29 && (side == 6 || side == 7))
        c = 3;
      icon[y * 16 + x / 2] |= x & 1 ? c : c << 4;
    }
  }
  unsigned n = 0;
  for (int i = 0; i < kHeader + dataLen; i++) {
    n ^= to[i] << 8;
    for (int bit = 0; bit < 8; bit++)
      n = n & 0x8000 ? n << 1 ^ 4129 : n << 1;
  }
  h.crc = n & 0xffff;
}

// To the card that has the file, else to the first one with enough room.
bool Store(const char *name, const Entry &old, uint8_t *data, int size) {
  static char text[64];
  const int blocks = (size + kBlock - 1) / kBlock;
  if (!Card(0)) {
    Error = "No memory card (VMU) found.";
    return false;
  }
  const int64_t start = port_TimeUS();
  int status = -7;
  maple_device_t *dev = old.there ? maple_enum_dev(old.port, old.unit) : nullptr;
  if (dev)
    status = vmufs_write(dev, name, data, size, VMUFS_OVERWRITE);
  for (int i = 0; status == -7 && Card(i); i++)
    if (Card(i) != dev && vmufs_free_blocks(Card(i)) >= blocks)
      status = vmufs_write(Card(i), name, data, size, VMUFS_OVERWRITE);
  Known = ~0u;
  printf("[D3] memory card: %s, %d blocks, status %d, %d ms\n", name, blocks, status,
         int((port_TimeUS() - start) / 1000));
  if (status >= 0)
    return true;
  snprintf(text, sizeof(text), status == -7 ? "Memory card full: %d blocks needed." : "Memory card error.", blocks);
  Error = text;
  return false;
}

// ---------------------------------------------------------- small files

bool Kept(const std::string &n) {
  const char *dot = strrchr(n.c_str(), '.');
  return dot && (!strcasecmp(dot, ".plt") || !strcasecmp(dot, ".cnt") || !strcasecmp(dot, ".mps") || !strcasecmp(dot, ".Descent3Registry"));
}

Small *FindSmall(const char *name) {
  for (Small &f : Files)
    if (!strcasecmp(f.name.c_str(), name))
      return &f;
  return nullptr;
}

void StoreConfig() {
  Dirty = false;
  Scan();
  size_t size = kHeader;
  for (const Small &f : Files)
    if (Kept(f.name))
      size += 3 + f.name.size() + f.data.size();
  size = (size + 1 + kBlock - 1) & ~(kBlock - 1); // ends with a zero
  std::unique_ptr<uint8_t, decltype(&free)> mem(static_cast<uint8_t *>(calloc(1, size)), free);
  if (!mem)
    return;
  uint8_t *d = mem.get() + kHeader;
  for (const Small &f : Files) {
    if (!Kept(f.name))
      continue;
    *d++ = f.name.size();
    d = std::copy(f.name.begin(), f.name.end(), d);
    *d++ = f.data.size() & 255;
    *d++ = f.data.size() >> 8;
    d = std::copy(f.data.begin(), f.data.end(), d);
  }
  Header(mem.get(), "Pilots and settings", size - kHeader);
  Store(kConfig, Config, mem.get(), size);
}

void LoadConfig() {
  Scan();
  maple_device_t *dev = Config.there ? maple_enum_dev(Config.port, Config.unit) : nullptr;
  void *raw = nullptr;
  int size = 0;
  if (!dev || vmufs_read(dev, kConfig, &raw, &size) < 0)
    return;
  const uint8_t *p = static_cast<uint8_t *>(raw) + kHeader, *end = static_cast<uint8_t *>(raw) + size;
  if (size > kHeader && !memcmp(static_cast<vmu_hdr_t *>(raw)->app_id, kApp, sizeof(kApp))) {
    while (p < end && *p && p + 3 + *p <= end) {
      const int n = *p++;
      Small f;
      f.name.assign(reinterpret_cast<const char *>(p), n);
      p += n;
      const int len = p[0] | p[1] << 8;
      p += 2;
      if (p + len > end)
        break;
      f.data.assign(p, p + len);
      p += len;
      Files.push_back(std::move(f));
    }
  }
  free(raw);
  printf("[D3] memory card: %d files in %s\n", (int)Files.size(), kConfig);
}

// --------------------------------------------------------- saved games

int SlotOf(const char *name) { // "saveg003"
  if (strncasecmp(name, "saveg00", 7) || name[7] < '0' || name[7] >= '0' + kSlots || name[8])
    return -1;
  return name[7] - '0';
}

struct GameWriter {
  savepack::Writer w{size_t(kHead)};
  std::vector<Patch> patches;
  char title[33] = {};
  uint32_t size = 0;
  int slot = 0;
  bool failed = false;

  bool Write(uint32_t at, const uint8_t *data, size_t n) {
    for (; n && at < size; at++, data++, n--) {
      Patch *p = patches.empty() ? nullptr : &patches.back();
      if (!p || p->at + p->n != at || p->n == sizeof(p->data)) {
        patches.push_back({at, 0, {}, {}});
        p = &patches.back();
      }
      p->data[p->n++] = *data;
    }
    for (size_t i = 0; i < n && size + i < sizeof(title) - 1; i++)
      title[size + i] = data[i];
    size += n;
    failed = failed || !w.Write(data, n);
    return !failed;
  }

  bool Close() {
    size_t len = 0;
    const size_t extra = patches.size() * sizeof(Patch);
    std::unique_ptr<uint8_t, decltype(&free)> mem(failed ? nullptr : w.Finish(&len, extra + 3), free);
    if (!mem) {
      Error = "Not enough memory.";
      return false;
    }
    len &= ~3;
    const Info info = {size, uint32_t(patches.size())};
    std::copy_n(reinterpret_cast<const uint8_t *>(&info), sizeof(info), mem.get() + kHeader);
    if (extra)
      std::copy_n(reinterpret_cast<const uint8_t *>(patches.data()), extra, mem.get() + len - extra);
    Header(mem.get(), title, len - kHeader);
    char name[13];
    Name(slot, name);
    Scan();
    return Store(name, Slots[slot], mem.get(), len);
  }
};

struct GameReader {
  savepack::Reader r;
  std::vector<uint16_t> chain;
  std::vector<Patch> patches;
  maple_device_t *dev;
  uint32_t size = 0, at = 0, len = 0;
  int have = -1;
  uint8_t block[kBlock] __attribute__((aligned(4)));

  bool Fetch(int i) {
    if (have == i)
      return true;
    have = -1;
    for (int tries = 0; tries < 3; tries++)
      if (vmu_block_read(dev, chain[i], block) == MAPLE_EOK) {
        have = i;
        return true;
      }
    return false;
  }
  bool Get(uint32_t from, void *to, uint32_t n) {
    uint8_t *d = static_cast<uint8_t *>(to);
    for (; n; n--, from++) {
      if (from / kBlock >= chain.size() || !Fetch(from / kBlock))
        return false;
      *d++ = block[from % kBlock];
    }
    return true;
  }
  static int Byte(void *arg) {
    GameReader &g = *static_cast<GameReader *>(arg);
    uint8_t b;
    return g.at < g.len && g.Get(g.at++, &b, 1) ? b : -1;
  }
  void Restart() {
    at = kHead;
    r.Start(Byte, this);
  }
  bool Open(int slot) {
    Scan();
    const Entry &e = Slots[slot];
    dev = e.there ? maple_enum_dev(e.port, e.unit) : nullptr;
    if (!dev)
      return false;
    vmu_root_t root;
    std::vector<uint8_t> dir, fat;
    char name[13];
    Name(slot, name);
    if (!ReadRoot(dev, &root, &dir, &fat))
      return false;
    const vmu_dir_t *d = reinterpret_cast<const vmu_dir_t *>(dir.data());
    const uint16_t *next = reinterpret_cast<const uint16_t *>(fat.data());
    const int i = vmufs_dir_find(&root, d, name);
    if (i < 0)
      return false;
    for (unsigned b = d[i].firstblk; b < fat.size() / 2 && chain.size() < d[i].filesize; b = next[b])
      chain.push_back(b);
    vmu_hdr_t h;
    Info info;
    if (chain.size() != d[i].filesize || !Get(0, &h, sizeof(h)) || memcmp(h.app_id, kApp, sizeof(kApp)) ||
        !Get(kHeader, &info, sizeof(info)))
      return false;
    len = kHeader + h.data_len;
    const uint32_t extra = info.patches * sizeof(Patch);
    if (len > chain.size() * kBlock || info.patches > 4096 || kHead + extra > len)
      return false;
    len -= extra;
    patches.resize(info.patches);
    if (extra && !Get(len, patches.data(), extra))
      return false;
    size = info.size;
    Restart();
    return true;
  }
  size_t Read(uint8_t *to, size_t n) {
    const uint32_t from = r.Tell();
    n = r.Read(to, n, size);
    for (const Patch &p : patches)
      for (int i = 0; i < p.n && i < 4; i++)
        if (p.at + i >= from && p.at + i < from + n)
          to[p.at + i - from] = p.data[i];
    return n;
  }
  void Seek(uint32_t to) {
    if (!r.Seek(to, size)) {
      Restart();
      r.Seek(to, size);
    }
  }
};

// ------------------------------------------------------------- KOS side

struct Handle {
  std::unique_ptr<GameWriter> gw;
  std::unique_ptr<GameReader> gr;
  std::string name;
  std::vector<uint8_t> data;
  bool write = false, dir = false;
  uint32_t pos = 0;
  dirent_t ent;

  uint32_t Size() const { return gw ? gw->size : gr ? gr->size : data.size(); }
};

const char *Plain(const char *fn) { return *fn == '/' ? fn + 1 : fn; }

void *Open(vfs_handler_t *, const char *fn, int mode) {
  fn = Plain(fn);
  auto h = std::make_unique<Handle>();
  h->name = fn;
  if (mode & O_DIR || !*fn) {
    h->dir = true;
    return *fn ? (errno = ENOENT, nullptr) : h.release();
  }
  if (strchr(fn, '/')) {
    errno = ENOENT;
    return nullptr;
  }
  h->write = (mode & O_MODE_MASK) != O_RDONLY;
  const int slot = SlotOf(fn);
  if (slot >= 0) {
    if (h->write) {
      Error = "";
      h->gw = std::make_unique<GameWriter>();
      h->gw->slot = slot;
    } else {
      h->gr = std::make_unique<GameReader>();
      if (!h->gr->Open(slot)) {
        errno = ENOENT;
        return nullptr;
      }
    }
    return h.release();
  }
  const Small *f = FindSmall(fn);
  if (!h->write && !f) {
    errno = ENOENT;
    return nullptr;
  }
  if (f && !(mode & O_TRUNC))
    h->data = f->data;
  if (mode & O_APPEND)
    h->pos = h->data.size();
  return h.release();
}

int Close(void *p) {
  std::unique_ptr<Handle> h(static_cast<Handle *>(p));
  if (h->gw) {
    const bool ok = h->gw->Close();
    h.reset();
    if (ok && Dirty)
      StoreConfig();
    errno = EIO;
    return ok ? 0 : -1;
  }
  if (h->write) {
    Small *f = FindSmall(h->name.c_str());
    if (!f) {
      Files.emplace_back();
      f = &Files.back();
      f->name = h->name;
    } else if (f->data == h->data) {
      return 0;
    }
    f->data.swap(h->data);
    if (Kept(f->name)) {
      Dirty = true;
      DirtySince = port_TimeUS();
    }
  }
  return 0;
}

ssize_t Read(void *p, void *to, size_t n) {
  Handle &h = *static_cast<Handle *>(p);
  if (h.gr)
    return h.gr->Read(static_cast<uint8_t *>(to), n);
  if (h.gw || h.dir)
    return -1;
  n = h.pos < h.data.size() ? std::min<size_t>(n, h.data.size() - h.pos) : 0;
  std::copy_n(h.data.begin() + h.pos, n, static_cast<uint8_t *>(to));
  h.pos += n;
  return n;
}

ssize_t Write(void *p, const void *from, size_t n) {
  Handle &h = *static_cast<Handle *>(p);
  const uint8_t *s = static_cast<const uint8_t *>(from);
  if (!h.write)
    return -1;
  if (h.gw) {
    if (!h.gw->Write(h.pos, s, n)) {
      errno = ENOSPC;
      return -1;
    }
  } else {
    if (h.pos + n > h.data.size())
      h.data.resize(h.pos + n);
    std::copy_n(s, n, h.data.begin() + h.pos);
  }
  h.pos += n;
  return n;
}

off_t Tell(void *p) {
  Handle &h = *static_cast<Handle *>(p);
  return h.gr ? h.gr->r.Tell() : h.pos;
}

off_t Seek(void *p, off_t offset, int whence) {
  Handle &h = *static_cast<Handle *>(p);
  const off_t to = offset + (whence == SEEK_SET ? 0 : whence == SEEK_CUR ? Tell(p) : off_t(h.Size()));
  if (to < 0 || (h.gw && to > off_t(h.Size()))) {
    errno = EINVAL;
    return -1;
  }
  if (h.gr)
    h.gr->Seek(to);
  else
    h.pos = to;
  return Tell(p);
}

size_t Total(void *p) { return static_cast<Handle *>(p)->Size(); }

const dirent_t *ReadDir(void *p) {
  Handle &h = *static_cast<Handle *>(p);
  if (!h.dir || h.pos >= Files.size())
    return nullptr;
  const Small &f = Files[h.pos++];
  h.ent = {};
  snprintf(h.ent.name, sizeof(h.ent.name), "%s", f.name.c_str());
  h.ent.size = f.data.size();
  return &h.ent;
}

int RewindDir(void *p) {
  static_cast<Handle *>(p)->pos = 0;
  return 0;
}

int Unlink(vfs_handler_t *, const char *fn) {
  for (size_t i = 0; i < Files.size(); i++)
    if (!strcasecmp(Files[i].name.c_str(), Plain(fn))) {
      if (Kept(Files[i].name)) {
        Dirty = true;
        DirtySince = port_TimeUS();
      }
      Files.erase(Files.begin() + i);
      return 0;
    }
  errno = ENOENT;
  return -1;
}

void Fill(struct stat *st, bool dir, size_t size) {
  *st = {};
  st->st_mode = dir ? S_IFDIR | 0777 : S_IFREG | 0666;
  st->st_size = size;
  st->st_nlink = 1;
  st->st_blksize = 1024;
}

int Stat(vfs_handler_t *, const char *fn, struct stat *st, int) {
  fn = Plain(fn);
  const Small *f = FindSmall(fn);
  const int slot = SlotOf(fn);
  if (slot >= 0)
    Scan();
  if (*fn && !f && !(slot >= 0 && Slots[slot].there)) {
    errno = ENOENT;
    return -1;
  }
  Fill(st, !*fn, f ? f->data.size() : 0);
  return 0;
}

int FStat(void *p, struct stat *st) {
  const Handle &h = *static_cast<Handle *>(p);
  Fill(st, h.dir, h.Size());
  return 0;
}

vfs_handler_t Vfs;
} // namespace

const char *port_SaveError() { return Error; }

void dc_SaveInit() {
  LoadConfig();
  const nmmgr_handler_t name = {"/save", 0, 0x00010000, 0, NMMGR_TYPE_VFS, NMMGR_LIST_INIT};
  Vfs.nmmgr = name;
  Vfs.open = Open;
  Vfs.close = Close;
  Vfs.read = Read;
  Vfs.write = Write;
  Vfs.seek = Seek;
  Vfs.tell = Tell;
  Vfs.total = Total;
  Vfs.readdir = ReadDir;
  Vfs.rewinddir = RewindDir;
  Vfs.unlink = Unlink;
  Vfs.stat = Stat;
  Vfs.fstat = FStat;
  nmmgr_handler_add(&Vfs.nmmgr);
}

// Pilots and settings are often written one after the other: once for all of them.
void dc_SaveFrame(bool now) {
  if (Dirty && (now || port_TimeUS() - DirtySince > 1500000))
    StoreConfig();
}
