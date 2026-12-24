#pragma once

#include "NetUtil.h"
#include "FifoQueue.h"

struct Delivery;

/** Primalac na Servisu 2 (A', B'...): njegov socket i ograničen red poruka koje čekaju isporuku. */
struct Receiver
{
    int clientId;
    SOCKET socket;          /**< veza ka klijentu; Receiver je vlasnik */
    HANDLE hSendThread;     /**< nit TK ovog primaoca */
    Delivery* owner;        /**< skup primalaca kome pripada */
    FifoQueue outQ;         /**< poruke za ovog primaoca; puni ga TI, prazni TK */
    volatile LONG dropped;  /**< poruke odbačene jer je outQ bio pun (spor primalac) */
};

/** Pravi primaoca sa outQ kapaciteta outCapacity; NULL ako nema resursa ili je outCapacity <= 0. */
Receiver* ReceiverCreate(int clientId, SOCKET socket, int outCapacity);

/** Zatvara socket i handle niti, oslobađa outQ i primaoca (NULL se ignoriše); tek kad je uklonjen iz mape i TK više ne koristi outQ. */
void ReceiverDestroy(Receiver* r);
