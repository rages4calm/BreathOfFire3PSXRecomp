/* Text read aloud by a Windows voice, and captions. Both off by default. */
#pragma once
#include <string>
#include <utility>
#include <vector>

void bof3_voice_script();                                /* before UI_MessageRunScript writes a letter */
void bof3_voice_step();                                  /* every step of the game */
bool bof3_voice_talking();                               /* about as long as it takes to read the page out */
void bof3_voice_close();
std::vector<std::pair<std::string, std::string>> bof3_voices();   /* name in Windows, name for people */
std::vector<std::string> bof3_caption_lines(int columns);         /* what to show now, empty: nothing */
unsigned bof3_caption_number();                          /* changes with the caption */
bool bof3_caption_low();                                 /* at the bottom of the picture */
