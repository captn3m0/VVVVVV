#ifndef FAKE_PD_H
#define FAKE_PD_H

#include "pd_port.h"

void fake_pd_init(void);
uint8_t* fake_pd_frame(void);
int fake_pd_marked_calls(void);
void fake_pd_marked_reset(void);
void fake_pd_last_marked(int* start, int* end);
int fake_pd_errors(void);
const char* fake_pd_last_error(void);

#endif
