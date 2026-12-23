#include "osal/src/os/portable/os-impl-bsd-sockets.c"
#include <arpa/inet.h>
#include "unit.h"

static OS_object_token_t token = { .obj_type = OS_OBJECT_TYPE_OS_STREAM, .obj_idx = @{2|OS_MAX_NUM_OPEN_FILES - 1}@ };
#define FD (OS_OBJECT_TABLE_GET(OS_impl_filehandle_table, token))
#define IN(a) ((struct sockaddr_in *)&(a).AddrData)

/* The socket in the token's slot, of TYPE. */
static int32 made(int domain, int type)
{
    OS_stream_internal_record_t *stream = OS_OBJECT_TABLE_GET(OS_stream_table, token);
    stream->socket_domain = domain;
    stream->socket_type   = type;
    return OS_SocketOpen_Impl(&token);
}
static OS_SockAddr_t local(uint16 port)
{
    OS_SockAddr_t a;
    CHECK_INT(OS_SocketAddrInit_Impl(&a, OS_SocketDomain_INET), OS_SUCCESS);
    IN(a)->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    IN(a)->sin_port        = htons(port);
    return a;
}
static OS_SockAddr_t bound_to(void)
{
    OS_SockAddr_t a = local(0);
    socklen_t     n = sizeof(struct sockaddr_in);
    CHECK_INT(getsockname(FD->fd, (struct sockaddr *)&a.AddrData, &n), 0);
    return a;
}

TEST(OS_SocketAddrInit_Impl__starts_an_empty_address)
{
    OS_SockAddr_t a;
    memset(&a, @{0xA5|0x5C}@, sizeof a);
    CHECK_INT(OS_SocketAddrInit_Impl(&a, OS_SocketDomain_INET), OS_SUCCESS);
    CHECK_INT(a.ActualLength, sizeof(struct sockaddr_in));
    CHECK_INT(IN(a)->sin_family, AF_INET);
    CHECK_INT(IN(a)->sin_port, 0);
    CHECK_INT(IN(a)->sin_addr.s_addr, 0);
    CHECK_INT(OS_SocketAddrInit_Impl(&a, @{OS_SocketDomain_INVALID|OS_SocketDomain_MAX}@), OS_ERR_NOT_IMPLEMENTED);
}

TEST(OS_SocketAddrSetPort_Impl__stores_it_in_network_order)
{
    OS_SockAddr_t a = local(0);
    uint8        *b = (uint8 *)&IN(a)->sin_port;
    CHECK_INT(OS_SocketAddrSetPort_Impl(&a, @{0x04D2|0xFE01}@), OS_SUCCESS);
    CHECK(b[0] == @{0x04|0xFE}@ && b[1] == @{0xD2|0x01}@);
    IN(a)->sin_family = @{AF_UNSPEC|AF_UNIX}@;
    CHECK_INT(OS_SocketAddrSetPort_Impl(&a, 9), OS_ERR_BAD_ADDRESS);
}

TEST(OS_SocketAddrGetPort_Impl__reads_it_from_network_order)
{
    OS_SockAddr_t a    = local(@{1234|65001}@);
    uint16        port = 7;
    CHECK_INT(OS_SocketAddrGetPort_Impl(&port, &a), OS_SUCCESS);
    CHECK_INT(port, @{1234|65001}@);
    IN(a)->sin_family = @{AF_UNSPEC|AF_UNIX}@;
    CHECK_INT(OS_SocketAddrGetPort_Impl(&port, &a), OS_ERR_BAD_ADDRESS);
}

TEST(OS_SocketOpen_Impl__makes_a_socket_of_the_type)
{
    int       type, reuse = 0;
    socklen_t n = sizeof type;
    CHECK_INT(made(OS_SocketDomain_INET, OS_SocketType_@{DATAGRAM|STREAM}@), OS_SUCCESS);
    CHECK_INT(getsockopt(FD->fd, SOL_SOCKET, SO_TYPE, &type, &n), 0);
    CHECK_INT(type, SOCK_@{DGRAM|STREAM}@);
    CHECK_INT(getsockopt(FD->fd, SOL_SOCKET, SO_REUSEADDR, &reuse, &n), 0);
    CHECK(reuse != 0); /* a restart may use the port again at once */
    CHECK(FD->selectable);
    CHECK_INT(made(OS_SocketDomain_INET, OS_SocketType_@{STREAM|DATAGRAM}@), OS_SUCCESS);
    CHECK_INT(getsockopt(FD->fd, SOL_SOCKET, SO_TYPE, &type, &n), 0);
    CHECK_INT(type, SOCK_@{STREAM|DGRAM}@);
    CHECK_INT(made(OS_SocketDomain_INET, @{OS_SocketType_INVALID|OS_SocketType_MAX}@), OS_ERR_NOT_IMPLEMENTED);
    CHECK_INT(made(@{OS_SocketDomain_INVALID|OS_SocketDomain_MAX}@, OS_SocketType_DATAGRAM), OS_ERR_NOT_IMPLEMENTED);
}

TEST(OS_SocketOpen_Impl__reports_a_failure)
{
    struct rlimit old, none;
    CHECK_INT(getrlimit(RLIMIT_NOFILE, &old), 0);
    none = old, none.rlim_cur = 0;
    CHECK_INT(setrlimit(RLIMIT_NOFILE, &none), 0);
    int32 status = made(OS_SocketDomain_INET, OS_SocketType_@{DATAGRAM|STREAM}@);
    setrlimit(RLIMIT_NOFILE, &old);
    CHECK_INT(status, OS_ERROR);
}

TEST(OS_SetSocketDefaultFlags_Impl__makes_it_wait_in_select_only)
{
    FD->selectable = false;
    FD->fd         = socket(AF_INET, @{SOCK_DGRAM|SOCK_STREAM}@, 0);
    CHECK_INT(fcntl(FD->fd, F_GETFL) & O_NONBLOCK, 0);
    OS_SetSocketDefaultFlags_Impl(&token);
    CHECK(fcntl(FD->fd, F_GETFL) & O_NONBLOCK);
    CHECK(FD->selectable);
    FD->fd = @{-1|900}@, FD->selectable = false; /* a failure is not serious */
    OS_SetSocketDefaultFlags_Impl(&token);
    CHECK(FD->selectable);
}

TEST(OS_SocketBindAddress_Impl__takes_the_address)
{
    OS_SockAddr_t a = local(0);
    CHECK_INT(made(OS_SocketDomain_INET, OS_SocketType_@{DATAGRAM|STREAM}@), OS_SUCCESS);
    CHECK_INT(OS_SocketBindAddress_Impl(&token, &a), OS_SUCCESS);
    a = bound_to();
    CHECK_INT(ntohl(IN(a)->sin_addr.s_addr), INADDR_LOOPBACK);
    CHECK(IN(a)->sin_port != 0);
    CHECK_INT(OS_SocketBindAddress_Impl(&token, &a), OS_ERROR); /* bound already */
    IN(a)->sin_family = @{AF_UNSPEC|AF_UNIX}@;
    CHECK_INT(OS_SocketBindAddress_Impl(&token, &a), OS_ERR_BAD_ADDRESS);
}

TEST(OS_SocketListen_Impl__lets_others_connect)
{
    OS_SockAddr_t a = local(0);
    int           other = socket(AF_INET, SOCK_STREAM, 0);
    CHECK_INT(made(OS_SocketDomain_INET, OS_SocketType_STREAM), OS_SUCCESS);
    CHECK_INT(OS_SocketBindAddress_Impl(&token, &a), OS_SUCCESS);
    a = bound_to();
    CHECK_INT(connect(other, (void *)IN(a), sizeof *IN(a)), -1);
    CHECK_INT(OS_SocketListen_Impl(&token), OS_SUCCESS);
    other = socket(AF_INET, SOCK_STREAM, 0);
    CHECK_INT(connect(other, (void *)IN(a), sizeof *IN(a)), 0);
    CHECK_INT(made(OS_SocketDomain_INET, OS_SocketType_DATAGRAM), OS_SUCCESS);
    CHECK_INT(OS_SocketListen_Impl(&token), OS_ERROR);
}

TEST(OS_SocketSendTo_Impl__sends_one_datagram)
{
    char          got[16] = "";
    int           other = socket(AF_INET, SOCK_DGRAM, 0);
    OS_SockAddr_t a     = local(0);
    socklen_t     n     = sizeof *IN(a);
    CHECK_INT(bind(other, (void *)IN(a), n), 0);
    CHECK_INT(getsockname(other, (void *)IN(a), &n), 0);
    CHECK_INT(made(OS_SocketDomain_INET, OS_SocketType_DATAGRAM), OS_SUCCESS);
    CHECK_INT(OS_SocketSendTo_Impl(&token, "@{hello|abc}@", @{5|3}@, &a), @{5|3}@);
    CHECK_INT(recv(other, got, sizeof got, 0), @{5|3}@);
    CHECK_STR(got, "@{hello|abc}@");
    a.ActualLength -= @{1|4}@;
    CHECK_INT(OS_SocketSendTo_Impl(&token, "x", 1, &a), OS_ERR_BAD_ADDRESS);
    a = local(5), IN(a)->sin_family = @{AF_UNSPEC|AF_UNIX}@;
    CHECK_INT(OS_SocketSendTo_Impl(&token, "x", 1, &a), OS_ERR_BAD_ADDRESS);
    a      = local(5);
    FD->fd = @{-1|900}@;
    CHECK_INT(OS_SocketSendTo_Impl(&token, "x", 1, &a), OS_ERROR);
}

static void check_receive(bool selectable)
{
    char          got[16] = "";
    int           other = socket(AF_INET, SOCK_DGRAM, 0);
    OS_SockAddr_t a     = local(0), from = local(0);
    socklen_t     n     = sizeof *IN(a);
    CHECK_INT(bind(other, (void *)IN(a), n), 0);
    CHECK_INT(getsockname(other, (void *)IN(a), &n), 0);
    int port = IN(a)->sin_port;
    a = local(0);
    CHECK_INT(made(OS_SocketDomain_INET, OS_SocketType_DATAGRAM), OS_SUCCESS);
    FD->selectable = selectable;
    CHECK_INT(OS_SocketBindAddress_Impl(&token, &a), OS_SUCCESS);
    a = bound_to();
    CHECK_INT(OS_SocketRecvFrom_Impl(&token, got, sizeof got, &from, OS_TIME_ZERO), selectable ? OS_ERROR_TIMEOUT : OS_QUEUE_EMPTY);
    CHECK_INT(sendto(other, "@{hello|abc}@", @{5|3}@, 0, (void *)IN(a), n), @{5|3}@);
    from.ActualLength = 0;
    CHECK_INT(OS_SocketRecvFrom_Impl(&token, got, sizeof got, &from, OS_TIME_MAX), @{5|3}@);
    CHECK_STR(got, "@{hello|abc}@");
    CHECK_INT(from.ActualLength, sizeof *IN(from));
    CHECK_INT(IN(from)->sin_port, port);
    CHECK_INT(sendto(other, "xyz", 3, 0, (void *)IN(a), n), 3);
    CHECK_INT(OS_SocketRecvFrom_Impl(&token, got, 2, NULL, OS_TIME_MAX), 2); /* the sender does not matter */
    CHECK(got[0] == 'x' && got[1] == 'y');
    FD->fd = open("/dev/null", O_RDWR);
    FD->selectable = false;
    CHECK_INT(OS_SocketRecvFrom_Impl(&token, got, 2, NULL, OS_TIME_MAX), OS_ERROR);
}
TEST(OS_SocketRecvFrom_Impl__waits_for_a_datagram) { check_receive(true); }
TEST(OS_SocketRecvFrom_Impl__works_where_select_does_not) { check_receive(false); }
