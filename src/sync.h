#ifndef __SYNC_H__
#define __SYNC_H__

#include <stdint.h>

#define SYNC_REPORT_VALUES (14)

void sync_init(void);
int sync_frame(int frames, int speed, uint32_t time, uint16_t tag, uint32_t *wait);
void sync_restart(void);
void sync_stop(void);
void sync_enable(int on);
void sync_report(uint32_t *vals);

#endif /* __SYNC_H__ */
