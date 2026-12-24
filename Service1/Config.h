#pragma once

#include "Constants.h"

#include <stdint.h>

/** Podešavanja Servisa 1 iz argumenata komandne linije. */
struct ServiceConfig
{
    unsigned short port;    /**< port za klijente */
    int queueCapacity;      /**< kapacitet svakog reda po prioritetu */
    const char* s2Host;     /**< adresa Servisa 2, pokazuje u argv ili na podrazumevani tekst */
    unsigned short s2Port;  /**< port Servisa 2 za Servis 1 */
    int quantum[NUM_PRIO];  /**< DRR kvantum po redu u bajtovima */
    uint64_t rateBps;       /**< izlazna propusnost u B/s, 0 = bez ograničenja */
};

/** Postavlja podrazumevane vrednosti pa čita --port, --capacity, --s2-host, --s2-port, --quanta a,b,c,d i --rate; false za neispravan unos. */
bool ConfigParse(int argc, char** argv, ServiceConfig* out);
