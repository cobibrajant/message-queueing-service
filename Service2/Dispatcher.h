#pragma once

#include "Constants.h"
#include "HashMap.h"
#include "Receiver.h"

/** Stanje niti TI: ulazni FIFO (puni ga TR), mapa clientId -> Receiver* i brojači odbačenih poruka. */
struct Dispatcher
{
    FifoQueue* inQ;
    HashMap* receivers;         /**< vrednosti su Receiver*; uklanjanje primaoca ide pod HashMapLock */
    HANDLE hStopEvent;          /**< manual-reset; kad se signalizira, TI izlazi */
    volatile LONG dropUnknown;  /**< poruke za clientId koji nije povezan */
    volatile LONG dropSlow;     /**< poruke odbačene jer je outQ primaoca bio pun */
    volatile LONG dropError;    /**< poruke odbačene zbog greške u redu (ne zbog sporog primaoca) */
    ULONGLONG lastWarnMs;       /**< vreme poslednjeg upozorenja o nepoznatom primaocu, 0 = nije bilo; koristi ga samo TI */
};

/** Ishod isporuke jedne poruke u outQ primaoca. */
enum DispatchResult
{
    DISPATCH_QUEUED = 0,    /**< poruka je u outQ primaoca */
    DISPATCH_DROP_UNKNOWN,  /**< nema primaoca sa tim clientId */
    DISPATCH_DROP_SLOW,     /**< outQ primaoca je pun */
    DISPATCH_ERROR          /**< upis u outQ nije uspeo zbog greške, poruka je odbačena */
};

/** Stavlja poruku u outQ primaoca bez čekanja (lookup + upis pod CS mape); uvek preuzima m->data (upisan ili oslobođen). */
DispatchResult DispatchToReceiver(Dispatcher* d, const Message* m);

/** Nit TI (param = Dispatcher*): skida poruke iz inQ i prosleđuje ih primaocima dok se ne signalizira hStopEvent. */
DWORD WINAPI DispatchThread(LPVOID param);
