#include "NetUtil.h"

#include <stdio.h>
#include <string.h>

// statička biblioteka ne linkuje ws2_32; ovim ga linker dodaje svakom programu koji koristi NetUtil (sve konfiguracije)
#pragma comment(lib, "ws2_32.lib")

bool NetInit()
{
    const BYTE WINSOCK_MAJOR = 2;
    const BYTE WINSOCK_MINOR = 2;
    WSADATA data;
    return WSAStartup(MAKEWORD(WINSOCK_MAJOR, WINSOCK_MINOR), &data) == 0;
}

void NetCleanup()
{
    WSACleanup();
}

bool SendAll(SOCKET s, const char* buf, int len)
{
    if (len < 0 || (buf == NULL && len > 0))
        return false;

    // send može da pošalje manje nego što je traženo, pa se ostatak šalje u petlji
    int sent = 0;
    while (sent < len)
    {
        int n = send(s, buf + sent, len - sent, 0);
        if (n == SOCKET_ERROR || n == 0)
            return false;
        sent += n;
    }
    return true;
}

bool RecvAll(SOCKET s, char* buf, int len)
{
    if (len < 0 || (buf == NULL && len > 0))
        return false;

    // TCP je tok bajtova: jedna poruka može da stigne u više delova
    int received = 0;
    while (received < len)
    {
        int n = recv(s, buf + received, len - received, 0);
        if (n == SOCKET_ERROR || n == 0)    // 0 = druga strana je zatvorila vezu
            return false;
        received += n;
    }
    return true;
}

SOCKET NetListen(unsigned short port)
{
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET)
        return INVALID_SOCKET;

    sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (bind(s, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR || listen(s, SOMAXCONN) == SOCKET_ERROR)
    {
        // closesocket menja WSAGetLastError, pa se kod greške čuva i vraća pozivaocu
        int err = WSAGetLastError();
        closesocket(s);
        WSASetLastError(err);
        return INVALID_SOCKET;
    }
    return s;
}

SOCKET NetAccept(SOCKET listener, HANDLE hStop)
{
    const DWORD ACCEPT_RETRY_MS = 100;
    for (;;)
    {
        SOCKET s = accept(listener, NULL, NULL);
        if (s != INVALID_SOCKET)
            return s;

        int err = WSAGetLastError();    // pre WaitForSingleObject, koji sme da promeni poslednju grešku
        if (err == WSAENOTSOCK || err == WSAEINVAL || err == WSAEINTR || err == WSAEOPNOTSUPP || err == WSANOTINITIALISED)
            return INVALID_SOCKET;      // listener je zatvoren ili neupotrebljiv

        // prolazna greška (klijent je odustao, trenutno nema resursa): kratka pauza pa novi pokušaj
        if (WaitForSingleObject(hStop, ACCEPT_RETRY_MS) == WAIT_OBJECT_0)
            return INVALID_SOCKET;
    }
}

unsigned short NetLocalPort(SOCKET s)
{
    sockaddr_in addr;
    int len = sizeof(addr);
    if (getsockname(s, (sockaddr*)&addr, &len) == SOCKET_ERROR)
        return 0;
    return ntohs(addr.sin_port);
}

bool NetPeerClosed(SOCKET s)
{
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(s, &readable);
    timeval noWait = { 0, 0 };
    int ready = select(0, &readable, NULL, NULL, &noWait);
    if (ready == 0)
        return false;       // nema ni podataka ni zatvaranja
    if (ready == SOCKET_ERROR)
        return true;

    char c;
    return recv(s, &c, 1, MSG_PEEK) <= 0;   // 0 = uredno zatvorena, SOCKET_ERROR = prekinuta
}

/** Povezuje neblokirajući socket i čeka ishod, hStop ili istek vremena; posle uspeha socket je opet blokirajući. */
static bool ConnectOrStop(SOCKET s, const sockaddr* addr, int addrLen, HANDLE hStop, DWORD timeoutMs)
{
    HANDLE hConnect = WSACreateEvent();
    if (hConnect == WSA_INVALID_EVENT)
        return false;

    // blokirajući connect ka ugašenom računaru traje oko 20 s i ne može da se prekine; zato WSAEventSelect
    bool connected = false;
    if (WSAEventSelect(s, hConnect, FD_CONNECT) == 0 &&
        (connect(s, addr, addrLen) == 0 || WSAGetLastError() == WSAEWOULDBLOCK))
    {
        // hStop je na indeksu 0, pa ima prednost
        const DWORD MAX_WAIT_HANDLES = 2;
        HANDLE handles[MAX_WAIT_HANDLES];
        DWORD n = 0;
        if (hStop != NULL)
            handles[n++] = hStop;
        handles[n++] = hConnect;

        WSANETWORKEVENTS events;
        connected = WaitForMultipleObjects(n, handles, FALSE, timeoutMs) == WAIT_OBJECT_0 + (n - 1) &&
                    WSAEnumNetworkEvents(s, hConnect, &events) == 0 && events.iErrorCode[FD_CONNECT_BIT] == 0;
    }

    // SendAll i RecvAll očekuju blokirajući socket; WSAEventSelect mora da se ukine pre FIONBIO
    u_long nonBlocking = 0;
    if (connected)
        connected = WSAEventSelect(s, NULL, 0) == 0 && ioctlsocket(s, FIONBIO, &nonBlocking) == 0;
    WSACloseEvent(hConnect);
    return connected;
}

SOCKET NetConnect(const char* host, unsigned short port, HANDLE hStop, DWORD timeoutMs)
{
    if (host == NULL)
        return INVALID_SOCKET;

    addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    // getaddrinfo prihvata i IP adresu i ime računara; port se daje kao string
    const int PORT_STR_LEN = 8;
    char portStr[PORT_STR_LEN];
    sprintf_s(portStr, sizeof(portStr), "%u", port);

    addrinfo* list = NULL;
    if (getaddrinfo(host, portStr, &hints, &list) != 0)
        return INVALID_SOCKET;

    SOCKET s = INVALID_SOCKET;
    for (addrinfo* a = list; a != NULL && s == INVALID_SOCKET; a = a->ai_next)
    {
        if (hStop != NULL && WaitForSingleObject(hStop, 0) == WAIT_OBJECT_0)
            break;
        s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (s == INVALID_SOCKET)
            continue;
        if (!ConnectOrStop(s, a->ai_addr, (int)a->ai_addrlen, hStop, timeoutMs))
        {
            closesocket(s);
            s = INVALID_SOCKET;
        }
    }
    freeaddrinfo(list);
    return s;
}

void NetClose(SOCKET s)
{
    if (s == INVALID_SOCKET)
        return;
    shutdown(s, SD_BOTH);
    closesocket(s);
}
