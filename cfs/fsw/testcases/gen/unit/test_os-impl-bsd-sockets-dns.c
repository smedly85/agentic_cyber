#include "osal/src/os/portable/os-impl-bsd-sockets-dns.c"
#include <arpa/inet.h>
#include "unit.h"

static OS_SockAddr_t address(void)
{
    OS_SockAddr_t a;
    CHECK_INT(OS_SocketAddrInit(&a, OS_SocketDomain_INET), OS_SUCCESS);
    return a;
}

TEST(OS_SocketAddrFromString_Impl__reads_a_dotted_address)
{
    OS_SockAddr_t       a  = address();
    struct sockaddr_in *in = (void *)&a.AddrData;
    in->sin_port = 1234;
    CHECK_INT(OS_SocketAddrFromString_Impl(&a, "@{127.0.0.1|10.20.30.40}@"), OS_SUCCESS);
    CHECK_INT(ntohl(in->sin_addr.s_addr), @{0x7F000001|0x0A141E28}@);
    CHECK_INT(in->sin_port, 1234); /* the port is not part of it */
    CHECK_INT(in->sin_family, AF_INET);
    CHECK_INT(a.ActualLength, sizeof *in);
}

TEST(OS_SocketAddrFromString_Impl__refuses_other_text_and_families)
{
    OS_SockAddr_t a = address();
    CHECK(OS_SocketAddrFromString_Impl(&a, "@{not an address|1.2.3.4.5}@") != OS_SUCCESS);
    CHECK_INT(((struct sockaddr_in *)&a.AddrData)->sin_addr.s_addr, 0);
    ((struct sockaddr_in *)&a.AddrData)->sin_family = @{AF_UNSPEC|AF_UNIX}@;
    CHECK_INT(OS_SocketAddrFromString_Impl(&a, "127.0.0.1"), OS_ERR_BAD_ADDRESS);
}

TEST(OS_SocketAddrToString_Impl__writes_the_name_or_the_number)
{
    OS_SockAddr_t       a  = address();
    struct sockaddr_in *in = (void *)&a.AddrData;
    char                text[32] = "";
    in->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK_INT(OS_SocketAddrToString_Impl(text, sizeof text, &a), OS_SUCCESS);
    CHECK(strcmp(text, "localhost") == 0 || strcmp(text, "127.0.0.1") == 0); /* both can be read back */
    CHECK_INT(OS_SocketAddrFromString_Impl(&a, text), OS_SUCCESS);
    CHECK_INT(OS_SocketAddrToString_Impl(text, @{4|5}@, &a), OS_ERROR); /* no room */
    in->sin_family = @{AF_UNSPEC|AF_UNIX}@;
    CHECK_INT(OS_SocketAddrToString_Impl(text, sizeof text, &a), OS_ERR_BAD_ADDRESS);
}
