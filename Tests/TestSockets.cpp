#include "TestSockets.h"

const char* const LOOPBACK = "127.0.0.1";

bool OpenPair(SocketPair* p)
{
    p->client = p->server = INVALID_SOCKET;
    p->listener = NetListen(0);
    if (p->listener == INVALID_SOCKET)
        return false;
    p->client = NetConnect(LOOPBACK, NetLocalPort(p->listener));
    if (p->client == INVALID_SOCKET)
        return false;
    p->server = accept(p->listener, NULL, NULL);
    return p->server != INVALID_SOCKET;
}

void ClosePair(SocketPair* p)
{
    NetClose(p->client);
    NetClose(p->server);
    NetClose(p->listener);
    p->client = p->server = p->listener = INVALID_SOCKET;
}
