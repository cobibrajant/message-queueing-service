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

/** Povezuje se na host (IPv4 adresa ili ime) i port; INVALID_SOCKET na grešku. */
SOCKET NetConnect(const char* host, unsigned short port);

/** Zatvara socket (shutdown + closesocket), što odblokira recv/accept u drugoj niti; INVALID_SOCKET se ignoriše. */
void NetClose(SOCKET s);
