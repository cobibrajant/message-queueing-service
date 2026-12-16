#pragma once

/**
 * @file ClientLib.h
 * @brief Klijentska biblioteka Message Queueing Service-a: Connect i SendMessage.
 *
 * Povratne vrednosti su int: 0 = uspeh, negativna vrednost = greška (tačne šifre se definišu u implementaciji).
 */

// Win32 header-i moraju da se uključe PRE deklaracije SendMessage: windows.h definiše makro SendMessage
// (-> SendMessageA/W), pa bi se ime funkcije razlikovalo u fajlovima koji uključuju windows.h i onima koji ne.
#include <winsock2.h>
#include <windows.h>
#ifdef SendMessage
#undef SendMessage
#endif

#include "Constants.h"

/**
 * @brief Povezuje klijenta sa servisom (TCP konekcija) i registruje ga pod datim identifikatorom.
 * @param clientId identifikator klijenta
 * @return 0 pri uspehu, inače negativna vrednost
 */
int Connect(int clientId);

/**
 * @brief Šalje poruku servisu.
 * @param clientId identifikator klijenta kome je poruka namenjena
 * @param priority prioritet 0..NUM_PRIO-1 (0 najviši)
 * @param message podaci poruke
 * @param messageSize veličina podataka u bajtovima, 1..MAX_MSG_SIZE
 * @return 0 pri uspehu, inače negativna vrednost (npr. neispravna veličina ili prioritet)
 */
int SendMessage(int clientId, int priority, void* message, int messageSize);
