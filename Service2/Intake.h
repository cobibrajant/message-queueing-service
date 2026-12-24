#pragma once

#include "FifoQueue.h"
#include "NetUtil.h"

/** Prijem od Servisa 1 (nit TR): prihvata jednu po jednu vezu i puni ulazni FIFO. */
struct Intake
{
    FifoQueue* inQ;             /**< vlasnik je pozivalac */
    HANDLE hStopEvent;          /**< manual-reset, vlasnik je pozivalac */
    SOCKET listener;            /**< ostaje otvoren i kad veza pukne, da Servis 1 može ponovo da se poveže */
    SOCKET peer;                /**< trenutna veza sa Servisom 1 ili INVALID_SOCKET, pod cs */
    CRITICAL_SECTION cs;        /**< štiti peer */
    HANDLE hThread;
    volatile LONG received;     /**< poruke upisane u inQ */
    volatile LONG invalid;      /**< veze zatvorene zbog neispravnog zaglavlja */
};

/** Otvara port za Servis 1 (0 = bira sistem) i pokreće nit TR; false ako port ili resursi nisu dostupni. */
bool IntakeStart(Intake* in, unsigned short port, FifoQueue* inQ, HANDLE hStopEvent);

/** Signalizira hStopEvent, zatvara sokete, čeka kraj niti TR i oslobađa resurse (inQ ne dira). */
void IntakeStop(Intake* in);
