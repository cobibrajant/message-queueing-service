#pragma once

#include "HashMap.h"
#include "Receiver.h"

/** Povezani primaoci i njihove niti slanja (TK, jedna po primaocu). */
struct Delivery
{
    HashMap receivers;          /**< clientId -> Receiver*; njeno zaključavanje štiti i active i Receiver.socket */
    HANDLE hStopEvent;          /**< manual-reset, vlasnik je pozivalac */
    HANDLE hIdleEvent;          /**< signaliziran kad nema nijedne niti TK */
    int active;                 /**< broj niti TK koje rade */
    volatile LONG delivered;    /**< poruke uspešno predate TCP-u */
};

/** Rezultat DeliveryAdd(). */
enum AddResult
{
    ADD_OK = 0,
    ADD_BUSY,   /**< clientId je već povezan */
    ADD_ERROR   /**< nema memorije ili niti */
};

/** Priprema praznu mapu primalaca; false ako nema resursa. */
bool DeliveryInit(Delivery* d, HANDLE hStopEvent);

/** Registruje primaoca i pokreće njegovu nit TK; socket preuzima samo uz ADD_OK. */
AddResult DeliveryAdd(Delivery* d, int clientId, SOCKET socket, int outCapacity);

/** Signalizira hStopEvent, gasi sve niti TK i oslobađa primaoce; pre toga moraju da stanu TI i prihvat novih primalaca. */
void DeliveryStop(Delivery* d);
