#pragma once

// windows.h definiše makro SendMessage (-> SendMessageA/W), pa se uključuje pre deklaracije i makro se uklanja
#include <winsock2.h>
#include <windows.h>
#ifdef SendMessage
#undef SendMessage
#endif

#include "Constants.h"

/** Povezuje klijenta sa servisom i registruje ga pod clientId; 0 = uspeh, negativno = greška. */
int Connect(int clientId);

/** Šalje poruku (priority 0..NUM_PRIO-1, messageSize 1..MAX_MSG_SIZE); 0 = uspeh, negativno = greška. */
int SendMessage(int clientId, int priority, void* message, int messageSize);
