// soc_share.h - the soc (Wi-Fi socket) service, shared by multiplayer (net_soc) and the updater.
// The service starts with the first user and stops with the last one. Safe from any thread.
#ifndef SKY_SOC_SHARE_H
#define SKY_SOC_SHARE_H

#include <3ds.h>
#include <stdint.h>

// 0 = ready. Else the service's error, or SOCSHARE_NOMEM. `bytes` counts for the first user only.
#define SOCSHARE_NOMEM ((Result)-1)
Result socshare_get(uint32_t bytes);
void socshare_put(void);            // once per successful socshare_get
uint32_t socshare_size(void);       // buffer in use, 0 = service not up

#endif
