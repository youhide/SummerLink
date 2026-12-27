#ifndef SUMMERLINK_LOCAL_SETUP_H
#define SUMMERLINK_LOCAL_SETUP_H
#include "provision.h"
/* Blocks only at boot for local human authorization; never echoes input. */
bool sl_local_setup(bool enable_lan,sl_runtime_config *);
bool sl_local_abort_requested(void);
void sl_local_stop(void);
#endif
