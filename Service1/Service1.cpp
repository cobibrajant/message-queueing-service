#include "Config.h"
#include "Ingress.h"

#include <stdio.h>

/** Stop event servisa; globalan jer Ctrl+C handler nema parametar. */
static HANDLE g_hStopEvent = NULL;

/** Ctrl+C i Ctrl+Break pokreću uredno gašenje. */
static BOOL WINAPI OnConsoleEvent(DWORD type)
{
    if (type != CTRL_C_EVENT && type != CTRL_BREAK_EVENT)
        return FALSE;
    SetEvent(g_hStopEvent);
    return TRUE;
}

/** Pravi redove i događaje, radi do Ctrl+C, pa sve gasi; vraća izlazni kod procesa. */
static int Run(const ServiceConfig* config)
{
    Queue queues[NUM_PRIO] = {};
    int ready = 0;
    while (ready < NUM_PRIO && QueueInit(&queues[ready], config->queueCapacity))
        ready++;

    g_hStopEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
    // handler se prijavljuje pre pokretanja niti, da Ctrl+C ni tada ne prekine proces bez gašenja
    if (g_hStopEvent != NULL)
        SetConsoleCtrlHandler(OnConsoleEvent, TRUE);
    HANDLE hMsgEvent = CreateEvent(NULL, FALSE, FALSE, NULL);

    int exitCode = 1;
    Ingress ingress;
    if (ready == NUM_PRIO && g_hStopEvent != NULL && hMsgEvent != NULL &&
        IngressStart(&ingress, config->port, queues, g_hStopEvent, hMsgEvent))
    {
        printf("Servis 1 slusa na portu %u (kapacitet reda %d). Ctrl+C za kraj.\n",
               IngressPort(&ingress), config->queueCapacity);

        WaitForSingleObject(g_hStopEvent, INFINITE);    // ovde kasnije radi DRR nit
        IngressStop(&ingress);

        printf("Primljeno poruka: %ld, neispravnih veza: %ld, odbijenih: %ld\n",
               ingress.received, ingress.invalid, ingress.busy);
        exitCode = 0;
    }
    else
        printf("Pokretanje nije uspelo (port %u)\n", config->port);

    if (hMsgEvent != NULL)
        CloseHandle(hMsgEvent);
    if (g_hStopEvent != NULL)
    {
        SetConsoleCtrlHandler(OnConsoleEvent, FALSE);
        CloseHandle(g_hStopEvent);
    }
    for (int i = 0; i < ready; i++)
        QueueDestroy(&queues[i]);
    return exitCode;
}

int main(int argc, char** argv)
{
    ServiceConfig config;
    if (!ConfigParse(argc, argv, &config))
    {
        printf("Upotreba: Service1 [--port N] [--capacity N]\n");
        return 1;
    }

    if (!NetInit())
    {
        printf("WinSock nije inicijalizovan\n");
        return 1;
    }
    int exitCode = Run(&config);
    NetCleanup();
    return exitCode;
}
