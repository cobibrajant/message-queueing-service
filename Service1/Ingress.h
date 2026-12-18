#pragma once

#include "Constants.h"
#include "NetUtil.h"
#include "HashMap.h"
#include "Queue.h"

struct Ingress;

/** Jedna klijentska veza i njena nit prijema; vlasnik socketa i strukture je ta nit. */
struct ClientInfo
{
    int clientId;           /**< važi tek posle handshake-a */
    SOCKET socket;          /**< INVALID_SOCKET kad ga je zatvorio IngressStop */
    HANDLE hThread;
    Ingress* owner;
    ClientInfo* prev;       /**< dvostruko ulančana lista svih veza, pod Ingress.cs */
    ClientInfo* next;
};

/** Ulazni deo Servisa 1: prihvatna nit TS1, niti prijema po klijentu i registar klijenata. */
struct Ingress
{
    Queue* queues;              /**< NUM_PRIO redova, vlasnik je pozivalac */
    HANDLE hStopEvent;          /**< manual-reset, vlasnik je pozivalac */
    HANDLE hMsgEvent;           /**< signalizira se posle svakog upisa u red */
    SOCKET listener;
    HANDLE hAcceptThread;
    HashMap clients;            /**< clientId -> ClientInfo*, samo veze posle handshake-a */
    CRITICAL_SECTION cs;        /**< štiti listu veza i njihove sokete */
    ClientInfo* connections;    /**< sve otvorene veze, i pre handshake-a */
    int connectionCount;
    HANDLE hIdleEvent;          /**< signaliziran kad nema nijedne veze */
    volatile LONG received;     /**< poruke upisane u redove */
    volatile LONG invalid;      /**< veze zatvorene zbog neispravnog zaglavlja */
    volatile LONG busy;         /**< odbijeni handshake-ovi (zauzet clientId) */
};

/** Otvara port (0 = bira sistem) i pokreće prihvatnu nit; false ako port ili resursi nisu dostupni. */
bool IngressStart(Ingress* in, unsigned short port, Queue* queues, HANDLE hStopEvent, HANDLE hMsgEvent);

/** Signalizira hStopEvent, zatvara sve veze, čeka kraj svih niti i oslobađa resurse (redove ne dira). */
void IngressStop(Ingress* in);

/** True ako je posle ove greške accept-a prihvatni socket neupotrebljiv; ostale greške su prolazne. */
bool IngressAcceptErrorIsFatal(int error);

/** Port na kom prihvatni socket sluša; 0 na grešku. */
unsigned short IngressPort(const Ingress* in);
