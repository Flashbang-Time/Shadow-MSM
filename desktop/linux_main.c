// SPDX-License-Identifier: GPL-3.0-only
/* Freestanding ARM Linux process: no libc, dynamic linker or application heap. */
#include "desktop_model.h"
#include "shadow_link_uapi.h"
#include <stddef.h>
void *memcpy(void *dest, const void *src, size_t n)
{
    uint8_t *d = dest;
    const uint8_t *s = src;
    while (n--)
        *d++ = *s++;
    return dest;
}
void *memset(void *dest, int c, size_t n)
{
    uint8_t *d = dest;
    while (n--)
        *d++ = (uint8_t)c;
    return dest;
}
int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *x = a, *y = b;
    while (n--) {
        if (*x != *y)
            return *x - *y;
        x++;
        y++;
    }
    return 0;
}
static long call3(long nr, long a, long b, long c)
{
    register long r0 asm("r0") = a, r1 asm("r1") = b, r2 asm("r2") = c, r7 asm("r7") = nr;
    asm volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory", "cc");
    return r0;
}
int __aeabi_idiv0(int value)
{
    (void)value;
    static const char message[]="Shadow desktop: integer division fault\n";
    call3(4,2,(long)message,sizeof(message)-1);
    call3(1,2,0,0);
    for(;;){}
}
int64_t __aeabi_ldiv0(int64_t value)
{
    (void)value;
    __aeabi_idiv0(0);
    return 0;
}
static void say(const char *s)
{
    size_t n = 0;
    while (s[n])
        n++;
    while (n) {
        long r = call3(4, 1, (long)s, (long)n);
        if (r <= 0)
            return;
        s += r;
        n -= (size_t)r;
    }
}
static void nap(unsigned ms)
{
    long t[2] = {(long)(ms / 1000), (long)(ms % 1000) * 1000000L};
    while (call3(162, (long)t, (long)t, 0) == -4) {
    }
}
static int equal(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}
static int fd = -1;
static uint8_t packet_sequence;
static long link_error;
static uint32_t failed_address, failed_completed, observed;
static const char *link_stage;
static void hex(uint32_t value)
{
    char text[9];
    static const char digits[] = "0123456789ABCDEF";
    for (unsigned i = 0; i < 8; i++)
        text[i] = digits[(value >> (28U - 4U * i)) & 15U];
    text[8] = 0;
    say(text);
}
static void failure(void)
{
    static const char *previous;
    static long error;
    static uint32_t address, completed, value;
    if (previous == link_stage && error == link_error && address == failed_address &&
        completed == failed_completed && value == observed)
        return;
    previous = link_stage;
    error = link_error;
    address = failed_address;
    completed = failed_completed;
    value = observed;
    say("Shadow desktop: stage="); say(link_stage);
    say(" error=0x"); hex((uint32_t)link_error);
    say(" address=0x"); hex(failed_address);
    say(" completed=0x"); hex(failed_completed);
    say(" observed=0x"); hex(observed); say("\n");
}
static int transfer(uint32_t address, uint32_t count, uint32_t flags, uint8_t *data)
{
    struct shadow_reg_xfer x;
    memset(&x,0,sizeof(x));
    x.address = address;
    x.count = count;
    x.flags = flags;
    x.completed = 0;
    if (flags & SHADOW_XFER_WRITE)
        memcpy(x.data, data, count);
    else
        memset(x.data, 0, count);
    long r = call3(54, fd, SHADOW_LINK_XFER_IOCTL, (long)&x);
    if (r < 0 || x.completed != count) {
        link_error = r < 0 ? r : -5;
        failed_address = address;
        failed_completed = x.completed;
        return -1;
    }
    if (!(flags & SHADOW_XFER_WRITE))
        memcpy(data, x.data, count);
    return 0;
}
static int reg_read(uint32_t address, uint8_t *v) { return transfer(address, 1, 0, v); }
static int reg_write(uint32_t address, uint8_t v)
{
    return transfer(address, 1, SHADOW_XFER_WRITE, &v);
}
static int send(void *ctx, uint8_t *p, size_t n)
{
    (void)ctx;
    uint8_t state = 0, ack = 0;
    if (!sd_packet_valid(p, n))
        return -1;
    unsigned polls;
    for (polls = 0; polls < 400; polls++) {
        if (reg_read(SD_GPU_STATE, &state))
            return -1;
        if (state & 1U)
            break;
        nap(5);
    }
    if (polls == 400) {
        link_error = -110;
        failed_address = SD_GPU_STATE;
        observed = state;
        return -1;
    }
    if (reg_write(SD_GPU_RESET, 0xa5) || transfer(SD_GPU_DATA, (uint32_t)n, SHADOW_XFER_WRITE, p))
        return -1;
    packet_sequence++;
    if (reg_write(SD_GPU_COMMIT, packet_sequence) || reg_read(SD_GPU_ACK, &ack))
        return -1;
    if (ack != packet_sequence) {
        link_error = -71;
        failed_address = SD_GPU_ACK;
        observed = ack;
        return -1;
    }
    return 0;
}
static int self_send(void *ctx, uint8_t *p, size_t n)
{
    unsigned *count = ctx;
    if (!sd_packet_valid(p, n))
        return -1;
    (*count)++;
    return 0;
}
int desktop_main(int argc, char **argv)
{
    static struct sd_desktop model;
    sd_desktop_init(&model);
    if (argc > 1 && equal(argv[1], "--selftest")) {
        char pi[24];
        sd_calculate_pi(pi);
        unsigned count = 0;
        if (!equal(pi, "3.141592653589") || sd_desktop_publish(&model, self_send, &count) ||
            count < 30)
            return 1;
        say("PASS: ARM Linux desktop model, packet CRCs and integer Pi = ");
        say(pi);
        say("\n");
        return 0;
    }
    int announced = 0;
    say("Shadow desktop: Linux owns applications; Pico owns rasterization.\n");
    for (;;) {
        link_error = 0;
        failed_address = failed_completed = observed = 0;
        link_stage = "open";
        fd = (int)call3(5, (long)"/dev/shadow-link", 2, 0);
        uint8_t caps = 0, version = 0;
        if (fd < 0) { link_error = fd; goto retry; }
        link_stage = "initialize";
        link_error = call3(54, fd, SHADOW_LINK_RESET_IOCTL, 0);
        if (link_error < 0)
            goto retry;
        link_stage = "capabilities";
        if (reg_read(0xf3, &caps)) goto retry;
        if (!(caps & SD_CAP_DESKTOP)) {
            link_error = -71; failed_address = 0xf3; observed = caps; goto retry;
        }
        link_stage = "desktop version";
        if (reg_read(SD_GPU_INFO, &version)) goto retry;
        if (version != SD_GPU_VERSION) {
            link_error = -71; failed_address = SD_GPU_INFO; observed = version; goto retry;
        }
        packet_sequence = 0;
        model.drag = -1;
        link_stage = "publish scene";
        if (sd_desktop_publish(&model, send, 0))
            goto retry;
        if (announced!=1) {
            say("Shadow desktop: connected. Open the Pico USB viewer; click Hello World or Pi "
                "Calculator.\n");
            announced = 1;
        }
        for (;;) {
            link_stage = "input events";
            uint8_t state = 0, seq = 0, event[12];
            if (reg_read(SD_EVENT_STATE, &state))
                break;
            if (state & 0x80U)
                model.drag = -1;
            if (!(state & 1U)) {
                if (state & 0x80U)
                    reg_write(SD_EVENT_POP, 0xa5);
                nap(20);
                continue;
            }
            if (reg_read(SD_EVENT_SEQ, &seq) ||
                transfer(SD_EVENT_DATA, 12, SHADOW_XFER_INCREMENT, event) ||
                reg_write(SD_EVENT_POP, seq) || sd_desktop_input(&model, event, send, 0))
                break;
        }
    retry:
        failure();
        if (fd >= 0) {
            call3(6, fd, 0, 0);
            fd = -1;
        }
        if (!announced) {
            say("Shadow desktop: waiting for the Pico desktop firmware on CLK/CMD/GND.\n");
            announced = -1;
        }
        nap(1000);
    }
}
