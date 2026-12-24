#pragma once

#include "Drr.h"
#include "NetUtil.h"
#include "Throttle.h"

/** Kuda i kako DRR nit šalje poruke. */
struct SchedulerConfig
{
    const char* host;           /**< adresa ili ime računara Servisa 2; mora da važi do SchedulerStop */
    unsigned short port;        /**< port Servisa 2 za Servis 1 */
    int quantum[NUM_PRIO];      /**< bajtova po krugu */
    uint64_t rateBps;           /**< izlazna propusnost, 0 = bez ograničenja */
};

/** DRR nit (TD): skida poruke iz redova i šalje ih Servisu 2; vezu uspostavlja i obnavlja sama. */
struct Scheduler
{
    Drr drr;
    Throttle throttle;
    SchedulerConfig config;
    HANDLE hStopEvent;          /**< manual-reset, vlasnik je pozivalac */
    HANDLE hMsgEvent;           /**< auto-reset, signalizira ga prijem posle upisa u red */
    HANDLE hThread;
    SOCKET socket;              /**< veza ka Servisu 2 ili INVALID_SOCKET, menja se pod cs */
    CRITICAL_SECTION cs;        /**< štiti socket */
    volatile LONG sent;         /**< poslate poruke */
    volatile LONG connects;     /**< uspostavljene veze (više od 1 = bilo je prekida) */
    volatile LONG dropped;      /**< poruke skinute iz reda a neposlate zbog gašenja */
};

/** Pokreće DRR nit nad NUM_PRIO redova; false ako resursi nisu dostupni. */
bool SchedulerStart(Scheduler* s, const SchedulerConfig* config, Queue* queues, HANDLE hStopEvent, HANDLE hMsgEvent);

/** Signalizira hStopEvent, zatvara vezu (prekida blokiran send), čeka kraj niti i oslobađa resurse. */
void SchedulerStop(Scheduler* s);
