#pragma once

#include <stdint.h>

#include "Constants.h"

/** Upisuje zaglavlje poruke u out (HDR_SIZE bajtova): clientId, priority, size, waitUs, sve big-endian. */
void HeaderPack(char out[HDR_SIZE], int clientId, int priority, int size, uint64_t waitUs);

/** Čita zaglavlje iz in (HDR_SIZE bajtova); vrednosti se ne proveravaju (vidi HeaderFieldsValid). */
void HeaderUnpack(const char in[HDR_SIZE], int* clientId, int* priority, int* size, uint64_t* waitUs);

/** True ako je priority u [0, NUM_PRIO) i size u [1, MAX_MSG_SIZE]; proveriti pre malloc-a za podatke. */
bool HeaderFieldsValid(int priority, int size);

/** Upisuje prvu poruku posle konekcije (clientId, big-endian) u out. */
void HelloPack(char out[HELLO_SIZE], int clientId);

/** Čita clientId iz prve poruke posle konekcije. */
int HelloUnpack(const char in[HELLO_SIZE]);
