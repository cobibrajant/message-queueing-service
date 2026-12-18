#pragma once

#include "NetUtil.h"

/** Adresa na kojoj rade svi mrežni testovi. */
extern const char* const LOOPBACK;

/** Par povezanih soketa preko loopback-a: client (NetConnect) i server (accept). */
struct SocketPair
{
    SOCKET listener;
    SOCKET client;
    SOCKET server;
};

/** Otvara par; false ako neki korak ne uspe. */
bool OpenPair(SocketPair* p);

/** Zatvara sve otvorene sokete para. */
void ClosePair(SocketPair* p);
