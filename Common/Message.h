#pragma once

#include <stdint.h>

/** Poruka u redovima servisa; `data` je malloc-ovan, oslobađa ga onaj ko poruku skine iz reda i pošalje ili odbaci. */
struct Message
{
    int clientId;       /**< kome je poruka namenjena */
    int priority;       /**< 0..NUM_PRIO-1, 0 najviši */
    int size;           /**< veličina podataka, 1..MAX_MSG_SIZE */
    char* data;         /**< podaci poruke */
    uint64_t tEnqueue;  /**< QPC neposredno pre stavljanja u red */
    uint64_t waitUs;    /**< čekanje u redu Servisa 1; na Servisu 2 prepisano iz zaglavlja */
};
