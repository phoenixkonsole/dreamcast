// The network: a broadband or LAN adapter, address by DHCP.
// Started when the multiplayer menu opens, so a single player game neither
// waits for it nor pays for its buffers.
#include <cstdio>

#include <kos.h>
#include <dc/net/broadband_adapter.h>
#include <dc/net/lan_adapter.h>
#include <kos/net.h>

#include "port.h"

extern "C" int net_dhcp_request(uint32_t wanted); // not in the public headers

bool port_StartNetwork() {
  static bool ready;
  if (ready)
    return true;
  if (!net_default_dev) {
    bba_init();
    la_init();
    net_init(0);
  }
  if (!net_default_dev)
    return false;
  const uint8_t *ip = net_default_dev->ip_addr;
  if (!ip[0])
    net_dhcp_request(0); // cable plugged in after the first try
  ready = ip[0] != 0;
  printf("[D3] network %s: %d.%d.%d.%d\n", net_default_dev->name, ip[0], ip[1], ip[2], ip[3]);
  return ready;
}
