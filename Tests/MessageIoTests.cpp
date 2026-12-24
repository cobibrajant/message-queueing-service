#include "MessageIoTests.h"
#include "TestFramework.h"
#include "TestSockets.h"
#include "MessageIo.h"
#include "Protocol.h"

#include <stdlib.h>
#include <string.h>

/** Poruka nad tuđim baferom (ne oslobađa se). */
static Message MakeMsg(int priority, int size, char* data)
{
    Message m;
    memset(&m, 0, sizeof(m));
    m.clientId = 7;
    m.priority = priority;
    m.size = size;
    m.data = data;
    m.waitUs = 5000000000ULL;   // više od 32 bita
    return m;
}

static void TestRoundTrip()
{
    SocketPair p;
    REQUIRE(OpenPair(&p));
    char data[MAX_MSG_SIZE];
    for (int i = 0; i < MAX_MSG_SIZE; i++)
        data[i] = (char)(i % 251);

    // najmanja i najveća poruka jedna za drugom: granice poruka ostaju tačne
    const int sizes[] = { 1, MAX_MSG_SIZE, 500 };
    for (int i = 0; i < 3; i++)
    {
        Message m = MakeMsg(i, sizes[i], data);
        CHECK(MessageSend(p.client, &m));
    }
    for (int i = 0; i < 3; i++)
    {
        Message in;
        REQUIRE(MessageRecv(p.server, &in) == RECV_OK);
        CHECK(in.clientId == 7 && in.priority == i && in.size == sizes[i]);
        CHECK(in.waitUs == 5000000000ULL);
        CHECK(memcmp(in.data, data, (size_t)in.size) == 0);
        free(in.data);
    }
    ClosePair(&p);
}

static void TestSendRejectsInvalid()
{
    SocketPair p;
    REQUIRE(OpenPair(&p));
    char data[4] = { 0 };
    Message m = MakeMsg(0, 0, data);
    CHECK(!MessageSend(p.client, &m));
    m = MakeMsg(0, MAX_MSG_SIZE + 1, data);
    CHECK(!MessageSend(p.client, &m));
    m = MakeMsg(NUM_PRIO, 4, data);
    CHECK(!MessageSend(p.client, &m));
    m = MakeMsg(0, 4, NULL);
    CHECK(!MessageSend(p.client, &m));
    ClosePair(&p);
}

/** Šalje samo zaglavlje i proverava ishod prijema. */
static void ExpectInvalidHeader(int priority, int size)
{
    SocketPair p;
    REQUIRE(OpenPair(&p));
    char header[HDR_SIZE];
    HeaderPack(header, 1, priority, size, 0);
    CHECK(SendAll(p.client, header, HDR_SIZE));
    Message in;
    CHECK(MessageRecv(p.server, &in) == RECV_INVALID);
    CHECK(in.data == NULL);
    ClosePair(&p);
}

static void TestRecvInvalidHeader()
{
    ExpectInvalidHeader(0, 0);
    ExpectInvalidHeader(0, MAX_MSG_SIZE + 1);
    ExpectInvalidHeader(0, -1);
    ExpectInvalidHeader(NUM_PRIO, 10);
    ExpectInvalidHeader(-1, 10);
}

static void TestRecvPartialMessage()
{
    // veza puca usred podataka: delimična poruka se oslobađa i ne vraća pozivaocu
    SocketPair p;
    REQUIRE(OpenPair(&p));
    char frame[HDR_SIZE + 50] = { 0 };
    HeaderPack(frame, 1, 0, 100, 0);
    CHECK(SendAll(p.client, frame, sizeof(frame)));
    NetClose(p.client);
    p.client = INVALID_SOCKET;
    Message in;
    CHECK(MessageRecv(p.server, &in) == RECV_CLOSED);
    CHECK(in.data == NULL);
    ClosePair(&p);
}

void RunMessageIoTests()
{
    printf("MessageIo:\n");
    if (!NetInit())
    {
        CHECK(!"NetInit");
        g_testsFailed++;
        return;
    }
    RUN_TEST(TestRoundTrip);
    RUN_TEST(TestSendRejectsInvalid);
    RUN_TEST(TestRecvInvalidHeader);
    RUN_TEST(TestRecvPartialMessage);
    NetCleanup();
}
