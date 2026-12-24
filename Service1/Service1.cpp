#include "Config.h"
#include "Ingress.h"
#include "Scheduler.h"

#include <stdio.h>
#include <string.h>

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

/** Pokreće DRR nit i prijem, čeka Ctrl+C i gasi ih; false ako pokretanje ne uspe. */
static bool Serve(const ServiceConfig* config, Queue* queues, HANDLE hMsgEvent)
{
    SchedulerConfig link;
    link.host = config->s2Host;
    link.port = config->s2Port;
    memcpy(link.quantum, config->quantum, sizeof(link.quantum));
    link.rateBps = config->rateBps;

    Scheduler scheduler;
    if (!SchedulerStart(&scheduler, &link, queues, g_hStopEvent, hMsgEvent))
        return false;

    Ingress ingress;
    bool started = IngressStart(&ingress, config->port, queues, g_hStopEvent, hMsgEvent);
    if (started)
    {
        printf("Servis 1 slusa na portu %u (kapacitet reda %d), salje na %s:%u. Ctrl+C za kraj.\n",
               IngressPort(&ingress), config->queueCapacity, config->s2Host, config->s2Port);

        WaitForSingleObject(g_hStopEvent, INFINITE);
        IngressStop(&ingress);
    }
    SchedulerStop(&scheduler);

    if (started)
    {
        int queued = 0;
        for (int i = 0; i < NUM_PRIO; i++)
            queued += QueueCount(&queues[i]);
        printf("Primljeno poruka: %ld, neispravnih veza: %ld, odbijenih: %ld\n",
               ingress.received, ingress.invalid, ingress.busy);
        printf("Poslato: %ld, veza sa Servisom 2: %ld, neposlato pri gasenju: %ld\n",
               scheduler.sent, scheduler.connects, scheduler.dropped + queued);
    }
    return started;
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
    if (ready == NUM_PRIO && g_hStopEvent != NULL && hMsgEvent != NULL && Serve(config, queues, hMsgEvent))
        exitCode = 0;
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
        printf("Upotreba: Service1 [--port N] [--capacity N] [--s2-host H] [--s2-port N] [--quanta a,b,c,d] [--rate B/s]\n");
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
