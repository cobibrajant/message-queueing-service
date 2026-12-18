#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

/** Inicijalizuje WinSock (WSAStartup 2.2); svaki uspešan NetInit traži jedan NetCleanup. */
bool NetInit();

/** Gasi WinSock (WSACleanup); poziva se posle zatvaranja svih soketa. */
void NetCleanup();

/** Šalje tačno len bajtova (ponavlja send); false na grešku ili zatvorenu vezu. */
bool SendAll(SOCKET s, const char* buf, int len);

/** Prima tačno len bajtova (ponavlja recv); false na grešku ili ako se veza zatvori pre kraja. */
bool RecvAll(SOCKET s, char* buf, int len);

/** Otvara TCP prihvatni socket na svim IPv4 adresama i datom portu (0 = bira sistem); INVALID_SOCKET na grešku (uzrok: WSAGetLastError). */
SOCKET NetListen(unsigned short port);

/** Čeka sledećeg klijenta i ponavlja posle prolaznih grešaka; INVALID_SOCKET kad je hStop signaliziran ili listener zatvoren. */
SOCKET NetAccept(SOCKET listener, HANDLE hStop);

/** Lokalni port soketa (npr. posle NetListen(0)); 0 na grešku. */
unsigned short NetLocalPort(SOCKET s);

/** Proverava bez čekanja da li je druga strana zatvorila vezu; ne troši pristigle podatke. */
bool NetPeerClosed(SOCKET s);

/** Povezuje se na host (IPv4 adresa ili ime) i port; INVALID_SOCKET na grešku, istek timeoutMs ili signaliziran hStop (može NULL; ne prekida DNS upit za ime). */
SOCKET NetConnect(const char* host, unsigned short port, HANDLE hStop = NULL, DWORD timeoutMs = INFINITE);

/** Zatvara socket (shutdown + closesocket), što odblokira recv/accept u drugoj niti; INVALID_SOCKET se ignoriše. */
void NetClose(SOCKET s);
