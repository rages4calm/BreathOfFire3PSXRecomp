/* The option "Loading": 1 while disc and memory card are read at once, 0 while they take the PlayStation's time. */
#pragma once
int bof3_loading_fast(void);
void bof3_loading_say(void);            /* a line in the log about the files since the last one */
