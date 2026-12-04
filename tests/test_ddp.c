/* Unit tests: DDP packet building and capture reply parser. */
#include "capture.h"
#include "output.h"
#include "testlib.h"

#include <string.h>

static void test_header(void)
{
    uint8_t data[342], pkt[400];
    for (int i = 0; i < 342; i++)
        data[i] = (uint8_t)i;
    int n = ddp_build(pkt, sizeof(pkt), 7, 1, 0, data, 342);
    CHECK_EQ(n, 352);
    CHECK_EQ(pkt[0], 0x41); /* version 1 + PUSH */
    CHECK_EQ(pkt[1], 7);
    CHECK_EQ(pkt[2], 0x0B); /* RGB, 8 bit */
    CHECK_EQ(pkt[3], 1);
    CHECK_EQ(pkt[4] | pkt[5] | pkt[6] | pkt[7], 0);
    CHECK_EQ(pkt[8], 0x01); /* 342 = 0x0156 */
    CHECK_EQ(pkt[9], 0x56);
    CHECK(!memcmp(pkt + 10, data, 342));
}

static void test_offset_and_limits(void)
{
    uint8_t data[DDP_MAX_DATA + 3] = {0}, pkt[DDP_HEADER_LEN + DDP_MAX_DATA + 8];
    int n = ddp_build(pkt, sizeof(pkt), 0x1F, 1, 0x01020304, data, 3);
    CHECK_EQ(n, 13);
    CHECK_EQ(pkt[1], 0x0F); /* only 4-bit sequence */
    CHECK_EQ(pkt[4], 1);
    CHECK_EQ(pkt[7], 4);
    CHECK_EQ(ddp_build(pkt, sizeof(pkt), 1, 1, 0, data, DDP_MAX_DATA + 3), -1);
    CHECK_EQ(ddp_build(pkt, 20, 1, 1, 0, data, 342), -1);
}

static void test_parse_reply(void)
{
    int ret, w, h;
    char path[64];
    CHECK_EQ(capture_parse_reply("(0, 480, 270, '/tmp/amb_frame.jpg')\n", &ret, &w, &h, path,
                                 sizeof(path)),
             0);
    CHECK_EQ(ret, 0);
    CHECK_EQ(w, 480);
    CHECK_EQ(h, 270);
    CHECK(!strcmp(path, "/tmp/amb_frame.jpg"));
    CHECK_EQ(capture_parse_reply("iiis 0 480 270 \"/tmp/amb_frame.jpg\"\n", &ret, &w, &h, path,
                                 sizeof(path)),
             0);
    CHECK_EQ(w, 480);
    CHECK(!strcmp(path, "/tmp/amb_frame.jpg"));
    /* error replies with an empty path (seen on the TV: iiis -2 0 0 "") */
    CHECK_EQ(capture_parse_reply("iiis -2 0 0 \"\"\n", &ret, &w, &h, path, sizeof(path)), 0);
    CHECK_EQ(ret, -2);
    CHECK(!strcmp(path, ""));
    CHECK_EQ(capture_parse_reply("(int32 -6, int32 0, int32 0, '')", &ret, &w, &h, path,
                                 sizeof(path)),
             0);
    CHECK_EQ(ret, -6);
    CHECK_EQ(capture_parse_reply("iiis 0 480 270 \"/tmp/no-end", &ret, &w, &h, path,
                                 sizeof(path)),
             -1);
    CHECK_EQ(capture_parse_reply("Error: GDBus.Error:...", &ret, &w, &h, path, sizeof(path)), -1);
}

int main(void)
{
    RUN(test_header);
    RUN(test_offset_and_limits);
    RUN(test_parse_reply);
    TEST_DONE();
}
