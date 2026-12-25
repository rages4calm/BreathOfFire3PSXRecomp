/* Archipelago, the game's side. docs/ARCHIPELAGO.md is for players; the connection is bof3_ap_net.c. */
#pragma once
#include "bof3_guide.h"
#include <cstdint>
#include <string>
#include <vector>

struct CPUState;

/* Before main(): connects, waits a moment for the name of the room, and says which folder its saves go to
 * ("ap/<room>-<slot>"). "" when Archipelago is off. */
std::string bof3_ap_start();
bool bof3_ap_on();
void bof3_ap_off();                                     /* the saves of the room cannot be used: play without it */
void bof3_ap_step();                                    /* every step of the game */
void bof3_ap_field(CPUState *cpu);                      /* every step while walking around */
bool bof3_ap_place(bool hidden, int flag);              /* is this chest or hiding place one of the room's? */
int bof3_ap_open(CPUState *cpu);                        /* opens a chest */
int bof3_ap_gene_found(CPUState *cpu);
int bof3_ap_is_gene_found(int gene);                    /* -1: the game's own answer */
std::vector<Bof3GuideRow> bof3_ap_rows();               /* for the settings menu */
