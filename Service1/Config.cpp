#include "Config.h"

#include <stdlib.h>
#include <string.h>

const long MAX_PORT = 65535;
const long MAX_QUEUE_CAPACITY = 10000;    // 4 puna reda x 4096 B = oko 160 MB
const int DECIMAL = 10;
const int ARGS_PER_OPTION = 2;   // --ime vrednost
const long MAX_QUANTUM = 1000000;
const long MAX_RATE_BPS = 1000000000;
const int DEFAULT_QUANTA[NUM_PRIO] = { 4000, 2000, 1000, 500 };
const char* const DEFAULT_SERVICE2_HOST = "127.0.0.1";

/** Čita ceo broj iz [min, max]; false ako tekst nije u celini broj ili je van opsega. */
static bool ReadNumber(const char* text, long min, long max, long* out)
{
    char* end = NULL;
    long value = strtol(text, &end, DECIMAL);
    if (end == text || *end != '\0' || value < min || value > max)
        return false;
    *out = value;
    return true;
}

/** Čita tačno NUM_PRIO kvantuma razdvojenih zarezom. */
static bool ReadQuanta(const char* text, int out[NUM_PRIO])
{
    const char* at = text;
    for (int i = 0; i < NUM_PRIO; i++)
    {
        char* end = NULL;
        long value = strtol(at, &end, DECIMAL);
        char separator = i + 1 < NUM_PRIO ? ',' : '\0';
        if (end == at || *end != separator || value < 1 || value > MAX_QUANTUM)
            return false;
        out[i] = (int)value;
        at = end + 1;
    }
    return true;
}

bool ConfigParse(int argc, char** argv, ServiceConfig* out)
{
    out->port = DEFAULT_SERVICE1_PORT;
    out->queueCapacity = DEFAULT_QUEUE_CAPACITY;
    out->s2Host = DEFAULT_SERVICE2_HOST;
    out->s2Port = DEFAULT_SERVICE2_PORT;
    memcpy(out->quantum, DEFAULT_QUANTA, sizeof(DEFAULT_QUANTA));
    out->rateBps = 0;

    for (int i = 1; i < argc; i += ARGS_PER_OPTION)
    {
        if (i + 1 >= argc)
            return false;

        long value = 0;
        if (strcmp(argv[i], "--port") == 0 && ReadNumber(argv[i + 1], 1, MAX_PORT, &value))
            out->port = (unsigned short)value;
        else if (strcmp(argv[i], "--capacity") == 0 && ReadNumber(argv[i + 1], 1, MAX_QUEUE_CAPACITY, &value))
            out->queueCapacity = (int)value;
        else if (strcmp(argv[i], "--s2-host") == 0 && argv[i + 1][0] != '\0')
            out->s2Host = argv[i + 1];
        else if (strcmp(argv[i], "--s2-port") == 0 && ReadNumber(argv[i + 1], 1, MAX_PORT, &value))
            out->s2Port = (unsigned short)value;
        else if (strcmp(argv[i], "--quanta") == 0 && ReadQuanta(argv[i + 1], out->quantum))
            continue;
        else if (strcmp(argv[i], "--rate") == 0 && ReadNumber(argv[i + 1], 0, MAX_RATE_BPS, &value))
            out->rateBps = (uint64_t)value;
        else
            return false;
    }
    return true;
}
