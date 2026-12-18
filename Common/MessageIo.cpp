#include "MessageIo.h"

#include "Protocol.h"

#include <stdlib.h>
#include <string.h>

bool MessageSend(SOCKET s, const Message* m)
{
    if (m->data == NULL || !HeaderFieldsValid(m->priority, m->size))
        return false;

    // zaglavlje i podaci idu u jednom baferu: dva mala send-a bi Nagle-ov algoritam mogao da uspori
    char frame[HDR_SIZE + MAX_MSG_SIZE];
    HeaderPack(frame, m->clientId, m->priority, m->size, m->waitUs);
    memcpy(frame + HDR_SIZE, m->data, (size_t)m->size);
    return SendAll(s, frame, HDR_SIZE + m->size);
}

RecvStatus MessageRecv(SOCKET s, Message* out)
{
    memset(out, 0, sizeof(*out));

    char header[HDR_SIZE];
    if (!RecvAll(s, header, HDR_SIZE))
        return RECV_CLOSED;
    HeaderUnpack(header, &out->clientId, &out->priority, &out->size, &out->waitUs);

    // provera pre malloc-a: veličina dolazi sa mreže
    if (!HeaderFieldsValid(out->priority, out->size))
        return RECV_INVALID;

    out->data = (char*)malloc((size_t)out->size);
    if (out->data == NULL)
        return RECV_NO_MEMORY;

    if (!RecvAll(s, out->data, out->size))
    {
        free(out->data);
        out->data = NULL;
        return RECV_CLOSED;
    }
    return RECV_OK;
}
