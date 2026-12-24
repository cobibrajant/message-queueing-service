#include "Protocol.h"

#include <winsock2.h>
#include <string.h>

// htonl/ntohl su u ws2_32; statička biblioteka ga ne linkuje, pa se traži od linkera programa
#pragma comment(lib, "ws2_32.lib")

// položaj polja u zaglavlju: tri int32 pa uint64
const int OFF_CLIENT_ID = 0;
const int OFF_PRIORITY = 4;
const int OFF_SIZE = 8;
const int OFF_WAIT_US = 12;

const int U64_BYTES = 8;
const int BITS_PER_BYTE = 8;

/** Upisuje 32-bitnu vrednost u mrežnom redosledu bajtova. */
static void Put32(char* p, int value)
{
    u_long net = htonl((u_long)value);
    memcpy(p, &net, sizeof(net));
}

/** Čita 32-bitnu vrednost iz mrežnog redosleda bajtova. */
static int Get32(const char* p)
{
    u_long net;
    memcpy(&net, p, sizeof(net));
    return (int)ntohl(net);
}

/** Upisuje 64-bitnu vrednost bajt po bajt, najviši bajt prvi. */
static void Put64(char* p, uint64_t value)
{
    for (int k = 0; k < U64_BYTES; k++)
        p[k] = (char)(value >> (BITS_PER_BYTE * (U64_BYTES - 1 - k)));
}

/** Čita 64-bitnu vrednost upisanu sa Put64. */
static uint64_t Get64(const char* p)
{
    uint64_t value = 0;
    for (int k = 0; k < U64_BYTES; k++)
        value = (value << BITS_PER_BYTE) | (unsigned char)p[k];
    return value;
}

void HeaderPack(char out[HDR_SIZE], int clientId, int priority, int size, uint64_t waitUs)
{
    Put32(out + OFF_CLIENT_ID, clientId);
    Put32(out + OFF_PRIORITY, priority);
    Put32(out + OFF_SIZE, size);
    Put64(out + OFF_WAIT_US, waitUs);
}

void HeaderUnpack(const char in[HDR_SIZE], int* clientId, int* priority, int* size, uint64_t* waitUs)
{
    *clientId = Get32(in + OFF_CLIENT_ID);
    *priority = Get32(in + OFF_PRIORITY);
    *size = Get32(in + OFF_SIZE);
    *waitUs = Get64(in + OFF_WAIT_US);
}

void HelloPack(char out[HELLO_SIZE], int clientId)
{
    Put32(out, clientId);
}

int HelloUnpack(const char in[HELLO_SIZE])
{
    return Get32(in);
}

bool HeaderFieldsValid(int priority, int size)
{
    return priority >= 0 && priority < NUM_PRIO && size >= 1 && size <= MAX_MSG_SIZE;
}
