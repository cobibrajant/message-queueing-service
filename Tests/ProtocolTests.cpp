#include "ProtocolTests.h"
#include "TestFramework.h"
#include "Protocol.h"

#include <limits.h>
#include <string.h>

/** Pakuje pa raspakuje i poredi sva četiri polja. */
static bool RoundTrip(int clientId, int priority, int size, uint64_t waitUs)
{
    char header[HDR_SIZE];
    HeaderPack(header, clientId, priority, size, waitUs);

    int c = 0, p = 0, s = 0;
    uint64_t w = 0;
    HeaderUnpack(header, &c, &p, &s, &w);
    return c == clientId && p == priority && s == size && w == waitUs;
}

static void TestRoundTrip()
{
    CHECK(RoundTrip(1, 0, 1, 0));
    CHECK(RoundTrip(42, 3, MAX_MSG_SIZE, 1234567));
}

static void TestRoundTripExtremes()
{
    CHECK(RoundTrip(INT_MAX, NUM_PRIO - 1, INT_MAX, UINT64_MAX));
    CHECK(RoundTrip(-1, -1, -1, 0x8000000000000000ULL));
    CHECK(RoundTrip(INT_MIN, 0, 0, 0xFF000000000000FFULL));
}

static void TestBigEndianLayout()
{
    char header[HDR_SIZE];
    HeaderPack(header, 0x01020304, 0x05060708, 0x090A0B0C, 0x1112131415161718ULL);

    const unsigned char expected[HDR_SIZE] = {
        0x01, 0x02, 0x03, 0x04,
        0x05, 0x06, 0x07, 0x08,
        0x09, 0x0A, 0x0B, 0x0C,
        0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18 };
    CHECK(memcmp(header, expected, HDR_SIZE) == 0);
}

static void TestFieldValidation()
{
    CHECK(HeaderFieldsValid(0, 1));
    CHECK(HeaderFieldsValid(NUM_PRIO - 1, MAX_MSG_SIZE));
    CHECK(!HeaderFieldsValid(-1, 10));
    CHECK(!HeaderFieldsValid(NUM_PRIO, 10));
    CHECK(!HeaderFieldsValid(0, 0));
    CHECK(!HeaderFieldsValid(0, -1));
    CHECK(!HeaderFieldsValid(0, MAX_MSG_SIZE + 1));
}

static void TestHello()
{
    const int ids[] = { 0, 1, -1, 0x01020304, INT_MAX };
    for (int i = 0; i < (int)(sizeof(ids) / sizeof(ids[0])); i++)
    {
        char hello[HELLO_SIZE];
        HelloPack(hello, ids[i]);
        CHECK(HelloUnpack(hello) == ids[i]);
    }

    char hello[HELLO_SIZE];
    HelloPack(hello, 0x01020304);
    const unsigned char expected[HELLO_SIZE] = { 0x01, 0x02, 0x03, 0x04 };
    CHECK(memcmp(hello, expected, HELLO_SIZE) == 0);
}

void RunProtocolTests()
{
    printf("Protocol:\n");
    RUN_TEST(TestRoundTrip);
    RUN_TEST(TestRoundTripExtremes);
    RUN_TEST(TestBigEndianLayout);
    RUN_TEST(TestFieldValidation);
    RUN_TEST(TestHello);
}
