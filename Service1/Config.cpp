#include "Config.h"

#include "Constants.h"

#include <stdlib.h>
#include <string.h>

const long MAX_PORT = 65535;
const long MAX_QUEUE_CAPACITY = 10000;    // 4 puna reda x 4096 B = oko 160 MB
const int DECIMAL = 10;
const int ARGS_PER_OPTION = 2;   // --ime vrednost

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

bool ConfigParse(int argc, char** argv, ServiceConfig* out)
{
    out->port = DEFAULT_SERVICE1_PORT;
    out->queueCapacity = DEFAULT_QUEUE_CAPACITY;

    for (int i = 1; i < argc; i += ARGS_PER_OPTION)
    {
        if (i + 1 >= argc)
            return false;

        long value = 0;
        if (strcmp(argv[i], "--port") == 0 && ReadNumber(argv[i + 1], 1, MAX_PORT, &value))
            out->port = (unsigned short)value;
        else if (strcmp(argv[i], "--capacity") == 0 && ReadNumber(argv[i + 1], 1, MAX_QUEUE_CAPACITY, &value))
            out->queueCapacity = (int)value;
        else
            return false;
    }
    return true;
}
