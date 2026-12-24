#pragma once

#include "Message.h"
#include "NetUtil.h"

/** Rezultat MessageRecv(). */
enum RecvStatus
{
    RECV_OK = 0,
    RECV_CLOSED,    /**< veza je zatvorena ili prekinuta; delimična poruka je odbačena */
    RECV_INVALID,   /**< neispravno zaglavlje; tok bajtova više nije pouzdan, vezu treba zatvoriti */
    RECV_NO_MEMORY
};

/** Šalje celu poruku (zaglavlje + podaci) jednim SendAll; false za neispravna polja ili prekid veze. */
bool MessageSend(SOCKET s, const Message* m);

/** Prima celu poruku; samo uz RECV_OK pozivalac dobija malloc-ovan out->data i mora da ga oslobodi (tEnqueue je 0). */
RecvStatus MessageRecv(SOCKET s, Message* out);
