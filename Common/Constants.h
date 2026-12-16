#pragma once

/**
 * @file Constants.h
 * @brief Zajedničke konstante protokola i servisa (koriste ih Servis 1, Servis 2 i klijentska biblioteka).
 */

/** Broj prioriteta; 0 je najviši, NUM_PRIO - 1 najniži. */
#define NUM_PRIO 4

/** Najveća dozvoljena veličina podataka jedne poruke u bajtovima. */
#define MAX_MSG_SIZE 4096

/** Veličina fiksnog zaglavlja poruke na žici: clientId(4) + priority(4) + size(4) + waitUs(8). */
#define HDR_SIZE 20
