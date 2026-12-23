#include "osal/src/os/shared/src/osapi-sockets.c"
#include "unit.h"

TEST(OS_SocketAPI_Init__succeeds_before_and_after_start_up)
{
    CHECK_INT(OS_SocketAPI_Init(), OS_SUCCESS);
    osal_up();
    @{|CHECK_INT(OS_API_Init(), OS_SUCCESS);}@
    CHECK_INT(OS_SocketAPI_Init(), OS_SUCCESS);
}

#include "os-shared-file.h"
#include <arpa/inet.h>
#include <netinet/in.h>

static osal_id_t opened(OS_SocketType_t type)
{
    osal_id_t id;
    CHECK_INT(OS_SocketOpen(&id, OS_SocketDomain_INET, type), OS_SUCCESS);
    return id;
}
static osal_id_t plain_file(void)
{
    osal_id_t id;
    CHECK_INT(OS_FileSysAddFixedMap(&id, ".", "/d"), OS_SUCCESS);
    CHECK_INT(OS_OpenCreate(&id, "/d/f", OS_FILE_FLAG_CREATE, OS_READ_WRITE), OS_SUCCESS);
    return id;
}
static OS_SockAddr_t loopback(uint16 port)
{
    OS_SockAddr_t a;
    CHECK_INT(OS_SocketAddrInit(&a, OS_SocketDomain_INET), OS_SUCCESS);
    CHECK_INT(OS_SocketAddrFromString(&a, "127.0.0.1"), OS_SUCCESS);
    CHECK_INT(OS_SocketAddrSetPort(&a, port), OS_SUCCESS);
    return a;
}
#define NOT_ONE OS_ObjectIdFromInteger(@{0|0x80044}@)

TEST(OS_SocketAddrInit__makes_an_address_that_can_be_filled)
{
    OS_SockAddr_t a;
    uint16        port = 9;
    CHECK_INT(OS_SocketAddrInit(NULL, OS_SocketDomain_INET), OS_INVALID_POINTER);
    CHECK_INT(OS_SocketAddrInit(&a, @{OS_SocketDomain_INVALID|OS_SocketDomain_MAX}@), OS_ERR_NOT_IMPLEMENTED);
    CHECK_INT(OS_SocketAddrInit(&a, OS_SocketDomain_INET), OS_SUCCESS);
    CHECK_INT(OS_SocketAddrGetPort(&port, &a), OS_SUCCESS);
    CHECK_INT(port, 0);
}

TEST(OS_SocketAddrSetPort__is_what_get_port_reads)
{
    OS_SockAddr_t a;
    uint16        port = 9;
    CHECK_INT(OS_SocketAddrInit(&a, OS_SocketDomain_INET), OS_SUCCESS);
    CHECK_INT(OS_SocketAddrSetPort(&a, @{1234|65500}@), OS_SUCCESS);
    CHECK_INT(OS_SocketAddrGetPort(&port, &a), OS_SUCCESS);
    CHECK_INT(port, @{1234|65500}@);
    CHECK_INT(OS_SocketAddrSetPort(NULL, 1), OS_INVALID_POINTER);
    memset(&a, 0, sizeof a);
    CHECK_INT(OS_SocketAddrSetPort(&a, 1), OS_ERR_BAD_ADDRESS);
}

TEST(OS_SocketAddrFromString__reads_a_dotted_address)
{
    OS_SockAddr_t a;
    CHECK_INT(OS_SocketAddrInit(&a, OS_SocketDomain_INET), OS_SUCCESS);
    CHECK_INT(OS_SocketAddrFromString(&a, "@{192.168.7.9|10.1.2.3}@"), OS_SUCCESS);
    CHECK_INT(ntohl(((struct sockaddr_in *)&a.AddrData)->sin_addr.s_addr), @{0xC0A80709|0x0A010203}@);
    CHECK_INT(OS_SocketAddrFromString(NULL, "127.0.0.1"), OS_INVALID_POINTER);
    CHECK_INT(OS_SocketAddrFromString(&a, NULL), OS_INVALID_POINTER);
    CHECK(OS_SocketAddrFromString(&a, "@{no address|300.1.1.1.1}@") != OS_SUCCESS);
}

TEST(OS_SocketOpen__opens_what_the_host_has)
{
    osal_id_t id;
    osal_up();
    CHECK_INT(OS_SocketOpen(NULL, OS_SocketDomain_INET, OS_SocketType_DATAGRAM), OS_INVALID_POINTER);
    CHECK_INT(OS_SocketOpen(&id, OS_SocketDomain_INET, @{OS_SocketType_INVALID|OS_SocketType_MAX}@), OS_ERR_NOT_IMPLEMENTED);
    CHECK_INT(OS_SocketOpen(&id, @{OS_SocketDomain_INVALID|OS_SocketDomain_MAX}@, OS_SocketType_STREAM), OS_ERR_NOT_IMPLEMENTED);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_STREAM), 0);
    id = opened(OS_SocketType_@{DATAGRAM|STREAM}@);
    CHECK_INT(OS_IdentifyObject(id), OS_OBJECT_TYPE_OS_STREAM);
    CHECK_INT(OS_close(id), OS_SUCCESS);
    for (int i = 0; i < OS_MAX_NUM_OPEN_FILES; i++)
        opened(OS_SocketType_@{STREAM|DATAGRAM}@);
    CHECK_INT(OS_SocketOpen(&id, OS_SocketDomain_INET, OS_SocketType_DATAGRAM), OS_ERR_NO_FREE_IDS);
}

TEST(OS_CreateSocketName__is_the_address_and_the_port)
{
    OS_object_token_t token = { .obj_type = OS_OBJECT_TYPE_OS_STREAM, .obj_idx = @{3|6}@ };
    OS_SockAddr_t     a;
    const char       *name = OS_stream_table[token.obj_idx].stream_name;
    CHECK_INT(OS_SocketAddrInit(&a, OS_SocketDomain_INET), OS_SUCCESS);
    CHECK_INT(OS_SocketAddrFromString(&a, "127.0.0.1"), OS_SUCCESS);
    CHECK_INT(OS_SocketAddrSetPort(&a, @{1234|65500}@), OS_SUCCESS);
    OS_CreateSocketName(&token, &a, NULL);
    const char *port = strchr(name, ':'); /* after the host's name or number */
    CHECK(port && port > name);
    CHECK_STR(port, ":@{1234|65500}@");
    OS_CreateSocketName(&token, &a, "@{server|parent}@");
    CHECK_STR(port, ":@{1234-server|65500-parent}@");
    memset(&a, 0, sizeof a);
    OS_CreateSocketName(&token, &a, "@{server|parent}@");
    CHECK_STR(name, "-@{server|parent}@"); /* no address */
    OS_CreateSocketName(&token, &a, "a parent whose name does not fit into the sixty-four bytes of a stream's name");
    CHECK_INT(strlen(name), OS_MAX_PATH_LEN - 1);
}

static void check_bind(int32 (*bind_it)(osal_id_t, const OS_SockAddr_t *), OS_SocketType_t type)
{
    OS_SockAddr_t a, bad;
    osal_id_t     id, again;
    char          name[OS_MAX_API_NAME] = "";
    osal_up();
    a  = loopback(@{24680|13579}@);
    id = opened(type);
    memset(&bad, 0, sizeof bad);
    CHECK_INT(bind_it(id, NULL), OS_INVALID_POINTER);
    CHECK_INT(bind_it(id, &bad), OS_ERR_BAD_ADDRESS);
    CHECK_INT(bind_it(id, &a), OS_SUCCESS);
    CHECK_INT(OS_GetResourceName(id, name, sizeof name), OS_SUCCESS);
    CHECK_HAS(name, ":@{24680|13579}@");
    CHECK_INT(bind_it(id, &a), OS_ERR_INCORRECT_OBJ_STATE);
    again = opened(type);
    if (type == OS_SocketType_STREAM)
    {
        OS_SocketListen(id);
        CHECK_INT(bind_it(again, &a), OS_ERROR); /* the port is in use */
    }
    CHECK_INT(bind_it(plain_file(), &a), OS_ERR_INCORRECT_OBJ_TYPE);
    CHECK_INT(bind_it(NOT_ONE, &a), OS_ERR_INVALID_ID);
}
TEST(OS_SocketBindAddress__takes_the_address_once) { check_bind(OS_SocketBindAddress, OS_SocketType_@{STREAM|DATAGRAM}@); }
TEST(OS_SocketBind__takes_the_address_once) { check_bind(OS_SocketBind, OS_SocketType_@{DATAGRAM|STREAM}@); }

TEST(OS_SocketBind__a_stream_socket_listens_at_once)
{
    osal_id_t server, client;
    osal_up();
    OS_SockAddr_t a = loopback(@{24680|13579}@);
    server = opened(OS_SocketType_STREAM);
    client = opened(OS_SocketType_STREAM);
    CHECK_INT(OS_SocketBind(server, &a), OS_SUCCESS);
    CHECK_INT(OS_SocketConnect(client, &a, 2000), OS_SUCCESS);
    CHECK_INT(OS_SocketListen(server), OS_ERR_INCORRECT_OBJ_STATE);
}

TEST(OS_SocketListen__needs_a_bound_stream_socket)
{
    osal_id_t server, client;
    osal_up();
    OS_SockAddr_t a = loopback(@{24680|13579}@);
    server = opened(OS_SocketType_STREAM);
    CHECK_INT(OS_SocketListen(server), OS_ERR_INCORRECT_OBJ_STATE);
    CHECK_INT(OS_SocketBindAddress(server, &a), OS_SUCCESS);
    client = opened(OS_SocketType_STREAM);
    CHECK(OS_SocketConnect(client, &a, 2000) != OS_SUCCESS);
    CHECK_INT(OS_SocketListen(server), OS_SUCCESS);
    client = opened(OS_SocketType_STREAM);
    CHECK_INT(OS_SocketConnect(client, &a, 2000), OS_SUCCESS);
    CHECK_INT(OS_SocketListen(server), OS_ERR_INCORRECT_OBJ_STATE); /* once is enough */
    CHECK_INT(OS_SocketListen(opened(OS_SocketType_DATAGRAM)), OS_ERR_INCORRECT_OBJ_TYPE);
    CHECK_INT(OS_SocketListen(plain_file()), OS_ERR_INCORRECT_OBJ_TYPE);
    CHECK_INT(OS_SocketListen(NOT_ONE), OS_ERR_INVALID_ID);
}

TEST(OS_SocketSendTo__sends_from_a_datagram_socket_only)
{
    osal_id_t to, from;
    char      got[8] = "";
    osal_up();
    OS_SockAddr_t a = loopback(@{24680|13579}@);
    to = opened(OS_SocketType_DATAGRAM), from = opened(OS_SocketType_DATAGRAM);
    CHECK_INT(OS_SocketBind(to, &a), OS_SUCCESS);
    CHECK_INT(OS_SocketSendTo(from, "@{hello|abc}@", @{5|3}@, &a), @{5|3}@);
    CHECK_INT(OS_SocketRecvFrom(to, got, sizeof got, NULL, 2000), @{5|3}@);
    CHECK_STR(got, "@{hello|abc}@");
    CHECK_INT(OS_SocketSendTo(from, NULL, 5, &a), OS_INVALID_POINTER);
    CHECK_INT(OS_SocketSendTo(from, "x", 0, &a), OS_ERR_INVALID_SIZE);
    CHECK_INT(OS_SocketSendTo(from, "x", 1, NULL), OS_INVALID_POINTER);
    CHECK_INT(OS_SocketSendTo(opened(OS_SocketType_STREAM), "x", 1, &a), OS_ERR_INCORRECT_OBJ_TYPE);
    CHECK_INT(OS_SocketSendTo(plain_file(), "x", 1, &a), OS_ERR_INCORRECT_OBJ_TYPE);
    CHECK_INT(OS_SocketSendTo(NOT_ONE, "x", 1, &a), OS_ERR_INVALID_ID);
}

static int32 receive(osal_id_t id, void *to, size_t n, OS_SockAddr_t *from) { return OS_SocketRecvFrom(id, to, n, from, @{100|OS_CHECK}@); }
static int32 receive_abs(osal_id_t id, void *to, size_t n, OS_SockAddr_t *from) { return OS_SocketRecvFromAbs(id, to, n, from, @{OS_TIME_ZERO|OS_TimeFromRelativeMilliseconds(50)}@); }
static void check_receive(int32 (*receive_it)(osal_id_t, void *, size_t, OS_SockAddr_t *))
{
    osal_id_t to, from;
    char      got[8] = "";
    uint16    port   = 0;
    osal_up();
    OS_SockAddr_t a = loopback(@{24680|13579}@), b = loopback(@{24681|13578}@), sender = loopback(0);
    to = opened(OS_SocketType_DATAGRAM), from = opened(OS_SocketType_DATAGRAM);
    CHECK_INT(receive_it(to, got, sizeof got, NULL), OS_ERR_INCORRECT_OBJ_STATE); /* not bound */
    CHECK_INT(OS_SocketBind(to, &a), OS_SUCCESS);
    CHECK_INT(OS_SocketBind(from, &b), OS_SUCCESS);
    CHECK_INT(receive_it(to, got, sizeof got, NULL), OS_ERROR_TIMEOUT);
    CHECK_INT(OS_SocketSendTo(from, "@{hello|abc}@", @{5|3}@, &a), @{5|3}@);
    CHECK_INT(receive_it(to, got, sizeof got, &sender), @{5|3}@);
    CHECK_STR(got, "@{hello|abc}@");
    CHECK_INT(OS_SocketAddrGetPort(&port, &sender), OS_SUCCESS);
    CHECK_INT(port, @{24681|13578}@);
    CHECK_INT(receive_it(to, NULL, 5, NULL), OS_INVALID_POINTER);
    CHECK_INT(receive_it(to, got, 0, NULL), OS_ERR_INVALID_SIZE);
    CHECK_INT(receive_it(opened(OS_SocketType_STREAM), got, 1, NULL), OS_ERR_INCORRECT_OBJ_TYPE);
    CHECK_INT(receive_it(plain_file(), got, 1, NULL), OS_ERR_INCORRECT_OBJ_TYPE);
    CHECK_INT(receive_it(NOT_ONE, got, 1, NULL), OS_ERR_INVALID_ID);
}
TEST(OS_SocketRecvFrom__gives_the_datagram_and_its_sender) { check_receive(receive); }
TEST(OS_SocketRecvFromAbs__gives_the_datagram_and_its_sender) { check_receive(receive_abs); }

TEST(OS_SocketRecvFrom__waits_only_as_long_as_told)
{
    osal_id_t to;
    char      c;
    osal_up();
    OS_SockAddr_t a = loopback(@{24680|13579}@);
    to = opened(OS_SocketType_DATAGRAM);
    CHECK_INT(OS_SocketBind(to, &a), OS_SUCCESS);
    double start = unit_seconds();
    CHECK_INT(OS_SocketRecvFrom(to, &c, 1, NULL, @{120|70}@), OS_ERROR_TIMEOUT);
    CHECK(unit_seconds() - start >= @{0.115|0.065}@ && unit_seconds() - start < 5);
}
