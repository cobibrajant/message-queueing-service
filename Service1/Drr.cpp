#include "Drr.h"

void DrrInit(Drr* d, Queue* queues, const int quantum[NUM_PRIO])
{
    d->queues = queues;
    for (int i = 0; i < NUM_PRIO; i++)
    {
        d->quantum[i] = quantum[i];
        d->deficit[i] = 0;
    }
}

bool DrrRound(Drr* d, DrrEmit emit, void* context)
{
    for (int i = 0; i < NUM_PRIO; i++)
    {
        Queue* q = &d->queues[i];
        if (QueueIsEmpty(q))
        {
            d->deficit[i] = 0;      // prazan red ne skuplja kvantum
            continue;
        }

        d->deficit[i] += d->quantum[i];
        for (;;)
        {
            Message m;
            DequeueResult r = QueueDequeueIfFits(q, d->deficit[i], &m);
            if (r == DEQUEUE_TOO_BIG)
                break;              // deficit se čuva za sledeći krug
            if (r == DEQUEUE_EMPTY)
            {
                d->deficit[i] = 0;  // ispraznio se tokom kruga
                break;
            }
            d->deficit[i] -= m.size;
            if (!emit(context, &m))
                return false;
        }
    }
    return true;
}

bool DrrHasWork(Drr* d)
{
    for (int i = 0; i < NUM_PRIO; i++)
        if (!QueueIsEmpty(&d->queues[i]))
            return true;
    return false;
}
