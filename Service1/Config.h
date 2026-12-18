#pragma once

/** Podešavanja Servisa 1 iz argumenata komandne linije. */
struct ServiceConfig
{
    unsigned short port;    /**< port za klijente */
    int queueCapacity;      /**< kapacitet svakog reda po prioritetu */
};

/** Postavlja podrazumevane vrednosti pa čita "--port N" i "--capacity N"; false za nepoznat argument ili neispravnu vrednost. */
bool ConfigParse(int argc, char** argv, ServiceConfig* out);
