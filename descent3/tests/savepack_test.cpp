// Packs and unpacks the files given, and some made up ones, in pieces of odd sizes.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

#include "savepack.h"

using Bytes = std::vector<uint8_t>;
struct In { const uint8_t *p, *end; };
static int Byte(void *a) { In *i = (In *)a; return i->p < i->end ? *i->p++ : -1; }

static bool Check(const std::string &name, const Bytes &data) {
  auto w = std::make_unique<savepack::Writer>(640);
  unsigned rnd = 1;
  for (size_t at = 0; at < data.size();) {
    rnd = rnd * 1103515245 + 12345;
    const size_t n = std::min<size_t>(data.size() - at, 1 + (rnd >> 16) % (at % 3 ? 5000 : 7));
    if (!w->Write(data.data() + at, n)) return false;
    at += n;
  }
  size_t size = 0;
  uint8_t *packed = w->Finish(&size, 0);
  if (!packed) return false;
  auto r = std::make_unique<savepack::Reader>();
  In in{packed + 640, packed + size};
  r->Start(Byte, &in);
  Bytes out(data.size() + 10);
  size_t at = 0;
  bool ok = true;
  while (at < data.size()) {
    rnd = rnd * 1103515245 + 12345;
    const size_t back = std::min<size_t>(at, (rnd >> 16) % 2000);
    ok &= r->Seek(at - back, data.size()) && r->Tell() == at - back;
    const size_t want = back + 1 + (rnd >> 8) % 3000;
    const size_t n = r->Read(&out[at - back], std::min(want, data.size() - (at - back)), data.size());
    ok &= n > back;
    if (!ok) break;
    at += n - back;
  }
  out.resize(data.size());
  ok = ok && out == data && r->Read(&rnd, 1, data.size()) == 0;
  // a broken stream must end, whatever comes out
  for (int i = 0; i < 20 && size > 660; i++) {
    Bytes broken(packed + 640, packed + size);
    broken[(i * 7919) % broken.size()] ^= 1 << (i & 7);
    broken.resize(broken.size() - i);
    In bin{broken.data(), broken.data() + broken.size()};
    r->Start(Byte, &bin);
    Bytes sink(data.size());
    r->Read(sink.data(), sink.size(), data.size());
  }
  free(packed);
  printf("%s %s: %zu -> %zu\n", ok ? "ok  " : "FAIL", name.c_str(), data.size(), size - 640);
  return ok;
}

int main(int argc, char **argv) {
  bool ok = true;
  Bytes b;
  ok &= Check("empty", b);
  b.assign(1, 7);
  ok &= Check("one byte", b);
  b.assign(300000, 0);
  ok &= Check("zeros", b);
  unsigned rnd = 5;
  for (auto &x : b) x = (rnd = rnd * 1103515245 + 12345) >> 20;
  ok &= Check("noise", b);
  for (size_t i = 0; i < b.size(); i++) b[i] = i % 16384 < 8000 ? b[i % 777] : i >> 7;
  ok &= Check("periods", b);
  for (int i = 1; i < argc; i++) {
    std::ifstream f(argv[i], std::ios::binary);
    ok &= Check(argv[i], Bytes(std::istreambuf_iterator<char>(f), {}));
  }
  return !ok;
}
