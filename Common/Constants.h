#pragma once

/** Broj prioriteta; 0 je najviši. */
#define NUM_PRIO 4

/** Najveća veličina podataka jedne poruke u bajtovima. */
#define MAX_MSG_SIZE 4096

/** Veličina zaglavlja na žici: clientId(4) + priority(4) + size(4) + waitUs(8). */
#define HDR_SIZE 20

/** Najmanji razmak između dva ista upozorenja u ispisu servisa (ms). */
#define WARN_INTERVAL_MS 1000

/** Handshake posle konekcije: klijent šalje clientId (HELLO_SIZE bajtova), servis odgovara jednim bajtom statusa. */
#define HELLO_SIZE 4

/** Status handshake-a: klijent je prihvaćen. */
#define HELLO_OK 0

/** Status handshake-a: clientId je već povezan, veza se zatvara. */
#define HELLO_BUSY 1

/** Podrazumevani port na kom Servis 1 prima klijente. */
#define DEFAULT_SERVICE1_PORT 5100

/** Podrazumevani port na kom Servis 2 prima Servis 1. */
#define DEFAULT_SERVICE2_PORT 5200

/** Podrazumevani kapacitet reda po prioritetu (broj poruka). */
#define DEFAULT_QUEUE_CAPACITY 100

static_assert(HDR_SIZE == 4 + 4 + 4 + 8, "HDR_SIZE mora da odgovara zaglavlju: 3 x int32 + uint64");
